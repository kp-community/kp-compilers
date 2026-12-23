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
#include <common/gamedef_kingpin.hh>

int kpc_light_main(const std::vector<std::string> &args)
{
    std::vector<std::string> all = kingpin::default_args("kpc-light");
    all.insert(all.begin(), "kpc-light");
    all.insert(all.end(), args.begin(), args.end());
    return light_main(all);
}

namespace kingpin
{
void light_defaults(const mbsp_t *bsp) { }

int32_t alphatest_flag(const mbsp_t *bsp)
{
    return Q2_SURF_ALPHATEST;
}

bool sky_needs_light(const mbsp_t *bsp)
{
    return light_options.arghradcompat.value();
}
} // namespace kingpin
