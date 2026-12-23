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

// kpc-bsp -onlyents: the entity lump of the existing .bsp is replaced, the other 18 lumps are kept, and a .map whose
// brush entities no longer match the .bsp's models is refused.

#include "kingpin_test.hh"

#include <common/entdata.h>

#include <gmock/gmock.h>

class kingpinOnlyents : public kingpin_test
{
};

static const entdict_t &find_class(const std::vector<entdict_t> &entities, const std::string &classname)
{
    const entdict_t *entity = EntData_Find(entities, "classname", classname);
    if (!entity) {
        throw std::runtime_error("no " + classname);
    }
    return *entity;
}

TEST_F(kingpinOnlyents, keyChanged)
{
    const auto [bsp, before] = KingpinCompile("kp_onlyents.map");
    const auto lumps = KingpinRawLumps(bsp);

    KingpinRun({"-onlyents"}, KingpinMapsDir() / "kp_onlyents_key.map", bsp);

    const auto updated = KingpinRawLumps(bsp);
    for (size_t i = 1; i < lumps.size(); i++) {
        EXPECT_EQ(updated[i], lumps[i]) << "lump " << i;
    }
    const std::vector<entdict_t> entities = EntData_Parse(KingpinLoad(bsp));
    EXPECT_EQ(find_class(entities, "worldspawn").get("message"), "changed");
    EXPECT_NE(EntData_Find(entities, "light", "200"), nullptr);

    // what the compile gives the entities is kept: the area portal's number and the door's origin
    const std::vector<entdict_t> original = EntData_Parse(before);
    EXPECT_EQ(find_class(entities, "func_areaportal").get("style"), "1");
    EXPECT_EQ(
        find_class(entities, "func_areaportal").get("style"), find_class(original, "func_areaportal").get("style"));
    EXPECT_NE(find_class(entities, "func_door_rotating").get("origin"), "");
    EXPECT_EQ(find_class(entities, "func_door_rotating").get("origin"),
        find_class(original, "func_door_rotating").get("origin"));
    EXPECT_EQ(find_class(entities, "func_door_rotating").get("model"),
        find_class(original, "func_door_rotating").get("model"));
}

// added, removed and swapped brush entities: the .bsp's models are not the .map's
TEST_F(kingpinOnlyents, changedBrushEntitiesRefused)
{
    const auto [bsp, before] = KingpinCompile("kp_onlyents.map");
    const std::vector<uint8_t> file = KingpinReadFile(bsp);

    for (const auto &[map, message] : {std::pair{"kp_onlyents_added.map", "is new in the .map"},
             std::pair{"kp_onlyents_removed.map", "spans"}, std::pair{"kp_onlyents_swapped.map", "spans"}}) {
        SCOPED_TRACE(map);
        EXPECT_THAT([&] { KingpinRun({"-onlyents"}, KingpinMapsDir() / map, bsp); },
            testing::ThrowsMessage<std::exception>(testing::AllOf(testing::HasSubstr("func_"),
                testing::HasSubstr(message), testing::HasSubstr("compile the map without -onlyents"))));
        EXPECT_EQ(KingpinReadFile(bsp), file);
    }
}

// a damaged .bsp is refused and left as it is
TEST_F(kingpinOnlyents, damagedBspRefused)
{
    const auto [bsp, before] = KingpinCompile("kp_onlyents.map");
    const std::vector<uint8_t> file = KingpinReadFile(bsp);
    const fs::path map = KingpinMapsDir() / "kp_onlyents_key.map";

    for (size_t size : {size_t(100), file.size() / 2}) {
        SCOPED_TRACE(size);
        const std::vector<uint8_t> truncated(file.begin(), file.begin() + size);
        KingpinWriteFile(bsp, truncated);
        EXPECT_THROW(KingpinRun({"-onlyents"}, map, bsp), std::exception);
        EXPECT_EQ(KingpinReadFile(bsp), truncated);
    }
    {
        SCOPED_TRACE("a lump past the end");
        std::vector<uint8_t> damaged = file;
        // the texinfo lump's offset
        const uint32_t past = uint32_t(file.size() + 100);
        for (int i = 0; i < 4; i++) {
            damaged[8 + 8 * 5 + i] = uint8_t(past >> (8 * i));
        }
        KingpinWriteFile(bsp, damaged);
        EXPECT_THROW(KingpinRun({"-onlyents"}, map, bsp), std::exception);
        EXPECT_EQ(KingpinReadFile(bsp), damaged);
    }
}
