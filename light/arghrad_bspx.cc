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
// the option, and its bounds.

#include <light/arghrad.hh>

#include <light/entities.hh>
#include <light/light.hh>

#include <common/bspfile.hh>
#include <common/gamedef_kingpin.hh>
#include <common/log.hh>

#include <cmath>
#include <locale>
#include <map>
#include <optional>
#include <sstream>

namespace
{
// the smallest luxel size: a 4-unit luxel gives a face 16 times the luxels of its 16-unit lightmap, as much compile
// time and memory as a map should take
constexpr double min_luxel_size = 4;
// the largest: faces are subdivided at 240 texels, so nothing gets coarser above 128 units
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
} // namespace

namespace kingpin
{
void lightmap_defaults(const mbsp_t *bsp)
{
    if (bsp->loadversion->game != &gamedef_kingpin) {
        return;
    }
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
