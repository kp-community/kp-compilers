# Usage: tools/kpc-fetch-deps.ps1 (no arguments; KPC_DEPS names the folder, default %LOCALAPPDATA%\kpc-deps)
#
# Downloads the Windows x64 Embree and oneTBB archives pinned in cmake/kpc_pins.cmake, checks each one's SHA-256 and
# unpacks it to KPC_DEPS\embree and KPC_DEPS\tbb. A stamp file beside each folder names the version and checksum
# unpacked there; a dependency whose stamp matches the pins is left as it is.

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

if ($args.Count -ne 0) {
    throw 'usage: tools/kpc-fetch-deps.ps1 (no arguments)'
}

$pins = @{}
foreach ($line in Get-Content (Join-Path $PSScriptRoot '..\cmake\kpc_pins.cmake')) {
    if ($line -match '^set\((KPC_[A-Z0-9_]+) "([^"]*)"\)$') {
        $pins[$Matches[1]] = $Matches[2]
    }
}

$deps = if ($env:KPC_DEPS) { $env:KPC_DEPS } else { Join-Path $env:LOCALAPPDATA 'kpc-deps' }
New-Item -ItemType Directory -Force $deps | Out-Null

function Get-Dependency([string]$name, [string]$version, [string]$url, [string]$sha256) {
    if (-not ($version -and $url -and $sha256)) {
        throw "cmake/kpc_pins.cmake lacks the version, URL or SHA-256 of $name"
    }
    $target = Join-Path $deps $name
    $stamp = Join-Path $deps "$name.stamp"
    $expected = "$name $version $sha256"
    if ((Test-Path $target) -and (Test-Path $stamp) -and ((Get-Content -Raw $stamp).Trim() -eq $expected)) {
        Write-Host "$name ${version}: up to date in $target"
        return
    }

    # The archive and its contents each go into a new, empty folder; nothing in them is run.
    $download = Join-Path $deps "download-$name"
    $unpack = Join-Path $deps "unpack-$name"
    foreach ($dir in $download, $unpack) {
        if (Test-Path $dir) {
            Remove-Item -Recurse -Force $dir
        }
        New-Item -ItemType Directory $dir | Out-Null
    }

    $archive = Join-Path $download ([System.IO.Path]::GetFileName($url))
    Write-Host "$name ${version}: downloading $url"
    Invoke-WebRequest -Uri $url -OutFile $archive
    $actual = (Get-FileHash -Algorithm SHA256 $archive).Hash.ToLowerInvariant()
    if ($actual -ne $sha256) {
        Remove-Item -Recurse -Force $download, $unpack
        throw "${name}: SHA-256 of $url is $actual, the pin is $sha256; the archive was deleted"
    }

    Expand-Archive -Path $archive -DestinationPath $unpack
    $root = $unpack
    $entries = @(Get-ChildItem -Force $unpack)
    if ($entries.Count -eq 1 -and $entries[0].PSIsContainer) {
        $root = $entries[0].FullName
    }

    foreach ($old in $stamp, $target) {
        if (Test-Path $old) {
            Remove-Item -Recurse -Force $old
        }
    }
    Move-Item $root $target
    Remove-Item -Recurse -Force $download
    if (Test-Path $unpack) {
        Remove-Item -Recurse -Force $unpack
    }
    Set-Content -Path $stamp -Value $expected
    Write-Host "$name ${version}: unpacked to $target"
}

Get-Dependency 'embree' $pins.KPC_EMBREE_VERSION $pins.KPC_EMBREE_URL_WIN64 $pins.KPC_EMBREE_SHA256_WIN64
Get-Dependency 'tbb' $pins.KPC_TBB_VERSION $pins.KPC_TBB_URL_WIN64 $pins.KPC_TBB_SHA256_WIN64
