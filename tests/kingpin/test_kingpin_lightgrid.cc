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

// The light grid (-lightgrid, the LIGHTGRID_OCTREE lump) in kpc-light's Kingpin maps.

#include "kingpin_test.hh"

#include <light/light.hh>
#include <common/bsputils.hh>
#include <common/lightgrid.hh>

#include <algorithm>
#include <cmath>

class kingpinLightgrid : public kingpin_test
{
};

static kingpin_compiled_t compile_text(const std::string &name, const std::string &text)
{
    const fs::path map = KingpinTestDir() / name;
    KingpinWriteText(map, text);
    return KingpinCompile(map);
}

static kingpin_compiled_t light_text(
    const std::string &name, const std::string &text, const std::vector<std::string> &light_args = {})
{
    return KingpinLightBsp(compile_text(name, text).bsp, light_args);
}

// the light grid in bsp, if it has one
static std::optional<lightgrid_octree_t> grid_of(const fs::path &bsp)
{
    return BSPX_LightgridOctree(KingpinBspx(bsp));
}

// the colour of style at the grid point nearest point (black when that point has no such style)
static qvec3d grid_at(const lightgrid_octree_t &grid, const qvec3d &point, int style = 0)
{
    const std::optional<bspx_lightgrid_samples_t> samples = Lightgrid_SampleAtPoint(grid, point);
    EXPECT_TRUE(samples && !samples->occluded) << point;
    if (samples) {
        for (int i = 0; i < samples->used_samples; i++) {
            if (samples->samples_by_style[i].style == style) {
                return qvec3d(samples->samples_by_style[i].color);
            }
        }
    }
    return {};
}

// the luxel of the floor's 16-unit lightmap nearest point (style 0)
static qvec3d floor_luxel(const mbsp_t &bsp, const qvec3d &point)
{
    const mface_t *face = BSP_FindFaceAtPoint(&bsp, &bsp.dmodels.at(0), point, {0, 0, 1});
    EXPECT_NE(face, nullptr) << point;
    if (!face) {
        return {};
    }
    const faceextents_t extents(*face, bsp, LMSCALE_DEFAULT);
    const qvec2f at = extents.worldToLMCoord(point);
    const int x = std::clamp(int(std::lround(at[0])), 0, extents.width() - 1);
    const int y = std::clamp(int(std::lround(at[1])), 0, extents.height() - 1);
    return qvec3d(LM_Sample(&bsp, face, nullptr, extents, face->lightofs, {x, y}));
}

// each face's lightmap bytes, all its styles (none for a face without a lightmap)
static std::vector<std::vector<uint8_t>> lightmaps_of(const mbsp_t &bsp)
{
    std::vector<std::vector<uint8_t>> result;
    for (const mface_t &face : bsp.dfaces) {
        const size_t styles = std::count_if(face.styles.begin(), face.styles.end(), [](uint8_t s) { return s != 255; });
        const size_t bytes = 3 * styles * faceextents_t(face, bsp, LMSCALE_DEFAULT).numsamples();
        std::vector<uint8_t> &lightmap = result.emplace_back();
        if (face.lightofs < 0) {
            continue;
        }
        const size_t end = size_t(face.lightofs) + bytes;
        EXPECT_LE(end, bsp.dlightdata.size());
        if (end <= bsp.dlightdata.size()) {
            lightmap.assign(bsp.dlightdata.begin() + face.lightofs, bsp.dlightdata.begin() + end);
        }
    }
    return result;
}

static double sum(const qvec3d &c)
{
    return c[0] + c[1] + c[2];
}

TEST_F(kingpinLightgrid, onlyWithOption)
{
    const kingpin_compiled_t room = KingpinCompile("kp_light_room.map");
    EXPECT_FALSE(grid_of(KingpinLightBsp(room.bsp).bsp));

    const std::optional<lightgrid_octree_t> grid = grid_of(KingpinLightBsp(room.bsp, {"-lightgrid"}).bsp);
    ASSERT_TRUE(grid);
    EXPECT_EQ(grid->header.grid_dist, qvec3f(32, 32, 32));
    // the world model's faces span the room's inside, 512 x 512 x 256 from the origin: the grid's points start there
    // and their cells reach its far side
    EXPECT_EQ(grid->header.grid_mins, qvec3f(0, 0, 0));
    EXPECT_EQ(grid->header.grid_size, qvec3i(16, 16, 8));
}

// with the grid, every face keeps the lightmap it has without it; two runs without the grid give every face the same
// bytes, so the comparison is exact (one compile, lit three times, the grid last)
TEST_F(kingpinLightgrid, changesNoLightmap)
{
    const kingpin_compiled_t room = KingpinCompile("kp_light_room.map");
    const std::vector<std::vector<uint8_t>> first = lightmaps_of(KingpinLightBsp(room.bsp).data);
    const std::vector<std::vector<uint8_t>> second = lightmaps_of(KingpinLightBsp(room.bsp).data);
    ASSERT_EQ(first, second);
    EXPECT_EQ(lightmaps_of(KingpinLightBsp(room.bsp, {"-lightgrid"}).data), first);
}

// with the grid a sky face has no lightmap (the engine draws none on sky) and so bounces no light; without bounce the
// other faces keep their bytes (a sky brush under the room's ceiling)
TEST_F(kingpinLightgrid, skyLosesLightmap)
{
    const kingpin_compiled_t room = compile_text(
        "sky.map", KingpinRoomMap(KingpinBox({224, 224, 240}, {288, 288, 256}, "kpc/sky 0 0 0 1 1 0 4 0")));
    const std::vector<std::vector<uint8_t>> plain = lightmaps_of(KingpinLightBsp(room.bsp, {"-bounce", "0"}).data);
    const mbsp_t data = KingpinLightBsp(room.bsp, {"-bounce", "0", "-lightgrid"}).data;
    const std::vector<std::vector<uint8_t>> grid = lightmaps_of(data);
    ASSERT_EQ(grid.size(), plain.size());
    size_t sky = 0;
    for (size_t i = 0; i < grid.size(); i++) {
        if (Face_Texinfo(&data, &data.dfaces[i])->flags.native_q2 & Q2_SURF_SKY) {
            EXPECT_FALSE(plain[i].empty()) << "face " << i;
            EXPECT_EQ(data.dfaces[i].lightofs, -1) << "face " << i;
            sky++;
        } else {
            EXPECT_EQ(grid[i], plain[i]) << "face " << i;
        }
    }
    EXPECT_GT(sky, 0);
}

// under a light straight above, the grid 8 units over the floor against the floor's luxel: the grid takes the
// brightest side of its cube and the luxel the angle term, so only a scale error leaves 0.5 to 2
TEST_F(kingpinLightgrid, againstFloor)
{
    const kingpin_compiled_t lit = KingpinLight("kp_light_room.map", {"-lightgrid"});
    const std::optional<lightgrid_octree_t> grid = grid_of(lit.bsp);
    ASSERT_TRUE(grid);
    const qvec3d floor = floor_luxel(lit.data, {384, 256, 0});
    ASSERT_GT(sum(floor), 0);
    const double ratio = sum(grid_at(*grid, {384, 256, 8})) / sum(floor);
    EXPECT_GT(ratio, 0.5);
    EXPECT_LT(ratio, 2);
}

// worldspawn light adds to the grid as it adds to the floor
TEST_F(kingpinLightgrid, worldspawnLight)
{
    std::string ambient = KingpinRoomMap({});
    const std::string worldspawn = "\"classname\" \"worldspawn\"\n";
    ambient.insert(ambient.find(worldspawn) + worldspawn.size(), "\"light\" \"30\"\n");
    const kingpin_compiled_t plain = light_text("plain.map", KingpinRoomMap({}), {"-lightgrid"});
    const kingpin_compiled_t added = light_text("ambient.map", ambient, {"-lightgrid"});
    const std::optional<lightgrid_octree_t> plain_grid = grid_of(plain.bsp), added_grid = grid_of(added.bsp);
    ASSERT_TRUE(plain_grid && added_grid);

    const qvec3d at{256, 128, 0}, above{256, 128, 8};
    const qvec3d floor_rise = floor_luxel(added.data, at) - floor_luxel(plain.data, at);
    const qvec3d grid_rise = grid_at(*added_grid, above) - grid_at(*plain_grid, above);
    for (int i = 0; i < 3; i++) {
        EXPECT_GT(floor_rise[i], 25);
        EXPECT_NEAR(grid_rise[i], floor_rise[i], 0.1 * floor_rise[i]) << "channel " << i;
    }
}

// minlight as a floor (-addmin 0; no Kingpin key or option sets it) raises each colour of a grid point to it and adds
// nothing to a brighter one (without bounce, which would carry the faces' floor into the grid)
TEST_F(kingpinLightgrid, minlightFloor)
{
    const std::optional<lightgrid_octree_t> plain =
        grid_of(KingpinLight("kp_light_room.map", {"-lightgrid", "-bounce", "0"}).bsp);
    const std::optional<lightgrid_octree_t> floor = grid_of(
        KingpinLight("kp_light_room.map", {"-lightgrid", "-bounce", "0", "-minlight", "0.5", "-addmin", "0"}).bsp);
    EXPECT_FALSE(light_options.addminlight.value());
    ASSERT_TRUE(plain && floor);
    for (const qvec3d &point : {qvec3d{128, 256, 8}, qvec3d{384, 256, 8}, qvec3d{256, 128, 8}, qvec3d{32, 32, 8}}) {
        const qvec3d below = grid_at(*plain, point), raised = grid_at(*floor, point);
        for (int i = 0; i < 3; i++) {
            EXPECT_NEAR(raised[i], std::max(below[i], 64.0), 1) << point << " channel " << i;
        }
    }
}

// a light with a style: the grid point near it carries that style beside style 0
TEST_F(kingpinLightgrid, style)
{
    const std::string flicker =
        "{\n\"classname\" \"light\"\n\"origin\" \"128 128 128\"\n\"light\" \"300\"\n\"style\" \"6\"\n}\n";
    const std::optional<lightgrid_octree_t> grid =
        grid_of(light_text("style.map", KingpinRoomMap({}, flicker), {"-lightgrid"}).bsp);
    ASSERT_TRUE(grid);
    EXPECT_GT(sum(grid_at(*grid, {128, 128, 64}, 0)), 0);
    EXPECT_GT(sum(grid_at(*grid, {128, 128, 64}, 6)), 0);
}

// no grid colour passes the 196 clamp next to a 64 x 64 surface light of 10,000 under the ceiling
TEST_F(kingpinLightgrid, clamp)
{
    const std::string patch = KingpinBox({224, 224, 248}, {288, 288, 256}, "kpc/light_warm 0 0 0 1 1 0 1 10000");
    const std::optional<lightgrid_octree_t> grid =
        grid_of(light_text("patch.map", KingpinRoomMap(patch), {"-lightgrid"}).bsp);
    ASSERT_TRUE(grid);
    int brightest = 0;
    for (const lightgrid_leaf_t &leaf : grid->leafs) {
        for (const bspx_lightgrid_samples_t &samples : leaf.samples) {
            for (int i = 0; i < samples.used_samples; i++) {
                const qvec3b &c = samples.samples_by_style[i].color;
                brightest = std::max({brightest, int(c[0]), int(c[1]), int(c[2])});
            }
        }
    }
    EXPECT_EQ(brightest, 196);
}
