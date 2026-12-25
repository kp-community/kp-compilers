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

// Worldspawn _sun_ambient: a flat level of light on every sample that sees a lit sky face, in place of the lit sky
// faces' own light (observed from the original tools' output). A sample sees a lit sky face when it has a line of
// sight to the centre of one of the face's pieces, the face cut on a world-aligned 64-unit grid; what blocks a plain
// light's ray blocks it. The level is direct style-0 light: it bounces, and minlight comes after it.

#include <light/arghrad.hh>

#include <light/entities.hh>
#include <light/light.hh>
#include <light/trace_embree.hh>

#include <common/bspfile.hh>
#include <common/bsputils.hh>
#include <common/gamedef_kingpin.hh>
#include <common/log.hh>
#include <common/polylib.hh>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace
{
// the size of the world-aligned grid the lit sky faces are cut on
constexpr double piece_size = 64;
// at most this many pieces: a sky box round the whole of the engine's +-4096 world is 98,304
constexpr double max_sun_ambient_pieces = 262144;

// a piece of a lit sky face
struct piece_t
{
    // the piece's centre lifted 1 unit off the face, as surface lights lift theirs
    qvec3f point;
    // the sky face's plane, facing into the room
    qvec3f normal;
    float dist;
    // the sky face's plane number, side and model offset: a face on the same plane and side, at the same offset, never
    // sees the piece
    int64_t planenum;
    int32_t side;
    qvec3f offset;
    // the leaf at point, for the PVS cull; nullptr in a liquid, which is never culled
    const mleaf_t *leaf;
};

// this run's level and pieces (light runs many times in one process: the tests)
std::optional<qvec3f> sky_level;
std::vector<piece_t> pieces;
// which set of pieces is current: a thread's list of pieces from an earlier set is dropped
uint32_t pieces_generation = 0;
// each thread first tries the pieces its last faces saw (neighbouring faces see the same sky), most recent first, at
// most this many. The order changes how many rays are traced, never which samples see a piece
constexpr size_t max_recent_pieces = 64;

// a lit sky face, its winding moved by its model's offset
struct sky_face_t
{
    const mface_t *face;
    polylib::winding3f_t winding;
    qvec3f offset;
};

// the pieces dice cuts a winding with these bounds into, at most: per axis, the cells between the split lines
double piece_count(const aabb3d &bounds)
{
    double count = 1;
    for (int axis = 0; axis < 3; axis++) {
        count *= std::max(1.0, std::floor((bounds.maxs()[axis] - 1) / piece_size) -
                                   std::floor((bounds.mins()[axis] + 1) / piece_size) + 1);
    }
    return count;
}

// cuts the lit sky faces into pieces; false, with none made, when they would be too many or a face is not finite
bool cut_pieces(const mbsp_t *bsp)
{
    // the lit sky faces, bounded before any piece is made. The models' offsets are those light gives them later: a
    // brush entity's origin key
    std::vector<sky_face_t> faces;
    double count = 0;
    for (size_t m = 0; m < bsp->dmodels.size(); m++) {
        const dmodelh2_t &model = bsp->dmodels[m];
        const int64_t end = int64_t(model.firstface) + model.numfaces;
        if (model.firstface < 0 || model.numfaces < 0 || end > int64_t(bsp->dfaces.size())) {
            continue;
        }
        std::optional<qvec3f> offset;
        for (int64_t i = model.firstface; i < end; i++) {
            const mface_t &face = bsp->dfaces[i];
            if (!kingpin::lit_sky(Face_Texinfo(bsp, &face))) {
                continue;
            }
            polylib::winding3f_t winding = polylib::winding3f_t::from_face(bsp, &face);
            if (winding.size() < 3) {
                continue;
            }
            if (!offset) {
                offset = qvec3f{};
                if (const entdict_t *entity = m ? FindEntDictWithKeyPair("model", fmt::format("*{}", m)) : nullptr) {
                    entity->get_vector("origin", *offset);
                }
            }
            for (qvec3f &point : winding) {
                point += *offset;
                if (!std::isfinite(point[0]) || !std::isfinite(point[1]) || !std::isfinite(point[2])) {
                    count = INFINITY;
                }
            }
            if (std::isfinite(count)) {
                count += piece_count(winding.bounds());
            }
            faces.push_back({&face, std::move(winding), *offset});
        }
    }
    if (!(count <= max_sun_ambient_pieces)) {
        return false;
    }

    for (sky_face_t &sky : faces) {
        const qvec3f normal = Face_Normal(bsp, sky.face);
        const float dist = qv::dot(normal, sky.winding.at(0));
        sky.winding.dice(piece_size, [&](polylib::winding3f_t &w) {
            const qvec3f point = w.center() + normal;
            const mleaf_t *leaf = BSP_FindLeafAtPoint(bsp, &bsp->dmodels[0], point);
            const contentflags_t contents = bsp->loadversion->game->create_contents_from_native(leaf->contents);
            // a piece whose centre is inside a brush is seen by no sample
            if (contents.is_solid() || contents.is_sky()) {
                return;
            }
            pieces.push_back({point, normal, dist, sky.face->planenum, sky.face->side, sky.offset,
                contents.is_liquid() ? nullptr : leaf});
        });
    }
    return true;
}
} // namespace

namespace kingpin
{
bool lit_sky(const mtexinfo_t *texinfo)
{
    return texinfo && (texinfo->flags.native_q2 & Q2_SURF_SKY) && (texinfo->flags.native_q2 & Q2_SURF_LIGHT) &&
           texinfo->value != 0;
}

void sky_pieces(const mbsp_t *bsp, const std::optional<qvec3f> &level, std::optional<float> sky_value)
{
    sky_level.reset();
    pieces.clear();
    pieces_generation++;
    if (bsp->loadversion->game != &gamedef_kingpin) {
        return;
    }
    // an all-zero level is no level (observed from the original tools' output)
    if (level && *level != qvec3f{}) {
        if (!cut_pieces(bsp)) {
            // the sky keeps its own light
            logging::print("WARNING: _sun_ambient ignored: the lit sky faces are too large or not finite\n");
            return;
        }
        sky_level = level;
    }

    // without a value the lit sky faces give no light of their own: no surface light is made for a black colour. That
    // also leaves a lit sky face's own lightmap without its surface-light floor, silences a light entity's _surface
    // template on a lit sky texture, and takes the sky faces' own light out of the light grid
    if (!sky_value) {
        for (size_t i = 0; i < bsp->texinfo.size() && i < extended_texinfo_flags.size(); i++) {
            if (lit_sky(&bsp->texinfo[i])) {
                extended_texinfo_flags[i].surflight_color = qvec3b{0, 0, 0};
            }
        }
    }
    if (sky_level) {
        check_sun(bsp);
    }
}

bool sky_light_points(const mbsp_t *, const mface_t *, surfacelight_t &)
{
    return false;
}

void sky_light_style(const mbsp_t *, const mface_t *, surfacelight_t &) { }

lightmap_t *sun_ambient(const mbsp_t *bsp, lightsurf_t &lightsurf)
{
    if (bsp->loadversion->game != &gamedef_kingpin || !sky_level || pieces.empty() ||
        !(lightsurf.object_channel_mask & CHANNEL_MASK_DEFAULT)) {
        return nullptr;
    }
    const mface_t *face = lightsurf.face;
    const qvec3f &offset = lightsurf.modelinfo->offset;
    const bool vis_cull = light_options.visapprox.value() == visapprox_t::VIS && !lightsurf.pvs.empty();
    // a face that casts solid shadows sees nothing on or behind its own plane: its samples, lifted off it, could
    // otherwise see past a convex edge
    const bool solid = ShadowCastingSolidFacesSet().contains(face);

    // the samples that have not seen a piece yet, and those that have
    thread_local std::vector<int> waiting;
    thread_local std::vector<bool> seen;
    thread_local raystream_occlusion_t rs;
    waiting.clear();
    for (size_t i = 0; i < lightsurf.samples.size(); i++) {
        if (!lightsurf.samples[i].occluded) {
            waiting.push_back(int(i));
        }
    }
    seen.assign(lightsurf.samples.size(), false);

    // the pieces this thread's last faces saw, and for each piece the face it was last tried for
    thread_local uint32_t generation = 0;
    thread_local std::vector<size_t> recent;
    thread_local std::vector<uint32_t> tried;
    thread_local uint32_t face_count = 0;
    if (generation != pieces_generation) {
        generation = pieces_generation;
        recent.clear();
        tried.assign(pieces.size(), 0);
        face_count = 0;
    }
    face_count++;

    lightmap_t *lightmap = nullptr;
    // traces the waiting samples to piece k, once per face; the samples that see it get the level
    const auto try_piece = [&](size_t k) {
        if (tried[k] == face_count) {
            return;
        }
        tried[k] = face_count;
        const piece_t &piece = pieces[k];
        if ((piece.planenum == face->planenum && piece.side == face->side && piece.offset == offset) ||
            (solid && qv::dot(lightsurf.plane.normal, piece.point) - lightsurf.plane.dist <= 0) ||
            (vis_cull && piece.leaf && !Pvs_LeafVisible(bsp, lightsurf.pvs, piece.leaf))) {
            return;
        }
        rs.clearPushedRays();
        for (int i : waiting) {
            const qvec3f &point = lightsurf.samples[i].point;
            const qvec3f dir = piece.point - point;
            const float dist = qv::length(dir);
            // a sample behind the sky face would see it through the sky brush
            if (qv::dot(piece.normal, point) - piece.dist <= 0 || dist == 0) {
                continue;
            }
            rs.pushRay(i, point, dir / dist, dist);
        }
        if (!rs.numPushedRays()) {
            return;
        }
        rs.tracePushedRaysOcclusion(lightsurf.modelinfo, CHANNEL_MASK_DEFAULT);
        bool any_seen = false;
        for (size_t j = 0; j < rs.numPushedRays(); j++) {
            if (rs.getPushedRayOccluded(j)) {
                continue;
            }
            if (!lightmap) {
                lightmap = Lightmap_ForStyle(&lightsurf.lightmapsByStyle, 0, &lightsurf);
            }
            const int i = rs.getRay(j).index;
            lightmap->samples[i].color += *sky_level;
            lightmap->bounce_color += *sky_level;
            seen[i] = true;
            any_seen = true;
        }
        if (any_seen) {
            std::erase_if(waiting, [](int i) { return seen[i]; });
            std::erase(recent, k);
            recent.insert(recent.begin(), k);
            if (recent.size() > max_recent_pieces) {
                recent.pop_back();
            }
        }
    };
    thread_local std::vector<size_t> first;
    first = recent;
    for (size_t k : first) {
        if (waiting.empty()) {
            break;
        }
        try_piece(k);
    }
    for (size_t k = 0; k < pieces.size() && !waiting.empty(); k++) {
        try_piece(k);
    }
    return lightmap;
}
} // namespace kingpin
