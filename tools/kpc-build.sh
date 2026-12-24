#!/bin/sh
# Usage: tools/kpc-build.sh PRESET [GTEST_FILTER]
#
# Builds the CMake preset PRESET (every target in all: the libraries, tests and the kpc programs) and prints the number
# of distinct warning lines in the build output, kept in build/PRESET/build-output.log. Then runs
# build/PRESET/tests/tests from build/PRESET, with --gtest_filter=GTEST_FILTER when given (a filter that selects no test
# is a failure); GTEST_FILTER "none" builds only. The pinned dependencies are fetched first by tools/kpc-fetch-deps.sh,
# which does nothing when they are up to date; KPC_DEPS names their folder, default ~/.cache/kpc-deps. Exits non-zero on
# any failure.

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

cmake --preset "$preset" || { echo "kpc-build: $preset: cmake --preset failed" >&2; exit 1; }

# the build's output goes to the terminal and to the log; its exit status through a file, as sh has no pipefail
log="build/$preset/build-output.log"
status="build/$preset/build-output.status"
{
    cmake --build --preset "$preset" 2>&1 && echo 0 > "$status" || echo 1 > "$status"
} | tee "$log"
built=$(cat "$status")
rm -f "$status"
warnings=$(grep -E ': warning[: ]|warning D[0-9]' "$log" | sort -u | wc -l)
echo "kpc-build: $preset: $warnings distinct warning lines in the build output ($log)"
if [ "$built" -ne 0 ]; then
    echo "kpc-build: $preset: the build failed" >&2
    exit 1
fi

if [ "$filter" = none ]; then
    exit 0
fi
if [ "$preset" = linux-asan ]; then
    # leaks are not checked, as upstream's build script; UndefinedBehaviorSanitizer stops at the first report, except
    # one check in each of three of upstream's files, for what the tests reach there: the virtual call in
    # setting_vec3's constructor, mapface_t's uninitialised bool copied while a brush face is parsed, and the memcpy
    # of empty vectors in CreateGeometry
    supp="$(pwd)/build/$preset/ubsan.supp"
    printf '%s\n' 'vptr:common/settings.cc' 'bool:include/qbsp/map.hh' \
        'nonnull-attribute:light/trace_embree.cc' > "$supp"
    ASAN_OPTIONS=detect_leaks=0
    UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1:suppressions=$supp
    export ASAN_OPTIONS UBSAN_OPTIONS
fi
cd "build/$preset"
set --
if [ -n "$filter" ]; then
    set -- --gtest_filter="$filter"
fi
# the tests' output goes to the terminal and to a log, for the number of tests that ran
{
    ./tests/tests "$@" && echo 0 > tests-output.status || echo 1 > tests-output.status
} | tee tests-output.log
tested=$(cat tests-output.status)
rm -f tests-output.status
if [ "$tested" -ne 0 ]; then
    echo "kpc-build: $preset: the tests failed" >&2
    exit 1
fi
if [ -n "$filter" ] && ! grep -Eq '^\[==========\] [1-9][0-9]* tests? from .* ran\.' tests-output.log; then
    echo "kpc-build: $preset: the test filter $filter selected no test" >&2
    exit 1
fi
