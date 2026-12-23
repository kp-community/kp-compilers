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

// Game folders and the texture lookup: Kingpin's renderer reports the size of textures/NAME.tga when there is one, else
// the .png's, else the .jpg's, loose or in a pak, and the compiler takes a texture's size the same way.

#include "kingpin_test.hh"

#include <common/fs.hh>
#include <qbsp/map.hh>
#include <qbsp/qbsp.hh>

class kingpinTextures : public kingpin_test
{
};

// the size kpc-bsp took for a texture of the map it compiled last, or {0, 0} when it found none
static std::pair<int, int> texture_size(const std::string &name)
{
    const std::optional<img::texture_meta> &meta = map.load_image_meta(name);
    return meta ? std::pair{int(meta->width), int(meta->height)} : std::pair{0, 0};
}

// the base folder is main, the game folder the parent of maps, wherever the map is
TEST_F(kingpinTextures, mapFolders)
{
    const fs::path kingpin = KingpinTestDir() / "kingpin";
    KingpinWriteTga(kingpin / "main" / "textures" / "kpc" / "main_only.tga", 16, 16);
    const std::string text =
        KingpinRoomMap(KingpinBox({240, 240, 32}, {272, 272, 160}, "kpc/main_only 0 0 0 1 1 0 0 0"));

    {
        SCOPED_TRACE("in main/maps");
        const fs::path map = kingpin / "main" / "maps" / "kp_folders.map";
        KingpinWriteText(map, text);
        KingpinCompile(map);
        EXPECT_EQ(texture_size("kpc/main_only"), (std::pair{16, 16}));
        EXPECT_EQ(KingpinLogCount("using gamedir"), 1);
    }
    {
        SCOPED_TRACE("in mymod/maps/sub");
        const fs::path map = kingpin / "mymod" / "maps" / "sub" / "kp_folders.map";
        KingpinWriteText(map, text);
        fs::create_directories(kingpin / "mymod" / "textures");
        KingpinCompile(map);
        EXPECT_EQ(texture_size("kpc/main_only"), (std::pair{16, 16}));
        EXPECT_EQ(KingpinLogCount("using basedir"), 1);
    }
    {
        SCOPED_TRACE("outside any maps folder");
        const fs::path map = KingpinTestDir() / "elsewhere" / "kp_folders.map";
        KingpinWriteText(map, text);
        KingpinCompile(map);
        EXPECT_EQ(texture_size("kpc/main_only"), (std::pair{0, 0}));
        EXPECT_EQ(KingpinLogCount("is not a child of 'maps'"), 1);
    }
}

// a .tga is taken before a .png or .jpg of the same name, a .png before a .jpg
TEST_F(kingpinTextures, tgaThenPngThenJpg)
{
    const fs::path textures = KingpinTestDir() / "game" / "textures" / "kpc";
    fs::create_directories(textures);
    fs::copy_file(KingpinMapsDir() / "textures" / "kpc" / "size_tga.tga", textures / "size_tga.tga");
    KingpinWritePng(textures / "size_tga.png", 32, 16);
    KingpinWriteJpg(textures / "size_tga.jpg", 16, 8);
    KingpinWritePng(textures / "pngjpg.png", 32, 16);
    KingpinWriteJpg(textures / "pngjpg.jpg", 16, 8);
    KingpinWriteJpg(textures / "jpgonly.jpg", 16, 8);

    KingpinCompile("kp_textures.map", {"-path", (KingpinTestDir() / "game").string()});
    EXPECT_EQ(texture_size("kpc/size_tga"), (std::pair{64, 32}));
    EXPECT_EQ(texture_size("kpc/pngjpg"), (std::pair{32, 16}));
    EXPECT_EQ(texture_size("kpc/jpgonly"), (std::pair{16, 8}));
}

TEST_F(kingpinTextures, tgaInPak)
{
    const fs::path tga = KingpinTestDir() / "paktex.tga";
    KingpinWriteTga(tga, 32, 64);
    KingpinWritePak(KingpinTestDir() / "game" / "pak0.pak", {{"textures/kpc/paktex.tga", KingpinReadFile(tga)}});

    KingpinCompile("kp_textures.map", {"-path", (KingpinTestDir() / "game").string()});
    EXPECT_EQ(texture_size("kpc/paktex"), (std::pair{32, 64}));
}

// upstream's metadata lookup is kept: a .wal_json beside the .tga gives the size
TEST_F(kingpinTextures, walJsonBesideTga)
{
    const fs::path textures = KingpinTestDir() / "game" / "textures" / "kpc";
    KingpinWriteTga(textures / "walmeta.tga", 64, 64);
    KingpinWriteText(textures / "walmeta.wal_json", R"({"width": 128, "height": 32})");

    KingpinCompile("kp_textures.map", {"-path", (KingpinTestDir() / "game").string()});
    EXPECT_EQ(texture_size("kpc/walmeta"), (std::pair{128, 32}));
}

// an image above 8192 pixels per side is refused before it is decoded
TEST_F(kingpinTextures, tgaTooLarge)
{
    {
        SCOPED_TRACE("alone");
        const fs::path game = KingpinTestDir() / "alone";
        KingpinWriteTga(game / "textures" / "kpc" / "huge.tga", 8193, 1);
        KingpinCompile("kp_textures.map", {"-path", game.string()});
        EXPECT_EQ(texture_size("kpc/huge"), (std::pair{0, 0}));
        EXPECT_EQ(KingpinLogCount("Couldn't locate texture for kpc/huge"), 1);
    }
    {
        SCOPED_TRACE("with a .png beside it");
        const fs::path game = KingpinTestDir() / "beside";
        KingpinWriteTga(game / "textures" / "kpc" / "huge.tga", 8193, 1);
        KingpinWritePng(game / "textures" / "kpc" / "huge.png", 16, 16);
        KingpinCompile("kp_textures.map", {"-path", game.string()});
        EXPECT_EQ(texture_size("kpc/huge"), (std::pair{16, 16}));
    }
}

// a pak whose directory or an entry lies outside the file is refused with the fault; a name filling its 56 bytes is
// read as those 56 bytes
TEST_F(kingpinTextures, damagedPakRefused)
{
    auto u32 = [](std::vector<uint8_t> &data, size_t at, uint32_t value) {
        for (int i = 0; i < 4; i++) {
            data[at + i] = uint8_t(value >> (8 * i));
        }
    };
    const fs::path tga = KingpinTestDir() / "paktex.tga";
    KingpinWriteTga(tga, 32, 64);
    const std::vector<uint8_t> image = KingpinReadFile(tga);

    const std::vector<uint8_t> bad_magic{'P', 'A', 'K', '?', 12, 0, 0, 0, 64, 0, 0, 0};
    std::vector<uint8_t> directory_past_end{'P', 'A', 'C', 'K', 0, 0, 0, 0, 64, 0, 0, 0};
    u32(directory_past_end, 4, 1000);
    // one entry: the image at offset 12, then its 64-byte directory entry, whose offset field is at 12 + size + 56
    const fs::path good = KingpinTestDir() / "good.pak";
    KingpinWritePak(good, {{"textures/kpc/paktex.tga", image}});
    std::vector<uint8_t> entry_past_end = KingpinReadFile(good);
    u32(entry_past_end, 12 + image.size() + 56, uint32_t(entry_past_end.size()));

    for (const auto &[name, pak, fault] : {std::tuple{"bad_magic", bad_magic, "Bad magic"},
             std::tuple{"directory_past_end", directory_past_end, "Directory outside the file"},
             std::tuple{"entry_past_end", entry_past_end, "File data outside the file"}}) {
        SCOPED_TRACE(name);
        const fs::path game = KingpinTestDir() / name;
        KingpinWriteFile(game / "pak0.pak", pak);

        KingpinCompile("kp_textures.map", {"-path", game.string()});
        EXPECT_EQ(KingpinLogCount(fault), 1);
        EXPECT_EQ(texture_size("kpc/paktex"), (std::pair{0, 0}));
    }

    {
        SCOPED_TRACE("a 56-byte name with no terminator");
        const std::string name = "textures/kpc/" + std::string(39, 'n') + ".tga";
        ASSERT_EQ(name.size(), 56);
        const fs::path game = KingpinTestDir() / "long_name";
        KingpinWritePak(game / "pak0.pak", {{name, image}});

        KingpinCompile("kp_textures.map", {"-path", game.string()});
        EXPECT_EQ(fs::load(name), image);
    }
    EXPECT_EQ(KingpinLogCount("unable to load archive"), 3);
}
