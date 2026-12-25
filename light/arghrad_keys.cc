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

// ArghRad's light and worldspawn keys for Kingpin maps. Keys are case-sensitive: a mis-cased known key is ignored
// with one warning per spelling. Kingpin's code changes no key: the keys below are read, never written back.
//
// Names that upstream's light reads and that Kingpin maps may carry, and which meaning applies:
//
// | Key (on)                                        | Meaning in Kingpin                                          |
// |-------------------------------------------------|-------------------------------------------------------------|
// | light, _light, style, origin (light)             | the same as upstream's                                       |
// | _color (light)                                   | a hue: scaled so its brightest channel is full (any grey no  |
// |                                                  |   colour); a zero colour, or one with a channel below 0,     |
// |                                                  |   ignored with a warning                                     |
// | wait, _wait, _fade (light)                       | upstream's distance scale (wait)                             |
// | _falloff (light)                                 | 0 linear, 1 brightness / distance, 2 brightness / distance^2 |
// | falloff (light)                                  | ignored                                                      |
// | _distance (light)                                | noted, ignored                                               |
// | delay (light)                                    | ignored: the formula is _falloff                             |
// | angle (light)                                    | ignored: not a cone size in Kingpin maps; noted              |
// | _cone, _mangle, target (light)                   | the same as upstream's spotlight                             |
// | _deviance, _samples (light)                      | upstream's; a linear light's copies share its brightness     |
// | _sun 1, dirt, bouncescale and upstream's own     | the same as upstream's                                       |
// | light (worldspawn)                               | ambient light added to every luxel, as _ambient              |
// | _minlight (worldspawn)                           | added to every luxel, as light; kpc-bsp's copy undone        |
// | _ambient, _minlight beside light, _minlight      | ignored with a warning                                       |
// |   beside _ambient (worldspawn)                   |                                                              |
// | _sun_surface, _sky_surface (worldspawn)          | the lit sky faces' own light, with the sun keys and          |
// |                                                  |   _sun_ambient: absent, off beside a sun key or              |
// |                                                  |   _sun_ambient, else at each face's value; one number, at    |
// |                                                  |   that value in place of each face's beside a sun key, else  |
// |                                                  |   off; red green blue, on in that hue (a grey or zero colour |
// |                                                  |   white), at each face's value when no number is above 1,    |
// |                                                  |   else at the largest. Other forms noted, ignored            |
// | _sun_ambient (worldspawn)                        | a flat level, the key's value in luxel bytes, on what sees a |
// |                                                  |   lit sky face, beside the sky faces' own light as           |
// |                                                  |   _sun_surface has it; number or red green blue              |
// | _sky_ambient (worldspawn)                        | noted, ignored                                               |
// | _sun, _sun_target (worldspawn)                   | names an entity by its targetname: the sun shines from the   |
// |                                                  |   last light whose target is that name toward the first      |
// |                                                  |   entity of that name; straight down when nothing aims it.   |
// |                                                  |   Direction keys beside it are ignored with a note           |
// | _sun_angle, _sun_mangle, _sun_vector             | the sun along that direction, without a target key           |
// |   (worldspawn)                                   |                                                              |
// | _sun_light (worldspawn)                          | the sun's strength; absent or 0: 200. No sun without a       |
// |                                                  |   target or a direction key                                  |
// | _sun2, _sun2_target (worldspawn)                 | the second sun, aimed as _sun; never a brightness            |
// | sun2_mangle, _sun2_angle, _sun2_vector           | the second sun along that direction, without a target key    |
// |   (worldspawn)                                   |                                                              |
// | sun2, _sun2_light (worldspawn)                   | the second sun's strength, as _sun_light                     |
// | _sun_color, _sun2_color (worldspawn)             | the suns' colours, scaled to unit length (any grey, white    |
// |                                                  |   included, 0.577 of no colour); upstream's spellings beside |
// |                                                  |   them noted, ignored; a zero colour, or one with a channel  |
// |                                                  |   below 0, ignored with a warning                            |
// | _sun3, _sun3_target; _sun4, _sun4_target         | a third and a fourth sun, white, aimed as _sun; one sun when |
// |   (worldspawn)                                   |   a key and its _target form are both present                |
// | _sun3_light, _sun4_light (worldspawn)            | their strengths, as _sun_light                               |
// | a sun's strength or direction on the command     | wins over these keys, as over any map key (the third and     |
// |   line                                           |   fourth suns have none)                                     |
// | dist, range, gamma, anglescale, maxlight, dirt,  | the same as upstream's                                       |
// |   bounce, phong (worldspawn)                     |                                                              |

#include <light/arghrad.hh>

#include <light/entities.hh>
#include <light/light.hh>

#include <common/bspfile.hh>
#include <common/gamedef_kingpin.hh>
#include <common/log.hh>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <locale>
#include <map>
#include <optional>
#include <set>
#include <sstream>

namespace kingpin
{
// the light keys Kingpin reads besides upstream's light settings
static const std::set<std::string> light_keys{"_fade", "_falloff", "_distance", "_angwait", "_angfade", "_spotangle",
    "_spotvector", "_spotpoint", "_focus", "classname", "target", "targetname", "spawnflags"};
// the worldspawn keys Kingpin reads besides upstream's worldspawn settings
static const std::set<std::string> worldspawn_keys{"_ambient", "_sun", "_sun_target", "_sun_vector", "_sun_ambient",
    "_sky_ambient", "_sun_diffuse", "_sun_difwait", "_sun_diffade", "_sun2_target", "_sun2_light", "_sun2_angle",
    "_sun2_vector", "_sun3", "_sun4", "_sun3_target", "_sun4_target", "_sun3_light", "_sun4_light", "classname"};
// the third and fourth suns: the target keys that cast each (the first present) and its strength key (observed from
// the original tools' output)
static constexpr std::array<std::array<const char *, 3>, 2> further_suns{
    {{"_sun3", "_sun3_target", "_sun3_light"}, {"_sun4", "_sun4_target", "_sun4_light"}}};
// the worldspawn keys that turn the lit sky faces' own light off, or with a one-number _sun_surface give it that
// value; _sun_light alone among them (observed from the original tools' output; the second sun's other keys and the
// further suns by analogy)
static const std::set<std::string> sun_keys{"_sun_light", "_sun_angle", "_sun_mangle", "_sun_vector", "_sun",
    "_sun_target", "_sun2", "_sun2_target", "_sun2_light", "_sun2_angle", "_sun2_vector", "_sun3", "_sun4",
    "_sun3_target", "_sun4_target"};
// the largest magnitude of a number _sun_surface or a sun's strength key takes
static constexpr double max_key_number = 1'000'000;
// the strength of a sun without its strength key, or with 0 there (observed from the original tools' output)
static constexpr float default_sun_light = 200;
// keys not supported yet, noted once
static const std::set<std::string> light_noted{"_focus", "_distance", "angle"};
static const std::set<std::string> worldspawn_noted{"_sun_diffuse", "_sun_difwait", "_sun_diffade", "_sky_ambient"};
static const std::set<std::string> bmodel_noted{"_minlighta", "_ambient", "_lightmin"};
// whether an _angwait or _angfade above 1 has been noted in this run
static bool angle_noted = false;

std::optional<std::vector<double>> numbers(const std::string &value)
{
    std::istringstream in(value);
    in.imbue(std::locale::classic());
    std::vector<double> result;
    double v;
    while (in >> v) {
        if (!std::isfinite(v)) {
            return std::nullopt;
        }
        result.push_back(v);
    }
    if (!in.eof()) {
        return std::nullopt;
    }
    return result;
}

static std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

// the mangle (yaw pitch roll) pointing along v, if its length is finite and not zero
static std::optional<qvec3f> mangle_toward(const qvec3d &v)
{
    const double length = qv::length(v);
    if (!std::isfinite(length) || length == 0) {
        return std::nullopt;
    }
    return qv::mangle_from_vec(qvec3f(qv::normalize(v)));
}

// a one-number or red-green-blue brightness, 0-255 each: {brightness, colour scaled to 0-255}
static std::optional<std::pair<float, qvec3f>> brightness(const std::string &value)
{
    const auto v = numbers(value);
    if (!v || (v->size() != 1 && v->size() != 3) ||
        std::any_of(v->begin(), v->end(), [](double x) { return x < 0 || x > 255; })) {
        return std::nullopt;
    }
    if (v->size() == 1) {
        return std::pair{static_cast<float>(v->at(0)), qvec3f(255, 255, 255)};
    }
    const qvec3f rgb(static_cast<float>(v->at(0)), static_cast<float>(v->at(1)), static_cast<float>(v->at(2)));
    const float most = qv::max(rgb);
    return std::pair{most, most > 0 ? rgb * (255.f / most) : qvec3f(255, 255, 255)};
}

// kpc-bsp's copy of worldspawn _minlight on the world's faces (upstream's per-face floor) taken off again; a face
// whose floor differs (a func_group's own _minlight) keeps it
static void undo_world_minlight(const mbsp_t *bsp, double minlight)
{
    if (bsp->dmodels.empty()) {
        return;
    }
    const float copied = static_cast<float>(std::max(0., minlight));
    const auto &world = bsp->dmodels[0];
    const int64_t end = int64_t(world.firstface) + world.numfaces;
    if (world.firstface < 0 || world.numfaces < 0 || end > int64_t(bsp->dfaces.size())) {
        return;
    }
    for (int64_t i = world.firstface; i < end; i++) {
        const int32_t texinfo = bsp->dfaces[i].texinfo;
        if (texinfo < 0 || size_t(texinfo) >= extended_texinfo_flags.size()) {
            continue;
        }
        std::optional<float> &floor = extended_texinfo_flags[texinfo].minlight;
        if (floor && std::abs(*floor - copied) < 0.001f) {
            floor.reset();
        }
    }
}

static void warn_worldspawn(const std::string &key, const std::string &value)
{
    logging::print("WARNING: worldspawn key \"{}\" has an invalid value \"{}\"; ignored\n", key, value);
}

static bool known_light_key(const light_t &probe, const std::string &key)
{
    return probe.find_setting(key) != nullptr || light_keys.contains(key);
}

static bool known_worldspawn_key(const std::string &key)
{
    return light_options.find_setting(key) != nullptr || worldspawn_keys.contains(key);
}

static bool is_light(const entdict_t &entdict)
{
    return entdict.get("classname").starts_with("light");
}

// the case warning and the notes, one line per spelling with its count
static void check_keys()
{
    const light_t probe;
    // (key, what carries it) -> count
    std::map<std::pair<std::string, std::string>, int> miscased, noted;
    for (const entdict_t &entdict : GetEntdicts()) {
        const bool world = entdict.get("classname") == "worldspawn";
        const bool light = is_light(entdict);
        const std::string on = world ? "worldspawn" : light ? "lights" : "brush entities";
        for (const auto &[key, value] : entdict) {
            const std::string low = lower(key);
            if ((world && worldspawn_noted.contains(key)) || (light && light_noted.contains(key)) ||
                (!world && !light && entdict.get("model").starts_with("*") && bmodel_noted.contains(key)) ||
                (world && key.starts_with("_sun") && key.size() > 4 && key[4] >= '3' && key[4] <= '9' &&
                    std::none_of(further_suns.begin(), further_suns.end(),
                        [&](const auto &keys) { return std::find(keys.begin(), keys.end(), key) != keys.end(); }))) {
                noted[{key, on}]++;
            } else if (key != low && ((world && !known_worldspawn_key(key) && known_worldspawn_key(low)) ||
                                         (light && !known_light_key(probe, key) && known_light_key(probe, low)))) {
                miscased[{key, on}]++;
            }
        }
    }
    for (const auto &[where, count] : miscased) {
        logging::print("WARNING: key \"{}\" on {}{} ignored: keys are case-sensitive (\"{}\")\n", where.first,
            where.second == "worldspawn" ? "" : std::to_string(count) + " ", where.second, lower(where.first));
    }
    for (const auto &[where, count] : noted) {
        logging::print("key \"{}\" on {}{} is not supported yet; ignored\n", where.first,
            where.second == "worldspawn" ? "" : std::to_string(count) + " ", where.second);
    }
}

// a sun's strength: one number of magnitude at most max_key_number
static std::optional<float> sun_strength(const std::string &value)
{
    const auto v = numbers(value);
    if (!v || v->size() != 1 || std::abs(v->at(0)) > max_key_number) {
        return std::nullopt;
    }
    return static_cast<float>(v->at(0));
}

// the setting back to its default when the map set it; a value from the command line stays
static void reset_map_value(settings::setting_base &setting)
{
    if (setting.get_source() == settings::source::MAP) {
        setting.reset();
    }
}

// an entity's origin, if it is three finite numbers
static std::optional<qvec3d> origin(const entdict_t &entdict)
{
    qvec3f v;
    if (entdict.get_vector("origin", v) != 3 ||
        !std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x); })) {
        return std::nullopt;
    }
    return qvec3d(v);
}

// the direction (yaw pitch roll) of the sun that worldspawn key target casts: from the last light whose target is the
// key's value toward the first entity whose targetname is that value (nothing followed further); straight down when
// either is missing or their origins are not finite or are equal (observed from the original tools' output). The note
// says which, and names ignored, the direction keys beside it
static qvec3f aim(const entdict_t &world, const std::string &target, const std::string &ignored)
{
    const std::string &name = world.get(target);
    const entdict_t *named = nullptr, *light = nullptr;
    for (const entdict_t &entdict : GetEntdicts()) {
        if (!named && entdict.has("targetname") && entdict.get("targetname") == name) {
            named = &entdict;
        }
        if (is_light(entdict) && entdict.has("target") && entdict.get("target") == name) {
            light = &entdict;
        }
    }
    std::optional<qvec3f> mangle;
    if (named && light) {
        const auto from = origin(*light), to = origin(*named);
        if (from && to) {
            mangle = mangle_toward(*to - *from);
        }
    }
    const std::string beside = ignored.empty() ? "" : "; ignored beside it:" + ignored;
    if (!mangle) {
        logging::print("worldspawn \"{}\" \"{}\": no light aims it at an entity of that name; the sun shines straight "
                       "down{}\n",
            target, name, beside);
        return {0, -90, 0};
    }
    logging::print(
        "worldspawn \"{}\" \"{}\": the sun shines from the light that targets it, yaw {:.1f} pitch {:.1f}{}\n", target,
        name, std::fmod((*mangle)[0] + 360, 360), (*mangle)[1], beside);
    return *mangle;
}

// a sun's colour given by worldspawn key (_sun_color, _sun2_color), read from that key and scaled to unit length, so
// any grey, white included, is 0.577 of no colour (observed from the original tools' output). Upstream's spellings of
// the same colour keep upstream's linear meaning without the key, and give way to it, with a note, beside it; a colour
// from the command line is taken as given. The key's colour that is not three numbers, zero or has a channel below 0
// is ignored with a warning
static void unit_length(const entdict_t &world, const char *key, settings::setting_color &colour)
{
    if (!world.has(key) || colour.get_source() == settings::source::COMMANDLINE) {
        return;
    }
    std::string beside;
    for (const auto &[other, value] : world) {
        if (other != key && light_options.find_setting(other) == &colour) {
            beside += " \"" + other + "\"";
        }
    }
    if (!beside.empty()) {
        logging::print("worldspawn{} ignored beside \"{}\"\n", beside, key);
    }
    const auto v = numbers(world.get(key));
    const qvec3f c = v && v->size() == 3 ? qvec3f(static_cast<float>(v->at(0)), static_cast<float>(v->at(1)),
                                               static_cast<float>(v->at(2)))
                                         : qvec3f{};
    const float length = qv::length(c);
    if (std::isfinite(length) && length > 0 && std::all_of(c.begin(), c.end(), [](float x) { return x >= 0; })) {
        colour.set_value(c / length, settings::source::MAP);
        return;
    }
    warn_worldspawn(key, world.get(key));
    reset_map_value(colour);
}

// a sun shines only with a target key (the first of targets present), which aims it, or a direction key; without its
// strength, or with 0 there, it has the default strength (observed from the original tools' output). The direction
// keys beside a target key (upstream's names and extra) are ignored
static void cast_sun(const entdict_t &world, std::initializer_list<const char *> targets,
    settings::setting_mangle &direction, std::initializer_list<std::string_view> extra,
    settings::setting_scalar &strength)
{
    const auto target = std::find_if(targets.begin(), targets.end(), [&](const char *key) { return world.has(key); });
    if (target != targets.end()) {
        std::string ignored;
        for (const auto &[key, value] : world) {
            if (light_options.find_setting(key) == &direction ||
                std::find(extra.begin(), extra.end(), key) != extra.end()) {
                ignored += " \"" + key + "\"";
            }
        }
        direction.set_value(aim(world, *target, ignored), settings::source::MAP);
    } else if (!direction.is_changed()) {
        // upstream's straight-down default does not apply
        reset_map_value(strength);
        return;
    }
    if (strength.get_source() != settings::source::COMMANDLINE && strength.value() == 0) {
        strength.set_value(default_sun_light, settings::source::MAP);
    }
}

// one more white sun along mangle at strength, with the fields upstream's AddSun gives a worldspawn sun: its
// direction normalised twice (SetupSun, then AddSun), dirt from sunlight_dirt (1 on, -1 off, else dirt), the map's
// anglescale, style 0, no sun texture
static void add_sun(const qvec3f &mangle, float strength)
{
    sun_t &sun = GetSuns().emplace_back();
    sun.sunvec = qv::normalize(qv::normalize(qv::vec_from_mangle(mangle))) * -16384;
    sun.sunlight = strength;
    sun.sunlight_color = {255, 255, 255};
    const int dirt = light_options.sunlight_dirt.value();
    sun.dirt = dirt == 1 || (dirt != -1 && light_options.dirt.value());
    sun.anglescale = light_options.global_anglescale.value();
    sun.style = 0;
    sun.suntexture_value = nullptr;
}

// the lit sky faces' own light, from _sun_surface (or _sky_surface), the sun keys and whether there is a _sun_ambient
// level: none (off), 0 (each face's own value) or a value in place of each face's (observed from the original tools'
// output). Without the key: off beside a sun key or a level, else 0. One number: that value beside a sun key, else
// (and for 0) off. Three numbers: on whatever is beside them, in their hue (the MAP value of sky_surface, brightest
// channel to full, a grey or zero colour white), at 0 when none is above 1, else at the largest. Any other form (not
// one or three numbers from 0 to max_key_number) is noted and the key ignored. When the map has a lit sky face, a
// line says each time the sky's light is turned off or given another value, and by which key
static std::optional<float> sky_value(const mbsp_t *bsp, const entdict_t &world, bool level)
{
    // the first sun key in the map's order, else _sun_ambient with a level
    std::string sun;
    for (const auto &[k, value] : world) {
        if (sun_keys.contains(k)) {
            sun = k;
            break;
        }
    }
    const std::string turned_off_by = !sun.empty() ? sun : level ? "_sun_ambient" : "";
    const bool noted = lit_sky_face(bsp);
    const auto note_off = [&](const std::string &what) {
        if (noted) {
            logging::print("worldspawn {}: the lit sky faces give no light of their own; _sun_surface red green blue "
                           "lights them\n",
                what);
        }
    };
    const char *key = world.has("_sun_surface") ? "_sun_surface" : world.has("_sky_surface") ? "_sky_surface" : nullptr;
    std::optional<std::vector<double>> v;
    if (key) {
        v = numbers(world.get(key));
        if (!v || (v->size() != 1 && v->size() != 3) ||
            std::any_of(v->begin(), v->end(), [](double x) { return x < 0 || x > max_key_number; })) {
            logging::print(
                "key \"{}\" \"{}\" on worldspawn is not supported yet in that form; ignored\n", key, world.get(key));
            v.reset();
        }
    }
    if (!v || v->size() == 1) {
        reset_map_value(light_options.sky_surface);
    }
    if (!v) {
        if (turned_off_by.empty()) {
            return 0.f;
        }
        note_off(fmt::format("\"{}\"", turned_off_by));
        return std::nullopt;
    }
    const std::string given = fmt::format("\"{}\" \"{}\"", key, world.get(key));
    if (v->size() == 1) {
        if (sun.empty() || v->at(0) == 0) {
            note_off(sun.empty() ? given + " without a sun key" : given);
            return std::nullopt;
        }
        if (noted) {
            logging::print("worldspawn {}: the lit sky faces light at {} in place of their own value, beside \"{}\"\n",
                given, v->at(0), sun);
        }
        return static_cast<float>(v->at(0));
    }
    const qvec3f colour(static_cast<float>(v->at(0)), static_cast<float>(v->at(1)), static_cast<float>(v->at(2)));
    const float most = qv::max(colour);
    light_options.sky_surface.set_value(most > 0 ? colour / most : qvec3f(1, 1, 1), settings::source::MAP);
    if (most > 1 && noted) {
        logging::print("worldspawn {}: the lit sky faces light at {} in place of their own value\n", given, most);
    }
    return most > 1 ? most : 0.f;
}

void light_worldspawn(const mbsp_t *bsp)
{
    if (bsp->loadversion->game != &gamedef_kingpin) {
        return;
    }
    // light follows the map's indices from here on
    check_bsp_indices(*bsp);
    check_keys();
    angle_noted = false;

    const entdict_t &world = WorldEnt();

    // _minlight adds, as light does: kpc-bsp's per-face floor and upstream's reading of the worldspawn key are undone
    if (world.has("_minlight")) {
        undo_world_minlight(bsp, world.get_float("_minlight"));
        reset_map_value(light_options.minlight);
    }

    // light, _ambient or _minlight (the first present; the others are ignored with a warning): added to every luxel,
    // in 0-255 units where upstream's Quake II minlight is in 0-1 units; _minlight takes one number
    std::string ambient_key;
    for (const char *key : {"light", "_ambient", "_minlight"}) {
        if (!world.has(key)) {
            continue;
        }
        if (ambient_key.empty()) {
            ambient_key = key;
        } else {
            logging::print("WARNING: worldspawn \"{}\" ignored beside \"{}\"\n", key, ambient_key);
        }
    }
    if (!ambient_key.empty()) {
        const std::string &value = world.get(ambient_key);
        const auto v = numbers(value);
        const auto ambient =
            ambient_key == "_minlight" && !(v && v->size() == 1) ? std::nullopt : brightness(value);
        if (ambient) {
            light_options.minlight.set_value(ambient->first / 128.f, settings::source::MAP);
            light_options.minlight_color.set_value(ambient->second, settings::source::MAP);
            light_options.addminlight.set_value(true, settings::source::MAP);
        } else {
            warn_worldspawn(ambient_key, value);
            reset_map_value(light_options.minlight);
        }
    }

    // _sun2 is a target, never a brightness: sun2 comes only from sun2 or _sun2_light
    if (world.has("_sun2")) {
        reset_map_value(light_options.sun2);
        if (world.has("sun2")) {
            light_options.set_setting("sun2", world.get("sun2"), settings::source::MAP);
        }
    }
    std::optional<qvec3f> level;
    for (const auto &[key, value] : world) {
        if (key == "_sun_ambient") {
            if (const auto sky = brightness(value)) {
                level = sky->second * (sky->first / 255.f);
            } else {
                warn_worldspawn(key, value);
            }
        } else if (key == "_sun2_light") {
            if (const auto v = sun_strength(value)) {
                light_options.sun2.set_value(*v, settings::source::MAP);
            } else {
                warn_worldspawn(key, value);
            }
        } else if (key == "_sun2_angle") {
            if (light_options.set_setting("sun2_mangle", value, settings::source::MAP) !=
                settings::setting_error::NONE) {
                warn_worldspawn(key, value);
            }
        } else if (key == "_sun_vector" || key == "_sun2_vector") {
            const auto v = numbers(value);
            const auto mangle = v && v->size() == 3 ? mangle_toward({v->at(0), v->at(1), v->at(2)}) : std::nullopt;
            if (mangle) {
                (key == "_sun_vector" ? light_options.sunvec : light_options.sun2vec)
                    .set_value(*mangle, settings::source::MAP);
            } else {
                warn_worldspawn(key, value);
            }
        }
    }

    unit_length(world, "_sun_color", light_options.sunlight_color);
    unit_length(world, "_sun2_color", light_options.sun2_color);
    cast_sun(world, {"_sun", "_sun_target"}, light_options.sunvec, {"_sun_vector"}, light_options.sunlight);
    cast_sun(
        world, {"_sun2", "_sun2_target"}, light_options.sun2vec, {"_sun2_angle", "_sun2_vector"}, light_options.sun2);

    // before light_defaults, which reads the sky colour this settles; an all-zero _sun_ambient is no level
    const std::optional<float> sky = sky_value(bsp, world, level && *level != qvec3f{});
    light_defaults(bsp);

    // the third and fourth suns join upstream's list of suns, which it lights as it lights its own, after
    // light_defaults has set the dirt and anglescale they take
    for (const auto &[plain_key, target_key, strength_key] : further_suns) {
        const char *target = world.has(plain_key) ? plain_key : world.has(target_key) ? target_key : nullptr;
        if (!target) {
            continue;
        }
        float strength = default_sun_light;
        if (world.has(strength_key)) {
            if (const auto v = sun_strength(world.get(strength_key))) {
                strength = *v == 0 ? default_sun_light : *v;
            } else {
                warn_worldspawn(strength_key, world.get(strength_key));
            }
        }
        add_sun(aim(world, target, {}), strength);
        check_sun(bsp);
    }
    sky_pieces(bsp, level, sky);
}

static void warn_light(const light_t &light, const std::string &key, const std::string &value)
{
    logging::print("WARNING: light at [{}]: \"{}\" \"{}\" is out of range or not a number; ignored\n",
        light.origin.value(), key, value);
}

void light_entity(const mbsp_t *bsp, light_t &light)
{
    if (bsp->loadversion->game != &gamedef_kingpin) {
        return;
    }
    // upstream's Quake readings of delay, falloff (and _falloff) and angle do not apply
    light.formula.reset();
    light.falloff.reset();
    light.spotangle.reset();

    float scale = 1;
    for (const auto &[key, value] : *light.epairs) {
        const auto v = numbers(value);
        const bool one = v && v->size() == 1;
        if (key == "_fade") {
            if (one && v->at(0) > 0) {
                light.atten.set_value(v->at(0), settings::source::MAP);
            } else {
                warn_light(light, key, value);
            }
        } else if (key == "_falloff") {
            if (one && (v->at(0) == 0 || v->at(0) == 1 || v->at(0) == 2)) {
                static constexpr light_formula_t formulas[]{LF_LINEAR, LF_INVERSE, LF_INVERSE2};
                const int type = static_cast<int>(v->at(0));
                light.formula.set_value(formulas[type], settings::source::MAP);
                // upstream's inverse formulas are scaled by LF_SCALE and its square
                scale = std::pow(1.f / LF_SCALE, type);
            } else {
                warn_light(light, key, value);
            }
        } else if (key == "_angwait" || key == "_angfade") {
            if (one && v->at(0) >= 0 && v->at(0) <= 2) {
                // 1 is the full cosine, the most upstream's anglescale gives
                if (v->at(0) > 1 && !angle_noted) {
                    angle_noted = true;
                    logging::print("light at [{}]: \"{}\" \"{}\" above 1 is taken as 1 (noted once)\n",
                        light.origin.value(), key, value);
                }
                light.anglescale.set_value(std::min(v->at(0), 1.0), settings::source::MAP);
            } else {
                warn_light(light, key, value);
            }
        } else if (key == "_cone" || key == "cone") {
            if (!one || v->at(0) <= 0 || v->at(0) > 180) {
                warn_light(light, key, value);
                light.cone.reset();
            }
        } else if (key == "_spotangle") {
            if (v && (v->size() == 2 || v->size() == 3)) {
                light.mangle.set_value(
                    {static_cast<float>(v->at(0)), static_cast<float>(v->at(1)), 0.f}, settings::source::MAP);
            } else {
                warn_light(light, key, value);
            }
        } else if (key == "_spotvector" || key == "_spotpoint") {
            std::optional<qvec3f> mangle;
            if (v && v->size() == 3) {
                const qvec3d point{v->at(0), v->at(1), v->at(2)};
                mangle = mangle_toward(key == "_spotvector" ? point : point - qvec3d(light.origin.value()));
            }
            if (mangle) {
                light.mangle.set_value(*mangle, settings::source::MAP);
            } else {
                warn_light(light, key, value);
            }
        }
    }
    if (scale != 1) {
        light.light.set_value(light.light.value() * scale, settings::source::MAP);
    }
    // the colour is a hue, its brightest channel full, so any grey is no colour (observed from the original tools'
    // output)
    if (light.color.get_source() == settings::source::MAP) {
        const qvec3f c = light.color.value();
        const float most = qv::max(c);
        if (std::isfinite(qv::length(c)) && most > 0 &&
            std::all_of(c.begin(), c.end(), [](float x) { return x >= 0; })) {
            light.color.set_value(c / most, settings::source::MAP);
        } else {
            for (const auto &[key, value] : *light.epairs) {
                if (light.find_setting(key) == &light.color) {
                    warn_light(light, key, value);
                }
            }
            light.color.reset();
        }
    }
    // upstream divides a light among the copies _deviance makes (16 when _samples is 0) for its other formulas only.
    // A linear light given the distance where it reaches 0 as falloff falls along the same line,
    // light * (1 - dist / falloff), and then divides exactly
    const int32_t copies = light.samples.value() == 0 ? 16 : light.samples.value();
    if (light.getFormula() == LF_LINEAR && !light.sun.value() && light.deviance.value() > 0 && copies > 1) {
        const float slope = light_options.scaledist.value() * (light.atten.value() > 0 ? light.atten.value() : 1.f);
        if (slope > 0) {
            light.falloff.set_value(std::abs(light.light.value()) / slope, settings::source::MAP);
        }
        light.light.set_value(light.light.value() / copies, settings::source::MAP);
    }
    if (light.sun.value()) {
        check_sun(bsp);
    }
}

bool parses_escapes(const mbsp_t *bsp)
{
    // the original light leaves the entity text unchanged (observed from the original tools' output)
    return bsp->loadversion->game != &gamedef_kingpin;
}
} // namespace kingpin
