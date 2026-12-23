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

#pragma once

#include <common/bspfile.hh>
#include <common/fs.hh>
#include <common/gamedef_kingpin.hh>
#include <common/settings.hh>

#include <string>
#include <vector>

namespace kingpin
{
// Each way the map goes past what Kingpin 1.21 loads, one line each, e.g. "MAX_MAP_BRUSHES: 8192 brushes, more than
// the 8191 Kingpin 1.21 loads": every ibsp_limits() row its lump exceeds (counted as the IBSP file would hold it: the
// entity text with its terminator, bytes for the visibility), more than 32768 clusters, and a node or leaf whose
// bounds reach outside a signed 16-bit number. Empty: the map is open.
std::vector<std::string> open_level_problems(const mbsp_t &bsp);
// The version a Kingpin map is written in: bspver_kp when it is open; else, when allow_qbsp, bspver_kp_qbsp after a
// loud notice naming bsp_path and every problem; else a stop (FError) naming them and saying -ibsp asked for IBSP.
const bspversion_t *write_version(const mbsp_t &bsp, const fs::path &bsp_path, bool allow_qbsp);
// kpc-vis and kpc-light, after they wrote bsp_path and closed their log: an IBSP file that is no longer open is
// rewritten as QBSP after write_version's notice, or, unless allow_qbsp, stays and stops (FError); the notice is
// appended to the program's log, log_path as logging::init takes it with log_settings (logappend is set), and the stop
// reaches the log through the caller's exit_on_exception. A QBSP file, or an open IBSP, is left as it is.
void settle_format(
    const fs::path &bsp_path, bool allow_qbsp, const fs::path &log_path, settings::common_settings &log_settings);
} // namespace kingpin
