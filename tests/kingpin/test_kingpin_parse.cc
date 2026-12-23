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

// .map files from any producer: contents, flags and value written signed or unsigned, the Valve 220 and brush
// primitives forms, faces without extended values, and texture names as other editors write them.

#include "kingpin_test.hh"

#include <common/bsputils.hh>

#include <gmock/gmock.h>

#include <algorithm>

class kingpinParse : public kingpin_test
{
};

// a box in slot k (see the slot maps) with every face "kpc/wall 0 0 0 1 1 <extended>"
static std::string slot_box(int k, const std::string &extended)
{
    const qvec3d centre = KingpinSlot(k);
    return KingpinBox(centre - qvec3d{16, 16, 64}, centre + qvec3d{16, 16, 64}, "kpc/wall 0 0 0 1 1 " + extended);
}

static const mtexinfo_t *top_texinfo(const mbsp_t &bsp, int k)
{
    return KingpinFaceTexinfo(bsp, KingpinSlot(k) + qvec3d{0, 0, 64}, {0, 0, 1});
}

TEST_F(kingpinParse, signedAndUnsignedValues)
{
    const fs::path map = KingpinTestDir() / "values.map";
    KingpinWriteText(map,
        KingpinRoomMap(slot_box(0, "0 -2147483648 0") + slot_box(1, "0 2147483648 0") + slot_box(2, "0 -2147479552 0") +
                       slot_box(3, "0 2147487744 0") + slot_box(4, "-2147483648 0 0") + slot_box(5, "2147483648 0 0") +
                       slot_box(6, "-2147479552 0 0") + slot_box(7, "2147487744 0 0") + slot_box(8, "0 0 -2147483648") +
                       slot_box(9, "0 0 2147483648")));
    const auto [bsp, data] = KingpinCompile(map);

    // flags: the same 32 bits either way
    for (const auto &[k, flags] : {std::pair{0, 0x80000000u}, {1, 0x80000000u}, {2, 0x80001000u}, {3, 0x80001000u}}) {
        const mtexinfo_t *texinfo = top_texinfo(data, k);
        ASSERT_NE(texinfo, nullptr) << k;
        EXPECT_EQ(uint32_t(texinfo->flags.native_q2), flags) << k;
    }
    // contents: the same bits, SOLID added as there is no content type
    for (const auto &[k, contents] :
        {std::pair{4, 0x80000001u}, {5, 0x80000001u}, {6, 0x80001001u}, {7, 0x80001001u}}) {
        EXPECT_EQ(uint32_t(KingpinBrushContents(data, KingpinSlot(k)).value_or(0)), contents) << k;
    }
    // value
    for (int k : {8, 9}) {
        const mtexinfo_t *texinfo = top_texinfo(data, k);
        ASSERT_NE(texinfo, nullptr) << k;
        EXPECT_EQ(uint32_t(texinfo->value), 0x80000000u) << k;
    }
}

TEST_F(kingpinParse, valuesOutOfRangeRefused)
{
    for (const std::string bad : {"4294967296", "-2147483649", "abc"}) {
        for (const std::string &extended : {bad + " 0 0", "0 " + bad + " 0", "0 0 " + bad}) {
            SCOPED_TRACE(extended);
            const fs::path map = KingpinTestDir() / "bad_value.map";
            const std::string text = KingpinRoomMap(slot_box(0, extended));
            KingpinWriteText(map, text);
            // the first face of the box: the line after its "{"
            const auto line = std::count(text.begin(), text.begin() + text.find(extended), '\n') + 1;

            EXPECT_THAT([&] { KingpinCompile(map); }, testing::ThrowsMessage<std::exception>(testing::HasSubstr(
                                                          fmt::format("bad_value.map[line {}]", line))));
        }
    }
}

// the Valve 220 form gives what the standard form gives
TEST_F(kingpinParse, valve220)
{
    const auto [bsp, valve] = KingpinCompile("kp_valve220.map");
    const auto [bsp_alpha, alpha] = KingpinCompile("kp_alpha.map");
    const auto [bsp_bits, bits] = KingpinCompile("kp_surface_bits.map");

    const qvec3d normals[] = {{-1, 0, 0}, {0, -1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {1, 0, 0}};
    for (int k : {7, 10, 13, 14, 15, 16, 17, 18, 19}) {
        SCOPED_TRACE(k);
        const mbsp_t &standard = k < 14 ? alpha : bits;
        const qvec3d centre = KingpinSlot(k);
        ASSERT_TRUE(KingpinBrushContents(valve, centre).has_value());
        EXPECT_EQ(KingpinBrushContents(valve, centre), KingpinBrushContents(standard, centre));
        EXPECT_EQ(KingpinLeaf(valve, centre)->contents, KingpinLeaf(standard, centre)->contents);
        for (const qvec3d &normal : normals) {
            const qvec3d point = centre + qvec3d{normal[0] * 16, normal[1] * 16, normal[2] * 64};
            const mtexinfo_t *a = KingpinFaceTexinfo(valve, point, normal);
            const mtexinfo_t *b = KingpinFaceTexinfo(standard, point, normal);
            if (normal[2] > 0) {
                ASSERT_NE(a, nullptr);
            }
            ASSERT_EQ(a == nullptr, b == nullptr);
            if (a) {
                EXPECT_EQ(a->flags.native_q2, b->flags.native_q2);
                EXPECT_EQ(a->value, b->value);
                EXPECT_EQ(a->vecs, b->vecs);
            }
        }
    }
}

TEST_F(kingpinParse, brushPrimitives)
{
    const auto [bsp, data] = KingpinCompile("kp_brush_primitives.map");

    const mtexinfo_t *texinfo = top_texinfo(data, 7);
    ASSERT_NE(texinfo, nullptr);
    EXPECT_EQ(texinfo->flags.native_q2, 0x1000);
    EXPECT_EQ(texinfo->value, 9);
}

TEST_F(kingpinParse, noExtendedValues)
{
    const fs::path map = KingpinTestDir() / "no_extended.map";
    const qvec3d centre = KingpinSlot(0);
    KingpinWriteText(map,
        KingpinRoomMap(KingpinBox(centre - qvec3d{16, 16, 64}, centre + qvec3d{16, 16, 64}, "kpc/wall 0 0 0 1 1")));
    const auto [bsp, data] = KingpinCompile(map);

    EXPECT_EQ(KingpinBrushContents(data, centre), 0x1);
    const mtexinfo_t *texinfo = top_texinfo(data, 0);
    ASSERT_NE(texinfo, nullptr);
    EXPECT_EQ(texinfo->flags.native_q2, 0);
    EXPECT_EQ(texinfo->value, 0);
}

// texture names as some editors write them: what upstream does with them
TEST_F(kingpinParse, textureNames)
{
    const fs::path map = KingpinTestDir() / "names.map";
    const std::string long_name = "kpc/abcdefghijabcdefghijabcdefghijabcdef"; // 40 bytes
    ASSERT_EQ(long_name.size(), 40);
    auto box = [](int k, const std::string &texture) {
        const qvec3d centre = KingpinSlot(k);
        return KingpinBox(centre - qvec3d{16, 16, 64}, centre + qvec3d{16, 16, 64}, texture + " 0 0 0 1 1 0 0 0");
    };
    KingpinWriteText(
        map, KingpinRoomMap(box(0, "KPC/Wall") + box(1, "kpc\\wall") + box(2, long_name) + box(3, "KPC/Glass")));
    const auto [bsp, data] = KingpinCompile(map);

    // names are matched without regard to case: the room's kpc/wall is taken; an upper-case name with no lower-case
    // twin is kept as written
    EXPECT_EQ(top_texinfo(data, 0)->texturename, "kpc/wall");
    EXPECT_EQ(top_texinfo(data, 3)->texturename, "KPC/Glass");
    // a backslash is kept
    EXPECT_EQ(top_texinfo(data, 1)->texturename, "kpc\\wall");
    // cut to 31 bytes and a terminator, with a warning for each of its three texinfos
    EXPECT_EQ(top_texinfo(data, 2)->texturename, long_name.substr(0, 31));
    EXPECT_EQ(KingpinLogCount("was truncated"), 3);
    const std::vector<uint8_t> texinfos = KingpinRawLumps(bsp)[Q2_LUMP_TEXINFO];
    ASSERT_EQ(texinfos.size() % 76, 0);
    for (size_t at = 0; at < texinfos.size(); at += 76) {
        // vecs (32 bytes), flags, value, then the 32-byte name
        EXPECT_NE(std::find(texinfos.begin() + at + 40, texinfos.begin() + at + 72, 0), texinfos.begin() + at + 72);
    }
}
