// kpc-vis: computes the potentially visible set of a Kingpin .bsp: Kingpin is the default game, -basedir main.
/*  Copyright (C) 1996-1997  Id Software, Inc.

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

#include <vis/vis.hh>
#include <common/gamedef_kingpin.hh>
#include <common/settings.hh>
#include <common/log.hh>

int main(int argc, const char **argv)
{
    logging::preinitialize();
    kingpin::set_default_game(true);

    try {
        // the program's name, Kingpin's default arguments, then the mapper's
        std::vector<std::string> args = kingpin::default_args("kpc-vis");
        args.insert(args.begin(), argv[0]);
        args.insert(args.end(), argv + 1, argv + argc);
        return vis_main(args);
    } catch (const settings::quit_after_help_exception &) {
        return 1;
    } catch (const std::exception &e) {
        exit_on_exception(e);
    }
}
