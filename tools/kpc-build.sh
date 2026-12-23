#!/bin/sh
# Usage: tools/kpc-build.sh PRESET [GTEST_FILTER]
#
# Builds the CMake preset PRESET (every target in all: the libraries, tests and the kpc programs) and prints the number
# of warning lines in the build output, kept in build/PRESET/build-output.log. Then runs build/PRESET/tests/tests from
# build/PRESET, with --gtest_filter=GTEST_FILTER when given; GTEST_FILTER "none" builds only. The pinned dependencies are
# fetched first by tools/kpc-fetch-deps.sh, which does nothing when they are up to date; KPC_DEPS names their folder,
# default ~/.cache/kpc-deps. Exits non-zero on any failure.

set -eu

if [ "$#" -lt 1 ] || [ "$#" -gt 2 ]; then
    echo "usage: tools/kpc-build.sh PRESET [GTEST_FILTER]" >&2
    exit 2
fi
preset=$1
filter=${2:-}

cd "$(dirname "$0")/.."
KPC_DEPS="${KPC_DEPS:-$HOME/.cache/kpc-deps}"
export KPC_DEPS
tools/kpc-fetch-deps.sh

cmake --preset "$preset"

# the build's output goes to the terminal and to the log; its exit status through a file, as sh has no pipefail
log="build/$preset/build-output.log"
status="build/$preset/build-output.status"
{
    cmake --build --preset "$preset" 2>&1 && echo 0 > "$status" || echo 1 > "$status"
} | tee "$log"
built=$(cat "$status")
rm -f "$status"
warnings=$(grep -c -E ': warning |warning C[0-9]|warning LNK|warning D[0-9]|: warning:' "$log" || true)
echo "kpc-build: $preset: $warnings warning lines in the build output ($log)"
if [ "$built" -ne 0 ]; then
    echo "kpc-build: $preset: the build failed" >&2
    exit 1
fi

if [ "$filter" = none ]; then
    exit 0
fi
if [ "$preset" = linux-asan ]; then
    # leaks are not checked, as upstream's build script
    ASAN_OPTIONS=detect_leaks=0
    UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
    export ASAN_OPTIONS UBSAN_OPTIONS
fi
cd "build/$preset"
if [ -n "$filter" ]; then
    ./tests/tests --gtest_filter="$filter"
else
    ./tests/tests
fi
