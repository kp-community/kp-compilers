"""Compares two compiles of the same map, A by the original compilers and B by kpc-bsp and kpc-vis:

    python -I tests/kingpin/tools/parity.py A.bsp B.bsp [--points N]

What must be equal: the brush contents (as a multiset), the leaf contents (as a set), the texinfo (flags, value, name)
set, no hint or skip face in either map, and at the points of a grid over A's world (about N points, default 10000; a
point within 1 unit of a brush's surface may differ) the contents of the leaf holding the point and the contents of the
brushes holding it (what a trace meets). Visibility is compared one way: for every pair of grid points in empty space
that A shows both ways, B shows it (B may show more).

The known differences are listed by name below (KNOWN) and printed apart, with what they leave out of a comparison.
Exit 0 when nothing else differs, 1 when something does, 2 when a file cannot be read.
"""
import argparse
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bspread  # noqa: E402

SURF_HINT_SKIP = 0x300
CONTENTS_CLIP = 0x10000 | 0x20000       # CONTENTS_PLAYERCLIP | CONTENTS_MONSTERCLIP
CLIP_LEAF = CONTENTS_CLIP | 0x8000000   # and CONTENTS_DETAIL: what a clip brush gives a leaf
TRANS_A, TRANS_B = 0x10000002, 0x18000002   # a brush with TRANS33 or TRANS66 on some faces, in A and in B
NEAR = 1.0                              # units from a brush's surface where point contents may differ
PVS_POINTS = 256                        # empty points whose pairs are compared for visibility
SHOWN = 10                              # differences printed for each comparison

KNOWN = {
    "hint and skip brushes": "A writes hint and skip brushes with contents 0 and the texinfos of their sides "
                             "(flags & 0x300); B writes neither, and the engine reads neither. A's contents-0 brushes "
                             "and those texinfos are left out of the brush-contents and texinfo comparisons.",
    "clip-side texinfo": "A writes the sides of clip brushes with texinfo -1; B keeps their texinfo. B's texinfos that "
                         "only clip brush sides use are left out of the texinfo comparison.",
    "clip leaves": "A gives a whole leaf the contents of the clip brushes in it; B's leaves hold them only inside the "
                   "brushes. A point whose leaf contents differ only in bits 0x8030000, where the brushes holding the "
                   "point have equal contents in A and B, is left out of the point comparison (and counts as empty "
                   "for visibility when B's leaf there is empty); leaf values with a clip bit are left out of the leaf "
                   "comparison.",
    "trans face order": "A's contents for a brush with TRANS33 or TRANS66 on some of its faces depend on the face "
                        "order (0x18000002 or 0x10000002); B gives 0x18000002 in any order. A's 0x10000002 where B has "
                        "0x18000002 is left out: as many brushes as both counts allow, the leaf value when B has "
                        "0x18000002, and the points where A reads 0x10000002 and B 0x18000002.",
    "original vis one-way pairs": "The original vis gives different results on the same portal file from run to run, "
                                  "sometimes showing a cluster from another but not the reverse. Pairs of points A "
                                  "shows only one way are left out of the visibility comparison.",
}


def texinfo_key(t):
    return t.flags, t.value, t.name


def show_texinfo(k):
    return f"flags 0x{k[0]:x} value {k[1]} {k[2]!r}"


def hex_set(values):
    return "{" + ", ".join(f"0x{v:x}" for v in sorted(values)) + "}"


class Report:
    def __init__(self):
        self.differences = 0

    def check(self, what, problems):
        if not problems:
            print(f"ok         {what}")
            return
        self.differences += 1
        print(f"DIFFERENT  {what}")
        for line in problems[:SHOWN]:
            print(f"           {line}")
        if len(problems) > SHOWN:
            print(f"           ... and {len(problems) - SHOWN} more")

    @staticmethod
    def known(name, line):
        print(f"KNOWN      {name}: {line}")


def multiset_problems(a, b, show):
    problems = []
    for key in sorted(set(a) | set(b)):
        if a[key] != b[key]:
            problems.append(f"{show(key)}: A {a[key]}, B {b[key]}")
    return problems


def brush_planes(bsp):
    """each brush as (contents, its planes as (normal, dist) facing out of it)"""
    return [(brush.contents, [bsp.record("planes", s.planenum, "plane of brush side")[:2]
                              for s in bsp.brush_sides(brush)]) for brush in bsp.brushes]


def distances(point, planes):
    return [n[0] * point[0] + n[1] * point[1] + n[2] * point[2] - dist for n, dist in planes]


def near_brush_surface(point, brushes):
    """whether point is within NEAR units of a brush's surface (inside the brush grown by NEAR, and within NEAR of
    one of its planes)"""
    for _, planes in brushes:
        d = distances(point, planes)
        if d and max(d) <= NEAR and any(abs(v) <= NEAR for v in d):
            return True
    return False


def brush_contents_at(point, brushes):
    """the contents of the brushes holding point (no side's plane in front of it), ORed"""
    contents = 0
    for c, planes in brushes:
        d = distances(point, planes)
        if d and max(d) <= 0:
            contents |= c
    return contents


def grid(bsp, count):
    """about count points: the centres of equal cubes filling the world model's bounds"""
    mins, maxs = bsp.world_bounds()
    size = [hi - lo for lo, hi in zip(mins, maxs)]
    step = max((size[0] * size[1] * size[2] / count) ** (1 / 3), 1.0)
    axes = [[lo + (i + 0.5) * step for i in range(max(int(s / step), 1))] for lo, s in zip(mins, size)]
    return [(x, y, z) for x in axes[0] for y in axes[1] for z in axes[2]]


def compare(a, b, points):
    report = Report()

    # brushes: A's contents-0 brushes are its hint and skip brushes
    a_brushes = Counter(brush.contents for brush in a.brushes)
    hint_skip_brushes = a_brushes.pop(0, 0)
    b_brushes = Counter(brush.contents for brush in b.brushes)
    trans_brushes = max(min(a_brushes[TRANS_A] - b_brushes[TRANS_A], b_brushes[TRANS_B] - a_brushes[TRANS_B]), 0)
    a_brushes[TRANS_A] -= trans_brushes
    a_brushes[TRANS_B] += trans_brushes
    report.check("brush contents (multiset)", multiset_problems(a_brushes, b_brushes, lambda c: f"0x{c:x}"))

    # leaves: the values with a clip bit apart
    a_leaves = {leaf.contents for leaf in a.leafs}
    b_leaves = {leaf.contents for leaf in b.leafs}
    clip_leaves = {c for c in a_leaves | b_leaves if c & CONTENTS_CLIP}
    a_leaves -= clip_leaves
    b_leaves -= clip_leaves
    trans_leaf = TRANS_A in a_leaves - b_leaves and TRANS_B in b_leaves
    if trans_leaf:
        a_leaves.remove(TRANS_A)
    report.check("leaf contents (set)", [f"only in {name}: {hex_set(values)}" for name, values in
                                         (("A", a_leaves - b_leaves), ("B", b_leaves - a_leaves)) if values])

    # texinfo: A's hint and skip texinfos, and B's texinfos only clip brush sides use, apart
    a_texinfo = {texinfo_key(t) for t in a.texinfo}
    hint_skip_texinfo = {k for k in a_texinfo if k[0] & SURF_HINT_SKIP}
    a_texinfo -= hint_skip_texinfo
    used = {f.texinfo for f in b.faces}
    clip_only = set()
    for brush in b.brushes:
        sides = {s.texinfo for s in b.brush_sides(brush)}
        (clip_only if brush.contents & CONTENTS_CLIP else used).update(sides)
    clip_only = {texinfo_key(b.texinfo_of(i)) for i in clip_only - used - {-1}}
    b_texinfo = {texinfo_key(t) for t in b.texinfo}
    clip_texinfo = clip_only - a_texinfo
    b_texinfo -= clip_texinfo
    report.check("texinfo (flags, value, name) set",
                 [f"only in A: {show_texinfo(k)}" for k in sorted(a_texinfo - b_texinfo)] +
                 [f"only in B: {show_texinfo(k)}" for k in sorted(b_texinfo - a_texinfo)])

    clip_sides_a = sum(1 for brush in a.brushes if brush.contents & CONTENTS_CLIP
                       for s in a.brush_sides(brush) if s.texinfo == -1)
    report.known("hint and skip brushes", f"A has {hint_skip_brushes} contents-0 brushes and "
                 f"{len(hint_skip_texinfo)} hint or skip texinfos, left out")
    report.known("clip-side texinfo", f"A has {clip_sides_a} clip brush sides with texinfo -1; "
                 f"{len(clip_texinfo)} texinfos only B's clip brush sides use, left out")

    faces = [f"{name}: face {i} has {show_texinfo(texinfo_key(t))}" for name, bsp in (("A", a), ("B", b))
             for i, t in enumerate(bsp.texinfo_of(f.texinfo) for f in bsp.faces) if t and t.flags & SURF_HINT_SKIP]
    report.check("no hint or skip face", faces)

    # the contents at the grid points: of the leaf holding each, and of the brushes holding it
    a_brush_planes, b_brush_planes = brush_planes(a), brush_planes(b)
    near = a_brush_planes + b_brush_planes
    differ, brushes_differ, near_points, tolerated, clip_points, trans_points, empty = [], [], 0, 0, 0, 0, []
    for p in points:
        if near_brush_surface(p, near):
            near_points += 1
            if a.point_contents(*p) != b.point_contents(*p):
                tolerated += 1
            continue
        ca, cb = a.point_contents(*p), b.point_contents(*p)
        ba, bb = brush_contents_at(p, a_brush_planes), brush_contents_at(p, b_brush_planes)
        if (ca, cb) == (TRANS_A, TRANS_B) and (ba, bb) == (TRANS_A, TRANS_B):
            trans_points += 1
            continue
        if ba != bb:
            brushes_differ.append(f"{p}: A 0x{ba:x}, B 0x{bb:x}")
        if ca != cb:
            if (ca ^ cb) & ~CLIP_LEAF == 0 and ba == bb:
                clip_points += 1
                if cb == 0:
                    empty.append(p)
            else:
                differ.append(f"{p}: A 0x{ca:x}, B 0x{cb:x}")
        elif ca == 0:
            empty.append(p)
    report.known("clip leaves", f"{len(clip_leaves)} leaf values with a clip bit and {clip_points} points whose leaf "
                 "contents differ only in the clip bits, left out")
    report.known("trans face order", f"A's 0x{TRANS_A:x} where B has 0x{TRANS_B:x}: brushes {trans_brushes}, "
                 f"points {trans_points}, leaf value {'yes' if trans_leaf else 'no'}; left out")
    report.check(f"point contents at {len(points)} points ({tolerated} within {NEAR:g} unit of a brush differ, "
                 "allowed)", differ)
    report.check(f"brush contents at the {len(points) - near_points} points away from a brush's surface",
                 brushes_differ)

    # visibility, one way: every pair of empty points A shows both ways, B shows
    if not a.visibility:
        print("not run    visibility: A has no visibility lump")
        return report.differences
    sample = empty[::max(len(empty) // PVS_POINTS, 1)][:PVS_POINTS]
    clusters = [(a.cluster(a.leaf_at(p)), b.cluster(b.leaf_at(p)), p) for p in sample]
    clusters = [c for c in clusters if c[0] >= 0 and c[1] >= 0]
    pairs = [(ca, cb, p, qa, qb, q) for ca, cb, p in clusters for qa, qb, q in clusters if a.visible(ca, qa)]
    one_way = sum(1 for ca, _, _, qa, _, _ in pairs if not a.visible(qa, ca))
    hidden = [f"{p} -> {q}: A shows (clusters {ca} -> {qa}), B hides (clusters {cb} -> {qb})"
              for ca, cb, p, qa, qb, q in pairs if a.visible(qa, ca) and not b.visible(cb, qb)]
    report.known("original vis one-way pairs", f"{one_way} pairs of points A shows only one way, left out")
    report.check(f"visibility: B shows what A shows ({len(clusters)} empty points, {len(clusters) ** 2} pairs)",
                 hidden)
    return report.differences


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("a", help="the map the original compilers made")
    parser.add_argument("b", help="the map kpc-bsp and kpc-vis made")
    parser.add_argument("--points", type=int, default=10000, help="about how many grid points (default 10000)")
    args = parser.parse_args()
    try:
        a, b = bspread.Bsp.read(args.a), bspread.Bsp.read(args.b)
        if not a.models or not b.models:
            raise bspread.BspError("a map with no models")
        differences = compare(a, b, grid(a, max(args.points, 1)))
    except bspread.BspError as e:
        print(f"parity: {e}", file=sys.stderr)
        return 2
    print(f"parity: {differences} comparisons differ")
    return 1 if differences else 0


if __name__ == "__main__":
    sys.exit(main())
