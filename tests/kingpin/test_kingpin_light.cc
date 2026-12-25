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

// kpc-light's options and Kingpin's lighting defaults.

#include "kingpin_test.hh"

#include <light/light.hh>
#include <common/bsputils.hh>

#include <algorithm>

class kingpinLight : public kingpin_test
{
};

// the map text with keys added to its worldspawn
static std::string with_worldspawn_keys(std::string map, const std::string &keys)
{
    const std::string worldspawn = "\"classname\" \"worldspawn\"\n";
    return map.insert(map.find(worldspawn) + worldspawn.size(), keys);
}

static kingpin_compiled_t light_text(
    const std::string &name, const std::string &text, const std::vector<std::string> &light_args = {})
{
    const fs::path map = KingpinTestDir() / name;
    KingpinWriteText(map, text);
    return KingpinLight(map, light_args);
}

// the mean colour of the 3 x 3 luxels of the face at point facing normal, around point (style 0)
static qvec3d luxels_at(const mbsp_t &bsp, const qvec3d &point, const qvec3d &normal = {0, 0, 1})
{
    const mface_t *face = BSP_FindFaceAtPoint(&bsp, &bsp.dmodels.at(0), point, normal);
    EXPECT_NE(face, nullptr);
    if (!face) {
        return {};
    }
    const faceextents_t extents(*face, bsp, LMSCALE_DEFAULT);
    const qvec2f at = extents.worldToLMCoord(point);
    qvec3d sum{};
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            const int x = std::clamp(int(std::lround(at[0])) + dx, 0, extents.width() - 1);
            const int y = std::clamp(int(std::lround(at[1])) + dy, 0, extents.height() - 1);
            sum += qvec3d(LM_Sample(&bsp, face, nullptr, extents, face->lightofs, {x, y}));
        }
    }
    return sum / 9.0;
}

TEST_F(kingpinLight, lights)
{
    const mbsp_t data = KingpinLight("kp_light_room.map").data;
    EXPECT_FALSE(data.dlightdata.empty());
    // upstream leaves a face unlit (lightofs -1) only for NODRAW and SKIP faces and textures named */trigger: the
    // room has none
    for (size_t i = 0; i < data.dfaces.size(); i++) {
        EXPECT_GE(data.dfaces[i].lightofs, 0) << "face " << i;
    }
}

TEST_F(kingpinLight, defaults)
{
    KingpinLight("kp_light_room.map");
    EXPECT_EQ(light_options.extra.value(), 2);
    EXPECT_EQ(light_options.bounce.value(), 8);
    EXPECT_TRUE(light_options.dirt.value());
    EXPECT_FLOAT_EQ(light_options.maxlight.value(), 98);
    EXPECT_FLOAT_EQ(light_options.bouncecolorscale.value(), 0.5);
    EXPECT_TRUE(light_options.bouncestyled.value());
    EXPECT_TRUE(light_options.phongallowed.value());
    EXPECT_FLOAT_EQ(light_options.global_anglescale.value(), 1);
}

TEST_F(kingpinLight, worldspawnKeyBeatsDefault)
{
    light_text("bounce_key.map", with_worldspawn_keys(KingpinRoomMap({}), "\"_bounce\" \"2\"\n\"_dirt\" \"0\"\n"));
    EXPECT_EQ(light_options.bounce.value(), 2);
    EXPECT_FALSE(light_options.dirt.value());
}

TEST_F(kingpinLight, optionBeatsDefault)
{
    KingpinLight("kp_light_room.map", {"-bounce", "3", "-bouncecolorscale", "0.25"});
    EXPECT_EQ(light_options.bounce.value(), 3);
    EXPECT_FLOAT_EQ(light_options.bouncecolorscale.value(), 0.25);
}

TEST_F(kingpinLight, optionBeatsWorldspawnKey)
{
    light_text("bounce_both.map", with_worldspawn_keys(KingpinRoomMap({}), "\"_bounce\" \"2\"\n"), {"-bounce", "3"});
    EXPECT_EQ(light_options.bounce.value(), 3);
}

// an ambient option beats the worldspawn's _minlight, which then adds nothing
TEST_F(kingpinLight, ambientOptionBeatsWorldspawnMinlight)
{
    light_text("minlight_both.map", with_worldspawn_keys(KingpinRoomMap({}), "\"_minlight\" \"50\"\n"),
        {"-ambienta", "10"});
    EXPECT_FLOAT_EQ(light_options.minlight.value(), 10.f / 128);
    light_text("minlight_both.map", with_worldspawn_keys(KingpinRoomMap({}), "\"_minlight\" \"50\"\n"),
        {"-minlight", "0.5"});
    EXPECT_FLOAT_EQ(light_options.minlight.value(), 0.5f);
}

TEST_F(kingpinLight, classic)
{
    KingpinLight("kp_light_room.map", {"-classic"});
    EXPECT_EQ(light_options.extra.value(), 1);
    EXPECT_EQ(light_options.bounce.value(), 8);
    EXPECT_FALSE(light_options.dirt.value());
    EXPECT_FLOAT_EQ(light_options.bouncecolorscale.value(), 0);
    EXPECT_FALSE(light_options.bouncestyled.value());
    EXPECT_FLOAT_EQ(light_options.maxlight.value(), 98);
    EXPECT_FLOAT_EQ(light_options.global_anglescale.value(), 1);

    // the switch holds for one run only
    KingpinLight("kp_light_room.map");
    EXPECT_EQ(light_options.extra.value(), 2);
    EXPECT_TRUE(light_options.dirt.value());
}

TEST_F(kingpinLight, classicExtra)
{
    KingpinLight("kp_light_room.map", {"-classic", "-extra"});
    EXPECT_EQ(light_options.extra.value(), 2);
}

// -extra4 wins over the 2 x 2 default, with -classic and after -noextra too
TEST_F(kingpinLight, extra4BeatsDefault)
{
    const fs::path bsp = KingpinCompile("kp_light_room.map").bsp;
    for (const std::vector<std::string> &args : {std::vector<std::string>{"-extra4"},
             std::vector<std::string>{"-classic", "-extra4"}, std::vector<std::string>{"-noextra", "-extra4"}}) {
        KingpinLightBsp(bsp, args);
        EXPECT_EQ(light_options.extra.value(), 4) << args.front();
    }
}

// a 64 x 64 surface light of the given value under the ceiling, with the given texture
static std::string patch_room(const std::string &texture, int value = 10000)
{
    return KingpinRoomMap(
        KingpinBox({224, 224, 248}, {288, 288, 256}, texture + " 0 0 0 1 1 0 1 " + std::to_string(value)));
}

// red over blue on the floor under the patch
static double floor_red_over_blue(const mbsp_t &bsp)
{
    const qvec3d c = luxels_at(bsp, {256, 256, 0});
    return c[0] / std::max(c[2], 1.0);
}

// -classic: a surface light's own face gets no floor of its value
TEST_F(kingpinLight, classicSurfaceLightNoFloor)
{
    const qvec3d patch{256, 256, 248}, down{0, 0, -1};
    const std::string map = patch_room("kpc/light_warm", 300);
    EXPECT_NEAR(luxels_at(light_text("patch.map", map).data, patch, down)[0], 196, 1);
    EXPECT_LT(luxels_at(light_text("patch.map", map, {"-classic"}).data, patch, down)[0], 185);
}

TEST_F(kingpinLight, surfaceLightColour)
{
    const double warm = floor_red_over_blue(light_text("warm.map", patch_room("kpc/light_warm")).data);
    const double cool = floor_red_over_blue(light_text("cool.map", patch_room("kpc/light_cool")).data);
    EXPECT_GT(warm, cool + 0.1);

    // -classic: surface lights are white, whatever the texture
    const double classic_warm =
        floor_red_over_blue(light_text("warm.map", patch_room("kpc/light_warm"), {"-classic"}).data);
    const double classic_cool =
        floor_red_over_blue(light_text("cool.map", patch_room("kpc/light_cool"), {"-classic"}).data);
    EXPECT_NEAR(classic_warm, classic_cool, 0.02);
}

TEST_F(kingpinLight, noextra)
{
    KingpinLight("kp_light_room.map", {"-noextra"});
    EXPECT_EQ(light_options.extra.value(), 1);
}

TEST_F(kingpinLight, nocurve)
{
    KingpinLight("kp_light_room.map", {"-nocurve"});
    EXPECT_FALSE(light_options.phongallowed.value());
}

TEST_F(kingpinLight, maxlight)
{
    const mbsp_t data = light_text("patch.map", patch_room("kpc/light_warm")).data;
    ASSERT_FALSE(data.dlightdata.empty());
    EXPECT_EQ(*std::max_element(data.dlightdata.begin(), data.dlightdata.end()), 196);

    // the original light's forms: -maxlighta counts luxel bytes, -maxlight 128 of them
    const mbsp_t a = light_text("patch.map", patch_room("kpc/light_warm"), {"-maxlighta", "150"}).data;
    EXPECT_EQ(*std::max_element(a.dlightdata.begin(), a.dlightdata.end()), 150);
    const mbsp_t units = light_text("patch.map", patch_room("kpc/light_warm"), {"-maxlight", "1"}).data;
    EXPECT_EQ(*std::max_element(units.dlightdata.begin(), units.dlightdata.end()), 128);
}

TEST_F(kingpinLight, ambientAdds)
{
    // an open floor luxel, with and without dirt
    for (const std::vector<std::string> &args : {std::vector<std::string>{"-classic"}, std::vector<std::string>{}}) {
        std::vector<std::string> ambient = args;
        ambient.insert(ambient.end(), {"-ambienta", "30"});
        const double plain = luxels_at(KingpinLight("kp_light_room.map", args).data, {256, 128, 0})[0];
        const double added = luxels_at(KingpinLight("kp_light_room.map", ambient).data, {256, 128, 0})[0];
        EXPECT_NEAR(added - plain, 30, 1) << (args.empty() ? "defaults" : "-classic");
    }

    KingpinLight("kp_light_room.map", {"-ambienta", "64"});
    EXPECT_FLOAT_EQ(light_options.minlight.value(), 0.5);
    EXPECT_TRUE(light_options.addminlight.value());
    KingpinLight("kp_light_room.map", {"-minlight", "0.25"});
    EXPECT_FLOAT_EQ(light_options.minlight.value(), 0.25);
    EXPECT_TRUE(light_options.addminlight.value());
}

TEST_F(kingpinLight, gamedir)
{
    // a red surface-light texture only in the game folder given by -gamedir
    const fs::path dir = KingpinTestDir() / "game";
    std::vector<uint8_t> tga{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 16, 0, 32, 0x28};
    for (int i = 0; i < 16 * 16; i++) {
        tga.insert(tga.end(), {0, 0, 255, 255});
    }
    fs::create_directories(dir / "textures" / "kpc");
    KingpinWriteFile(dir / "textures" / "kpc" / "game_red.tga", tga);
    const mbsp_t data =
        light_text("game_red.map", patch_room("kpc/game_red"), {"-gamedir", dir.string(), "-bouncecolorscale", "0"})
            .data;
    EXPECT_GT(floor_red_over_blue(data), 2.0);
}

TEST_F(kingpinLight, notedOptions)
{
    KingpinLight("kp_light_room.map", {"-nostopbleed", "-chopsky", "64", "-nostopbleed", "-nocolor", "-scale", "1.5"});
    EXPECT_EQ(KingpinLogCount("-nostopbleed has no effect in kpc-light"), 1);
    EXPECT_EQ(KingpinLogCount("WARNING: -nostopbleed"), 0);
    EXPECT_EQ(KingpinLogCount("WARNING: -chopsky has no effect in kpc-light"), 1);
    EXPECT_EQ(KingpinLogCount("WARNING: -nocolor has no effect in kpc-light"), 1);
    EXPECT_EQ(KingpinLogCount("WARNING: -scale has no effect in kpc-light"), 1);
}

TEST_F(kingpinLight, badNumber)
{
    EXPECT_THROW(KingpinLight("kp_light_room.map", {"-chop", "big"}), std::exception);
    EXPECT_THROW(KingpinLight("kp_light_room.map", {"-maxlighta", "1x"}), std::exception);
    EXPECT_THROW(KingpinLight("kp_light_room.map", {"-maxlighta", "-10"}), std::exception);
    // upstream's 0 would not clamp at all
    EXPECT_THROW(KingpinLight("kp_light_room.map", {"-maxlight", "0"}), std::exception);
    EXPECT_THROW(KingpinLight("kp_light_room.map", {"-maxlighta", "0"}), std::exception);
    EXPECT_THROW(KingpinLight("kp_light_room.map", {"-ambient", "1e300"}), std::exception);
    EXPECT_THROW(KingpinLight("kp_light_room.map", {"-chop"}), std::exception);
}

// the room with two 128 x 128 slabs 160 up, each under a light, in the given face definitions (west, east); returns the
// floor's luxels under each
static std::pair<qvec3d, qvec3d> under_slabs(
    const std::string &name, const std::string &west_face, const std::string &east_face)
{
    const std::string lights = "{\n\"classname\" \"light\"\n\"origin\" \"128 128 240\"\n\"light\" \"300\"\n}\n"
                               "{\n\"classname\" \"light\"\n\"origin\" \"384 128 240\"\n\"light\" \"300\"\n}\n";
    const std::string slabs =
        KingpinBox({64, 64, 160}, {192, 192, 164}, west_face) + KingpinBox({320, 64, 160}, {448, 192, 164}, east_face);
    const mbsp_t data = light_text(name, KingpinRoomMap(slabs, lights)).data;
    return {luxels_at(data, {128, 128, 0}), luxels_at(data, {384, 128, 0})};
}

TEST_F(kingpinLight, alphaFenceLetsLightThrough)
{
    const auto [fence, opaque] = under_slabs("fence.map", "kpc/fence 0 0 0 1 1 0 4096 0", "kpc/fence 0 0 0 1 1 0 0 0");
    EXPECT_GT(fence[0], opaque[0] + 10);
}

TEST_F(kingpinLight, bit25CastsFullShadow)
{
    const std::string plain = "kpc/fence 0 0 0 1 1 0 0 0";
    const qvec3d snow = under_slabs("bit25.map", "kpc/fence 0 0 0 1 1 0 33554432 0", plain).first;
    const qvec3d opaque = under_slabs("plain.map", plain, plain).first;
    EXPECT_NEAR(snow[0], opaque[0], 1);
}

// a 512 x 512 x 256 room without lights whose ceiling is the given face definition, with the worldspawn keys
static mbsp_t sky_room(const std::string &name, const std::string &ceiling, const std::string &keys)
{
    const std::string wall = "kpc/wall 0 0 0 1 1 0 0 0";
    const std::string text =
        "{\n\"classname\" \"worldspawn\"\n" + keys +
        KingpinBox({-16, -16, -16}, {528, 528, 0}, "kpc/floor 0 0 0 1 1 0 0 0") +
        KingpinBox({-16, -16, 256}, {528, 528, 272}, ceiling) + KingpinBox({-16, 0, 0}, {0, 512, 256}, wall) +
        KingpinBox({512, 0, 0}, {528, 512, 256}, wall) + KingpinBox({-16, -16, 0}, {528, 0, 256}, wall) +
        KingpinBox({-16, 512, 0}, {528, 528, 256}, wall) + "}\n" +
        "{\n\"classname\" \"info_player_start\"\n\"origin\" \"256 256 40\"\n}\n";
    return light_text(name, text).data;
}

// the warning for sun keys with no lit sky face
static const std::string sun_warning = "WARNING: the sun keys light nothing";

TEST_F(kingpinLight, sunNeedsLitSky)
{
    const std::string sun = "\"_sunlight\" \"300\"\n\"_sun_mangle\" \"0 -90 0\"\n";

    EXPECT_EQ(luxels_at(sky_room("sky.map", "kpc/sky 0 0 0 1 1 0 4 0", sun), {256, 256, 0})[0], 0);
    EXPECT_EQ(KingpinLogCount(sun_warning), 1);
    EXPECT_EQ(luxels_at(sky_room("sky_light0.map", "kpc/sky 0 0 0 1 1 0 5 0", sun), {256, 256, 0})[0], 0);
    EXPECT_EQ(KingpinLogCount(sun_warning), 2);

    const double without = luxels_at(sky_room("sky100.map", "kpc/sky 0 0 0 1 1 0 5 100", {}), {256, 256, 0})[0];
    const double with = luxels_at(sky_room("sky100_sun.map", "kpc/sky 0 0 0 1 1 0 5 100", sun), {256, 256, 0})[0];
    EXPECT_GT(with, without + 20);
    EXPECT_EQ(KingpinLogCount(sun_warning), 2);

    // a sun from a light entity, once per run
    const std::string sun_lights =
        "{\n\"classname\" \"light\"\n\"origin\" \"128 128 128\"\n\"_sun\" \"1\"\n\"mangle\" \"0 -90 0\"\n}\n";
    light_text("sun_entity.map", KingpinRoomMap({}, sun_lights + sun_lights));
    EXPECT_EQ(KingpinLogCount(sun_warning), 3);
}

// each face's lightmap, in face order (upstream lays the lightmaps out in the order its threads finish them)
static std::vector<std::vector<uint8_t>> face_lightmaps(const mbsp_t &bsp)
{
    std::vector<std::vector<uint8_t>> lightmaps;
    for (const mface_t &face : bsp.dfaces) {
        const size_t styles =
            std::count_if(face.styles.begin(), face.styles.end(), [](uint8_t s) { return s != 255; });
        const size_t bytes = 3 * styles * faceextents_t(face, bsp, LMSCALE_DEFAULT).numsamples();
        if (face.lightofs < 0) {
            lightmaps.emplace_back();
        } else if (size_t(face.lightofs) + bytes > bsp.dlightdata.size()) {
            ADD_FAILURE() << "lightmap outside the lump";
            lightmaps.emplace_back();
        } else {
            lightmaps.emplace_back(
                bsp.dlightdata.begin() + face.lightofs, bsp.dlightdata.begin() + face.lightofs + bytes);
        }
    }
    return lightmaps;
}

// text with every from replaced by to
static std::string replaced_all(std::string text, const std::string &from, const std::string &to)
{
    EXPECT_NE(text.find(from), std::string::npos) << from;
    for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

TEST_F(kingpinLight, sunAmbientNeedsLitSky)
{
    const std::vector<uint8_t> file = KingpinReadFile(KingpinMapsDir() / "kp_light_sky.map");
    const std::string map(file.begin(), file.end());
    const std::string sun_angle = "\"_sun_angle\" \"0 -60\"";

    // lit sky faces and no sun keys: the key changes the lighting, with no sun warning
    const std::string lit_sky = replaced_all(map, sun_angle, {}), sun_light = "\"_sun_light\" \"150\"";
    const auto without = face_lightmaps(light_text("lit_sky.map", replaced_all(lit_sky, sun_light, {})).data);
    const std::string ambient = replaced_all(lit_sky, sun_light, "\"_sun_ambient\" \"20\"");
    EXPECT_NE(without, face_lightmaps(light_text("ambient.map", ambient).data));
    EXPECT_EQ(KingpinLogCount(sun_warning), 0);

    // sky faces without LIGHT: the key changes no luxel
    const std::string sky_only = replaced_all(map, "kpc/sky 0 0 0 1 1 0 5 100", "kpc/sky 0 0 0 1 1 0 4 100");
    const auto plain = face_lightmaps(light_text("sky_only.map", sky_only).data);
    for (const std::string value : {"20", "20 0 0"}) {
        const std::string keyed = replaced_all(sky_only, sun_angle, sun_angle + "\n\"_sun_ambient\" \"" + value + "\"");
        EXPECT_EQ(plain, face_lightmaps(light_text("sky_only_ambient.map", keyed).data)) << value;
    }
}

TEST_F(kingpinLight, noBspxByDefault)
{
    const fs::path bsp = KingpinLight("kp_light_room.map").bsp;
    const std::vector<uint8_t> file = KingpinReadFile(bsp);
    ASSERT_GE(file.size(), 8 + 19 * 8);
    size_t end = 0;
    for (size_t i = 0; i < 19; i++) {
        uint32_t ofs, len;
        memcpy(&ofs, &file[8 + i * 8], 4);
        memcpy(&len, &file[12 + i * 8], 4);
        end = std::max(end, size_t(ofs) + len);
    }
    EXPECT_LE(file.size(), (end + 3) & ~size_t(3));
}

// each face's lightmap is the same on every run; the lump's order of faces is not
TEST_F(kingpinLight, deterministic)
{
    const mbsp_t first = KingpinLight("kp_light_room.map").data;
    const mbsp_t second = KingpinLight("kp_light_room.map").data;
    ASSERT_EQ(first.dlightdata.size(), second.dlightdata.size());
    const auto a = face_lightmaps(first), b = face_lightmaps(second);
    ASSERT_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size(); i++) {
        EXPECT_EQ(a[i], b[i]) << "face " << i;
    }
}
