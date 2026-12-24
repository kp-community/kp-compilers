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

// Kingpin's brush contents, surface flags and faces. The numbers are the contents and flags of Kingpin maps, as
// observed from the original tools' output.

#include "kingpin_test.hh"

#include <qbsp/qbsp.hh>
#include <common/bsputils.hh>
#include <common/entdata.h>
#include <common/gamedef_kingpin.hh>
#include <common/settings.hh>

#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <tuple>

class kingpinQbsp : public kingpin_test
{
};

// the brush of model in slot k has contents brush, and the leaf at its centre contents leaf
static void expect_slot(const mbsp_t &bsp, int k, uint32_t brush, uint32_t leaf, int model = 0)
{
    const qvec3d centre = KingpinSlot(k);
    const std::optional<int32_t> contents = KingpinBrushContents(bsp, centre, model);
    ASSERT_TRUE(contents.has_value()) << "no brush in slot " << k;
    EXPECT_EQ(fmt::format("{:#x}", uint32_t(*contents)), fmt::format("{:#x}", brush)) << "brush in slot " << k;
    EXPECT_EQ(fmt::format("{:#x}", uint32_t(KingpinLeaf(bsp, centre, model)->contents)), fmt::format("{:#x}", leaf))
        << "leaf in slot " << k;
}

// the texinfo of the top face of the brush in slot k
static const mtexinfo_t *top_texinfo(const mbsp_t &bsp, int k, int model = 0)
{
    return KingpinFaceTexinfo(bsp, KingpinSlot(k) + qvec3d{0, 0, 64}, {0, 0, 1}, model);
}

// the warnings naming a face of the brush after the comment "// slot k:" in a map of testmaps/kingpin
static size_t brush_warnings(const std::string &map, int k)
{
    std::ifstream f(KingpinMapsDir() / map);
    const std::string marker = fmt::format("// slot {}:", k);
    int n = 0;
    for (std::string line; std::getline(f, line);) {
        n++;
        if (line.starts_with(marker)) {
            break;
        }
    }
    // the comment, "{", then the six faces
    size_t warnings = 0;
    for (int face = n + 2; face < n + 8; face++) {
        warnings += KingpinLogCount(fmt::format("{}[line {}]: brush has multiple face contents", map, face));
    }
    return warnings;
}

TEST_F(kingpinQbsp, hintAndSkipFaces)
{
    const auto [bsp, data] = KingpinCompile("kp_hint_skip.map");

    for (int k : {0, 1}) {
        EXPECT_EQ(KingpinLeaf(data, KingpinSlot(k))->contents, 0) << k;
    }
    for (const mface_t &face : data.dfaces) {
        EXPECT_EQ(Face_Texinfo(&data, &face)->flags.native_q2 & 0x300, 0);
    }
}

TEST_F(kingpinQbsp, contentsBitWithoutType)
{
    const auto [bsp, data] = KingpinCompile("kp_alpha.map");

    expect_slot(data, 0, 0x81, 0x1);
    expect_slot(data, 1, 0x101, 0x1);
    expect_slot(data, 2, 0x401, 0x1);
    expect_slot(data, 3, 0x1001, 0x1);
    expect_slot(data, 4, 0x40001, 0x1);
    expect_slot(data, 5, 0x800001, 0x1);
    expect_slot(data, 6, 0x20000001, 0x1);
}

TEST_F(kingpinQbsp, alphaOnSolidBrushes)
{
    const auto [bsp, data] = KingpinCompile("kp_alpha.map");

    for (int k : {7, 8, 9, 10, 11, 12, 14}) {
        expect_slot(data, k, 0x10000082, 0x10000082);
    }
    expect_slot(data, 13, 0x18000082, 0x18000082);
    // func_wall
    expect_slot(data, 15, 0x10000082, 0x10000082, 1);
}

TEST_F(kingpinQbsp, alphaOrTransOnOneFace)
{
    const auto [bsp, data] = KingpinCompile("kp_alpha_mixed.map");

    expect_slot(data, 0, 0x10000082, 0x10000082);
    expect_slot(data, 1, 0x10000082, 0x10000082);
    expect_slot(data, 2, 0x18000002, 0x18000002);
    expect_slot(data, 3, 0x18000002, 0x18000002);

    // upstream's warning names the brushes with TRANS33 on one face
    EXPECT_EQ(brush_warnings("kp_alpha_mixed.map", 2), 1);
    EXPECT_EQ(brush_warnings("kp_alpha_mixed.map", 3), 1);
}

TEST_F(kingpinQbsp, mapperTranslucentKept)
{
    const auto [bsp, data] = KingpinCompile("kp_alpha_mixed.map");

    expect_slot(data, 4, 0x10000001, 0x1);
    expect_slot(data, 5, 0x10000081, 0x1);
}

TEST_F(kingpinQbsp, alphaWithContentType)
{
    const auto [bsp, data] = KingpinCompile("kp_alpha_mixed.map");

    expect_slot(data, 6, 0x10000020, 0x10000020);
    expect_slot(data, 7, 0x10000040, 0x10000040);
    expect_slot(data, 8, 0x10000002, 0x10000002);
    expect_slot(data, 9, 0x10000004, 0x10000004);
    expect_slot(data, 10, 0x100000c0, 0x100000c0);
    expect_slot(data, 11, 0x18000002, 0x18000002);
    expect_slot(data, 12, 0x18000040, 0x18000040);
}

TEST_F(kingpinQbsp, trans33And66)
{
    const auto [bsp, data] = KingpinCompile("kp_trans.map");

    expect_slot(data, 0, 0x18000002, 0x18000002);
    expect_slot(data, 1, 0x18000002, 0x18000002);
}

// the contents of the brush and of the leaf at the centre of a brush of contents and flags on all its faces in the room
static std::pair<uint32_t, uint32_t> one_brush(const std::string &name, uint32_t contents, uint32_t flags)
{
    const fs::path map = KingpinTestDir() / (name + ".map");
    KingpinWriteText(
        map, KingpinRoomMap(KingpinBox({240, 240, 0}, {272, 272, 128},
                 fmt::format("kpc/wall 0 0 0 1 1 {} {} 0", contents, flags))));
    const mbsp_t data = KingpinCompile(map).data;
    const qvec3d centre{256, 256, 64};
    return {uint32_t(KingpinBrushContents(data, centre).value_or(-1)), uint32_t(KingpinLeaf(data, centre)->contents)};
}

TEST_F(kingpinQbsp, mapperAlphaKeptWithTrans)
{
    for (const uint32_t contents : {0x80, 0x82}) {
        for (const uint32_t flags : {0x10, 0x20}) {
            const auto [brush, leaf] = one_brush(fmt::format("alpha_{:x}_{:x}", contents, flags), contents, flags);
            EXPECT_EQ(brush, 0x18000082) << fmt::format("contents {:#x}, flags {:#x}", contents, flags);
            EXPECT_EQ(leaf, 0x18000082) << fmt::format("contents {:#x}, flags {:#x}", contents, flags);
        }
    }
}

TEST_F(kingpinQbsp, mapperAlphaKeptWithOtherBits)
{
    const std::array<std::pair<uint32_t, uint32_t>, 3> cases{
        {{0x18000082, 0x1001010}, {0x18000086, 0x800020}, {0x180000c2, 0x1010}}};
    for (const auto &[contents, flags] : cases) {
        const auto [brush, leaf] = one_brush(fmt::format("alpha_{:x}_{:x}", contents, flags), contents, flags);
        EXPECT_EQ(brush, contents) << fmt::format("contents {:#x}, flags {:#x}", contents, flags);
        EXPECT_EQ(leaf, contents) << fmt::format("contents {:#x}, flags {:#x}", contents, flags);
    }
}

TEST_F(kingpinQbsp, twoVisibleContents)
{
    const auto [bsp, data] = KingpinCompile("kp_mixed_contents.map");

    expect_slot(data, 0, 0x21, 0x1);
    expect_slot(data, 1, 0x3, 0x1);
}

TEST_F(kingpinQbsp, mistAndAuxNotDetail)
{
    const auto [bsp, data] = KingpinCompile("kp_mixed_contents.map");

    expect_slot(data, 2, 0x40, 0x40);
    expect_slot(data, 3, 0x4, 0x4);
    expect_slot(data, 4, 0x10000040, 0x10000040);
    expect_slot(data, 5, 0xc0, 0xc0);
}

TEST_F(kingpinQbsp, monsterContents)
{
    const auto [bsp, data] = KingpinCompile("kp_mixed_contents.map");

    expect_slot(data, 6, 0x2000001, 0x1);
    expect_slot(data, 7, 0x4000001, 0x1);
}

TEST_F(kingpinQbsp, contentsBits13And14)
{
    const auto [bsp, data] = KingpinCompile("kp_contents_13_14.map");

    expect_slot(data, 0, 0x2001, 0x1);
    expect_slot(data, 1, 0x4001, 0x1);
    expect_slot(data, 2, 0x2020, 0x2020);
    expect_slot(data, 3, 0x4002, 0x4002);
}

TEST_F(kingpinQbsp, surfaceBit25)
{
    const auto [bsp, data] = KingpinCompile("kp_surface_bits.map");

    expect_slot(data, 14, 0x1, 0x1);
    const mtexinfo_t *texinfo = top_texinfo(data, 14);
    ASSERT_NE(texinfo, nullptr);
    EXPECT_EQ(texinfo->flags.native_q2, 0x2000000);
}

TEST_F(kingpinQbsp, flagsAndValuePassThrough)
{
    const auto [bsp, data] = KingpinCompile("kp_surface_bits.map");

    const std::pair<uint32_t, int32_t> expected[] = {
        {0x400, 77}, {0x80800, 5}, {0x80000000, 1}, {0x4000, 0}, {0x800000, 0}};
    for (int k = 15; k <= 19; k++) {
        expect_slot(data, k, 0x1, 0x1);
        const mtexinfo_t *texinfo = top_texinfo(data, k);
        ASSERT_NE(texinfo, nullptr) << k;
        EXPECT_EQ(uint32_t(texinfo->flags.native_q2), expected[k - 15].first) << k;
        EXPECT_EQ(texinfo->value, expected[k - 15].second) << k;
    }
}

TEST_F(kingpinQbsp, surface2000AddsContents)
{
    const auto [bsp, data] = KingpinCompile("kp_surface_2000.map");

    expect_slot(data, 0, 0x40000001, 0x1);
    expect_slot(data, 1, 0x40000001, 0x1);
    expect_slot(data, 2, 0x40000001, 0x1);
    expect_slot(data, 3, 0x40000002, 0x40000002);
    expect_slot(data, 4, 0x40000020, 0x40000020);
    expect_slot(data, 5, 0x50000082, 0x50000082);
    expect_slot(data, 6, 0x58000002, 0x58000002);
    expect_slot(data, 7, 0x40000001, 0x1);
    // func_wall
    expect_slot(data, 8, 0x40000001, 0x1, 1);
}

TEST_F(kingpinQbsp, nodrawFacesEmitted)
{
    const auto [bsp, data] = KingpinCompile("kp_nodraw.map");

    // the six sides of the world brush and of the func_wall, each with a NODRAW face
    for (int model : {0, 1}) {
        const dmodelh2_t &m = data.dmodels.at(model);
        std::set<std::tuple<double, double, double>> sides;
        for (int i = m.firstface; i < m.firstface + m.numfaces; i++) {
            const mface_t &face = data.dfaces[i];
            if (Face_Texinfo(&data, &face)->flags.native_q2 == 0x80) {
                const qvec3d normal = Face_Normal(&data, &face);
                sides.emplace(normal[0], normal[1], normal[2]);
            }
        }
        EXPECT_EQ(sides.size(), 6) << "model " << model;
    }

    // the sky window keeps SKY | LIGHT | NODRAW
    const mtexinfo_t *sky = KingpinFaceTexinfo(data, {416, 416, 256}, {0, 0, -1});
    ASSERT_NE(sky, nullptr);
    EXPECT_EQ(sky->flags.native_q2, 0x85);
    EXPECT_EQ(sky->value, 300);
}

TEST_F(kingpinQbsp, subdivision240)
{
    const auto [bsp, data] = KingpinCompile("kp_big_faces.map");

    // the default arguments leave subdivision at 240
    EXPECT_EQ(qbsp_options.subdivide.value(), 240);
    for (const mface_t &face : data.dfaces) {
        const mtexinfo_t *texinfo = Face_Texinfo(&data, &face);
        for (int axis = 0; axis < 2; axis++) {
            double lo = INFINITY, hi = -INFINITY;
            for (int e = 0; e < face.numedges; e++) {
                const double v =
                    qv::dot(qvec3d(Face_PointAtIndex(&data, &face, e)), qvec3d(texinfo->vecs.row(axis).xyz()));
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
            EXPECT_LE(std::ceil(hi) - std::floor(lo), 240);
        }
    }
}

// the engine's surface extents (bounds starting at 999999 and -99999, in floats) fit its lightmap page on every face,
// although the +x wall's texture offsets are -200003 and 1200007: qbsp moves them by whole widths and heights of its
// 96 x 80 texture, and by multiples of 921600 for a texture it cannot find. Offsets inside the bounds are kept, an
// offset that is not a finite number is reset with the parser's repair warning, and an ordinary map gains no texinfo.
TEST_F(kingpinQbsp, farTextureOffsets)
{
    const auto [bsp, data] = KingpinCompile("kp_far_texture.map");

    // the engine's page rule (GL_LightmapFits): w luxels wide and h high fit a 128 x 128 page
    const auto fits_page = [](int w, int h) { return w > 0 && w < 128 && h > 0 && h <= 128; };
    for (const mface_t &face : data.dfaces) {
        const mtexinfo_t *texinfo = Face_Texinfo(&data, &face);
        int luxels[2];
        for (int axis = 0; axis < 2; axis++) {
            float lo = 999999, hi = -99999;
            for (int e = 0; e < face.numedges; e++) {
                const float v = qv::dot(Face_PointAtIndex(&data, &face, e), texinfo->vecs.row(axis).xyz()) +
                                texinfo->vecs.at(axis, 3);
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
            luxels[axis] = int(std::ceil(hi / 16) - std::floor(lo / 16)) + 1;
        }
        EXPECT_TRUE(fits_page(luxels[0], luxels[1])) << luxels[0] << " x " << luxels[1] << " luxels";
    }

    // the width goes with s, the height with t: -200003 + 2083 x 96 and 1200007 - 14998 x 80
    const mtexinfo_t *far_wall = KingpinFaceTexinfo(data, {256, 128, 128}, {-1, 0, 0});
    ASSERT_NE(far_wall, nullptr);
    EXPECT_EQ(far_wall->vecs.row(0).xyz(), qvec3f(0, 1, 0));
    EXPECT_EQ(far_wall->vecs.row(1).xyz(), qvec3f(0, 0, -1));
    EXPECT_EQ(far_wall->vecs.at(0, 3), -35);
    EXPECT_EQ(far_wall->vecs.at(1, 3), 167);

    const mtexinfo_t *ceiling = KingpinFaceTexinfo(data, {128, 128, 256}, {0, 0, -1});
    ASSERT_NE(ceiling, nullptr);
    EXPECT_EQ(ceiling->vecs.at(0, 3), 50000);
    EXPECT_EQ(ceiling->vecs.at(1, 3), -50000);

    const fs::path missing_map = KingpinTestDir() / "far_missing.map";
    KingpinWriteText(missing_map,
        KingpinRoomMap(KingpinBox({240, 240, 0}, {272, 272, 128}, "kpc/far_missing -300001 1300003 0 1 1 0 0 0")));
    const auto [missing_bsp, missing] = KingpinCompile(missing_map);
    const mtexinfo_t *unknown = KingpinFaceTexinfo(missing, {240, 256, 64}, {-1, 0, 0});
    ASSERT_NE(unknown, nullptr);
    // -300001 + 921600 and 1300003 - 921600
    EXPECT_EQ(unknown->vecs.at(0, 3), 621599);
    EXPECT_EQ(unknown->vecs.at(1, 3), 378403);

    const fs::path infinite_map = KingpinTestDir() / "far_infinite.map";
    KingpinWriteText(
        infinite_map, KingpinRoomMap(KingpinBox({240, 240, 0}, {272, 272, 128}, "kpc/far inf -inf 0 1 1 0 0 0")));
    const auto [infinite_bsp, infinite] = KingpinCompile(infinite_map);
    // an offset that is not finite is an invalid projection: reset, as a NaN one is
    const mtexinfo_t *reset = KingpinFaceTexinfo(infinite, {240, 256, 64}, {-1, 0, 0});
    ASSERT_NE(reset, nullptr);
    EXPECT_EQ(reset->vecs.row(0).xyz(), qvec3f(0, 1, 0));
    EXPECT_EQ(reset->vecs.row(1).xyz(), qvec3f(0, 0, -1));
    EXPECT_EQ(reset->vecs.at(0, 3), 0);
    EXPECT_EQ(reset->vecs.at(1, 3), 0);
    EXPECT_EQ(KingpinLogCount("repairing invalid texture projection (\"kpc/far\""), 6);

    const auto [rooms_bsp, rooms] = KingpinCompile("kp_rooms.map");
    EXPECT_EQ(rooms.texinfo.size(), 27);
}

TEST_F(kingpinQbsp, entitiesKept)
{
    const auto [bsp, data] = KingpinCompile("kp_rooms.map");

    const std::vector<entdict_t> entities = EntData_Parse(data);
    std::map<std::string, int> classnames;
    for (const entdict_t &entity : entities) {
        classnames[entity.get("classname")]++;
    }
    EXPECT_EQ(entities.at(0).get("classname"), "worldspawn");
    EXPECT_EQ(classnames, (std::map<std::string, int>{{"worldspawn", 1}, {"info_player_start", 1}, {"light", 3},
                              {"info_notnull", 1}, {"func_areaportal", 1}, {"func_door_rotating", 1}}));
    const entdict_t *spot = EntData_Find(entities, "targetname", "spot");
    ASSERT_NE(spot, nullptr);
    EXPECT_EQ(spot->get("origin"), "784 64 160");
    const entdict_t *light = EntData_Find(entities, "_color", "1 0.8 0.6");
    ASSERT_NE(light, nullptr);
    EXPECT_EQ(light->get("light"), "300");
}

// the room with the entities and the worldspawn keys, written into the test's folder and compiled; its entity lump
static std::vector<entdict_t> compiled_entities(const std::string &entities, const std::string &world_keys = {})
{
    std::string map = KingpinRoomMap({}, entities);
    const std::string world = "\"classname\" \"worldspawn\"\n";
    map.replace(map.find(world), world.size(), world + world_keys);
    const fs::path path = KingpinTestDir() / "colors.map";
    KingpinWriteText(path, map);
    return EntData_Parse(KingpinCompile(path).data);
}

// a point entity's text
static std::string point_entity(const std::string &classname, const std::string &origin, const std::string &keys)
{
    return fmt::format("{{\n\"classname\" \"{}\"\n\"origin\" \"{}\"\n{}}}\n", classname, origin, keys);
}

// a light's _color in 0-255, not all within 0-1, is divided by 255; any other _color is kept, with no warning
TEST_F(kingpinQbsp, lightColorsOnUnitScale)
{
    // classname, origin, _color in the .map, _color in the entity lump
    const std::tuple<std::string, std::string, std::string, std::string> colors[] = {
        {"light", "64 64 64", "255 220 170", "1 0.8627451 0.6666667"},
        {"light", "96 64 64", "255 0.01 0", "1 0.000039215687 0"},
        {"light_bulb", "128 64 64", "255 128 64", "1 0.5019608 0.2509804"},
        {"lightflare", "160 64 64", "0 0 255", "0 0 1"},
        {"light", "192 64 64", "1 0.5 0.25", "1 0.5 0.25"},
        {"light", "224 64 64", "1 1 1", "1 1 1"},
        {"light", "256 64 64", "0 0 0", "0 0 0"},
        {"target_speaker", "288 64 64", "255 0 0", "255 0 0"},
    };
    std::string entities;
    for (const auto &[classname, origin, color, written] : colors) {
        entities += point_entity(classname, origin, fmt::format("\"_color\" \"{}\"\n", color));
    }
    entities += point_entity("light", "320 64 64", "\"_COLOR\" \"255 0 0\"\n");

    const std::vector<entdict_t> lump = compiled_entities(entities, "\"_sunlight_color\" \"255 0 0\"\n");
    for (const auto &[classname, origin, color, written] : colors) {
        const entdict_t *entity = EntData_Find(lump, "origin", origin);
        ASSERT_NE(entity, nullptr) << origin;
        EXPECT_EQ(entity->get("classname"), classname);
        EXPECT_EQ(entity->get("_color"), written) << classname << " " << color;
    }
    const entdict_t *miscased = EntData_Find(lump, "origin", "320 64 64");
    ASSERT_NE(miscased, nullptr);
    EXPECT_EQ(miscased->get("_COLOR"), "255 0 0");
    EXPECT_FALSE(miscased->has("_color"));
    EXPECT_EQ(lump.at(0).get("_sunlight_color"), "255 0 0");
    EXPECT_EQ(KingpinLogCount("has _color"), 0);
}

// a light's _color that is not three numbers within 0-255 is written as it is, with a warning naming the light
TEST_F(kingpinQbsp, lightColorsNotNumbersKept)
{
    const std::string colors[] = {
        "255 220", "255 abc 0", "255 220 170 5", "nan 0 0", "255x 0 0", "300 0 0", "-1 0 0", "1e39 0 0"};
    std::string entities;
    for (size_t i = 0; i < std::size(colors); i++) {
        entities +=
            point_entity("light", fmt::format("{} 64 64", 64 + 32 * i), fmt::format("\"_color\" \"{}\"\n", colors[i]));
    }

    const std::vector<entdict_t> lump = compiled_entities(entities);
    for (size_t i = 0; i < std::size(colors); i++) {
        const entdict_t *light = EntData_Find(lump, "origin", fmt::format("{} 64 64", 64 + 32 * i));
        ASSERT_NE(light, nullptr) << colors[i];
        EXPECT_EQ(light->get("_color"), colors[i]);
    }
    EXPECT_EQ(KingpinLogCount("that is not three numbers; written as it is"), 5);
    EXPECT_EQ(KingpinLogCount("outside 0-255; written as it is"), 3);
    EXPECT_EQ(KingpinLogCount("WARNING: light at 64 64 64 has _color \"255 220\" that is not three numbers"), 1);
    EXPECT_EQ(KingpinLogCount("WARNING: light at 224 64 64 has _color \"300 0 0\" outside 0-255"), 1);
}

// the colour light reads from a light's _color value, through upstream's reader
static qvec3f light_color(const std::string &value)
{
    settings::setting_container reader;
    settings::setting_color color{&reader, "color", 255.0, 255.0, 255.0};
    reader.set_setting("_color", value, settings::source::MAP);
    return color.value();
}

// every whole 0-255 component, divided by 255, reads back in light as the colour it was written from; a second pass
// keeps the written value
TEST_F(kingpinQbsp, lightColorScaleExact)
{
    for (int c = 0; c <= 255; c++) {
        for (const std::string &value : {fmt::format("{} 255 0", c), fmt::format("{} 0 0", c)}) {
            entdict_t light{{"classname", "light"}, {"_color", value}};
            kingpin::scale_light_color(light);
            const std::string written = light.get("_color");
            EXPECT_EQ(light_color(written), light_color(value)) << value << " written " << written;
            kingpin::scale_light_color(light);
            EXPECT_EQ(light.get("_color"), written) << value;
        }
    }
    for (const std::string value : {"0 0 0", "1 0 0"}) {
        entdict_t light{{"classname", "light"}, {"_color", value}};
        kingpin::scale_light_color(light);
        EXPECT_EQ(light.get("_color"), value);
    }
}

TEST_F(kingpinQbsp, clipBrushes)
{
    const auto [bsp, data] = KingpinCompile("kp_rooms.map");

    // DETAIL added, and no faces
    EXPECT_EQ(KingpinBrushContents(data, {1316, 80, 32}), 0x8010000);
    EXPECT_EQ(KingpinBrushContents(data, {1316, 416, 32}), 0x8020000);
    EXPECT_EQ(BSP_FindFaceAtPoint(&data, &data.dmodels[0], {1316, 80, 64}, {0, 0, 1}), nullptr);
    EXPECT_EQ(BSP_FindFaceAtPoint(&data, &data.dmodels[0], {1316, 416, 64}, {0, 0, 1}), nullptr);

    // the clip contents are in the leaves inside the clip brushes only
    EXPECT_EQ(KingpinLeaf(data, {1316, 80, 32})->contents, 0x8010000);
    EXPECT_EQ(KingpinLeaf(data, {1316, 416, 32})->contents, 0x8020000);
    EXPECT_EQ(KingpinLeaf(data, {1200, 256, 32})->contents, 0);
}

// an areaportal's sides keep the mapper's texinfo: no skip texinfo, no face, the areas as before
TEST_F(kingpinQbsp, areaportalSides)
{
    const auto [bsp, data] = KingpinCompile("kp_rooms.map");

    for (const mtexinfo_t &texinfo : data.texinfo) {
        EXPECT_NE(texinfo.texturename, "skip");
    }
    // the portal fills the doorway between rooms A and B, x 512 to 528
    EXPECT_EQ(BSP_FindFaceAtPoint(&data, &data.dmodels[0], {512, 256, 64}, {-1, 0, 0}), nullptr);
    EXPECT_EQ(BSP_FindFaceAtPoint(&data, &data.dmodels[0], {528, 256, 64}, {1, 0, 0}), nullptr);
    EXPECT_EQ(data.dareas.size(), 3);
    EXPECT_EQ(data.dareaportals.size(), 3);
}

// an origin brush in the world is left out with upstream's warning, where the original tools stop (observed from the
// original tools' output)
TEST_F(kingpinQbsp, originBrushInWorld)
{
    const fs::path map = KingpinTestDir() / "origin_in_world.map";
    KingpinWriteText(
        map, KingpinRoomMap(KingpinBox({240, 240, 32}, {272, 272, 160}, "kpc/wall 0 0 0 1 1 16777216 0 0")));

    const auto [bsp, data] = KingpinCompile(map);
    EXPECT_EQ(KingpinLogCount("Ignoring origin brush in worldspawn"), 1);
    EXPECT_FALSE(KingpinBrushContents(data, {256, 256, 96}).has_value());
}

// a brush textured common/region, region or common/antiregion is an ordinary solid brush of its model with its
// texinfo, and the whole map is compiled (observed from the original tools' output)
TEST_F(kingpinQbsp, regionBrushesSolid)
{
    const auto [bsp, data] = KingpinCompile("kp_region.map");

    EXPECT_EQ(KingpinLogCount("region detected"), 0);
    EXPECT_EQ(KingpinLogCount("anti-regions detected"), 0);
    // nine room brushes, three region brushes in the world and the func_wall's two
    EXPECT_EQ(data.dbrushes.size(), 14);
    ASSERT_EQ(data.dmodels.size(), 2);
    const std::vector<std::tuple<qvec3d, std::string, int>> region_brushes{{{256, 256, 16}, "common/region", 0},
        {{784, 256, 16}, "region", 0}, {{144, 400, 16}, "common/antiregion", 0}, {{864, 400, 16}, "common/region", 1}};
    for (const auto &[centre, name, model] : region_brushes) {
        EXPECT_EQ(KingpinBrushContents(data, centre, model), 0x1) << name;
        const mtexinfo_t *texinfo = KingpinFaceTexinfo(data, centre + qvec3d{0, 0, 16}, {0, 0, 1}, model);
        ASSERT_NE(texinfo, nullptr) << name;
        EXPECT_EQ(texinfo->texturename, name);
    }
    EXPECT_EQ(KingpinBrushContents(data, {960, 400, 16}, 1), 0x1);
    // both rooms' floors and the doorway's lintel
    EXPECT_NE(BSP_FindFaceAtPoint(&data, &data.dmodels[0], {128, 128, 0}, {0, 0, 1}), nullptr);
    EXPECT_NE(BSP_FindFaceAtPoint(&data, &data.dmodels[0], {912, 128, 0}, {0, 0, 1}), nullptr);
    EXPECT_NE(BSP_FindFaceAtPoint(&data, &data.dmodels[0], {520, 256, 128}, {0, 0, -1}), nullptr);
}

// whether face is drawn warped (SURF_WARP)
static bool warped(const mbsp_t &bsp, const mface_t &face)
{
    return Face_Texinfo(&bsp, &face)->flags.native_q2 & Q2_SURF_WARP;
}

// the faces of kp_tjunc.map facing up on the plane of the water's top, z = 0
static std::vector<const mface_t *> water_top(const mbsp_t &bsp)
{
    std::vector<const mface_t *> faces;
    for (const mface_t &face : bsp.dfaces) {
        if (warped(bsp, face) && Face_Plane(&bsp, &face) == qplane3f{{0, 0, 1}, 0}) {
            faces.push_back(&face);
        }
    }
    return faces;
}

// Kingpin's T-junctions are fixed without splitting faces into triangles, and no face has more than 20 edges, as
// observed from the original tools' output
TEST_F(kingpinQbsp, tjunctionsWithoutTriangles)
{
    const mbsp_t data = KingpinCompile("kp_tjunc.map").data;

    for (const mface_t &face : data.dfaces) {
        EXPECT_LE(face.numedges, 20) << Face_Centroid(&data, &face);
        if (!warped(data, face)) {
            EXPECT_NE(face.numedges, 3) << Face_Centroid(&data, &face);
        }
    }

    // the mapper's options win: upstream's T-junction fix splits faces of the map into triangles
    const mbsp_t mwt = KingpinCompile("kp_tjunc.map", {"-tjunc", "mwt", "-maxedges", "0"}).data;
    size_t triangles = 0;
    for (const mface_t &face : mwt.dfaces) {
        triangles += face.numedges == 3 && !warped(mwt, face);
    }
    EXPECT_GT(triangles, 0);
}

// the 20-edge cap cuts kp_tjunc.map's water top into two or more faces
TEST_F(kingpinQbsp, warpFaceEdgesCapped)
{
    const mbsp_t data = KingpinCompile("kp_tjunc.map").data;
    EXPECT_GE(water_top(data).size(), 2);

    // without the cap the water's top is one face holding the vertices of the slabs around the pool
    const mbsp_t uncapped = KingpinCompile("kp_tjunc.map", {"-maxedges", "0"}).data;
    const std::vector<const mface_t *> top = water_top(uncapped);
    ASSERT_EQ(top.size(), 1);
    EXPECT_GT(top[0]->numedges, 40);
}
