"""Checks what this fork adds on top of upstream for words, paths and trailers that must not be published.

Usage: python3 tools/kpc-scrub.py [--self-test]

Reads KPC_UPSTREAM_COMMIT from cmake/kpc_pins.cmake, then checks every line added in "git diff
KPC_UPSTREAM_COMMIT..HEAD" and the message of every commit in "git rev-list HEAD ^KPC_UPSTREAM_COMMIT", merges
included. Prints one line per finding and exits 1 if there is any; exits 2 if the pin is not an ancestor of HEAD. A
merge of upstream moves the pin to the merged commit in the merge commit itself. --self-test checks each pattern
against its built-in examples, and the diff reader against its own, without running git.
"""
import re
import subprocess
import sys
from pathlib import Path
from typing import NamedTuple

ROOT = Path(__file__).resolve().parent.parent
PINS = ROOT / "cmake" / "kpc_pins.cmake"
PIN = re.compile(r'^set\(KPC_UPSTREAM_COMMIT "([0-9a-f]{40})"\)$', re.M)

# Exempt from the rules marked contributing_ok: it states what the project's sources are and what is never used.
CONTRIBUTING = "CONTRIBUTING.md"

# In the examples below "~" splits a word; the self-test removes it. This file is scanned like every other file: the
# split, and the bracketed letter in each word pattern, keep it from matching itself.
BREAK = "~"


class Rule(NamedTuple):
    pattern: str            # case-insensitive
    reason: str
    messages_only: bool     # True: commit messages only; False: added lines and commit messages
    contributing_ok: bool   # True: CONTRIBUTING.md may contain it
    example: str            # must match
    near_miss: str          # must not match


RULES = [
    Rule(r"^\s*(?:[a-z]+-)+(?:by|session|id)\s*:", "commit trailer", True, False,
         "Co-Authored-By: someone <someone@example.org>", "Reviewed by the team: no change"),
    Rule(r"decom[p]il", "method word: say what the code does", False, True,
         "decom~piled from", "decompressed from"),
    Rule(r"disassem[b]l", "method word: say what the code does", False, True,
         "disassem~bly of", "assembly of"),
    Rule(r"\bghi[d]ra\b", "method word: say what the code does", False, True,
         "ghi~dra project", "ghidras"),
    Rule(r"\bdisa[s]m\b", "method word: say what the code does", False, True,
         "disa~sm listing", "disarm"),
    Rule(r"\b(?:FUN|sub|DAT|LAB|PTR|unk)_[0-9a-f]{6,8}\b", "address-named symbol", False, False,
         "FUN_~0040a1b2", "sub_total"),
    Rule(r"\bbl[a]ck[\s_-]?box", "method word: say what the code does", False, True,
         "bla~ck-box run", "a black, boxy look"),
    Rule(r"\bkp[\s_-]?t[o]ols", "excluded source", False, True,
         "kpt~ools-220", "kpc tools"),
    Rule(r"bla[r]ghrad", "excluded source", False, True,
         "blar~ghrad's lights", "arghrad.txt"),
    Rule(r"\bkingpin[\s_-]?s[d]k\b", "excluded source", False, True,
         "Kingpin S~DK", "kingpin sdl2"),
    Rule(r"\bkp[-_]s[c]ratch\b", "private path", False, False,
         "kp-scr~atch/notes", "kp-scr~atchpad"),
    Rule(r"\bkp[-_]d[a]ta\b", "private path", False, False,
         "kp-da~ta/corpus", "kp-da~tabase"),
    Rule(r"(?:\b[a-z]:|/mnt/[a-z])[\\/]+(?:users|src|games)\b", "private path", False, False,
         "C:~\\Users\\someone", "http://src.example.org"),
    Rule(r"\bstage[\s_-]*\d", "process word", True, False,
         "stage 2 build", "staged 2 files"),
    Rule(r"\btrack[\s_-]*\d", "process word", True, False,
         "track 3 work", "tracks 3 lights"),
    Rule(r"\bwave[\s_-]*\d", "process word", True, False,
         "wave-1 merge", "waves 1 and 2"),
    Rule(r"\bbyte[\s_-]?identical", "say what the code does", True, False,
         "byte-identical output", "identical bytes"),
    Rule(r"\bdescri(?:bed|ptions?)\b", "say what the code does", True, False,
         "as described", "it describes"),
    Rule(r"\bplaceholder", "say what the code does", True, False,
         "a placeholder value", "a place holder"),
]
COMPILED = [(re.compile(rule.pattern, re.I), rule) for rule in RULES]


def findings(text, path=None):
    """Yield (matched text, rule) for one line: an added line of the file at path, or a line of a commit message."""
    for regex, rule in COMPILED:
        if path is not None and (rule.messages_only or (rule.contributing_ok and path == CONTRIBUTING)):
            continue
        m = regex.search(text)
        if m:
            yield m.group(0), rule


def added_lines(diff):
    """Yield (path, line number, text) for every line a "git diff -U0" output adds. A file header is read only between
    hunks, whose lengths come from their @@ lines, so an added line that starts with "++ " is not taken for one."""
    path, number, removed, added = None, 0, 0, 0
    for line in diff.splitlines():
        if removed or added:
            if line.startswith("+"):
                if path:
                    yield path, number, line[1:]
                number += 1
                added -= 1
            elif line.startswith("-"):
                removed -= 1
            continue    # "\ No newline at end of file"
        if line.startswith("+++ "):
            name = line[4:].strip('"')
            path = name[2:] if name.startswith("b/") else None
        elif line.startswith("@@"):
            m = re.match(r"@@ -\d+(?:,(\d+))? \+(\d+)(?:,(\d+))? @@", line)
            if m:
                removed, number, added = int(m.group(1) or 1), int(m.group(2)), int(m.group(3) or 1)


def fail(message):
    print(f"kpc-scrub: {message}", file=sys.stderr)
    sys.exit(2)


def git(*args):
    result = subprocess.run(["git", "-C", str(ROOT), "-c", "core.quotepath=off", *args], capture_output=True)
    if result.returncode != 0:
        fail(f"git {' '.join(args)} failed: {result.stderr.decode('utf-8', 'replace').strip()}")
    return result.stdout.decode("utf-8", "replace")


def scan():
    try:
        m = PIN.search(PINS.read_text(encoding="utf-8"))
    except OSError as e:
        fail(f"cannot read {PINS}: {e}")
    if not m:
        fail(f"{PINS} lacks KPC_UPSTREAM_COMMIT (40 lower-case hex digits)")
    pin = m.group(1)
    if subprocess.run(["git", "-C", str(ROOT), "merge-base", "--is-ancestor", pin, "HEAD"]).returncode:
        fail("KPC_UPSTREAM_COMMIT is not an ancestor of HEAD")

    found = []
    diff = git("diff", "-U0", "--no-color", "--no-ext-diff", "--no-textconv", "--no-renames", "--src-prefix=a/",
               "--dst-prefix=b/", f"{pin}..HEAD")
    for path, number, text in added_lines(diff):
        for matched, rule in findings(text, path):
            found.append(f"{path}:{number}: matched '{matched}' ({rule.reason})")
    # the commits of "git rev-list HEAD ^pin", merges included, each record "<sha>\n<message>", records split by NUL
    for record in git("log", "-z", "--format=%H%n%B", "HEAD", f"^{pin}").split("\0"):
        sha, _, message = record.partition("\n")
        for line in message.splitlines():
            for matched, rule in findings(line):
                found.append(f"commit {sha}: matched '{matched}' ({rule.reason})")

    for finding in found:
        print(finding)
    return 1 if found else 0


def self_test():
    failures = []
    for rule in RULES:
        example = rule.example.replace(BREAK, "")
        near_miss = rule.near_miss.replace(BREAK, "")
        cases = [(example, None, True), (near_miss, None, False),
                 (example, "qbsp/map.cc", not rule.messages_only),
                 (example, CONTRIBUTING, not rule.messages_only and not rule.contributing_ok)]
        for text, path, expected in cases:
            if any(r is rule for _, r in findings(text, path)) != expected:
                where = f" in {path}" if path else ""
                failures.append(f"{rule.pattern}: {'misses' if expected else 'matches'} '{text}'{where}")

    diff = ("diff --git a/qbsp/map.cc b/qbsp/map.cc\n--- a/qbsp/map.cc\n+++ b/qbsp/map.cc\n@@ -10,0 +11,2 @@ void f()\n"
            "+int a;\n+int b;\n@@ -20 +22 @@\n-old\n+int c;\n"
            "diff --git a/x.md b/x.md\n--- a/x.md\n+++ b/x.md\n@@ -1,2 +1,3 @@\n--- old rule\n-old\n"
            "+ok\n+++ list item\n+after\n\\ No newline at end of file\n"
            "diff --git a/gone.txt b/gone.txt\n--- a/gone.txt\n+++ /dev/null\n@@ -1 +0,0 @@\n-gone\n")
    expected = [("qbsp/map.cc", 11, "int a;"), ("qbsp/map.cc", 12, "int b;"), ("qbsp/map.cc", 22, "int c;"),
                ("x.md", 1, "ok"), ("x.md", 2, "++ list item"), ("x.md", 3, "after")]
    if list(added_lines(diff)) != expected:
        failures.append(f"added_lines: {list(added_lines(diff))} instead of {expected}")

    for failure in failures:
        print(f"self-test: {failure}")
    print(f"self-test: {len(RULES)} rules, {len(failures)} failure(s)")
    return 1 if failures else 0


def main():
    sys.stdout.reconfigure(errors="backslashreplace")
    if sys.argv[1:] == ["--self-test"]:
        return self_test()
    if sys.argv[1:]:
        print("usage: python3 tools/kpc-scrub.py [--self-test]", file=sys.stderr)
        return 2
    return scan()


if __name__ == "__main__":
    sys.exit(main())
