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

#include <common/openlevel.hh>

#include <common/bspfile_q2.hh>
#include <common/cmdlib.hh>
#include <common/gamedef_kingpin.hh>
#include <common/log.hh>
#include <common/settings.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace kingpin
{
// the most clusters Kingpin 1.21 loads: a leaf's cluster is a signed 16-bit number in an IBSP file
static constexpr size_t max_clusters = 32768;

// the records (bytes for the entity text and the visibility) the IBSP file holds in lump
static size_t ibsp_count(const mbsp_t &bsp, int lump)
{
    switch (lump) {
        case Q2_LUMP_ENTITIES: return bsp.dentdata.size() + 1;
        case Q2_LUMP_PLANES: return bsp.dplanes.size();
        case Q2_LUMP_VERTEXES: return bsp.dvertexes.size();
        case Q2_LUMP_VISIBILITY:
            return bsp.dvis.bit_offsets.empty() ? 0 : bsp.dvis.header_offset() + bsp.dvis.bits.size();
        case Q2_LUMP_NODES: return bsp.dnodes.size();
        case Q2_LUMP_TEXINFO: return bsp.texinfo.size();
        case Q2_LUMP_FACES: return bsp.dfaces.size();
        case Q2_LUMP_LIGHTING: return bsp.dlightdata.size();
        case Q2_LUMP_LEAFS: return bsp.dleafs.size();
        case Q2_LUMP_LEAFFACES: return bsp.dleaffaces.size();
        case Q2_LUMP_LEAFBRUSHES: return bsp.dleafbrushes.size();
        case Q2_LUMP_EDGES: return bsp.dedges.size();
        case Q2_LUMP_SURFEDGES: return bsp.dsurfedges.size();
        case Q2_LUMP_MODELS: return bsp.dmodels.size();
        case Q2_LUMP_BRUSHES: return bsp.dbrushes.size();
        case Q2_LUMP_BRUSHSIDES: return bsp.dbrushsides.size();
        case Q2_LUMP_AREAS: return bsp.dareas.size();
        case Q2_LUMP_AREAPORTALS: return bsp.dareaportals.size();
    }
    FError("no count for lump {}", lump);
}

// an IBSP node or leaf holds its bounds as signed 16-bit numbers: the mins rounded down, the maxs rounded up
static bool outside_ibsp(const qvec3f &mins, const qvec3f &maxs)
{
    for (size_t i = 0; i < 3; i++) {
        if (std::floor(mins[i]) < INT16_MIN || std::ceil(maxs[i]) > INT16_MAX) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> open_level_problems(const mbsp_t &bsp)
{
    std::vector<std::string> problems;
    for (const ibsp_limit_t &limit : ibsp_limits()) {
        const lumpspec_t &spec = bspver_kp.lumps.begin()[limit.lump];
        const size_t count = ibsp_count(bsp, limit.lump);
        if (count > limit.limit) {
            problems.push_back(fmt::format("{}: {} {}{}, more than the {} Kingpin 1.21 loads", limit.name, count,
                spec.size == 1 ? "bytes of " : "", spec.name, limit.limit));
        }
    }
    int32_t last_cluster = -1;
    for (const mleaf_t &leaf : bsp.dleafs) {
        last_cluster = std::max(last_cluster, leaf.cluster);
    }
    const size_t clusters = size_t(int64_t(last_cluster) + 1);
    if (clusters > max_clusters) {
        problems.push_back(fmt::format("clusters: {}, more than the {} Kingpin 1.21 loads", clusters, max_clusters));
    }
    if (std::ranges::any_of(bsp.dnodes, [](const bsp2_dnode_t &node) { return outside_ibsp(node.mins, node.maxs); }) ||
        std::ranges::any_of(bsp.dleafs, [](const mleaf_t &leaf) { return outside_ibsp(leaf.mins, leaf.maxs); })) {
        problems.push_back("bounds: a node or leaf reaches outside the -32768 to 32767 units Kingpin 1.21 loads");
    }
    return problems;
}

// the problems, one indented line each
static std::string problem_lines(const std::vector<std::string> &problems)
{
    std::string lines;
    for (const std::string &problem : problems) {
        lines += fmt::format("  {}\n", problem);
    }
    return lines;
}

// the loud notice that bsp_path, past the limits, is written as QBSP
static void qbsp_notice(const fs::path &bsp_path, const std::vector<std::string> &problems)
{
    const std::string rule(80, '=');
    logging::print("{}\nNOTICE: {} goes past Kingpin 1.21's limits:\n{}Writing {} as QBSP: Community Kingpin loads it, "
                   "Kingpin 1.21 does not. -ibsp stops instead.\n{}\n",
        rule, bsp_path, problem_lines(problems), bsp_path, rule);
}

const bspversion_t *write_version(const mbsp_t &bsp, const fs::path &bsp_path, bool allow_qbsp)
{
    const std::vector<std::string> problems = open_level_problems(bsp);
    if (problems.empty()) {
        return &bspver_kp;
    }
    if (!allow_qbsp) {
        FError("{} goes past Kingpin 1.21's limits and -ibsp asks for IBSP:\n{}", bsp_path, problem_lines(problems));
    }
    qbsp_notice(bsp_path, problems);
    return &bspver_kp_qbsp;
}

void settle_format(
    const fs::path &bsp_path, bool allow_qbsp, const fs::path &log_path, settings::common_settings &log_settings)
{
    check_bsp_file(bsp_path);
    fs::path path = bsp_path;
    bspdata_t bspdata;
    LoadBSPFile(path, &bspdata);
    if (bspdata.version != &bspver_kp) {
        return;
    }
    ConvertBSPFormat(&bspdata, &bspver_generic);
    const mbsp_t &bsp = std::get<mbsp_t>(bspdata.bsp);
    const std::vector<std::string> problems = open_level_problems(bsp);
    if (problems.empty()) {
        return;
    }
    // the program closed its log: the notice, or the stop, is appended to it
    log_settings.logappend.set_value(true, settings::source::COMMANDLINE);
    logging::init(log_path, log_settings);
    if (!allow_qbsp) {
        FError("{} was written as IBSP and goes past Kingpin 1.21's limits, and -ibsp asks for IBSP:\n{}", bsp_path,
            problem_lines(problems));
    }
    qbsp_notice(bsp_path, problems);
    Q_assert(ConvertBSPFormat(&bspdata, &bspver_kp_qbsp));
    WriteBSPFile(bsp_path, &bspdata);
    logging::close();
}
} // namespace kingpin
