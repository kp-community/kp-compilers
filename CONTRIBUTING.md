# Contributing to kpc

kpc is Community Kingpin's map compilers for Kingpin: Life of Crime (`kpc-bsp`, `kpc-vis`, `kpc-light`), a fork of
ericw-tools (https://github.com/ericwa/ericw-tools). These rules are for the Kingpin code; upstream's code keeps
upstream's conventions.

## What the Kingpin code is based on

Only these:

- id Software's GPL source releases and ericw-tools' GPL source;
- ArghRad's public documentation (`arghrad.txt`);
- the output of the original Kingpin compilers (`kpbsp`, `kpvis`, `kprad`) run on maps this project wrote;
- the Community Kingpin engine's GPL source.

A comment about where a Kingpin rule comes from says at most that it was observed from the original tools' output.

## What must never be read, copied or committed

- kptools-220 and blarghrad;
- the Kingpin SDK;
- decompiled or disassembled code of any program, and the inside of a Kingpin executable;
- the game's shipped `kingpin.def`, retail maps and textures, and files written by the original compilers.

Test maps and test textures are the project's own, each written for the rule it tests.

## Changes

- Kingpin code goes in its own files. An upstream file changes only where nothing else can work, in as few lines as
  possible, so that upstream merges stay easy. Upstream is merged in at chosen commits, never rebased over.
- A generic fix (one any game would want) is its own commit and does not mention Kingpin.
- Tests for Kingpin's rules go in `tests/kingpin/`, their maps in `testmaps/kingpin/`. Upstream's tests stay green.
- Upstream's C++20 style and `.clang-format`. No new warnings on MSVC, gcc or clang.
- Untrusted input (maps, textures, `.bsp` files from anyone) is bounded before use; a bad value is refused with a
  message naming it.
- Commit messages are `area: what the change does`, like upstream's, with no trailers (no co-author, sign-off or session
  lines). Comments and messages say what the code does.
- CI runs `tools/kpc-scrub.py` over the lines and commit messages added since the upstream commit in
  `cmake/kpc_pins.cmake`. It refuses commit trailers, the excluded sources and methods above (this file may name them),
  private paths, and process labels in commit messages. The script holds the exact patterns.

## Default arguments of the kpc programs

The kpc programs put default arguments before the mapper's:
`-q2bsp -basedir main -includeskip -tjunc rotate -maxedges 20` for `kpc-bsp`, `-basedir main` for `kpc-vis` and
`kpc-light`. A later argument overrides them (for example `-basedir` or `-includeskip 0`). The settings summary each
program prints lists them as given. `kpc-bsp` fixes T-junctions by choosing where each face's vertex list starts rather
than by splitting faces into triangles, and writes no face of more than 20 edges, as the original compiler does (the
engine refuses a warped face of more than 60 edges). `-tjunc mwt -maxedges 0` gives upstream's behaviour. With
`-tjunc none` (or `-notjunc`) also give `-maxedges 0`; a cap above 60, or 0, can write a warped face the engine refuses.

`kpc-bsp -onlyents` compiles the map into a folder beside the `.bsp` (`NAME-onlyents`, which must not exist) and
replaces only the entity lump of the `.bsp`, keeping the other 18 lumps as they are. A map whose brush entities were
added, removed or moved is refused with a message to compile it without `-onlyents`. BSPX lumps after the 19 are kept.

`kpc-bsp` lets detail solid brushes seal the map against leaks as structural brushes do, as the original compiler
does (`-detailseal`, on by default; `-detailseal 0` turns it off). Detail brushes still split nothing for vis, and a
space closed off only by them with no entity inside is filled.

`kpc-bsp` writes the `_color` of every entity whose class name starts with `light` on the 0-1 scale, which Kingpin's
game reads to light models: a colour on the 0-255 scale is divided by 255. A `_color` that is not three numbers from 0
to 255 is written as it is, with a warning.

`kpc-light` sets Kingpin's lighting defaults: 2 x 2 supersampling (`-noextra` turns it off), 8 bounces (`-bounce N`),
bounced light coloured by the textures, gentle dirt in corners (`-dirt 0` turns it off), surface lights in their
texture's colour, Phong smoothing on faces tagged with a value and no LIGHT flag, and light clamped at 196
(`-maxlight N`). `-classic` turns off dirt, bounce colour, bounce from switchable lights and supersampling (unless
`-extra` is given), and makes surface lights white. ArghRad's options are accepted by their names; one with no effect in
`kpc-light` is reported once. Light and worldspawn keys are case-sensitive: a mis-cased key (such as `_FADE`) is ignored
with a warning. After `kpc-bsp -onlyents`, run `kpc-light -onlyents` to put the switchable lights' styles back into the
entity lump.

For a final build run `kpc-light -extra4` (4 x 4 supersampling; about three times the light time: 0.7 s against 0.2 s
on kp_light_scene, `-threads 4`), adding `-emissivequality HIGH` for a map lit mostly by surface lights and
`-sunsamples 256` for one that uses `_sunlight_penumbra`. Soft light is the map's to ask for:
worldspawn `_sunlight_penumbra N` spreads the sun over N degrees; `_deviance N` (units) with `_samples M` on a light
softens its shadows and keeps its brightness; worldspawn `_phong_angle N` smooths the lighting across edges between
faces less than N degrees apart. `-nocurve` turns the Phong shading off, on tagged faces and under `_phong_angle` alike,
but the luxels along a smoothed edge still take their light from the face across it, so the lightmaps are not those of
a map without smoothing.

`_sun_ambient N` (or red green blue, 0 to 255; all 0 is no key) lights every surface that sees a lit sky face (SKY and
LIGHT with a value) with a flat N, in place of the sky faces' own light, before bounce, as the original light does. How
much sky is seen, from where and how far does not matter. A world brush blocks it; a brush entity does not, unless it
casts shadows (`_shadow`). With `_sun_ambient` set, the light grid (`-lightgrid`) has neither the level nor the sky
faces' own light. Upstream's `_sunlight2` is the soft sky dome, and takes dirt as upstream's does. `_sky_ambient` is
ignored, as in the original. Run `kpc-vis` first: a map with `_sun_ambient` lights several times slower without
visibility (4.7 times on the largest corpus map with `-visapprox none`).

Worldspawn `_sun` or `_sun_target` casts the sun straight down, whatever it names, as the original light does;
`_sun_angle`, `_sun_mangle` and `_sun_vector` beside it are ignored, with a note. To aim the sun, give `_sun_angle` (or
`_sun_vector`) and no target key. A sun with a target or a direction key and no `_sun_light`, or 0 there, has strength
200; `_sun_light` alone casts no sun. `_sun2` or `_sun2_target` casts a second sun straight down in the same way, and
`_sun2_angle` or `_sun2_vector` without them aims it; its strength is `_sun2_light`, and its colour `_sun2_color`.
`_sun3`, `_sun4`, `_sun3_target` and `_sun4_target` each add a white sun straight down at 200 to a second sun that is
straight down or absent and not coloured; beside another second sun they are ignored with a warning. A direction or
strength given on the command line wins over these keys, and a direction given only there casts a sun at 200, like the
same direction as a map key.

Sunlight through a sky opening lights the opening's outline. The original lit about 96 units beyond it on every side;
enlarge the opening or raise `_sun_light` for that look, and use `_sunlight_penumbra` for a soft edge. `-classic`
lights each luxel from one sample, as the original did without `-extra`; a shadow edge that lies exactly on the luxel
grid can then fall a luxel short, and `-classic -extra` gives the smooth edge.

`kpc-light -world_units_per_luxel N`, or worldspawn or brush-entity `_world_units_per_luxel` (4 to 128 units), writes
fine lightmaps beside the 16-unit ones; only an engine that reads them draws them. The option wins over the worldspawn
key on every face, but not over a brush entity's own size (one that repeats the worldspawn's size follows the option
too); a size on a brush entity alone gives the whole map fine lightmaps at 16 units. With fine lightmaps each face's
16-unit lightmap is resampled from its fine one, and that is what an engine that reads no fine lightmaps draws: at a
map-wide 8 it is slightly softer or harder at sharp shadow edges. Past Kingpin 1.21's lighting limit the map is written
as QBSP with the notice, and `-ibsp` stops: a larger luxel size keeps it IBSP. `kpc-light` refuses the options that
would leave a face without its 16-unit lightmap (`-lightmap_scale`, `-lmshift`, `-novanilla`, `-bspxonly`, `-lit2`,
`-facestyles` above 4) and ignores their worldspawn keys with a warning.

`-lightgrid` writes a light grid, read only by an engine that reads it. With it sky faces get no lightmap and bounce no
light, so a map with sky is lit differently (darker under a large sky).

A map that goes past Kingpin 1.21's limits is written as QBSP after a notice (a QBSP map needs an engine that loads
QBSP); `-ibsp` stops instead, and `kpc-bsp -qbsp` writes QBSP even when the map fits. `kpc-vis` and `kpc-light` decide
after writing the `.bsp` (the visibility and the entity text grow), and the notice is appended to their log: with
`-ibsp` they leave the finished IBSP file (from `kpc-light`, fully lit) and exit with 1.

## Building and testing

CMake presets (`CMakePresets.json`): `win64-release`, `win64-dev` (Windows x64, MSVC), `linux-gcc`, `linux-clang`,
`linux-asan` (Linux x86-64). Embree and oneTBB are pinned by version, URL and SHA-256 in `cmake/kpc_pins.cmake`.

- `tools/kpc-build.sh PRESET [GTEST_FILTER]` on Linux, or `tools/kpc-build.ps1 PRESET [GTEST_FILTER]` on Windows in an
  MSVC x64 developer environment: fetches the pinned dependencies, configures, builds, then runs
  `build/PRESET/tests/tests` (with the filter when one is given; the filter `none` builds only).
- Without those scripts: run `tools/kpc-fetch-deps.sh` or `tools/kpc-fetch-deps.ps1`, set `KPC_DEPS` to the folder it
  filled (default `~/.cache/kpc-deps` on Linux, `%LOCALAPPDATA%\kpc-deps` on Windows), then `cmake --preset PRESET` and
  `cmake --build --preset PRESET`. The presets read `KPC_DEPS`; without it, configuring fails.
- The programs are written to the top of the build tree (`build/PRESET/kpc-bsp`, `kpc-vis`, `kpc-light`). Upstream's
  programs are built only when named as a target; lightpreview is not built.
- `tests/kingpin/tools/engine_check.py` loads compiled maps with the engine's own loader programs (`kploader` and
  `kpcmodel`, built from the engine's `tests/loaders` at `KPC_ENGINE_COMMIT` in `cmake/kpc_pins.cmake`) and checks what
  they report against `bspread.py`. `tests/kingpin/tools/parity.py` compares two compiles of one map, the original
  compilers' and kpc's, and prints its known differences apart. Python 3.10 or later.
- A change is built and tested with `win64-release` and `linux-clang`, as CI does on every push and pull request. The
  pre-release check, run by hand before a release, adds `linux-gcc` (every test) and `linux-asan` (Kingpin's tests
  under AddressSanitizer and UndefinedBehaviorSanitizer).

## Release archive

`cmake --build --preset PRESET --target kpc-archive` (after a build) installs the release into
`build/PRESET/kp-compilers-VERSION-SYSTEM/` (VERSION from `git describe` with a leading `kp-compilers-` taken off, or
in CI, when `git describe` finds no tag, `GITHUB_REF_NAME`, the branch's name for a push; SYSTEM `windows-amd64` or
`linux-x86_64`) and packs that folder beside it as a `.zip` on Windows, a `.tar.gz` on Linux. CI keeps each as the
run's artifact. One flat folder:

- `kpc-bsp`, `kpc-vis`, `kpc-light`, and the libraries they load: oneTBB's (`tbb12.dll`, `tbbmalloc.dll` on Windows;
  `libtbb.so.12`, `libtbbmalloc.so.2` on Linux) and Embree's (`embree4.dll`; `libembree4.so.4`). The Linux programs
  look for them beside themselves (run path `$ORIGIN`).
- `README.md`, `THIRD-PARTY-NOTICES.md`, `COPYING` and `gpl_v3.txt` from the repository; `LICENSE-fmt.txt`,
  `LICENSE-jsoncpp.txt`, `LICENSE-pareto.txt` from the submodules; `LICENSE-onetbb.txt` and
  `third-party-programs-onetbb.txt` from oneTBB's release archive; `LICENSE-embree.txt` and
  `third-party-programs-embree*.txt` from Embree's (its `doc/`). oneTBB's and Embree's `LICENSE` are the Apache 2.0
  text.

The rules are the install component `kpc` in `cmake/kingpin.cmake`; upstream's install rules and CPack configuration
are not used. They take the libraries and licence texts from the pinned Embree and oneTBB archives in `KPC_DEPS`;
with other copies of those libraries, configuring succeeds but `kpc-archive` stops at the first missing file.

A release is published from a commit in the public repository with an annotated tag `kp-compilers-X.Y.Z` (`git
describe` reads only annotated tags), so the archive is `kp-compilers-X.Y.Z-SYSTEM` and the programs print
`kp-compilers-X.Y.Z` as their version. A published release is the artifact of the CI run that the tag's push started
(a branch's run prints `main` before the repository's first tag and `kp-compilers-X.Y.Z-N-gHASH` N commits after a
tag, and names its archive as above), and CI checks that a tag's archives carry the tag's name; local archives are
for checking only (the programs carry the source paths of the build that made them). CI builds the Linux archive on
Ubuntu 24.04, so that it runs there and on later systems (`THIRD-PARTY-NOTICES.md` names what it needs).
