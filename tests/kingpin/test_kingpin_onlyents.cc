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

// a damaged .bsp is refused with a message naming the file and the fault, and left as it is
TEST_F(kingpinOnlyents, damagedBspRefused)
{
    const auto [bsp, before] = KingpinCompile("kp_onlyents.map");
    const std::vector<uint8_t> file = KingpinReadFile(bsp);
    const fs::path map = KingpinMapsDir() / "kp_onlyents_key.map";

    // the visibility and texinfo lumps' offsets and lengths
    const size_t visibility = 8 + 8 * 3, texinfo = 8 + 8 * 5;
    const std::pair<std::vector<uint8_t>, std::string> cases[] = {
        {{file.begin(), file.begin() + 100}, "is 100 bytes, shorter than a BSP header (160 bytes)"},
        {{file.begin(), file.begin() + file.size() / 2}, "lies outside the file"},
        {KingpinWithU32(file, 4, 39), "is not an IBSP or QBSP version 38 file"},
        {KingpinWithU32(file, texinfo, uint32_t(file.size() + 100)), "lump 5 (texinfos) lies outside the file"},
        {KingpinWithU32(KingpinWithU32(file, texinfo, 0xfffffff0), texinfo + 4, 0x20), "lump 5 (texinfos) wraps"},
        {KingpinWithU32(KingpinWithU32(file, texinfo, 0x80000000), texinfo + 4, 0x80000000), "does not fit in 32 bits"},
        // two bytes, then a cluster count read from "IBSP"
        {KingpinWithU32(KingpinWithU32(file, visibility, 0), visibility + 4, 2),
            "lump 3 (visibility) is 2 bytes, too short"},
        {KingpinWithU32(KingpinWithU32(file, visibility, 0), visibility + 4, 12),
            "lump 3 (visibility) is 12 bytes, too short"},
    };
    for (const auto &[damaged, fault] : cases) {
        SCOPED_TRACE(fault);
        KingpinWriteFile(bsp, damaged);
        EXPECT_THAT([&] { KingpinRun({"-onlyents"}, map, bsp); },
            testing::ThrowsMessage<std::exception>(
                testing::AllOf(testing::HasSubstr("kp_onlyents.bsp"), testing::HasSubstr(fault))));
        EXPECT_EQ(KingpinReadFile(bsp), damaged);
    }

    // "QBSP" on IBSP data: upstream's reader refuses the first lump whose length is not whole QBSP records
    const std::vector<uint8_t> qbsp = KingpinWithU32(file, 0, 0x50534251);
    KingpinWriteFile(bsp, qbsp);
    EXPECT_THAT([&] { KingpinRun({"-onlyents"}, map, bsp); },
        testing::ThrowsMessage<std::exception>(testing::HasSubstr("lump size")));
    EXPECT_EQ(KingpinReadFile(bsp), qbsp);
}

// a folder in the work folder's place is reported and kept
TEST_F(kingpinOnlyents, existingWorkFolderKept)
{
    const auto [bsp, before] = KingpinCompile("kp_onlyents.map");
    const std::vector<uint8_t> file = KingpinReadFile(bsp);
    const fs::path mine = KingpinTestDir() / "kp_onlyents-onlyents" / "notes.txt";
    KingpinWriteText(mine, "the mapper's");

    EXPECT_THAT([&] { KingpinRun({"-onlyents"}, KingpinMapsDir() / "kp_onlyents_key.map", bsp); },
        testing::ThrowsMessage<std::exception>(testing::HasSubstr("exists: remove it and run -onlyents again")));
    EXPECT_TRUE(fs::is_regular_file(mine));
    EXPECT_EQ(KingpinReadFile(bsp), file);
}
