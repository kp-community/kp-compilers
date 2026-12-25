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
// | light, _light, _color, style, origin (light)     | the same as upstream's                                       |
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
// | _sun_surface, _sky_surface (worldspawn)          | upstream's red green blue form; other forms noted, ignored   |
// | _sun_ambient (worldspawn)                        | a flat level, the key's value in luxel bytes, on what sees a |
// |                                                  |   lit sky face, in place of the sky faces' own light; number |
// |                                                  |   or red green blue                                          |
// | _sky_ambient (worldspawn)                        | noted, ignored                                               |
// | _sun, _sun_target (worldspawn)                   | the sun straight down, whatever the value; direction keys    |
// |                                                  |   beside it are ignored with a note                          |
// | _sun_angle, _sun_mangle, _sun_vector             | the sun along that direction, without a target key           |
// |   (worldspawn)                                   |                                                              |
// | _sun_light (worldspawn)                          | the sun's strength; absent or 0: 200. No sun without a       |
// |                                                  |   target or a direction key                                  |
// | _sun2, _sun2_target (worldspawn)                 | the second sun straight down, as _sun; never a brightness    |
// | sun2_mangle, _sun2_angle, _sun2_vector           | the second sun along that direction, without a target key    |
// |   (worldspawn)                                   |                                                              |
// | sun2, _sun2_light (worldspawn)                   | the second sun's strength, as _sun_light                     |
// | sun2_color, _sun2_color (worldspawn)             | upstream's second sun's colour                               |
// | _sun3, _sun4, _sun3_target, _sun4_target         | each adds 200 to a second sun that is straight down or       |
// |   (worldspawn)                                   |   absent (which it makes straight down) and not coloured;    |
// |                                                  |   otherwise ignored with a warning                           |
// | a sun's strength or direction on the command     | wins over these keys, as over any map key                    |
// |   line                                           |                                                              |
// | dist, range, gamma, anglescale, maxlight, dirt,  | the same as upstream's                                       |
// |   bounce, phong (worldspawn)                     |                                                              |

#include <light/arghrad.hh>

#include <light/entities.hh>
#include <light/light.hh>

#include <common/bspfile.hh>
#include <common/gamedef_kingpin.hh>
#include <common/log.hh>

#include <algorithm>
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
    "_sun2_vector", "_sun3", "_sun4", "_sun3_target", "_sun4_target", "classname"};
// the worldspawn keys that each cast one more sun, straight down at the default strength (observed from the original
// tools' output)
static const std::set<std::string> further_suns{"_sun3", "_sun4", "_sun3_target", "_sun4_target"};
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

// the mangle (yaw pitch roll) pointing along v, if v is not zero
static std::optional<qvec3f> mangle_toward(const qvec3d &v)
{
    if (qv::length(v) == 0) {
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
                    !further_suns.contains(key))) {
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

// the setting back to its default when the map set it; a value from the command line stays
static void reset_map_value(settings::setting_base &setting)
{
    if (setting.get_source() == settings::source::MAP) {
        setting.reset();
    }
}

// the sun target casts shines straight down, whatever target names; the note names the keys beside it that set
// direction (upstream's names and extra), which are ignored (observed from the original tools' output)
static void aim_down(const entdict_t &world, const std::string &target, settings::setting_mangle &direction,
    std::initializer_list<std::string_view> extra)
{
    std::string ignored;
    for (const auto &[key, value] : world) {
        if (light_options.find_setting(key) == &direction ||
            std::find(extra.begin(), extra.end(), key) != extra.end()) {
            ignored += " \"" + key + "\"";
        }
    }
    direction.set_value({0, -90, 0}, settings::source::MAP);
    logging::print("worldspawn \"{}\" casts a sun straight down, whatever it names; aim a sun with a direction key "
                   "without it{}\n",
        target, ignored.empty() ? "" : "; ignored beside it:" + ignored);
}

// a sun shines only with a target key (the first of targets present), which aims it straight down, or a direction
// key; without its strength, or with 0 there, it has the default strength (observed from the original tools'
// output). Returns whether it shines
static bool cast_sun(const entdict_t &world, std::initializer_list<const char *> targets,
    settings::setting_mangle &direction, std::initializer_list<std::string_view> extra,
    settings::setting_scalar &strength)
{
    const auto target = std::find_if(targets.begin(), targets.end(), [&](const char *key) { return world.has(key); });
    if (target != targets.end()) {
        aim_down(world, *target, direction, extra);
    } else if (!direction.is_changed()) {
        // upstream's straight-down default does not apply
        reset_map_value(strength);
        return false;
    }
    if (strength.get_source() != settings::source::COMMANDLINE && strength.value() == 0) {
        strength.set_value(default_sun_light, settings::source::MAP);
    }
    return true;
}

void light_worldspawn(const mbsp_t *bsp)
{
    if (bsp->loadversion->game != &gamedef_kingpin) {
        return;
    }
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
            if (const auto v = numbers(value); v && v->size() == 1) {
                light_options.sun2.set_value(v->at(0), settings::source::MAP);
            } else {
                warn_worldspawn(key, value);
            }
        } else if (key == "_sun2_angle") {
            if (light_options.set_setting("sun2_mangle", value, settings::source::MAP) !=
                settings::setting_error::NONE) {
                warn_worldspawn(key, value);
            }
        } else if (key == "_sun_surface" || key == "_sky_surface") {
            if (const auto v = numbers(value); !v || v->size() != 3) {
                logging::print(
                    "key \"{}\" \"{}\" on worldspawn is not supported yet in that form; ignored\n", key, value);
                reset_map_value(light_options.sky_surface);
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

    cast_sun(world, {"_sun", "_sun_target"}, light_options.sunvec, {"_sun_vector"}, light_options.sunlight);
    const bool second = cast_sun(
        world, {"_sun2", "_sun2_target"}, light_options.sun2vec, {"_sun2_angle", "_sun2_vector"}, light_options.sun2);

    // the further suns are white and straight down: they add to the second sun when it is too, or absent
    std::string further;
    float added = 0;
    for (const auto &[key, value] : world) {
        if (further_suns.contains(key)) {
            further += " \"" + key + "\"";
            added += default_sun_light;
        }
    }
    if (added > 0) {
        if ((!second || world.has("_sun2") || world.has("_sun2_target")) && !light_options.sun2_color.is_changed()) {
            light_options.sun2vec.set_value({0, -90, 0}, settings::source::MAP);
            light_options.sun2.set_value(light_options.sun2.value() + added, settings::source::MAP);
            logging::print(
                "worldspawn{}: each adds a sun straight down at {} to the second sun\n", further, default_sun_light);
        } else {
            logging::print("WARNING: worldspawn{} ignored: a further sun adds only to a second sun that is straight "
                           "down or absent, and not coloured\n",
                further);
        }
    }

    light_defaults(bsp);
    // with _sun_ambient (an all-zero level is no key) the lit sky faces give no light of their own; else each lights
    // at its own value
    const bool ambient = level && *level != qvec3f{};
    sky_pieces(bsp, level, ambient ? std::nullopt : std::optional<float>(0.f));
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
