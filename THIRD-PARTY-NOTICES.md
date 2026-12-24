# Third-party notices

The components below are linked into `kpc-bsp`, `kpc-vis` and `kpc-light`, or used only to build their tests. The
programs' own licence is stated at the top of `README.md`.

## Linked into the programs

| Component | Version | Licence | Copyright | Licence text |
|---|---|---|---|---|
| {fmt} | 12.1.0, submodule `3rdparty/fmt` at 407c905e45ad75fc29bf0f9bb7c5c2fd3475976f | MIT, with an exception for portions embedded in object code | Copyright (c) 2012 - present, Victor Zverovich and {fmt} contributors | `3rdparty/fmt/LICENSE` |
| JsonCpp | 1.9.6, submodule `3rdparty/jsoncpp` at 89e2973c754a9c02a49974d839779b151e95afd6 | Public domain where that is recognised, otherwise MIT (the user may choose either, or both) | Copyright (c) 2007-2010 Baptiste Lepilleur and The JsonCpp Authors | `3rdparty/jsoncpp/LICENSE` |
| pareto | v1.2.0 and 30 later commits, submodule `3rdparty/pareto` at 47f491eeaead1b5a95e27ee3d6bc4c591b0e4462 | MIT | Copyright (c) 2020 Alan de Freitas | `3rdparty/pareto/LICENSE` |
| stb_image | 2.28, `3rdparty/stb_image.h` | MIT or public domain (Unlicense), the user's choice | Copyright (c) 2017 Sean Barrett | the end of `3rdparty/stb_image.h` |
| stb_image_write | 1.16, `3rdparty/stb_image_write.h` | MIT or public domain (Unlicense), the user's choice | Copyright (c) 2017 Sean Barrett | the end of `3rdparty/stb_image_write.h` |
| oneTBB | 2021.11.0, release archive pinned in `cmake/kpc_pins.cmake` | Apache 2.0 | Copyright (c) 2005-2023 Intel Corporation (its headers; `LICENSE.txt` has no copyright line) | `LICENSE.txt` in the release archive |
| Embree (`kpc-light` only) | 4.4.0, release archive pinned in `cmake/kpc_pins.cmake` | Apache 2.0 | Copyright 2009-2021 Intel Corporation (its headers; `doc/LICENSE.txt` has no copyright line) | `doc/LICENSE.txt` in the release archive; the build copies it beside `kpc-light` as `LICENSE-embree.txt` |

Upstream's sources also contain code under permissive notices, kept in place: `common/cmdlib.cc` (Free Software
Foundation, X11-style), `common/qvec.cc` (Silicon Graphics, SGI Free Software License B), `common/bspinfo.cc`
(tomykaira, MIT).

oneTBB 2021.11.0 supplies the headers and the CMake package. The run-time libraries are those in Embree 4.4.0's
release: on Linux `libtbb.so.12.12` and `libtbbmalloc.so.2.12`; on Windows `tbb12.dll` and `tbbmalloc.dll`, the same
files as oneTBB 2021.11.0's. Both archives are pinned by SHA-256.

Each release lists the notices for code it contains from others: `third-party-programs.txt` in oneTBB's archive,
`doc/third-party-programs*.txt` in Embree's.

In a release archive these texts are beside the programs: `LICENSE-fmt.txt`, `LICENSE-jsoncpp.txt`,
`LICENSE-pareto.txt`, `LICENSE-onetbb.txt` and `third-party-programs-onetbb.txt`, `LICENSE-embree.txt` and
`third-party-programs-embree*.txt`, with `COPYING` and `gpl_v3.txt`.

## Source of a release, and what it needs

Source of a release: `https://github.com/kp-community/kp-compilers`, at the version that each program prints and that
the archive's name carries (`git describe`: a release is the tag `kp-compilers-X.Y.Z`; in any other build the part
after `-g` is the commit), with its submodules (`git clone --recursive`). Embree and oneTBB are used unchanged from
the releases pinned in `cmake/kpc_pins.cmake` (source: `https://github.com/RenderKit/embree`,
`https://github.com/uxlfoundation/oneTBB`, tags `v4.4.0`, `v2021.11.0`; the Linux archive's oneTBB libraries are those
inside Embree's release).

Windows: needs the Microsoft Visual C++ Redistributable for Visual Studio 2015-2022, x64, version 14.44 or later
(`https://aka.ms/vs/17/release/vc_redist.x64.exe`).

Linux: x86-64 with glibc 2.38 or later and the C++ library of GCC 13.2 or later (`GLIBCXX_3.4.32`), as in Ubuntu
24.04 and Debian 13. The programs do not start on Ubuntu 22.04 or Debian 12.

## Used only by the tests

| Component | Version | Licence | Copyright | Licence text |
|---|---|---|---|---|
| GoogleTest | v1.14.0, fetched at f8d7d77c06936315286eb55f8de22cd23c188571 by `3rdparty/CMakeLists.txt` | BSD 3-Clause | Copyright 2008, Google Inc. | `LICENSE` in the fetched source |
| nanobench | v4.3.7, submodule `3rdparty/nanobench` at 26a9c089ca54927c1658c046749ca1b8fd60422c | MIT | Copyright (c) 2019-2022 Martin Ankerl | `3rdparty/nanobench/LICENSE` |

## Not shipped

Qt is used only by upstream's lightpreview, which is not built (`ENABLE_LIGHTPREVIEW` is `OFF` in the presets).
