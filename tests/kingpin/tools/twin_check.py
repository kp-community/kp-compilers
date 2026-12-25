"""Checks that each QBSP map is the lossless twin of the IBSP compile of the same map, with the Kingpin engine's own
test of that (tests/loaders/formats/bsp.py, lossless):

    python twin_check.py --engine-src DIR --ibsp DIR --qbsp DIR

--engine-src is the engine's source at the commit that reads both layouts (its tests folder is imported; run this in
a Python with the packages of the engine's tests/requirements.txt). Every NAME.bsp present in both --ibsp and --qbsp
is one pair: bspread reads both, the --ibsp file as IBSP and the --qbsp file as QBSP, and lossless() finds nothing
between them (the seven widened lumps hold the same values, and the QBSP file narrowed back builds the IBSP file byte
for byte). A BSPX directory after the lumps holds file offsets, which differ between the layouts: the two files' BSPX
lumps must be the same by name and content, and lossless() is given each file up to the end of its lumps. A NAME.bsp
in only one of the folders is a failed pair.

Prints one row per pair and the problems under it; exit 1 when a pair fails, 2 when the check cannot run.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bspread  # noqa: E402

SHOWN = 8   # problems printed for each pair


def stop(message):
    print(f"twin_check: {message}", file=sys.stderr)
    sys.exit(2)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--engine-src", required=True, help="the engine's source folder (its tests folder is imported)")
    parser.add_argument("--ibsp", required=True, help="the folder of the IBSP compiles")
    parser.add_argument("--qbsp", required=True, help="the folder of the QBSP compiles")
    args = parser.parse_args()
    for flag, folder in (("--ibsp", args.ibsp), ("--qbsp", args.qbsp)):
        if not os.path.isdir(folder):
            stop(f"{flag} {folder} is not a folder")
    tests = os.path.join(args.engine_src, "tests")
    if not os.path.isfile(os.path.join(tests, "loaders", "formats", "bsp.py")):
        stop(f"--engine-src {args.engine_src} has no tests/loaders/formats/bsp.py")
    sys.path.insert(0, tests)
    try:
        from loaders.formats.bsp import lossless
    except ImportError as e:
        stop(f"cannot import loaders.formats.bsp from {tests}: {e}")

    def maps(folder):
        return {f[:-4] for f in os.listdir(folder) if f.lower().endswith(".bsp")}

    ibsp, qbsp = maps(args.ibsp), maps(args.qbsp)
    names = sorted(ibsp | qbsp)
    if not ibsp & qbsp:
        stop(f"no NAME.bsp in both {args.ibsp} and {args.qbsp}")

    rows, problems = [], {}
    for name in names:
        p = problems[name] = []
        if name not in ibsp or name not in qbsp:
            p.append(f"{name}.bsp is only in {args.ibsp if name in ibsp else args.qbsp}")
            rows.append((name, "FAIL"))
            continue
        files, bspx = {}, {}
        # bspread first: lossless() is given only two maps it reads, of the right layouts
        for layout, folder in (("IBSP", args.ibsp), ("QBSP", args.qbsp)):
            path = os.path.join(folder, name + ".bsp")
            try:
                bsp = bspread.Bsp.read(path)
            except bspread.BspError as e:
                p.append(f"bspread: {e}")
                continue
            if bsp.layout != layout:
                p.append(f"{path}: {bsp.layout}, not {layout}")
            if bsp.bspx_damaged:
                p.append(f"{path}: its BSPX directory is damaged")
            bspx[layout] = bsp.bspx
            end = max([bspread.HEADER.size] + [offset + length for offset, length in bsp.lumps.values()])
            with open(path, "rb") as f:
                files[layout] = f.read()[:end]
        if not p and bspx["IBSP"] != bspx["QBSP"]:
            p.append(f"the BSPX lumps differ: {sorted(bspx['IBSP'])} and {sorted(bspx['QBSP'])}")
        if not p:
            p += lossless(files["IBSP"], files["QBSP"])
        rows.append((name, "ok" if not p else "FAIL"))

    width = max(len(r[0]) for r in rows + [("map", "")])
    print(f"{'map'.ljust(width)}  result")
    for name, result in rows:
        print(f"{name.ljust(width)}  {result}")
        for line in problems[name][:SHOWN]:
            print(f"    {line}")
    failed = sum(1 for r in rows if r[1] != "ok")
    print(f"twin_check: {len(rows) - failed} of {len(rows)} pairs are lossless twins")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
