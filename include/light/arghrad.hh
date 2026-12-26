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

#include <common/qvec.hh>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct mbsp_t;
struct mface_t;
struct mtexinfo_t;
struct surfacelight_t;
class light_t;
class lightmap_t;
struct lightsurf_t;

// kpc-light: Kingpin's default arguments, then the mapper's; ArghRad's and Kingpin's own options (-classic, -noextra,
// -nocurve, -gamedir, ...) become upstream's or are noted once and dropped; then light_main
int kpc_light_main(const std::vector<std::string> &args);

namespace kingpin
{
// LoadEntities, after the worldspawn keys: the map's indices checked (check_bsp_indices), then ArghRad's worldspawn
// keys, then light_defaults; one warning per mis-cased light or worldspawn key (with its count). Nothing for other
// games.
void light_worldspawn(const mbsp_t *bsp);
// Kingpin's light defaults as game defaults (a worldspawn key or an option wins), or -classic's
void light_defaults(const mbsp_t *bsp);
// light_defaults, last: the options that would leave a face without its 16-unit lightmap are refused, their worldspawn
// keys ignored with a warning; then Kingpin's fine lightmaps (upstream's DECOUPLED_LM). A worldspawn
// _world_units_per_luxel is the map's luxel size (an option wins); a key's size outside 4-128 units, or not finite, is
// left to the map's with one warning per key and its count, an option's is refused; a map whose faces carry a size
// and that has no map-wide size gets 16, with a notice. No fine lightmaps when no size is set.
void lightmap_defaults(const mbsp_t *bsp);
// once per run, from the first sun (worldspawn keys or a light entity) or _sun_ambient: a warning when no sky face lets
// it through
void check_sun(const mbsp_t *bsp);
// light_worldspawn, last: the lit sky faces (SKY and LIGHT with a nonzero value) of a Kingpin map cut into pieces on
// world-aligned grids, counted from the faces' bounds before any is made. sky_value is the sky's own light: none,
// off (the faces give no light of their own); 0, each face's own value; above 0, that value in place of each
// face's. With it the faces emit from pieces of the sky light's own size (sky_light_points, sky_light_style).
// With worldspawn _sun_ambient's level (not all zero) sun_ambient also lights what sees a 64-unit piece (observed
// from the original tools' output; the sun warning). Too many pieces, or a face that is not finite: no pieces for
// that purpose, with a warning; each lit sky face then lights from its centre, upstream's way, at its own value and
// surflightskyscale (a value in place of the faces' is not applied; a failed _sun_ambient cut leaves the level out
// and the sky lit, whatever sky_value says). Nothing for other games.
void sky_pieces(const mbsp_t *bsp, const std::optional<qvec3f> &level, std::optional<float> sky_value);
// MakeSurfaceLight, for a new surface light: a lit sky face cut by sky_pieces emits from its pieces' centres, those
// inside a brush left out but counted (light's points and points_before_culling); returns whether it did. False,
// leaving light alone, for other faces and games
bool sky_light_points(const mbsp_t *bsp, const mface_t *face, surfacelight_t &light);
// MakeSurfaceLight, after each style it adds: for a face sky_light_points gave pieces, that style
// (light.styles.back()) shines with the emitter's cosine, directional and not rescaled, at surflightskyscale and,
// for a sky_value above 0, at that value in place of the face's (observed from the original tools' output);
// nothing otherwise
void sky_light_style(const mbsp_t *bsp, const mface_t *face, surfacelight_t &light);
// DirectLightFace, after the face's lights: adds the level to the style-0 samples of lightsurf that have a line of
// sight to a piece's centre, and to the light they bounce; returns the style-0 lightmap it added to, for the caller to
// keep, or nullptr (always for other games)
lightmap_t *sun_ambient(const mbsp_t *bsp, lightsurf_t &lightsurf);
// whether texinfo is a lit sky face's: SKY and LIGHT with a nonzero value
bool lit_sky(const mtexinfo_t *texinfo);
// whether bsp has a lit sky face, one that lets the sun through
bool lit_sky_face(const mbsp_t *bsp);
// LoadEntities, after a light's own keys: ArghRad's meanings of its keys. Nothing for other games.
void light_entity(const mbsp_t *bsp, light_t &light);
// whether LoadEntities' escape pass rewrites the entity values: not for Kingpin, whose light writes them back as read
// (a path's \b stays); for other games, yes
bool parses_escapes(const mbsp_t *bsp);
// the surface flag whose faces the trace alpha-tests: Kingpin's SURF_ALPHA, Quake II's ALPHATEST for other games
int32_t alphatest_flag(const mbsp_t *bsp);
// whether a sky face lets the sun through only with LIGHT and a nonzero value: always for Kingpin, else
// -arghradcompat
bool sky_needs_light(const mbsp_t *bsp);
// the numbers of a key's value, if it holds only finite numbers (read in the classic locale)
std::optional<std::vector<double>> numbers(const std::string &value);
// kpc_light_main, after light wrote the map: each face of a Kingpin map that light left without a lightmap because it
// cannot use its texture axes (qbsp's projection test), and that the engine reads a lightmap for (not SKY or WARP),
// gets a style-0 lightmap of one tone at its 16-unit size with two more luxels on each axis, appended to the lighting
// lump: the luxel mean of the style-0 lightmaps of the lit faces sharing an edge with it, else of every lit face's. A
// face whose geometry or texture coordinates are out of the engine's range keeps none. Returns how many faces got one;
// 0 for other games.
size_t flat_lightmaps(mbsp_t &bsp);
// kpc_light_main, after flat_lightmaps: a Kingpin map's lighting that holds any lightmap ends with the renderer's
// margin (zero bytes). Returns whether it was appended; false for other games.
bool append_lighting_margin(mbsp_t &bsp);
} // namespace kingpin
