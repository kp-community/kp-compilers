#!/bin/sh
# Usage: tools/kpc-fetch-deps.sh (no arguments; KPC_DEPS names the folder, default ~/.cache/kpc-deps)
#
# Downloads the Linux x86-64 Embree and oneTBB archives pinned in cmake/kpc_pins.cmake, checks each one's SHA-256 and
# unpacks it to KPC_DEPS/embree and KPC_DEPS/tbb. A stamp file beside each folder names the version and checksum
# unpacked there; a dependency whose stamp matches the pins is left as it is.

set -eu

if [ "$#" -ne 0 ]; then
    echo "usage: tools/kpc-fetch-deps.sh (no arguments)" >&2
    exit 2
fi

pins="$(dirname "$0")/../cmake/kpc_pins.cmake"
deps="${KPC_DEPS:-$HOME/.cache/kpc-deps}"
mkdir -p "$deps"

pin() {
    value=$(tr -d '\r' < "$pins" | sed -n "s/^set($1 \"\([^\"]*\)\")\$/\1/p")
    if [ -z "$value" ]; then
        echo "$pins lacks $1" >&2
        exit 1
    fi
    printf '%s\n' "$value"
}

fetch() {
    name=$1
    version=$2
    url=$3
    sha256=$4
    target="$deps/$name"
    stamp="$deps/$name.stamp"
    expected="$name $version $sha256"
    if [ -d "$target" ] && [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$expected" ]; then
        echo "$name $version: up to date in $target"
        return
    fi

    # The archive and its contents each go into a new, empty folder; nothing in them is run.
    download="$deps/download-$name"
    unpack="$deps/unpack-$name"
    rm -rf "$download" "$unpack"
    mkdir "$download" "$unpack"

    archive="$download/${url##*/}"
    echo "$name $version: downloading $url"
    curl -fsSL -o "$archive" "$url"
    actual=$(sha256sum "$archive" | cut -d ' ' -f 1)
    if [ "$actual" != "$sha256" ]; then
        rm -rf "$download" "$unpack"
        echo "$name: SHA-256 of $url is $actual, the pin is $sha256; the archive was deleted" >&2
        exit 1
    fi

    tar -xzf "$archive" -C "$unpack"
    root="$unpack"
    if [ "$(ls -A "$unpack" | wc -l)" -eq 1 ] && [ -d "$unpack/$(ls -A "$unpack")" ]; then
        root="$unpack/$(ls -A "$unpack")"
    fi

    rm -rf "$stamp" "$target"
    mv "$root" "$target"
    rm -rf "$download" "$unpack"
    echo "$expected" > "$stamp"
    echo "$name $version: unpacked to $target"
}

embree_version=$(pin KPC_EMBREE_VERSION)
embree_url=$(pin KPC_EMBREE_URL_LINUX)
embree_sha256=$(pin KPC_EMBREE_SHA256_LINUX)
tbb_version=$(pin KPC_TBB_VERSION)
tbb_url=$(pin KPC_TBB_URL_LINUX)
tbb_sha256=$(pin KPC_TBB_SHA256_LINUX)

fetch embree "$embree_version" "$embree_url" "$embree_sha256"
fetch tbb "$tbb_version" "$tbb_url" "$tbb_sha256"
