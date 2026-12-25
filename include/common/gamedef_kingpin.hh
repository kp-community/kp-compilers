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
#include <common/imglib.hh>

#include <span>
#include <string>
#include <string_view>
#include <vector>

class entdict_t;

// Kingpin's contents and surface bits beyond Quake II's (game/q_shared.h)
enum kp_contents_t : int32_t
{
    KP_CONTENTS_ALPHA = nth_bit(7), // a see-through brush (fence, grate); Kingpin's last visible contents
};
enum kp_surf_flags_t : int32_t
{
    KP_SURF_ALPHA = nth_bit(12), // the faces of a see-through brush
    KP_SURF_UNNAMED_13 = nth_bit(13), // any face with this flag adds contents bit 30 to its brush (observed from the
                                      // original tools' output); no name in the engine
};
// Kingpin's contents bits 13 and 14 have no meaning: kept as plain bits in two internal bits upstream leaves unnamed
constexpr contents_int_t KP_CFLAG_CONTENTS_13 = nth_bit<uint64_t>(38);
constexpr contents_int_t KP_CFLAG_CONTENTS_14 = nth_bit<uint64_t>(39);

// Kingpin's game: Quake II's (bspver_q2.game), forwarded, except where Kingpin's rules differ.
struct gamedef_kingpin_t : public gamedef_t
{
    gamedef_kingpin_t();

    // Kingpin's own
    int32_t surfflags_from_string(std::string_view str) const override;
    int32_t contents_from_string(std::string_view str) const override;
    contentflags_t create_contents_from_native(int32_t native) const override;
    int32_t contents_to_native(contentflags_t contents) const override;
    contentflags_t face_get_contents(
        const std::string &texname, const surfflags_t &flags, contentflags_t contents, bool transwater) const override;
    contentflags_t contents_remap_for_export(contentflags_t contents, remap_type_t type) const override;

    // Quake II's
    bool surf_is_lightmapped(
        const surfflags_t &flags, const char *texname, bool light_nodraw, bool lightgrid_enabled) const override;
    bool surf_is_emissive(const surfflags_t &flags, const char *texname) const override;
    bool surf_is_subdivided(const surfflags_t &flags) const override;
    bool surfflags_are_valid(const surfflags_t &flags) const override;
    bool surfflags_may_phong(const surfflags_t &a, const surfflags_t &b) const override;
    std::span<const aabb3d> get_hull_sizes() const override;
    void init_filesystem(const fs::path &source, const settings::common_settings &settings) const override;
    const std::vector<qvec3b> &get_default_palette() const override;
    size_t max_lightmaps() const override;
};

extern const gamedef_kingpin_t gamedef_kingpin;
extern const bspversion_t bspver_kp; // IBSP 38, its own lump table, game Kingpin, extended_limits bspver_kp_qbsp
extern const bspversion_t bspver_kp_qbsp; // QBSP 38: upstream's Qbism records, its own lump table, game Kingpin

namespace kingpin
{
// kpc-bsp, kpc-vis and kpc-light call set_default_game(true) first (the tests set it per test and clear it after).
// While it is set, LoadBSPFile reads an IBSP or QBSP 38 file as Kingpin's and refuses any other format.
void set_default_game(bool kingpin);
// The arguments the kpc programs put before the mapper's (a later argument overrides them): "-q2bsp -basedir <base>
// -includeskip -tjunc rotate -maxedges 20" for kpc-bsp, "-basedir <base>" for kpc-vis and kpc-light; <base> is
// gamedef_kingpin.default_base_dir.
std::vector<std::string> default_args(std::string_view program);
// LoadBSPFile while Kingpin is the default game: bspver_q2 -> bspver_kp, bspver_qbism -> bspver_kp_qbsp, else refused.
const bspversion_t *read_version(const bspversion_t *version);

// The brush's contents from all its faces: base = what upstream took from the first non-empty face, any_face_flags =
// the OR of every face's native surface flags.
contentflags_t brush_contents(int32_t any_face_flags, contentflags_t base);

// As kpc-bsp writes the entity lump: the _color of a light (a classname starting with "light", as light takes it)
// that holds three numbers within 0-255, not all within 0-1, is written on the 0-1 scale Kingpin's game reads
// (observed from the game's behaviour): each divided by 255 and written as the shortest fixed-notation float that reads
// back the same, so light's own 0-1 detection gives the same colour (exactly, for whole numbers). Any other _color is
// written as it is, with a warning naming the light unless it is already 0-1.
void scale_light_color(entdict_t &entity);

// Kingpin 1.21's IBSP limits: the engine's MAX_MAP_* (qcommon/qfiles.h), one entry per limit its loaders enforce.
// The choice between IBSP and QBSP (common/openlevel.hh) uses it.
struct ibsp_limit_t
{
    const char *name; // the engine's macro name, e.g. "MAX_MAP_BRUSHES"
    int lump; // Q2_LUMP_* the count comes from
    size_t limit; // the most records the engine loads (bytes for MAX_MAP_ENTSTRING: the lump as stored, terminator
                  // included)
};
std::span<const ibsp_limit_t> ibsp_limits();
// Refuses bsp unless it is an IBSP or QBSP 38 file whose header and every lump lie inside it (LoadBSPFile reads the
// lumps without that check)
void check_bsp_file(const fs::path &bsp);
// Refuses (FError) the first record of bsp that names a record outside the lump it points into, for the twelve indices
// light follows and the engine's loaders refuse: a model's head node and faces; a node's plane, children and faces; a
// leaf's leaf faces; a leaf face; a face's plane, texinfo and surface edges; a surface edge; an edge's vertices. The
// message names the lump, the record and the value, e.g. "lump 4 (nodes) record 362 names record -64350 of lump 1
// (planes), which holds 1352". Not checked, as light never indexes an array with them: brushes and brush sides (light
// does not read them), a leaf's area and a texinfo's next texture (light does not follow them), a leaf's cluster
// (light looks it up in the visibility it decompressed, and checks it against the cluster count before it reads a PVS)
void check_bsp_indices(const mbsp_t &bsp);

// Where load_texture looks for a texture, in order: .tga, .png, .jpg
std::vector<img::extension_info_t> texture_extensions();
// -onlyents: the entity lump of the IBSP or QBSP 38 file bsp becomes entities (the text, without its terminator) and
// the other 18 lumps are copied as bytes, the file's ident kept; the header and every lump are checked against the
// file's size first, and a file that fails is refused
// BSPX lumps after the 19 are kept, each directory entry checked against the file first
void replace_entity_lump(const fs::path &bsp, const std::string &entities);
} // namespace kingpin
