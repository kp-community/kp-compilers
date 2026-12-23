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

#include <common/gamedef_kingpin.hh>

#include <common/bspfile_q2.hh>
#include <common/log.hh>

#include <iterator>

// Quake II's game definition, reached when called (it lives in another file, so not while this one initialises)
static const gamedef_t &quake2()
{
    return *bspver_q2.game;
}

gamedef_kingpin_t::gamedef_kingpin_t()
    : gamedef_t("kingpin", "main")
{
    // Quake II's properties
    id = GAME_QUAKE_II;
    has_rgb_lightmap = true;
    has_phs = true;
    has_cluster_support = true;
    allow_contented_bmodels = true;
    has_brushes = true;
    max_entity_key = 256;
}

int32_t gamedef_kingpin_t::surfflags_from_string(std::string_view str) const
{
    return quake2().surfflags_from_string(str);
}

int32_t gamedef_kingpin_t::contents_from_string(std::string_view str) const
{
    return quake2().contents_from_string(str);
}

contentflags_t gamedef_kingpin_t::create_contents_from_native(int32_t native) const
{
    return quake2().create_contents_from_native(native);
}

int32_t gamedef_kingpin_t::contents_to_native(contentflags_t contents) const
{
    return quake2().contents_to_native(contents);
}

contentflags_t gamedef_kingpin_t::face_get_contents(
    const std::string &texname, const surfflags_t &flags, contentflags_t contents, bool transwater) const
{
    return quake2().face_get_contents(texname, flags, contents, transwater);
}

bool gamedef_kingpin_t::surf_is_lightmapped(
    const surfflags_t &flags, const char *texname, bool light_nodraw, bool lightgrid_enabled) const
{
    return quake2().surf_is_lightmapped(flags, texname, light_nodraw, lightgrid_enabled);
}

bool gamedef_kingpin_t::surf_is_emissive(const surfflags_t &flags, const char *texname) const
{
    return quake2().surf_is_emissive(flags, texname);
}

bool gamedef_kingpin_t::surf_is_subdivided(const surfflags_t &flags) const
{
    return quake2().surf_is_subdivided(flags);
}

bool gamedef_kingpin_t::surfflags_are_valid(const surfflags_t &flags) const
{
    return quake2().surfflags_are_valid(flags);
}

bool gamedef_kingpin_t::surfflags_may_phong(const surfflags_t &a, const surfflags_t &b) const
{
    return quake2().surfflags_may_phong(a, b);
}

contentflags_t gamedef_kingpin_t::contents_remap_for_export(contentflags_t contents, remap_type_t type) const
{
    return quake2().contents_remap_for_export(contents, type);
}

std::span<const aabb3d> gamedef_kingpin_t::get_hull_sizes() const
{
    return quake2().get_hull_sizes();
}

// Quake II's sets up the palette with its own definition and finds the base folder from its own default_base_dir when
// none is given; both are harmless here: the palette is the same, and the kpc programs give -basedir
void gamedef_kingpin_t::init_filesystem(const fs::path &source, const settings::common_settings &settings) const
{
    quake2().init_filesystem(source, settings);
}

const std::vector<qvec3b> &gamedef_kingpin_t::get_default_palette() const
{
    return quake2().get_default_palette();
}

size_t gamedef_kingpin_t::max_lightmaps() const
{
    return quake2().max_lightmaps();
}

const gamedef_kingpin_t gamedef_kingpin;

const bspversion_t bspver_kp{Q2_BSPIDENT, Q2_BSPVERSION, "kingpin", "Kingpin BSP",
    {
        {"entities", sizeof(char)},
        {"planes", sizeof(dplane_t)},
        {"vertexes", sizeof(qvec3f)},
        {"visibility", sizeof(uint8_t)},
        {"nodes", sizeof(q2_dnode_t)},
        {"texinfos", sizeof(q2_texinfo_t)},
        {"faces", sizeof(q2_dface_t)},
        {"lighting", sizeof(uint8_t)},
        {"leafs", sizeof(q2_dleaf_t)},
        {"leaffaces", sizeof(uint16_t)},
        {"leafbrushes", sizeof(uint16_t)},
        {"edges", sizeof(bsp29_dedge_t)},
        {"surfedges", sizeof(int32_t)},
        {"models", sizeof(q2_dmodel_t)},
        {"brushes", sizeof(dbrush_t)},
        {"brushsides", sizeof(q2_dbrushside_t)},
        {"pop", sizeof(uint8_t)},
        {"areas", sizeof(darea_t)},
        {"areaportals", sizeof(dareaportal_t)},
    },
    &gamedef_kingpin, nullptr};

namespace kingpin
{
static bool default_game = false;

void set_default_game(bool kingpin)
{
    default_game = kingpin;
}

std::vector<std::string> default_args(std::string_view program)
{
    if (program == "kpc-bsp") {
        return {"-q2bsp", "-basedir", gamedef_kingpin.default_base_dir, "-includeskip"};
    }
    return {"-basedir", gamedef_kingpin.default_base_dir};
}

const bspversion_t *read_version(const bspversion_t *version)
{
    if (!default_game) {
        return version;
    }
    if (version != &bspver_q2) {
        FError("{} is not a Kingpin map (IBSP version 38)", *version);
    }
    return &bspver_kp;
}

contentflags_t brush_contents(int32_t any_face_flags, contentflags_t base)
{
    return base;
}

std::span<const ibsp_limit_t> ibsp_limits()
{
    // The engine's MAX_MAP_* (qcommon/qfiles.h), less what its loaders keep for themselves: CM_InitBoxHull
    // (qcommon/cmodel.c:860-866, run at every map load) needs room for 6 nodes, 1 brush, 1 leaf brush, 6 brush sides,
    // 12 planes and 1 leaf, and the renderer takes at most MAX_MAP_SURFEDGES - 1 surface edges
    // (ref_gl/gl_model.c:1277). MAX_MAP_LIGHTING is left out (the renderer takes four times as much), as are
    // MAX_MAP_PORTALS and MAX_MAP_ENTITIES, which no loader reads.
    static constexpr ibsp_limit_t limits[] = {
        {"MAX_MAP_MODELS", Q2_LUMP_MODELS, 1024},
        {"MAX_MAP_BRUSHES", Q2_LUMP_BRUSHES, 8192 - 1},
        {"MAX_MAP_ENTSTRING", Q2_LUMP_ENTITIES, 0x40000},
        {"MAX_MAP_TEXINFO", Q2_LUMP_TEXINFO, 8192},
        {"MAX_MAP_AREAS", Q2_LUMP_AREAS, 256},
        {"MAX_MAP_AREAPORTALS", Q2_LUMP_AREAPORTALS, 1024},
        {"MAX_MAP_PLANES", Q2_LUMP_PLANES, 65536 - 12},
        {"MAX_MAP_NODES", Q2_LUMP_NODES, 65536 - 6},
        {"MAX_MAP_BRUSHSIDES", Q2_LUMP_BRUSHSIDES, 65536 - 6},
        {"MAX_MAP_LEAFS", Q2_LUMP_LEAFS, 65536 - 1},
        {"MAX_MAP_VERTS", Q2_LUMP_VERTEXES, 65536},
        {"MAX_MAP_FACES", Q2_LUMP_FACES, 65536},
        {"MAX_MAP_LEAFFACES", Q2_LUMP_LEAFFACES, 65536},
        {"MAX_MAP_LEAFBRUSHES", Q2_LUMP_LEAFBRUSHES, 65536 - 1},
        {"MAX_MAP_EDGES", Q2_LUMP_EDGES, 128000},
        {"MAX_MAP_SURFEDGES", Q2_LUMP_SURFEDGES, 256000 - 1},
        {"MAX_MAP_VISIBILITY", Q2_LUMP_VISIBILITY, 0x100000},
    };
    return limits;
}

void check_ibsp_limits(const fs::path &bsp) { }

std::vector<img::extension_info_t> texture_extensions()
{
    return {std::begin(img::extension_list), std::end(img::extension_list)};
}

void replace_entity_lump(const fs::path &bsp, const std::string &entities)
{
    FError("cannot replace the entity lump of {}", bsp);
}
} // namespace kingpin
