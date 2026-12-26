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

// ArghRad's light and worldspawn keys in kpc-light.

#include "kingpin_test.hh"

#include <common/bsputils.hh>
#include <common/entdata.h>
#include <common/gamedef_kingpin.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>

class kingpinLightKeys : public kingpin_test
{
};

// the room's light keys, as KingpinRoomMap writes them
static const std::string room_light = "\"light\" \"300\"\n";

static std::string kv(const std::string &key, const std::string &value)
{
    return "\"" + key + "\" \"" + value + "\"\n";
}

static std::string replaced(std::string text, const std::string &from, const std::string &to)
{
    const size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    return at == std::string::npos ? text : text.replace(at, from.size(), to);
}

// the room's map with the room light's keys replaced by light_keys, the worldspawn keys and the entities added;
// sky makes the middle of the ceiling a 128 x 128 SKY|LIGHT window
static std::string room(const std::string &light_keys, const std::string &world_keys = {},
    const std::string &entities = {}, bool sky = false)
{
    std::string map = KingpinRoomMap({}, entities);
    map = replaced(map, room_light, light_keys);
    map = replaced(map, "\"classname\" \"worldspawn\"\n", "\"classname\" \"worldspawn\"\n" + world_keys);
    if (sky) {
        const std::string floor = "kpc/floor 0 0 0 1 1 0 0 0";
        map = replaced(map, KingpinBox({-16, -16, 256}, {528, 528, 272}, floor),
            KingpinBox({-16, -16, 256}, {192, 528, 272}, floor) + KingpinBox({320, -16, 256}, {528, 528, 272}, floor) +
                KingpinBox({192, -16, 256}, {320, 192, 272}, floor) +
                KingpinBox({192, 320, 256}, {320, 528, 272}, floor) +
                KingpinBox({192, 192, 256}, {320, 320, 272}, "kpc/sky 0 0 0 1 1 0 5 100"));
    }
    return map;
}

// the map written as name.map, compiled and lit with light_args
static kingpin_compiled_t lit(
    const std::string &name, const std::string &map, const std::vector<std::string> &light_args = {})
{
    return KingpinLightText(name + ".map", map, light_args);
}

// the faces' lightmaps in face order (the lump's order follows the threads); two are equal when every byte is within
// 1 of the other's
struct luxels_t
{
    std::vector<uint8_t> data;
};

// bsp's lightmaps, each at its face's own size; without the lit sky faces' own when lit_sky is false
static luxels_t face_luxels(const mbsp_t &bsp, bool lit_sky = true)
{
    const std::vector<std::vector<uint8_t>> lightmaps = KingpinFaceLightmaps(bsp);
    constexpr int sky_light = Q2_SURF_SKY | Q2_SURF_LIGHT;
    luxels_t luxels;
    for (size_t i = 0; i < bsp.dfaces.size(); i++) {
        if (lit_sky || (Face_Texinfo(&bsp, &bsp.dfaces[i])->flags.native_q2 & sky_light) != sky_light) {
            luxels.data.insert(luxels.data.end(), lightmaps[i].begin(), lightmaps[i].end());
        }
    }
    return luxels;
}

// the lightmaps of the map written as name.map, compiled and lit
static luxels_t lightmap(const std::string &name, const std::string &map)
{
    return face_luxels(lit(name, map).data);
}

// the sum of every third byte from channel (0 red, 1 green, 2 blue), or of all bytes
static uint64_t total(const luxels_t &luxels, int channel = -1)
{
    uint64_t sum = 0;
    for (size_t i = 0; i < luxels.data.size(); i++) {
        if (channel < 0 || int(i % 3) == channel) {
            sum += luxels.data[i];
        }
    }
    return sum;
}

static bool operator==(const luxels_t &a, const luxels_t &b)
{
    return a.data.size() == b.data.size() && std::equal(a.data.begin(), a.data.end(), b.data.begin(),
                                                 [](uint8_t x, uint8_t y) { return std::abs(x - y) <= 1; });
}

static void PrintTo(const luxels_t &luxels, std::ostream *out)
{
    *out << luxels.data.size() << " bytes, total " << total(luxels);
}

TEST_F(kingpinLightKeys, fadeAndWaitExtendReach)
{
    const auto plain = lightmap("plain", room(room_light));
    const auto fade = lightmap("fade", room(room_light + kv("_fade", "0.5")));
    EXPECT_EQ(fade, lightmap("wait", room(room_light + kv("_wait", "0.5"))));
    EXPECT_EQ(fade, lightmap("bare_wait", room(room_light + kv("wait", "0.5"))));
    EXPECT_GT(total(fade), total(plain));
    EXPECT_LT(total(lightmap("fade2", room(room_light + kv("_fade", "2")))), total(plain));
}

TEST_F(kingpinLightKeys, miscasedKeysIgnoredWithOneWarning)
{
    const auto plain = lightmap("plain", room(room_light));
    EXPECT_EQ(plain, lightmap("fade", room(room_light + kv("_FADE", "0.5"))));
    EXPECT_EQ(1, KingpinLogCount("key \"_FADE\" on 1 lights ignored: keys are case-sensitive (\"_fade\")"));
    EXPECT_EQ(plain, lightmap("color", room(room_light + kv("_COLOR", "1 0 0"))));
    EXPECT_EQ(1, KingpinLogCount("key \"_COLOR\" on 1 lights ignored"));
    // one line for two lights
    const std::string second = "{\n\"classname\" \"light\"\n\"origin\" \"128 128 128\"\n\"_FADE\" \"2\"\n}\n";
    lightmap("two", room(room_light + kv("_FADE", "0.5"), {}, second));
    EXPECT_EQ(1, KingpinLogCount("key \"_FADE\" on 2 lights ignored"));
    EXPECT_EQ(plain, lightmap("world", room(room_light, kv("_AMBIENT", "30"))));
    EXPECT_EQ(1, KingpinLogCount("key \"_AMBIENT\" on worldspawn ignored"));
}

TEST_F(kingpinLightKeys, colorLightAndNegativeLight)
{
    const auto plain = lightmap("plain", room(room_light));
    const auto color = lightmap("color255", room(room_light + kv("_color", "255 128 64")));
    EXPECT_EQ(color, lightmap("color1", room(room_light + kv("_color", "1 0.5 0.25"))));
    EXPECT_GT(total(color, 0), total(color, 2));
    EXPECT_EQ(plain, lightmap("underscore", room(kv("_light", "300"))));
    const std::string dark = "{\n\"classname\" \"light\"\n\"origin\" \"256 256 128\"\n\"light\" \"-150\"\n}\n";
    EXPECT_LT(total(lightmap("negative", room(room_light, {}, dark))), total(plain));
}

// a light's _color is a hue: its brightest channel full, so every grey is no colour and a tint keeps the brightest
// channel's light (observed from the original tools' output)
TEST_F(kingpinLightKeys, lightColourLaw)
{
    const auto plain = lightmap("plain", room(room_light));
    for (const char *grey : {"0.1 0.1 0.1", "0.5 0.5 0.5", "1 1 1", "255 255 255"}) {
        EXPECT_EQ(plain.data, lightmap("grey", room(room_light + kv("_color", grey))).data) << grey;
    }
    const auto tint = lightmap("tint", room(room_light + kv("_color", "1 0.5 0.25")));
    EXPECT_EQ(tint.data, lightmap("dim_tint", room(room_light + kv("_color", "0.4 0.2 0.1"))).data);
    // the brightest channel as without a colour, the others in proportion (each byte within 1)
    luxels_t expected{plain.data};
    for (size_t i = 0; i < expected.data.size(); i++) {
        expected.data[i] = uint8_t(std::lround(plain.data[i] * std::array{1.0, 0.5, 0.25}[i % 3]));
    }
    EXPECT_EQ(tint, expected);
    EXPECT_NE(tint, plain);
    EXPECT_EQ(plain.data, lightmap("zero", room(room_light + kv("_color", "0 0 0"))).data);
    EXPECT_EQ(1, KingpinLogCount("light at [256 488 200]: \"_color\" \"0 0 0\" is out of range"));
}

// a 0-255 _color, written by kpc-bsp on the 0-1 scale, lights the map exactly as the 0-255 value does (one thread:
// the same sums in the same order), and kpc-light keeps the written value
TEST_F(kingpinLightKeys, colorScaleKeepsLighting)
{
    const fs::path path = KingpinTestDir() / "color.map";
    KingpinWriteText(path, room(room_light + kv("_color", "255 220 170")));
    const kingpin_compiled_t compiled = KingpinCompile(path);
    const fs::path copy = KingpinTestDir() / "color255.bsp";
    fs::copy_file(compiled.bsp, copy);
    kingpin::replace_entity_lump(
        copy, replaced(compiled.data.dentdata, "\"1 0.8627451 0.6666667\"", "\"255 220 170\""));

    const mbsp_t scaled = KingpinLightBsp(compiled.bsp, {"-threads", "1"}).data;
    const mbsp_t as_written = KingpinLightBsp(copy, {"-threads", "1"}).data;
    EXPECT_EQ(face_luxels(scaled).data, face_luxels(as_written).data);
    EXPECT_NE(EntData_Find(EntData_Parse(scaled), "_color", "1 0.8627451 0.6666667"), nullptr);
}

TEST_F(kingpinLightKeys, falloffFormulas)
{
    const auto plain = total(lightmap("plain", room(room_light)));
    const auto inverse = total(lightmap("inverse", room(room_light + kv("_falloff", "1"))));
    const auto square = total(lightmap("square", room(room_light + kv("_falloff", "2"))));
    EXPECT_LT(inverse, plain);
    EXPECT_LT(square, inverse);
    EXPECT_EQ(plain, total(lightmap("linear", room(room_light + kv("_falloff", "0")))));
}

TEST_F(kingpinLightKeys, angleScale)
{
    // 1 is the full cosine, the default; above 1 is taken as 1
    const auto plain = lightmap("plain", room(room_light));
    const auto angwait = lightmap("angwait", room(room_light + kv("_angwait", "0")));
    const auto half = lightmap("half", room(room_light + kv("_angwait", "0.5")));
    EXPECT_GT(total(angwait), total(half));
    EXPECT_GT(total(half), total(plain));
    EXPECT_EQ(angwait, lightmap("angfade", room(room_light + kv("_angfade", "0"))));
    EXPECT_EQ(plain, lightmap("one", room(room_light + kv("_angwait", "1"))));
    EXPECT_EQ(plain, lightmap("two", room(room_light + kv("_angwait", "2"))));
}

TEST_F(kingpinLightKeys, spotlightDirections)
{
    const std::string cone = kv("_cone", "20");
    const auto plain = lightmap("plain", room(room_light));
    const auto angle = lightmap("spotangle", room(room_light + cone + kv("_spotangle", "0 -90")));
    EXPECT_NE(angle, plain);
    EXPECT_LT(total(angle), total(plain));
    EXPECT_EQ(angle, lightmap("spotvector", room(room_light + cone + kv("_spotvector", "0 0 -1"))));
    EXPECT_EQ(angle, lightmap("spotpoint", room(room_light + cone + kv("_spotpoint", "256 488 0"))));
    EXPECT_EQ(angle, lightmap("mangle", room(room_light + cone + kv("_mangle", "0 -90 0"))));
    // angle is not a cone size
    EXPECT_EQ(angle, lightmap("angle", room(room_light + cone + kv("_spotangle", "0 -90") + kv("angle", "120"))));
}

TEST_F(kingpinLightKeys, quakeKeysIgnoredOnLights)
{
    const auto plain = lightmap("plain", room(room_light));
    EXPECT_EQ(plain, lightmap("delay", room(room_light + kv("delay", "2"))));
    EXPECT_EQ(plain, lightmap("falloff", room(room_light + kv("falloff", "100"))));
}

TEST_F(kingpinLightKeys, outOfRangeKeptAtDefault)
{
    const auto plain = lightmap("plain", room(room_light));
    for (const auto &[key, value] : std::vector<std::pair<std::string, std::string>>{{"_falloff", "5"},
             {"_angfade", "3"}, {"_fade", "-1"}, {"_spotvector", "0 0 0"}}) {
        EXPECT_EQ(plain, lightmap("bad", room(room_light + kv(key, value)))) << key;
        EXPECT_EQ(1, KingpinLogCount("light at [256 488 200]: \"" + key + "\" \"" + value + "\" is out of range"))
            << key;
    }
    const std::string spot = room_light + kv("_spotangle", "0 -90");
    EXPECT_EQ(lightmap("spot", room(spot)), lightmap("cone", room(spot + kv("_cone", "200"))));
}

TEST_F(kingpinLightKeys, notSupportedNotedOnce)
{
    const auto plain = lightmap("plain", room(room_light));
    EXPECT_EQ(plain, lightmap("focus", room(room_light + kv("_focus", "2") + kv("_distance", "150"), kv("_sun_diffuse", "50"))));
    EXPECT_EQ(1, KingpinLogCount("key \"_focus\" on 1 lights is not supported yet"));
    EXPECT_EQ(1, KingpinLogCount("key \"_distance\" on 1 lights is not supported yet"));
    EXPECT_EQ(1, KingpinLogCount("key \"_sun_diffuse\" on worldspawn is not supported yet"));
}

TEST_F(kingpinLightKeys, worldspawnAmbientAdds)
{
    const auto plain = lightmap("plain", room(room_light));
    const auto light = lightmap("light", room(room_light, kv("light", "30")));
    EXPECT_EQ(light, lightmap("ambient", room(room_light, kv("_ambient", "30"))));
    // added to every luxel whose colour stays below the clamp (which scales all three channels), not a floor
    ASSERT_EQ(light.data.size(), plain.data.size());
    size_t raised = 0;
    size_t luxels = 0;
    for (size_t i = 0; i + 3 <= plain.data.size(); i += 3) {
        if (*std::max_element(light.data.begin() + i, light.data.begin() + i + 3) >= 195) {
            continue;
        }
        for (size_t k = i; k < i + 3; k++) {
            EXPECT_GE(light.data[k], plain.data[k]);
            if (plain.data[k] > 0) {
                luxels++;
                raised += light.data[k] >= plain.data[k] + 29;
            }
        }
    }
    // (a luxel the clamp scaled may sit just under it)
    EXPECT_GE(raised, luxels * 995 / 1000);
    // red only (the clamp keeps the hue, so green and blue may lose a little where red is clamped)
    const auto red = lightmap("red", room(room_light, kv("_ambient", "30 0 0")));
    EXPECT_GT(total(red, 0), total(plain, 0) + 30 * luxels / 3 * 9 / 10);
    EXPECT_NEAR(double(total(red, 1)), double(total(plain, 1)), total(plain, 1) * 0.02);
    EXPECT_NEAR(double(total(red, 2)), double(total(plain, 2)), total(plain, 2) * 0.02);
}

TEST_F(kingpinLightKeys, ambientIgnoredBesideLight)
{
    const auto light = lightmap("light", room(room_light, kv("light", "30")));
    EXPECT_EQ(light, lightmap("ambient", room(room_light, kv("light", "30") + kv("_ambient", "60"))));
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_ambient\" ignored beside \"light\""));
}

// worldspawn _minlight adds, as light does; beside light it is ignored with a warning
TEST_F(kingpinLightKeys, worldspawnMinlightAdds)
{
    const auto plain = lightmap("plain", room(room_light));
    EXPECT_EQ(lightmap("light", room(room_light, kv("light", "50"))),
        lightmap("minlight", room(room_light, kv("_minlight", "50"))));
    EXPECT_EQ(lightmap("light30", room(room_light, kv("light", "30"))),
        lightmap("both", room(room_light, kv("light", "30") + kv("_minlight", "50"))));
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_minlight\" ignored beside \"light\""));
    EXPECT_EQ(plain, lightmap("bad", room(room_light, kv("_minlight", "abc"))));
    EXPECT_EQ(1, KingpinLogCount("worldspawn key \"_minlight\" has an invalid value \"abc\""));
}

// a brush model's _minlight is a floor of 128 luxel bytes a unit
TEST_F(kingpinLightKeys, brushModelMinlightFloor)
{
    const std::string wall = "{\n\"classname\" \"func_wall\"\n\"_minlight\" \"0.2\"\n" +
                             KingpinBox({16, 16, 0}, {48, 48, 32}, "kpc/wall 0 0 0 1 1 0 0 0") + "}\n";
    const mbsp_t bsp = lit("func_wall", room(room_light, {}, wall)).data;
    ASSERT_GE(bsp.dmodels.size(), 2u);
    const auto &model = bsp.dmodels[1];
    int darkest = 255;
    for (uint32_t i = model.firstface; i < model.firstface + model.numfaces && i < bsp.dfaces.size(); i++) {
        const mface_t &face = bsp.dfaces[i];
        const size_t bytes = 3 * faceextents_t(face, bsp, LMSCALE_DEFAULT).numsamples();
        ASSERT_LE(size_t(face.lightofs) + bytes, bsp.dlightdata.size());
        for (size_t b = 0; b < bytes; b++) {
            darkest = std::min<int>(darkest, bsp.dlightdata[face.lightofs + b]);
        }
    }
    EXPECT_GE(darkest, 25);
    EXPECT_LE(darkest, 26);
}

TEST_F(kingpinLightKeys, sunKeys)
{
    const std::string sun = kv("_sun_light", "150") + kv("_sun_color", "1 1 0.5");
    const auto plain = lightmap("plain", room(room_light, {}, {}, true));
    const auto angle = lightmap("angle", room(room_light, sun + kv("_sun_angle", "0 -90"), {}, true));
    EXPECT_GT(total(angle), total(plain));
    // the sun adds more red than blue
    EXPECT_GT(int64_t(total(angle, 0)) - int64_t(total(plain, 0)), int64_t(total(angle, 2)) - int64_t(total(plain, 2)));
    EXPECT_EQ(angle, lightmap("vector", room(room_light, sun + kv("_sun_vector", "0 0 -1"), {}, true)));
    EXPECT_GT(total(lightmap("ambient", room(room_light, sun + kv("_sun_angle", "0 -90") + kv("_sun_ambient", "20"), {}, true))), total(angle));
    // the second sun: ArghRad's names and upstream's
    const std::string sun2 = kv("_sun2_light", "150") + kv("_sun2_color", "1 1 0.5") + kv("_sun2_angle", "0 -90");
    const auto second = lightmap("sun2", room(room_light, sun2, {}, true));
    EXPECT_EQ(angle, second);
    // upstream's names cast the same sun but are not sun keys: alone they leave the sky's own light on
    const std::string upstream = kv("sun2", "150") + kv("_sun2_color", "1 1 0.5") + kv("sun2_mangle", "0 -90 0");
    EXPECT_EQ(second, lightmap("upstream", room(room_light, upstream + kv("_sun_light", "0"), {}, true)));
    EXPECT_GT(total(lightmap("upstream_alone", room(room_light, upstream, {}, true))), total(second));
    EXPECT_EQ(second, lightmap("vector2", room(room_light,
        kv("_sun2_light", "150") + kv("_sun2_color", "1 1 0.5") + kv("_sun2_vector", "0 0 -1"), {}, true)));
    // _sun2 is a target, not a brightness: the second sun straight down at the default strength, 200
    EXPECT_EQ(lightmap("default", room(room_light, kv("_sun_light", "200") + kv("_sun_angle", "0 -90"), {}, true)),
        lightmap("target", room(room_light, kv("_sun2", "150") + kv("sun2_mangle", "0 -60 0"), {}, true)));
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_sun2\" \"150\": no light aims it at an entity of that name; the sun "
                                 "shines straight down; ignored beside it: \"sun2_mangle\""));
    EXPECT_EQ(0, KingpinLogCount("key \"_sun2\" on worldspawn is not supported yet"));
    // no sun with a strength and neither a target nor a direction key; the sky's own light goes all the same
    const auto dark = lightmap("dark", room(room_light, kv("_sun_angle", "0 90"), {}, true));
    EXPECT_LT(total(dark), total(plain));
    EXPECT_EQ(dark, lightmap("nodirection", room(room_light, sun, {}, true)));
    EXPECT_EQ(dark, lightmap("nodirection2", room(room_light, kv("_sun2_light", "150"), {}, true)));
}

// the strength of a sun without its strength key, or with 0 there
static const std::string default_sun_light = "200";

// worldspawn keys that leave only direct light
static const std::string direct_only = kv("_bounce", "0") + kv("_dirt", "0");

// the lightmaps of the room with the sky window, the worldspawn keys, an info_null "sunpt" off the window's axis for a
// target key to name, and the entities. A target sun and a direction key that give the same direction and strength
// reach the same code, so the sun tests compare such runs byte for byte (.data), not within 1
static luxels_t sun_room(const std::string &name, const std::string &world_keys,
    const std::vector<std::string> &light_args = {}, const std::string &entities = {})
{
    const std::string sunpt = "{\n\"classname\" \"info_null\"\n\"targetname\" \"sunpt\"\n\"origin\" \"400 96 64\"\n}\n";
    return face_luxels(lit(name, room(room_light, world_keys, sunpt + entities, true), light_args).data);
}

// an entity of classname at origin whose target is name (a light of strength 1)
static std::string aiming(const std::string &name, const std::string &origin, const std::string &classname = "light")
{
    return "{\n" + kv("classname", classname) + kv("origin", origin) + kv("target", name) +
           (classname == "light" ? kv("light", "1") : "") + "}\n";
}

// the sun room under a sun that reaches nothing (shining upward): the sky's own light is off
static luxels_t dark_room(const std::string &name)
{
    return sun_room(name, kv("_sun_angle", "0 90"));
}

// lights aimed at sunpt (400 96 64): yaw 0 pitch -45, yaw 270 pitch -45, yaw 90 pitch -63.43495
static const std::string yaw0 = aiming("sunpt", "336 96 128");
static const std::string yaw270 = aiming("sunpt", "400 160 128");
static const std::string yaw90 = aiming("sunpt", "400 64 128");

// a target key names an entity by its targetname; the sun shines from the last light whose target is that name
// toward that entity, at the sun's own strength, whatever direction keys are beside it (observed from the original
// tools' output). Its direction comes from two origins, so an aimed sun equals its direction key within 1
TEST_F(kingpinLightKeys, sunTargetAimed)
{
    const std::string light = kv("_sun_light", "150");
    const auto angle0 = sun_room("angle0", light + kv("_sun_angle", "0 -45"), {}, yaw0);
    EXPECT_NE(angle0, sun_room("down", light + kv("_sun_angle", "0 -90"), {}, yaw0));
    const auto sun = sun_room("sun", light + kv("_sun", "sunpt"), {}, yaw0);
    EXPECT_EQ(angle0, sun);
    EXPECT_EQ(sun.data, sun_room("sun_target", light + kv("_sun_target", "sunpt"), {}, yaw0).data);
    EXPECT_EQ(sun_room("angle270", light + kv("_sun_angle", "270 -45"), {}, yaw270),
        sun_room("target270", light + kv("_sun_target", "sunpt"), {}, yaw270));
    EXPECT_EQ(sun_room("angle90", light + kv("_sun_angle", "90 -63.43495"), {}, yaw90),
        sun_room("sun2_target90", kv("_sun2_light", "150") + kv("_sun2_target", "sunpt"), {}, yaw90));
    EXPECT_EQ(sun_room("classic_angle0", light + kv("_sun_angle", "0 -45"), {"-classic"}, yaw0),
        sun_room("classic_sun", light + kv("_sun", "sunpt"), {"-classic"}, yaw0));

    // the default strength; a direction key beside the target changes nothing
    const auto aimed = sun_room("aimed", kv("_sun_target", "sunpt"), {}, yaw0);
    EXPECT_EQ(aimed, sun_room("angle0_200", kv("_sun_light", default_sun_light) + kv("_sun_angle", "0 -45"), {}, yaw0));
    EXPECT_EQ(aimed.data, sun_room("beside", kv("_sun_target", "sunpt") + kv("_sun_angle", "90 -20"), {}, yaw0).data);

    // two lights aim at the name: the later in entity order
    EXPECT_EQ(sun_room("later90", light + kv("_sun_target", "sunpt"), {}, yaw0 + yaw90),
        sun_room("angle90_both", light + kv("_sun_angle", "90 -63.43495"), {}, yaw0 + yaw90));
    EXPECT_EQ(sun_room("later0", light + kv("_sun_target", "sunpt"), {}, yaw90 + yaw0),
        sun_room("angle0_both", light + kv("_sun_angle", "0 -45"), {}, yaw90 + yaw0));

    EXPECT_EQ(2, KingpinLogCount("worldspawn \"_sun\" \"sunpt\": the sun shines from the light that targets it, yaw "
                                 "0.0 pitch -45.0"));
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_sun_target\" \"sunpt\": the sun shines from the light that targets "
                                 "it, yaw 270.0 pitch -45.0"));
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_sun2_target\" \"sunpt\": the sun shines from the light that targets "
                                 "it, yaw 90.0 pitch -63.4"));
    EXPECT_EQ(1, KingpinLogCount("yaw 0.0 pitch -45.0; ignored beside it: \"_sun_angle\""));
    EXPECT_EQ(0, KingpinLogCount("straight down"));
}

// a target that nothing aims casts the sun straight down: it names no entity, no light targets it, what targets it is
// not a light, or the light stands where the entity does; the direction keys beside it are ignored, with one note per
// run
TEST_F(kingpinLightKeys, sunTargetStraightDown)
{
    const std::string light = kv("_sun_light", "150");
    const auto down = sun_room("down", light + kv("_sun_angle", "0 -90"));
    EXPECT_GT(total(down), total(dark_room("dark")));
    const auto aimed = sun_room("aimed", light + kv("_sun_angle", "0 -60"));
    EXPECT_NE(aimed.data, down.data);
    EXPECT_EQ(down.data, sun_room("sun", light + kv("_sun", "sunpt")).data);
    EXPECT_EQ(down.data, sun_room("sun_target", light + kv("_sun_target", "sunpt")).data);
    EXPECT_EQ(down.data, sun_room("nothing", light + kv("_sun", "nothing")).data);
    EXPECT_EQ(down.data, sun_room("angle", light + kv("_sun", "sunpt") + kv("_sun_angle", "0 -60")).data);
    EXPECT_EQ(
        down.data, sun_room("vector", light + kv("_sun_target", "sunpt") + kv("_sun_vector", "0.5 0 -0.866")).data);
    EXPECT_EQ(down.data, sun_room("both", light + kv("_sun", "sunpt") + kv("_sun_target", "sunpt")).data);
    EXPECT_EQ(sun_room("classic_down", light + kv("_sun_angle", "0 -90"), {"-classic"}).data,
        sun_room("classic", light + kv("_sun", "sunpt"), {"-classic"}).data);
    EXPECT_EQ(down.data,
        sun_room("not_light", light + kv("_sun", "sunpt"), {}, aiming("sunpt", "336 96 128", "info_null")).data);
    const std::string unnamed = aiming("nothing", "336 96 128");
    EXPECT_EQ(sun_room("down_unnamed", light + kv("_sun_angle", "0 -90"), {}, unnamed).data,
        sun_room("unnamed", light + kv("_sun", "nothing"), {}, unnamed).data);
    const std::string same = aiming("sunpt", "400 96 64");
    EXPECT_EQ(sun_room("down_same", light + kv("_sun_angle", "0 -90"), {}, same).data,
        sun_room("same", light + kv("_sun", "sunpt"), {}, same).data);
    EXPECT_EQ(10, KingpinLogCount("no light aims it at an entity of that name; the sun shines straight down"));
    EXPECT_EQ(6, KingpinLogCount("worldspawn \"_sun\" \"sunpt\": no light aims it"));
    EXPECT_EQ(2, KingpinLogCount("worldspawn \"_sun\" \"nothing\": no light aims it"));
    EXPECT_EQ(2, KingpinLogCount("worldspawn \"_sun_target\" \"sunpt\": no light aims it"));
    EXPECT_EQ(1, KingpinLogCount("straight down; ignored beside it: \"_sun_angle\""));
    EXPECT_EQ(1, KingpinLogCount("straight down; ignored beside it: \"_sun_vector\""));
    EXPECT_EQ(0, KingpinLogCount("on worldspawn is not supported yet"));
}

// a sun with a target or a direction key and no strength, or 0 there, has the default strength; a strength from the
// command line is taken as given
TEST_F(kingpinLightKeys, sunDefaultStrength)
{
    const auto dark = dark_room("dark");
    const auto target = sun_room("target", kv("_sun", "sunpt"));
    EXPECT_GT(total(target), total(dark));
    EXPECT_EQ(target.data, sun_room("down", kv("_sun_light", default_sun_light) + kv("_sun_angle", "0 -90")).data);
    EXPECT_EQ(target.data, sun_room("zero", kv("_sun", "sunpt") + kv("_sun_light", "0")).data);
    const auto aimed = sun_room("aimed", kv("_sun_angle", "0 -60"));
    EXPECT_EQ(
        aimed.data, sun_room("aimed_light", kv("_sun_angle", "0 -60") + kv("_sun_light", default_sun_light)).data);
    EXPECT_EQ(aimed.data, sun_room("aimed_zero", kv("_sun_angle", "0 -60") + kv("_sun_light", "0")).data);
    EXPECT_EQ(dark.data, sun_room("light_only", kv("_sun_light", "150")).data);
    EXPECT_EQ(sun_room("down50", kv("_sun_light", "50") + kv("_sun_angle", "0 -90")).data,
        sun_room("command50", kv("_sun", "sunpt"), {"-sunlight", "50"}).data);
    EXPECT_EQ(dark.data, sun_room("command0", kv("_sun", "sunpt"), {"-sunlight", "0"}).data);
}

// _sun2 or _sun2_target casts a second sun straight down, whatever it names; it follows the first sun's rule
TEST_F(kingpinLightKeys, sun2Target)
{
    const auto dark = dark_room("dark");
    const auto second = sun_room("second", kv("_sun2", "sunpt"));
    EXPECT_EQ(sun_room("first", kv("_sun", "sunpt")).data, second.data);
    EXPECT_EQ(second.data, sun_room("second_target", kv("_sun2_target", "sunpt")).data);
    EXPECT_EQ(second.data, sun_room("zero", kv("_sun2", "sunpt") + kv("_sun2_light", "0")).data);
    EXPECT_EQ(second.data, sun_room("angle", kv("_sun2", "sunpt") + kv("_sun2_angle", "0 -60")).data);
    EXPECT_EQ(1, KingpinLogCount("ignored beside it: \"_sun2_angle\""));
    EXPECT_EQ(second.data, sun_room("number", kv("_sun2", "150")).data);
    // the first sun has no direction
    EXPECT_EQ(second.data, sun_room("first_light", kv("_sun_light", "150") + kv("_sun2", "sunpt")).data);
    EXPECT_EQ(sun_room("down50", kv("_sun_light", "50") + kv("_sun_angle", "0 -90")).data,
        sun_room("light50", kv("_sun2", "sunpt") + kv("_sun2_light", "50")).data);
    // upstream's sun2 is a strength beside either target key
    const auto light100 = sun_room("light100", kv("_sun2", "sunpt") + kv("_sun2_light", "100"));
    EXPECT_EQ(light100.data, sun_room("sun2_100", kv("_sun2", "sunpt") + kv("sun2", "100")).data);
    EXPECT_EQ(light100.data, sun_room("target_sun2_100", kv("_sun2_target", "sunpt") + kv("sun2", "100")).data);
    // without a target, along its direction key
    EXPECT_EQ(sun_room("aimed", kv("_sun_angle", "0 -60")).data, sun_room("aimed2", kv("_sun2_angle", "0 -60")).data);
    EXPECT_EQ(sun_room("aimed150", kv("_sun_angle", "0 -60") + kv("_sun_light", "150")).data,
        sun_room("aimed2_150", kv("_sun2_angle", "0 -60") + kv("_sun2_light", "150")).data);
    // red only (the clamp keeps the hue, so green and blue may lose a little where red is clamped)
    const auto red = sun_room("red", kv("_sun2", "sunpt") + kv("_sun2_color", "1 0 0"));
    EXPECT_GT(total(red, 0), total(dark, 0) + (total(second, 0) - total(dark, 0)) / 2);
    EXPECT_NEAR(double(total(red, 1)), double(total(dark, 1)), total(dark, 1) * 0.02);
    EXPECT_NEAR(double(total(red, 2)), double(total(dark, 2)), total(dark, 2) * 0.02);
}

// _sun_color and _sun2_color are scaled to unit length: every grey, white included, gives 0.577 of no colour, and a
// tint its channels in those ratios (observed from the original tools' output); a colour from the command line is
// taken as given. Direct light from a sun straight down on the floor below the window, in the room with its light at
// 1; each byte within 1 of the room's own light plus the white sun's light times the law's factor for its channel
TEST_F(kingpinLightKeys, sunColourLaw)
{
    const auto sun = [](const std::string &name, const std::string &keys, const std::vector<std::string> &args = {}) {
        return face_luxels(lit(name, room(kv("light", "1"), direct_only + keys, {}, true), args).data);
    };
    const luxels_t dark = sun("dark", kv("_sun_angle", "0 90"));
    const auto scaled = [&](const luxels_t &white, const qvec3d &factor) {
        luxels_t expected{white.data};
        for (size_t i = 0; i < expected.data.size() && i < dark.data.size(); i++) {
            expected.data[i] = uint8_t(std::lround(dark.data[i] + (int(white.data[i]) - dark.data[i]) * factor[i % 3]));
        }
        return expected;
    };
    for (const auto &[strength, direction, colour] : std::vector<std::array<std::string, 3>>{
             {"_sun_light", "_sun_angle", "_sun_color"}, {"_sun2_light", "_sun2_angle", "_sun2_color"}}) {
        const std::string down = kv(strength, "100") + kv(direction, "0 -90");
        const luxels_t white = sun("white", down);
        const luxels_t grey = sun("grey", down + kv(colour, "1 1 1"));
        EXPECT_NE(grey, white);
        EXPECT_EQ(grey, scaled(white, qvec3d(1, 1, 1) / std::sqrt(3.0))) << colour;
        for (const char *value : {"0.1 0.1 0.1", "0.5 0.5 0.5", "64 64 64", "255 255 255"}) {
            EXPECT_EQ(grey, sun("grey_other", down + kv(colour, value))) << colour << ' ' << value;
        }
        const luxels_t tint = sun("tint", down + kv(colour, "1 0.5 0.25"));
        EXPECT_EQ(tint, scaled(white, qv::normalize(qvec3d(1, 0.5, 0.25)))) << colour;
        EXPECT_EQ(white.data, sun("zero", down + kv(colour, "0 0 0")).data) << colour;
        EXPECT_EQ(1, KingpinLogCount("worldspawn key \"" + colour + "\" has an invalid value \"0 0 0\"")) << colour;
    }
    EXPECT_EQ(sun("white_first", kv("_sun_light", "100") + kv("_sun_angle", "0 -90")).data,
        sun("command", kv("_sun_light", "100") + kv("_sun_angle", "0 -90"), {"-sunlight_color", "1", "1", "1"}).data);

    // the law is _sun_color's and _sun2_color's: upstream's spelling is linear, and gives way to the key beside it
    const std::string down = kv("_sun_light", "100") + kv("_sun_angle", "0 -90");
    const luxels_t white = sun("white_upstream", down);
    const std::string quarter = "0.25 0.25 0.25";
    EXPECT_EQ(sun("upstream", down + kv("_sunlight_color", quarter)), scaled(white, qvec3d(0.25, 0.25, 0.25)));
    const luxels_t law = sun("law", down + kv("_sun_color", quarter));
    EXPECT_EQ(law, scaled(white, qvec3d(1, 1, 1) / std::sqrt(3.0)));
    EXPECT_EQ(law.data, sun("both", down + kv("_sunlight_color", quarter) + kv("_sun_color", quarter)).data);
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_sunlight_color\" ignored beside \"_sun_color\""));
}

// the sky window map with every side of its sky at another value, or SKY without LIGHT (value "")
static std::string sky_value_map(std::string map, const std::string &value)
{
    const std::string from = "kpc/sky 0 0 0 1 1 0 5 100";
    const std::string to = value.empty() ? "kpc/sky 0 0 0 1 1 0 4 0" : "kpc/sky 0 0 0 1 1 0 5 " + value;
    EXPECT_NE(map.find(from), std::string::npos);
    for (size_t at = map.find(from); at != std::string::npos; at = map.find(from, at + to.size())) {
        map.replace(at, from.size(), to);
    }
    return map;
}

// each face's lightmap of the map written as name.map, compiled and lit with light_args
static std::vector<std::vector<uint8_t>> faces(
    const std::string &name, const std::string &map, const std::vector<std::string> &light_args = {})
{
    return KingpinFaceLightmaps(lit(name, map, light_args).data);
}

// the room with its whole ceiling a lit sky of value 100, without its light, with the worldspawn keys
static std::string open_room(const std::string &world_keys)
{
    const std::string map = replaced(room(room_light, world_keys),
        KingpinBox({-16, -16, 256}, {528, 528, 272}, "kpc/floor 0 0 0 1 1 0 0 0"),
        KingpinBox({-16, -16, 256}, {528, 528, 272}, "kpc/sky 0 0 0 1 1 0 5 100"));
    return replaced(map, "\"classname\" \"light\"", "\"classname\" \"info_null\"");
}

// the lit sky faces' own light follows the sun keys, _sun_ambient and _sun_surface (observed from the original tools'
// output): without _sun_surface, off beside a sun key (_sun_light alone among them) or _sun_ambient; one number, that
// value in place of the face's beside a sun key, else off; three numbers, on beside anything, at the face's value in
// their hue when none is above 1, else at the largest
TEST_F(kingpinLightKeys, sunSurfaceTable)
{
    const std::string sky = room(room_light, {}, {}, true);
    const auto plain = lightmap("plain", sky);
    const std::string light = kv("_sun_light", "150");
    // a sun that reaches nothing (shining upward)
    const std::string up = kv("_sun_angle", "0 90");

    // off: equal to the window as SKY without LIGHT, under the same keys, in direct light (a sky face without LIGHT
    // reflects the room's light back; a face with LIGHT and a value never does, black or not)
    const std::vector<std::string> direct{"-bounce", "0"};
    for (const std::string &keys : {light, up, kv("_sun_surface", "50"), light + kv("_sun_surface", "0")}) {
        const std::string map = room(room_light, keys, {}, true);
        EXPECT_EQ(faces("unlit", sky_value_map(map, ""), direct), faces("off", map, direct)) << keys;
    }
    const std::string level = kv("_sun_ambient", "20");
    EXPECT_EQ(faces("level", room(room_light, level, {}, true)),
        faces("level50", room(room_light, level + kv("_sun_surface", "50"), {}, true)));

    // one number beside a sun key: that value in place of the face's; _sky_surface the same
    const mbsp_t at50_bsp = lit("at50", room(room_light, light + kv("_sun_surface", "50"), {}, true)).data;
    const auto at50 = face_luxels(at50_bsp);
    // a line each time the sky's light is turned off or given another value, only in a map with a lit sky face (the
    // off rows' maps whose window is SKY without LIGHT have none)
    const std::string off = ": the lit sky faces give no light of their own; _sun_surface red green blue lights them";
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_sun_light\"" + off));
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_sun_angle\"" + off));
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_sun_surface\" \"0\"" + off));
    EXPECT_EQ(2, KingpinLogCount("worldspawn \"_sun_surface\" \"50\" without a sun key" + off));
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_sun_ambient\"" + off));
    EXPECT_EQ(1, KingpinLogCount("worldspawn \"_sun_surface\" \"50\": the lit sky faces light at 50 in place of their "
                                 "own value, beside \"_sun_light\""));
    EXPECT_NE(at50, plain);
    // the lit sky face's own lightmap, never drawn, keeps the floor of its face's value at the defaults: left out
    EXPECT_EQ(face_luxels(at50_bsp, false), face_luxels(lit("value50", sky_value_map(sky, "50")).data, false));
    EXPECT_EQ(at50.data, lightmap("sky50", room(room_light, light + kv("_sky_surface", "50"), {}, true)).data);

    // three numbers, on beside a sun key: grey and zero at the face's value in white; above 1, each its channel's
    // value (any grey is that value)
    for (const char *grey : {"1 1 1", "0.5 0.5 0.5", "0 0 0"}) {
        EXPECT_EQ(plain, lightmap("grey", room(room_light, light + kv("_sun_surface", grey), {}, true))) << grey;
    }
    const std::vector<std::string> classic{"-classic"};
    const auto value64 = face_luxels(lit("value64", sky_value_map(sky, "64"), classic).data);
    EXPECT_EQ(
        value64, face_luxels(lit("grey64", room(room_light, kv("_sun_surface", "64 64 64"), {}, true), classic).data));
    EXPECT_EQ(value64,
        face_luxels(lit("grey64_up", room(room_light, up + kv("_sun_surface", "64 64 64"), {}, true), classic).data));
    EXPECT_EQ(2, KingpinLogCount("worldspawn \"_sun_surface\" \"64 64 64\": the lit sky faces light at 64 in place of "
                                 "their own value"));
}

// _sun_surface in another form (not one or three numbers from 0 to 1,000,000) is noted, once per run, and ignored
TEST_F(kingpinLightKeys, sunSurfaceBounds)
{
    const auto plain = lightmap("plain", room(room_light, {}, {}, true));
    for (const char *value : {"1 1", "200 1 0.5 0.5", "-1 0 0", "2000000 0 0", "x"}) {
        EXPECT_EQ(plain.data, lightmap("bad", room(room_light, kv("_sun_surface", value), {}, true)).data) << value;
        EXPECT_EQ(1, KingpinLogCount("key \"_sun_surface\" \"" + std::string(value) +
                                     "\" on worldspawn is not supported yet in that form; ignored"))
            << value;
    }
    EXPECT_EQ(lightmap("light", room(room_light, kv("_sun_light", "150"), {}, true)).data,
        lightmap("light_bad", room(room_light, kv("_sun_light", "150") + kv("_sun_surface", "1 1"), {}, true)).data);

    // a sun's strength key whose magnitude is above 1,000,000 is refused with the warning: the strength without it
    for (const char *key : {"_sun2", "_sun3", "_sun4"}) {
        const std::string strength = key + std::string("_light");
        EXPECT_EQ(sun_room("strength", kv(key, "sunpt")).data,
            sun_room("too_strong", kv(key, "sunpt") + kv(strength, "-2000000")).data)
            << key;
        EXPECT_EQ(1, KingpinLogCount("worldspawn key \"" + strength + "\" has an invalid value \"-2000000\""));
    }
}

// beside _sun_ambient the sky's own light follows _sun_surface and the level adds (observed from the original tools'
// output): in the open room at -bounce 0, each luxel within 1 of the sum of the two runs that each have one of them
TEST_F(kingpinLightKeys, sunSurfaceWithLevel)
{
    const std::vector<std::string> direct{"-bounce", "0"};
    const auto sum_of = [](const luxels_t &a, const luxels_t &b, const luxels_t &minus) {
        luxels_t sum{a.data};
        for (size_t i = 0; i < sum.data.size() && i < b.data.size() && i < minus.data.size(); i++) {
            sum.data[i] = uint8_t(std::clamp(int(a.data[i]) + b.data[i] - minus.data[i], 0, 255));
        }
        return sum;
    };
    const auto room_lit = [&](const std::string &name, const std::string &keys) {
        return face_luxels(lit(name, open_room(keys), direct).data);
    };
    const std::string level = kv("_sun_ambient", "20");
    const luxels_t none = room_lit("none", kv("_sun_surface", "0"));

    // three numbers and no sun key: the sky in their hue, and the level
    const std::string hue = kv("_sun_surface", "1 0.5 0.25");
    EXPECT_EQ(room_lit("level_hue", level + hue), sum_of(room_lit("level", level), room_lit("hue", hue), none));

    // a sun, the level and one number at the sky's value: the sun and that sky, and the level (a sun of 100 keeps the
    // sums clear of the luxels' ceiling, which a supersampled luxel reaches in part before it is averaged)
    const std::string sun = kv("_sun_angle", "0 -60") + kv("_sun_light", "100");
    const std::string at100 = kv("_sun_surface", "100");
    EXPECT_EQ(room_lit("sun_level_100", sun + level + at100),
        sum_of(room_lit("sun_100", sun + at100), room_lit("sun_level", sun + level), room_lit("sun", sun)));
}

// _sun3 and _sun4 (or their _target forms; a key and its _target form are one sun) each cast a sun of their own,
// white, aimed as _sun is, at _sun3_light / _sun4_light or 200 (observed from the original tools' output)
TEST_F(kingpinLightKeys, furtherSuns)
{
    // made as upstream makes its own suns: each face's lightmap equal exactly
    for (const std::vector<std::string> &args : {std::vector<std::string>{}, std::vector<std::string>{"-classic"}}) {
        EXPECT_EQ(sun_room("second", kv("_sun2", "x"), args).data, sun_room("third", kv("_sun3", "x"), args).data);
        EXPECT_EQ(sun_room("aimed", kv("_sun_target", "sunpt"), args, yaw270).data,
            sun_room("aimed3", kv("_sun3", "sunpt"), args, yaw270).data);
    }
    const auto second = sun_room("second", kv("_sun2", "sunpt"));
    for (const char *key : {"_sun3_target", "_sun4", "_sun4_target"}) {
        EXPECT_EQ(second.data, sun_room(std::string("alone") + key, kv(key, "sunpt")).data) << key;
    }
    EXPECT_EQ(second.data, sun_room("light0", kv("_sun4", "sunpt") + kv("_sun4_light", "0")).data);
    EXPECT_EQ(second.data, sun_room("one", kv("_sun3", "sunpt") + kv("_sun3_target", "sunpt")).data);
    const std::string aimed150 = kv("_sun_target", "sunpt") + kv("_sun_light", "150");
    EXPECT_EQ(sun_room("aimed150", aimed150, {}, yaw270).data,
        sun_room("third150", kv("_sun3", "sunpt") + kv("_sun3_light", "150"), {}, yaw270).data);
    EXPECT_EQ(sun_room("aimed_first", aimed150, {}, yaw270).data,
        sun_room(
            "first_form", kv("_sun3", "sunpt") + kv("_sun3_target", "nothing") + kv("_sun3_light", "150"), {}, yaw270)
            .data);
    // two suns straight down against one at their sum
    EXPECT_EQ(sun_room("light400", kv("_sun2", "sunpt") + kv("_sun2_light", "400")),
        sun_room("two", kv("_sun2", "sunpt") + kv("_sun3", "sunpt")));
    const std::string first = kv("_sun_target", "sunpt") + kv("_sun_light", "150") + kv("_sun2_target", "sunpt");
    EXPECT_EQ(sun_room("first_light400", first + kv("_sun2_light", "400")),
        sun_room("three", first + kv("_sun3_target", "sunpt")));
    EXPECT_EQ(4, KingpinLogCount("worldspawn \"_sun3\" \"sunpt\": the sun shines from the light that targets it, "
                                 "yaw 270.0 pitch -45.0"));
    EXPECT_EQ(2, KingpinLogCount("worldspawn \"_sun3_target\" \"sunpt\": no light aims it"));
    EXPECT_EQ(0, KingpinLogCount("worldspawn \"_sun3_target\" \"nothing\""));

    // beside a first and a second sun aimed elsewhere, at -bounce 0: brighter where the third sun reaches, equal
    // elsewhere
    const std::string two = direct_only + kv("_sun_angle", "0 -45") + kv("_sun2_angle", "90 -63.43495");
    const auto none = sun_room("none", direct_only + kv("_sun_angle", "0 90"), {}, yaw270);
    const auto alone = sun_room("third_alone", direct_only + kv("_sun3", "sunpt"), {}, yaw270);
    const auto suns2 = sun_room("suns2", two, {}, yaw270);
    const auto suns3 = sun_room("suns3", two + kv("_sun3", "sunpt"), {}, yaw270);
    ASSERT_EQ(suns3.data.size(), suns2.data.size());
    ASSERT_EQ(alone.data.size(), none.data.size());
    int64_t inside2 = 0, inside3 = 0;
    for (size_t i = 0; i < suns3.data.size(); i++) {
        if (alone.data[i] != none.data[i]) {
            inside2 += suns2.data[i];
            inside3 += suns3.data[i];
        } else {
            EXPECT_NEAR(suns3.data[i], suns2.data[i], 1) << i;
        }
    }
    EXPECT_GT(inside3, inside2 + 1000);

    // the sun warning; the other keys of the further suns, and higher digits, stay noted
    lightmap("unlit", room(room_light, kv("_sun3", "x")));
    EXPECT_EQ(1, KingpinLogCount("WARNING: the sun keys light nothing"));
    EXPECT_EQ(sun_room("plain", {}).data,
        sun_room("noted", kv("_sun5", "sunpt") + kv("_sun3_color", "1 0 0") + kv("_sun4_angle", "0 -60")).data);
    EXPECT_EQ(1, KingpinLogCount("key \"_sun5\" on worldspawn is not supported yet"));
    EXPECT_EQ(1, KingpinLogCount("key \"_sun3_color\" on worldspawn is not supported yet"));
    EXPECT_EQ(1, KingpinLogCount("key \"_sun4_angle\" on worldspawn is not supported yet"));
    EXPECT_EQ(0, KingpinLogCount("key \"_sun3_light\" on worldspawn is not supported yet"));
    EXPECT_EQ(0, KingpinLogCount("key \"_sun3\" on worldspawn is not supported yet"));
}

// the red of the style-0 luxel nearest point, on the world face at point facing normal
static double luxel_red(const mbsp_t &bsp, const qvec3d &point, const qvec3d &normal)
{
    const mface_t *face = BSP_FindFaceAtPoint(&bsp, &bsp.dmodels.at(0), point, normal);
    EXPECT_NE(face, nullptr);
    if (!face) {
        return 0;
    }
    const faceextents_t extents(*face, bsp, LMSCALE_DEFAULT);
    const qvec2f at = extents.worldToLMCoord(point);
    const int x = std::clamp(int(std::lround(at[0])), 0, extents.width() - 1);
    const int y = std::clamp(int(std::lround(at[1])), 0, extents.height() - 1);
    return LM_Sample(&bsp, face, nullptr, extents, face->lightofs, {x, y})[0];
}

// the width of a shadow edge across the floor: of the luxels at y from x0 to x1 (every 16 units), those strictly
// between the darkest and the brightest, a twentieth of the difference clear of each
static int edge_luxels(const mbsp_t &bsp, double y, double x0, double x1)
{
    std::vector<double> row;
    for (double x = x0; x <= x1; x += 16) {
        row.push_back(luxel_red(bsp, {x, y, 0}, {0, 0, 1}));
    }
    const auto [lo, hi] = std::minmax_element(row.begin(), row.end());
    const double low = *lo + (*hi - *lo) / 20, high = *hi - (*hi - *lo) / 20;
    return int(std::count_if(row.begin(), row.end(), [&](double v) { return v > low && v < high; }));
}

// a sun straight down through the 128 x 128 window (x and y 192..320): the edge of its patch at x 192
TEST_F(kingpinLightKeys, sunPenumbraWidensEdge)
{
    const std::string sun = direct_only + kv("_sun_light", "150") + kv("_sun_angle", "0 -90");
    const std::vector<std::string> samples{"-sunsamples", "256"};
    const int sharp = edge_luxels(lit("sharp", room(room_light, sun, {}, true), samples).data, 256, 112, 272);
    const int soft = edge_luxels(
        lit("soft", room(room_light, sun + kv("_sunlight_penumbra", "4"), {}, true), samples).data, 256, 112, 272);
    EXPECT_GT(soft, sharp);
}

// the room's (linear) light moved straight above the east edge (x 256) of a slab 112 up: with _deviance and _samples
// the edge of the slab's shadow is wider and the lit floor as bright. The copies are placed at random within 16 units
// of the light on each axis (z 160 to 192): 48 units clear of the slab, 64 of the ceiling, and every copy's shadow
// line on the floor falls at x 294 or less, short of the measured luxel; so a copy's share depends on its distance
// alone, and the brightness is the same for any random state
TEST_F(kingpinLightKeys, devianceWidensEdge)
{
    const std::string slab = KingpinBox({128, 128, 104}, {256, 384, 112}, "kpc/wall 0 0 0 1 1 0 0 0");
    const auto floor = [&](const std::string &name, const std::string &light_keys) {
        std::string text = replaced(KingpinRoomMap(slab), "\"origin\" \"256 488 200\"", "\"origin\" \"256 256 176\"");
        text = replaced(text, "\"classname\" \"worldspawn\"\n", "\"classname\" \"worldspawn\"\n" + direct_only);
        return lit(name, replaced(text, room_light, light_keys)).data;
    };
    const mbsp_t sharp = floor("sharp", room_light);
    const int sharp_edge = edge_luxels(sharp, 256, 176, 288);
    // a floor luxel on the lit side, 80 units from the edge
    const qvec3d lit_floor{336, 256, 0}, up{0, 0, 1};
    const double plain = luxel_red(sharp, lit_floor, up);
    // a light with its own distance scale
    const std::string fade = room_light + kv("_fade", "0.5");
    const double faded = luxel_red(floor("fade", fade), lit_floor, up);

    for (unsigned int seed = 1; seed <= 8; seed++) {
        SCOPED_TRACE(seed);
        std::srand(seed);
        const mbsp_t soft = floor("soft", room_light + kv("_deviance", "16") + kv("_samples", "16"));
        EXPECT_GT(edge_luxels(soft, 256, 176, 288), sharp_edge);
        EXPECT_NEAR(luxel_red(soft, lit_floor, up), plain, plain / 10);
        // 16 copies when _samples is not given
        std::srand(seed);
        EXPECT_NEAR(luxel_red(floor("copies", room_light + kv("_deviance", "16")), lit_floor, up), plain, plain / 10);
        std::srand(seed);
        EXPECT_NEAR(luxel_red(floor("fade_soft", fade + kv("_deviance", "16")), lit_floor, up), faded, faded / 10);
    }
}

// the red of the luxel nearest toward among those of the wall face at point (facing normal) that lie 8 units or more
// inside its sides (a luxel past a face's edge takes its light from the face across a smoothed edge, with or without
// Phong shading)
static double inner_luxel_red(const mbsp_t &bsp, const qvec3d &point, const qvec3d &normal, const qvec3d &toward)
{
    const mface_t *face = BSP_FindFaceAtPoint(&bsp, &bsp.dmodels.at(0), point, normal);
    EXPECT_NE(face, nullptr);
    if (!face) {
        return 0;
    }
    const faceextents_t extents(*face, bsp, LMSCALE_DEFAULT);
    const qvec3d side = qv::normalize(qv::cross(normal, qvec3d{0, 0, 1})) * 8.0;
    double nearest = std::numeric_limits<double>::max(), red = 0;
    for (int t = 0; t < extents.height(); t++) {
        for (int s = 0; s < extents.width(); s++) {
            const qvec3d at = extents.LMCoordToWorld(qvec2f(s, t));
            if (BSP_FindFaceAtPoint(&bsp, &bsp.dmodels.at(0), at + side, normal) != face ||
                BSP_FindFaceAtPoint(&bsp, &bsp.dmodels.at(0), at - side, normal) != face ||
                qv::distance(at, toward) >= nearest) {
                continue;
            }
            nearest = qv::distance(at, toward);
            red = LM_Sample(&bsp, face, nullptr, extents, face->lightofs, {s, t})[0];
        }
    }
    EXPECT_LT(nearest, 32);
    return red;
}

// the luxels of an untagged 8-sided column around (256 256), lit by the room's light from the north, by the edge
// between its north face and its north-east face
struct column_edge_t
{
    // how much the two luxels nearest the edge differ
    double step;
    // the luxel of each face nearest the edge among those 8 units or more inside the face
    double north, north_east;
};

static column_edge_t column_edge(
    const std::string &name, const std::string &world_keys, const std::vector<std::string> &light_args = {})
{
    // the corners counter-clockwise; each side face goes through two of them
    const std::array<std::array<int, 2>, 8> corners{
        {{304, 236}, {304, 276}, {276, 304}, {236, 304}, {208, 276}, {208, 236}, {236, 208}, {276, 208}}};
    const auto point = [](int x, int y, int z) {
        return "( " + std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(z) + " ) ";
    };
    const std::string face = "kpc/wall 0 0 0 1 1 0 0 0\n";
    std::string column = "{\n" + point(0, 0, 0) + point(1, 0, 0) + point(0, 1, 0) + face + point(0, 0, 192) +
                         point(0, 1, 192) + point(1, 0, 192) + face;
    for (size_t i = 0; i < corners.size(); i++) {
        const auto &a = corners[i], &b = corners[(i + 1) % corners.size()];
        column += point(b[0], b[1], 0) + point(a[0], a[1], 0) + point(a[0], a[1], 64) + face;
    }
    column += "}\n";
    const std::string map = replaced(KingpinRoomMap(column), "\"classname\" \"worldspawn\"\n",
        "\"classname\" \"worldspawn\"\n" + direct_only + world_keys);
    const mbsp_t bsp = lit(name, map, light_args).data;
    const qvec3d edge{276, 304, 96}, north{0, 1, 0}, north_east = qv::normalize(qvec3d{1, 1, 0});
    return {std::abs(luxel_red(bsp, {272, 304, 96}, north) - luxel_red(bsp, {280, 300, 96}, north_east)),
        inner_luxel_red(bsp, {256, 304, 96}, north, edge), inner_luxel_red(bsp, {290, 290, 96}, north_east, edge)};
}

TEST_F(kingpinLightKeys, phongAngleSmoothsUntaggedFaces)
{
    const column_edge_t plain = column_edge("plain", {});
    const column_edge_t phong = column_edge("phong", kv("_phong_angle", "60"));
    EXPECT_GT(plain.step, 10);
    EXPECT_LT(phong.step, plain.step / 3);
    EXPECT_GT(std::abs(phong.north - plain.north), 2);
    // -nocurve turns the shading off; the luxels past the edge still take their light from across it
    const column_edge_t nocurve = column_edge("nocurve", kv("_phong_angle", "60"), {"-nocurve"});
    EXPECT_EQ(nocurve.north, plain.north);
    EXPECT_EQ(nocurve.north_east, plain.north_east);
}

TEST_F(kingpinLightKeys, upstreamWorldspawnKeysKept)
{
    const auto plain = lightmap("plain", room(room_light));
    for (const auto &[key, value] : std::vector<std::pair<std::string, std::string>>{{"_range", "2"},
             {"_gamma", "2"}, {"_dist", "2"}, {"_anglescale", "0.5"}, {"_maxlight", "0.5"}, {"_dirt", "-1"},
             {"_bounce", "0"}}) {
        EXPECT_NE(plain, lightmap("key", room(room_light, kv(key, value)))) << key;
    }
    EXPECT_EQ(plain, lightmap("phong", room(room_light, kv("_phong", "0"))));
}

// Kingpin's code changes no key; upstream's first pass writes style on targeted lights
TEST_F(kingpinLightKeys, entityLumpKeys)
{
    const std::string keys = room_light + kv("_fade", "0.5") + kv("_falloff", "1") + kv("_spotvector", "0 0 -1") +
                             kv("_angwait", "0") + kv("_FADE", "2") + kv("targetname", "lamp");
    const std::string map = room(keys, kv("light", "30") + kv("_sun_vector", "0 0 -1") + kv("_sun2", "x"));
    const fs::path path = KingpinTestDir() / "lump.map";
    KingpinWriteText(path, map);
    std::vector<entdict_t> before = EntData_Parse(KingpinCompile(path).data);
    const std::vector<entdict_t> after = EntData_Parse(KingpinLight(path).data);
    for (entdict_t &entdict : before) {
        if (entdict.get("targetname") == "lamp") {
            entdict.set("style", "32");
        }
    }
    ASSERT_EQ(before.size(), after.size());
    for (size_t i = 0; i < before.size(); i++) {
        EXPECT_EQ(before[i].get_pairs(), after[i].get_pairs());
    }
}

// a path written with backslashes keeps its \b, as the original light keeps it (upstream's escape pass would turn
// the text after it into high-bit text in the lump it writes)
TEST_F(kingpinLightKeys, entityLumpBackslash)
{
    const std::string noise = "{\n\"classname\" \"info_null\"\n\"origin\" \"64 64 64\"\n\"noise\" \"sound\\bell.wav\"\n}\n";
    const fs::path path = KingpinTestDir() / "backslash.map";
    KingpinWriteText(path, room(room_light, {}, noise));
    const std::vector<entdict_t> before = EntData_Parse(KingpinCompile(path).data);
    const std::vector<entdict_t> after = EntData_Parse(KingpinLight(path).data);
    ASSERT_EQ(before.size(), after.size());
    EXPECT_EQ(before.back().get("noise"), "sound\\bell.wav");
    EXPECT_EQ(before.back().get_pairs(), after.back().get_pairs());
}
