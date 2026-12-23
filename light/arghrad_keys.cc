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

#include <common/bspfile.hh>
#include <common/gamedef_kingpin.hh>

namespace kingpin
{
void light_worldspawn(const mbsp_t *bsp)
{
    if (bsp->loadversion->game != &gamedef_kingpin) {
        return;
    }
    light_defaults(bsp);
}

void light_entity(const mbsp_t *bsp, light_t &light) { }
} // namespace kingpin
