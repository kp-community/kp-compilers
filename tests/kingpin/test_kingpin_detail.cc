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

// Detail brushes seal the map against leaks as the original compiler's do, and they split nothing for vis (observed
// from the original tools' output). Every solid leaf is written as SOLID (0x1).

#include "kingpin_test.hh"

#include <qbsp/qbsp.hh>
#include <common/bsputils.hh>
#include <common/prtfile.hh>

#include <string>
#include <tuple>
#include <utility>
#include <vector>

class kingpinDetail : public kingpin_test
{
};

static const std::string wall = "kpc/wall 0 0 0 1 1 0 0 0";
static const std::string detail_solid = "kpc/wall 0 0 0 1 1 134217729 0 0";

// a room from (0 0 0) to (length 512 256) inside walls 16 thick around the given world brushes, with a player start
// and a light every 512 units along x; the +x wall's faces are east, and there is no +x wall when east is empty
static std::string room_map(double length, const std::string &east, const std::string &world_brushes = {})
{
    const std::string floor = "kpc/floor 0 0 0 1 1 0 0 0";
    std::string map = "{\n\"classname\" \"worldspawn\"\n" + KingpinBox({-16, -16, -16}, {length + 16, 528, 0}, floor) +
                      KingpinBox({-16, -16, 256}, {length + 16, 528, 272}, floor) +
                      KingpinBox({-16, -16, 0}, {0, 528, 256}, wall) + KingpinBox({0, -16, 0}, {length, 0, 256}, wall) +
                      KingpinBox({0, 512, 0}, {length, 528, 256}, wall);
    if (!east.empty()) {
        map += KingpinBox({length, -16, 0}, {length + 16, 528, 256}, east);
    }
    map += world_brushes + "}\n{\n\"classname\" \"info_player_start\"\n\"origin\" \"64 64 40\"\n}\n";
    for (double x = 256; x < length; x += 512) {
        map += fmt::format("{{\n\"classname\" \"light\"\n\"origin\" \"{} 256 200\"\n\"light\" \"300\"\n}}\n", x);
    }
    return map;
}

// "sealed" when the compile of bsp wrote a .prt and no leak file (.pts), "leaked" when it wrote a leak file and no .prt
static std::string seal_state(const fs::path &bsp)
{
    const bool prt = fs::exists(fs::path(bsp).replace_extension("prt"));
    const bool pts = fs::exists(fs::path(bsp).replace_extension("pts"));
    if (prt != pts) {
        return prt ? "sealed" : "leaked";
    }
    return fmt::format(".prt {}, .pts {}", prt, pts);
}

// the face of the world at point facing normal
static const mface_t *face_at(const mbsp_t &bsp, const qvec3d &point, const qvec3d &normal)
{
    return BSP_FindFaceAtPoint(&bsp, &bsp.dmodels[0], point, normal);
}

TEST_F(kingpinDetail, sealedByDetail)
{
    const auto [bsp, data] = KingpinCompile("kp_detail_seal.map");
    EXPECT_EQ(seal_state(bsp), "sealed");
    EXPECT_EQ(KingpinLogCount("Reached occupant"), 0);
    // the detail +x wall's room side is written, its void side is not
    EXPECT_NE(face_at(data, {512, 256, 128}, {-1, 0, 0}), nullptr);
    EXPECT_EQ(face_at(data, {528, 256, 128}, {1, 0, 0}), nullptr);

    // the mapper's option wins: the map leaks through the +x wall
    const fs::path off = KingpinCompile("kp_detail_seal.map", {"-detailseal", "0"}).bsp;
    EXPECT_EQ(seal_state(off), "leaked");
    EXPECT_EQ(KingpinLogCount("Reached occupant"), 1);
}

// after a Kingpin compile with -detailseal on, upstream's Quake II compile of the same map keeps upstream's rule:
// detail brushes do not seal, and the map leaks through the +x wall
TEST_F(kingpinDetail, otherGamesUnchanged)
{
    EXPECT_EQ(seal_state(KingpinCompile("kp_detail_seal.map").bsp), "sealed");

    const fs::path q2 = KingpinTestDir() / "q2.bsp";
    InitQBSP({"", "-noverbose", "-q2bsp", "-path", KingpinMapsDir().string(),
        (KingpinMapsDir() / "kp_detail_seal.map").string(), q2.string()});
    ProcessFile();
    EXPECT_EQ(seal_state(q2), "leaked");
}

// the light inside the detail pillar is ignored, as one inside a structural brush is
TEST_F(kingpinDetail, entityInsideDetail)
{
    const auto [bsp, data] = KingpinCompile("kp_detail_seal.map");
    EXPECT_EQ(seal_state(bsp), "sealed");
    EXPECT_EQ(KingpinLeaf(data, {320, 128, 128})->contents, 0x1);
    // the void beyond the -x wall
    EXPECT_EQ(KingpinLeaf(data, {-64, 256, 128})->contents, 0x1);
}

// the detail box in the void is solid with the void around it and writes no face
TEST_F(kingpinDetail, detailOutsideHull)
{
    const mbsp_t data = KingpinCompile("kp_detail_seal.map").data;
    const qvec3d centre{816, 256, 128};
    EXPECT_EQ(KingpinLeaf(data, centre)->contents, 0x1);
    // beyond the detail +x wall
    EXPECT_EQ(KingpinLeaf(data, {560, 256, 128})->contents, 0x1);
    for (int axis = 0; axis < 3; axis++) {
        for (const double sign : {-1.0, 1.0}) {
            qvec3d normal{};
            normal[axis] = sign;
            EXPECT_EQ(face_at(data, centre + normal * 32, normal), nullptr) << normal;
        }
    }
}

// the closet closed off by detail walls with no entity in it is filled: none of its six inner surfaces is written
TEST_F(kingpinDetail, detailClosedPocket)
{
    const mbsp_t data = KingpinCompile("kp_detail_seal.map").data;
    EXPECT_EQ(KingpinLeaf(data, {64, 448, 128})->contents, 0x1);
    // floor, ceiling, the -x and +y walls, and the closet sides of the two detail walls
    const std::vector<std::pair<qvec3d, qvec3d>> inner{{{64, 448, 0}, {0, 0, 1}}, {{64, 448, 256}, {0, 0, -1}},
        {{0, 448, 128}, {1, 0, 0}}, {{64, 512, 128}, {0, -1, 0}}, {{128, 448, 128}, {-1, 0, 0}},
        {{64, 384, 128}, {0, 1, 0}}};
    for (const auto &[point, normal] : inner) {
        EXPECT_EQ(face_at(data, point, normal), nullptr) << point;
    }
    // the detail walls' room sides
    EXPECT_NE(face_at(data, {144, 448, 128}, {1, 0, 0}), nullptr);
    EXPECT_NE(face_at(data, {64, 368, 128}, {0, -1, 0}), nullptr);
}

// what vis is given: the .prt's clusters and portals, the areas, and the cluster and area of each point
struct vis_layout_t
{
    int clusters;
    size_t portals;
    size_t areas;
    std::vector<int> point_clusters;
    std::vector<int> point_areas;
};

static vis_layout_t vis_layout(
    const fs::path &map, const std::vector<std::string> &extra, const std::vector<qvec3d> &points)
{
    const auto [bsp, data] = KingpinCompile(map, extra);
    const prtfile_t prt = LoadPrtFile(fs::path(bsp).replace_extension("prt"), data.loadversion);
    vis_layout_t layout{prt.portalleafs, prt.portals.size(), data.dareas.size(), {}, {}};
    for (const qvec3d &point : points) {
        layout.point_clusters.push_back(KingpinLeaf(data, point)->cluster);
        layout.point_areas.push_back(KingpinLeaf(data, point)->area);
    }
    return layout;
}

// the layout of map with the defaults, after checking that -detailseal 0 gives the same
static vis_layout_t layout_same_without_detailseal(const fs::path &map, const std::vector<qvec3d> &points)
{
    const vis_layout_t off = vis_layout(map, {"-detailseal", "0"}, points);
    const vis_layout_t on = vis_layout(map, {}, points);
    EXPECT_EQ(on.clusters, off.clusters) << map;
    EXPECT_EQ(on.portals, off.portals) << map;
    EXPECT_EQ(on.areas, off.areas) << map;
    EXPECT_EQ(on.point_clusters, off.point_clusters) << map;
    EXPECT_EQ(on.point_areas, off.point_areas) << map;
    return on;
}

// a full-height detail wall leaves the room one cluster; a doorway closed by a detail brush is solid, as one closed
// by a structural brush is
TEST_F(kingpinDetail, detailSplitsNothing)
{
    const std::vector<qvec3d> halves{{256, 256, 64}, {768, 256, 64}};
    const vis_layout_t divided = layout_same_without_detailseal("kp_detail_divided.map", halves);
    EXPECT_EQ(divided.clusters, 1);
    EXPECT_EQ(divided.portals, 0);
    EXPECT_EQ(divided.point_clusters[0], divided.point_clusters[1]);

    // a structural partition at x = 512 with a 64 x 128 doorway, the doorway closed by a detail solid brush
    const fs::path doorway = KingpinTestDir() / "detail_doorway.map";
    const std::string partition = KingpinBox({504, 0, 0}, {520, 224, 256}, wall) +
                                  KingpinBox({504, 288, 0}, {520, 512, 256}, wall) +
                                  KingpinBox({504, 224, 128}, {520, 288, 256}, wall);
    KingpinWriteText(
        doorway, room_map(1024, wall, partition + KingpinBox({504, 224, 0}, {520, 288, 128}, detail_solid)));
    const vis_layout_t closed = layout_same_without_detailseal(doorway, halves);
    EXPECT_EQ(closed.clusters, 2);
    EXPECT_EQ(closed.portals, 0);
}

// which +x walls seal a 512 x 512 x 256 room, by the contents and surface flags on all their faces
TEST_F(kingpinDetail, sealingContents)
{
    // name, "contents flags" ("" for no +x wall), seals
    const std::vector<std::tuple<std::string, std::string, bool>> kinds{{"solid", "1 0", true},
        {"detail", "134217729 0", true}, {"none", "", false}, {"window", "2 0", false},
        {"detailwindow", "134217730 0", false}, {"mist", "64 0", false}, {"detailmist", "134217792 0", false},
        {"water", "32 8", false}, {"slime", "16 8", false}, {"lava", "8 8", false}, {"playerclip", "65536 0", false},
        {"monsterclip", "131072 0", false}, {"trans33", "1 16", false}, {"trans66", "1 32", false},
        {"alpha", "1 4096", false}, {"aux", "4 0", false}, {"detailglass", "134217729 16", false}};
    for (const auto &[name, contents, seals] : kinds) {
        const fs::path map = KingpinTestDir() / fmt::format("wall_{}.map", name);
        KingpinWriteText(map, room_map(512, contents.empty() ? "" : fmt::format("kpc/wall 0 0 0 1 1 {} 0", contents)));
        EXPECT_EQ(seal_state(KingpinCompile(map).bsp), seals ? "sealed" : "leaked") << name;
    }
}
