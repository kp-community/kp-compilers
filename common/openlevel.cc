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

#include <common/gamedef_kingpin.hh>

namespace kingpin
{
std::vector<std::string> open_level_problems(const mbsp_t &bsp)
{
    return {};
}

const bspversion_t *write_version(const mbsp_t &bsp, const fs::path &bsp_path, bool allow_qbsp)
{
    return &bspver_kp;
}

void settle_format(const fs::path &bsp_path, bool allow_qbsp) { }
} // namespace kingpin
