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
#include <common/gamedef_kingpin.hh>

#include <gmock/gmock.h>

#include <cstring>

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

// a light's 0-255 _color is written on the 0-1 scale, as a full compile writes it
TEST_F(kingpinOnlyents, lightColorsOnUnitScale)
{
    const auto [bsp, before] = KingpinCompile("kp_onlyents.map");
    const auto lumps = KingpinRawLumps(bsp);
    const std::vector<uint8_t> source = KingpinReadFile(KingpinMapsDir() / "kp_onlyents.map");
    std::string text(source.begin(), source.end());
    // the map as checked out, with either line ending
    std::erase(text, '\r');
    const std::string origin = "\"origin\" \"256 256 200\"\n";
    const size_t at = text.find(origin);
    ASSERT_NE(at, std::string::npos);
    text.insert(at + origin.size(), "\"_color\" \"255 220 170\"\n");
    const fs::path map = KingpinTestDir() / "kp_onlyents_color.map";
    KingpinWriteText(map, text);

    KingpinRun({"-onlyents"}, map, bsp);

    const auto updated = KingpinRawLumps(bsp);
    for (size_t i = 1; i < lumps.size(); i++) {
        EXPECT_EQ(updated[i], lumps[i]) << "lump " << i;
    }
    const std::vector<entdict_t> entities = EntData_Parse(KingpinLoad(bsp));
    const entdict_t *light = EntData_Find(entities, "origin", "256 256 200");
    ASSERT_NE(light, nullptr);
    EXPECT_EQ(light->get("_color"), "1 0.8627451 0.6666667");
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

// file with a BSPX directory after its lumps (4-byte aligned, as upstream writes it) holding lumps, each 4-byte aligned
static std::vector<uint8_t> with_bspx(
    std::vector<uint8_t> file, const std::vector<std::pair<std::string, std::vector<uint8_t>>> &lumps)
{
    const size_t bspx = (file.size() + 3) & ~size_t(3);
    file.resize(bspx + 8 + 32 * lumps.size(), 0);
    std::memcpy(file.data() + bspx, "BSPX", 4);
    file = KingpinWithU32(std::move(file), bspx + 4, uint32_t(lumps.size()));
    for (size_t i = 0; i < lumps.size(); i++) {
        const size_t entry = bspx + 8 + 32 * i;
        std::memcpy(file.data() + entry, lumps[i].first.data(), lumps[i].first.size());
        // the size read before the call: the argument moved from file may be made first
        const uint32_t offset = uint32_t(file.size());
        file = KingpinWithU32(std::move(file), entry + 24, offset);
        file = KingpinWithU32(std::move(file), entry + 28, uint32_t(lumps[i].second.size()));
        file.insert(file.end(), lumps[i].second.begin(), lumps[i].second.end());
        file.resize((file.size() + 3) & ~size_t(3), 0);
    }
    return file;
}

// the BSPX lumps LoadBSPFile reads from bsp
static bspxentries_t load_bspx(fs::path bsp)
{
    bspdata_t bspdata;
    LoadBSPFile(bsp, &bspdata);
    return bspdata.bspx.entries;
}

// the offset of the BSPX directory with_bspx writes after the lumps of a compiled file
static size_t bspx_directory(const std::vector<uint8_t> &compiled)
{
    return (compiled.size() + 3) & ~size_t(3);
}

// a light option's BSPX lumps survive an entity change
TEST_F(kingpinOnlyents, bspxLumpsKept)
{
    const auto [bsp, before] = KingpinCompile("kp_onlyents.map");
    const std::vector<uint8_t> lmshift(before.dfaces.size(), 4);
    const std::vector<uint8_t> odd{1, 2, 3, 4, 5, 6, 7};
    KingpinWriteFile(bsp, with_bspx(KingpinReadFile(bsp), {{"LMSHIFT", lmshift}, {"ODD_LENGTH", odd}}));
    const auto lumps = KingpinRawLumps(bsp);

    KingpinRun({"-onlyents"}, KingpinMapsDir() / "kp_onlyents_key.map", bsp);

    const auto updated = KingpinRawLumps(bsp);
    for (size_t i = 1; i < lumps.size(); i++) {
        EXPECT_EQ(updated[i], lumps[i]) << "lump " << i;
    }
    EXPECT_EQ(load_bspx(bsp), (bspxentries_t{{"LMSHIFT", lmshift}, {"ODD_LENGTH", odd}}));
    EXPECT_EQ(EntData_Parse(KingpinLoad(bsp)).front().get("message"), "changed");
}

// a .bsp from anyone: an entry that lies outside the file ends the directory with LoadBSPFile's warning; the entries
// before it are kept, as LoadBSPFile loads them
TEST_F(kingpinOnlyents, bspxEntryOutsideFileEndsDirectory)
{
    const auto [bsp, before] = KingpinCompile("kp_onlyents.map");
    const std::vector<uint8_t> compiled = KingpinReadFile(bsp);
    const std::vector<uint8_t> kept{9, 8, 7, 6};
    std::vector<uint8_t> file =
        with_bspx(compiled, {{"KEPT", kept}, {"OUTSIDE", {1, 2, 3, 4}}, {"AFTER", {5, 6, 7, 8}}});
    const uint32_t outside = uint32_t(file.size() + 4);
    file = KingpinWithU32(std::move(file), bspx_directory(compiled) + 8 + 32 + 24, outside);
    KingpinWriteFile(bsp, file);

    kingpin::replace_entity_lump(bsp, before.dentdata);

    EXPECT_EQ(KingpinLogCount("WARNING: invalid BSPX lump at index 1"), 1);
    EXPECT_EQ(load_bspx(bsp), (bspxentries_t{{"KEPT", kept}}));
}

// a directory whose entries do not fit the file is left out whole, with a warning
TEST_F(kingpinOnlyents, bspxDirectoryPastFileLeftOut)
{
    const auto [bsp, before] = KingpinCompile("kp_onlyents.map");
    const std::vector<uint8_t> compiled = KingpinReadFile(bsp);
    std::vector<uint8_t> file = with_bspx(compiled, {{"LMSHIFT", std::vector<uint8_t>(before.dfaces.size(), 4)}});
    file = KingpinWithU32(std::move(file), bspx_directory(compiled) + 4, 0x10000000);
    KingpinWriteFile(bsp, file);

    KingpinRun({"-onlyents"}, KingpinMapsDir() / "kp_onlyents_key.map", bsp);

    EXPECT_EQ(KingpinLogCount("a BSPX directory of 268435456 lumps does not fit the file: no BSPX lump is kept"), 1);
    EXPECT_TRUE(load_bspx(bsp).empty());
    EXPECT_EQ(EntData_Parse(KingpinLoad(bsp)).front().get("message"), "changed");
}

// entries that repeat the same bytes are refused when the file would pass INT32_MAX bytes, before any is copied
TEST_F(kingpinOnlyents, bspxRepeatedEntriesPastLimitRefused)
{
    const auto [bsp, before] = KingpinCompile("kp_onlyents.map");
    const std::vector<uint8_t> compiled = KingpinReadFile(bsp);
    // entries each naming the whole compiled file, enough of them to pass INT32_MAX bytes
    const size_t count = INT32_MAX / compiled.size() + 1;
    std::vector<uint8_t> file = with_bspx(compiled, {});
    const size_t bspx = bspx_directory(compiled);
    file = KingpinWithU32(std::move(file), bspx + 4, uint32_t(count));
    file.resize(bspx + 8 + 32 * count, 0);
    for (size_t i = 0; i < count; i++) {
        file = KingpinWithU32(std::move(file), bspx + 8 + 32 * i + 28, uint32_t(compiled.size()));
    }
    KingpinWriteFile(bsp, file);

    EXPECT_THAT([&] { KingpinRun({"-onlyents"}, KingpinMapsDir() / "kp_onlyents_key.map", bsp); },
        testing::ThrowsMessage<std::exception>(testing::AllOf(testing::HasSubstr("kp_onlyents.bsp"),
            testing::HasSubstr("would be larger than a BSP file can be with its BSPX lumps"))));
    EXPECT_EQ(KingpinReadFile(bsp), file);
}
