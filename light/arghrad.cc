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

#include <light/arghrad.hh>

#include <light/light.hh>
#include <common/bspfile.hh>
#include <common/bsputils.hh>
#include <common/cmdlib.hh>
#include <common/gamedef_kingpin.hh>
#include <common/imglib.hh>
#include <common/log.hh>
#include <common/openlevel.hh>
#include <common/settings.hh>

#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>

namespace
{
// Kingpin's light defaults. The values marked "calibrated" are calibrated against the original tools' output: on
// kp_light_room.map the bounce and surface-light scales with -classic (the floor, wall and ceiling means of the room's
// two lights; the floor under a ceiling patch of value 1,000 and 10,000) and the dirt scale so that the defaults' means
// stay within about 25% of the original's; the sky's scale with -classic on an open room under a whole sky ceiling of
// value 100 (the floor and a wall band).
// the original light's lights shine with the full cosine of the angle of incidence (observed from the original
// tools' output)
constexpr float default_anglescale = 1.f;
constexpr int32_t default_extra = 2;
constexpr int32_t default_bounces = 8;
constexpr float default_bouncescale = 0.7f; // calibrated
constexpr float default_bouncecolorscale = 0.5f;
constexpr float default_dirtscale = 0.5f; // calibrated
constexpr float default_dirtdepth = 128.f;
constexpr float default_dirtangle = 88.f;
constexpr float default_surflightscale = 0.115f; // calibrated
constexpr float default_surflightskyscale = 0.182f; // calibrated
// the brightest luxel byte
constexpr float default_max_luxel = 196.f;
// upstream's maxlight clamps at twice its value in luxel bytes (write.cc), its Quake II minlight adds 128 per unit
// (ltface.cc)
constexpr float maxlight_per_luxel = 0.5f;
constexpr float minlight_per_luxel = 1.f / 128.f;
// the original light's options count in units of 128 luxel bytes, their "a" forms in luxel bytes, and every minimum
// adds (observed from the original tools' output)
constexpr float luxels_per_unit = 128.f;

// the options Kingpin's own switches set; afresh on every kpc_light_main call
struct light_switches_t
{
    bool classic = false;
    bool noextra = false;
};
light_switches_t switches;

// whether this run's sun has been checked against the sky faces
bool sun_checked = false;

enum class argument_t
{
    none,
    number,
    folder
};

enum class note_t
{
    none,
    // the original light's output changed with it
    warning,
    // it did nothing visible in the original light either
    plain
};

// one of the original light's options, or Kingpin's own: what kpc-light makes of it
struct option_t
{
    std::string_view name;
    argument_t argument;
    // upstream's arguments it becomes; "#" is the option's argument (times scale, for a number)
    std::vector<std::string_view> becomes;
    note_t note = note_t::none;
    bool light_switches_t::*sets = nullptr;
    float scale = 1.f;
    // 0 refused: upstream's 0 means no clamp at all
    bool above_zero = false;
};

const std::vector<option_t> &options()
{
    static const std::vector<option_t> table{
        {"-classic", argument_t::none, {}, note_t::none, &light_switches_t::classic},
        {"-noextra", argument_t::none, {}, note_t::none, &light_switches_t::noextra},
        {"-nocurve", argument_t::none, {"-phong", "0"}},
        {"-chop", argument_t::number, {"-bouncelightsubdivision", "#"}},
        {"-ambient", argument_t::number, {"-minlight", "#", "-addmin", "1"}, note_t::none, nullptr,
            luxels_per_unit * minlight_per_luxel},
        {"-ambienta", argument_t::number, {"-minlight", "#", "-addmin", "1"}, note_t::none, nullptr,
            minlight_per_luxel},
        {"-minlight", argument_t::number, {"-minlight", "#", "-addmin", "1"}, note_t::none, nullptr,
            luxels_per_unit * minlight_per_luxel},
        {"-minlighta", argument_t::number, {"-minlight", "#", "-addmin", "1"}, note_t::none, nullptr,
            minlight_per_luxel},
        {"-maxlight", argument_t::number, {"-maxlight", "#"}, note_t::none, nullptr,
            luxels_per_unit * maxlight_per_luxel, true},
        {"-maxlighta", argument_t::number, {"-maxlight", "#"}, note_t::none, nullptr, maxlight_per_luxel, true},
        {"-gamedir", argument_t::folder, {"-basedir", "#"}},
        {"-moddir", argument_t::folder, {"-gamedir", "#"}},
        {"-nominlimit", argument_t::none, {}, note_t::plain},
        {"-nostopbleed", argument_t::none, {}, note_t::plain},
        {"-nosplotchfix", argument_t::none, {}, note_t::plain},
        {"-chopsky", argument_t::number, {}, note_t::warning},
        {"-chopwarp", argument_t::number, {}, note_t::plain},
        {"-chopcurve", argument_t::number, {}, note_t::plain},
        {"-nocoloru", argument_t::none, {}, note_t::plain},
        {"-dump", argument_t::none, {}, note_t::plain},
        {"-glview", argument_t::none, {}, note_t::plain},
        {"-nopvs", argument_t::none, {}, note_t::plain},
        {"-nocolor", argument_t::none, {}, note_t::warning},
        {"-scale", argument_t::number, {}, note_t::warning},
        {"-direct", argument_t::number, {}, note_t::warning},
        {"-entity", argument_t::number, {}, note_t::warning},
        {"-onlybounce", argument_t::none, {}, note_t::warning},
        {"-nobmodlight", argument_t::none, {}, note_t::warning},
    };
    return table;
}

const option_t *find_option(std::string_view name)
{
    for (const option_t &option : options()) {
        if (option.name == name) {
            return &option;
        }
    }
    return nullptr;
}

// the largest number an option takes
constexpr double max_option_number = 65536;

// the option's argument as upstream takes it; a number that does not parse, is negative or is above
// max_option_number is refused, and 0 for an option above_zero
std::string option_argument(const option_t &option, const std::string &text)
{
    if (option.argument == argument_t::folder) {
        return text;
    }
    char *end = nullptr;
    const double number = std::strtod(text.c_str(), &end);
    if (text.empty() || *end != '\0' || !(number >= 0 && number <= max_option_number)) {
        FError("{} needs a number from 0 to {}, not \"{}\"", option.name, max_option_number, text);
    }
    if (option.above_zero && number == 0) {
        FError("{} needs a number above 0, not \"{}\"", option.name, text);
    }
    return option.scale == 1.f ? text : fmt::format("{}", number * option.scale);
}

// colour scaled so that its brightest channel is 255, rounded; white for a colour with no channel above 0
qvec3b hue(const qvec3f &colour)
{
    const float brightest = qv::max(colour);
    if (!(brightest > 0)) {
        return {255, 255, 255};
    }
    qvec3b scaled;
    for (int i = 0; i < 3; i++) {
        scaled[i] = uint8_t(std::lround(std::clamp(colour[i] / brightest, 0.f, 1.f) * 255.f));
    }
    return scaled;
}

// light's .bsp at bsp_path given kingpin::flat_lightmaps and then kingpin::append_lighting_margin, written again when
// either changed it; the flat count, when a face got one, is appended to light's log, log_path as logging::init takes
// it. Its checks and load are settle_format's, which follows, and a file that would grow past what settle_format reads
// is left as light wrote it, with a warning.
void write_lighting_additions(const fs::path &bsp_path, const fs::path &log_path)
{
    kingpin::check_bsp_file(bsp_path);
    fs::path path = bsp_path;
    bspdata_t bspdata;
    LoadBSPFile(path, &bspdata);
    ConvertBSPFormat(&bspdata, &bspver_generic);
    mbsp_t &bsp = std::get<mbsp_t>(bspdata.bsp);
    const size_t lighting = bsp.dlightdata.size();
    const size_t count = kingpin::flat_lightmaps(bsp);
    if (!kingpin::append_lighting_margin(bsp) && count == 0) {
        return;
    }
    // the file grows by the lightmaps, the margin and at most 3 bytes of the lump's padding
    std::error_code error;
    const uintmax_t size = fs::file_size(bsp_path, error);
    const bool fits = !error && size + (bsp.dlightdata.size() - lighting) + 3 <= uintmax_t(INT32_MAX);
    // light closed its log: a line to say is appended to it
    const bool says = count != 0 || !fits;
    if (says) {
        light_options.logappend.set_value(true, settings::source::COMMANDLINE);
        logging::init(log_path, light_options);
    }
    if (!fits) {
        const std::string flat =
            count == 0 ? std::string()
                       : fmt::format("{} faces with texture axes light cannot use keep no lightmap and ", count);
        logging::print("WARNING: {}the lighting keeps no margin: the file would pass {} bytes\n", flat, INT32_MAX);
    } else {
        // the lightmaps and their offsets fit the format the file was loaded from
        Q_assert(ConvertBSPFormat(&bspdata, bspdata.loadversion));
        WriteBSPFile(bsp_path, &bspdata);
        if (count != 0) {
            logging::print("{} faces with texture axes light cannot use have a flat lightmap in the tone of the lit "
                           "faces beside them\n",
                count);
        }
    }
    if (says) {
        logging::close();
    }
}
} // namespace

int kpc_light_main(const std::vector<std::string> &args)
{
    // registered into upstream's settings, which light_main resets
    static const settings::setting_group kingpin_format{
        "Kingpin map format", 0, settings::expected_source::commandline};
    static settings::setting_bool ibsp{&light_options, "ibsp", false, &kingpin_format,
        "stop instead of rewriting the map as QBSP when its entity text goes past Kingpin 1.21's limits"};

    switches = {};
    std::set<std::string_view> noted;
    std::vector<std::string> all = kingpin::default_args("kpc-light");
    all.insert(all.begin(), "kpc-light");
    for (size_t i = 0; i < args.size(); i++) {
        const option_t *option = find_option(args[i]);
        if (!option) {
            all.push_back(args[i]);
            continue;
        }
        std::string argument;
        if (option->argument != argument_t::none) {
            if (i + 1 == args.size()) {
                FError("{} needs {}", option->name, option->argument == argument_t::number ? "a number" : "a folder");
            }
            argument = option_argument(*option, args[++i]);
        }
        if (option->sets) {
            switches.*(option->sets) = true;
        }
        for (std::string_view token : option->becomes) {
            all.emplace_back(token == "#" ? std::string_view(argument) : token);
        }
        if (option->note != note_t::none && noted.insert(option->name).second) {
            logging::print(
                "{}{} has no effect in kpc-light\n", option->note == note_t::warning ? "WARNING: " : "", option->name);
        }
    }
    const int result = light_main(all);
    if (result == 0 && !light_options.litonly.value()) {
        const fs::path &source = light_options.sourceMap;
        const fs::path bsp = fs::path(source).replace_extension("bsp");
        const fs::path log =
            fs::path(source).replace_filename(source.stem().string() + "-light").replace_extension("log");
        if (!light_options.onlyents.value()) {
            write_lighting_additions(bsp, log);
        }
        // the entity text light rewrites, the flat lightmaps and the lighting's margin can grow the file: an IBSP file
        // no longer open to Kingpin 1.21 becomes QBSP
        kingpin::settle_format(bsp, !ibsp.value(), log, light_options);
    }
    return result;
}

namespace kingpin
{
bool lit_sky_face(const mbsp_t *bsp)
{
    for (const mface_t &face : bsp->dfaces) {
        if (lit_sky(Face_Texinfo(bsp, &face))) {
            return true;
        }
    }
    return false;
}

void light_defaults(const mbsp_t *bsp)
{
    if (bsp->loadversion->game != &gamedef_kingpin) {
        return;
    }
    constexpr settings::source game = settings::source::GAME_TARGET;
    const bool classic = switches.classic;
    if (!classic && !switches.noextra) {
        light_options.extra.set_value(default_extra, game);
    }
    light_options.global_anglescale.set_value(default_anglescale, game);
    light_options.bounce.set_value(default_bounces, game);
    light_options.bouncescale.set_value(default_bouncescale, game);
    light_options.bouncecolorscale.set_value(classic ? 0.f : default_bouncecolorscale, game);
    light_options.bouncestyled.set_value(!classic, game);
    light_options.dirt.set_value(!classic, game);
    light_options.dirtmode.set_value(0.f, game);
    light_options.dirtscale.set_value(default_dirtscale, game);
    light_options.dirtdepth.set_value(default_dirtdepth, game);
    light_options.dirtangle.set_value(default_dirtangle, game);
    // ambient light adds the same everywhere, corners included (observed from the original tools' output)
    light_options.minlight_dirt.set_value(false, game);
    light_options.surflightscale.set_value(default_surflightscale, game);
    light_options.surflightskyscale.set_value(default_surflightskyscale, game);
    light_options.maxlight.set_value(default_max_luxel * maxlight_per_luxel, game);

    // A surface light (LIGHT with a value) lights at its value in its texture's hue; under -classic it is white, as the
    // original light's are whatever the texture, and gets no floor of its own. A lit sky face with a sky colour
    // (_sun_surface, -sky_surface) takes the hue of that colour times its texture's (-classic: the colour's); the
    // colour's size never scales the light. A texture that is not found lights white, and its faces bounce neutral
    // grey (the grey also greys a _surface template that matches it). A .texinfo file's colour wins.
    const qvec3f &sky_colour = light_options.sky_surface.value();
    bool sky_tint = light_options.sky_surface.is_changed() && qv::max(sky_colour) > 0;
    for (const float channel : sky_colour) {
        sky_tint = sky_tint && std::isfinite(channel) && channel >= 0;
    }
    std::set<std::string, case_insensitive_less> missing;
    for (size_t i = 0; i < bsp->texinfo.size() && i < extended_texinfo_flags.size(); i++) {
        const mtexinfo_t &texinfo = bsp->texinfo[i];
        const img::texture *texture = img::find(texinfo.texturename);
        const bool found = texture && (!texture->pixels.empty() || texture->meta.color_override);
        if (!found) {
            missing.insert(texinfo.texturename);
        }
        surfflags_t &flags = extended_texinfo_flags[i];
        if (!(texinfo.flags.native_q2 & Q2_SURF_LIGHT) || texinfo.value == 0) {
            if (!found && !flags.surflight_color) {
                flags.surflight_color = qvec3b{127, 127, 127};
            }
            continue;
        }
        if (classic && !flags.surflight_minlight_scale) {
            flags.surflight_minlight_scale = 0.f;
        }
        if (flags.surflight_color) {
            continue;
        }
        const qvec3f base = classic || !found ? qvec3f{255, 255, 255} : qvec3f(texture->averageColor);
        if (sky_tint && lit_sky(&texinfo)) {
            const qvec3f tinted = base * sky_colour;
            flags.surflight_color = hue(qv::max(tinted) > 0 ? tinted : sky_colour);
        } else {
            flags.surflight_color = hue(base);
        }
    }
    if (!missing.empty()) {
        logging::print(
            "WARNING: {} textures not found: their surface lights are white and they bounce grey\n", missing.size());
    }

    sun_checked = false;
    if (light_options.sunlight.value() != 0 || light_options.sun2.value() != 0 ||
        light_options.sunlight2.value() != 0 || light_options.sunlight3.value() != 0) {
        check_sun(bsp);
    }
    lightmap_defaults(bsp);
}

void check_sun(const mbsp_t *bsp)
{
    if (!sun_checked) {
        sun_checked = true;
        if (!lit_sky_face(bsp)) {
            logging::print("WARNING: the sun keys light nothing: no sky face has LIGHT and a value\n");
        }
    }
}

int32_t alphatest_flag(const mbsp_t *bsp)
{
    return bsp->loadversion->game == &gamedef_kingpin ? int32_t(KP_SURF_ALPHA) : int32_t(Q2_SURF_ALPHATEST);
}

bool sky_needs_light(const mbsp_t *bsp)
{
    return bsp->loadversion->game == &gamedef_kingpin || light_options.arghradcompat.value();
}
} // namespace kingpin
