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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/graphics/format/bwmreader.h"
#include "reone/graphics/options.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/collision.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/system/stream/memoryinput.h"

#include "../fixtures/audio.h"
#include "../fixtures/graphics.h"
#include "../fixtures/resource.h"
#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;
using testing::NiceMock;

namespace {
class WalkmeshUser : public IUser {
};

struct WokFace {
    glm::vec3 a;
    glm::vec3 b;
    glm::vec3 c;
    uint32_t material;
};

// A room walkmesh (WOK) of the faces given, read as the game reads one. It
// has no AABB tree, so a ray is tested against every face.
std::shared_ptr<Walkmesh> loadRoomWalkmesh(const std::vector<WokFace> &faces) {
    std::string bytes;
    auto u32 = [&bytes](uint32_t value) { bytes.append(reinterpret_cast<const char *>(&value), 4); };
    auto f32 = [&bytes](float value) { bytes.append(reinterpret_cast<const char *>(&value), 4); };
    auto vec = [&f32](const glm::vec3 &v) { f32(v.x); f32(v.y); f32(v.z); };
    const auto count = static_cast<uint32_t>(faces.size());
    const uint32_t offVertices = 136;
    const uint32_t offFaces = offVertices + count * 36;
    const uint32_t offMaterials = offFaces + count * 12;
    const uint32_t offNormals = offMaterials + count * 4;
    bytes.append("BWM V1.0");
    u32(1); // WOK
    for (int i = 0; i < 15; ++i) {
        f32(0.0f); // use positions and position
    }
    for (uint32_t value : {3 * count, offVertices, count, offFaces, offMaterials, offNormals, 0u, 0u, 0u, 0u}) {
        u32(value); // counts and offsets; no planar distances, no AABB nodes
    }
    for (int i = 0; i < 6; ++i) {
        u32(0); // adjacencies, edges and perimeters: none
    }
    for (const auto &face : faces) {
        vec(face.a);
        vec(face.b);
        vec(face.c);
    }
    for (uint32_t i = 0; i < 3 * count; ++i) {
        u32(i);
    }
    for (const auto &face : faces) {
        u32(face.material);
    }
    for (const auto &face : faces) {
        vec(glm::normalize(glm::cross(face.b - face.a, face.c - face.a)));
    }
    auto stream = MemoryInputStream(bytes);
    auto reader = BwmReader(stream);
    reader.load();
    return reader.walkmesh();
}

// A quad from x = -1 to 1 between the two heights at the two values of y,
// facing up or toward -y.
void addQuad(std::vector<WokFace> &faces, float y0, float z0, float y1, float z1, uint32_t material) {
    const glm::vec3 a {-1.0f, y0, z0};
    const glm::vec3 b {1.0f, y0, z0};
    const glm::vec3 c {1.0f, y1, z1};
    const glm::vec3 d {-1.0f, y1, z1};
    faces.push_back({a, b, c, material});
    faces.push_back({a, c, d, material});
}

} // namespace

TEST(SceneWalk, should_test_a_distant_object_walkmesh_whose_geometry_reaches_the_walk) {
    GraphicsOptions options;
    NiceMock<MockRenderPipelineFactory> pipelineFactory;
    TestGraphicsModule graphicsModule;
    graphicsModule.init();
    TestAudioModule audioModule;
    audioModule.init();
    TestResourceModule resourceModule;
    resourceModule.init();

    auto walkmesh = std::make_shared<Walkmesh>();
    walkmesh->vertices = {
        {12.0f, -1.0f, -1.0f},
        {12.0f, 1.0f, -1.0f},
        {12.0f, 1.0f, 1.0f},
        {12.0f, -1.0f, -1.0f},
        {12.0f, 1.0f, 1.0f},
        {12.0f, -1.0f, 1.0f},
    };
    walkmesh->faces = {{0, 2, 1}, {3, 5, 4}};
    walkmesh->normals = {{-1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}};
    walkmesh->materials = {0, 0};

    SceneGraph graph(
        "test",
        pipelineFactory,
        options,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());
    auto node = std::make_shared<WalkmeshSceneNode>(
        walkmesh,
        graph,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());
    ASSERT_FALSE(node->aabb().isDegenerate());
    WalkmeshUser user;
    node->setUser(user);
    graph.addRoot(node);
    graph.setWalkcheckSurfaces({0});

    Collision collision;
    EXPECT_TRUE(graph.testWalk({10.0f, 0.0f, 0.0f}, {14.0f, 0.0f, 0.0f}, nullptr, collision));
    EXPECT_NEAR(12.0f, collision.intersection.x, 1e-5f);
}

TEST(SceneWalk, a_point_where_two_rooms_meet_lies_in_the_room_whose_face_there_is_walkable) {
    // given: a room of unwalkable ground (material 7) from x = 0 to 1, listed
    // first, and a walkable room (material 1) from x = 1 to 2, both level at
    // height 3 and meeting along x = 1
    GraphicsOptions options;
    NiceMock<MockRenderPipelineFactory> pipelineFactory;
    TestGraphicsModule graphicsModule;
    graphicsModule.init();
    TestAudioModule audioModule;
    audioModule.init();
    TestResourceModule resourceModule;
    resourceModule.init();

    const auto makeRoom = [](Walkmesh &walkmesh, float x0, float x1, uint32_t material) {
        walkmesh.vertices = {{x0, 0.0f, 3.0f}, {x1, 0.0f, 3.0f}, {x1, 2.0f, 3.0f}, {x0, 2.0f, 3.0f}};
        walkmesh.faces = {{0, 1, 2}, {0, 2, 3}};
        walkmesh.normals = {{0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}};
        walkmesh.materials = {material, material};
    };
    Walkmesh blocked;
    makeRoom(blocked, 0.0f, 1.0f, 7);
    Walkmesh open;
    makeRoom(open, 1.0f, 2.0f, 1);
    SceneGraph graph(
        "test",
        pipelineFactory,
        options,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());
    std::vector<std::shared_ptr<WalkmeshSceneNode>> rooms;
    for (auto *walkmesh : {&blocked, &open}) {
        auto node = std::make_shared<WalkmeshSceneNode>(
            std::shared_ptr<Walkmesh>(std::shared_ptr<void>(), walkmesh),
            graph,
            graphicsModule.services(),
            audioModule.services(),
            resourceModule.services());
        graph.addRoot(node);
        rooms.push_back(node);
    }
    graph.setWalkcheckSurfaces({1, 7});
    graph.setWalkableSurfaces({1});
    graph.setRoomWalkmeshes(rooms);

    // when
    const auto onEdge = graph.findRoomWalkmesh({1.0f, 0.5f, 0.0f});
    const auto inBlocked = graph.findRoomWalkmesh({0.5f, 1.5f, 0.0f});
    const auto inOpen = graph.findRoomWalkmesh({1.5f, 0.5f, 0.0f});

    // then: the shared edge is in the walkable room, as is the walkable face
    // there; each room keeps its own inside
    EXPECT_EQ(rooms[1], onEdge);
    ASSERT_TRUE(onEdge);
    const auto face = graph.findRoomFace(*onEdge, {1.0f, 0.5f, 0.0f}, RoomFaceProbe::Locating);
    ASSERT_TRUE(face.has_value());
    EXPECT_EQ(1u, face->material);
    EXPECT_NEAR(3.0f, face->height, 1e-5f);
    EXPECT_EQ(rooms[0], inBlocked);
    EXPECT_EQ(rooms[1], inOpen);
}

// Co-op fork: the Hrakert suit room (manm28aa, room m28aa_15a) is sunk 0.22 m
// under the passage north of it, with a walkable sill rising over 0.15 m. A
// walk line, tested a tenth of a metre above the ground, met the sill as a
// wall going up and passed over it going down, so every walk north stopped at
// the sill. A steep, low walkable sill met from above is stepped up; a higher
// one, a gentle slope, an unwalkable sill, and a wall past the sill, still
// stop the line.
TEST(SceneWalk, a_walk_line_climbs_a_walkable_sill_steeper_than_its_lift) {
    GraphicsOptions options;
    NiceMock<MockRenderPipelineFactory> pipelineFactory;
    TestGraphicsModule graphicsModule;
    graphicsModule.init();
    TestAudioModule audioModule;
    audioModule.init();
    TestResourceModule resourceModule;
    resourceModule.init();

    // given: a floor at height 0 up to y = 2, a sill rising 0.22 m by
    // y = 2.15, a floor at 0.22 from there, and a wall across it at y = 3.5;
    // the sill walkable (material 1) or not (material 7)
    const auto room = [](uint32_t sill, float rise = 0.22f) {
        std::vector<WokFace> faces;
        addQuad(faces, 0.0f, 0.0f, 2.0f, 0.0f, 1);
        addQuad(faces, 2.0f, 0.0f, 2.15f, rise, sill);
        addQuad(faces, 2.15f, rise, 3.5f, rise, 1);
        addQuad(faces, 3.5f, rise, 3.5f, 4.0f, 7);
        return loadRoomWalkmesh(faces);
    };
    const auto testWalk = [&](const std::shared_ptr<Walkmesh> &walkmesh, const glm::vec3 &from, const glm::vec3 &to,
                              Collision &collision) {
        SceneGraph graph(
            "test",
            pipelineFactory,
            options,
            graphicsModule.services(),
            audioModule.services(),
            resourceModule.services());
        auto node = std::make_shared<WalkmeshSceneNode>(
            walkmesh,
            graph,
            graphicsModule.services(),
            audioModule.services(),
            resourceModule.services());
        WalkmeshUser user;
        node->setUser(user);
        graph.addRoot(node);
        graph.setWalkcheckSurfaces({1, 7});
        graph.setWalkableSurfaces({1});
        const glm::vec3 lift {0.0f, 0.0f, 0.1f};
        return graph.testWalk(from + lift, to + lift, nullptr, collision);
    };
    const auto walkable = room(1);
    ASSERT_TRUE(walkable->isAreaWalkmesh());
    const auto unwalkable = room(7);

    Collision collision;
    // when, then: a step up the walkable sill, from its foot and from partway
    // up it, is clear, as is a step down it
    EXPECT_FALSE(testWalk(walkable, {0.0f, 1.95f, 0.0f}, {0.0f, 2.1f, 0.0f}, collision));
    EXPECT_FALSE(testWalk(walkable, {0.0f, 2.04f, 0.06f}, {0.0f, 2.2f, 0.06f}, collision));
    EXPECT_FALSE(testWalk(walkable, {0.0f, 2.3f, 0.22f}, {0.0f, 1.9f, 0.22f}, collision));
    // the wall past the sill still stops a line over it
    ASSERT_TRUE(testWalk(walkable, {0.0f, 1.0f, 0.0f}, {0.0f, 3.8f, 0.0f}, collision));
    EXPECT_NEAR(3.5f, collision.intersection.y, 1e-4f);
    EXPECT_EQ(7, collision.material);
    // a walkable rise higher than a step still stops a step up it
    const auto high = room(1, 0.5f);
    EXPECT_TRUE(testWalk(high, {0.0f, 1.95f, 0.0f}, {0.0f, 2.1f, 0.0f}, collision));
    // a gentle walkable slope (0.25 m over 1.5 m, as in the Taris sewers)
    // still stops a line that meets it, as before
    std::vector<WokFace> slopeFaces;
    addQuad(slopeFaces, 0.0f, 0.0f, 2.0f, 0.0f, 1);
    addQuad(slopeFaces, 2.0f, 0.0f, 3.5f, 0.25f, 1);
    const auto slope = loadRoomWalkmesh(slopeFaces);
    EXPECT_TRUE(testWalk(slope, {0.0f, 1.0f, 0.0f}, {0.0f, 3.4f, 0.0f}, collision));
    // an unwalkable sill stops a step up it at its foot
    ASSERT_TRUE(testWalk(unwalkable, {0.0f, 1.95f, 0.0f}, {0.0f, 2.1f, 0.0f}, collision));
    EXPECT_EQ(7, collision.material);
    EXPECT_LT(collision.intersection.y, 2.1f);
}

// Co-op fork: korr_m34aa's mounds (the shyracks' nest, the renegades' camp)
// rise from the cave floor by walkable faces of about 36 degrees, tall ones
// (1.3 m). A run's step at the fixed 30 Hz tick is about 0.18 m, more for a fast creature; tested a
// tenth of a metre above the ground it met such a face as a wall, so no
// creature walked up it, though the pathfinder planned walks over it, and
// every attack on a wyrm on top gave up at the mound's foot. A creature's own
// step up walkable ground no steeper than 60 degrees goes on when the ground
// at its end is no more than 0.3 m higher; a longer line meeting the slope,
// and a step up ground too steep, are still stopped.
TEST(SceneWalk, a_step_walks_up_a_tall_walkable_slope) {
    GraphicsOptions options;
    NiceMock<MockRenderPipelineFactory> pipelineFactory;
    TestGraphicsModule graphicsModule;
    graphicsModule.init();
    TestAudioModule audioModule;
    audioModule.init();
    TestResourceModule resourceModule;
    resourceModule.init();

    // given: a floor at height 0 up to y = 2, then a walkable slope rising
    // 1.3 m over 1.79 m (36 degrees, its normal 0.81 from upright) to a floor
    // on top; and the same rising 1.3 m over 0.5 m (69 degrees)
    const auto room = [](float run) {
        std::vector<WokFace> faces;
        addQuad(faces, 0.0f, 0.0f, 2.0f, 0.0f, 1);
        addQuad(faces, 2.0f, 0.0f, 2.0f + run, 1.3f, 1);
        addQuad(faces, 2.0f + run, 1.3f, 6.0f, 1.3f, 1);
        return loadRoomWalkmesh(faces);
    };
    const auto testWalk = [&](const std::shared_ptr<Walkmesh> &walkmesh, const glm::vec3 &from, const glm::vec3 &to,
                              Collision &collision) {
        SceneGraph graph(
            "test",
            pipelineFactory,
            options,
            graphicsModule.services(),
            audioModule.services(),
            resourceModule.services());
        auto node = std::make_shared<WalkmeshSceneNode>(
            walkmesh,
            graph,
            graphicsModule.services(),
            audioModule.services(),
            resourceModule.services());
        WalkmeshUser user;
        node->setUser(user);
        graph.addRoot(node);
        graph.setWalkcheckSurfaces({1, 7});
        graph.setWalkableSurfaces({1});
        const glm::vec3 lift {0.0f, 0.0f, 0.1f};
        return graph.testWalk(from + lift, to + lift, nullptr, collision);
    };
    const auto slope = room(1.79f);
    const float rise = 1.3f / 1.79f;

    Collision collision;
    // when, then: a 0.25 m step from the slope's foot onto it is clear
    EXPECT_FALSE(testWalk(slope, {0.0f, 1.95f, 0.0f}, {0.0f, 2.2f, 0.0f}, collision));
    // and so is one from partway up it, and one down it
    const float partway = 0.5f * rise;
    EXPECT_FALSE(testWalk(slope, {0.0f, 2.5f, partway}, {0.0f, 2.75f, partway}, collision));
    EXPECT_FALSE(testWalk(slope, {0.0f, 2.75f, 0.75f * rise}, {0.0f, 2.5f, 0.75f * rise}, collision));
    // a long line meeting the slope is still stopped by it
    ASSERT_TRUE(testWalk(slope, {0.0f, 1.0f, 0.0f}, {0.0f, 3.4f, 0.0f}, collision));
    EXPECT_EQ(1, collision.material);
    // a step up ground steeper than 60 degrees is still stopped
    const auto cliff = room(0.5f);
    EXPECT_TRUE(testWalk(cliff, {0.0f, 1.95f, 0.0f}, {0.0f, 2.2f, 0.0f}, collision));
}

// Regression (v0.2.19 playtest): Game::retireRuntimeSession() calls
// SceneGraphs::renew(kSceneMain) when loading a save or starting a new game.
// Renewing must preserve the surface tables configured at startup; otherwise
// every room, elevation, walk and line-of-sight query fails globally ("no room",
// entities collapsing to z=0, all movement blocked).
TEST(SceneWalk, renew_preserves_surface_tables_for_room_elevation_walk_and_los_queries) {
    GraphicsOptions options;
    NiceMock<MockRenderPipelineFactory> pipelineFactory;
    TestGraphicsModule graphicsModule;
    graphicsModule.init();
    TestAudioModule audioModule;
    audioModule.init();
    TestResourceModule resourceModule;
    resourceModule.init();

    SceneGraphs graphs(
        pipelineFactory,
        options,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());
    graphs.reserve("main");

    auto &initial = graphs.get("main");
    initial.setWalkableSurfaces({1});
    initial.setWalkcheckSurfaces({1, 7});
    initial.setLineOfSightSurfaces({7});
    initial.setCameraSurfaces({7});

    graphs.renew("main");
    auto &renewed = graphs.get("main");

    // Walkable floor at z = 1.5 plus an upright non-walkable / LOS wall at y = 2.0.
    std::vector<WokFace> faces;
    addQuad(faces, 0.0f, 1.5f, 4.0f, 1.5f, 1);
    addQuad(faces, 2.0f, 1.5f, 2.0f, 3.5f, 7);
    auto walkmesh = loadRoomWalkmesh(faces);

    auto node = std::make_shared<WalkmeshSceneNode>(
        walkmesh,
        renewed,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());
    WalkmeshUser user;
    node->setUser(user);
    renewed.addRoot(node);
    renewed.setRoomWalkmeshes({node});

    // Room lookup and locating face find the floor at z = 1.5 even when queried from z = 0.
    auto foundRoom = renewed.findRoomWalkmesh({0.0f, 1.0f, 0.0f});
    ASSERT_EQ(node, foundRoom);
    auto face = renewed.findRoomFace(*foundRoom, {0.0f, 1.0f, 0.0f}, RoomFaceProbe::Locating);
    ASSERT_TRUE(face.has_value());
    EXPECT_EQ(1u, face->material);
    EXPECT_NEAR(1.5f, face->height, 1e-4f);

    // Elevation raycast from near the floor height lands on z = 1.5.
    Collision elevation;
    ASSERT_TRUE(renewed.testElevation({0.0f, 1.0f, 1.5f}, elevation));
    EXPECT_NEAR(1.5f, elevation.intersection.z, 1e-4f);

    // Non-walkable walkcheck surface (7) blocks walking and line of sight.
    Collision walkHit;
    ASSERT_TRUE(renewed.testWalk({0.0f, 1.0f, 2.0f}, {0.0f, 3.0f, 2.0f}, nullptr, walkHit));
    EXPECT_EQ(7, walkHit.material);

    Collision losHit;
    ASSERT_TRUE(renewed.testLineOfSight({0.0f, 1.0f, 2.0f}, {0.0f, 3.0f, 2.0f}, losHit));
    EXPECT_EQ(7, losHit.material);
}
