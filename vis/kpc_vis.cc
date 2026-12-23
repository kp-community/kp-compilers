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
#include <common/openlevel.hh>
#include <common/settings.hh>
#include <common/log.hh>

int main(int argc, const char **argv)
{
    logging::preinitialize();
    kingpin::set_default_game(true);
    // registered into upstream's settings, which vis_main resets
    static const settings::setting_group kingpin_format{
        "Kingpin map format", 0, settings::expected_source::commandline};
    static settings::setting_bool ibsp{&vis_options, "ibsp", false, &kingpin_format,
        "stop instead of rewriting the map as QBSP when its visibility goes past Kingpin 1.21's limits"};

    try {
        // the program's name, Kingpin's default arguments, then the mapper's
        std::vector<std::string> args = kingpin::default_args("kpc-vis");
        args.insert(args.begin(), argv[0]);
        args.insert(args.end(), argv + 1, argv + argc);
        const int result = vis_main(args);
        if (result == 0) {
            // the visibility grows: an IBSP file that is no longer open to Kingpin 1.21 becomes QBSP
            const fs::path &bsp = vis_options.sourceMap;
            kingpin::settle_format(bsp, !ibsp.value(),
                fs::path(bsp).replace_filename(bsp.stem().string() + "-vis").replace_extension("log"), vis_options);
        }
        return result;
    } catch (const settings::quit_after_help_exception &) {
        return 1;
    } catch (const std::exception &e) {
        exit_on_exception(e);
    }
}
