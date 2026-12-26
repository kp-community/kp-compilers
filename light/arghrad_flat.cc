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

// Kingpin's flat lightmaps: a face light leaves without a lightmap because it cannot use its texture axes (qbsp's
// projection test) gets a lightmap of one tone that covers the size the engine reads, in the tone of the lit faces
// beside it. The lighting then ends with a margin the renderer may read past its last lightmap.

#include <light/arghrad.hh>

#include <light/ltface.hh>

#include <common/bspfile.hh>
#include <common/bsputils.hh>
#include <common/gamedef_kingpin.hh>
#include <common/log.hh>
#include <common/mapfile.hh>
#include <common/qvec.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <set>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
// the renderer's bounds on a face's texture coordinates: within MAX_SURFACE_COORD, and on each axis the least below and
// the greatest above the bounds its search starts from (outside them it sizes the face otherwise, or refuses the map)
constexpr double max_texture_coordinate = 1e8;
constexpr double first_least = 999999;
constexpr double first_greatest = -99999;
// a lightmap page: under 128 luxels wide, at most 128 high
constexpr int page_width = 128;
constexpr int page_height = 128;
// the luxels a flat lightmap has on each axis beyond light's size: the renderer sums a corner's texture coordinate in
// single precision, light in long double, so where the corners lie on a multiple of 16 the renderer's floor and ceiling
// can each move by one; the tone reads the same at any size, and the renderer never reads past the lightmap (past the
// lump's end, for the last one, it would refuse the map)
constexpr int flat_margin = 2;
// the zero bytes the lighting ends with past its last lightmap: the renderer may size any lightmap one luxel larger at
// each end of each axis than light does (flat_margin's reason), so it may read the last one, of at most 4 styles and
// fitting a page, this far past its end; past the lump's end it would refuse the map
constexpr size_t lighting_margin = 3 * Q2_MAXLIGHTMAPS * (2 * (page_width - 1) + 2 * page_height + 4);

// the vertex numbers of face's corners, if its edges and vertices are in range and it has at least three
std::optional<std::vector<uint32_t>> face_vertices(const mbsp_t &bsp, const mface_t &face)
{
    if (face.numedges < 3 || face.firstedge < 0 ||
        int64_t(face.firstedge) + face.numedges > int64_t(bsp.dsurfedges.size())) {
        return std::nullopt;
    }
    std::vector<uint32_t> vertices;
    for (int32_t i = 0; i < face.numedges; i++) {
        const int64_t edge = bsp.dsurfedges[size_t(face.firstedge) + i];
        const uint64_t number = uint64_t(edge < 0 ? -edge : edge);
        if (number >= bsp.dedges.size()) {
            return std::nullopt;
        }
        const uint32_t vertex = bsp.dedges[number][edge < 0 ? 1 : 0];
        if (vertex >= bsp.dvertexes.size()) {
            return std::nullopt;
        }
        vertices.push_back(vertex);
    }
    return vertices;
}

// face's 16-unit lightmap size, light's own (faceextents_t at LMSCALE_DEFAULT), if face_vertices, its plane, texinfo
// and texture coordinates are in range and the lightmap fits a page. The size comes from the corners' texture
// coordinates alone: the texture space matrices faceextents_t also keeps are not numbers, or far out of range, for
// texture axes light cannot use.
std::optional<faceextents_t> lightmap_extents(const mbsp_t &bsp, const mface_t &face)
{
    if (!Face_Texinfo(&bsp, &face) || face.planenum < 0 || uint64_t(face.planenum) >= bsp.dplanes.size() ||
        !face_vertices(bsp, face)) {
        return std::nullopt;
    }
    for (int axis = 0; axis < 2; axis++) {
        // the renderer's search; a span of a page or more cannot fit (and faceextents_t would warn of it)
        double least = first_least;
        double greatest = first_greatest;
        for (int32_t i = 0; i < face.numedges; i++) {
            const double coordinate = Face_WorldToTexCoord(&bsp, &face, Face_PointAtIndex(&bsp, &face, i))[axis];
            if (!(std::abs(coordinate) < max_texture_coordinate)) {
                return std::nullopt;
            }
            least = std::min(least, coordinate);
            greatest = std::max(greatest, coordinate);
        }
        if (!(least < first_least && greatest > first_greatest && greatest - least < page_height * LMSCALE_DEFAULT)) {
            return std::nullopt;
        }
    }
    const faceextents_t extents(face, bsp, LMSCALE_DEFAULT);
    if (extents.width() < page_width && extents.height() <= page_height) {
        return extents;
    }
    return std::nullopt;
}

// the sum and count of the style-0 luxels of a face light lit (not SKY or WARP), if its lightmap is in range
std::optional<std::pair<qvec3d, size_t>> style0_luxels(const mbsp_t &bsp, const mface_t &face)
{
    const mtexinfo_t *texinfo = Face_Texinfo(&bsp, &face);
    if (face.lightofs < 0 || !texinfo || (texinfo->flags.native_q2 & (Q2_SURF_SKY | Q2_SURF_WARP))) {
        return std::nullopt;
    }
    const auto end = std::ranges::find(face.styles, uint8_t(255));
    const auto slot = std::find(face.styles.begin(), end, uint8_t(0));
    const std::optional<faceextents_t> extents = lightmap_extents(bsp, face);
    if (slot == end || !extents) {
        return std::nullopt;
    }
    const int64_t luxels = extents->numsamples();
    const int64_t begin = int64_t(face.lightofs) + int64_t(slot - face.styles.begin()) * luxels * 3;
    if (begin + luxels * 3 > int64_t(bsp.dlightdata.size())) {
        return std::nullopt;
    }
    qvec3d sum{};
    for (int64_t i = 0; i < luxels * 3; i++) {
        sum[i % 3] += bsp.dlightdata[size_t(begin + i)];
    }
    return std::pair{sum, size_t(luxels)};
}

// an edge's key: its two vertex numbers, the lower first
uint64_t edge_key(uint32_t a, uint32_t b)
{
    return (uint64_t(std::min(a, b)) << 32) | std::max(a, b);
}
} // namespace

namespace kingpin
{
size_t flat_lightmaps(mbsp_t &bsp)
{
    if (bsp.loadversion->game != &gamedef_kingpin) {
        return 0;
    }
    // the faces light left unlit for texture axes it cannot use (qbsp's projection test, light's own) whose lightmap
    // fits a page with its margin, with light's size
    std::vector<std::pair<size_t, faceextents_t>> flat;
    for (size_t i = 0; i < bsp.dfaces.size(); i++) {
        const mface_t &face = bsp.dfaces[i];
        const mtexinfo_t *texinfo = Face_Texinfo(&bsp, &face);
        if (face.lightofs != -1 || !texinfo || (texinfo->flags.native_q2 & (Q2_SURF_SKY | Q2_SURF_WARP)) ||
            !Face_IsLightmapped(&bsp, &face)) {
            continue;
        }
        const std::optional<faceextents_t> extents = lightmap_extents(bsp, face);
        if (extents && extents->width() + flat_margin < page_width && extents->height() + flat_margin <= page_height &&
            !mapfile::brush_side_t::is_valid_texture_projection(Face_Normal(&bsp, &face), texinfo->vecs)) {
            flat.emplace_back(i, *extents);
        }
    }
    if (flat.empty()) {
        return 0;
    }

    std::unordered_map<uint64_t, std::vector<size_t>> edge_faces;
    for (size_t i = 0; i < bsp.dfaces.size(); i++) {
        const std::optional<std::vector<uint32_t>> vertices = face_vertices(bsp, bsp.dfaces[i]);
        for (size_t k = 0; vertices && k < vertices->size(); k++) {
            edge_faces[edge_key((*vertices)[k], (*vertices)[(k + 1) % vertices->size()])].push_back(i);
        }
    }
    const auto pool = [&bsp](std::pair<qvec3d, size_t> &into, const mface_t &face) {
        if (const auto luxels = style0_luxels(bsp, face)) {
            into.first += luxels->first;
            into.second += luxels->second;
        }
    };

    // each face's tone from light's lightmaps, before any is added: its lit neighbours' style-0 luxels, else the map's
    std::optional<std::pair<qvec3d, size_t>> whole_map;
    std::vector<std::tuple<size_t, int, qvec3b>> toned;
    for (const auto &[i, extents] : flat) {
        const std::vector<uint32_t> vertices = *face_vertices(bsp, bsp.dfaces[i]);
        std::set<size_t> neighbours;
        for (size_t k = 0; k < vertices.size(); k++) {
            for (const size_t j : edge_faces[edge_key(vertices[k], vertices[(k + 1) % vertices.size()])]) {
                neighbours.insert(j);
            }
        }
        std::pair<qvec3d, size_t> luxels{};
        for (const size_t j : neighbours) {
            pool(luxels, bsp.dfaces[j]);
        }
        if (luxels.second == 0) {
            if (!whole_map) {
                whole_map.emplace();
                for (const mface_t &face : bsp.dfaces) {
                    pool(*whole_map, face);
                }
            }
            luxels = *whole_map;
        }
        if (luxels.second == 0) {
            continue;
        }
        qvec3b tone;
        for (int c = 0; c < 3; c++) {
            tone[c] = uint8_t(std::lround(luxels.first[c] / double(luxels.second)));
        }
        toned.emplace_back(i, (extents.width() + flat_margin) * (extents.height() + flat_margin), tone);
    }

    size_t count = 0;
    for (const auto &[i, luxels, tone] : toned) {
        if (bsp.dlightdata.size() + 3 * size_t(luxels) > size_t(INT32_MAX)) {
            logging::print(
                "WARNING: {} faces with texture axes light cannot use keep no lightmap: the lighting would pass {} "
                "bytes\n",
                toned.size() - count, INT32_MAX);
            break;
        }
        mface_t &face = bsp.dfaces[i];
        face.lightofs = int32_t(bsp.dlightdata.size());
        face.styles.fill(255);
        face.styles[0] = 0;
        for (int k = 0; k < luxels; k++) {
            bsp.dlightdata.insert(bsp.dlightdata.end(), tone.begin(), tone.end());
        }
        count++;
    }
    return count;
}

bool append_lighting_margin(mbsp_t &bsp)
{
    if (bsp.loadversion->game != &gamedef_kingpin ||
        std::ranges::none_of(bsp.dfaces, [](const mface_t &face) { return face.lightofs >= 0; })) {
        return false;
    }
    bsp.dlightdata.resize(bsp.dlightdata.size() + lighting_margin, 0);
    return true;
}
} // namespace kingpin
