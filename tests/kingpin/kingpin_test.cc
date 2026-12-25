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

#include "kingpin_test.hh"

#include "../test_main.hh"
#include <testmaps.hh>

#include <qbsp/kpc_qbsp.hh>
#include <light/arghrad.hh>
#include <common/bsputils.hh>
#include <common/gamedef_kingpin.hh>

#include <algorithm>
#include <fstream>
#include <stdexcept>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../3rdparty/stb_image_write.h"

void kingpin_test::SetUp()
{
    kingpin::set_default_game(true);

    std::error_code ec;
    fs::remove_all(KingpinTestDir(), ec);
    fs::create_directories(KingpinTestDir());
}

void kingpin_test::TearDown()
{
    kingpin::set_default_game(false);
}

fs::path KingpinMapsDir()
{
    return fs::path(testmaps_dir) / "kingpin";
}

fs::path KingpinTestDir()
{
    const testing::TestInfo *test = testing::UnitTest::GetInstance()->current_test_info();
    return fs::path(KINGPIN_TEST_DIR) / test->test_suite_name() / test->name();
}

void KingpinRun(const std::vector<std::string> &extra, const fs::path &map, const fs::path &bsp)
{
    std::vector<std::string> args{tests_verbose ? "-verbose" : "-noverbose", "-path", KingpinMapsDir().string()};
    args.insert(args.end(), extra.begin(), extra.end());
    args.push_back(map.string());
    args.push_back(bsp.string());
    kpc_qbsp_main(args);
}

kingpin_compiled_t KingpinCompile(const fs::path &map, const std::vector<std::string> &extra)
{
    const fs::path source = map.is_absolute() ? map : KingpinMapsDir() / map;
    const fs::path bsp = KingpinTestDir() / fs::path(source.filename()).replace_extension("bsp");
    KingpinRun(extra, source, bsp);
    return {bsp, KingpinLoad(bsp)};
}

mbsp_t KingpinLoad(fs::path bsp)
{
    bspdata_t bspdata;
    LoadBSPFile(bsp, &bspdata);
    ConvertBSPFormat(&bspdata, &bspver_generic);
    return std::move(std::get<mbsp_t>(bspdata.bsp));
}

bspxentries_t KingpinBspx(fs::path bsp)
{
    bspdata_t bspdata;
    LoadBSPFile(bsp, &bspdata);
    return std::move(bspdata.bspx.entries);
}

kingpin_compiled_t KingpinLightBsp(const fs::path &bsp, const std::vector<std::string> &light_args)
{
    std::vector<std::string> args{tests_verbose ? "-verbose" : "-noverbose", "-path", KingpinMapsDir().string()};
    args.insert(args.end(), light_args.begin(), light_args.end());
    args.push_back(bsp.string());
    kpc_light_main(args);
    return {bsp, KingpinLoad(bsp)};
}

kingpin_compiled_t KingpinLight(const fs::path &map, const std::vector<std::string> &light_args)
{
    return KingpinLightBsp(KingpinCompile(map).bsp, light_args);
}

kingpin_compiled_t KingpinCompileText(const std::string &name, const std::string &text)
{
    const fs::path map = KingpinTestDir() / name;
    KingpinWriteText(map, text);
    return KingpinCompile(map);
}

kingpin_compiled_t KingpinLightText(
    const std::string &name, const std::string &text, const std::vector<std::string> &light_args)
{
    return KingpinLightBsp(KingpinCompileText(name, text).bsp, light_args);
}

std::vector<std::vector<uint8_t>> KingpinFaceLightmaps(const mbsp_t &bsp)
{
    std::vector<std::vector<uint8_t>> lightmaps;
    for (const mface_t &face : bsp.dfaces) {
        const size_t styles = std::count_if(face.styles.begin(), face.styles.end(), [](uint8_t s) { return s != 255; });
        const size_t bytes = 3 * styles * faceextents_t(face, bsp, LMSCALE_DEFAULT).numsamples();
        if (face.lightofs < 0) {
            lightmaps.emplace_back();
        } else if (size_t(face.lightofs) + bytes > bsp.dlightdata.size()) {
            ADD_FAILURE() << "lightmap outside the lump";
            lightmaps.emplace_back();
        } else {
            lightmaps.emplace_back(
                bsp.dlightdata.begin() + face.lightofs, bsp.dlightdata.begin() + face.lightofs + bytes);
        }
    }
    return lightmaps;
}

std::vector<uint8_t> KingpinReadFile(const fs::path &path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        throw std::runtime_error("cannot read " + path.string());
    }
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

std::vector<uint8_t> KingpinWithU32(std::vector<uint8_t> data, size_t at, uint32_t value)
{
    for (int i = 0; i < 4; i++) {
        data.at(at + i) = uint8_t(value >> (8 * i));
    }
    return data;
}

void KingpinWriteFile(const fs::path &path, const std::vector<uint8_t> &data)
{
    fs::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char *>(data.data()), data.size());
}

void KingpinWriteText(const fs::path &path, const std::string &text)
{
    KingpinWriteFile(path, {text.begin(), text.end()});
}

static uint32_t read_u32(const std::vector<uint8_t> &data, size_t at)
{
    return data[at] | (data[at + 1] << 8) | (data[at + 2] << 16) | (uint32_t(data[at + 3]) << 24);
}

std::array<std::vector<uint8_t>, 19> KingpinRawLumps(const fs::path &bsp)
{
    const std::vector<uint8_t> data = KingpinReadFile(bsp);
    if (data.size() < 160 || read_u32(data, 0) != uint32_t(Q2_BSPIDENT) || read_u32(data, 4) != 38) {
        throw std::runtime_error("not an IBSP 38 file: " + bsp.string());
    }
    std::array<std::vector<uint8_t>, 19> lumps;
    for (size_t i = 0; i < lumps.size(); i++) {
        const uint32_t ofs = read_u32(data, 8 + 8 * i);
        const uint32_t len = read_u32(data, 12 + 8 * i);
        if (ofs > data.size() || len > data.size() - ofs) {
            throw std::runtime_error("lump outside the file: " + bsp.string());
        }
        lumps[i].assign(data.begin() + ofs, data.begin() + ofs + len);
    }
    return lumps;
}

qvec3d KingpinSlot(int k)
{
    return {48 + 64 * (k % 7), 48 + 96 * (k / 7), 96};
}

const mleaf_t *KingpinLeaf(const mbsp_t &bsp, const qvec3d &point, int model)
{
    return BSP_FindLeafAtPoint(&bsp, &bsp.dmodels.at(model), point);
}

std::optional<int32_t> KingpinBrushContents(const mbsp_t &bsp, const qvec3d &point, int model)
{
    const mleaf_t *leaf = KingpinLeaf(bsp, point, model);
    for (uint32_t i = 0; i < leaf->numleafbrushes; i++) {
        const dbrush_t &brush = bsp.dbrushes.at(bsp.dleafbrushes.at(leaf->firstleafbrush + i));
        bool inside = true;
        for (int32_t s = 0; s < brush.numsides && inside; s++) {
            const dplane_t &plane = bsp.dplanes.at(bsp.dbrushsides.at(brush.firstside + s).planenum);
            inside = qv::dot(point, qvec3d(plane.normal)) - plane.dist < 0;
        }
        if (inside) {
            return brush.contents;
        }
    }
    return std::nullopt;
}

const mtexinfo_t *KingpinFaceTexinfo(const mbsp_t &bsp, const qvec3d &point, const qvec3d &normal, int model)
{
    const mface_t *face = BSP_FindFaceAtPoint(&bsp, &bsp.dmodels.at(model), point, normal);
    return face ? Face_Texinfo(&bsp, face) : nullptr;
}

std::string KingpinBox(const qvec3d &mins, const qvec3d &maxs, const std::string &face)
{
    // -X, -Y, -Z, +Z, +Y, +X
    return fmt::format("{{\n"
                       "( {0} {1} {2} ) ( {0} {4} {2} ) ( {0} {1} {5} ) {12}\n"
                       "( {0} {1} {2} ) ( {0} {1} {5} ) ( {3} {1} {2} ) {12}\n"
                       "( {0} {1} {2} ) ( {3} {1} {2} ) ( {0} {4} {2} ) {12}\n"
                       "( {6} {7} {8} ) ( {6} {10} {8} ) ( {9} {7} {8} ) {12}\n"
                       "( {6} {7} {8} ) ( {9} {7} {8} ) ( {6} {7} {11} ) {12}\n"
                       "( {6} {7} {8} ) ( {6} {7} {11} ) ( {6} {10} {8} ) {12}\n"
                       "}}\n",
        mins[0], mins[1], mins[2], mins[0] + 1, mins[1] + 1, mins[2] + 1, maxs[0], maxs[1], maxs[2], maxs[0] + 1,
        maxs[1] + 1, maxs[2] + 1, face);
}

std::string KingpinRoomMap(const std::string &world_brushes, const std::string &entities)
{
    const std::string wall = "kpc/wall 0 0 0 1 1 0 0 0";
    const std::string floor = "kpc/floor 0 0 0 1 1 0 0 0";
    return "{\n\"classname\" \"worldspawn\"\n" + KingpinBox({-16, -16, -16}, {528, 528, 0}, floor) +
           KingpinBox({-16, -16, 256}, {528, 528, 272}, floor) + KingpinBox({-16, 0, 0}, {0, 512, 256}, wall) +
           KingpinBox({512, 0, 0}, {528, 512, 256}, wall) + KingpinBox({-16, -16, 0}, {528, 0, 256}, wall) +
           KingpinBox({-16, 512, 0}, {528, 528, 256}, wall) + world_brushes + "}\n" +
           "{\n\"classname\" \"info_player_start\"\n\"origin\" \"256 488 40\"\n}\n" +
           "{\n\"classname\" \"light\"\n\"origin\" \"256 488 200\"\n\"light\" \"300\"\n}\n" + entities;
}

std::string KingpinWorldspawnKeys(std::string map, const std::string &keys)
{
    const std::string worldspawn = "\"classname\" \"worldspawn\"\n";
    return map.insert(map.find(worldspawn) + worldspawn.size(), keys);
}

size_t KingpinLogCount(const std::string &text)
{
    size_t n = 0;
    for (const std::string &line : get_current_test_log()) {
        for (size_t at = line.find(text); at != std::string::npos; at = line.find(text, at + text.size())) {
            n++;
        }
    }
    return n;
}

void KingpinWriteTga(const fs::path &path, int width, int height)
{
    // uncompressed true colour, 32 bits per pixel, top-left origin
    std::vector<uint8_t> data{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, uint8_t(width), uint8_t(width >> 8), uint8_t(height),
        uint8_t(height >> 8), 32, 0x28};
    data.resize(data.size() + size_t(width) * height * 4, 0x80);
    KingpinWriteFile(path, data);
}

static std::vector<uint8_t> grey_pixels(int width, int height)
{
    return std::vector<uint8_t>(size_t(width) * height * 3, 0x80);
}

void KingpinWritePng(const fs::path &path, int width, int height)
{
    fs::create_directories(path.parent_path());
    stbi_write_png(path.string().c_str(), width, height, 3, grey_pixels(width, height).data(), width * 3);
}

void KingpinWriteJpg(const fs::path &path, int width, int height)
{
    fs::create_directories(path.parent_path());
    stbi_write_jpg(path.string().c_str(), width, height, 3, grey_pixels(width, height).data(), 90);
}

void KingpinWritePak(const fs::path &path, const std::vector<std::pair<std::string, std::vector<uint8_t>>> &files)
{
    auto u32 = [](std::vector<uint8_t> &out, uint32_t v) {
        for (int i = 0; i < 4; i++) {
            out.push_back(uint8_t(v >> (8 * i)));
        }
    };
    std::vector<uint8_t> contents, directory;
    for (const auto &[name, data] : files) {
        std::vector<uint8_t> entry(56, 0);
        std::copy(name.begin(), name.end(), entry.begin());
        u32(entry, uint32_t(12 + contents.size()));
        u32(entry, uint32_t(data.size()));
        directory.insert(directory.end(), entry.begin(), entry.end());
        contents.insert(contents.end(), data.begin(), data.end());
    }
    std::vector<uint8_t> pak{'P', 'A', 'C', 'K'};
    u32(pak, uint32_t(12 + contents.size()));
    u32(pak, uint32_t(directory.size()));
    pak.insert(pak.end(), contents.begin(), contents.end());
    pak.insert(pak.end(), directory.begin(), directory.end());
    KingpinWriteFile(path, pak);
}
