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

// Kingpin's fine lightmaps (upstream's DECOUPLED_LM): the luxel size from the worldspawn key _world_units_per_luxel or
// the option, and its bounds; and the options that would leave a face without its 16-unit lightmap, refused.

#include <light/arghrad.hh>

#include <light/entities.hh>
#include <light/light.hh>

#include <common/bspfile.hh>
#include <common/gamedef_kingpin.hh>
#include <common/log.hh>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <locale>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <vector>

namespace
{
// the smallest luxel size: a 4-unit luxel gives a face 16 times the luxels of its 16-unit lightmap, as much compile
// time and memory as a map should take
constexpr double min_luxel_size = 4;
// the largest: faces are subdivided at 240 texels, so little gets coarser above it (a 240-unit face has 3 luxels at
// 128 units, 2 at 256)
constexpr double max_luxel_size = 128;
// the map's luxel size when only faces carry one (upstream's light uses a face's own size only beside a map-wide
// one): the 16-unit lightmap's
constexpr float whole_map_luxel_size = 16.f;

bool valid_luxel_size(double size)
{
    return std::isfinite(size) && size >= min_luxel_size && size <= max_luxel_size;
}

// the number value holds, if it is one finite number and nothing else
std::optional<double> number(const std::string &value)
{
    std::istringstream in(value);
    in.imbue(std::locale::classic());
    double v;
    if (!(in >> v) || !(in >> std::ws).eof() || !std::isfinite(v)) {
        return std::nullopt;
    }
    return v;
}

// the most styles a face record holds
constexpr int32_t max_face_styles = 4;

// Kingpin's engines read each lit face's 16-unit lightmap at its lightofs. The options that write another lightmap
// there, or none, are refused on the command line; a worldspawn key that sets one is ignored with a warning (the
// function options lit2 and bspxonly keep no source: their worldspawn key wins over the option)
void keep_16_unit_lightmaps()
{
    settings::setting_base *const options[] = {&light_options.lightmap_scale, &light_options.lmshift,
        &light_options.novanilla, &light_options.bspxonly, &light_options.lit2, &light_options.facestyles};
    entdict_t &world = WorldEnt();
    std::vector<std::string> keys;
    for (const auto &[key, value] : world) {
        if (std::ranges::find(options, light_options.find_setting(key)) != std::end(options)) {
            keys.push_back(key);
        }
    }
    std::set<const settings::setting_base *> from_map;
    for (const std::string &key : keys) {
        logging::print("WARNING: worldspawn \"{}\" ignored: Kingpin reads a 16-unit lightmap at each face\n", key);
        from_map.insert(light_options.find_setting(key));
        // light reads the lightmap scale from the worldspawn itself
        if (light_options.find_setting(key) == &light_options.lightmap_scale) {
            world.remove(key);
        }
    }
    for (settings::setting_base *option : options) {
        if (option->get_source() == settings::source::MAP) {
            option->reset();
        }
    }
    if (from_map.contains(&light_options.lit2)) {
        light_options.write_litfile &= ~bitflags<lightfile_t>(lightfile_t::lit2);
    }
    if (from_map.contains(&light_options.bspxonly)) {
        light_options.write_litfile &= ~bitflags<lightfile_t>(lightfile_t::bspx);
        light_options.write_luxfile &= ~bitflags<luxfile_t>(luxfile_t::bspx);
    }

    constexpr settings::source command_line = settings::source::COMMANDLINE;
    const char *refused = nullptr;
    if (light_options.lightmap_scale.get_source() == command_line) {
        refused = "-lightmap_scale";
    } else if (light_options.lmshift.get_source() == command_line) {
        refused = "-lmshift";
    } else if (light_options.novanilla.get_source() == command_line) {
        refused = "-novanilla (or -bspxonly)";
    } else if (light_options.write_litfile & lightfile_t::lit2) {
        refused = "-lit2";
    } else if (light_options.facestyles.get_source() == command_line &&
               light_options.facestyles.value() > max_face_styles) {
        refused = "-facestyles above 4";
    }
    if (refused) {
        FError("{} is refused: Kingpin reads a 16-unit lightmap at each face", refused);
    }
}
} // namespace

namespace kingpin
{
void lightmap_defaults(const mbsp_t *bsp)
{
    if (bsp->loadversion->game != &gamedef_kingpin) {
        return;
    }
    keep_16_unit_lightmaps();

    constexpr const char *key = "_world_units_per_luxel";
    settings::setting_scalar &size = light_options.world_units_per_luxel;
    if (size.get_source() == settings::source::COMMANDLINE) {
        if (!valid_luxel_size(size.value())) {
            FError("-world_units_per_luxel needs a size from {} to {} units, not {}", min_luxel_size, max_luxel_size,
                size.value());
        }
    } else if (size.get_source() == settings::source::MAP) {
        // read again, strictly
        size.reset();
    }
    const entdict_t &world = WorldEnt();
    for (const auto &[name, value] : world) {
        if (name != key && light_options.find_setting(name) == &size) {
            logging::print("WARNING: worldspawn \"{}\" ignored: the key is \"{}\"\n", name, key);
        }
    }

    if (world.has(key)) {
        // kpc-bsp's copy of the worldspawn size on the faces is taken off: they take the map-wide size, an option's
        // included
        const float copied = static_cast<float>(world.get_float(key));
        for (surfflags_t &flags : extended_texinfo_flags) {
            if (flags.world_units_per_luxel == copied) {
                flags.world_units_per_luxel.reset();
            }
        }
        const std::string &value = world.get(key);
        if (const auto v = number(value); v && valid_luxel_size(*v)) {
            if (!size.is_changed()) {
                size.set_value(static_cast<float>(*v), settings::source::MAP);
            }
        } else {
            logging::print("WARNING: worldspawn \"{}\" \"{}\" is not a size from {} to {} units; ignored\n", key, value,
                min_luxel_size, max_luxel_size);
        }
    }

    // a face's own size out of bounds: the map's is used, with one warning per value and its count of faces
    std::map<std::string, size_t> refused;
    size_t carried = 0;
    for (const mface_t &face : bsp->dfaces) {
        if (face.texinfo < 0 || size_t(face.texinfo) >= extended_texinfo_flags.size()) {
            continue;
        }
        const std::optional<float> &own = extended_texinfo_flags[face.texinfo].world_units_per_luxel;
        if (own && valid_luxel_size(*own)) {
            carried++;
        } else if (own) {
            refused[fmt::format("{}", *own)]++;
        }
    }
    for (surfflags_t &flags : extended_texinfo_flags) {
        if (flags.world_units_per_luxel && !valid_luxel_size(*flags.world_units_per_luxel)) {
            flags.world_units_per_luxel.reset();
        }
    }
    for (const auto &[value, count] : refused) {
        logging::print("WARNING: \"{}\" \"{}\" on {} faces is not a size from {} to {} units; the map's size is used\n",
            key, value, count, min_luxel_size, max_luxel_size);
    }

    if (!size.is_changed() && carried != 0) {
        size.set_value(whole_map_luxel_size, settings::source::GAME_TARGET);
        logging::print(
            "fine lightmaps for the whole map at {} units: {} faces carry a size\n", whole_map_luxel_size, carried);
    }
}
} // namespace kingpin
