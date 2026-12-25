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
#include <common/bspxfile.hh>
#include <common/cmdlib.hh>
#include <common/entdata.h>
#include <common/fs.hh>
#include <common/log.hh>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>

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

// The names of the surface and contents bits: the engine's (game/q_shared.h), the compiler's HINT and SKIP for surface
// 0x100 and 0x200, and the decimal value of a bit the engine does not name. The engine's SURF_BURNT is surface 0x100:
// the compiler treats that bit as hint, so no face that carries it is written.
static constexpr const char *surface_names[] = {"LIGHT", "SLICK", "SKY", "WARP", "TRANS33", "TRANS66", "FLOWING",
    "NODRAW", "HINT", "SKIP", "SPECULAR", "DIFFUSE", "ALPHA", "8192", "REFLECT_WEAK", "REFLECT_STRONG", "65536",
    "131072", "262144", "WATER", "CONCRETE", "FABRIC", "GRAVEL", "METAL", "METAL_L", "SNOW", "TILE", "WOOD",
    "REFLECT_FAKE", "REFLECT_LIGHT", "1073741824", "2147483648"};
static constexpr const char *contents_names[] = {"SOLID", "WINDOW", "AUX", "LAVA", "SLIME", "WATER", "MIST", "ALPHA",
    "256", "512", "1024", "2048", "4096", "8192", "16384", "AREAPORTAL", "PLAYERCLIP", "MONSTERCLIP", "CURRENT_0",
    "CURRENT_90", "CURRENT_180", "CURRENT_270", "CURRENT_UP", "CURRENT_DOWN", "ORIGIN", "MONSTER", "DEADMONSTER",
    "DETAIL", "TRANSLUCENT", "LADDER", "1073741824", "2147483648"};

// the bit named str (any case), or 0
static int32_t bit_named(std::span<const char *const> names, std::string_view str)
{
    for (size_t i = 0; i < names.size(); i++) {
        if (string_iequals(str, names[i])) {
            return nth_bit(static_cast<int32_t>(i));
        }
    }
    return 0;
}

int32_t gamedef_kingpin_t::surfflags_from_string(std::string_view str) const
{
    return bit_named(surface_names, str);
}

int32_t gamedef_kingpin_t::contents_from_string(std::string_view str) const
{
    return bit_named(contents_names, str);
}

// Contents bits 13 and 14 are Quake II's NO_WATERJUMP and PROJECTILECLIP, content types there; Kingpin gives them no
// meaning, so they are kept as plain bits
static constexpr int32_t native_contents_13 = nth_bit(13);
static constexpr int32_t native_contents_14 = nth_bit(14);

contentflags_t gamedef_kingpin_t::create_contents_from_native(int32_t native) const
{
    contents_int_t flags =
        quake2().create_contents_from_native(native & ~(native_contents_13 | native_contents_14)).flags;
    if (native & native_contents_13) {
        flags |= KP_CFLAG_CONTENTS_13;
    }
    if (native & native_contents_14) {
        flags |= KP_CFLAG_CONTENTS_14;
    }
    return contentflags_t::make(flags);
}

int32_t gamedef_kingpin_t::contents_to_native(contentflags_t contents) const
{
    int32_t native = quake2().contents_to_native(
        contentflags_t::make(contents.flags & ~(KP_CFLAG_CONTENTS_13 | KP_CFLAG_CONTENTS_14)));
    if (contents.flags & KP_CFLAG_CONTENTS_13) {
        native |= native_contents_13;
    }
    if (contents.flags & KP_CFLAG_CONTENTS_14) {
        native |= native_contents_14;
    }
    return native;
}

// contents ALPHA | WINDOW: what SURF_ALPHA makes of a solid brush
static constexpr contents_int_t alpha_window = EWT_CFLAG_Q2_UNUSED_7 | EWT_VISCONTENTS_WINDOW;

// The contents of a brush of contents c with the surface flags flags (one face's, or those of all its faces), as
// observed from the original tools' output: TRANS33 or TRANS66 make a solid brush WINDOW | TRANSLUCENT | DETAIL, and
// otherwise SURF_ALPHA makes it ALPHA | WINDOW | TRANSLUCENT; with another content type TRANS33 and TRANS66 add
// TRANSLUCENT | DETAIL and SURF_ALPHA adds TRANSLUCENT. The mapper's own ALPHA stays.
static contents_int_t see_through(contents_int_t c, int32_t flags)
{
    const bool solid = c & EWT_VISCONTENTS_SOLID;
    if (flags & (Q2_SURF_TRANS33 | Q2_SURF_TRANS66)) {
        c |= EWT_CFLAG_TRANSLUCENT | EWT_CFLAG_DETAIL;
        if (solid) {
            c = (c & ~EWT_VISCONTENTS_SOLID) | EWT_VISCONTENTS_WINDOW;
        }
    } else if (flags & KP_SURF_ALPHA) {
        c |= EWT_CFLAG_TRANSLUCENT;
        if (solid) {
            c = (c & ~EWT_VISCONTENTS_SOLID) | alpha_window;
        }
    }
    return c;
}

contentflags_t gamedef_kingpin_t::face_get_contents(
    const std::string &texname, const surfflags_t &flags, contentflags_t contents, bool transwater) const
{
    // hint and skip faces have no contents
    if (flags.native_q2 & (Q2_SURF_HINT | Q2_SURF_SKIP)) {
        return contentflags_t::make(EWT_VISCONTENTS_EMPTY);
    }

    contents_int_t c = contents.flags;
    // without a content type, solid
    if (!contents.get_content_type()) {
        c |= EWT_VISCONTENTS_SOLID;
    }
    // SURF_ALPHA is decided for the whole brush (brush_contents), where TRANS33 or TRANS66 on another face wins over it
    c = see_through(c, flags.native_q2 & (Q2_SURF_TRANS33 | Q2_SURF_TRANS66));
    // the clip contents are detail, as in Quake II; MIST, AUX and TRANSLUCENT alone are not (observed from the
    // original tools' output)
    if (c & (EWT_INVISCONTENTS_PLAYERCLIP | EWT_INVISCONTENTS_MONSTERCLIP)) {
        c |= EWT_CFLAG_DETAIL;
    }
    return contentflags_t::make(c);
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

// A solid leaf is written as SOLID alone (observed from the original tools' output); brushes and other leafs as Quake
// II writes them
contentflags_t gamedef_kingpin_t::contents_remap_for_export(contentflags_t contents, remap_type_t type) const
{
    contents = quake2().contents_remap_for_export(contents, type);
    if (type == remap_type_t::leaf && (contents.flags & EWT_VISCONTENTS_SOLID)) {
        return contentflags_t::make(EWT_VISCONTENTS_SOLID);
    }
    return contents;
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
    &gamedef_kingpin, &bspver_kp_qbsp};
const bspversion_t bspver_kp_qbsp{Q2_QBISMIDENT, Q2_BSPVERSION, "kingpin-qbsp", "Kingpin QBSP",
    {
        {"entities", sizeof(char)},
        {"planes", sizeof(dplane_t)},
        {"vertexes", sizeof(qvec3f)},
        {"visibility", sizeof(uint8_t)},
        {"nodes", sizeof(q2_dnode_qbism_t)},
        {"texinfos", sizeof(q2_texinfo_t)},
        {"faces", sizeof(q2_dface_qbism_t)},
        {"lighting", sizeof(uint8_t)},
        {"leafs", sizeof(q2_dleaf_qbism_t)},
        {"leaffaces", sizeof(uint32_t)},
        {"leafbrushes", sizeof(uint32_t)},
        {"edges", sizeof(bsp2_dedge_t)},
        {"surfedges", sizeof(int32_t)},
        {"models", sizeof(q2_dmodel_t)},
        {"brushes", sizeof(dbrush_t)},
        {"brushsides", sizeof(q2_dbrushside_qbism_t)},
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
        return {"-q2bsp", "-basedir", gamedef_kingpin.default_base_dir, "-includeskip", "-tjunc", "rotate", "-maxedges",
            "20"};
    }
    return {"-basedir", gamedef_kingpin.default_base_dir};
}

const bspversion_t *read_version(const bspversion_t *version)
{
    if (!default_game) {
        return version;
    }
    if (version == &bspver_q2) {
        return &bspver_kp;
    }
    if (version == &bspver_qbism) {
        return &bspver_kp_qbsp;
    }
    FError("{} is not a Kingpin map (IBSP or QBSP version 38)", *version);
}

contentflags_t brush_contents(int32_t any_face_flags, contentflags_t base)
{
    // a brush of hint and skip faces has no contents
    if (base.is_empty()) {
        return base;
    }
    contents_int_t c = see_through(base.flags, any_face_flags);
    // surface 0x2000 on any face adds contents bit 30, never a content type (observed from the original tools' output)
    if (any_face_flags & KP_SURF_UNNAMED_13) {
        c |= EWT_CFLAG_Q2_UNUSED_30;
    }
    return contentflags_t::make(c);
}

// The three numbers of a _color value: three tokens, each read whole as a finite number; nothing otherwise
static std::optional<std::array<double, 3>> color_numbers(const std::string &value)
{
    std::istringstream stream(value);
    std::array<double, 3> numbers;
    size_t count = 0;
    for (std::string token; stream >> token; ++count) {
        if (count == numbers.size()) {
            return std::nullopt;
        }
        try {
            size_t used;
            numbers[count] = std::stod(token, &used);
            if (used != token.size() || !std::isfinite(numbers[count])) {
                return std::nullopt;
            }
        } catch (const std::invalid_argument &) {
            return std::nullopt;
        } catch (const std::out_of_range &) {
            return std::nullopt;
        }
    }
    if (count != numbers.size()) {
        return std::nullopt;
    }
    return numbers;
}

void scale_light_color(entdict_t &entity)
{
    if (!entity.get("classname").starts_with("light")) {
        return;
    }
    auto it = entity.find("_color");
    if (it == entity.end()) {
        return;
    }
    const auto numbers = color_numbers(it->second);
    if (!numbers) {
        logging::print("WARNING: {} at {} has _color \"{}\" that is not three numbers; written as it is\n",
            entity.get("classname"), entity.get("origin"), it->second);
        return;
    }
    // bounded before it is narrowed to float
    if (!std::ranges::all_of(*numbers, [](double d) { return 0 <= d && d <= 255; })) {
        logging::print("WARNING: {} at {} has _color \"{}\" outside 0-255; written as it is\n", entity.get("classname"),
            entity.get("origin"), it->second);
        return;
    }
    // as light reads it: floats, already 0-1 when all three are within [0, 1]
    const std::array<float, 3> color{
        static_cast<float>((*numbers)[0]), static_cast<float>((*numbers)[1]), static_cast<float>((*numbers)[2])};
    if (std::ranges::all_of(color, [](float f) { return 0 <= f && f <= 1; })) {
        return;
    }
    std::string written;
    for (float f : color) {
        // a float within 0-1 takes at most 47 characters in fixed notation
        char text[64];
        auto [end, ec] = std::to_chars(text, text + sizeof(text), f / 255.f, std::chars_format::fixed);
        Q_assert(ec == std::errc{});
        if (!written.empty()) {
            written += ' ';
        }
        written.append(text, end);
    }
    it->second = written;
}

std::span<const ibsp_limit_t> ibsp_limits()
{
    // The engine's MAX_MAP_* (qcommon/qfiles.h), less what its loaders keep for themselves: CM_InitBoxHull
    // (qcommon/cmodel.c:860-866, run at every map load) needs room for 6 nodes, 1 brush, 1 leaf brush, 6 brush sides,
    // 12 planes and 1 leaf, and the renderer takes at most MAX_MAP_SURFEDGES - 1 surface edges
    // (ref_gl/gl_model.c:1277). The renderer reads a leaf's face numbers as signed 16-bit (ref_gl/gl_model.c
    // Mod_LoadMarksurfaces), so it draws at most 32768 faces. The renderer takes four times MAX_MAP_LIGHTING bytes of
    // lighting (ref_gl/gl_model.c Mod_LoadLighting; the factor is the engine's). MAX_MAP_PORTALS and MAX_MAP_ENTITIES
    // are left out: no loader reads them.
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
        {"MAX_MAP_FACES", Q2_LUMP_FACES, 32768},
        {"MAX_MAP_LEAFFACES", Q2_LUMP_LEAFFACES, 65536},
        {"MAX_MAP_LEAFBRUSHES", Q2_LUMP_LEAFBRUSHES, 65536 - 1},
        {"MAX_MAP_EDGES", Q2_LUMP_EDGES, 128000},
        {"MAX_MAP_SURFEDGES", Q2_LUMP_SURFEDGES, 256000 - 1},
        {"MAX_MAP_LIGHTING", Q2_LUMP_LIGHTING, 4 * 0x200000},
        {"MAX_MAP_VISIBILITY", Q2_LUMP_VISIBILITY, 0x100000},
    };
    return limits;
}

// the header of an IBSP or QBSP file: ident, version, then the offset and length of each lump
static constexpr size_t bsp_header_size = 8 + 8 * Q2_HEADER_LUMPS;

// an IBSP or QBSP 38 file, its header and every lump checked against its size
struct bsp_file_t
{
    std::vector<uint8_t> data;
    q2_dheader_t header;
};

// the name of lump i, e.g. "lump 5 (texinfos)"
static std::string lump_name(size_t i)
{
    return fmt::format("lump {} ({})", i, bspver_kp.lumps.begin()[i].name);
}

static bsp_file_t read_bsp(const fs::path &bsp)
{
    fs::data data = fs::load(bsp);
    if (!data) {
        FError("cannot read {}", bsp);
    }
    bsp_file_t file{std::move(*data), {}};
    if (file.data.size() < bsp_header_size) {
        FError("{} is {} bytes, shorter than a BSP header ({} bytes)", bsp, file.data.size(), bsp_header_size);
    }
    // upstream's reader takes the offsets as signed 32-bit numbers
    if (file.data.size() > size_t(INT32_MAX)) {
        FError("{} is {} bytes, more than a BSP file can address ({} bytes)", bsp, file.data.size(), INT32_MAX);
    }
    imemstream stream(file.data.data(), file.data.size());
    stream >> endianness<std::endian::little>;
    stream >= file.header;
    if ((file.header.ident != Q2_BSPIDENT && file.header.ident != Q2_QBISMIDENT) ||
        file.header.version != Q2_BSPVERSION) {
        FError("{} is not an IBSP or QBSP version 38 file", bsp);
    }
    for (size_t i = 0; i < file.header.lumps.size(); i++) {
        const uint32_t offset = file.header.lumps[i].fileofs;
        const uint32_t length = file.header.lumps[i].filelen;
        if (uint64_t(offset) + length > UINT32_MAX) {
            FError("{}: {} wraps: offset {} plus length {} does not fit in 32 bits", bsp, lump_name(i), offset, length);
        }
        if (offset + length > file.data.size()) {
            FError("{}: {} lies outside the file: offset {}, length {}, file size {}", bsp, lump_name(i), offset,
                length, file.data.size());
        }
    }
    // the visibility lump starts with its cluster count, then an offset pair (8 bytes) per cluster
    const auto &visibility = file.header.lumps[Q2_LUMP_VISIBILITY];
    if (visibility.filelen != 0) {
        uint32_t clusters = UINT32_MAX;
        if (visibility.filelen >= 4) {
            imemstream lump(file.data.data() + visibility.fileofs, 4);
            lump >> endianness<std::endian::little>;
            lump >= clusters;
        }
        if (4 + 8 * uint64_t(clusters) > visibility.filelen) {
            FError("{}: {} is {} bytes, too short for its cluster count and their offsets", bsp,
                lump_name(Q2_LUMP_VISIBILITY), visibility.filelen);
        }
    }
    return file;
}

void check_bsp_file(const fs::path &bsp)
{
    read_bsp(bsp);
}

// Refuses the map unless what record `record` of lump `from` names lies inside lump `to`, which holds `size` records:
// record `first`, or with `count` the records `first` to `first + count - 1`
static void check_bsp_index(
    size_t from, size_t record, size_t to, size_t size, int64_t first, std::optional<int64_t> count = std::nullopt)
{
    const int64_t records = static_cast<int64_t>(size);
    if (!count) {
        if (first < 0 || first >= records) {
            FError("{} record {} names record {} of {}, which holds {}", lump_name(from), record, first, lump_name(to),
                size);
        }
    } else if (first < 0 || *count < 0 || first > records - *count) {
        FError("{} record {} names records {} to {} of {}, which holds {}", lump_name(from), record, first,
            first + *count - 1, lump_name(to), size);
    }
}

void check_bsp_indices(const mbsp_t &bsp)
{
    // a model's head node or a node's child: node n, or leaf -1 - n
    const auto check_child = [&bsp](size_t from, size_t record, int64_t child) {
        if (child >= 0) {
            check_bsp_index(from, record, Q2_LUMP_NODES, bsp.dnodes.size(), child);
        } else {
            check_bsp_index(from, record, Q2_LUMP_LEAFS, bsp.dleafs.size(), -1 - child);
        }
    };

    for (size_t i = 0; i < bsp.dmodels.size(); i++) {
        const dmodelh2_t &model = bsp.dmodels[i];
        check_child(Q2_LUMP_MODELS, i, model.headnode[0]);
        check_bsp_index(Q2_LUMP_MODELS, i, Q2_LUMP_FACES, bsp.dfaces.size(), model.firstface, model.numfaces);
    }
    for (size_t i = 0; i < bsp.dnodes.size(); i++) {
        const bsp2_dnode_t &node = bsp.dnodes[i];
        check_bsp_index(Q2_LUMP_NODES, i, Q2_LUMP_PLANES, bsp.dplanes.size(), node.planenum);
        check_child(Q2_LUMP_NODES, i, node.children[0]);
        check_child(Q2_LUMP_NODES, i, node.children[1]);
        check_bsp_index(Q2_LUMP_NODES, i, Q2_LUMP_FACES, bsp.dfaces.size(), node.firstface, node.numfaces);
    }
    for (size_t i = 0; i < bsp.dleafs.size(); i++) {
        const mleaf_t &leaf = bsp.dleafs[i];
        check_bsp_index(
            Q2_LUMP_LEAFS, i, Q2_LUMP_LEAFFACES, bsp.dleaffaces.size(), leaf.firstmarksurface, leaf.nummarksurfaces);
    }
    for (size_t i = 0; i < bsp.dleaffaces.size(); i++) {
        check_bsp_index(Q2_LUMP_LEAFFACES, i, Q2_LUMP_FACES, bsp.dfaces.size(), bsp.dleaffaces[i]);
    }
    for (size_t i = 0; i < bsp.dfaces.size(); i++) {
        const mface_t &face = bsp.dfaces[i];
        check_bsp_index(Q2_LUMP_FACES, i, Q2_LUMP_PLANES, bsp.dplanes.size(), face.planenum);
        check_bsp_index(Q2_LUMP_FACES, i, Q2_LUMP_TEXINFO, bsp.texinfo.size(), face.texinfo);
        check_bsp_index(Q2_LUMP_FACES, i, Q2_LUMP_SURFEDGES, bsp.dsurfedges.size(), face.firstedge, face.numedges);
    }
    // a surface edge's sign gives the edge's direction
    for (size_t i = 0; i < bsp.dsurfedges.size(); i++) {
        check_bsp_index(Q2_LUMP_SURFEDGES, i, Q2_LUMP_EDGES, bsp.dedges.size(), std::abs(int64_t{bsp.dsurfedges[i]}));
    }
    for (size_t i = 0; i < bsp.dedges.size(); i++) {
        for (const uint32_t vertex : bsp.dedges[i]) {
            check_bsp_index(Q2_LUMP_EDGES, i, Q2_LUMP_VERTEXES, bsp.dvertexes.size(), vertex);
        }
    }
}

std::vector<img::extension_info_t> texture_extensions()
{
    std::vector<img::extension_info_t> extensions;
    for (const std::string_view suffix : {".tga", ".png", ".jpg"}) {
        for (const img::extension_info_t &extension : img::extension_list) {
            if (extension.suffix == suffix) {
                extensions.push_back(extension);
            }
        }
    }
    return extensions;
}

// The BSPX lumps of file appended to lumps, which the written file holds from offset_of_lumps: the directory where
// LoadBSPFile looks (after the furthest end of the 19 lumps, 4-byte aligned, "BSPX"), then each lump 4-byte aligned, as
// upstream writes them, with its offset rewritten. An entry outside the file ends the directory with LoadBSPFile's
// warning, as LoadBSPFile stops there, and a directory whose entries do not fit the file is left out whole; the file
// is refused when the lumps kept would take it past INT32_MAX bytes, before any is copied.
static void append_bspx(
    const fs::path &bsp, const bsp_file_t &file, std::vector<uint8_t> &lumps, size_t offset_of_lumps)
{
    uint64_t start = 0;
    for (const lump_t &lump : file.header.lumps) {
        start = std::max(start, uint64_t(uint32_t(lump.fileofs)) + uint32_t(lump.filelen));
    }
    start = (start + 3) & ~uint64_t(3);
    const size_t size = file.data.size();
    if (start + sizeof(bspx_header_t) > size) {
        return;
    }
    imemstream stream(file.data.data() + start, size - start);
    stream >> endianness<std::endian::little>;
    bspx_header_t header;
    stream >= header;
    if (memcmp(header.id.data(), "BSPX", 4)) {
        logging::print("WARNING: invalid BSPX header\n");
        return;
    }
    if (header.numlumps > (size - start - sizeof(bspx_header_t)) / sizeof(bspx_lump_t)) {
        logging::print("WARNING: {}: a BSPX directory of {} lumps does not fit the file: no BSPX lump is kept\n", bsp,
            header.numlumps);
        return;
    }

    // the entries kept, and the size of the written file with them (64-bit, checked after each entry)
    std::vector<bspx_lump_t> kept;
    uint64_t end = offset_of_lumps + lumps.size() + sizeof(bspx_header_t);
    for (uint32_t i = 0; i < header.numlumps; i++) {
        bspx_lump_t lump;
        stream >= lump;
        if (lump.fileofs > size || lump.filelen > size - lump.fileofs) {
            logging::print("WARNING: invalid BSPX lump at index {}\n", i);
            break;
        }
        kept.push_back(lump);
        end += sizeof(bspx_lump_t) + ((uint64_t(lump.filelen) + 3) & ~uint64_t(3));
        if (end > uint64_t(INT32_MAX)) {
            FError("{} would be larger than a BSP file can be with its BSPX lumps", bsp);
        }
    }
    if (kept.empty()) {
        return;
    }

    const size_t directory = lumps.size();
    lumps.reserve(size_t(end - offset_of_lumps));
    lumps.resize(directory + sizeof(bspx_header_t) + sizeof(bspx_lump_t) * kept.size(), 0);
    for (bspx_lump_t &lump : kept) {
        const auto first = file.data.begin() + lump.fileofs;
        lump.fileofs = uint32_t(offset_of_lumps + lumps.size());
        lumps.insert(lumps.end(), first, first + lump.filelen);
        lumps.resize((lumps.size() + 3) & ~size_t(3), 0);
    }
    omemstream out(lumps.data() + directory, sizeof(bspx_header_t) + sizeof(bspx_lump_t) * kept.size());
    out << endianness<std::endian::little>;
    out <= bspx_header_t(uint32_t(kept.size()));
    for (const bspx_lump_t &lump : kept) {
        out <= lump;
    }
}

void replace_entity_lump(const fs::path &bsp, const std::string &entities)
{
    const bsp_file_t file = read_bsp(bsp);

    // the lumps in order, each 4-byte aligned, as upstream writes them; the entity text with its terminator. Then the
    // BSPX lumps after them (append_bspx), each with its offset rewritten so that the directory's offsets still
    // hold.
    q2_dheader_t header{file.header.ident, Q2_BSPVERSION, {}};
    std::vector<uint8_t> lumps;
    for (size_t i = 0; i < header.lumps.size(); i++) {
        const size_t offset = bsp_header_size + lumps.size();
        if (i == Q2_LUMP_ENTITIES) {
            lumps.insert(lumps.end(), entities.begin(), entities.end());
            lumps.push_back(0);
        } else {
            const auto first = file.data.begin() + uint32_t(file.header.lumps[i].fileofs);
            lumps.insert(lumps.end(), first, first + uint32_t(file.header.lumps[i].filelen));
        }
        const size_t end = bsp_header_size + lumps.size();
        if (end > size_t(INT32_MAX)) {
            FError("{} would be larger than a BSP file can be", bsp);
        }
        header.lumps[i] = {int32_t(offset), int32_t(end - offset)};
        lumps.resize((lumps.size() + 3) & ~size_t(3), 0);
    }
    append_bspx(bsp, file, lumps, bsp_header_size);

    std::ofstream f(bsp, std::ios_base::out | std::ios_base::binary | std::ios_base::trunc);
    f << endianness<std::endian::little>;
    f <= header;
    f.write(reinterpret_cast<const char *>(lumps.data()), lumps.size());
    if (!f) {
        FError("cannot write {}", bsp);
    }
}
} // namespace kingpin
