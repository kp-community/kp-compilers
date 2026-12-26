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

// Kingpin's fine lightmaps (upstream's DECOUPLED_LM), flat lightmaps and the lighting's margin in kpc-light.

#include "kingpin_test.hh"

#include <light/arghrad.hh>

#include <common/bspxfile.hh>
#include <common/bsputils.hh>
#include <common/gamedef_kingpin.hh>

#include <gmock/gmock.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>

class kingpinLightmaps : public kingpin_test
{
};

// the styles of face, up to the first 255
static size_t style_count(const mface_t &face)
{
    return std::ranges::find(face.styles, uint8_t(255)) - face.styles.begin();
}

// the luxels of face's 16-unit lightmap, all its styles
static size_t block_luxels(const mbsp_t &bsp, const mface_t &face)
{
    return style_count(face) * faceextents_t(face, bsp, LMSCALE_DEFAULT).numsamples();
}

// the bytes light takes in the lighting for a lightmap of luxels: whole groups of 4 luxels
static size_t spaced_bytes(size_t luxels)
{
    return 3 * ((luxels + 3) & ~size_t(3));
}

// the zero bytes the lighting ends with after its lightmaps: 3 bytes by 4 styles by the luxels the renderer may read
// past a lightmap that fits a page (2 x 127 + 2 x 128 + 4)
constexpr size_t lighting_margin = 6168;

// the DECOUPLED_LM records of bsp, one per face; none without the lump
static std::vector<bspx_decoupled_lm_perface> fine_records(const fs::path &bsp, const mbsp_t &data)
{
    const bspxentries_t bspx = KingpinBspx(bsp);
    const auto lump = bspx.find("DECOUPLED_LM");
    if (lump == bspx.end()) {
        return {};
    }
    EXPECT_EQ(lump->second.size(), 40 * data.dfaces.size());
    std::vector<bspx_decoupled_lm_perface> records;
    for (size_t i = 0; i < data.dfaces.size() && lump->second.size() == 40 * data.dfaces.size(); i++) {
        records.push_back(BSPX_DecoupledLM(bspx, int(i)));
    }
    return records;
}

// the world units across one luxel of a record along each of its axes
static qvec2f luxel_size(const bspx_decoupled_lm_perface &record)
{
    return {
        1 / qv::length(record.world_to_lm_space.row(0).xyz()), 1 / qv::length(record.world_to_lm_space.row(1).xyz())};
}

// the record of the face of the world at point facing normal
static bspx_decoupled_lm_perface record_at(
    const std::vector<bspx_decoupled_lm_perface> &records, const mbsp_t &bsp, const qvec3d &point, const qvec3d &normal)
{
    const mface_t *face = BSP_FindFaceAtPoint(&bsp, &bsp.dmodels.at(0), point, normal);
    EXPECT_NE(face, nullptr) << point;
    if (!face || records.empty()) {
        return {};
    }
    return records.at(Face_GetNum(&bsp, face));
}

// a func_group box of the floor texture with the given luxel size key
static std::string sized_group(const std::string &size, const qvec3d &mins, const qvec3d &maxs)
{
    return "{\n\"classname\" \"func_group\"\n\"_world_units_per_luxel\" \"" + size + "\"\n" +
           KingpinBox(mins, maxs, "kpc/floor 0 0 0 1 1 0 0 0") + "}\n";
}

// the text of a map in testmaps/kingpin
static std::string map_text(const std::string &name)
{
    std::ifstream f(KingpinMapsDir() / name);
    std::stringstream text;
    text << f.rdbuf();
    return text.str();
}

// kp_light_fine.map's text without its worldspawn _world_units_per_luxel
static std::string fine_map_without_key()
{
    std::string map = map_text("kp_light_fine.map");
    const std::string key = "\"_world_units_per_luxel\" \"8\"\n";
    const size_t at = map.find(key);
    EXPECT_NE(at, std::string::npos);
    return at == std::string::npos ? map : map.erase(at, key.size());
}

// no size anywhere: no fine lightmaps, and the lighting holds exactly each face's 16-unit lightmap and the margin
TEST_F(kingpinLightmaps, noSize)
{
    const auto [bsp, data] = KingpinLight("kp_light_room.map");
    EXPECT_FALSE(KingpinBspx(bsp).contains("DECOUPLED_LM"));
    size_t total = 0;
    for (const mface_t &face : data.dfaces) {
        if (face.lightofs < 0) {
            continue;
        }
        EXPECT_LE(size_t(face.lightofs) + 3 * block_luxels(data, face), data.dlightdata.size());
        total += spaced_bytes(block_luxels(data, face));
    }
    EXPECT_EQ(total + lighting_margin, data.dlightdata.size());
    EXPECT_EQ(KingpinLogCount("fine lightmaps"), 0);
}

TEST_F(kingpinLightmaps, fine)
{
    const auto [bsp, data] = KingpinLight("kp_light_fine.map");
    const auto records = fine_records(bsp, data);
    ASSERT_EQ(records.size(), data.dfaces.size());

    size_t total = 0;
    for (size_t i = 0; i < data.dfaces.size(); i++) {
        SCOPED_TRACE(i);
        const mface_t &face = data.dfaces[i];
        const bspx_decoupled_lm_perface &record = records[i];
        if (style_count(face) == 0) {
            continue;
        }
        // the 16-unit lightmap, still at lightofs
        ASSERT_GE(face.lightofs, 0);
        EXPECT_LE(size_t(face.lightofs) + 3 * block_luxels(data, face), data.dlightdata.size());
        // the fine lightmap, all its styles, inside the lighting
        const size_t fine_luxels = style_count(face) * record.lmwidth * record.lmheight;
        ASSERT_GE(record.offset, 0);
        EXPECT_LE(size_t(record.offset) + 3 * fine_luxels, data.dlightdata.size());
        total += spaced_bytes(block_luxels(data, face)) + spaced_bytes(fine_luxels);

        // 8 units a luxel (4 on the func_group's step), the face's extent along each axis plus one, within one luxel
        const qvec2f size = luxel_size(record);
        EXPECT_NEAR(size[0], size[1], 0.001f);
        EXPECT_TRUE(std::abs(size[0] - 8) < 0.001f || std::abs(size[0] - 4) < 0.001f) << size[0];
        for (int axis = 0; axis < 2; axis++) {
            const qvec3f row = record.world_to_lm_space.row(axis).xyz();
            float lo = INFINITY, hi = -INFINITY;
            for (int v = 0; v < face.numedges; v++) {
                const float s = qv::dot(row, Face_PointAtIndex(&data, &face, v));
                lo = std::min(lo, s);
                hi = std::max(hi, s);
            }
            const int luxels = axis == 0 ? record.lmwidth : record.lmheight;
            EXPECT_NEAR(luxels, hi - lo + 1, 1.f) << axis;
        }
    }
    // nothing else in the lighting but the margin
    EXPECT_EQ(total + lighting_margin, data.dlightdata.size());

    // the north wall's texture is scaled 2 x, the south wall's is not: the same luxel size
    EXPECT_EQ(luxel_size(record_at(records, data, {96, 256, 96}, {0, -1, 0})), qvec2f(8, 8));
    EXPECT_EQ(luxel_size(record_at(records, data, {96, 0, 96}, {0, 1, 0})), qvec2f(8, 8));
    // the func_group's 4: twice the luxels of 8 units along each axis of its 64 x 64 top
    const bspx_decoupled_lm_perface step = record_at(records, data, {304, 216, 32}, {0, 0, 1});
    EXPECT_EQ(luxel_size(step), qvec2f(4, 4));
    EXPECT_EQ(step.lmwidth - 1, 2 * (64 / 8));
    EXPECT_EQ(step.lmheight - 1, 2 * (64 / 8));
    EXPECT_EQ(KingpinLogCount("fine lightmaps for the whole map"), 0);
}

// the ceiling's fine lightmap above the point light is 29 luxels a side: luxel column and row 15 are their own, not
// copies of 14 (the luxel a single-precision index picks there)
TEST_F(kingpinLightmaps, noRepeatedLuxel)
{
    const auto [bsp, data] = KingpinLight("kp_light_fine.map");
    const auto records = fine_records(bsp, data);
    ASSERT_EQ(records.size(), data.dfaces.size());
    const bspx_decoupled_lm_perface ceiling = record_at(records, data, {96, 128, 192}, {0, 0, -1});
    ASSERT_EQ(ceiling.lmwidth, 29);
    ASSERT_EQ(ceiling.lmheight, 29);
    ASSERT_GE(ceiling.offset, 0);
    ASSERT_LE(size_t(ceiling.offset) + 3 * 29 * 29, data.dlightdata.size());
    const auto luxel = [&](int s, int t) {
        const auto at = data.dlightdata.begin() + ceiling.offset + 3 * (t * 29 + s);
        return std::vector<uint8_t>(at, at + 3);
    };
    bool column = false, row = false;
    for (int i = 0; i < 29; i++) {
        column |= luxel(14, i) != luxel(15, i);
        row |= luxel(i, 14) != luxel(i, 15);
    }
    EXPECT_TRUE(column);
    EXPECT_TRUE(row);
}

// the 16-unit lightmaps made from fine lightmaps of 16 units are within 8 of the directly lit ones, luxel by luxel:
// kp_light_fine without its keys, compiled once, lit plain and then with -world_units_per_luxel 16
TEST_F(kingpinLightmaps, copyNearDirect)
{
    std::string text = fine_map_without_key();
    const std::string group_key = "\"_world_units_per_luxel\" \"4\"\n";
    ASSERT_NE(text.find(group_key), std::string::npos);
    text.erase(text.find(group_key), group_key.size());
    const fs::path bsp = KingpinCompileText("fine_no_keys.map", text).bsp;
    const auto direct = KingpinFaceLightmaps(KingpinLightBsp(bsp).data);
    const auto copy = KingpinFaceLightmaps(KingpinLightBsp(bsp, {"-world_units_per_luxel", "16"}).data);
    ASSERT_EQ(copy.size(), direct.size());
    int largest = 0;
    for (size_t i = 0; i < direct.size(); i++) {
        ASSERT_EQ(copy[i].size(), direct[i].size()) << i;
        for (size_t k = 0; k < direct[i].size(); k++) {
            largest = std::max(largest, std::abs(int(direct[i][k]) - copy[i][k]));
        }
    }
    EXPECT_LE(largest, 8);
}

// the option on a map without the key gives the records of the key
TEST_F(kingpinLightmaps, optionAsKey)
{
    const auto [keyed_bsp, keyed] = KingpinLight("kp_light_fine.map");
    const auto [option_bsp, option] =
        KingpinLightText("fine_no_key.map", fine_map_without_key(), {"-world_units_per_luxel", "8"});
    const auto keyed_records = fine_records(keyed_bsp, keyed);
    const auto option_records = fine_records(option_bsp, option);
    ASSERT_EQ(keyed_records.size(), keyed.dfaces.size());
    ASSERT_EQ(option_records.size(), keyed_records.size());
    for (size_t i = 0; i < keyed_records.size(); i++) {
        SCOPED_TRACE(i);
        EXPECT_EQ(option_records[i].lmwidth, keyed_records[i].lmwidth);
        EXPECT_EQ(option_records[i].lmheight, keyed_records[i].lmheight);
        EXPECT_EQ(option_records[i].world_to_lm_space, keyed_records[i].world_to_lm_space);
    }
}

// an option wins over the worldspawn key, on the world's faces too
TEST_F(kingpinLightmaps, optionBeatsKey)
{
    const auto [bsp, data] = KingpinLight("kp_light_fine.map", {"-world_units_per_luxel", "16"});
    const auto records = fine_records(bsp, data);
    ASSERT_EQ(records.size(), data.dfaces.size());
    EXPECT_EQ(luxel_size(record_at(records, data, {96, 0, 96}, {0, 1, 0})), qvec2f(16, 16));
    EXPECT_EQ(luxel_size(record_at(records, data, {304, 216, 32}, {0, 0, 1})), qvec2f(4, 4));
}

// a func_group's size out of bounds or not finite: one warning per value with its count of faces, the map's size
// used. kpc-bsp reads "nan" as 0; a size past single precision in the texinfo file reads as infinite.
TEST_F(kingpinLightmaps, badGroupSize)
{
    const std::string groups =
        sized_group("0.5", {64, 64, 0}, {128, 128, 32}) + sized_group("1000", {192, 64, 0}, {256, 128, 32}) +
        sized_group("1000", {192, 192, 0}, {256, 256, 32}) + sized_group("nan", {320, 64, 0}, {384, 128, 32}) +
        sized_group("100", {320, 192, 0}, {384, 256, 32});
    const fs::path bsp = KingpinCompileText(
        "bad_group_size.map", KingpinWorldspawnKeys(KingpinRoomMap({}, groups), "\"_world_units_per_luxel\" \"8\"\n"))
                             .bsp;
    // the texinfo file kpc-bsp wrote beside the .bsp, its size 100 made 1e39
    const fs::path texinfo = fs::path(bsp).replace_extension("texinfo.json");
    const std::vector<uint8_t> bytes = KingpinReadFile(texinfo);
    std::string text(bytes.begin(), bytes.end());
    ASSERT_NE(text.find("100.0"), std::string::npos);
    for (size_t at = text.find("100.0"); at != std::string::npos; at = text.find("100.0", at)) {
        text.replace(at, 5, "1e39");
    }
    KingpinWriteText(texinfo, text);
    const mbsp_t data = KingpinLightBsp(bsp).data;

    for (const char *value : {"0.5", "1000", "inf", "0"}) {
        SCOPED_TRACE(value);
        EXPECT_EQ(KingpinLogCount(fmt::format("WARNING: \"_world_units_per_luxel\" \"{}\" on ", value)), 1);
    }
    EXPECT_EQ(KingpinLogCount(" faces is not a size from 4 to 128 units; the map's size is used"), 4);
    const auto records = fine_records(bsp, data);
    ASSERT_EQ(records.size(), data.dfaces.size());
    for (const qvec3d &top :
        {qvec3d{96, 96, 32}, qvec3d{224, 96, 32}, qvec3d{224, 224, 32}, qvec3d{352, 96, 32}, qvec3d{352, 224, 32}}) {
        EXPECT_EQ(luxel_size(record_at(records, data, top, {0, 0, 1})), qvec2f(8, 8)) << top;
    }
}

TEST_F(kingpinLightmaps, badWorldspawnSize)
{
    const auto [bsp, data] = KingpinLightText(
        "bad_world_size.map", KingpinWorldspawnKeys(KingpinRoomMap({}), "\"_world_units_per_luxel\" \"2\"\n"));
    EXPECT_EQ(KingpinLogCount("WARNING: worldspawn \"_world_units_per_luxel\" \"2\" is not a size from 4 to 128 units; "
                              "ignored"),
        1);
    EXPECT_EQ(KingpinLogCount(" faces is not a size"), 0);
    EXPECT_FALSE(KingpinBspx(bsp).contains("DECOUPLED_LM"));
}

// the worldspawn key without the underscore is ignored with a warning naming the key
TEST_F(kingpinLightmaps, worldspawnSpelling)
{
    const auto [bsp, data] = KingpinLightText(
        "world_spelling.map", KingpinWorldspawnKeys(KingpinRoomMap({}), "\"world_units_per_luxel\" \"8\"\n"));
    EXPECT_EQ(
        KingpinLogCount("WARNING: worldspawn \"world_units_per_luxel\" ignored: the key is \"_world_units_per_luxel\""),
        1);
    EXPECT_FALSE(KingpinBspx(bsp).contains("DECOUPLED_LM"));
}

TEST_F(kingpinLightmaps, badOption)
{
    for (const char *size : {"2", "200"}) {
        SCOPED_TRACE(size);
        EXPECT_THAT([&] { KingpinLight("kp_light_room.map", {"-world_units_per_luxel", size}); },
            testing::ThrowsMessage<std::exception>(testing::HasSubstr(
                fmt::format("-world_units_per_luxel needs a size from 4 to 128 units, not {}", size))));
    }
    EXPECT_THROW(KingpinLight("kp_light_room.map", {"-world_units_per_luxel", "nan"}), std::exception);
}

// the options that leave a face without its 16-unit lightmap are refused, each naming itself; -facestyles 4 and the
// HDR copies are not
TEST_F(kingpinLightmaps, refusedOptions)
{
    for (const std::vector<std::string> &args : std::vector<std::vector<std::string>>{{"-lightmap_scale", "8"},
             {"-lmshift", "3"}, {"-novanilla"}, {"-bspxonly"}, {"-lit2"}, {"-facestyles", "8"}}) {
        SCOPED_TRACE(args[0]);
        EXPECT_THAT([&] { KingpinLight("kp_light_room.map", args); },
            testing::ThrowsMessage<std::exception>(testing::AllOf(
                testing::HasSubstr(args[0]), testing::HasSubstr("Kingpin reads a 16-unit lightmap at each face"))));
    }
    for (const std::vector<std::string> &args :
        std::vector<std::vector<std::string>>{{"-facestyles", "4"}, {"-hdr"}, {"-bspxhdr"}}) {
        SCOPED_TRACE(args[0]);
        EXPECT_NO_THROW(KingpinLight("kp_light_room.map", args));
    }
}

// a worldspawn key that sets one of those options is ignored with one warning: with fine lightmaps of 8 units, every
// face gets the 16-unit lightmap of the run without the key, and no LMSHIFT, RGBLIGHTING, LIGHTINGDIR or .lit file
// is written
TEST_F(kingpinLightmaps, ignoredKeys)
{
    const auto plain = KingpinFaceLightmaps(KingpinLight("kp_light_room.map", {"-world_units_per_luxel", "8"}).data);
    const std::string room = map_text("kp_light_room.map");
    size_t warnings = 0;
    for (const auto &[key, value] :
        std::vector<std::pair<std::string, std::string>>{{"_lightmap_scale", "8"}, {"lightmap_scale", "8"},
            {"_lmshift", "3"}, {"_novanilla", "1"}, {"_bspxonly", "1"}, {"_lit2", "1"}, {"_facestyles", "8"}}) {
        SCOPED_TRACE(key);
        const auto [bsp, data] = KingpinLightText("room" + key + ".map",
            KingpinWorldspawnKeys(room, fmt::format("\"{}\" \"{}\"\n", key, value)), {"-world_units_per_luxel", "8"});
        EXPECT_EQ(KingpinLogCount(fmt::format("WARNING: worldspawn \"{}\" ignored: Kingpin reads", key)), 1);
        EXPECT_EQ(KingpinLogCount("WARNING: worldspawn \""), ++warnings);
        const bspxentries_t bspx = KingpinBspx(bsp);
        EXPECT_FALSE(bspx.contains("LMSHIFT") || bspx.contains("RGBLIGHTING") || bspx.contains("LIGHTINGDIR"));
        EXPECT_FALSE(fs::exists(fs::path(bsp).replace_extension("lit")));
        EXPECT_EQ(KingpinFaceLightmaps(data), plain);
    }
}

// only a func_group carries a size: the whole map gets fine lightmaps at 16 units, said once
TEST_F(kingpinLightmaps, groupOnly)
{
    const auto [bsp, data] =
        KingpinLightText("group_only.map", KingpinRoomMap({}, sized_group("4", {64, 64, 0}, {128, 128, 32})));
    EXPECT_EQ(KingpinLogCount("fine lightmaps for the whole map at 16 units: "), 1);
    EXPECT_EQ(KingpinLogCount(" faces carry a size"), 1);
    const auto records = fine_records(bsp, data);
    ASSERT_EQ(records.size(), data.dfaces.size());
    EXPECT_EQ(luxel_size(record_at(records, data, {96, 96, 32}, {0, 0, 1})), qvec2f(4, 4));
    EXPECT_EQ(luxel_size(record_at(records, data, {256, 256, 0}, {0, 0, 1})), qvec2f(16, 16));
}

// kp_light_room lit, given an LMSHIFT lump of shifts, and lit again
static kingpin_compiled_t relit_with_lmshift(std::vector<uint8_t> shifts)
{
    fs::path bsp = KingpinLight("kp_light_room.map").bsp;
    bspdata_t bspdata;
    LoadBSPFile(bsp, &bspdata);
    bspdata.bspx.transfer("LMSHIFT", std::move(shifts));
    WriteBSPFile(bsp, &bspdata);
    EXPECT_TRUE(KingpinBspx(bsp).contains("LMSHIFT"));
    return KingpinLightBsp(bsp);
}

// an LMSHIFT lump light cannot use is left out with a warning: one byte short, or a shift above 30
TEST_F(kingpinLightmaps, lmshiftBounded)
{
    const size_t faces = KingpinLight("kp_light_room.map").data.dfaces.size();
    ASSERT_GT(faces, 0u);
    std::vector<uint8_t> big(faces - 1, 0);
    big.push_back(200);
    size_t warnings = 0;
    for (const std::vector<uint8_t> &shifts : {std::vector<uint8_t>(faces - 1, 4), big}) {
        SCOPED_TRACE(shifts.size());
        const auto [bsp, data] = relit_with_lmshift(shifts);
        EXPECT_EQ(
            KingpinLogCount("WARNING: LMSHIFT lump ignored: it needs one shift from 0 to 30 per face"), ++warnings);
        EXPECT_FALSE(KingpinBspx(bsp).contains("LMSHIFT"));
        size_t total = 0;
        for (const mface_t &face : data.dfaces) {
            total += face.lightofs < 0 ? 0 : spaced_bytes(block_luxels(data, face));
        }
        EXPECT_EQ(total + lighting_margin, data.dlightdata.size());
    }
}

// kpc_light_main's exit on bsp, with -path testmaps/kingpin and the extra arguments
static int light_exit(const fs::path &bsp, const std::vector<std::string> &extra = {})
{
    std::vector<std::string> args{"-noverbose", "-path", KingpinMapsDir().string()};
    args.insert(args.end(), extra.begin(), extra.end());
    args.push_back(bsp.string());
    return kpc_light_main(args);
}

// the rounded mean per channel of the style-0 lightmaps of faces (style 0 first in each), all their luxels pooled
static qvec3b pooled_tone(const mbsp_t &bsp, const std::vector<const mface_t *> &faces)
{
    std::array<uint64_t, 3> sum{};
    size_t luxels = 0;
    for (const mface_t *face : faces) {
        EXPECT_EQ(face->styles[0], 0);
        const size_t n = faceextents_t(*face, bsp, LMSCALE_DEFAULT).numsamples();
        for (size_t i = 0; i < 3 * n; i++) {
            sum[i % 3] += bsp.dlightdata.at(size_t(face->lightofs) + i);
        }
        luxels += n;
    }
    EXPECT_GT(luxels, 0u);
    qvec3b tone;
    for (int c = 0; c < 3; c++) {
        tone[c] = uint8_t(std::lround(double(sum[c]) / double(std::max<size_t>(luxels, 1))));
    }
    return tone;
}

// the bytes from face's lightofs to the next lightmap's, or to the lighting's margin
static std::vector<uint8_t> lightmap_block(const mbsp_t &bsp, const mface_t &face)
{
    size_t end = bsp.dlightdata.size() - lighting_margin;
    for (const mface_t &other : bsp.dfaces) {
        if (other.lightofs > face.lightofs) {
            end = std::min(end, size_t(other.lightofs));
        }
    }
    return {bsp.dlightdata.begin() + face.lightofs, bsp.dlightdata.begin() + end};
}

// the one value of face's flat lightmap: style 0 alone, 3 bytes for each luxel of its 16-unit size with two more luxels
// on each axis, all alike
static qvec3b flat_tone(const mbsp_t &bsp, size_t face)
{
    const mface_t &f = bsp.dfaces.at(face);
    EXPECT_GE(f.lightofs, 0);
    EXPECT_EQ(style_count(f), 1u);
    EXPECT_EQ(f.styles[0], 0);
    if (f.lightofs < 0) {
        return {};
    }
    const faceextents_t extents(f, bsp, LMSCALE_DEFAULT);
    const std::vector<uint8_t> lightmap = lightmap_block(bsp, f);
    EXPECT_EQ(lightmap.size(), 3u * (extents.width() + 2) * (extents.height() + 2));
    if (lightmap.size() < 3) {
        return {};
    }
    const qvec3b tone{lightmap[0], lightmap[1], lightmap[2]};
    for (size_t i = 0; i < lightmap.size(); i++) {
        EXPECT_EQ(lightmap[i], tone[i % 3]) << i;
    }
    return tone;
}

// the face of the world at point facing normal; its index
static size_t face_at(const mbsp_t &bsp, const qvec3d &point, const qvec3d &normal)
{
    const mface_t *face = BSP_FindFaceAtPoint(&bsp, &bsp.dmodels.at(0), point, normal);
    EXPECT_NE(face, nullptr) << point;
    return face ? size_t(face - bsp.dfaces.data()) : bsp.dfaces.size();
}

// A face whose texture axes span no volume with its normal gets a flat style-0 lightmap, two luxels larger on each axis
// than its 16-unit size (the last one ends where the lighting's margin starts): the tone of the lit faces sharing an
// edge with it (block A's top), else of every lit face (block B, all of whose faces have such axes); with and without
// fine lightmaps (their records stay at -1), and in QBSP. A face whose texture coordinates are past the renderer's
// bounds keeps none.
TEST_F(kingpinLightmaps, degenerateAxesFlat)
{
    const std::string text = KingpinRoomMap(KingpinBox({192, 192, 0}, {320, 320, 64}, "kpc/floor 3 5 0 1 1 0 0 0") +
                                            KingpinBox({64, 64, 128}, {128, 128, 192}, "kpc/floor 7 9 0 1 1 0 0 0"));
    auto [bsp, data] = KingpinCompileText("degenerate_axes.map", text);
    // A's top and its four sides
    const qvec3d top{256, 256, 64};
    const std::array<std::pair<qvec3d, qvec3d>, 4> sides{{{{192, 256, 32}, {-1, 0, 0}}, {{320, 256, 32}, {1, 0, 0}},
        {{256, 192, 32}, {0, -1, 0}}, {{256, 320, 32}, {0, 1, 0}}}};
    // the texinfos edited: A's top's; B's top and bottom's, its X sides', its Y sides'
    const std::array<std::pair<qvec3d, qvec3d>, 4> to_edit{
        {{top, {0, 0, 1}}, {{96, 96, 192}, {0, 0, 1}}, {{128, 96, 160}, {1, 0, 0}}, {{96, 128, 160}, {0, 1, 0}}}};
    std::vector<int32_t> edited;
    for (const auto &[point, normal] : to_edit) {
        const size_t face = face_at(data, point, normal);
        ASSERT_LT(face, data.dfaces.size());
        edited.push_back(data.dfaces[face].texinfo);
    }
    bspdata_t bspdata;
    LoadBSPFile(bsp, &bspdata);
    auto &texinfos = std::get<q2bsp_t>(bspdata.bsp).texinfo;
    for (size_t k = 0; k < edited.size(); k++) {
        texvecf &vecs = texinfos.at(size_t(edited[k])).vecs;
        vecs.set_row(0, {1, 0, 0, 0});
        vecs.set_row(1, k == 3 ? qvec4f{0, 1, 0, 0} : qvec4f{0, 0, -1, 0});
    }
    WriteBSPFile(bsp, &bspdata);
    // the same with A's top's coordinates past the renderer's bounds
    const fs::path far = KingpinTestDir() / "degenerate_axes_far.bsp";
    texinfos.at(size_t(edited[0])).vecs.set_row(0, {1, 0, 0, 2000000});
    WriteBSPFile(far, &bspdata);

    const auto edited_texinfo = [&edited](const mface_t &face) {
        return std::ranges::find(edited, face.texinfo) != edited.end();
    };
    // light's lit faces whose axes were not edited: the tone of B, which has no lit neighbour
    const auto map_tone = [&edited_texinfo](const mbsp_t &lit) {
        std::vector<const mface_t *> faces;
        for (const mface_t &face : lit.dfaces) {
            if (face.lightofs >= 0 && !edited_texinfo(face)) {
                faces.push_back(&face);
            }
        }
        return pooled_tone(lit, faces);
    };
    const auto side_tone = [&sides](const mbsp_t &lit) {
        std::vector<const mface_t *> faces;
        for (const auto &[point, normal] : sides) {
            const size_t face = face_at(lit, point, normal);
            if (face < lit.dfaces.size()) {
                faces.push_back(&lit.dfaces[face]);
            }
        }
        return pooled_tone(lit, faces);
    };
    const std::string count_line = " faces with texture axes light cannot use have a flat lightmap";
    size_t warnings = 0;
    size_t runs = 0;
    for (const std::vector<std::string> &extra :
        std::vector<std::vector<std::string>>{{}, {"-world_units_per_luxel", "8"}}) {
        SCOPED_TRACE(extra.size());
        EXPECT_EQ(light_exit(bsp, extra), 0);
        const mbsp_t lit = KingpinLoad(bsp);
        const auto records = fine_records(bsp, lit);
        const qvec3b b_tone = map_tone(lit);
        size_t flat = 0;
        for (size_t i = 0; i < lit.dfaces.size(); i++) {
            if (!edited_texinfo(lit.dfaces[i])) {
                continue;
            }
            SCOPED_TRACE(i);
            flat++;
            const qvec3b tone = flat_tone(lit, i);
            if (lit.dfaces[i].texinfo == edited[0]) {
                EXPECT_EQ(faceextents_t(lit.dfaces[i], lit, LMSCALE_DEFAULT).lmsize(), qvec2i(9, 1));
                EXPECT_EQ(tone, side_tone(lit));
            } else {
                EXPECT_EQ(faceextents_t(lit.dfaces[i], lit, LMSCALE_DEFAULT).numsamples(), 5);
                EXPECT_EQ(tone, b_tone);
            }
            if (!extra.empty()) {
                ASSERT_EQ(records.size(), lit.dfaces.size());
                EXPECT_EQ(records[i].offset, -1);
            }
        }
        EXPECT_EQ(flat, 7u);
        // the last flat lightmap, of a face whose corners all lie on one texture coordinate that is a multiple of 16,
        // ends where the lighting's margin starts, two luxels larger on each axis than light's size
        const auto last = std::ranges::max_element(lit.dfaces, {}, &mface_t::lightofs);
        ASSERT_TRUE(edited_texinfo(*last));
        std::array<std::set<double>, 2> coordinates;
        for (int32_t k = 0; k < last->numedges; k++) {
            const qvec2f st = Face_WorldToTexCoord(&lit, &*last, Face_PointAtIndex(&lit, &*last, k));
            coordinates[0].insert(st[0]);
            coordinates[1].insert(st[1]);
        }
        EXPECT_TRUE(std::ranges::any_of(coordinates,
            [](const std::set<double> &axis) { return axis.size() == 1 && std::fmod(*axis.begin(), 16.0) == 0.0; }));
        const faceextents_t last_extents(*last, lit, LMSCALE_DEFAULT);
        EXPECT_EQ(size_t(last->lightofs) + 3 * size_t(last_extents.width() + 2) * size_t(last_extents.height() + 2),
            lit.dlightdata.size() - lighting_margin);
        EXPECT_GE(lit.dfaces.at(face_at(lit, {256, 100, 0}, {0, 0, 1})).lightofs, 0);
        warnings += 7;
        EXPECT_EQ(KingpinLogCount("Bad texture axes on face"), warnings);
        EXPECT_EQ(KingpinLogCount("7" + count_line), ++runs);
    }

    // QBSP: A's top edited in the generic form, lit, still QBSP
    fs::path qbsp = KingpinTestDir() / "degenerate_axes_qbsp.bsp";
    KingpinRun({"-qbsp"}, KingpinTestDir() / "degenerate_axes.map", qbsp);
    bspdata_t qbspdata;
    LoadBSPFile(qbsp, &qbspdata);
    ASSERT_TRUE(ConvertBSPFormat(&qbspdata, &bspver_generic));
    mbsp_t &generic = std::get<mbsp_t>(qbspdata.bsp);
    const size_t qbsp_top = face_at(generic, top, {0, 0, 1});
    ASSERT_LT(qbsp_top, generic.dfaces.size());
    texvecf &vecs = generic.texinfo.at(size_t(generic.dfaces[qbsp_top].texinfo)).vecs;
    vecs.set_row(0, {1, 0, 0, 0});
    vecs.set_row(1, {0, 0, -1, 0});
    ASSERT_TRUE(ConvertBSPFormat(&qbspdata, &bspver_kp_qbsp));
    WriteBSPFile(qbsp, &qbspdata);
    EXPECT_EQ(light_exit(qbsp), 0);
    const std::vector<uint8_t> file = KingpinReadFile(qbsp);
    ASSERT_GE(file.size(), 4u);
    EXPECT_EQ(std::string(file.begin(), file.begin() + 4), "QBSP");
    const mbsp_t lit_qbsp = KingpinLoad(qbsp);
    EXPECT_EQ(flat_tone(lit_qbsp, qbsp_top), side_tone(lit_qbsp));
    EXPECT_EQ(KingpinLogCount("1" + count_line), 1u);

    // out of range: A's top keeps no lightmap, B's faces are flat
    EXPECT_EQ(light_exit(far), 0);
    const mbsp_t lit_far = KingpinLoad(far);
    const qvec3b b_tone = map_tone(lit_far);
    for (size_t i = 0; i < lit_far.dfaces.size(); i++) {
        const mface_t &face = lit_far.dfaces[i];
        SCOPED_TRACE(i);
        if (face.texinfo == edited[0]) {
            EXPECT_EQ(face.lightofs, -1);
            EXPECT_TRUE(std::ranges::all_of(face.styles, [](uint8_t style) { return style == 255; }));
        } else if (edited_texinfo(face)) {
            EXPECT_EQ(flat_tone(lit_far, i), b_tone);
        }
    }
    EXPECT_EQ(KingpinLogCount("6" + count_line), 1u);
}

// the end of the furthest lightmap in bsp's lighting, light's 16-unit ones and fine ones, each with its padding to a
// whole group of 4 luxels
static size_t lightmaps_end(const fs::path &path, const mbsp_t &bsp)
{
    const std::vector<bspx_decoupled_lm_perface> records = fine_records(path, bsp);
    size_t end = 0;
    for (size_t i = 0; i < bsp.dfaces.size(); i++) {
        const mface_t &face = bsp.dfaces[i];
        if (face.lightofs >= 0) {
            end = std::max(end, size_t(face.lightofs) + spaced_bytes(block_luxels(bsp, face)));
        }
        if (i < records.size() && records[i].offset >= 0) {
            const size_t luxels = style_count(face) * records[i].lmwidth * records[i].lmheight;
            end = std::max(end, size_t(records[i].offset) + spaced_bytes(luxels));
        }
    }
    return end;
}

// the lighting ends with the margin, its zero bytes right after the furthest end of any lightmap, in IBSP and QBSP,
// with and without fine lightmaps; the file keeps its format
TEST_F(kingpinLightmaps, lightingMargin)
{
    for (const std::string format : {"IBSP", "QBSP"}) {
        SCOPED_TRACE(format);
        const fs::path bsp = KingpinCompile(
            "kp_light_room.map", format == "QBSP" ? std::vector<std::string>{"-qbsp"} : std::vector<std::string>{})
                                 .bsp;
        for (const std::vector<std::string> &extra :
            std::vector<std::vector<std::string>>{{}, {"-world_units_per_luxel", "8"}}) {
            SCOPED_TRACE(extra.size());
            EXPECT_EQ(light_exit(bsp, extra), 0);
            const std::vector<uint8_t> file = KingpinReadFile(bsp);
            ASSERT_GE(file.size(), 4u);
            EXPECT_EQ(std::string(file.begin(), file.begin() + 4), format);
            const mbsp_t lit = KingpinLoad(bsp);
            EXPECT_EQ(fine_records(bsp, lit).empty(), extra.empty());
            ASSERT_GT(lit.dlightdata.size(), lighting_margin);
            EXPECT_EQ(lightmaps_end(bsp, lit), lit.dlightdata.size() - lighting_margin);
            EXPECT_TRUE(std::all_of(
                lit.dlightdata.end() - lighting_margin, lit.dlightdata.end(), [](uint8_t byte) { return byte == 0; }));
        }
    }
}
