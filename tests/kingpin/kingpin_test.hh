/*  Copyright (C) 2026 The Community Kingpin contributors

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program; if not, write to the Free Software
    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA

    See file, 'COPYING', for details.
*/

#pragma once

#include <common/bspfile.hh>

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// A test of Kingpin's rules: Kingpin is the default game while it runs, as in the kpc programs. Each test gets an empty
// folder under the build tree (KingpinTestDir).
class kingpin_test : public testing::Test
{
protected:
    void SetUp() override;
    void TearDown() override;
};

// testmaps/kingpin
fs::path KingpinMapsDir();
// the running test's folder under the build tree
fs::path KingpinTestDir();

struct kingpin_compiled_t
{
    fs::path bsp;
    mbsp_t data;
};

// Compiles map (a name in testmaps/kingpin, or a full path) with kpc_qbsp_main into KingpinTestDir(), with
// -path testmaps/kingpin and the extra arguments, and reads the .bsp back.
kingpin_compiled_t KingpinCompile(const fs::path &map, const std::vector<std::string> &extra = {});
// kpc_qbsp_main with -path testmaps/kingpin, the extra arguments, the map and the .bsp
void KingpinRun(const std::vector<std::string> &extra, const fs::path &map, const fs::path &bsp);
// LoadBSPFile, converted to the generic format
mbsp_t KingpinLoad(fs::path bsp);
// the BSPX lumps of bsp by name (LoadBSPFile)
bspxentries_t KingpinBspx(fs::path bsp);
// Lights bsp with kpc_light_main, -path testmaps/kingpin and the extra arguments; reads it back
kingpin_compiled_t KingpinLightBsp(const fs::path &bsp, const std::vector<std::string> &light_args = {});
// Compiles map as KingpinCompile does, then lights it as KingpinLightBsp does
kingpin_compiled_t KingpinLight(const fs::path &map, const std::vector<std::string> &light_args = {});
// Writes text to name in KingpinTestDir() and compiles it as KingpinCompile does
kingpin_compiled_t KingpinCompileText(const std::string &name, const std::string &text);
// Compiles text as KingpinCompileText does, then lights it as KingpinLightBsp does
kingpin_compiled_t KingpinLightText(
    const std::string &name, const std::string &text, const std::vector<std::string> &light_args = {});
// each face's lightmap, all its styles, in face order (empty for a face without one): light lays the lightmaps out in
// the order its threads finish them, so two runs are compared face by face
std::vector<std::vector<uint8_t>> KingpinFaceLightmaps(const mbsp_t &bsp);

// the 19 lumps of an IBSP file as stored (throws if the header or a lump is outside the file)
std::array<std::vector<uint8_t>, 19> KingpinRawLumps(const fs::path &bsp);
std::vector<uint8_t> KingpinReadFile(const fs::path &path);
// data with the 32-bit little-endian value written at offset at
std::vector<uint8_t> KingpinWithU32(std::vector<uint8_t> data, size_t at, uint32_t value);
void KingpinWriteFile(const fs::path &path, const std::vector<uint8_t> &data);
void KingpinWriteText(const fs::path &path, const std::string &text);

// the centre of test slot k in the maps that place test brushes in slots (see their header comment)
qvec3d KingpinSlot(int k);
// the leaf of model at point
const mleaf_t *KingpinLeaf(const mbsp_t &bsp, const qvec3d &point, int model = 0);
// the contents of the brush of model holding point, if any
std::optional<int32_t> KingpinBrushContents(const mbsp_t &bsp, const qvec3d &point, int model = 0);
// the texinfo of the face of model at point facing normal
const mtexinfo_t *KingpinFaceTexinfo(const mbsp_t &bsp, const qvec3d &point, const qvec3d &normal, int model = 0);

// Map text: a box brush with one face definition for its six faces ("texture xoff yoff rotation xscale yscale contents
// flags value", or other forms), and a sealed 512 x 512 x 256 room at the origin with a player start and a light
// around the given world brushes and entities.
std::string KingpinBox(const qvec3d &mins, const qvec3d &maxs, const std::string &face);
std::string KingpinRoomMap(const std::string &world_brushes, const std::string &entities = {});
// map text with keys added to its worldspawn
std::string KingpinWorldspawnKeys(std::string map, const std::string &keys);
// the occurrences of text in the lines the running test logged
size_t KingpinLogCount(const std::string &text);

// images and a pak
void KingpinWriteTga(const fs::path &path, int width, int height);
void KingpinWritePng(const fs::path &path, int width, int height);
void KingpinWriteJpg(const fs::path &path, int width, int height);
void KingpinWritePak(const fs::path &path, const std::vector<std::pair<std::string, std::vector<uint8_t>>> &files);
