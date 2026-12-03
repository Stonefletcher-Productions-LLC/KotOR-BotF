/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <array>
#include <gtest/gtest.h>

#include "reone/game/pathfinder.h"
#include "reone/graphics/walkmesh.h"

using namespace reone;
using namespace reone::game;

void checkAdjecent(const Uniface &face, std::array<uint32_t, 3> ref) {
    for (uint32_t i = 0; i < 3; ++i) {
        EXPECT_EQ(face.adjecent[i], ref[i]);
    }
}

TEST(Pathfinder, should_find_shortest_path) {
    // Build a square subdivided into 8 triangles.
    Pathfinder pf;

    pf.uni.vertices = {
        // Center.
        {1.0f, 1.0f, 0.0f}, // 0
        // Vertices in clockwise order starting from the bottom left.
        {0.0f, 0.0f, 0.0f}, // 1
        {0.0f, 1.0f, 0.0f}, // 2
        {0.0f, 2.0f, 0.0f}, // 3
        {1.0f, 2.0f, 0.0f}, // 4
        {2.0f, 2.0f, 0.0f}, // 5
        {2.0f, 1.0f, 0.0f}, // 6
        {2.0f, 0.0f, 0.0f}, // 7
        {1.0f, 0.0f, 0.0f}, // 8
    };

    // Faces in clockwise order starting from the bottom left.
    pf.uni.faces = {
        {{0, 1, 2}}, // 0
        {{0, 2, 3}}, // 1
        {{0, 3, 4}}, // 2
        {{0, 4, 5}}, // 3
        {{0, 5, 6}}, // 4
        {{0, 6, 7}}, // 5
        {{0, 7, 8}}, // 6
        {{0, 8, 1}}, // 7
    };

    // Single room for all faces.
    pf.uni.rooms = {{0, 8, {0.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f}}};

    // Build adjecency lists.
    for (Uniface &face : pf.uni.faces) {
        for (uint32_t i = 0; i < 3; ++i) {
            face.adjecent[i] = UINT32_MAX;
        }
    }
    uniwalkFinalize(pf.uni);

    checkAdjecent(pf.uni.faces[0], {7, UINT32_MAX, 1});
    checkAdjecent(pf.uni.faces[1], {0, UINT32_MAX, 2});
    checkAdjecent(pf.uni.faces[2], {1, UINT32_MAX, 3});
    checkAdjecent(pf.uni.faces[3], {2, UINT32_MAX, 4});
    checkAdjecent(pf.uni.faces[4], {3, UINT32_MAX, 5});
    checkAdjecent(pf.uni.faces[5], {4, UINT32_MAX, 6});
    checkAdjecent(pf.uni.faces[6], {5, UINT32_MAX, 7});
    checkAdjecent(pf.uni.faces[7], {6, UINT32_MAX, 0});

    pf.paths.resize(1);

    // Find a path from face 0 to face 5.
    glm::vec3 current = {0.2f, 0.8f, 0.0f};
    glm::vec3 dest = {1.8f, 0.8f, 0.0f};
    std::optional<Path> path = createPath(pf, current, dest);
    EXPECT_TRUE(path);

    // The funnel algorithm should determine that there is a straight line from
    // current to dest.
    glm::vec3 v0 = getNextPathPoint(pf, *path);
    EXPECT_EQ(v0, dest);

    // The actual path is a sequence of faces.
    AStarPath &astarPath = pf.paths[path->index];
    std::vector<uint32_t> expectedPath = {
        0, 7, 6, 5};
    EXPECT_EQ(astarPath.faces, expectedPath);
}

TEST(Pathfinder, walkmesh_elevation_searches_every_room_and_picks_the_nearest_level) {
    // Two stacked unit squares: a floor at z=0 and a gallery at z=8, in
    // separate rooms, as a sewer's lower and upper levels are.
    Pathfinder pf;
    pf.uni.vertices = {
        {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 8.0f}, {0.0f, 1.0f, 8.0f}, {1.0f, 1.0f, 8.0f}, {1.0f, 0.0f, 8.0f},
    };
    pf.uni.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{4, 5, 6}}, {{4, 6, 7}}};
    pf.uni.rooms = {{0, 2, {0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}},
                    {2, 4, {0.0f, 0.0f, 8.0f}, {1.0f, 1.0f, 8.0f}}};

    auto low = walkmeshElevationAt(pf.uni, {0.5f, 0.25f}, 1.0f);
    ASSERT_TRUE(low.has_value());
    EXPECT_NEAR(*low, 0.0f, 1e-4f);
    // A mover on the floor asking for a point of the gallery (z=8) by x, y
    // alone gets the level nearest to it, and a mover up there the gallery.
    auto high = walkmeshElevationAt(pf.uni, {0.5f, 0.25f}, 7.0f);
    ASSERT_TRUE(high.has_value());
    EXPECT_NEAR(*high, 8.0f, 1e-4f);
    // A z far below both rooms' boxes still finds the floor: the old probe
    // (the room box test on x, y, z) found nothing there.
    auto below = walkmeshElevationAt(pf.uni, {0.5f, 0.25f}, -20.0f);
    ASSERT_TRUE(below.has_value());
    EXPECT_NEAR(*below, 0.0f, 1e-4f);
    EXPECT_FALSE(walkmeshElevationAt(pf.uni, {3.0f, 3.0f}, 0.0f).has_value());
}

TEST(Pathfinder, two_points_are_joined_only_when_their_faces_share_a_region) {
    // Upstream #356: two squares of two triangles each, apart.
    Pathfinder pf;
    pf.uni.vertices = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {5.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f}, {6.0f, 1.0f, 0.0f}, {5.0f, 1.0f, 0.0f}};
    pf.uni.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{4, 5, 6}}, {{4, 6, 7}}};
    pf.uni.rooms = {{0, 4, {0.0f, 0.0f, 0.0f}, {6.0f, 1.0f, 0.0f}}};
    for (Uniface &face : pf.uni.faces) {
        for (uint32_t i = 0; i < 3; ++i) {
            face.adjecent[i] = UINT32_MAX;
        }
    }
    uniwalkFinalize(pf.uni);

    EXPECT_TRUE(pathExists(pf, {0.8f, 0.2f, 0.0f}, {0.2f, 0.8f, 0.0f})) << "across the shared edge";
    EXPECT_FALSE(pathExists(pf, {0.5f, 0.2f, 0.0f}, {5.5f, 0.2f, 0.0f})) << "two islands";
    EXPECT_FALSE(pathExists(pf, {0.5f, 0.2f, 0.0f}, {3.0f, 0.5f, 0.0f})) << "off the walkmesh";
}

// A flat room's box has no height. A position a few centimetres above or below
// its floor, within the lift of the downward cast, still lies on the floor and
// a path leaves from it; a position half a metre up does not.
TEST(Pathfinder, a_position_just_off_a_flat_floor_lies_on_it) {
    Pathfinder pf;
    pf.uni.vertices = {
        {0.0f, 0.0f, 0.0f},
        {0.0f, 2.0f, 0.0f},
        {10.0f, 2.0f, 0.0f},
        {10.0f, 0.0f, 0.0f},
    };
    pf.uni.faces = {
        {{0, 1, 2}},
        {{0, 2, 3}},
    };
    pf.uni.rooms = {{0, 2, {0.0f, 0.0f, 0.0f}, {10.0f, 2.0f, 0.0f}}};
    for (Uniface &face : pf.uni.faces) {
        for (uint32_t i = 0; i < 3; ++i) {
            face.adjecent[i] = UINT32_MAX;
        }
    }
    uniwalkFinalize(pf.uni);

    const glm::vec3 dest {9.0f, 1.0f, 0.0f};
    EXPECT_TRUE(pathExists(pf, glm::vec3(1.0f, 1.0f, 0.0f), dest));
    EXPECT_TRUE(pathExists(pf, glm::vec3(1.0f, 1.0f, 0.05f), dest));
    EXPECT_TRUE(pathExists(pf, glm::vec3(1.0f, 1.0f, -0.05f), dest));
    EXPECT_FALSE(pathExists(pf, glm::vec3(1.0f, 1.0f, 0.5f), dest));
}

namespace {

// Co-op fork: one room of two walkable squares, x 0..2 and x 2..4 over y 0..2,
// whose shared side has its own vertices 2 cm apart, as the wreck's hulls in
// unk_m41ab stand on seams of one room's mesh. With wall set an upright
// non-walkable wall of the room, 3 m tall (or tall high), stands on the seam.
void loadSeamRoom(Pathfinder &pf, bool wall, float tall = 3.0f) {
    constexpr uint32_t kFloor = 1;
    constexpr uint32_t kWall = 7;
    graphics::Walkmesh mesh;
    mesh.vertices = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},  // west square
        {2.02f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {4.0f, 2.0f, 0.0f}, {2.02f, 2.0f, 0.0f}, // east square
    };
    mesh.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{4, 5, 6}}, {{4, 6, 7}}};
    mesh.normals.assign(4, glm::vec3(0.0f, 0.0f, 1.0f));
    mesh.materials.assign(4, kFloor);
    if (wall) {
        mesh.vertices.push_back({2.0f, 0.0f, 0.0f});
        mesh.vertices.push_back({2.0f, 2.0f, 0.0f});
        mesh.vertices.push_back({2.0f, 2.0f, tall});
        mesh.vertices.push_back({2.0f, 0.0f, tall});
        mesh.faces.push_back({{8, 9, 10}});
        mesh.faces.push_back({{8, 10, 11}});
        mesh.normals.insert(mesh.normals.end(), 2, glm::vec3(-1.0f, 0.0f, 0.0f));
        mesh.materials.insert(mesh.materials.end(), 2, kWall);
    }
    std::set<uint32_t> walkable {kFloor};
    uniwalkLoadRoom(pf.uni, mesh, walkable);
}

} // namespace

TEST(Pathfinder, a_wall_on_a_welded_seam_of_one_room_keeps_its_faces_apart) {
    {
        Pathfinder pf;
        loadSeamRoom(pf, false);
        uniwalkFinalize(pf.uni);
        EXPECT_TRUE(pathExists(pf, {1.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f})) << "the weld joins the seam with no wall on it";
    }
    {
        Pathfinder pf;
        loadSeamRoom(pf, true);
        uniwalkFinalize(pf.uni);
        EXPECT_FALSE(pathExists(pf, {1.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f})) << "a wall stands on the seam: no step crosses it";
        EXPECT_TRUE(pathExists(pf, {0.5f, 1.5f, 0.0f}, {1.5f, 0.5f, 0.0f})) << "each side is still whole";
        EXPECT_TRUE(pathExists(pf, {2.5f, 1.5f, 0.0f}, {3.5f, 0.5f, 0.0f}));
    }
    {
        Pathfinder pf;
        loadSeamRoom(pf, true, 0.1f);
        uniwalkFinalize(pf.uni);
        EXPECT_TRUE(pathExists(pf, {1.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f})) << "a lip a tenth of a metre tall is no wall";
    }
}

TEST(Pathfinder, a_wall_on_a_seam_between_two_rooms_does_not_part_them) {
    // Two rooms meeting at x = 2: the weld joins rooms, whatever stands there.
    Pathfinder pf;
    constexpr uint32_t kFloor = 1;
    constexpr uint32_t kWall = 7;
    graphics::Walkmesh west;
    west.vertices = {{0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
                     {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f}, {2.0f, 2.0f, 3.0f}, {2.0f, 0.0f, 3.0f}};
    west.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{4, 5, 6}}, {{4, 6, 7}}};
    west.normals = {glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(-1.0f, 0.0f, 0.0f)};
    west.materials = {kFloor, kFloor, kWall, kWall};
    graphics::Walkmesh east;
    east.vertices = {{2.02f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {4.0f, 2.0f, 0.0f}, {2.02f, 2.0f, 0.0f}};
    east.faces = {{{0, 1, 2}}, {{0, 2, 3}}};
    east.normals.assign(2, glm::vec3(0.0f, 0.0f, 1.0f));
    east.materials.assign(2, kFloor);
    std::set<uint32_t> walkable {kFloor};
    uniwalkLoadRoom(pf.uni, west, walkable);
    uniwalkLoadRoom(pf.uni, east, walkable);
    uniwalkFinalize(pf.uni);
    EXPECT_TRUE(pathExists(pf, {1.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}));
}
