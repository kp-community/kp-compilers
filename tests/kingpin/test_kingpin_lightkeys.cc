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
#include <set>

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

// the map written as name.map, compiled and lit
static kingpin_compiled_t lit(const std::string &name, const std::string &map)
{
    const fs::path path = KingpinTestDir() / (name + ".map");
    KingpinWriteText(path, map);
    return KingpinLight(path);
}

// the faces' lightmaps in face order (the lump's order follows the threads); two are equal when every byte is within
// 1 of the other's
struct luxels_t
{
    std::vector<uint8_t> data;
};

// bsp's lightmaps
static luxels_t face_luxels(const mbsp_t &bsp)
{
    std::set<int32_t> starts{static_cast<int32_t>(bsp.dlightdata.size())};
    for (const mface_t &face : bsp.dfaces) {
        starts.insert(face.lightofs);
    }
    luxels_t luxels;
    for (const mface_t &face : bsp.dfaces) {
        if (face.lightofs >= 0) {
            luxels.data.insert(luxels.data.end(), bsp.dlightdata.begin() + face.lightofs,
                bsp.dlightdata.begin() + *starts.upper_bound(face.lightofs));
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

// _sun_surface in a form other than red green blue is noted and ignored
TEST_F(kingpinLightKeys, sunSurfaceOtherForms)
{
    const auto plain = lightmap("plain", room(room_light, {}, {}, true));
    EXPECT_EQ(plain, lightmap("four", room(room_light, kv("_sun_surface", "200 1 0.5 0.5"), {}, true)));
    EXPECT_EQ(1, KingpinLogCount("key \"_sun_surface\" \"200 1 0.5 0.5\" on worldspawn is not supported yet"));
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
    EXPECT_EQ(second,
        lightmap("upstream", room(room_light, kv("sun2", "150") + kv("sun2_color", "1 1 0.5") +
            kv("sun2_mangle", "0 -90 0"), {}, true)));
    EXPECT_EQ(second, lightmap("vector2", room(room_light,
        kv("_sun2_light", "150") + kv("_sun2_color", "1 1 0.5") + kv("_sun2_vector", "0 0 -1"), {}, true)));
    // _sun2 is not a brightness; no sun without a direction key
    EXPECT_EQ(plain, lightmap("target", room(room_light, kv("_sun2", "150") + kv("sun2_mangle", "0 -90 0"), {}, true)));
    EXPECT_EQ(1, KingpinLogCount("key \"_sun2\" on worldspawn is not supported yet"));
    EXPECT_EQ(plain, lightmap("nodirection", room(room_light, sun, {}, true)));
    EXPECT_EQ(plain, lightmap("nodirection2", room(room_light, kv("_sun2_light", "150"), {}, true)));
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
