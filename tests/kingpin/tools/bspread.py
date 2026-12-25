"""Reads a Quake II map file as Kingpin loads it (IBSP or QBSP, version 38), for the tools beside it and by hand:

    python -I tests/kingpin/tools/bspread.py FILE.bsp
    python -I tests/kingpin/tools/bspread.py --self-test

prints the layout, the record count of each lump, the BSPX lumps and the fine lightmaps (DECOUPLED_LM), or the reason
the file is refused (exit 1).

The layout comes from the ident: IBSP has Quake II's records, QBSP the same 19 lumps with seven records wider (nodes,
faces, leafs, leaf faces, leaf brushes, edges and brush sides: 32-bit numbers, a leaf's bounds as floats). Everything
read from a map is the same for both layouts.

Every offset and length is checked before it is used: a file whose header or a lump lies outside the file, a lump that
is not a whole number of records, or an index that points outside its lump is refused with a BspError naming what is
wrong. The lumps may come in any order in the file, and a texture name may fill its 32 bytes with no terminating zero.

The BSPX directory after the lumps is read as the engine's BSP_ReadBspx reads it: "BSPX" at the end of the lump that
ends last, rounded up to 4, a count, then per entry a 24-byte name, an offset and a length. A count that does not fit
the file is a damaged directory, read as none; an entry outside the file is left out. Python 3.10 or later, standard
library only.
"""
import hashlib
import math
import os
import struct
import sys
import tempfile
from collections import namedtuple

VERSION = 38
LUMPS = ("entities", "planes", "vertexes", "visibility", "nodes", "texinfo", "faces", "lighting", "leafs", "leaffaces",
         "leafbrushes", "edges", "surfedges", "models", "brushes", "brushsides", "pop", "areas", "areaportals")
HEADER = struct.Struct("<4si" + "ii" * len(LUMPS))
MAX_SIZE = 256 << 20    # bytes; a map the engine loads is far smaller
CONTENTS_SOLID = 0x1
BSPX_ENTRY = struct.Struct("<24sii")
# a DECOUPLED_LM record: lmwidth, lmheight, offset into the lighting, then the world-to-lightmap rows s and t
# (x, y, z, w)
DECOUPLED_LM = struct.Struct("<HHi8f")

Plane = namedtuple("Plane", "normal dist type")
Node = namedtuple("Node", "planenum children mins maxs firstface numfaces")
Texinfo = namedtuple("Texinfo", "vecs flags value name nexttexinfo")
Face = namedtuple("Face", "planenum side firstedge numedges texinfo styles lightofs")
Leaf = namedtuple("Leaf", "contents cluster area mins maxs firstleafface numleaffaces firstleafbrush numleafbrushes")
Model = namedtuple("Model", "mins maxs origin headnode firstface numfaces")
Brush = namedtuple("Brush", "firstside numsides contents")
Brushside = namedtuple("Brushside", "planenum texinfo")
Area = namedtuple("Area", "numareaportals firstareaportal")
Areaportal = namedtuple("Areaportal", "portalnum otherarea")
FineLightmap = namedtuple("FineLightmap", "width height offset vecs")


def _name(raw):
    """a texture name: the bytes up to the first zero, or all 32 when there is none"""
    return raw.split(b"\0", 1)[0].decode("latin-1")


# the record lumps of IBSP: their record (as qcommon/qfiles.h lays it out, little-endian, unpadded) and what a record
# becomes; contents and surface flags are read unsigned
IBSP_RECORDS = {
    "planes": ("<4fi", lambda r: Plane(r[0:3], r[3], r[4])),
    "vertexes": ("<3f", tuple),
    "nodes": ("<3i6h2H", lambda r: Node(r[0], r[1:3], r[3:6], r[6:9], r[9], r[10])),
    "texinfo": ("<8fIi32si", lambda r: Texinfo((r[0:4], r[4:8]), r[8], r[9], _name(r[10]), r[11])),
    "faces": ("<Hhihh4Bi", lambda r: Face(r[0], r[1], r[2], r[3], r[4], r[5:9], r[9])),
    "leafs": ("<Ihh3h3h4H", lambda r: Leaf(r[0], r[1], r[2], r[3:6], r[6:9], r[9], r[10], r[11], r[12])),
    "leaffaces": ("<H", lambda r: r[0]),
    "leafbrushes": ("<H", lambda r: r[0]),
    "edges": ("<2H", tuple),
    "surfedges": ("<i", lambda r: r[0]),
    "models": ("<9f3i", lambda r: Model(r[0:3], r[3:6], r[6:9], r[9], r[10], r[11])),
    "brushes": ("<iiI", lambda r: Brush(*r)),
    "brushsides": ("<Hh", lambda r: Brushside(*r)),
    "areas": ("<ii", lambda r: Area(*r)),
    "areaportals": ("<ii", lambda r: Areaportal(*r)),
}
# the record lumps of each layout, by ident: QBSP widens seven of IBSP's records
RECORDS = {
    b"IBSP": IBSP_RECORDS,
    b"QBSP": IBSP_RECORDS | {
        "nodes": ("<3i6f2I", lambda r: Node(r[0], r[1:3], r[3:6], r[6:9], r[9], r[10])),
        "faces": ("<Iiiii4Bi", lambda r: Face(r[0], r[1], r[2], r[3], r[4], r[5:9], r[9])),
        "leafs": ("<Iii3f3f4I", lambda r: Leaf(r[0], r[1], r[2], r[3:6], r[6:9], r[9], r[10], r[11], r[12])),
        "leaffaces": ("<I", lambda r: r[0]),
        "leafbrushes": ("<I", lambda r: r[0]),
        "edges": ("<2I", tuple),
        "brushsides": ("<Ii", lambda r: Brushside(*r)),
    },
}

_FLOAT = struct.Struct("<f")


def f32(x):
    """x rounded to the nearest IEEE single, as a float expression in C gives it (infinity past the largest)"""
    try:
        return _FLOAT.unpack(_FLOAT.pack(x))[0]
    except OverflowError:
        return math.copysign(math.inf, x)


class BspError(Exception):
    """the file is not an IBSP or QBSP 38 map this module can read: the message says what is wrong"""


class Bsp:
    """An IBSP or QBSP 38 file read whole; layout is its ident ("IBSP" or "QBSP"). Each record lump is a list
    attribute named as in LUMPS (planes, nodes, texinfo, ...); entities is the entity text up to its first zero byte;
    visibility, lighting and pop are bytes."""

    def __init__(self, data, name="<bytes>"):
        self.name = name
        self.size = len(data)
        if len(data) < HEADER.size:
            raise BspError(f"{name}: {len(data)} bytes, shorter than the {HEADER.size}-byte header")
        fields = HEADER.unpack_from(data, 0)
        ident, version = fields[0], fields[1]
        if ident not in RECORDS or version != VERSION:
            raise BspError(f"{name}: ident {ident!r} version {version}, not an IBSP or QBSP {VERSION} file")
        self.layout = ident.decode("ascii")
        self.records = RECORDS[ident]
        self.lumps = {}
        raw = {}
        for i, lump in enumerate(LUMPS):
            offset, length = fields[2 + 2 * i], fields[3 + 2 * i]
            if offset < 0 or length < 0 or offset > len(data) - length:
                raise BspError(f"{name}: lump {i} ({lump}) at offset {offset}, {length} bytes, lies outside the "
                               f"file of {len(data)} bytes")
            self.lumps[lump] = (offset, length)
            raw[lump] = data[offset:offset + length]
        for lump, (fmt, make) in self.records.items():
            record = struct.Struct(fmt)
            if len(raw[lump]) % record.size:
                raise BspError(f"{name}: lump {lump} has {len(raw[lump])} bytes, not a whole number of "
                               f"{record.size}-byte records")
            setattr(self, lump, [make(r) for r in record.iter_unpack(raw[lump])])
        self.entity_bytes = raw["entities"].split(b"\0", 1)[0]
        self.entities = self.entity_bytes.decode("latin-1")
        self.visibility = raw["visibility"]
        self.lighting = raw["lighting"]
        self.pop = raw["pop"]
        self.numclusters, self._visofs = self._read_vis_header()
        self.bspx, self.bspx_damaged = self._read_bspx(data)

    @classmethod
    def read(cls, path):
        try:
            with open(path, "rb") as f:
                size = os.fstat(f.fileno()).st_size
                if size > MAX_SIZE:
                    raise BspError(f"{path}: {size} bytes, more than the {MAX_SIZE} read")
                data = f.read()
        except OSError as e:
            raise BspError(f"{path}: {e.strerror}") from None
        return cls(data, str(path))

    def _read_bspx(self, data):
        """the BSPX lumps by name (bytes) and whether the directory is damaged"""
        at = max([HEADER.size] + [offset + length for offset, length in self.lumps.values()])
        at += -at & 3
        if len(data) - at < 4 or data[at:at + 4] != b"BSPX":
            return {}, False
        at += 4
        if len(data) - at < 4:
            return {}, True
        count = struct.unpack_from("<i", data, at)[0]
        at += 4
        if count < 0 or count > (len(data) - at) // BSPX_ENTRY.size:
            return {}, True
        lumps = {}
        for name, offset, length in BSPX_ENTRY.iter_unpack(data[at:at + count * BSPX_ENTRY.size]):
            if offset >= 0 and length >= 0 and offset <= len(data) - length:
                lumps.setdefault(_name(name), data[offset:offset + length])
        return lumps, False

    def styles(self, face):
        """the light styles of a face record, up to the first 255"""
        return face.styles[:face.styles.index(255)] if 255 in face.styles else face.styles

    def fine_lightmaps(self):
        """the DECOUPLED_LM records, one per face: None for a face whose record is -1 or fails a bound (a width or
        height of 0, its styles' blocks outside the lighting lump, a matrix number not finite or an axis of zero);
        None for the whole map without the lump or when its length is not 40 bytes per face"""
        lump = self.bspx.get("DECOUPLED_LM")
        if lump is None or len(lump) != DECOUPLED_LM.size * len(self.faces):
            return None
        records = []
        for face, r in zip(self.faces, DECOUPLED_LM.iter_unpack(lump)):
            width, height, offset, vecs = r[0], r[1], r[2], (r[3:7], r[7:11])
            block = width * height * 3 * len(self.styles(face))
            usable = (width > 0 and height > 0 and offset >= 0 and offset <= len(self.lighting) - block and
                      all(math.isfinite(v) for v in r[3:]) and all(any(row[:3]) for row in vecs))
            records.append(FineLightmap(width, height, offset, vecs) if usable else None)
        return records

    def count(self, lump):
        """the number of records of a record lump, the number of bytes of the others"""
        if lump in self.records:
            return len(getattr(self, lump))
        return self.lumps[lump][1]

    def entity_sha(self):
        """the SHA-256 of the entity text (up to its first zero byte), in hex"""
        return hashlib.sha256(self.entity_bytes).hexdigest()

    def record(self, lump, index, what):
        """the record at index of a record lump; what names the index in the message when it is outside the lump"""
        records = getattr(self, lump)
        if not 0 <= index < len(records):
            raise BspError(f"{self.name}: {what} {index} is outside the {len(records)} {lump}")
        return records[index]

    def world_bounds(self):
        """the world model's mins and maxs, refused when a value is not finite or a min is above its max"""
        world = self.record("models", 0, "world model")
        finite = all(math.isfinite(v) for v in world.mins + world.maxs)
        if not finite or any(lo > hi for lo, hi in zip(world.mins, world.maxs)):
            raise BspError(f"{self.name}: world bounds {world.mins} {world.maxs}")
        return world.mins, world.maxs

    # ---- the tree ----

    def leaf_at(self, point, model=0):
        """the leaf of model's tree holding point (x, y, z), found as the engine's CM_PointLeafnum_r finds it: the
        node planes in single-precision arithmetic, a point on a plane in front of it"""
        x, y, z = (f32(v) for v in point)
        num = self.record("models", model, "model").headnode
        for _ in range(len(self.nodes) + 1):
            if num < 0:
                self.record("leafs", -1 - num, "leaf")
                return -1 - num
            node = self.record("nodes", num, "node")
            plane = self.record("planes", node.planenum, "plane of node")
            kind = plane.type & 0xff        # the engine keeps the type in a byte
            if kind < 3:
                d = f32((x, y, z)[kind] - plane.dist)
            else:
                n = plane.normal
                dot = f32(f32(f32(n[0] * x) + f32(n[1] * y)) + f32(n[2] * z))
                d = f32(dot - plane.dist)
            num = node.children[1] if d < 0 else node.children[0]
        raise BspError(f"{self.name}: the tree of model {model} has a cycle")

    def point_contents(self, x, y, z, model=0):
        """the contents of the leaf holding (x, y, z): the engine's CM_PointContents with model's head node"""
        return self.leafs[self.leaf_at((x, y, z), model)].contents

    def segment_meets_solid(self, p, q, model=0):
        """whether the straight segment from p to q passes through a solid leaf (CONTENTS_SOLID) of model's tree:
        the segment is split at each node plane it crosses, a point on a plane in front of it"""
        pieces = [(self.record("models", model, "model").headnode, p, q)]
        # each node and leaf of a tree is reached at most once
        for _ in range(len(self.nodes) + len(self.leafs) + 1):
            if not pieces:
                return False
            num, p, q = pieces.pop()
            if num < 0:
                if self.record("leafs", -1 - num, "leaf").contents & CONTENTS_SOLID:
                    return True
                continue
            node = self.record("nodes", num, "node")
            plane = self.record("planes", node.planenum, "plane of node")
            n = plane.normal
            d1 = n[0] * p[0] + n[1] * p[1] + n[2] * p[2] - plane.dist
            d2 = n[0] * q[0] + n[1] * q[1] + n[2] * q[2] - plane.dist
            if (d1 >= 0) == (d2 >= 0):
                pieces.append((node.children[0 if d1 >= 0 else 1], p, q))
                continue
            f = d1 / (d1 - d2)
            m = tuple(a + f * (b - a) for a, b in zip(p, q))
            near = 0 if d1 >= 0 else 1
            pieces.append((node.children[near ^ 1], m, q))
            pieces.append((node.children[near], p, m))
        raise BspError(f"{self.name}: the tree of model {model} has a cycle")

    def cluster(self, leaf):
        return self.record("leafs", leaf, "leaf").cluster

    def area(self, leaf):
        return self.record("leafs", leaf, "leaf").area

    # ---- visibility ----

    def _read_vis_header(self):
        vis = self.visibility
        if not vis:
            return 0, []
        if len(vis) < 4:
            raise BspError(f"{self.name}: a visibility lump of {len(vis)} bytes")
        numclusters = struct.unpack_from("<i", vis, 0)[0]
        if numclusters < 0 or numclusters > (len(vis) - 4) // 8:
            raise BspError(f"{self.name}: {numclusters} clusters do not fit the visibility lump of {len(vis)} bytes")
        offsets = [struct.unpack_from("<ii", vis, 4 + 8 * c) for c in range(numclusters)]
        for c, pair in enumerate(offsets):
            if not all(0 <= o < len(vis) for o in pair):
                raise BspError(f"{self.name}: cluster {c}'s visibility offsets {pair} are outside the lump")
        return numclusters, offsets

    def _row(self, cluster, which):
        """the decompressed row (bytes) of cluster, which 0 for the PVS and 1 for the PHS: every cluster visible
        when the map has no visibility, none for a cluster outside the table; a row that runs out at the end of the
        lump ends in clusters not visible, as the engine's CM_DecompressVis reads it"""
        size = (self.numclusters + 7) >> 3
        if not self.visibility:
            return b"\xff" * size
        if not 0 <= cluster < self.numclusters:
            return bytes(size)
        vis, i, out = self.visibility, self._visofs[cluster][which], bytearray()
        while len(out) < size and i < len(vis):
            if vis[i]:
                out.append(vis[i])
                i += 1
            elif i + 1 < len(vis):
                out += bytes(min(vis[i + 1], size - len(out)))
                i += 2
            else:
                break
        return bytes(out) + bytes(size - len(out))

    def pvs(self, cluster):
        return self._row(cluster, 0)

    def phs(self, cluster):
        return self._row(cluster, 1)

    def visible(self, a, b):
        """whether cluster b is in cluster a's PVS"""
        if not self.visibility:
            return True
        row = self.pvs(a)
        return 0 <= b < self.numclusters and bool(row[b >> 3] & (1 << (b & 7)))

    # ---- brushes and surfaces ----

    def brush_sides(self, brush):
        """the sides of a brush record"""
        if brush.firstside < 0 or brush.numsides < 0 or brush.firstside > len(self.brushsides) - brush.numsides:
            raise BspError(f"{self.name}: brush sides {brush.firstside} + {brush.numsides} are outside the "
                           f"{len(self.brushsides)} brush sides")
        return self.brushsides[brush.firstside:brush.firstside + brush.numsides]

    def texinfo_of(self, index):
        """the texinfo record at index, None for -1 (a brush side with no texinfo)"""
        if index == -1:
            return None
        return self.record("texinfo", index, "texinfo")


def build(lumps, bspx=None, ident=b"IBSP"):
    """an IBSP or QBSP 38 file of lumps (name -> bytes, the others empty) in the order of LUMPS, then a BSPX
    directory of the bspx lumps (name -> bytes) when there are any"""
    data, directory = bytearray(HEADER.size), []
    for name in LUMPS:
        body = lumps.get(name, b"")
        directory += [len(data), len(body)]
        data += body
    HEADER.pack_into(data, 0, ident, VERSION, *directory)
    if bspx:
        data += bytes(-len(data) & 3) + b"BSPX" + struct.pack("<i", len(bspx))
        at = len(data) + BSPX_ENTRY.size * len(bspx)
        for name, body in bspx.items():
            data += BSPX_ENTRY.pack(name.encode("ascii"), at, len(body))
            at += len(body)
        data += b"".join(bspx.values())
    return bytes(data)


def fine_record(width, height, offset, size=8.0):
    """a DECOUPLED_LM record of a face at z 0 facing up: s = x / size, t = y / size"""
    return DECOUPLED_LM.pack(width, height, offset, 1 / size, 0, 0, 0, 0, 1 / size, 0, 0)


def self_test():
    problems = []

    def check(what, ok):
        if not ok:
            problems.append(what)

    # face 0 has one style, face 1 two; their fine lightmaps are 2 x 2 at 0 and 2 x 1 at 12
    face = struct.Struct("<Hhihh4Bi")
    faces = face.pack(0, 0, 0, 0, 0, 0, 255, 255, 255, 0) + face.pack(0, 0, 0, 0, 0, 0, 1, 255, 255, 12)
    lumps = {"faces": faces, "lighting": bytes(24)}
    good = fine_record(2, 2, 0) + fine_record(2, 1, 12)

    plain = Bsp(build(lumps), "no BSPX")
    check("no BSPX: none", (plain.bspx, plain.bspx_damaged, plain.fine_lightmaps()) == ({}, False, None))
    fine = Bsp(build(lumps, {"DECOUPLED_LM": good, "OTHER": b"x"}), "DECOUPLED_LM").fine_lightmaps()
    check("good records", fine is not None and [(r.width, r.height, r.offset) for r in fine] == [(2, 2, 0), (2, 1, 12)])
    check("luxel size", fine is not None and fine[0].vecs[1][:3] == (0, 0.125, 0))
    for what, second in (("a block past the lighting", fine_record(2, 1, 13)), ("width 0", fine_record(0, 1, 12)),
                         ("a matrix number not finite", fine_record(2, 1, 12, math.nan)),
                         ("offset -1", fine_record(2, 1, -1))):
        fine = Bsp(build(lumps, {"DECOUPLED_LM": good[:40] + second}), what).fine_lightmaps()
        check(what, fine is not None and fine[0] is not None and fine[1] is None)
    short = Bsp(build(lumps, {"DECOUPLED_LM": good[:40]}), "short")
    check("a lump not 40 bytes a face", short.fine_lightmaps() is None)

    data = bytearray(build(lumps, {"DECOUPLED_LM": good}))
    at = data.index(b"BSPX")
    struct.pack_into("<i", data, at + 4, 1000)
    damaged = Bsp(bytes(data), "count past the file")
    check("a damaged directory: none", (damaged.bspx, damaged.bspx_damaged) == ({}, True))
    struct.pack_into("<i", data, at + 4, 1)
    struct.pack_into("<i", data, at + 8 + 28, len(data))
    outside = Bsp(bytes(data), "entry outside the file")
    check("an entry outside the file: left out", (outside.bspx, outside.bspx_damaged) == ({}, False))
    try:
        Bsp(build(lumps)[:HEADER.size - 1], "short header")
        check("a short header is refused", False)
    except BspError:
        pass
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "fine.bsp")
        with open(path, "wb") as f:
            f.write(build(lumps, {"DECOUPLED_LM": good}))
        check("read from a file", Bsp.read(path).fine_lightmaps() is not None)
    for p in problems:
        print(f"bspread self-test: {p}", file=sys.stderr)
    print("bspread self-test: " + ("FAILED" if problems else "ok"))
    return 1 if problems else 0


def main(argv):
    if argv[1:] == ["--self-test"]:
        return self_test()
    if len(argv) != 2:
        print("usage: bspread.py FILE.bsp | --self-test", file=sys.stderr)
        return 2
    try:
        bsp = Bsp.read(argv[1])
    except BspError as e:
        print(f"refused: {e}", file=sys.stderr)
        return 1
    print(f"layout       {bsp.layout}")
    for lump in LUMPS:
        offset, length = bsp.lumps[lump]
        print(f"{lump:12} {bsp.count(lump):8}  (offset {offset}, {length} bytes)")
    if bsp.bspx_damaged:
        print("BSPX         damaged directory, read as none")
    for name, body in sorted(bsp.bspx.items()):
        print(f"BSPX         {name} ({len(body)} bytes)")
    fine = bsp.fine_lightmaps()
    if fine is not None:
        sizes = sorted({round(1 / math.hypot(*r.vecs[0][:3]), 3) for r in fine if r})
        print(f"fine         {sum(1 for r in fine if r)} of {len(fine)} faces, luxel sizes {sizes}")
    elif "DECOUPLED_LM" in bsp.bspx:
        print("fine         DECOUPLED_LM is not 40 bytes per face: none read")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
