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
#include "../test_main.hh"

#include <light/arghrad.hh>
#include <light/light.hh>
#include <qbsp/qbsp.hh>
#include <common/bsputils.hh>
#include <common/gamedef_kingpin.hh>

#include <algorithm>
#include <cmath>
#include <string>
#include <tuple>

class kingpinLight : public kingpin_test
{
};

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
    KingpinLightText(
        "bounce_key.map", KingpinWorldspawnKeys(KingpinRoomMap({}), "\"_bounce\" \"2\"\n\"_dirt\" \"0\"\n"));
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
    KingpinLightText(
        "bounce_both.map", KingpinWorldspawnKeys(KingpinRoomMap({}), "\"_bounce\" \"2\"\n"), {"-bounce", "3"});
    EXPECT_EQ(light_options.bounce.value(), 3);
}

// an ambient option beats the worldspawn's _minlight, which then adds nothing
TEST_F(kingpinLight, ambientOptionBeatsWorldspawnMinlight)
{
    KingpinLightText(
        "minlight_both.map", KingpinWorldspawnKeys(KingpinRoomMap({}), "\"_minlight\" \"50\"\n"), {"-ambienta", "10"});
    EXPECT_FLOAT_EQ(light_options.minlight.value(), 10.f / 128);
    KingpinLightText(
        "minlight_both.map", KingpinWorldspawnKeys(KingpinRoomMap({}), "\"_minlight\" \"50\"\n"), {"-minlight", "0.5"});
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
    EXPECT_NEAR(luxels_at(KingpinLightText("patch.map", map).data, patch, down)[0], 196, 1);
    EXPECT_LT(luxels_at(KingpinLightText("patch.map", map, {"-classic"}).data, patch, down)[0], 185);
}

TEST_F(kingpinLight, surfaceLightColour)
{
    const double warm = floor_red_over_blue(KingpinLightText("warm.map", patch_room("kpc/light_warm")).data);
    const double cool = floor_red_over_blue(KingpinLightText("cool.map", patch_room("kpc/light_cool")).data);
    EXPECT_GT(warm, cool + 0.1);

    // -classic: surface lights are white, whatever the texture
    const double classic_warm =
        floor_red_over_blue(KingpinLightText("warm.map", patch_room("kpc/light_warm"), {"-classic"}).data);
    const double classic_cool =
        floor_red_over_blue(KingpinLightText("cool.map", patch_room("kpc/light_cool"), {"-classic"}).data);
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
    const mbsp_t data = KingpinLightText("patch.map", patch_room("kpc/light_warm")).data;
    ASSERT_FALSE(data.dlightdata.empty());
    EXPECT_EQ(*std::max_element(data.dlightdata.begin(), data.dlightdata.end()), 196);

    // the original light's forms: -maxlighta counts luxel bytes, -maxlight 128 of them
    const mbsp_t a = KingpinLightText("patch.map", patch_room("kpc/light_warm"), {"-maxlighta", "150"}).data;
    EXPECT_EQ(*std::max_element(a.dlightdata.begin(), a.dlightdata.end()), 150);
    const mbsp_t units = KingpinLightText("patch.map", patch_room("kpc/light_warm"), {"-maxlight", "1"}).data;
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
    const mbsp_t data = KingpinLightText(
        "game_red.map", patch_room("kpc/game_red"), {"-gamedir", dir.string(), "-bouncecolorscale", "0"})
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
    const mbsp_t data = KingpinLightText(name, KingpinRoomMap(slabs, lights)).data;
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

// the map of a 512 x 512 x 256 room without lights whose ceiling is the given face definition, with the worldspawn keys
static std::string sky_room_text(const std::string &ceiling, const std::string &keys)
{
    const std::string wall = "kpc/wall 0 0 0 1 1 0 0 0";
    return "{\n\"classname\" \"worldspawn\"\n" + keys +
           KingpinBox({-16, -16, -16}, {528, 528, 0}, "kpc/floor 0 0 0 1 1 0 0 0") +
           KingpinBox({-16, -16, 256}, {528, 528, 272}, ceiling) + KingpinBox({-16, 0, 0}, {0, 512, 256}, wall) +
           KingpinBox({512, 0, 0}, {528, 512, 256}, wall) + KingpinBox({-16, -16, 0}, {528, 0, 256}, wall) +
           KingpinBox({-16, 512, 0}, {528, 528, 256}, wall) + "}\n" +
           "{\n\"classname\" \"info_player_start\"\n\"origin\" \"256 256 40\"\n}\n";
}

// the room of sky_room_text, compiled and lit with light_args
static mbsp_t sky_room(const std::string &name, const std::string &ceiling, const std::string &keys,
    const std::vector<std::string> &light_args = {})
{
    return KingpinLightText(name, sky_room_text(ceiling, keys), light_args).data;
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
    KingpinLightText("sun_entity.map", KingpinRoomMap({}, sun_lights + sun_lights));
    EXPECT_EQ(KingpinLogCount(sun_warning), 3);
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

// kp_light_sky.map without its sun keys, with the worldspawn keys and the extra entities added; without its light when
// light is false
static std::string sky_window_map(const std::string &keys, bool light = true, const std::string &entities = {})
{
    const std::vector<uint8_t> file = KingpinReadFile(KingpinMapsDir() / "kp_light_sky.map");
    std::string map(file.begin(), file.end());
    std::erase(map, '\r');
    map = replaced_all(replaced_all(map, "\"_sun_light\" \"150\"\n", {}), "\"_sun_angle\" \"0 -60\"\n", {});
    if (!light) {
        map = replaced_all(map, "\"classname\" \"light\"", "\"classname\" \"info_null\"");
    }
    return KingpinWorldspawnKeys(map, keys) + entities;
}

static std::string sun_ambient_key(const std::string &value)
{
    return "\"_sun_ambient\" \"" + value + "\"\n";
}

// a style-0 luxel: where it lies (rounded to whole units), its face's normal and texture, and its colour
struct luxel_t
{
    qvec3d pos;
    qvec3d normal;
    std::string texture;
    qvec3d color;
};

// the style-0 luxels of model's faces
static std::vector<luxel_t> style0_luxels(const mbsp_t &bsp, int model = 0)
{
    std::vector<luxel_t> luxels;
    const dmodelh2_t &m = bsp.dmodels.at(model);
    for (int32_t i = m.firstface; i < m.firstface + m.numfaces; i++) {
        const mface_t &face = bsp.dfaces.at(i);
        if (face.lightofs < 0 || face.styles[0] != 0) {
            continue;
        }
        const faceextents_t extents(face, bsp, LMSCALE_DEFAULT);
        const qvec3d normal = Face_Normal(&bsp, &face);
        for (int y = 0; y < extents.height(); y++) {
            for (int x = 0; x < extents.width(); x++) {
                const qvec3f at = extents.LMCoordToWorld({float(x), float(y)});
                luxels.push_back(
                    {{std::round(at[0]), std::round(at[1]), std::round(at[2])}, normal, Face_TextureName(&bsp, &face),
                        qvec3d(LM_Sample(&bsp, &face, nullptr, extents, face.lightofs, {x, y}))});
            }
        }
    }
    return luxels;
}

// whether luxel is on the floor (z 0, facing up) with x0 <= x < x1 and y0 <= y < y1
static bool on_floor(const luxel_t &luxel, double x0, double y0, double x1, double y1)
{
    return luxel.normal == qvec3d{0, 0, 1} && luxel.pos[2] == 0 && x0 <= luxel.pos[0] && luxel.pos[0] < x1 &&
           y0 <= luxel.pos[1] && luxel.pos[1] < y1;
}

// whether luxel is on a wall
static bool on_wall(const luxel_t &luxel)
{
    return luxel.normal[2] == 0;
}

// the open room's band on the -x wall: y 128..384, z 96..160
static bool on_wall_band(const luxel_t &luxel)
{
    return luxel.normal == qvec3d{1, 0, 0} && luxel.pos[0] == 0 && 128 <= luxel.pos[1] && luxel.pos[1] < 384 &&
           96 <= luxel.pos[2] && luxel.pos[2] < 160;
}

// the mean red of the luxels that pass
template<typename Pred>
static double mean_red(const std::vector<luxel_t> &luxels, Pred pass)
{
    double sum = 0;
    size_t n = 0;
    for (const luxel_t &luxel : luxels) {
        if (pass(luxel)) {
            sum += luxel.color[0];
            n++;
        }
    }
    EXPECT_GT(n, 0);
    return n ? sum / n : 0;
}

// the open room's floor middle (x and y 128..384)
static double floor_middle(const std::vector<luxel_t> &luxels)
{
    return mean_red(luxels, [](const luxel_t &l) { return on_floor(l, 128, 128, 384, 384); });
}

// the sky window map's floor under the window, along arm 1, and in arm 2's far patch that sees no sky face
static double window_floor(const std::vector<luxel_t> &luxels)
{
    return mean_red(luxels, [](const luxel_t &l) { return on_floor(l, 32, 128, 160, 256); });
}
static double arm1_floor(const std::vector<luxel_t> &luxels)
{
    return mean_red(luxels, [](const luxel_t &l) { return on_floor(l, 16, 16, 368, 240); });
}
static double hidden_floor(const std::vector<luxel_t> &luxels)
{
    return mean_red(luxels, [](const luxel_t &l) { return on_floor(l, 384, 320, 448, 384); });
}

static const std::string lit_sky_ceiling = "kpc/sky 0 0 0 1 1 0 5 100";

// _sun_ambient sets every sample that sees a lit sky face to the key's level, in luxel bytes, before bounce; the sky
// faces' own light is gone, whatever their value (observed from the original tools' output)
TEST_F(kingpinLight, sunAmbientLevel)
{
    for (const std::vector<std::string> &mode : {std::vector<std::string>{}, std::vector<std::string>{"-classic"}}) {
        for (const int level : {20, 60}) {
            std::vector<std::string> args = mode;
            args.insert(args.end(), {"-bounce", "0"});
            const auto luxels =
                style0_luxels(sky_room("level" + std::to_string(level) + (mode.empty() ? "" : "_classic") + ".map",
                    lit_sky_ceiling, sun_ambient_key(std::to_string(level)), args));
            for (const luxel_t &l : luxels) {
                if (on_floor(l, -1, -1, 513, 513) || on_wall(l)) {
                    EXPECT_NEAR(l.color[0], level, 1) << (mode.empty() ? "defaults " : "-classic ") << l.pos;
                }
            }
        }
    }
    for (const std::string value : {"50", "200"}) {
        const auto luxels = style0_luxels(sky_room(
            "value" + value + ".map", "kpc/sky 0 0 0 1 1 0 5 " + value, sun_ambient_key("20"), {"-bounce", "0"}));
        for (const luxel_t &l : luxels) {
            if (on_floor(l, -1, -1, 513, 513) || on_wall(l)) {
                EXPECT_NEAR(l.color[0], 20, 1) << "value " << value << ' ' << l.pos;
            }
        }
    }
    const auto red = style0_luxels(sky_room("red.map", lit_sky_ceiling, sun_ambient_key("20 0 0"), {"-bounce", "0"}));
    for (const luxel_t &l : red) {
        if (on_floor(l, -1, -1, 513, 513) || on_wall(l)) {
            EXPECT_NEAR(l.color[0], 20, 1) << l.pos;
            EXPECT_EQ(l.color[1], 0) << l.pos;
            EXPECT_EQ(l.color[2], 0) << l.pos;
        }
    }
}

// the faces in a sky face's own plane never see it: the ceiling round the window stays dark
TEST_F(kingpinLight, sunAmbientCoplanar)
{
    const auto luxels = style0_luxels(
        KingpinLightText("coplanar.map", sky_window_map(sun_ambient_key("20"), false), {"-bounce", "0"}).data);
    size_t ceiling = 0;
    for (const luxel_t &l : luxels) {
        if (l.normal == qvec3d{0, 0, -1} && l.pos[2] == 256 && l.texture == "kpc/wall") {
            EXPECT_EQ(l.color[0], 0) << l.pos;
            ceiling++;
        }
    }
    EXPECT_GT(ceiling, 0);
}

// the open room under the lit sky, compiled and lit as Quake II by upstream's qbsp and light
static mbsp_t quake2_sky_room()
{
    const fs::path map = KingpinTestDir() / "quake2.map", bsp = KingpinTestDir() / "quake2.bsp";
    KingpinWriteText(map, sky_room_text(lit_sky_ceiling, {}));
    kingpin::set_default_game(false);
    // Kingpin is the default game again when the run ends, however it ends
    struct kingpin_again_t
    {
        ~kingpin_again_t() { kingpin::set_default_game(true); }
    } const kingpin_again;
    InitQBSP({"", "-noverbose", "-q2bsp", "-path", KingpinMapsDir().string(), map.string(), bsp.string()});
    ProcessFile();
    light_main({"", "-noverbose", "-nodefaultpaths", "-path", KingpinMapsDir().string(), bsp.string()});
    mbsp_t data = KingpinLoad(bsp);
    EXPECT_EQ(data.loadversion, &bspver_q2);
    return data;
}

// lighting another game's map after a Kingpin map with the key: the key's level and pieces are Kingpin's alone
TEST_F(kingpinLight, sunAmbientOtherGame)
{
    const auto before = KingpinFaceLightmaps(quake2_sky_room());
    sky_room("kingpin.map", lit_sky_ceiling, sun_ambient_key("20"));
    EXPECT_EQ(before, KingpinFaceLightmaps(quake2_sky_room()));
}

// where arm 2's floor starts to see a centre of the window's 64-unit pieces, row by row
TEST_F(kingpinLight, sunAmbientEdge)
{
    const auto luxels = style0_luxels(
        KingpinLightText("edge.map", sky_window_map(sun_ambient_key("20"), false), {"-bounce", "0"}).data);
    // the first lit x in the rows y 272..368 (observed from the original tools' output); none at y 368
    const std::vector<std::pair<double, double>> rows{
        {272, 432}, {288, 464}, {304, 512}, {320, 544}, {336, 592}, {352, 624}, {368, -1}};
    for (const auto &[y, expected] : rows) {
        double first = -1;
        for (const luxel_t &l : luxels) {
            if (on_floor(l, 384, y, 641, y + 1) && l.color[0] >= 10 && (first < 0 || l.pos[0] < first)) {
                first = l.pos[0];
            }
        }
        if (expected < 0) {
            EXPECT_EQ(first, -1) << "y " << y;
        } else {
            EXPECT_NEAR(first, expected, 16) << "y " << y;
        }
    }
}

// -classic, with bounce: the levels the original light gives with the key, within 15%, where the key gives most of
// the level
TEST_F(kingpinLight, sunAmbientClassic)
{
    for (const auto &[level, floor, band] : {std::tuple{20, 26.4, 29.5}, std::tuple{60, 80.1, 89.4}}) {
        const auto luxels = style0_luxels(sky_room("classic" + std::to_string(level) + ".map", lit_sky_ceiling,
            sun_ambient_key(std::to_string(level)), {"-classic"}));
        EXPECT_NEAR(floor_middle(luxels), floor, floor * 0.15) << level;
        EXPECT_NEAR(mean_red(luxels, on_wall_band), band, band * 0.15) << level;
    }
    const auto luxels =
        style0_luxels(KingpinLightText("window.map", sky_window_map(sun_ambient_key("20")), {"-classic"}).data);
    EXPECT_NEAR(window_floor(luxels), 42.0, 42.0 * 0.15);
    EXPECT_NEAR(arm1_floor(luxels), 48.4, 48.4 * 0.15);
    // what the level bounces into the patch that sees no sky face: its rise over the same map without the key
    const auto without = style0_luxels(KingpinLightText("window_without.map", sky_window_map({}), {"-classic"}).data);
    EXPECT_NEAR(hidden_floor(luxels) - hidden_floor(without), 6.0, 2.0);
}

// the defaults, with bounce: the level and what it bounces, no more than -classic's
TEST_F(kingpinLight, sunAmbientDefaults)
{
    for (const auto &[level, classic] : {std::pair{20, 26.4}, std::pair{60, 80.1}}) {
        const double floor = floor_middle(style0_luxels(sky_room(
            "defaults" + std::to_string(level) + ".map", lit_sky_ceiling, sun_ambient_key(std::to_string(level)))));
        EXPECT_GE(floor, level);
        EXPECT_LE(floor, classic * 1.15);
    }
    const double without = hidden_floor(style0_luxels(KingpinLightText("without.map", sky_window_map({})).data));
    const double with =
        hidden_floor(style0_luxels(KingpinLightText("with.map", sky_window_map(sun_ambient_key("20"))).data));
    EXPECT_GT(with, without);
}

// a world brush blocks the line to the sky's pieces; a brush entity without its own shadow key does not, on itself
// either
TEST_F(kingpinLight, sunAmbientShadows)
{
    // the slab x 224..240 across arm 1; the floor behind it (x 256..320) sees no window piece past it
    const std::string slab = KingpinBox({224, 0, 0}, {240, 256, 128}, "kpc/wall 0 0 0 1 1 0 0 0");
    const auto behind = [](const luxel_t &l) { return on_floor(l, 256, 16, 321, 241); };
    for (const auto &[classname, level] : {std::pair{"func_group", 0}, std::pair{"func_wall", 20}}) {
        const std::string entity = "{\n\"classname\" \"" + std::string(classname) + "\"\n" + slab + "}\n";
        const auto luxels = style0_luxels(
            KingpinLightText("slab.map", sky_window_map(sun_ambient_key("20"), false, entity), {"-bounce", "0"}).data);
        size_t n = 0;
        for (const luxel_t &l : luxels) {
            if (behind(l)) {
                EXPECT_NEAR(l.color[0], level, 1) << classname << ' ' << l.pos;
                n++;
            }
        }
        EXPECT_GT(n, 0) << classname;
    }

    // the pillar x 224..256, y 160..192 as a func_wall: its +x and -y faces, which face away from the window, get the
    // level
    const std::string pillar = "{\n\"classname\" \"func_wall\"\n" +
                               KingpinBox({224, 160, 0}, {256, 192, 192}, "kpc/wall 0 0 0 1 1 0 0 0") + "}\n";
    const auto luxels = style0_luxels(
        KingpinLightText("pillar.map", sky_window_map(sun_ambient_key("20"), false, pillar), {"-bounce", "0"}).data, 1);
    size_t n = 0;
    for (const luxel_t &l : luxels) {
        if (l.normal == qvec3d{1, 0, 0} || l.normal == qvec3d{0, -1, 0}) {
            EXPECT_NEAR(l.color[0], 20, 1) << l.pos;
            n++;
        }
    }
    EXPECT_GT(n, 0);

    // the same pillar as a world brush: those faces see the window only past their own plane, and get nothing
    const std::string world_pillar = "{\n\"classname\" \"func_group\"\n" +
                                     KingpinBox({224, 160, 0}, {256, 192, 192}, "kpc/wall 0 0 0 1 1 0 0 0") + "}\n";
    const auto world = style0_luxels(KingpinLightText(
        "world_pillar.map", sky_window_map(sun_ambient_key("20"), false, world_pillar), {"-bounce", "0"})
            .data);
    size_t away = 0;
    for (const luxel_t &l : world) {
        const bool plus_x = l.normal == qvec3d{1, 0, 0} && l.pos[0] == 256 && 160 <= l.pos[1] && l.pos[1] <= 192;
        const bool minus_y = l.normal == qvec3d{0, -1, 0} && l.pos[1] == 160 && 224 <= l.pos[0] && l.pos[0] <= 256;
        if ((plus_x || minus_y) && l.pos[2] <= 192) {
            EXPECT_NEAR(l.color[0], 0, 1) << l.pos;
            away++;
        }
    }
    EXPECT_GT(away, 0);
}

// arm 2's west wall (x 384, facing +x) sees the window only past its own plane: the column at the corner (y 256) keeps
// at most the half of its samples on the lit side of the corner
TEST_F(kingpinLight, sunAmbientCorner)
{
    for (const auto &[args, most] : {std::pair{std::vector<std::string>{"-bounce", "0"}, 10.0},
             std::pair{std::vector<std::string>{"-classic", "-bounce", "0"}, 0.0}}) {
        const auto luxels = style0_luxels(KingpinLightText(
            args.size() == 2 ? "corner.map" : "corner_classic.map", sky_window_map(sun_ambient_key("20"), false), args)
                .data);
        size_t n = 0;
        for (const luxel_t &l : luxels) {
            if (l.normal == qvec3d{1, 0, 0} && l.pos[0] == 384 && l.pos[1] == 256) {
                EXPECT_LE(l.color[0], most + 1) << args.front() << ' ' << l.pos;
                n++;
            }
        }
        EXPECT_GT(n, 0);
    }
}

// an all-zero key is no level: the sky keeps its own light (observed from the original tools' output)
TEST_F(kingpinLight, sunAmbientZero)
{
    const auto plain = KingpinFaceLightmaps(sky_room("plain.map", lit_sky_ceiling, {}));
    for (const std::string value : {"0", "0 0 0"}) {
        EXPECT_EQ(plain, KingpinFaceLightmaps(sky_room("zero.map", lit_sky_ceiling, sun_ambient_key(value)))) << value;
    }
}

// _sky_ambient is noted and ignored, alone and beside _sun_ambient (observed from the original tools' output)
TEST_F(kingpinLight, skyAmbientIgnored)
{
    const std::string sky_ambient = "\"_sky_ambient\" \"20\"\n";
    const std::string note = "key \"_sky_ambient\" on worldspawn is not supported yet";
    EXPECT_EQ(KingpinFaceLightmaps(KingpinLightText("plain.map", sky_window_map({})).data),
        KingpinFaceLightmaps(KingpinLightText("sky.map", sky_window_map(sky_ambient)).data));
    EXPECT_EQ(KingpinLogCount(note), 1);
    EXPECT_EQ(KingpinFaceLightmaps(KingpinLightText("sun.map", sky_window_map(sun_ambient_key("20"))).data),
        KingpinFaceLightmaps(KingpinLightText("both.map", sky_window_map(sun_ambient_key("20") + sky_ambient)).data));
    EXPECT_EQ(KingpinLogCount(note), 2);
}

// each face's lightmap of style, in face order (empty for a face without one)
static std::vector<std::vector<uint8_t>> style_lightmaps(const mbsp_t &bsp, uint8_t style)
{
    std::vector<std::vector<uint8_t>> lightmaps;
    const auto all = KingpinFaceLightmaps(bsp);
    for (size_t i = 0; i < bsp.dfaces.size(); i++) {
        const auto &styles = bsp.dfaces[i].styles;
        const auto at = std::find(styles.begin(), styles.end(), style);
        const size_t bytes = 3 * faceextents_t(bsp.dfaces[i], bsp, LMSCALE_DEFAULT).numsamples();
        const size_t from = (at - styles.begin()) * bytes;
        lightmaps.emplace_back();
        if (at != styles.end() && from + bytes <= all[i].size()) {
            lightmaps.back().assign(all[i].begin() + from, all[i].begin() + from + bytes);
        }
    }
    return lightmaps;
}

TEST_F(kingpinLight, sunAmbientNeedsLitSky)
{
    // lit sky faces and no sun keys: the key changes the lighting, with no sun warning
    const auto without = KingpinFaceLightmaps(KingpinLightText("lit_sky.map", sky_window_map({})).data);
    EXPECT_NE(
        without, KingpinFaceLightmaps(KingpinLightText("ambient.map", sky_window_map(sun_ambient_key("20"))).data));
    EXPECT_EQ(KingpinLogCount(sun_warning), 0);

    // sky faces without LIGHT: the key changes no luxel, and gives the sun warning once a run
    const std::string sky_only = replaced_all(sky_window_map({}), lit_sky_ceiling, "kpc/sky 0 0 0 1 1 0 4 100");
    const auto plain = KingpinFaceLightmaps(KingpinLightText("sky_only.map", sky_only).data);
    for (const std::string value : {"20", "20 0 0"}) {
        const std::string keyed = KingpinWorldspawnKeys(sky_only, sun_ambient_key(value));
        EXPECT_EQ(plain, KingpinFaceLightmaps(KingpinLightText("sky_only_ambient.map", keyed).data)) << value;
    }
    EXPECT_EQ(KingpinLogCount(sun_warning), 2);

    // a switchable light's own lightmaps: the key changes none
    const std::string styled =
        "{\n\"classname\" \"light\"\n\"origin\" \"288 64 128\"\n\"light\" \"200\"\n\"style\" \"1\"\n}\n";
    const auto style1 = style_lightmaps(KingpinLightText("styled.map", sky_window_map({}, true, styled)).data, 1);
    EXPECT_NE(style1, std::vector<std::vector<uint8_t>>(style1.size()));
    EXPECT_EQ(style1,
        style_lightmaps(
            KingpinLightText("styled_ambient.map", sky_window_map(sun_ambient_key("20"), true, styled)).data, 1));
}

// the count of the last run's surface light points, from this test's log
static size_t surface_light_points()
{
    const std::string text = " surface light points in use";
    size_t points = 0;
    for (const std::string &line : get_current_test_log()) {
        if (const size_t at = line.find(text); at != std::string::npos) {
            points = std::stoul(line.substr(0, at));
        }
    }
    return points;
}

// the mean colour of the luxels that pass
template<typename Pred>
static qvec3d mean_color(const std::vector<luxel_t> &luxels, Pred pass)
{
    qvec3d sum{};
    size_t n = 0;
    for (const luxel_t &luxel : luxels) {
        if (pass(luxel)) {
            sum += luxel.color;
            n++;
        }
    }
    EXPECT_GT(n, 0);
    return n ? sum / double(n) : qvec3d{};
}

// whether luxel is in the open room's floor middle (x and y 128..384)
static bool in_floor_middle(const luxel_t &luxel)
{
    return on_floor(luxel, 128, 128, 384, 384);
}

// at the defaults a surface light lights at its value in its texture's hue: a 10,000 patch of kpc/wall (110 92 73) as
// strongly as one of kpc/light_warm (255 200 140), red the brightest channel of both; -classic: both white, and equal
TEST_F(kingpinLight, surfaceLightHue)
{
    const qvec3d under{256, 256, 0};
    for (const bool classic : {false, true}) {
        std::vector<std::string> args{"-bounce", "0"};
        if (classic) {
            args.push_back("-classic");
        }
        const qvec3d wall = luxels_at(KingpinLightText("hue_wall.map", patch_room("kpc/wall"), args).data, under);
        const qvec3d warm = luxels_at(KingpinLightText("hue_warm.map", patch_room("kpc/light_warm"), args).data, under);
        if (classic) {
            EXPECT_EQ(wall, warm);
            EXPECT_EQ(wall[0], wall[2]);
        } else {
            EXPECT_NEAR(wall[0], warm[0], warm[0] * 0.01);
            EXPECT_NEAR(wall[1] / wall[0], 92.0 / 110, 0.02 * 92 / 110);
            EXPECT_NEAR(wall[2] / wall[0], 73.0 / 110, 0.02 * 73 / 110);
        }
    }
}

// a texture that is not found: its surface light is white at full strength, its faces bounce neutral grey, and one
// warning gives the count
TEST_F(kingpinLight, missingTexture)
{
    const qvec3d under{256, 256, 0};
    const std::string map = patch_room("kpc/not_found");
    const qvec3d missing =
        luxels_at(KingpinLightText("missing.map", map, {"-bounce", "0", "-dirt", "0", "-noextra"}).data, under);
    EXPECT_EQ(KingpinLogCount("WARNING: 1 textures not found"), 1);
    EXPECT_EQ(missing[0], missing[1]);
    EXPECT_EQ(missing[0], missing[2]);
    const qvec3d classic = luxels_at(KingpinLightText("missing.map", map, {"-classic", "-bounce", "0"}).data, under);
    EXPECT_NEAR(missing[0], classic[0], classic[0] * 0.01);

    // no texture found: the defaults bounce as with -bouncecolorscale 0
    const std::string none_found = replaced_all(map, "kpc/", "kpc/not_found_");
    EXPECT_EQ(KingpinFaceLightmaps(KingpinLightText("none_found.map", none_found).data),
        KingpinFaceLightmaps(KingpinLightText("none_found.map", none_found, {"-bouncecolorscale", "0"}).data));
    EXPECT_EQ(KingpinLogCount("WARNING: 3 textures not found"), 2);
}

// a sky colour at most 1 in every channel (_sun_surface's, here -sky_surface, the same setting): a grey, white and
// black are no colour; a tint lights the sky at the face's value in the hue of that tint times its texture's
// (-classic: the tint's), never clamped (observed from the original tools' output)
TEST_F(kingpinLight, sunSurfaceColour)
{
    const std::string ceiling = "kpc/sky 0 0 0 1 1 0 5 400";
    // kpc/sky's average colour, and a colour's hue: its brightest channel at 1
    const qvec3d sky{60, 90, 191};
    const auto hue = [](const qvec3d &c) { return c / qv::max(c); };
    for (const bool classic : {false, true}) {
        // the open room lit with the sky colour given as three numbers (none: no colour), and the further arguments
        const auto lit = [&](const std::string &colour, const std::vector<std::string> &more) {
            std::vector<std::string> args = more;
            if (classic) {
                args.push_back("-classic");
            }
            if (!colour.empty()) {
                args.push_back("-sky_surface");
                for (size_t at = 0; at < colour.size();) {
                    const size_t space = std::min(colour.find(' ', at), colour.size());
                    args.push_back(colour.substr(at, space - at));
                    at = space + 1;
                }
            }
            return sky_room("colour.map", ceiling, {}, args);
        };
        const char *mode = classic ? "-classic" : "defaults";

        const auto plain = KingpinFaceLightmaps(lit({}, {}));
        for (const std::string grey : {"1 1 1", "0.5 0.5 0.5", "0 0 0"}) {
            EXPECT_EQ(plain, KingpinFaceLightmaps(lit(grey, {}))) << mode << ' ' << grey;
        }

        const std::vector<std::string> direct{"-bounce", "0"};
        const auto none = style0_luxels(lit({}, direct));
        const qvec3d level = mean_color(none, in_floor_middle);
        const auto red = style0_luxels(lit("1 0 0", direct));
        for (const luxel_t &l : red) {
            if (on_floor(l, -1, -1, 513, 513) || on_wall(l)) {
                EXPECT_EQ(l.color[1], 0) << mode << ' ' << l.pos;
                EXPECT_EQ(l.color[2], 0) << mode << ' ' << l.pos;
            }
        }
        EXPECT_NEAR(mean_color(red, in_floor_middle)[0], qv::max(level), qv::max(level) * 0.01) << mode;

        const qvec3d tint{1, 0.5, 0.25};
        const qvec3d base = classic ? qvec3d{1, 1, 1} : sky;
        const qvec3d expected = hue(base * tint) / hue(base);
        const auto tinted = style0_luxels(lit("1 0.5 0.25", direct));
        const qvec3d tinted_level = mean_color(tinted, in_floor_middle);
        for (int i = 0; i < 3; i++) {
            EXPECT_NEAR(tinted_level[i] / level[i], expected[i], expected[i] * 0.03) << mode << " channel " << i;
        }
        ASSERT_EQ(tinted.size(), none.size());
        for (size_t i = 0; i < tinted.size(); i++) {
            if (qv::max(none[i].color) < 196) {
                EXPECT_LT(qv::max(tinted[i].color), 196) << mode << ' ' << tinted[i].pos;
            }
        }
    }
}

// -classic: the open room under a whole sky ceiling of value 100, direct and with bounce, its floor middle, whole floor
// and -x wall band within 15% of the original's, and its floor middle at value 50; with bounce, the window map's floor
// under the window and along arm 1 within 15% of the original's where it is at least 10 bytes, at sky values 50, 100
// and 200, with its light and (value 200) without (observed from the original tools' output). The ceiling is cut into
// four pieces of 256 units
TEST_F(kingpinLight, skyPieces)
{
    const auto whole_floor = [](const luxel_t &l) { return l.normal == qvec3d{0, 0, 1} && l.pos[2] == 0; };
    for (const auto &[args, middle, floor, band, middle50] :
        {std::tuple{std::vector<std::string>{"-classic", "-bounce", "0"}, 32.4, 25.4, 18.8, 16.0},
            std::tuple{std::vector<std::string>{"-classic"}, 39.5, 33.8, 29.9, 19.5}}) {
        const auto luxels = style0_luxels(sky_room("pieces.map", lit_sky_ceiling, {}, args));
        EXPECT_EQ(surface_light_points(), 4);
        EXPECT_NEAR(floor_middle(luxels), middle, middle * 0.15) << args.size();
        EXPECT_NEAR(mean_red(luxels, whole_floor), floor, floor * 0.15) << args.size();
        EXPECT_NEAR(mean_red(luxels, on_wall_band), band, band * 0.15) << args.size();
        const auto luxels50 = style0_luxels(sky_room("pieces50.map", "kpc/sky 0 0 0 1 1 0 5 50", {}, args));
        EXPECT_NEAR(floor_middle(luxels50), middle50, middle50 * 0.15) << args.size();
    }

    // value, light, the floor under the window and along arm 1 (0: under 10 bytes)
    for (const auto &[value, light, under, arm1] :
        {std::tuple{"200", false, 12.1, 0.0}, std::tuple{"50", true, 11.0, 17.3}, std::tuple{"100", true, 14.1, 19.3},
            std::tuple{"200", true, 20.3, 23.5}}) {
        const std::string map =
            replaced_all(sky_window_map({}, light), lit_sky_ceiling, std::string("kpc/sky 0 0 0 1 1 0 5 ") + value);
        const auto luxels = style0_luxels(KingpinLightText("window.map", map, {"-classic"}).data);
        EXPECT_NEAR(window_floor(luxels), under, under * 0.15) << value << (light ? " light" : "");
        if (arm1 > 0) {
            EXPECT_NEAR(arm1_floor(luxels), arm1, arm1 * 0.15) << value << (light ? " light" : "");
        }
    }
}

// another game's lit sky faces keep one point each, upstream's, after a Kingpin map cut its sky into pieces
TEST_F(kingpinLight, skyPiecesOtherGame)
{
    sky_room("kingpin.map", lit_sky_ceiling, {});
    EXPECT_EQ(surface_light_points(), 4);
    const mbsp_t quake2 = quake2_sky_room();
    size_t lit_sky_faces = 0;
    for (const mface_t &face : quake2.dfaces) {
        lit_sky_faces += kingpin::lit_sky(Face_Texinfo(&quake2, &face));
    }
    EXPECT_GT(lit_sky_faces, 0);
    EXPECT_EQ(surface_light_points(), lit_sky_faces);
}

// at the defaults the lit sky lights at its value in kpc/sky's hue (60 90 191): blue at -classic's level, red and
// green in the texture's ratios
TEST_F(kingpinLight, skyPiecesDefaults)
{
    const std::string ceiling = "kpc/sky 0 0 0 1 1 0 5 400";
    const qvec3d defaults =
        mean_color(style0_luxels(sky_room("sky_defaults.map", ceiling, {}, {"-bounce", "0", "-dirt", "0", "-noextra"})),
            in_floor_middle);
    const qvec3d classic = mean_color(
        style0_luxels(sky_room("sky_classic.map", ceiling, {}, {"-classic", "-bounce", "0"})), in_floor_middle);
    EXPECT_NEAR(defaults[2], classic[2], classic[2] * 0.02);
    EXPECT_NEAR(defaults[0] / defaults[2], 60.0 / 191, 0.02 * 60 / 191);
    EXPECT_NEAR(defaults[1] / defaults[2], 90.0 / 191, 0.02 * 90 / 191);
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
    const auto a = KingpinFaceLightmaps(first), b = KingpinFaceLightmaps(second);
    ASSERT_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size(); i++) {
        EXPECT_EQ(a[i], b[i]) << "face " << i;
    }
}
