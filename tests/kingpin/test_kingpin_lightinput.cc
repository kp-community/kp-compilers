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

// What kpc-light does with a map it cannot light as it is: a brush model no entity names, texture axes light cannot
// use, an index outside its lump, numbers that are not finite, a lit face outside every model.

#include "kingpin_test.hh"

#include <light/arghrad.hh>

#include <common/bspfile_q2.hh>
#include <common/bspxfile.hh>
#include <common/bsputils.hh>
#include <common/entdata.h>
#include <common/gamedef_kingpin.hh>
#include <common/mathlib.hh>
#include <common/settings.hh>

#include <gmock/gmock.h>

#include <algorithm>
#include <cmath>
#include <functional>

class kingpinLightInput : public kingpin_test
{
};

// kpc_light_main's result for bsp with -path testmaps/kingpin and the extra arguments
static int light(const fs::path &bsp, const std::vector<std::string> &extra = {})
{
    std::vector<std::string> args{"-noverbose", "-path", KingpinMapsDir().string()};
    args.insert(args.end(), extra.begin(), extra.end());
    args.push_back(bsp.string());
    return kpc_light_main(args);
}

// a brush model no entity names is lit as a brush entity without keys, with one warning naming it
TEST_F(kingpinLightInput, unnamedBrushModel)
{
    const std::string func_wall = "{\n\"classname\" \"func_wall\"\n" +
                                  KingpinBox({192, 192, 0}, {320, 320, 64}, "kpc/wall 0 0 0 1 1 0 0 0") + "}\n";
    const auto [bsp, data] = KingpinCompileText("unnamed_model.map", KingpinRoomMap({}, func_wall));
    ASSERT_EQ(data.dmodels.size(), 2u);
    const fs::path named = KingpinTestDir() / "named.bsp";
    const fs::path unnamed = KingpinTestDir() / "unnamed.bsp";
    fs::copy_file(bsp, named);
    fs::copy_file(bsp, unnamed);
    std::string entities = data.dentdata;
    const size_t model = entities.find("\"model\" \"*1\"");
    ASSERT_NE(model, std::string::npos);
    const size_t open = entities.rfind('{', model);
    const size_t close = entities.find("}\n", model);
    ASSERT_NE(open, std::string::npos);
    ASSERT_NE(close, std::string::npos);
    entities.erase(open, close + 2 - open);
    kingpin::replace_entity_lump(unnamed, entities);
    ASSERT_EQ(KingpinLoad(unnamed).dentdata.find("func_wall"), std::string::npos);

    EXPECT_EQ(light(named), 0);
    EXPECT_EQ(KingpinLogCount("Couldn't find entity for model *1"), 0u);
    EXPECT_EQ(light(unnamed), 0);
    EXPECT_EQ(KingpinLogCount("WARNING: Couldn't find entity for model *1, lit as an entity without keys"), 1u);
    const mbsp_t lit_named = KingpinLoad(named);
    const mbsp_t lit_unnamed = KingpinLoad(unnamed);
    ASSERT_GT(lit_unnamed.dmodels.at(1).numfaces, 0);
    EXPECT_EQ(KingpinFaceLightmaps(lit_unnamed), KingpinFaceLightmaps(lit_named));
}

// texture axes that nearly span no volume with a face's normal: a face where the axes' normal meets the face's at a
// cosine below 1e-4 (qbsp's projection test) is not lit by light and gets a flat lightmap (style 0, one value), with
// and without fine lightmaps (its record stays at -1); one at 1e-3 is lit; one whose s and t are nearly parallel
// passes the test with an inverse beyond 1e19, and kpc-light still returns 0; the rest of the map is lit
TEST_F(kingpinLightInput, nearDegenerateAxesFlat)
{
    auto [bsp, data] = KingpinCompileText("near_degenerate_axes.map",
        KingpinRoomMap(KingpinBox({32, 192, 0}, {160, 320, 64}, "kpc/floor 3 5 0 1 1 0 0 0") +
                       KingpinBox({192, 192, 0}, {320, 320, 64}, "kpc/floor 7 9 0 1 1 0 0 0") +
                       KingpinBox({352, 192, 0}, {480, 320, 64}, "kpc/floor 11 13 0 1 1 0 0 0")));
    std::array<ptrdiff_t, 3> tops;
    for (size_t i = 0; i < tops.size(); i++) {
        const mtexinfo_t *top = KingpinFaceTexinfo(data, {96 + 160 * double(i), 256, 64}, {0, 0, 1});
        ASSERT_NE(top, nullptr) << i;
        tops[i] = top - data.texinfo.data();
    }
    ASSERT_NE(tops[0], tops[1]);
    ASSERT_NE(tops[1], tops[2]);
    bspdata_t bspdata;
    fs::path source = bsp;
    LoadBSPFile(source, &bspdata);
    auto &texinfo = std::get<q2bsp_t>(bspdata.bsp).texinfo;
    // the axes' normal 1e-20 from the plane: an inverse beyond 1e19
    texinfo.at(tops[0]).vecs.set_row(0, {1, 0, 0, 0});
    texinfo.at(tops[0]).vecs.set_row(1, {0, 1e-20f, -1, 0});
    // 1e-3 from it
    texinfo.at(tops[1]).vecs.set_row(0, {1, 0, 0, 0});
    texinfo.at(tops[1]).vecs.set_row(1, {0, 1e-3f, -1, 0});
    // s and t nearly parallel: the axes' normal 1e-3 from the plane, but they span 1e-20 with the face's normal
    texinfo.at(tops[2]).vecs.set_row(0, {1, 0, 0, 0});
    texinfo.at(tops[2]).vecs.set_row(1, {1, 1e-20f, -1e-17f, 0});
    WriteBSPFile(bsp, &bspdata);

    size_t warnings = 0;
    size_t runs = 0;
    for (const std::vector<std::string> &extra :
        std::vector<std::vector<std::string>>{{}, {"-world_units_per_luxel", "8"}}) {
        SCOPED_TRACE(extra.size());
        EXPECT_EQ(light(bsp, extra), 0);
        const mbsp_t lit = KingpinLoad(bsp);
        const bspxentries_t bspx = KingpinBspx(bsp);
        const std::vector<std::vector<uint8_t>> lightmaps = KingpinFaceLightmaps(lit);
        size_t flat = 0;
        for (size_t i = 0; i < lit.dfaces.size(); i++) {
            const mface_t &face = lit.dfaces[i];
            if (face.texinfo != tops[0]) {
                continue;
            }
            SCOPED_TRACE(i);
            flat++;
            EXPECT_GE(face.lightofs, 0);
            EXPECT_EQ(face.styles[0], 0);
            EXPECT_TRUE(
                std::all_of(face.styles.begin() + 1, face.styles.end(), [](uint8_t style) { return style == 255; }));
            const std::vector<uint8_t> &lightmap = lightmaps.at(i);
            ASSERT_EQ(lightmap.size(), 3u * faceextents_t(face, lit, LMSCALE_DEFAULT).numsamples());
            for (size_t k = 3; k < lightmap.size(); k++) {
                EXPECT_EQ(lightmap[k], lightmap[k % 3]) << k;
            }
            if (!extra.empty()) {
                ASSERT_TRUE(bspx.contains("DECOUPLED_LM"));
                EXPECT_EQ(BSPX_DecoupledLM(bspx, int(i)).offset, -1);
            }
        }
        EXPECT_GE(flat, 1u);
        for (const qvec3d &point : {qvec3d{256, 256, 64}, qvec3d{256, 100, 0}}) {
            const mface_t *face = BSP_FindFaceAtPoint(&lit, &lit.dmodels.at(0), point, {0, 0, 1});
            ASSERT_NE(face, nullptr) << point;
            EXPECT_GE(face->lightofs, 0) << point;
        }
        warnings += flat;
        EXPECT_EQ(KingpinLogCount("Bad texture axes on face"), warnings);
        EXPECT_EQ(
            KingpinLogCount(fmt::format("{} faces with texture axes light cannot use have a flat lightmap", flat)),
            ++runs);
    }
}

// a point whose distance to every edge overflows a float still gets an edge; a point at infinity gets an edge and one
// of the polygon's vertices
TEST_F(kingpinLightInput, closestEdgeOfFarPoint)
{
    const std::vector<qvec3f> triangle{{0, 0, 0}, {64, 0, 0}, {0, 64, 0}};
    const int edge = ClosestPointOnPolyBoundary(triangle, {1e30f, 1e30f, 0}).first;
    EXPECT_GE(edge, 0);
    EXPECT_LE(edge, 2);
    const auto [infinite_edge, vertex] = ClosestPointOnPolyBoundary(triangle, {INFINITY, INFINITY, INFINITY});
    EXPECT_GE(infinite_edge, 0);
    EXPECT_LE(infinite_edge, 2);
    EXPECT_NE(std::ranges::find(triangle, vertex), triangle.end()) << vertex;
}

// kpc-light refuses a map with an index outside the lump it points into, naming the lump, the record and the value,
// and writes nothing
TEST_F(kingpinLightInput, badIndexRefused)
{
    const fs::path compiled = KingpinCompileText("bad_index.map", KingpinRoomMap({})).bsp;

    // each edit sets one index outside its lump and gives the refusal's text
    struct bad_index_t
    {
        const char *name;
        const char *file;
        std::function<std::string(q2bsp_t &)> edit;
    };
    const std::vector<bad_index_t> cases{
        {"node plane", "bad_node_plane.bsp",
            [](q2bsp_t &bsp) {
                bsp.dnodes.at(0).planenum = -64350;
                return fmt::format("lump 4 (nodes) record 0 names record -64350 of lump 1 (planes), which holds {}",
                    bsp.dplanes.size());
            }},
        {"node child", "bad_node_child.bsp",
            [](q2bsp_t &bsp) {
                bsp.dnodes.at(0).children[0] = int32_t(bsp.dnodes.size());
                return fmt::format(
                    "lump 4 (nodes) record 0 names record {0} of lump 4 (nodes), which holds {0}", bsp.dnodes.size());
            }},
        {"node faces", "bad_node_faces.bsp",
            [](q2bsp_t &bsp) {
                bsp.dnodes.at(0).firstface = uint16_t(bsp.dfaces.size());
                bsp.dnodes.at(0).numfaces = 1;
                return fmt::format(
                    "lump 4 (nodes) record 0 names records {0} to {0} of lump 6 (faces), which holds {0}",
                    bsp.dfaces.size());
            }},
        {"model faces", "bad_model_faces.bsp",
            [](q2bsp_t &bsp) {
                bsp.dmodels.at(0).firstface = 0;
                bsp.dmodels.at(0).numfaces = int32_t(bsp.dfaces.size() + 1);
                return fmt::format(
                    "lump 13 (models) record 0 names records 0 to {0} of lump 6 (faces), which holds {0}",
                    bsp.dfaces.size());
            }},
        {"model head node", "bad_model_headnode.bsp",
            [](q2bsp_t &bsp) {
                bsp.dmodels.at(0).headnode = int32_t(bsp.dnodes.size());
                return fmt::format(
                    "lump 13 (models) record 0 names record {0} of lump 4 (nodes), which holds {0}", bsp.dnodes.size());
            }},
        {"leaf faces", "bad_leaf_faces.bsp",
            [](q2bsp_t &bsp) {
                bsp.dleafs.at(1).firstleafface = 0;
                bsp.dleafs.at(1).numleaffaces = uint16_t(bsp.dleaffaces.size() + 1);
                return fmt::format(
                    "lump 8 (leafs) record 1 names records 0 to {0} of lump 9 (leaffaces), which holds {0}",
                    bsp.dleaffaces.size());
            }},
        {"leaf face", "bad_leaf_face.bsp",
            [](q2bsp_t &bsp) {
                bsp.dleaffaces.at(0) = uint16_t(bsp.dfaces.size());
                return fmt::format("lump 9 (leaffaces) record 0 names record {0} of lump 6 (faces), which holds {0}",
                    bsp.dfaces.size());
            }},
        {"face plane", "bad_face_plane.bsp",
            [](q2bsp_t &bsp) {
                bsp.dfaces.at(0).planenum = uint16_t(bsp.dplanes.size());
                return fmt::format(
                    "lump 6 (faces) record 0 names record {0} of lump 1 (planes), which holds {0}", bsp.dplanes.size());
            }},
        {"face texinfo", "bad_face_texinfo.bsp",
            [](q2bsp_t &bsp) {
                bsp.dfaces.at(0).texinfo = int16_t(bsp.texinfo.size());
                return fmt::format("lump 6 (faces) record 0 names record {0} of lump 5 (texinfos), which holds {0}",
                    bsp.texinfo.size());
            }},
        {"face edges", "bad_face_edges.bsp",
            [](q2bsp_t &bsp) {
                bsp.dfaces.at(0).firstedge = int32_t(bsp.dsurfedges.size());
                return fmt::format("lump 6 (faces) record 0 names records {0} to {1} of lump 12 (surfedges), which "
                                   "holds {0}",
                    bsp.dsurfedges.size(), bsp.dsurfedges.size() + bsp.dfaces.at(0).numedges - 1);
            }},
        {"surface edge", "bad_surface_edge.bsp",
            [](q2bsp_t &bsp) {
                bsp.dsurfedges.at(0) = int32_t(bsp.dedges.size());
                return fmt::format("lump 12 (surfedges) record 0 names record {0} of lump 11 (edges), which holds {0}",
                    bsp.dedges.size());
            }},
        {"edge vertex", "bad_edge_vertex.bsp",
            [](q2bsp_t &bsp) {
                bsp.dedges.at(0)[0] = uint16_t(bsp.dvertexes.size());
                return fmt::format("lump 11 (edges) record 0 names record {0} of lump 2 (vertexes), which holds {0}",
                    bsp.dvertexes.size());
            }},
    };
    for (const bad_index_t &bad : cases) {
        SCOPED_TRACE(bad.name);
        bspdata_t bspdata;
        fs::path source = compiled;
        LoadBSPFile(source, &bspdata);
        const std::string refusal = bad.edit(std::get<q2bsp_t>(bspdata.bsp));
        const fs::path bsp = KingpinTestDir() / bad.file;
        WriteBSPFile(bsp, &bspdata);
        const std::vector<uint8_t> before = KingpinReadFile(bsp);
        EXPECT_THAT([&] { light(bsp); }, testing::ThrowsMessage<std::exception>(testing::HasSubstr(refusal)));
        EXPECT_EQ(KingpinReadFile(bsp), before);
    }
    EXPECT_EQ(light(compiled), 0);
}

// a number from the map that is not finite as a float (nan, inf, past a float's range) is refused as a word is, the
// setting unchanged, in every number setting; from the command line it is taken as before; a mangle from the map ends
// at it, finite. An entity value holding one reads as empty
TEST_F(kingpinLightInput, mapNumbersNotFinite)
{
    using settings::setting_error;
    using settings::source;
    settings::setting_container settings;
    settings::setting_scalar scalar(&settings, "scalar", 1);
    settings::setting_vec3 vec(&settings, "vec", 1, 2, 3);
    settings::setting_color color(&settings, "color", 255, 128, 0);
    settings::setting_light light(&settings, "light", &color, 300);
    settings::setting_mangle mangle(&settings, "mangle", 0, -90, 0);
    const qvec3f vec_before = vec.value();
    const qvec3f color_before = color.value();
    const auto finite = [](const qvec3f &v) {
        return std::ranges::all_of(v, [](float x) { return std::isfinite(x); });
    };

    for (const std::string number : {"nan", "-nan", "NAN", "inf", "-inf", "infinity", "1e39", "-3.5e38", "0x1p200"}) {
        SCOPED_TRACE(number);
        EXPECT_EQ(settings.set_setting("scalar", number, source::MAP), setting_error::INVALID);
        EXPECT_EQ(scalar.value(), 1);
        EXPECT_EQ(settings.set_setting("vec", "1 " + number + " 3", source::MAP), setting_error::INVALID);
        EXPECT_EQ(vec.value(), vec_before);
        EXPECT_EQ(settings.set_setting("color", number + " 0 0", source::MAP), setting_error::INVALID);
        EXPECT_EQ(settings.set_setting("light", number, source::MAP), setting_error::INVALID);
        EXPECT_EQ(settings.set_setting("light", "1 1 1 " + number, source::MAP), setting_error::INVALID);
        EXPECT_EQ(color.value(), color_before);
        EXPECT_EQ(light.value(), 300);
        for (const std::string &value : {number + " 90 0", "0 " + number + " 0"}) {
            EXPECT_EQ(settings.set_setting("mangle", value, source::MAP), setting_error::NONE) << value;
            EXPECT_TRUE(finite(mangle.value())) << value << " " << mangle.value();
        }
        mangle.reset();

        // the command line takes it (the scalar is clamped to its bounds, a NaN kept)
        EXPECT_EQ(settings.set_setting("scalar", number, source::COMMANDLINE), setting_error::NONE);
        EXPECT_NE(scalar.value(), 1);
        EXPECT_EQ(settings.set_setting("vec", "1 " + number + " 3", source::COMMANDLINE), setting_error::NONE);
        EXPECT_FALSE(finite(vec.value())) << vec.value();
        scalar.reset();
        vec.reset();
    }
    // finite numbers near a float's limits are taken from the map
    EXPECT_EQ(settings.set_setting("scalar", "3e38", source::MAP), setting_error::NONE);
    EXPECT_EQ(scalar.value(), 3e38f);
    EXPECT_EQ(settings.set_setting("scalar", "-1e-30", source::MAP), setting_error::NONE);
    EXPECT_EQ(scalar.value(), -1e-30f);
    EXPECT_EQ(settings.set_setting("vec", "3e38 -1e-30 0", source::MAP), setting_error::NONE);
    EXPECT_EQ(vec.value(), (qvec3f{3e38f, -1e-30f, 0}));

    for (const char *number : {"nan", "inf", "-infinity", "1e999"}) {
        EXPECT_EQ((entdict_t{{"key", number}}.get_float("key")), 0) << number;
    }
    for (const char *value : {"1 nan 2", "1 2 inf", "1e39 0 0"}) {
        qvec3f v{4, 5, 6};
        EXPECT_EQ((entdict_t{{"key", value}}.get_vector("key", v)), 0) << value;
        EXPECT_EQ(v, (qvec3f{0, 0, 0})) << value;
    }
    qvec3f v;
    EXPECT_EQ((entdict_t{{"key", "1 2 3"}}.get_vector("key", v)), 3);
    EXPECT_EQ(v, (qvec3f{1, 2, 3}));
}

// numbers from the map that are not finite change no lightmap: worldspawn keys of upstream's settings (each refused
// with upstream's warning), a light's colour and distance scale, a brush entity's origin and minimum light
TEST_F(kingpinLightInput, mapNumbersIgnored)
{
    const std::vector<std::pair<std::string, std::string>> world_keys{{"_sunlight", "nan"},
        {"_sunlight_color", "inf 0 0"}, {"_minlight_color", "0 -inf 0"}, {"_bouncescale", "1e39"}};
    std::string world;
    for (const auto &[key, value] : world_keys) {
        world += "\"" + key + "\" \"" + value + "\"\n";
    }
    // the room with a light and a func_wall, with the keys given
    const auto map = [](const std::string &worldspawn_keys, const std::string &light_keys,
                         const std::string &wall_keys) {
        const std::string entities = "{\n\"classname\" \"light\"\n\"origin\" \"128 128 128\"\n\"light\" \"200\"\n" +
                                     light_keys + "}\n{\n\"classname\" \"func_wall\"\n" + wall_keys +
                                     KingpinBox({192, 192, 0}, {320, 320, 64}, "kpc/wall 0 0 0 1 1 0 0 0") + "}\n";
        return KingpinWorldspawnKeys(KingpinRoomMap({}, entities), worldspawn_keys);
    };
    const fs::path plain = KingpinCompileText("numbers_plain.map", map({}, {}, {})).bsp;
    const fs::path bad = KingpinCompileText("numbers_bad.map",
        map(world, "\"_color\" \"inf 1 1\"\n\"wait\" \"nan\"\n", "\"origin\" \"nan 0 0\"\n\"_minlight\" \"inf\"\n"))
                             .bsp;
    EXPECT_EQ(light(plain), 0);
    EXPECT_EQ(light(bad), 0);
    for (const auto &[key, value] : world_keys) {
        EXPECT_EQ(
            KingpinLogCount(fmt::format("WARNING: worldspawn key {} has invalid value of \"{}\"", key, value)), 1u);
    }
    const mbsp_t lit_plain = KingpinLoad(plain);
    const mbsp_t lit_bad = KingpinLoad(bad);
    ASSERT_EQ(lit_bad.dmodels.size(), 2u);
    ASSERT_GT(lit_bad.dmodels.at(1).numfaces, 0);
    EXPECT_EQ(KingpinFaceLightmaps(lit_bad), KingpinFaceLightmaps(lit_plain));
}

// a lit face outside every model (named by no model, node or leaf) emits no light and keeps no lightmap; the other
// faces are lit as without it
TEST_F(kingpinLightInput, surfaceLightOutsideModels)
{
    const auto [bsp, data] = KingpinCompileText("outside_models.map",
        KingpinRoomMap(KingpinBox({224, 224, 248}, {288, 288, 256}, "kpc/light_warm 0 0 0 1 1 0 1 10000")));
    const mface_t *lit_face = BSP_FindFaceAtPoint(&data, &data.dmodels.at(0), {256, 256, 248}, {0, 0, -1});
    ASSERT_NE(lit_face, nullptr);
    bspdata_t bspdata;
    fs::path source = bsp;
    LoadBSPFile(source, &bspdata);
    auto &faces = std::get<q2bsp_t>(bspdata.bsp).dfaces;
    faces.push_back(faces.at(lit_face - data.dfaces.data()));
    const fs::path outside = KingpinTestDir() / "outside_models_appended.bsp";
    WriteBSPFile(outside, &bspdata);

    EXPECT_EQ(light(bsp), 0);
    EXPECT_EQ(light(outside), 0);
    const mbsp_t lit = KingpinLoad(bsp);
    const mbsp_t lit_outside = KingpinLoad(outside);
    ASSERT_EQ(lit_outside.dfaces.size(), lit.dfaces.size() + 1);
    const mface_t &appended = lit_outside.dfaces.back();
    EXPECT_EQ(appended.lightofs, -1);
    EXPECT_TRUE(std::ranges::all_of(appended.styles, [](uint8_t style) { return style == 255; }));
    std::vector<std::vector<uint8_t>> lightmaps = KingpinFaceLightmaps(lit_outside);
    lightmaps.pop_back();
    EXPECT_EQ(lightmaps, KingpinFaceLightmaps(lit));
}
