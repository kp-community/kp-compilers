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

#include <common/gamedef_kingpin.hh>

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
