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

#include <algorithm>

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
// cosine below 1e-4 (qbsp's projection test) is left without a lightmap, with and without fine lightmaps; one at 1e-3
// is lit; one whose s and t are nearly parallel passes the test with an inverse beyond 1e19, and kpc-light still
// returns 0; the rest of the map is lit
TEST_F(kingpinLightInput, nearDegenerateAxesUnlit)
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
    for (const std::vector<std::string> &extra :
        std::vector<std::vector<std::string>>{{}, {"-world_units_per_luxel", "8"}}) {
        SCOPED_TRACE(extra.size());
        EXPECT_EQ(light(bsp, extra), 0);
        const mbsp_t lit = KingpinLoad(bsp);
        const bspxentries_t bspx = KingpinBspx(bsp);
        size_t unlit = 0;
        for (size_t i = 0; i < lit.dfaces.size(); i++) {
            const mface_t &face = lit.dfaces[i];
            if (face.texinfo != tops[0]) {
                continue;
            }
            SCOPED_TRACE(i);
            unlit++;
            EXPECT_EQ(face.lightofs, -1);
            EXPECT_TRUE(std::ranges::all_of(face.styles, [](uint8_t style) { return style == 255; }));
            if (!extra.empty()) {
                ASSERT_TRUE(bspx.contains("DECOUPLED_LM"));
                EXPECT_EQ(BSPX_DecoupledLM(bspx, int(i)).offset, -1);
            }
        }
        EXPECT_GE(unlit, 1u);
        for (const qvec3d &point : {qvec3d{256, 256, 64}, qvec3d{256, 100, 0}}) {
            const mface_t *face = BSP_FindFaceAtPoint(&lit, &lit.dmodels.at(0), point, {0, 0, 1});
            ASSERT_NE(face, nullptr) << point;
            EXPECT_GE(face->lightofs, 0) << point;
        }
        warnings += unlit;
        EXPECT_EQ(KingpinLogCount("Bad texture axes on face"), warnings);
    }
}

// a point whose distance to every edge overflows a float still gets an edge
TEST_F(kingpinLightInput, closestEdgeOfFarPoint)
{
    const int edge = ClosestPointOnPolyBoundary({{0, 0, 0}, {64, 0, 0}, {0, 64, 0}}, {1e30f, 1e30f, 0}).first;
    EXPECT_GE(edge, 0);
    EXPECT_LE(edge, 2);
}
