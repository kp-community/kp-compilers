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

// Kingpin 1.21's IBSP limits: a map over one is written, with one warning per limit it exceeds.

#include "kingpin_test.hh"

#include <common/entdata.h>
#include <common/gamedef_kingpin.hh>

class kingpinLimits : public kingpin_test
{
};

TEST_F(kingpinLimits, table)
{
    struct expected_t
    {
        const char *name;
        int lump;
        size_t limit;
    };
    const expected_t expected[] = {{"MAX_MAP_MODELS", 13, 1024}, {"MAX_MAP_BRUSHES", 14, 8192},
        {"MAX_MAP_ENTITIES", -1, 2048}, {"MAX_MAP_ENTSTRING", 0, 0x40000}, {"MAX_MAP_TEXINFO", 5, 8192},
        {"MAX_MAP_AREAS", 17, 256}, {"MAX_MAP_AREAPORTALS", 18, 1024}, {"MAX_MAP_PLANES", 1, 65536},
        {"MAX_MAP_NODES", 4, 65536}, {"MAX_MAP_BRUSHSIDES", 15, 65536}, {"MAX_MAP_LEAFS", 8, 65536},
        {"MAX_MAP_VERTS", 2, 65536}, {"MAX_MAP_FACES", 6, 65536}, {"MAX_MAP_LEAFFACES", 9, 65536},
        {"MAX_MAP_LEAFBRUSHES", 10, 65536}, {"MAX_MAP_EDGES", 11, 128000}, {"MAX_MAP_SURFEDGES", 12, 256000},
        {"MAX_MAP_VISIBILITY", 3, 0x100000}};

    const auto limits = kingpin::ibsp_limits();
    ASSERT_EQ(limits.size(), std::size(expected));
    for (size_t i = 0; i < limits.size(); i++) {
        EXPECT_STREQ(limits[i].name, expected[i].name);
        EXPECT_EQ(limits[i].lump, expected[i].lump) << expected[i].name;
        EXPECT_EQ(limits[i].limit, expected[i].limit) << expected[i].name;
    }
}

// compiles map text and returns the .bsp
static kingpin_compiled_t compile_text(const std::string &name, const std::string &text)
{
    const fs::path map = KingpinTestDir() / name;
    KingpinWriteText(map, text);
    return KingpinCompile(map);
}

// n point entities with the given keys beside the room's player start and light
static std::string point_entities(int n, const std::string &keys = {})
{
    std::string text;
    for (int i = 0; i < n; i++) {
        text += fmt::format("{{\n\"classname\" \"info_notnull\"\n\"origin\" \"{} {} 128\"\n{}}}\n", 32 + (i % 64) * 7,
            32 + (i / 64) * 7, keys);
    }
    return text;
}

TEST_F(kingpinLimits, entities)
{
    // worldspawn, the player start, the light and the point entities
    {
        SCOPED_TRACE("2048 entities");
        const auto [bsp, data] = compile_text("entities_2048.map", KingpinRoomMap({}, point_entities(2045)));
        EXPECT_EQ(EntData_Parse(data).size(), 2048);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_"), 0);
    }
    {
        SCOPED_TRACE("2049 entities");
        const auto [bsp, data] = compile_text("entities_2049.map", KingpinRoomMap({}, point_entities(2046)));
        EXPECT_EQ(EntData_Parse(data).size(), 2049);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_ENTITIES"), 1);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_"), 1);
    }
}

// the entity lump as stored, its terminator included
TEST_F(kingpinLimits, entityLump)
{
    // count entities with three 100-character keys and one with a key "_pad" of pad characters: the compiled lump
    // grows by one byte per padding character
    const std::string keys = fmt::format("\"_a\" \"{0}\"\n\"_b\" \"{0}\"\n\"_c\" \"{0}\"\n", std::string(100, 'x'));
    int n = 0;
    auto lump_size = [&](int count, size_t pad) {
        const std::string text = KingpinRoomMap({},
            point_entities(count, keys) + point_entities(1, fmt::format("\"_pad\" \"{}\"\n", std::string(pad, 'y'))));
        return KingpinRawLumps(compile_text(fmt::format("lump_{}.map", n++), text).bsp)[0].size();
    };

    const size_t base = lump_size(600, 1);
    // two entities short of the size, as the compiled entities are a few bytes longer than the .map's
    const int count = 600 + int((0x40000 - base) / point_entities(1, keys).size()) - 2;
    const size_t pad = 1 + 0x40000 - lump_size(count, 1);
    ASSERT_LT(pad, 2000);
    for (const size_t target : {size_t(0x40000), size_t(0x40001)}) {
        SCOPED_TRACE(target);
        ASSERT_EQ(lump_size(count, pad + target - 0x40000), target);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_ENTSTRING"), target > 0x40000 ? 1 : 0);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_ENTITIES"), 0);
    }
}

// rooms in a 16 x 16 grid of 64-unit cells, walls 8 thick, each room joined to the next by a doorway with a
// func_areaportal: n rooms give n + 1 area records
static std::string room_chain(int n)
{
    const std::string wall = "kpc/wall 0 0 0 1 1 0 0 0";
    const std::string portal = "kpc/glass 0 0 0 1 1 32768 128 0";
    std::string world, portals;
    auto cell = [](int r) {
        const int row = r / 16, column = row % 2 ? 15 - r % 16 : r % 16;
        return qvec3d{column * 80.0, row * 80.0, 0};
    };
    // the wall of cell o on side axis (0 x, 1 y), low (false) or high (true), with a 32 x 32 hole when open
    auto slab = [&](const qvec3d &o, int axis, bool high, bool open) {
        qvec3d mins = o, maxs = o + qvec3d{80, 80, 80};
        if (high) {
            mins[axis] = o[axis] + 72;
        } else {
            maxs[axis] = o[axis] + 8;
        }
        if (axis == 1) {
            mins[0] = o[0] + 8;
            maxs[0] = o[0] + 72;
        }
        if (!open) {
            return KingpinBox(mins, maxs, wall);
        }
        const int other = 1 - axis;
        std::string pieces;
        qvec3d a = mins, b = maxs;
        b[other] = o[other] + 24;
        pieces += KingpinBox(a, b, wall);
        a = mins, b = maxs;
        a[other] = o[other] + 56;
        pieces += KingpinBox(a, b, wall);
        a = mins, b = maxs;
        a[other] = o[other] + 24, b[other] = o[other] + 56, b[2] = o[2] + 8;
        pieces += KingpinBox(a, b, wall);
        a = mins, b = maxs;
        a[other] = o[other] + 24, b[other] = o[other] + 56, a[2] = o[2] + 40;
        pieces += KingpinBox(a, b, wall);
        return pieces;
    };
    for (int r = 0; r < n; r++) {
        const qvec3d o = cell(r);
        bool open[2][2] = {};
        for (int neighbour : {r - 1, r + 1}) {
            if (neighbour < 0 || neighbour >= n) {
                continue;
            }
            const qvec3d d = cell(neighbour) - o;
            const int axis = d[0] != 0 ? 0 : 1;
            open[axis][d[axis] > 0] = true;
            if (neighbour == r + 1) {
                // the doorway's area portal fills both walls' holes
                qvec3d a = o, b = o;
                a[axis] += d[axis] > 0 ? 72 : -8;
                b[axis] = a[axis] + 16;
                a[1 - axis] += 24, b[1 - axis] += 56;
                a[2] += 8, b[2] += 40;
                portals += "{\n\"classname\" \"func_areaportal\"\n" + KingpinBox(a, b, portal) + "}\n";
            }
        }
        for (int axis : {0, 1}) {
            for (bool high : {false, true}) {
                world += slab(o, axis, high, open[axis][high]);
            }
        }
        world += KingpinBox(o + qvec3d{8, 8, 0}, o + qvec3d{72, 72, 8}, wall);
        world += KingpinBox(o + qvec3d{8, 8, 72}, o + qvec3d{72, 72, 80}, wall);
    }
    return "{\n\"classname\" \"worldspawn\"\n" + world + "}\n" +
           "{\n\"classname\" \"info_player_start\"\n\"origin\" \"40 40 24\"\n}\n" + portals;
}

TEST_F(kingpinLimits, areas)
{
    {
        SCOPED_TRACE("256 area records");
        const auto [bsp, data] = compile_text("areas_256.map", room_chain(255));
        EXPECT_EQ(data.dareas.size(), 256);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_"), 0);
    }
    {
        SCOPED_TRACE("257 area records");
        const auto [bsp, data] = compile_text("areas_257.map", room_chain(256));
        EXPECT_EQ(data.dareas.size(), 257);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_AREAS"), 1);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_"), 1);
    }
}

// n 8-unit player clip cubes (brushes without faces) in the room, on a 16-unit grid that leaves the player start and
// the light free
static std::string cubes(int n)
{
    std::string text;
    for (int i = 0; i < n; i++) {
        const qvec3d o{4.0 + (i % 31) * 16, 4.0 + (i / 31 % 31) * 16, 4.0 + (i / 961) * 16};
        text += KingpinBox(o, o + qvec3d{8, 8, 8}, "kpc/wall 0 0 0 1 1 65536 0 0");
    }
    return text;
}

TEST_F(kingpinLimits, brushes)
{
    // the room's six brushes and the cubes
    {
        SCOPED_TRACE("8192 brushes");
        const auto [bsp, data] = compile_text("brushes_8192.map", KingpinRoomMap(cubes(8186)));
        EXPECT_EQ(data.dbrushes.size(), 8192);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_"), 0);
    }
    {
        SCOPED_TRACE("8193 brushes");
        const auto [bsp, data] = compile_text("brushes_8193.map", KingpinRoomMap(cubes(8187)));
        EXPECT_EQ(data.dbrushes.size(), 8193);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_BRUSHES"), 1);
        EXPECT_EQ(KingpinLogCount("MAX_MAP_"), 1);
    }
}
