"""Loads compiled maps (IBSP or QBSP) with the Kingpin engine's own loader programs and checks what they report against
bspread:

    python -I tests/kingpin/tools/engine_check.py --engine-bin DIR --maps DIR --out DIR [--grid 32]

--engine-bin holds kploader (the renderer's map loader) and kpcmodel (the collision map), built from the engine's
tests/loaders at the commit KPC_ENGINE_COMMIT names (cmake/kpc_pins.cmake), or, for QBSP maps, at a commit whose loaders
read both layouts. Every .bsp directly in --maps is one map; its name (the file name without .bsp) is letters, digits, _
and - only. --out is a new or empty folder, or one this tool wrote (which it empties first). The maps are laid out there
as the engine's loader tests lay out their cases: OUT/game/main/maps/NAME.bsp, the manifest OUT/cases.txt with a map
case for kploader and a ctrace case for kpcmodel, and beside each map the queries file NAME.queries: the collision map's
counts, then CM_PointContents at every point of a GRID-unit grid over the world model's bounds and at the centre of
every leaf.

A map passes when both programs take it (verdict=ok), every count they report equals bspread's, the clusters and areas
of the leaves are bspread's, and every point's contents equal bspread's point_contents. Prints one row per map (with its
layout) and the differences under it; exit 1 when a map fails, 2 when the check cannot run.
"""
import argparse
import math
import os
import re
import shutil
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bspread  # noqa: E402

NAME = re.compile(r"[A-Za-z0-9_-]{1,40}\Z")
FIELD = re.compile(r'(\w+)=("[^"]*"|\S*)')
TIMEOUT = 1800          # seconds a loader program may take for all the maps
MAX_POINTS = 2_000_000  # grid points of one map
SHOWN = 8               # differences printed for each map

# kploader's counts (tests/loaders/ref.c, Map_Report) and the bspread lump each is the record or byte count of
REF_COUNTS = {"numvertexes": "vertexes", "numedges": "edges", "numsurfedges": "surfedges", "numplanes": "planes",
              "numtexinfo": "texinfo", "numsurfaces": "faces", "nummarksurfaces": "leaffaces", "numnodes": "nodes",
              "numsubmodels": "models", "lightsize": "lighting", "vissize": "visibility", "numleafs": "leafs"}


def palette_pcx():
    """pics/colormap.pcx, which the renderer reads when it starts: 256 x 1 pixels, a grey palette"""
    header = struct.pack("<4B6H48sBBHH58s", 10, 5, 1, 8, 0, 0, 255, 0, 72, 72, bytes(48), 0, 1, 256, 1, bytes(58))
    # run-length coded: a byte of 0xc0 or more is written as a run of one
    pixels = b"".join(bytes((0xc1, i)) if i >= 0xc0 else bytes((i,)) for i in range(256))
    return header + pixels + b"\x0c" + bytes(i for i in range(256) for _ in range(3))


def stop(message):
    print(f"engine_check: {message}", file=sys.stderr)
    sys.exit(2)


def program(bin_dir, name):
    path = os.path.join(bin_dir, name + (".exe" if os.name == "nt" else ""))
    if not os.path.isfile(path):
        stop(f"no {path}")
    return path


def inside(path, folder):
    """whether path is folder or inside it"""
    try:
        return os.path.commonpath([path, folder]) == folder
    except ValueError:      # on another drive
        return False


def number(v):
    """a coordinate as a decimal the engine reads back as the same single-precision value"""
    return str(int(v)) if v == int(v) else repr(v)


def grid_points(bsp, step):
    """the points of a step-unit grid over the world model's bounds, on multiples of step"""
    mins, maxs = bsp.world_bounds()
    first = [math.floor(lo / step) for lo in mins]
    counts = [math.ceil(hi / step) - f + 1 for f, hi in zip(first, maxs)]
    if counts[0] * counts[1] * counts[2] > MAX_POINTS:
        raise bspread.BspError(f"{bsp.name}: more than {MAX_POINTS} grid points; give a larger --grid")
    axes = [range(f * step, (f + n) * step, step) for f, n in zip(first, counts)]
    return [(x, y, z) for x in axes[0] for y in axes[1] for z in axes[2]]


def leaf_centres(bsp):
    return [tuple((lo + hi) / 2 for lo, hi in zip(leaf.mins, leaf.maxs)) for leaf in bsp.leafs]


def expected_ref(bsp):
    """what kploader's map case must report"""
    fields = {key: str(bsp.count(lump)) for key, lump in REF_COUNTS.items()}
    fields["numclusters"] = str(bsp.numclusters)
    fields["leafclusters"] = ",".join(str(leaf.cluster) for leaf in bsp.leafs) or "-"
    fields["leafareas"] = ",".join(str(leaf.area) for leaf in bsp.leafs) or "-"
    return fields


def expected_counts(bsp):
    """what kpcmodel's counts query must answer: clusters is one more than the highest leaf cluster"""
    return {"clusters": str(max([leaf.cluster + 1 for leaf in bsp.leafs] + [0])), "models": str(len(bsp.models)),
            "entlen": str(len(bsp.entity_bytes)), "entsha": bsp.entity_sha()[:16], "texinfo": str(len(bsp.texinfo))}


def fields_of(text):
    return {k: v.strip('"') for k, v in FIELD.findall(text)}


def read_results(path):
    """the result lines (name -> fields) and the answer lines (name -> {query number: text}) of a results file"""
    results, answers = {}, {}
    if not os.path.isfile(path):
        return results, answers
    with open(path, encoding="latin-1") as f:
        for line in f:
            words = line.rstrip("\n").split(" ", 3)
            if words[0] == "result" and len(words) > 2:
                results[words[1]] = fields_of(line)
            elif words[0] == "answer" and len(words) == 4 and words[2].isdigit():
                answers.setdefault(words[1], {})[int(words[2])] = words[3]
    return results, answers


def run(cmd, cwd, log):
    with open(log, "w", encoding="utf-8", errors="replace") as out:
        try:
            return subprocess.run(cmd, cwd=cwd, stdout=out, stderr=subprocess.STDOUT, timeout=TIMEOUT).returncode
        except subprocess.TimeoutExpired:
            out.write(f"\nengine_check: stopped after {TIMEOUT} s\n")
            return "timeout"


def compare(what, got, want, problems):
    for key, value in want.items():
        if got.get(key) != value:
            shown = got.get(key, "(missing)")
            problems.append(f"{what} {key}={shown[:60]}, bspread {value[:60]}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--engine-bin", required=True, help="the folder holding kploader and kpcmodel")
    parser.add_argument("--maps", required=True, help="the folder whose .bsp files are checked")
    parser.add_argument("--out", required=True, help="the cases folder: new, empty, or one this tool wrote")
    parser.add_argument("--grid", type=int, default=32, help="the grid step in units (default 32)")
    args = parser.parse_args()
    if args.grid < 1:
        stop("--grid must be at least 1")
    kploader, kpcmodel = program(args.engine_bin, "kploader"), program(args.engine_bin, "kpcmodel")

    names = sorted(f[:-4] for f in os.listdir(args.maps) if f.lower().endswith(".bsp"))
    if not names:
        stop(f"no .bsp in {args.maps}")
    for name in names:
        if not NAME.match(name):
            stop(f"{name}.bsp: name a map with letters, digits, _ and - (at most 40)")

    # only a folder this tool wrote (it holds cases.txt) is emptied
    out, maps = os.path.realpath(args.out), os.path.realpath(args.maps)
    if inside(maps, out):
        stop(f"--maps {args.maps} is --out or inside it")
    if os.path.isdir(out) and os.listdir(out) and not os.path.isfile(os.path.join(out, "cases.txt")):
        stop(f"--out {args.out} holds files and no cases.txt: give an empty or new folder")
    shutil.rmtree(out, ignore_errors=True)
    maps_dir = os.path.join(out, "game", "main", "maps")
    os.makedirs(maps_dir)
    os.makedirs(os.path.join(out, "home"))
    os.makedirs(os.path.join(out, "game", "main", "pics"))
    with open(os.path.join(out, "game", "main", "pics", "colormap.pcx"), "wb") as f:
        f.write(palette_pcx())

    problems, points, bsps = {}, {}, {}
    manifest = ["loadercases 1"]
    for name in names:
        problems[name] = []
        source = os.path.join(args.maps, name + ".bsp")
        shutil.copyfile(source, os.path.join(maps_dir, name + ".bsp"))
        try:
            bsp = bspread.Bsp.read(source)
            points[name] = grid_points(bsp, args.grid) + leaf_centres(bsp)
            # bspread first: a map it refuses is not given to the engine
            contents = [bsp.point_contents(*p) for p in points[name]]
        except bspread.BspError as e:
            problems[name].append(f"bspread: {e}")
            continue
        bsps[name] = (bsp, contents)
        with open(os.path.join(maps_dir, name + ".queries"), "w", newline="\n") as f:
            f.write("load .\ncounts\n")
            f.writelines(f"point {','.join(number(v) for v in p)} head=world\n" for p in points[name])
        manifest.append(f"case {name} side=ref loader=map file=maps/{name}.bsp group=kpc")
        manifest.append(f"case {name} side=engine loader=ctrace file=maps/{name}.bsp group=kpc")
    with open(os.path.join(out, "cases.txt"), "w", newline="\n") as f:
        f.write("\n".join(manifest) + "\n")

    ref_out, cm_out = os.path.join(out, "results-kploader.txt"), os.path.join(out, "results-kpcmodel.txt")
    ref_rc = run([kploader, "--cases", out, "--out", ref_out], out, os.path.join(out, "kploader.log"))
    cm_rc = run([kpcmodel, "--loader-cases", os.path.join(out, "cases.txt"), "--loader-out", cm_out],
                os.path.join(out, "game"), os.path.join(out, "kpcmodel.log"))
    ref_results, _ = read_results(ref_out)
    cm_results, cm_answers = read_results(cm_out)

    rows = []
    for name in names:
        p = problems[name]
        ref, cm = ref_results.get(name, {}), cm_results.get(name, {})
        point_text, layout = "-", "-"
        if name in bsps:
            bsp, contents = bsps[name]
            layout = bsp.layout
            for what, result, rc in (("kploader", ref, ref_rc), ("kpcmodel", cm, cm_rc)):
                if result.get("verdict") != "ok":
                    p.append(f"{what}: verdict={result.get('verdict', '(none)')} {result.get('msg', '')} "
                             f"(exit {rc}, log {what}.log)")
            if ref.get("verdict") == "ok":
                compare("kploader", ref, expected_ref(bsp), p)
            answers = cm_answers.get(name, {})
            if cm.get("verdict") == "ok":
                if not answers.get(0, "").startswith("load ok"):
                    p.append(f"kpcmodel load: {answers.get(0, '(no answer)')}")
                compare("kpcmodel counts", fields_of(answers.get(1, "")), expected_counts(bsp), p)
                wrong = 0
                for i, (point, want) in enumerate(zip(points[name], contents)):
                    got = fields_of(answers.get(2 + i, "")).get("ct")
                    if got is None or int(got, 16) != want:
                        wrong += 1
                        if wrong <= SHOWN:
                            p.append(f"point {point}: kpcmodel {got}, bspread {want:x}")
                point_text = f"{len(points[name]) - wrong}/{len(points[name])}"
        rows.append((name, layout, ref.get("verdict", "-"), cm.get("verdict", "-"), point_text,
                     "ok" if not p else "FAIL"))

    heading = ("map", "layout", "kploader", "kpcmodel", "points", "result")
    widths = [max(len(r[i]) for r in rows + [heading]) for i in range(len(heading))]
    print("  ".join(h.ljust(w) for h, w in zip(heading, widths)))
    for row in rows:
        print("  ".join(v.ljust(w) for v, w in zip(row, widths)))
        for line in problems[row[0]][:2 * SHOWN]:
            print(f"    {line}")
    failed = sum(1 for r in rows if r[-1] != "ok")
    print(f"engine_check: {len(rows) - failed} of {len(rows)} maps pass ({out})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
