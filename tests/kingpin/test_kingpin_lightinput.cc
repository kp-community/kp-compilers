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
// use, an index outside its lump.

#include "kingpin_test.hh"

#include <light/arghrad.hh>

#include <common/bspfile_q2.hh>
#include <common/bspxfile.hh>
#include <common/bsputils.hh>
#include <common/gamedef_kingpin.hh>
#include <common/mathlib.hh>

#include <gmock/gmock.h>

#include <algorithm>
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

// a point whose distance to every edge overflows a float still gets an edge
TEST_F(kingpinLightInput, closestEdgeOfFarPoint)
{
    const int edge = ClosestPointOnPolyBoundary({{0, 0, 0}, {64, 0, 0}, {0, 64, 0}}, {1e30f, 1e30f, 0}).first;
    EXPECT_GE(edge, 0);
    EXPECT_LE(edge, 2);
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
