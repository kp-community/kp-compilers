"""Draws a lit Kingpin map (IBSP 38) to a PNG picture, to compare lighting by eye:

    python -I tests/kingpin/tools/lightshot.py MAP.bsp OUT.png [--camera NAME | --origin X Y Z --angles PITCH YAW]
        [--textures DIR] [--size WxH] [--fine]
    python -I tests/kingpin/tools/lightshot.py --self-test

Each face is drawn in perspective (90 degrees across, a depth buffer) with its lightmap of style 0 sampled bilinearly
between the luxel centres; with --textures DIR (holding NAME.tga for each texture name) each pixel is the texel times
the light / 255, else the light alone. With --fine, a face with a fine lightmap (DECOUPLED_LM) is drawn with it through
its world-to-lightmap matrix (luxel (s, t) centred at lightmap coordinate (s, t)); a face without one, or a map without
the lump, is drawn with its 16-unit lightmap. Sky faces are drawn in one colour, other faces without a lightmap at full
brightness; NODRAW, SKIP, HINT and trigger faces are not drawn, and SURF_ALPHA texels with alpha under 128 let the faces
behind show. The camera is a named one of CAMERAS, by default the one named as the map file, or an origin and angles
(pitch down positive, yaw counter-clockwise from +X, in degrees).

The map is read with bspread.py's bounded reader; every edge, vertex, texinfo and lightmap index is checked before use.
A face whose lightmap lies outside the lighting lump is drawn flat grey and counted on stderr. Python 3.10 or later,
standard library only.
"""
import argparse
import math
import os
import struct
import sys
import tempfile
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bspread  # noqa: E402

SURF_SKY, SURF_NODRAW, SURF_HINT, SURF_SKIP, SURF_ALPHA = 0x4, 0x80, 0x100, 0x200, 0x1000
NOT_DRAWN = SURF_NODRAW | SURF_HINT | SURF_SKIP
LUXEL = 16                      # texels per luxel
MAX_LUXELS = 512                # luxels along one side of a face's lightmap read here
MAX_PIXELS = 4096 * 4096        # picture and texture size read here
NEAR = 0.5                      # units in front of the camera where faces are cut
SKY = (90, 120, 180)
GREY = (128, 128, 128)
FULL = (255, 255, 255)

# the cameras of the test maps: origin, pitch and yaw
CAMERAS = {
    "kp_light_room": ((256, 24, 200), 25, 90),
    "kp_light_scene": ((720, 40, 200), 18, 145),
    "kp_light_fine": ((370, 24, 180), 38, 140),
}


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def sub(a, b):
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


class Texture:
    """an uncompressed or run-length TGA of 24 or 32 bits, as rows of (r, g, b, a) from the top"""

    def __init__(self, path):
        with open(path, "rb") as f:
            data = f.read(18 + MAX_PIXELS * 4 + 4096)
        if len(data) < 18:
            raise ValueError("shorter than a TGA header")
        idlen, cmaptype, kind = data[0], data[1], data[2]
        width, height, bits, desc = struct.unpack_from("<HHBB", data, 12)
        if cmaptype or kind not in (2, 10) or bits not in (24, 32) or not 0 < width * height <= MAX_PIXELS:
            raise ValueError(f"type {kind}, {bits} bits, {width} x {height}: not a TGA read here")
        size, pos, n = bits // 8, 18 + idlen, width * height
        pixels = []
        while len(pixels) < n:
            if kind == 2:
                count, repeat = n, False
            else:
                if pos >= len(data):
                    raise ValueError("ends inside its pixels")
                count, repeat = (data[pos] & 0x7f) + 1, bool(data[pos] & 0x80)
                pos += 1
            for _ in range(min(count, n - len(pixels))):
                if pos + size > len(data):
                    raise ValueError("ends inside its pixels")
                b, g, r = data[pos:pos + 3]
                pixels.append((r, g, b, data[pos + 3] if size == 4 else 255))
                if not repeat:
                    pos += size
            if repeat:
                pos += size
        self.width, self.height = width, height
        rows = [pixels[y * width:(y + 1) * width] for y in range(height)]
        self.rows = rows if desc & 0x20 else rows[::-1]

    def texel(self, s, t):
        return self.rows[math.floor(t) % self.height][math.floor(s) % self.width]


class Face:
    """a face ready to draw: its polygon, plane, texture axes and lightmap of style 0 with the axes that give its luxel
    coordinates (lm_vecs); fine, its DECOUPLED_LM record when it is drawn with it"""

    def __init__(self, bsp, index, face, fine=None):
        tex = bsp.record("texinfo", face.texinfo, f"texinfo of face {index}")
        self.flags, self.name = tex.flags, tex.name
        if face.numedges < 3 or face.firstedge < 0 or face.firstedge > len(bsp.surfedges) - face.numedges:
            raise bspread.BspError(f"{bsp.name}: face {index}'s edges {face.firstedge} + {face.numedges} are outside "
                                   f"the {len(bsp.surfedges)} surface edges")
        self.points = []
        for e in bsp.surfedges[face.firstedge:face.firstedge + face.numedges]:
            edge = bsp.record("edges", abs(e), f"edge of face {index}")
            self.points.append(bsp.record("vertexes", edge[0] if e >= 0 else edge[1], f"vertex of face {index}"))
        plane = bsp.record("planes", face.planenum, f"plane of face {index}")
        sign = -1 if face.side else 1
        self.normal = tuple(sign * v for v in plane.normal)
        self.dist = sign * plane.dist
        self.vecs = tex.vecs
        self.lightmap = None
        self.outside = False
        if fine and 0 in bsp.styles(face) and 0 < fine.width <= MAX_LUXELS and 0 < fine.height <= MAX_LUXELS:
            # bspread checked every style's block inside the lighting lump
            self.size, self.lm_vecs = [fine.width, fine.height], fine.vecs
            block = fine.width * fine.height * 3
            start = fine.offset + bsp.styles(face).index(0) * block
            self.lightmap = bsp.lighting[start:start + block]
            return
        if face.lightofs == -1 or 0 not in face.styles:
            return
        # the extents as the engine's CalcSurfaceExtents works them out, in single precision
        mins, maxs = [math.inf, math.inf], [-math.inf, -math.inf]
        try:
            for p in self.points:
                for j in range(2):
                    v = self.vecs[j]
                    val = f32(f32(f32(f32(p[0] * v[0]) + f32(p[1] * v[1])) + f32(p[2] * v[2])) + v[3])
                    mins[j], maxs[j] = min(mins[j], val), max(maxs[j], val)
        except OverflowError:           # past single precision
            mins = [math.inf]
        if not all(math.isfinite(v) for v in mins + maxs):
            self.outside = True
            return
        bmins = [math.floor(m / LUXEL) for m in mins]
        self.size = [math.ceil(m / LUXEL) - b + 1 for m, b in zip(maxs, bmins)]
        if not all(0 < s <= MAX_LUXELS for s in self.size):
            self.outside = True
            return
        block = self.size[0] * self.size[1] * 3
        start = face.lightofs + face.styles.index(0) * block
        if face.lightofs < 0 or start + block > len(bsp.lighting):
            self.outside = True
            return
        self.lm_vecs = tuple((v[0] / LUXEL, v[1] / LUXEL, v[2] / LUXEL, v[3] / LUXEL - b)
                             for v, b in zip(self.vecs, bmins))
        self.lightmap = bsp.lighting[start:start + block]

    def lm_coords(self, p):
        """the luxel coordinates of world point p"""
        return tuple(dot(v, p) + v[3] for v in self.lm_vecs)

    def light(self, u, v):
        """the light (r, g, b) at luxel coordinates u, v, bilinear between the luxel centres"""
        w, h = self.size
        u = min(max(u, 0.0), w - 1.0)
        v = min(max(v, 0.0), h - 1.0)
        i, j = int(u), int(v)
        fu, fv = u - i, v - j
        i1, j1 = min(i + 1, w - 1), min(j + 1, h - 1)
        lm = self.lightmap
        a, b, c, d = (j * w + i) * 3, (j * w + i1) * 3, (j1 * w + i) * 3, (j1 * w + i1) * 3
        return tuple((lm[a + k] * (1 - fu) + lm[b + k] * fu) * (1 - fv) + (lm[c + k] * (1 - fu) + lm[d + k] * fu) * fv
                     for k in range(3))


class Camera:
    def __init__(self, origin, pitch, yaw, width, height):
        p, y = math.radians(pitch), math.radians(yaw)
        self.origin = tuple(float(v) for v in origin)
        self.forward = (math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), -math.sin(p))
        self.right = (math.sin(y), -math.cos(y), 0.0)
        f, r = self.forward, self.right
        self.up = (r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0])
        self.width, self.height = width, height
        self.focal = width / 2      # 90 degrees across

    def project(self, polygon):
        """the polygon cut at NEAR in front of the camera, as screen (x, y)"""
        rel = [(dot(d, self.right), dot(d, self.up), dot(d, self.forward))
               for d in (sub(p, self.origin) for p in polygon)]
        cut = []
        for a, b in zip(rel, rel[1:] + rel[:1]):
            if a[2] >= NEAR:
                cut.append(a)
            if (a[2] >= NEAR) != (b[2] >= NEAR):
                k = (NEAR - a[2]) / (b[2] - a[2])
                cut.append(tuple(a[i] + k * (b[i] - a[i]) for i in range(3)))
        return [(self.width / 2 + self.focal * x / z, self.height / 2 - self.focal * y / z) for x, y, z in cut]


def draw(bsp, camera, textures=None, fine=False):
    """the picture as rows of bytearrays (RGB), and the counts of faces drawn and of lightmaps outside the lump; fine
    draws the fine lightmaps where the map has them"""
    width, height = camera.width, camera.height
    image = [bytearray(width * 3) for _ in range(height)]
    depth = [[math.inf] * width for _ in range(height)]
    drawn = outside = 0
    cache = {}
    records = (bsp.fine_lightmaps() if fine else None) or [None] * len(bsp.faces)
    for index, record in enumerate(bsp.faces):
        face = Face(bsp, index, record, records[index])
        if face.flags & NOT_DRAWN or face.name.split("/")[-1] == "trigger":
            continue
        outside += face.outside
        n, o = face.normal, camera.origin
        num = face.dist - dot(n, o)
        if num >= 0:
            continue                    # the camera is behind the face
        screen = camera.project(face.points)
        if len(screen) < 3:
            continue
        texture = None
        if textures and face.name not in cache:
            try:
                if ".." in face.name or ":" in face.name or face.name.startswith(("/", "\\")):
                    raise ValueError("a name outside the texture folder")
                cache[face.name] = Texture(os.path.join(textures, face.name + ".tga"))
            except (OSError, ValueError) as e:
                print(f"lightshot: texture {face.name}: {e}; drawn without it", file=sys.stderr)
                cache[face.name] = None
        if textures:
            texture = cache[face.name]
        alpha_test = texture is not None and face.flags & SURF_ALPHA
        flat = SKY if face.flags & SURF_SKY else GREY if face.outside else FULL if face.lightmap is None else None
        vs, vt = face.vecs
        s_o, t_o = dot(vs, o) + vs[3], dot(vt, o) + vt[3]
        n_r, s_r, t_r = dot(n, camera.right), dot(vs, camera.right), dot(vt, camera.right)
        if face.lightmap is not None:
            lu, lv = face.lm_vecs
            u_o, v_o = face.lm_coords(o)
            u_r, v_r = dot(lu, camera.right), dot(lv, camera.right)
        drawn += 1
        ys = [p[1] for p in screen]
        for py in range(max(math.ceil(min(ys) - 0.5), 0), min(math.ceil(max(ys) - 0.5), height)):
            yc = py + 0.5
            xs = [a[0] + (yc - a[1]) * (b[0] - a[0]) / (b[1] - a[1])
                  for a, b in zip(screen, screen[1:] + screen[:1]) if (a[1] <= yc < b[1]) or (b[1] <= yc < a[1])]
            if len(xs) < 2:
                continue
            uy = (height / 2 - yc) / camera.focal
            base = tuple(camera.forward[k] + camera.up[k] * uy for k in range(3))
            n_b, s_b, t_b = dot(n, base), dot(vs, base), dot(vt, base)
            if face.lightmap is not None:
                u_b, v_b = dot(lu, base), dot(lv, base)
            row, zrow = image[py], depth[py]
            for px in range(max(math.ceil(min(xs) - 0.5), 0), min(math.ceil(max(xs) - 0.5), width)):
                ux = (px + 0.5 - width / 2) / camera.focal
                den = n_b + n_r * ux
                if den >= 0:
                    continue
                z = num / den
                if z >= zrow[px]:
                    continue
                s, t = s_o + z * (s_b + s_r * ux), t_o + z * (t_b + t_r * ux)
                light = flat or face.light(u_o + z * (u_b + u_r * ux), v_o + z * (v_b + v_r * ux))
                if texture is not None:
                    r, g, b, a = texture.texel(s, t)
                    if alpha_test and a < 128:
                        continue
                    light = (r * light[0] / 255, g * light[1] / 255, b * light[2] / 255)
                zrow[px] = z
                row[px * 3:px * 3 + 3] = bytes(min(int(c + 0.5), 255) for c in light)
    return image, drawn, outside


def write_png(path, image):
    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    raw = b"".join(b"\0" + bytes(row) for row in image)
    header = struct.pack(">IIBBBBB", len(image[0]) // 3, len(image), 8, 2, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9)) +
                chunk(b"IEND", b""))


# the fine lightmap of the two-face map's floor: 8 units a luxel, 9 x 9 luxels, luxel (s, t) light (25 s, 0, 200)
FINE_FLOOR = 9


def two_face_map(wall_lightofs, fine=False):
    """an IBSP 38 map of two lit faces: a floor of 64 x 64 at z 0 (light 200 0 0) and a wall of 64 x 64 at y 64
    (light 0 200 0, its lightmap at wall_lightofs); with fine, a DECOUPLED_LM lump: the floor's fine lightmap
    (FINE_FLOOR) after the 16-unit ones, none for the wall"""
    planes = struct.pack("<4fi", 0, 0, 1, 0, 2) + struct.pack("<4fi", 0, 1, 0, 64, 1)
    points = [(0, 0, 0), (64, 0, 0), (64, 64, 0), (0, 64, 0), (0, 64, 64), (64, 64, 64)]
    vertexes = b"".join(struct.pack("<3f", *p) for p in points)
    edges = b"".join(struct.pack("<2H", *e) for e in ((0, 0), (0, 1), (1, 2), (2, 3), (3, 0), (3, 4), (4, 5),
                                                         (5, 2)))
    # the floor faces up: 0 1 2 3; the wall faces -Y: 3 2 5 4
    surfedges = struct.pack("<8i", 1, 2, 3, 4, -3, 7, 6, -5)
    texinfo = (struct.pack("<8fIi32si", 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, b"floor", -1) +
               struct.pack("<8fIi32si", 1, 0, 0, 0, 0, 0, -1, 0, 0, 0, b"wall", -1))
    luxels = 5 * 5          # 64 units across is 4 luxels and one more
    faces = (struct.pack("<Hhihh4Bi", 0, 0, 0, 4, 0, 0, 255, 255, 255, 0) +
             struct.pack("<Hhihh4Bi", 1, 1, 4, 4, 1, 0, 255, 255, 255, wall_lightofs))
    lighting = bytes((200, 0, 0)) * luxels + bytes((0, 200, 0)) * luxels
    models = struct.pack("<9f3i", 0, 0, 0, 64, 64, 64, 0, 0, 0, 0, 0, 2)
    bspx = {}
    if fine:
        bspx["DECOUPLED_LM"] = (bspread.fine_record(FINE_FLOOR, FINE_FLOOR, len(lighting)) +
                                bspread.DECOUPLED_LM.pack(0, 0, -1, *[0] * 8))
        lighting += b"".join(bytes((25 * s, 0, 200)) for t in range(FINE_FLOOR) for s in range(FINE_FLOOR))
    lumps = {"planes": planes, "vertexes": vertexes, "texinfo": texinfo, "faces": faces, "lighting": lighting,
             "edges": edges, "surfedges": surfedges, "models": models}
    return bspread.build(lumps, bspx)


def self_test():
    camera = Camera((32, -16, 32), 20, 90, 64, 48)
    wall_lightofs = 5 * 5 * 3       # just after the floor's lightmap
    bsp = bspread.Bsp(two_face_map(wall_lightofs), "two-face map")
    image, drawn, outside = draw(bsp, camera)
    floor, wall = tuple(image[44][96:99]), tuple(image[8][96:99])
    problems = [] if (drawn, outside, floor, wall) == (2, 0, (200, 0, 0), (0, 200, 0)) else [
        f"lit: drawn {drawn}, outside {outside}, floor {floor}, wall {wall}"]
    bsp = bspread.Bsp(two_face_map(wall_lightofs + 3), "two-face map, wall's lightmap past the lump")
    image, drawn, outside = draw(bsp, camera)
    wall = tuple(image[8][96:99])
    if (drawn, outside, wall) != (2, 1, GREY):
        problems.append(f"outside: drawn {drawn}, outside {outside}, wall {wall}")
    bsp = bspread.Bsp(two_face_map(wall_lightofs, fine=True), "two-face map with a fine floor")
    plain_image = draw(bsp, camera)[0]
    image, drawn, outside = draw(bsp, camera, fine=True)
    if (tuple(plain_image[44][96:99]), tuple(plain_image[8][96:99])) != ((200, 0, 0), (0, 200, 0)):
        problems.append("fine: drawn without --fine, not the 16-unit lightmaps")
    floor, wall = tuple(image[44][96:99]), tuple(image[8][96:99])
    if (drawn, outside, floor[1:], wall) != (2, 0, (0, 200), (0, 200, 0)):
        problems.append(f"fine: drawn {drawn}, outside {outside}, floor {floor}, wall {wall}")
    face = Face(bsp, 0, bsp.faces[0], bsp.fine_lightmaps()[0])
    # x 12 is lightmap coordinate s 1.5: halfway between the centres of luxels 1 and 2
    light = face.light(*face.lm_coords((12, 40, 0)))
    if face.lm_coords((12, 40, 0)) != (1.5, 5.0) or abs(light[0] - 37.5) > 1e-9 or light[2] != 200:
        problems.append(f"fine: light {light} at x 12")
    if draw(bspread.Bsp(two_face_map(wall_lightofs), "no lump"), camera, fine=True)[0] != draw(
            bspread.Bsp(two_face_map(wall_lightofs), "no lump"), camera)[0]:
        problems.append("fine: a map without the lump is not drawn as without --fine")
    with tempfile.TemporaryDirectory() as tmp:
        write_png(os.path.join(tmp, "two-face.png"), image)
        with open(os.path.join(tmp, "two-face.png"), "rb") as f:
            png = f.read()
        if png[:8] != b"\x89PNG\r\n\x1a\n" or struct.unpack_from(">II", png, 16) != (64, 48):
            problems.append("the PNG header")
    for p in problems:
        print(f"lightshot self-test: {p}", file=sys.stderr)
    print("lightshot self-test: " + ("FAILED" if problems else "ok"))
    return 1 if problems else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("bsp", nargs="?", help="the lit map")
    parser.add_argument("png", nargs="?", help="the picture to write")
    parser.add_argument("--camera", choices=sorted(CAMERAS), help="a named camera (default: the map file's name)")
    parser.add_argument("--origin", type=float, nargs=3, metavar=("X", "Y", "Z"))
    parser.add_argument("--angles", type=float, nargs=2, metavar=("PITCH", "YAW"))
    parser.add_argument("--textures", metavar="DIR", help="the folder holding NAME.tga for each texture name")
    parser.add_argument("--size", default="640x480", metavar="WxH", help="the picture's size (default 640x480)")
    parser.add_argument("--fine", action="store_true", help="draw the fine lightmaps (DECOUPLED_LM) where there are")
    parser.add_argument("--self-test", action="store_true", help="draw a generated two-face map and check it")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if not args.bsp or not args.png:
        parser.error("MAP.bsp and OUT.png are needed")
    try:
        width, height = (int(v) for v in args.size.lower().split("x"))
    except ValueError:
        parser.error(f"--size {args.size}: not WxH")
    if not (0 < width and 0 < height and width * height <= MAX_PIXELS):
        parser.error(f"--size {args.size}: outside 1 to {MAX_PIXELS} pixels")
    if (args.origin is None) != (args.angles is None) or (args.origin and args.camera):
        parser.error("give --camera, or --origin and --angles together")
    if args.origin:
        origin, (pitch, yaw) = args.origin, args.angles
    else:
        name = args.camera or os.path.splitext(os.path.basename(args.bsp))[0]
        if name not in CAMERAS:
            parser.error(f"no camera named {name}: give --camera or --origin and --angles")
        origin, pitch, yaw = CAMERAS[name]
    try:
        bsp = bspread.Bsp.read(args.bsp)
        image, drawn, outside = draw(bsp, Camera(origin, pitch, yaw, width, height), args.textures, args.fine)
    except (bspread.BspError, ValueError, OverflowError) as e:
        print(f"lightshot: {e}", file=sys.stderr)
        return 2
    write_png(args.png, image)
    print(f"lightshot: {drawn} faces drawn, {outside} lightmaps outside the lighting lump (drawn grey)",
          file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
