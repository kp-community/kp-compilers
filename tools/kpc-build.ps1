#Requires -Version 7.2
# Usage: tools/kpc-build.ps1 PRESET [GTEST_FILTER]
#
# Builds the CMake preset PRESET (every target in all: the libraries, tests and the kpc programs) and prints the number
# of distinct warning lines in the build output, kept in build\PRESET\build-output.log. Then runs
# build\PRESET\tests\tests.exe from build\PRESET, with --gtest_filter=GTEST_FILTER when given (a filter that selects no
# test is a failure); GTEST_FILTER "none" builds only. The pinned dependencies are fetched first by
# tools/kpc-fetch-deps.ps1, which does nothing when they are up to date; KPC_DEPS names their folder, default
# %LOCALAPPDATA%\kpc-deps. The MSVC x64 environment must be set already (cl, CMake and Ninja on PATH). Stops with an
# error on any failure.

$ErrorActionPreference = 'Stop'

if ($args.Count -lt 1 -or $args.Count -gt 2) {
    throw 'usage: tools/kpc-build.ps1 PRESET [GTEST_FILTER]'
}
$preset = $args[0]
$filter = if ($args.Count -eq 2) { $args[1] } else { '' }

if (-not $env:KPC_DEPS) {
    $env:KPC_DEPS = Join-Path $env:LOCALAPPDATA 'kpc-deps'
}

Push-Location (Join-Path $PSScriptRoot '..')
try {
    & (Join-Path $PSScriptRoot 'kpc-fetch-deps.ps1')

    cmake --preset $preset
    if ($LASTEXITCODE) {
        throw "kpc-build: ${preset}: cmake --preset failed"
    }

    # the build's output goes to the terminal and to the log
    $log = "build\$preset\build-output.log"
    cmake --build --preset $preset 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath $log
    $built = $LASTEXITCODE
    $warnings = @(Select-String -CaseSensitive -Path $log -Pattern ': warning[: ]|warning D[0-9]' |
        ForEach-Object Line | Sort-Object -Unique -CaseSensitive).Count
    Write-Host "kpc-build: ${preset}: $warnings distinct warning lines in the build output ($log)"
    if ($built) {
        throw "kpc-build: ${preset}: the build failed"
    }

    if ($filter -ne 'none') {
        Set-Location "build\$preset"
        # the tests' output goes to the terminal and is kept, for the number of tests that ran
        if ($filter) {
            & .\tests\tests.exe "--gtest_filter=$filter" | Tee-Object -Variable output
        }
        else {
            & .\tests\tests.exe | Tee-Object -Variable output
        }
        if ($LASTEXITCODE) {
            throw "kpc-build: ${preset}: the tests failed"
        }
        if ($filter -and -not ($output -match '^\[==========\] [1-9][0-9]* tests? from .* ran\.')) {
            throw "kpc-build: ${preset}: the test filter $filter selected no test"
        }
    }
}
finally {
    Pop-Location
}
