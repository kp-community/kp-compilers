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

#include <qbsp/kpc_qbsp.hh>

#include <qbsp/qbsp.hh>
#include <common/bspfile.hh>
#include <common/cmdlib.hh>
#include <common/fs.hh>
#include <common/gamedef_kingpin.hh>
#include <common/log.hh>
#include <common/openlevel.hh>
#include <common/settings.hh>

#include <algorithm>
#include <cmath>
#include <system_error>

static mbsp_t load_generic(fs::path bsp)
{
    bspdata_t bspdata;
    LoadBSPFile(bsp, &bspdata);
    ConvertBSPFormat(&bspdata, &bspver_generic);
    return std::move(std::get<mbsp_t>(bspdata.bsp));
}

// the entity with brush model *model in entity text, by class name
static std::string model_entity(const std::string &entities, size_t model)
{
    const std::string name = fmt::format("model *{}", model);
    const size_t key = entities.find(fmt::format("\"model\" \"*{}\"", model));
    if (key == std::string::npos) {
        return name;
    }
    const size_t start = entities.rfind('{', key);
    const size_t end = entities.find('}', key);
    const std::string classname = "\"classname\" \"";
    const size_t value = entities.find(classname, start == std::string::npos ? 0 : start);
    if (value == std::string::npos || value > end) {
        return name;
    }
    const size_t first = value + classname.size();
    return fmt::format("{} ({})", entities.substr(first, entities.find('"', first) - first), name);
}

// the brush entities of the .map, compiled, must be the ones the existing .bsp was compiled with: as many, and each
// model within 2 units per axis of the existing one (which also takes a .bsp another compiler wrote)
static void check_models(const mbsp_t &compiled, const mbsp_t &existing, const fs::path &bsp)
{
    const size_t common = std::min(compiled.dmodels.size(), existing.dmodels.size());
    for (size_t i = 1; i < common; i++) {
        const dmodelh2_t &a = compiled.dmodels[i];
        const dmodelh2_t &b = existing.dmodels[i];
        for (int axis = 0; axis < 3; axis++) {
            if (!(std::fabs(a.mins[axis] - b.mins[axis]) <= 2 && std::fabs(a.maxs[axis] - b.maxs[axis]) <= 2)) {
                FError("{} spans {} to {} in the .map but {} to {} in {}: the brush entities changed; compile the "
                       "map without -onlyents",
                    model_entity(compiled.dentdata, i), a.mins, a.maxs, b.mins, b.maxs, bsp);
            }
        }
    }
    if (compiled.dmodels.size() > existing.dmodels.size()) {
        FError("{} is new in the .map ({} has {} brush entities): compile the map without -onlyents",
            model_entity(compiled.dentdata, common), bsp, existing.dmodels.size() - 1);
    }
    if (compiled.dmodels.size() < existing.dmodels.size()) {
        FError("{} of {} is gone from the .map: compile the map without -onlyents",
            model_entity(existing.dentdata, common), bsp);
    }
}

// -onlyents: the map is compiled into a folder beside the .bsp, for its entity text with every brush entity's model;
// the entity lump is replaced in a copy of the .bsp, which checks the file, and the copy takes the .bsp's place once
// the brush entities are known to be the same. The .bsp keeps its format (only a full compile chooses it): -ibsp on a
// QBSP file, -qbsp on an IBSP file, and an IBSP file whose new entity text goes past Kingpin 1.21's limits are refused.
static void update_entity_lump(bool ibsp, bool qbsp)
{
    const fs::path bsp = fs::path(qbsp_options.bsp_path).replace_extension("bsp");
    if (!fs::is_regular_file(bsp)) {
        FError("-onlyents needs {}, compiled from the map", bsp);
    }

    // only a folder this run made is removed
    const fs::path dir = fs::path(bsp).replace_filename(bsp.stem().string() + "-onlyents");
    if (!fs::create_directory(dir)) {
        FError("{} exists: remove it and run -onlyents again", dir);
    }
    struct remove_on_exit
    {
        fs::path dir;
        ~remove_on_exit()
        {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    } cleanup{dir};

    qbsp_options.onlyents.set_value(false, settings::source::COMMANDLINE);
    qbsp_options.bsp_path = dir / bsp.filename();
    // the entity text and the models are the same in either format; QBSP, which no limit stops
    qbsp_options.target_version = &bspver_kp_qbsp;
    ProcessFile();
    const mbsp_t compiled = load_generic(qbsp_options.bsp_path);

    // the copy has the .bsp's own name, which a refusal of the file names
    const fs::path copy = qbsp_options.bsp_path;
    fs::copy_file(bsp, copy, fs::copy_options::overwrite_existing);
    kingpin::replace_entity_lump(copy, compiled.dentdata);
    const mbsp_t existing = load_generic(bsp);
    check_models(compiled, existing, bsp);
    if (existing.loadversion == &bspver_kp_qbsp && ibsp) {
        FError("-ibsp asks for IBSP and {} is QBSP: compile the map without -onlyents", bsp);
    }
    if (existing.loadversion == &bspver_kp && qbsp) {
        FError("-qbsp asks for QBSP and {} is IBSP: compile the map without -onlyents", bsp);
    }
    if (existing.loadversion == &bspver_kp) {
        std::string problems;
        for (const std::string &problem : kingpin::open_level_problems(load_generic(copy))) {
            problems += fmt::format("  {}\n", problem);
        }
        if (!problems.empty()) {
            FError("{} would go past Kingpin 1.21's limits:\n{}compile the map without -onlyents: it is then "
                   "written as QBSP",
                bsp, problems);
        }
    }

    // in one step: a stop before it leaves the .bsp as it was
    fs::rename(copy, bsp);
    qbsp_options.bsp_path = bsp;
    logging::print("Wrote {}\n", bsp);
}

// -detailseal of the compile in progress; kpc_qbsp_main sets it after InitQBSP
static bool detail_seal = false;

namespace kingpin
{
bool seals_map(const contentflags_t &contents)
{
    return contents.seals_map() ||
           (detail_seal && qbsp_options.target_game == &gamedef_kingpin && contents.is_detail_solid());
}
} // namespace kingpin

int kpc_qbsp_main(const std::vector<std::string> &args)
{
    // Kingpin's format switches, registered into upstream's settings on the first run; InitQBSP resets them
    static const settings::setting_group kingpin_format{
        "Kingpin map format", 0, settings::expected_source::commandline};
    static settings::setting_bool ibsp{&qbsp_options, "ibsp", false, &kingpin_format,
        "stop instead of writing QBSP when the map goes past Kingpin 1.21's limits; the same as -noallowupgrade"};
    static settings::setting_bool qbsp{
        &qbsp_options, "qbsp", false, &kingpin_format, "write QBSP even when the map fits Kingpin 1.21's limits"};
    // Kingpin's map rules, registered and reset as the format switches are
    static const settings::setting_group kingpin_rules{"Kingpin map rules", 3, settings::expected_source::commandline};
    static settings::setting_bool detailseal{&qbsp_options, "detailseal", true, &kingpin_rules,
        "detail solid brushes seal the map against leaks, as the original compiler does; they still split nothing for "
        "vis"};

    std::vector<std::string> all = kingpin::default_args("kpc-bsp");
    all.insert(all.begin(), "kpc-bsp");
    all.insert(all.end(), args.begin(), args.end());
    InitQBSP(all);

    // -qbism, -bsp2 and the like stop in InitQBSP (two targets); -hexen2 and a target turned off stop here
    if (qbsp_options.target_version != &bspver_q2) {
        FError("kpc-bsp writes Kingpin maps only, not {}", *qbsp_options.target_version);
    }
    // the game-dependent settings InitQBSP made are Quake II's, which Kingpin shares
    qbsp_options.target_version = &bspver_kp;
    qbsp_options.target_game = &gamedef_kingpin;
    detail_seal = detailseal.value();
    // IBSP while the map is open to Kingpin 1.21, else QBSP (WriteBSPFile decides) or, with -ibsp, a stop
    if (ibsp.value() && qbsp.value()) {
        FError("-ibsp and -qbsp ask for different formats");
    }
    if (ibsp.value()) {
        qbsp_options.allow_upgrade.set_value(false, settings::source::COMMANDLINE);
    }
    if (qbsp.value()) {
        qbsp_options.target_version = &bspver_kp_qbsp;
    }

    auto start = I_FloatTime();
    if (qbsp_options.onlyents.value()) {
        update_entity_lump(ibsp.value(), qbsp.value());
    } else {
        ProcessFile();
    }
    auto end = I_FloatTime();

    logging::print("\n{:.3} seconds elapsed\n", (end - start));

    logging::close();

    return 0;
}
