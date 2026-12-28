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

// C10 movement and pathing: deterministic unstuck, local avoidance, the
// give-up rule, door barriers, party following and the friendly-collision
// option. See eval/spec/c10_movement.md.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"

#include "reone/game/action/attackobject.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/follow.h"
#include "reone/game/action/followleader.h"
#include "reone/game/action/movetolocation.h"
#include "reone/game/action/movetoobject.h"
#include "reone/game/action/movetopoint.h"
#include "reone/game/action/opencontainer.h"
#include "reone/game/action/unlockobject.h"
#include "reone/game/action/useskill.h"
#include "reone/game/object/placeable.h"
#include "reone/game/game.h"
#include "reone/game/location.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/party.h"
#include "reone/game/room.h"
#include "reone/game/pathfinder.h"
#include "reone/game/room.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/graphics/walkmesh.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/game/object/item.h"
#include "reone/scene/collision.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/system/randomutil.h"

using namespace reone;
using namespace reone::game;
using namespace testing;

namespace {

constexpr float kTick = 1.0f / 30.0f;

// A straight corridor, x in [-20, 20] and y in [-2, 2], as one room.
void loadCorridor(Pathfinder &pf) {
    graphics::Walkmesh walkmesh;
    walkmesh.vertices = {
        glm::vec3(-20.0f, -2.0f, 0.0f),
        glm::vec3(20.0f, -2.0f, 0.0f),
        glm::vec3(20.0f, 2.0f, 0.0f),
        glm::vec3(-20.0f, 2.0f, 0.0f)};
    walkmesh.faces = {{0, 1, 2}, {0, 2, 3}};
    walkmesh.materials = {0, 0};
    std::set<uint32_t> walkable {0};
    uniwalkLoadRoom(pf.uni, walkmesh, walkable);
    uniwalkFinalize(pf.uni);
    pf.paths.resize(64);
}

std::shared_ptr<resource::TwoDA> creatureSpeeds() {
    resource::TwoDA::Builder builder;
    builder.columns({"label", "2daname", "walkrate", "runrate"});
    builder.row({"PC_Movement", "PLAYER", "1.75", "5.40"});
    return std::shared_ptr<resource::TwoDA>(builder.build());
}

struct MovementHarness {
    TestEngine engine;
    NiceMock<scene::MockSceneGraph> sceneGraph;
    Room room {"corridor", glm::vec3(0.0f), nullptr, nullptr};
    graphics::Walkmesh roomWalkmesh;
    std::shared_ptr<scene::WalkmeshSceneNode> roomNode;
    StubConsole console;
    std::unique_ptr<Game> game;
    std::shared_ptr<Area> area;
    std::shared_ptr<Creature> pc;

    explicit MovementHarness(bool corridor = true) {
        engine.init();
        ON_CALL(engine.sceneModule().graphs(), get(_))
            .WillByDefault(ReturnRef(sceneGraph));
        ON_CALL(sceneGraph, testElevation(_, _))
            .WillByDefault(Invoke([](const glm::vec3 &position, scene::Collision &collision) {
                // Ground exists only over the corridor.
                if (glm::abs(position.x) > 20.0f || glm::abs(position.y) > 2.0f) {
                    return false;
                }
                collision.intersection = position;
                collision.intersection.z = 0.0f;
                collision.material = 0;
                collision.user = nullptr;
                return true;
            }));
        // Upstream steps a creature onto the room walkmesh found under it
        // (Area::stepCreatureTo): one room, over the corridor only.
        roomNode = std::make_shared<scene::WalkmeshSceneNode>(
            std::shared_ptr<graphics::Walkmesh>(std::shared_ptr<void>(), &roomWalkmesh), sceneGraph, engine.services().graphics, engine.services().audio, engine.services().resource);
        roomNode->setUser(room);
        ON_CALL(sceneGraph, findRoomWalkmesh(_))
            .WillByDefault(Invoke([this](const glm::vec3 &position) -> std::shared_ptr<scene::WalkmeshSceneNode> {
                if (glm::abs(position.x) > 20.0f || glm::abs(position.y) > 2.0f) {
                    return nullptr;
                }
                return roomNode;
            }));
        ON_CALL(sceneGraph, findRoomFace(_, _, _))
            .WillByDefault(Return(std::optional<scene::RoomFace>(scene::RoomFace {0, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)})));
        ON_CALL(dynamic_cast<MockSurfaces &>(engine.services().game.surfaces), isWalkable(_)).WillByDefault(Return(true));
        ON_CALL(engine.resourceModule().twoDas(), get("creaturespeed"))
            .WillByDefault(Return(creatureSpeeds()));
        game = std::make_unique<Game>(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
        area = game->newArea();
        TestGameModule::setActiveModuleArea(*game, area);
        if (corridor) {
            loadCorridor(area->pathfinder());
        }
        pc = spawn(glm::vec3(0.0f));
        game->party().addMember(kNpcPlayer, pc);
        game->party().setPlayer(pc);
    }

    // A use point (pwk) offset from the placeable, on the corridor.
    void giveUsePoint(Placeable &placeable, const glm::vec3 &localPoint) {
        auto walkmesh = std::make_shared<graphics::Walkmesh>();
        walkmesh->relativeUsePositions[0] = localPoint;
        auto node = std::make_shared<scene::WalkmeshSceneNode>(
            walkmesh, sceneGraph, engine.services().graphics, engine.services().audio, engine.services().resource);
        TestGameModule::setPlaceableWalkmesh(placeable, node);
    }

    std::shared_ptr<Creature> spawn(const glm::vec3 &position) {
        auto creature = game->newCreature();
        creature->setWalkRate(0);
        // Upstream creatures start as player characters whose maximum is their
        // (empty) level history, and a party member at 0 vitality is down and
        // cannot move: these are NPC records with some vitality.
        creature->setPC(false);
        creature->setMaxHitPoints(10);
        creature->setCurrentHitPoints(10);
        creature->setPosition(position);
        area->add(creature);
        return creature;
    }
};

// --- 1. Deterministic unstuck ------------------------------------------------

TEST(RoomCollision, camera_culling_preserves_floor_and_walls_for_remote_actors) {
    TestEngine engine;
    engine.init();
    graphics::GraphicsOptions options;
    scene::MockRenderPipelineFactory pipelines;
    scene::SceneGraph graph("hidden-room", pipelines, options,
                            engine.graphicsModule().services(), engine.audioModule().services(),
                            engine.resourceModule().services());
    graph.setWalkableSurfaces({0});
    graph.setWalkcheckSurfaces({0, 1});
    auto mesh = std::make_shared<graphics::Walkmesh>();
    // One walkable floor and one solid wall. Real raycasts, not mocked elevation.
    mesh->vertices = {{-2.0f, -2.0f, 0.0f}, {2.0f, -2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
                      {1.0f, -2.0f, 0.0f}, {1.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 2.0f}};
    mesh->faces = {{0, 1, 2}, {3, 4, 5}};
    mesh->normals = {{0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}};
    mesh->materials = {0, 1};
    auto node = std::make_shared<scene::WalkmeshSceneNode>(mesh, graph,
        engine.graphicsModule().services(), engine.audioModule().services(), engine.resourceModule().services());
    graph.addRoot(node);
    Room room("far_from_host", glm::vec3(0.0f), nullptr, node);
    node->setUser(room);
    scene::Collision collision;
    ASSERT_TRUE(graph.testElevation({0.0f, 0.0f, 0.1f}, collision));
    ASSERT_TRUE(graph.testWalk({0.0f, 0.0f, 0.2f}, {1.5f, 0.0f, 0.2f}, nullptr, collision));
    room.setVisible(false);
    EXPECT_FALSE(room.isVisible());
    EXPECT_TRUE(graph.testElevation({0.0f, 0.0f, 0.1f}, collision)) << "remote actors still need a floor";
    EXPECT_TRUE(graph.testWalk({0.0f, 0.0f, 0.2f}, {1.5f, 0.0f, 0.2f}, nullptr, collision)) << "hidden walls still block movement";
    room.setVisible(true);
    EXPECT_TRUE(graph.testElevation({0.0f, 0.0f, 0.1f}, collision));
    // Physical disabling is still honored; visibility must not override it.
    node->setEnabled(false);
    room.setVisible(false);
    room.setVisible(true);
    EXPECT_FALSE(graph.testElevation({0.0f, 0.0f, 0.1f}, collision));
}

// Steers a walker that never moves for long enough to cross the progress
// check, so the unstuck branch picks a direction, and returns the force of the
// last tick (the unstuck direction, held for a second, plus the keepout).
glm::vec3 steerWithoutProgress(MovementHarness &harness, const glm::vec3 &position, const glm::vec3 &next) {
    harness.pc->setPosition(position);
    const Uniwalk &uni = harness.area->pathfinder().uni;
    glm::vec3 force {0.0f};
    // The creature does not move between ticks; five ticks cross the 100 ms check.
    for (int tick = 0; tick < 5; ++tick) {
        force = harness.pc->computeSteeringForce(uni, next, kTick);
    }
    return force;
}

// T4: retired C10Unstuck.side_step_goes_to_the_open_side_of_the_walkmesh_and_stays_planar: our deterministic open-side side-step was replaced by upstream's unstuck (Creature::computeSteeringForce: a random direction held for 1 s, z included); the no-stall branch stays covered by C10Unstuck.progress_means_no_side_step
// T4: retired C10Unstuck.side_step_avoids_a_creature_on_the_open_side: the side-step that probed for creatures is gone; upstream meets a creature at the step test and plans a way round it (C10Avoidance.walking_down_a_corridor_goes_around_a_standing_creature, C10GiveUp.a_bump_records_the_blocking_creature)

// Unstuck steering draws its direction from the movement stream, not the
// gameplay one (owner's decision): a stuck walk must not shift combat or loot
// rolls. One seed still fixes the direction, so runs stay identical.
TEST(C10Unstuck, side_step_is_identical_across_runs_and_draws_no_gameplay_randomness) {
    glm::vec3 first;
    glm::vec3 second;
    uint64_t drawsFirst = 0;
    uint64_t drawsSecond = 0;
    uint64_t movementFirst = 0;
    {
        MovementHarness harness;
        setRandomSeed(1234);
        uint64_t before = gameplayRandom().draws();
        first = steerWithoutProgress(harness, glm::vec3(0.0f, 0.3f, 0.0f), glm::vec3(5.0f, 0.3f, 0.0f));
        drawsFirst = gameplayRandom().draws() - before;
        movementFirst = movementRandom().draws();
    }
    {
        MovementHarness harness;
        setRandomSeed(1234);
        uint64_t before = gameplayRandom().draws();
        second = steerWithoutProgress(harness, glm::vec3(0.0f, 0.3f, 0.0f), glm::vec3(5.0f, 0.3f, 0.0f));
        drawsSecond = gameplayRandom().draws() - before;
    }
    EXPECT_EQ(first, second);
    EXPECT_EQ(0u, drawsFirst);
    EXPECT_EQ(0u, drawsSecond);
    // The unstuck branch did run: it drew its direction from the movement stream.
    EXPECT_EQ(3u, movementFirst);
}

// The gameplay stream is in the same state after a stretch with a stuck
// walker's unstuck attempts as after the same stretch with a walker that
// makes progress: the next attack or loot roll is the same either way.
TEST(C10Unstuck, unstuck_attempts_leave_the_gameplay_stream_untouched) {
    const auto nextGameplayRolls = [](bool stuck) {
        MovementHarness harness;
        setRandomSeed(4242);
        const Uniwalk &uni = harness.area->pathfinder().uni;
        const glm::vec3 destination {5.0f, 0.3f, 0.0f};
        // Three seconds of ticks: a stuck walker retries every second.
        for (int tick = 0; tick < 90; ++tick) {
            harness.pc->setPosition(stuck ? glm::vec3(0.0f, 0.3f, 0.0f) : glm::vec3(0.05f * tick, 0.3f, 0.0f));
            harness.pc->computeSteeringForce(uni, destination, kTick);
        }
        std::vector<int> rolls;
        for (int i = 0; i < 8; ++i) {
            rolls.push_back(randomInt(1, 20));
        }
        return std::make_pair(movementRandom().draws(), rolls);
    };
    const auto [stuckMovementDraws, stuckRolls] = nextGameplayRolls(true);
    const auto [walkingMovementDraws, walkingRolls] = nextGameplayRolls(false);
    EXPECT_GE(stuckMovementDraws, 6u); // at least two unstuck retries
    EXPECT_EQ(0u, walkingMovementDraws);
    EXPECT_EQ(walkingRolls, stuckRolls);
}

TEST(C10Unstuck, progress_means_no_side_step) {
    MovementHarness harness;
    const Uniwalk &uni = harness.area->pathfinder().uni;
    const glm::vec3 destination {5.0f, 1.5f, 0.0f};
    harness.pc->setPosition(glm::vec3(0.0f, 1.5f, 0.0f));
    const uint64_t drawsBefore = gameplayRandom().draws();
    harness.pc->computeSteeringForce(uni, destination, kTick);

    // A single tick never reaches the 100 ms progress check. Give it enough
    // moving samples to cross the interval and check steering on that frame.
    for (int step = 1; step <= 4; ++step) {
        harness.pc->setPosition(glm::vec3(0.1f * step, 1.5f, 0.0f));
        const glm::vec3 force = harness.pc->computeSteeringForce(uni, destination, kTick);
        EXPECT_GT(force.x, 0.9f);
        EXPECT_GT(force.y, -0.5f);
    }
    EXPECT_EQ(drawsBefore, gameplayRandom().draws());
}

// A walker standing on the point it steers for wants nothing, and the force is
// still a number: a normalised zero vector put NaN into the walk's velocity,
// and every later step of that walk was refused where the walker stood.
TEST(C10Unstuck, standing_on_the_next_point_gives_a_finite_force) {
    MovementHarness harness;
    const Uniwalk &uni = harness.area->pathfinder().uni;
    const glm::vec3 point {1.0f, 0.5f, 0.0f};
    harness.pc->setPosition(point);
    glm::vec3 force = harness.pc->computeSteeringForce(uni, point, kTick);
    force = harness.pc->computeSteeringForce(uni, point, kTick);
    EXPECT_TRUE(std::isfinite(force.x) && std::isfinite(force.y) && std::isfinite(force.z));
}

// --- 2. Creature-aware local avoidance ----------------------------------------

// T4: retired C10Avoidance.creature_ahead_is_passed_on_the_side_away_from_it: computeCreatureAvoidance (a steering force) is gone; upstream walks into the creature and plans a hexagon way round it at the bump (plotPathAroundCreature), covered by C10Avoidance.walking_down_a_corridor_goes_around_a_standing_creature
// T4: retired C10Avoidance.creatures_behind_beside_or_far_ahead_are_ignored: computeCreatureAvoidance is gone; upstream only reacts to a creature its next step collides with (testDirectLine), so nothing behind, beside or ahead is looked at
// T4: retired C10Avoidance.a_dead_creature_is_not_an_obstacle: computeCreatureAvoidance is gone; upstream's step test skips dead creatures (Area::findCreatureCollision), as the live C10DoorBetween/C10GiveUp walks rely on
// T4: retired C10Avoidance.result_does_not_depend_on_the_order_creatures_were_added: computeCreatureAvoidance is gone; upstream's way round is planned from the one creature the step hit, not a sum over the area's list

TEST(C10Avoidance, walking_down_a_corridor_goes_around_a_standing_creature) {
    MovementHarness harness;
    harness.pc->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    auto blocker = harness.spawn(glm::vec3(-5.0f, 0.0f, 0.0f));
    const glm::vec3 dest(0.0f, 0.0f, 0.0f);
    bool reached = false;
    float minClearance = 100.0f;
    for (int tick = 0; tick < 30 * 15 && !reached; ++tick) {
        reached = harness.pc->navigateTo(dest, false, 0.5f, kTick);
        minClearance = std::min(minClearance, glm::distance(glm::vec2(harness.pc->position()), glm::vec2(blocker->position())));
    }
    EXPECT_TRUE(reached);
    EXPECT_FALSE(harness.pc->navigationFailed());
    // Never walked through the blocker's personal space.
    EXPECT_GE(minClearance, 1.1f);
}

// The pathfinder's walkmesh joins the walkable faces of every room, while a
// step stands on the face found from above in the room found under it: the two
// can disagree. A walk along explicit points (a way round a creature, a push
// aside) heads straight for its next point; one the pathfinder holds ground
// at but a step cannot stand on held the walker running in place short of it
// until a new walk came (co-op gates: Bastila in tat_m17aa, "refused
// unwalkable"; a range-0 walk never comes near enough its last point to plan
// again). The walk drops such points and plans again over the pathfinder's
// faces, whose step, refused on the same ground, slides round it.
TEST(C10Unstuck, a_walk_to_a_point_a_step_cannot_stand_on_plans_again) {
    MovementHarness harness;
    const glm::vec3 corner(-5.0f, 1.2f, 0.0f);
    const auto offGround = [corner](const glm::vec3 &p) {
        return glm::distance(glm::vec2(p), glm::vec2(corner)) < 0.4f;
    };
    ON_CALL(harness.sceneGraph, findRoomFace(_, _, _))
        .WillByDefault(Invoke([offGround](const scene::WalkmeshSceneNode &, const glm::vec3 &position, scene::RoomFaceProbe) {
            return std::optional<scene::RoomFace>(scene::RoomFace {offGround(position) ? 1u : 0u, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)});
        }));
    ON_CALL(dynamic_cast<MockSurfaces &>(harness.engine.services().game.surfaces), isWalkable(_))
        .WillByDefault(Invoke([](int material) { return material == 0; }));
    harness.pc->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    TestGameModule::setAreaRuntimeStraightPath(*harness.pc, harness.area->pathfinder(), corner);
    EXPECT_FALSE(harness.area->isStepGround(corner));

    const glm::vec3 dest(0.0f, 0.0f, 0.0f);
    bool reached = false;
    int still = 0;
    int longestStill = 0;
    for (int tick = 0; tick < 30 * 15 && !reached; ++tick) {
        const glm::vec3 before = harness.pc->position();
        reached = harness.pc->navigateTo(dest, false, 0.0f, kTick);
        still = harness.pc->position() == before ? still + 1 : 0;
        longestStill = std::max(longestStill, still);
    }
    EXPECT_TRUE(reached);
    EXPECT_LE(glm::distance(glm::vec2(harness.pc->position()), glm::vec2(dest)), 0.1f);
    // The refused step is held for half a second at most, never for good.
    EXPECT_LT(longestStill, 30);
}

// Co-op fork: a range-0 walk onto a point that is itself ground no step can
// stand on came within centimetres of it and stayed there, its steps onto the
// point refused and its slides keeping it running round it, the walk never
// ending (co-op gates: Bastila in manm26ac, 20261122_191235, ordered onto
// Nonwalk ground at (-37.5, 68.0) by the guest; her move stayed queued for the
// rest of the part). The walk ends beside the point instead.
TEST(C10Unstuck, a_walk_onto_a_point_no_step_can_stand_on_ends_beside_it) {
    MovementHarness harness;
    const glm::vec3 dest(0.0f, 0.0f, 0.0f);
    const auto offGround = [dest](const glm::vec3 &p) {
        return glm::distance(glm::vec2(p), glm::vec2(dest)) < 0.15f;
    };
    ON_CALL(harness.sceneGraph, findRoomFace(_, _, _))
        .WillByDefault(Invoke([offGround](const scene::WalkmeshSceneNode &, const glm::vec3 &position, scene::RoomFaceProbe) {
            return std::optional<scene::RoomFace>(scene::RoomFace {offGround(position) ? 1u : 0u, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)});
        }));
    ON_CALL(dynamic_cast<MockSurfaces &>(harness.engine.services().game.surfaces), isWalkable(_))
        .WillByDefault(Invoke([](int material) { return material == 0; }));
    harness.pc->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    TestGameModule::setAreaRuntimeStraightPath(*harness.pc, harness.area->pathfinder(), dest);
    EXPECT_FALSE(harness.area->isStepGround(dest));

    bool reached = false;
    int tick = 0;
    for (; tick < 30 * 30 && !reached; ++tick) {
        reached = harness.pc->navigateTo(dest, false, 0.0f, kTick);
    }
    EXPECT_TRUE(reached) << "still walking after " << tick << " ticks at (" << harness.pc->position().x << ", "
                         << harness.pc->position().y << ")";
    // It ends where its step onto the point is refused, beside the point.
    EXPECT_LE(glm::distance(glm::vec2(harness.pc->position()), glm::vec2(dest)), 0.5f);
    EXPECT_FALSE(offGround(harness.pc->position()));
}

// --- 3. Give-up rule for blocked routes --------------------------------------

// A line of creatures across the corridor at x = 0 that nothing can pass.
std::vector<std::shared_ptr<Creature>> wallOfCreatures(MovementHarness &harness) {
    std::vector<std::shared_ptr<Creature>> wall;
    for (float y = -2.0f; y <= 2.01f; y += 1.0f) {
        wall.push_back(harness.spawn(glm::vec3(0.0f, y, 0.0f)));
    }
    return wall;
}

bool anyPathActive(const Pathfinder &pf) {
    return std::any_of(pf.paths.begin(), pf.paths.end(), [](const AStarPath &p) { return p.active; });
}

// The old no-progress backstop (Creature::kNavigationGiveUpSeconds, 10 s) is
// gone; upstream ends a walk at its sixth bump since the path was planned, or
// at a second bump into a creature still where it stood (bumpIntoCreature).
constexpr float kOldGiveUpSeconds = 10.0f;

TEST(C10GiveUp, a_move_blocked_by_creatures_gives_up_after_repeated_bumps) {
    MovementHarness harness;
    wallOfCreatures(harness);
    harness.pc->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    auto action = harness.game->newAction<MoveToPointAction>(glm::vec3(10.0f, 0.0f, 0.0f));
    harness.pc->addAction(action);

    int ticks = 0;
    float maxX = -100.0f;
    for (; ticks < 30 * 20 && !action->isCompleted(); ++ticks) {
        harness.pc->update(kTick);
        maxX = std::max(maxX, harness.pc->position().x);
    }
    ASSERT_TRUE(action->isCompleted());
    // K2 behaviour: walking up to the wall takes a few seconds, then the
    // bumps end the walk well before the no-progress backstop would.
    EXPECT_LT(ticks, static_cast<int>((kOldGiveUpSeconds + 8.0f) * 30));
    EXPECT_LT(maxX, 0.0f);

    // Nothing is left behind: queue empty, not moving, path slot released,
    // movement not restricted.
    harness.pc->update(kTick);
    EXPECT_TRUE(harness.pc->actions().empty());
    EXPECT_EQ(Creature::MovementType::None, harness.pc->movementType());
    EXPECT_FALSE(anyPathActive(harness.area->pathfinder()));
    EXPECT_FALSE(harness.pc->isMovementRestricted());
}

// T4: retired C10GiveUp.a_bump_counts_and_flips_the_remembered_pass_side: passesOnLeft/recordStepBlock/bumpCount are gone; upstream keeps the bump count and pass side private in Creature::bumpIntoCreature, read through C10GiveUp.a_bump_records_the_blocking_creature
// T4: retired C10GiveUp.a_step_nothing_blocked_is_not_a_bump: recordStepBlock is gone; an unbumped walker reporting no blocker is asserted in C10GiveUp.a_bump_records_the_blocking_creature

// Upstream (Creature::bumpIntoCreature): a walk that steps into a creature
// records it as the blocking creature (GetBlockingCreature) and plans a way
// round it.
TEST(C10GiveUp, a_bump_records_the_blocking_creature) {
    MovementHarness harness;
    harness.pc->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    auto blocker = harness.spawn(glm::vec3(-7.0f, 0.0f, 0.0f));
    EXPECT_EQ(script::kObjectInvalid, harness.pc->blockingCreature());
    for (int tick = 0; tick < 30 * 3 && harness.pc->blockingCreature() == script::kObjectInvalid; ++tick) {
        harness.pc->navigateTo(glm::vec3(0.0f), false, 0.5f, kTick);
    }
    EXPECT_EQ(blocker->id(), harness.pc->blockingCreature());
    EXPECT_EQ(script::kObjectInvalid, harness.pc->foundEnemyCreature()) << "a neutral creature is no enemy";
}

// Upstream records a walk's target (GetAttemptedMovementTarget) as the walk
// plans its path (Creature::navigateTo).
TEST(C10GiveUp, a_walk_to_an_object_records_its_attempted_movement_target) {
    MovementHarness harness;
    harness.pc->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    auto destination = harness.spawn(glm::vec3(5.0f, 0.0f, 0.0f));
    EXPECT_EQ(script::kObjectInvalid, harness.pc->attemptedMovementTarget());
    harness.pc->addAction(harness.game->newAction<MoveToObjectAction>(destination, false, 1.0f));
    harness.pc->update(kTick);
    EXPECT_EQ(destination->id(), harness.pc->attemptedMovementTarget());
}

// T4: retired C10GiveUp.a_blockage_that_clears_in_time_does_not_fail_the_move: our time-based give-up is gone on purpose: upstream ends a walk at its second bump into a creature still where it stood (Creature::bumpIntoCreature, K2's rule), covered by C10GiveUp.a_move_blocked_by_creatures_gives_up_after_repeated_bumps

TEST(C10GiveUp, a_forced_move_keeps_trying_until_its_timeout) {
    MovementHarness harness;
    wallOfCreatures(harness);
    harness.pc->setPosition(glm::vec3(-3.0f, 0.0f, 0.0f));
    auto location = std::make_shared<Location>(glm::vec3(10.0f, 0.0f, 0.0f), 0.0f);
    auto action = harness.game->newAction<MoveToLocationAction>(location, false, true, 30.0f);
    harness.pc->addAction(action);
    for (int tick = 0; tick < static_cast<int>((kOldGiveUpSeconds * 2 + 2.0f) * 30); ++tick) {
        harness.pc->update(kTick);
    }
    // Past two give-up windows, still walking at the wall.
    EXPECT_FALSE(action->isCompleted());
}

TEST(C10GiveUp, a_scripted_move_without_a_deadline_cannot_hold_the_queue_at_a_blockage) {
    MovementHarness harness;
    wallOfCreatures(harness);
    harness.pc->setPosition(glm::vec3(-3.0f, 0.0f, 0.0f));
    auto point = std::make_shared<Location>(glm::vec3(10.0f, 0.0f, 0.0f), 0.0f);
    auto move = harness.game->newAction<MoveToLocationAction>(point, true, true, 0.0f);
    ASSERT_FALSE(move->isForced());
    harness.pc->addAction(move);
    for (int tick = 0; tick < 30 * 10 && !move->isCompleted(); ++tick) {
        harness.pc->update(kTick);
    }
    EXPECT_TRUE(move->isCompleted());
    EXPECT_LT(harness.pc->position().x, 5.0f) << "no deadline means no forced jump";
}

TEST(C10GiveUp, an_ordinary_move_to_an_unreachable_point_finishes) {
    MovementHarness harness;
    harness.pc->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    auto location = std::make_shared<Location>(glm::vec3(50.0f, 0.0f, 0.0f), 0.0f);
    auto action = harness.game->newAction<MoveToLocationAction>(location, true);
    harness.pc->addAction(action);
    for (int tick = 0; tick < 60 && !action->isCompleted(); ++tick) {
        harness.pc->update(kTick);
    }
    EXPECT_TRUE(action->isCompleted());
}

// --- 4. Doors: barriers in path planning -------------------------------------

TEST(C10DoorBarriers, a_dialogue_walk_to_a_location_continues_when_the_gate_opens) {
    MovementHarness harness;
    TestGameModule::setCurrentScreen(*harness.game, static_cast<int>(Game::Screen::Conversation));
    harness.pc->setPosition(glm::vec3(-3.0f, 0.0f, 0.0f));
    auto &pf = harness.area->pathfinder();
    setPathBarriers(pf, {PathBarrier {7, glm::vec2(0.0f, -3.0f), glm::vec2(0.0f, 3.0f)}});
    auto point = std::make_shared<Location>(glm::vec3(3.0f, 0.0f, 0.0f), 0.0f);
    auto move = harness.game->newAction<MoveToLocationAction>(point, true);
    move->setScriptAction(true);
    harness.pc->addAction(move);
    for (int tick = 0; tick < 10; ++tick) {
        TestGameModule::advanceTick(*harness.game);
        harness.pc->update(kTick);
    }
    ASSERT_FALSE(move->isCompleted());
    EXPECT_LT(harness.pc->position().x, 0.0f);
    setPathBarriers(pf, {});
    for (int tick = 0; tick < 180 && !move->isCompleted(); ++tick) {
        TestGameModule::advanceTick(*harness.game);
        harness.pc->update(kTick);
    }
    EXPECT_TRUE(move->isCompleted()) << "x=" << harness.pc->position().x << " y=" << harness.pc->position().y << " queued=" << harness.pc->actions().size();
    EXPECT_GT(harness.pc->position().x, 2.0f);
}

TEST(C10DoorBarriers, a_permanently_shut_gate_does_not_hold_a_dialogue_walk_forever) {
    MovementHarness harness;
    TestGameModule::setCurrentScreen(*harness.game, static_cast<int>(Game::Screen::Conversation));
    harness.pc->setPosition(glm::vec3(-3.0f, 0.0f, 0.0f));
    setPathBarriers(harness.area->pathfinder(), {PathBarrier {7, glm::vec2(0.0f, -3.0f), glm::vec2(0.0f, 3.0f)}});
    auto point = std::make_shared<Location>(glm::vec3(3.0f, 0.0f, 0.0f), 0.0f);
    auto move = harness.game->newAction<MoveToLocationAction>(point, true);
    move->setScriptAction(true);
    harness.pc->addAction(move);
    for (int tick = 0; tick < 4 * harness.game->tickRate() && !move->isCompleted(); ++tick) {
        TestGameModule::advanceTick(*harness.game);
        harness.pc->update(kTick);
    }
    EXPECT_TRUE(move->isCompleted());
    EXPECT_LT(harness.pc->position().x, 0.0f);
}

TEST(C10DoorBarriers, a_shut_doorway_blocks_planning_across_it) {
    MovementHarness harness;
    Pathfinder &pf = harness.area->pathfinder();
    const glm::vec3 from(-10.0f, 0.0f, 0.0f);
    const glm::vec3 to(10.0f, 0.0f, 0.0f);

    auto open = createPath(pf, from, to);
    ASSERT_TRUE(open);
    releasePath(pf, *open);

    setPathBarriers(pf, {PathBarrier {7, glm::vec2(0.0f, -3.0f), glm::vec2(0.0f, 3.0f)}});
    EXPECT_FALSE(createPath(pf, from, to));

    // Walking to the door itself is allowed: the barrier is at the
    // destination.
    auto toDoor = createPath(pf, from, glm::vec3(1.0f, 0.0f, 0.0f));
    EXPECT_TRUE(toDoor);
    if (toDoor) {
        releasePath(pf, *toDoor);
    }

    setPathBarriers(pf, {});
    auto reopened = createPath(pf, from, to);
    EXPECT_TRUE(reopened);
}

namespace {

// Two triangles sharing the edge (2,0)-(0,2): face 0 (0,0),(2,0),(0,2) and
// face 1 (2,0),(2,2),(0,2). Their centres (0.67,0.67) and (1.33,1.33) are
// joined by a line through (1,1), the middle of the shared edge.
Uniwalk twoFaces() {
    Uniwalk uni;
    uni.vertices = {glm::vec3(0.0f), glm::vec3(2.0f, 0.0f, 0.0f), glm::vec3(0.0f, 2.0f, 0.0f), glm::vec3(2.0f, 2.0f, 0.0f)};
    Uniface a;
    a.vertices[0] = 0;
    a.vertices[1] = 1;
    a.vertices[2] = 2;
    a.adjecent[0] = UINT32_MAX;
    a.adjecent[1] = 1; // edge (2,0)-(0,2)
    a.adjecent[2] = UINT32_MAX;
    a.centroid = glm::vec3(2.0f / 3.0f, 2.0f / 3.0f, 0.0f);
    Uniface b;
    b.vertices[0] = 1;
    b.vertices[1] = 3;
    b.vertices[2] = 2;
    b.adjecent[0] = UINT32_MAX;
    b.adjecent[1] = UINT32_MAX;
    b.adjecent[2] = 0; // edge (0,2)-(2,0)
    b.centroid = glm::vec3(4.0f / 3.0f, 4.0f / 3.0f, 0.0f);
    uni.faces = {a, b};
    return uni;
}

} // namespace

// sync-1108 (tar_m04aa, Hester beside the locked main gate): a doorway is
// tested on the edge a step crosses, not on the line between face centres.
TEST(C10DoorBarriers, a_barrier_across_the_centre_line_but_not_the_shared_edge_lets_the_step_through) {
    const Uniwalk uni = twoFaces();
    // x + y = 1.4 near (0.7, 0.7): on the centre line, short of the edge x + y = 2.
    const PathBarrier near {9, glm::vec2(0.5f, 0.9f), glm::vec2(0.9f, 0.5f)};
    EXPECT_FALSE(barrierCrossesFaceEdge(uni, 0, 1, near));
    EXPECT_FALSE(barrierCrossesFaceEdge(uni, 1, 2, near));
}

TEST(C10DoorBarriers, a_barrier_across_the_shared_edge_blocks_the_step) {
    const Uniwalk uni = twoFaces();
    const PathBarrier across {9, glm::vec2(0.5f, 0.5f), glm::vec2(1.5f, 1.5f)};
    EXPECT_TRUE(barrierCrossesFaceEdge(uni, 0, 1, across));
    EXPECT_TRUE(barrierCrossesFaceEdge(uni, 1, 2, across));
    // The faces' outer edges are not crossed.
    EXPECT_FALSE(barrierCrossesFaceEdge(uni, 0, 0, across));
}

TEST(C10DoorBarriers, a_walk_that_only_a_barrier_refuses_fails_at_once) {
    MovementHarness harness;
    Pathfinder &pf = harness.area->pathfinder();
    harness.pc->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    setPathBarriers(pf, {PathBarrier {7, glm::vec2(0.0f, -30.0f), glm::vec2(0.0f, 30.0f)}});
    ASSERT_TRUE(pathExists(pf, harness.pc->position(), glm::vec3(10.0f, 0.0f, 0.0f)));
    EXPECT_FALSE(harness.pc->navigateTo(glm::vec3(10.0f, 0.0f, 0.0f), true, 0.5f, kTick));
    EXPECT_TRUE(harness.pc->navigationFailed()) << "a free slot was there; waiting would never end";
    setPathBarriers(pf, {});
}

namespace {

// A corridor running north with a closed door across it at y = 10 (barrier
// (-1.9, 10)-(1.9, 10)). The face S reaches under the door, the way face 214
// of lev_m40ad reaches under the Leviathan's outer airlock door from the
// waypoint lev40_wpairlocka: its only edge to the south (a-b) is one the
// door's line crosses.
//
//   h (0,16)          N: c b h
//   c (-2,13) b (2,13)   S: a b c   (straddles the door)
//   a (-2,7)  d (2,7)    T: a d b
//   e (-2,0)  f (2,0)    U1: e f a, U2: f d a
struct DoorCorridor {
    Pathfinder pf;

    DoorCorridor() {
        Uniwalk &uni = pf.uni;
        // e f a d b c h
        uni.vertices = {glm::vec3(-2.0f, 0.0f, 0.0f), glm::vec3(2.0f, 0.0f, 0.0f), glm::vec3(-2.0f, 7.0f, 0.0f),
                        glm::vec3(2.0f, 7.0f, 0.0f), glm::vec3(2.0f, 13.0f, 0.0f), glm::vec3(-2.0f, 13.0f, 0.0f),
                        glm::vec3(0.0f, 16.0f, 0.0f)};
        const uint32_t faces[][3] {{0, 1, 2}, {1, 3, 2}, {2, 3, 4}, {2, 4, 5}, {5, 4, 6}}; // U1 U2 T S N
        for (const auto &f : faces) {
            Uniface face;
            glm::vec3 sum(0.0f);
            for (int i = 0; i < 3; ++i) {
                face.vertices[i] = f[i];
                face.adjecent[i] = UINT32_MAX;
                sum += uni.vertices[f[i]];
            }
            face.centroid = sum / 3.0f;
            uni.faces.push_back(face);
        }
        uni.rooms.push_back(Uniroom {0, static_cast<uint32_t>(uni.faces.size()), glm::vec3(-2.0f, 0.0f, 0.0f),
                                     glm::vec3(2.0f, 16.0f, 0.0f)});
        uniwalkFinalize(uni);
        pf.paths.resize(4);
        setPathBarriers(pf, {PathBarrier {41197, glm::vec2(-1.9f, 10.0f), glm::vec2(1.9f, 10.0f)}});
    }

    bool plans(const glm::vec3 &from, const glm::vec3 &to) {
        auto path = createPath(pf, from, to);
        if (path) {
            releasePath(pf, *path);
        }
        return path.has_value();
    }
};

} // namespace

// Leviathan gates fault 4 / Korriban fault 5 (eval/spec/module_gates.md): a
// creature on lev40_wpairlocka could plan no walk at all
// ("[door 40910 fromDist=4.437] planWithBarriers=0 planWithout=1").
TEST(C10DoorBarriers, a_walk_from_a_face_reaching_under_a_door_leaves_on_its_own_side) {
    DoorCorridor corridor;
    const glm::vec3 inAirlock(-1.8f, 7.8f, 0.0f); // on S, south of the door, 2.2 m from it
    const glm::vec3 south(0.0f, 2.0f, 0.0f);
    EXPECT_TRUE(corridor.plans(inAirlock, south)) << describePlan(corridor.pf, inAirlock, south);
    EXPECT_TRUE(corridor.plans(south, inAirlock)) << "and back to it";
    EXPECT_NE(std::string::npos, describePlan(corridor.pf, inAirlock, south).find("planWithBarriers=1"));
}

TEST(C10DoorBarriers, a_walk_through_the_door_is_still_refused_from_either_side) {
    DoorCorridor corridor;
    const glm::vec3 south(0.0f, 2.0f, 0.0f);
    const glm::vec3 north(0.0f, 15.0f, 0.0f);
    const glm::vec3 beyondOnTheStraddlingFace(-1.8f, 12.5f, 0.0f); // on S, north of the door
    EXPECT_FALSE(corridor.plans(south, north));
    EXPECT_FALSE(corridor.plans(north, south));
    EXPECT_FALSE(corridor.plans(south, beyondOnTheStraddlingFace)) << "the face's far side is through the door";
    EXPECT_FALSE(corridor.plans(beyondOnTheStraddlingFace, south));
    setPathBarriers(corridor.pf, {});
    EXPECT_TRUE(corridor.plans(south, north)) << "the door open";
}

// Korriban gates fault 5 (korr_m38ab, 79.5 75.45): "navigateTo ... fails at
// once: only door barriers refuse the plan", yet pathprobe there reads
// planWithout=0: no door was involved. The PC's face names its neighbour across
// an edge a third, overlapping face shares too, and that neighbour names the
// third face: the plan, searched from the goal back, never reached the PC's
// face, while the regions (built from every face's own links) joined them.
//
//   X (0,0)(0,4)(-3,2)  S (0,4)(0,0)(3,2)  Y (0,4)(0,0)(0.5,2): a sliver over S
//   G (-3,2)(0,4)(-6,4), beside X
TEST(C10Pathfinding, a_face_its_neighbour_does_not_name_back_still_plans_both_ways) {
    Pathfinder pf;
    Uniwalk &uni = pf.uni;
    uni.vertices = {glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 4.0f, 0.0f), glm::vec3(-3.0f, 2.0f, 0.0f),
                    glm::vec3(3.0f, 2.0f, 0.0f), glm::vec3(0.5f, 2.0f, 0.0f), glm::vec3(-6.0f, 4.0f, 0.0f)};
    const uint32_t faces[][3] {{0, 1, 2}, {1, 0, 3}, {1, 0, 4}, {2, 1, 5}}; // X S Y G
    for (const auto &f : faces) {
        Uniface face;
        glm::vec3 sum(0.0f);
        for (int i = 0; i < 3; ++i) {
            face.vertices[i] = f[i];
            face.adjecent[i] = UINT32_MAX;
            sum += uni.vertices[f[i]];
        }
        face.centroid = sum / 3.0f;
        uni.faces.push_back(face);
    }
    uni.rooms.push_back(Uniroom {0, static_cast<uint32_t>(uni.faces.size()), glm::vec3(-6.0f, 0.0f, 0.0f),
                                 glm::vec3(3.0f, 4.0f, 0.0f)});
    uniwalkFinalize(uni);
    pf.paths.resize(4);
    ASSERT_EQ(0u, uni.faces[1].adjecent[0]) << "S names X";
    ASSERT_EQ(2u, uni.faces[0].adjecent[0]) << "X names the sliver, not S";

    const glm::vec3 onS(2.0f, 2.0f, 0.0f);
    const glm::vec3 onG(-4.0f, 3.5f, 0.0f);
    ASSERT_TRUE(pathExists(pf, onS, onG));
    auto out = createPath(pf, onS, onG);
    EXPECT_TRUE(out) << describePlan(pf, onS, onG);
    if (out) {
        releasePath(pf, *out);
    }
    auto back = createPath(pf, onG, onS);
    EXPECT_TRUE(back) << describePlan(pf, onG, onS);
    if (back) {
        releasePath(pf, *back);
    }
}

TEST(C10DoorBarriers, the_revision_changes_only_when_the_barrier_set_does) {
    MovementHarness harness;
    Pathfinder &pf = harness.area->pathfinder();
    uint32_t start = pf.barrierRevision;
    std::vector<PathBarrier> set {PathBarrier {7, glm::vec2(0.0f, -3.0f), glm::vec2(0.0f, 3.0f)}};
    setPathBarriers(pf, set);
    EXPECT_EQ(start + 1, pf.barrierRevision);
    setPathBarriers(pf, set);
    EXPECT_EQ(start + 1, pf.barrierRevision);
    setPathBarriers(pf, {});
    EXPECT_EQ(start + 2, pf.barrierRevision);
}

// T5: retired C10DoorBarriers.a_mover_replans_when_a_doorway_shuts_and_then_gives_up: owner decision 2026-10-29: no replan on a barrier change (upstream); no KotOR scene shuts a door across a walk in progress, and the door's walkmesh still stops the step

// --- 5. Party following -----------------------------------------------------

std::shared_ptr<Creature> addFollower(MovementHarness &harness, const glm::vec3 &position) {
    auto follower = harness.spawn(position);
    harness.game->party().addAvailableMember(0, follower);
    EXPECT_TRUE(harness.game->party().addMember(0, follower));
    return follower;
}

// Upstream: a follower walks to the follow distance (kDefaultFollowDistance)
// and, caught up, keeps the follow running (FollowLeaderAction never ends for
// a follower; ours completed it).
TEST(C10Follow, follow_leader_walks_to_the_follow_distance_and_completes) {
    MovementHarness harness;
    harness.pc->setPosition(glm::vec3(12.0f, 0.0f, 0.0f));
    auto follower = addFollower(harness, glm::vec3(-3.0f, 0.0f, 0.0f));
    auto action = harness.game->newAction<FollowLeaderAction>();
    follower->addAction(action);
    // The test services walk every creature at 1 m/s (StubCreatureSpeeds).
    for (int tick = 0; tick < 30 * 20 && !follower->isFollowingLeader(); ++tick) {
        follower->update(kTick);
    }
    EXPECT_TRUE(follower->isFollowingLeader());
    EXPECT_FALSE(action->isCompleted());
    float gap = glm::distance(glm::vec2(follower->position()), glm::vec2(harness.pc->position()));
    EXPECT_LE(gap, kDefaultFollowDistance + 0.1f);
    EXPECT_GE(gap, kDefaultFollowDistance - 1.0f);
}

TEST(C10Follow, follow_leader_on_the_leader_itself_ends) {
    // A leader switch clears every queue, but a follow queued on the leader
    // afterwards (a heartbeat racing the switch) must not wait forever.
    MovementHarness harness;
    auto action = harness.game->newAction<FollowLeaderAction>();
    harness.pc->addAction(action);
    harness.pc->update(kTick);
    EXPECT_TRUE(action->isCompleted());
}

// Upstream: a follower off the rooms is put back at its follow point behind
// the leader (Area::groundCreature, as its actions run), and the follow
// keeps running (ours: regrouped it and ended the follow).
TEST(C10Follow, an_unreachable_follower_out_of_sight_regroups_behind_the_leader) {
    MovementHarness harness;
    // The leader cannot see anything: the ray is blocked right away.
    ON_CALL(harness.sceneGraph, testLineOfSight(_, _, _))
        .WillByDefault(Invoke([](const glm::vec3 &origin, const glm::vec3 &, scene::Collision &collision) {
            collision.user = nullptr;
            collision.intersection = origin;
            return true;
        }));
    harness.pc->setPosition(glm::vec3(10.0f, 0.0f, 0.0f));
    // Off the walkmesh, so no path can be planned from there.
    auto follower = addFollower(harness, glm::vec3(-15.0f, 10.0f, 0.0f));
    auto action = harness.game->newAction<FollowLeaderAction>();
    follower->addAction(action);
    for (int tick = 0; tick < 90; ++tick) {
        follower->update(kTick);
    }
    EXPECT_FALSE(action->isCompleted());
    const glm::vec3 at = follower->position();
    EXPECT_LE(glm::abs(at.x), 20.0f) << "back on the corridor";
    EXPECT_LE(glm::abs(at.y), 2.0f) << "back on the corridor";
    EXPECT_LT(glm::distance(glm::vec2(at), glm::vec2(harness.pc->position())), 10.0f);
}

// T4: retired C10Follow.a_visible_or_nearby_unreachable_follower_is_not_moved: upstream returns any follower off the rooms to its follow point, seen or not (Area::groundCreature), covered by C10Follow.an_unreachable_follower_out_of_sight_regroups_behind_the_leader

// sync-1108: retired C10Follow.force_follow_persists_at_rest_and_resumes_when_the_followee_moves:
// upstream's FollowAction/FollowCheckAction (#383) replace our follow loop and its isMoving().

// --- 6. Friendly collision option ---------------------------------------------

TEST(C10FriendlyCollision, retail_collision_by_default) {
    MovementHarness harness;
    auto companion = addFollower(harness, glm::vec3(3.0f, 0.0f, 0.0f));
    EXPECT_FALSE(harness.area->ignoresCreatureCollision(*harness.pc, *companion));
}

TEST(C10FriendlyCollision, option_off_lets_friendly_pairs_pass_and_keeps_others_solid) {
    MovementHarness harness;
    harness.engine.options().game.friendlyCollisionOff = true;
    auto companion = addFollower(harness, glm::vec3(3.0f, 0.0f, 0.0f));
    auto coop = harness.spawn(glm::vec3(5.0f, 0.0f, 0.0f));
    coop->setCoopPartyCharacter(true);
    auto neutral = harness.spawn(glm::vec3(7.0f, 0.0f, 0.0f));

    EXPECT_TRUE(harness.area->ignoresCreatureCollision(*harness.pc, *companion));
    EXPECT_TRUE(harness.area->ignoresCreatureCollision(*harness.pc, *coop));
    EXPECT_TRUE(harness.area->ignoresCreatureCollision(*companion, *coop));
    EXPECT_FALSE(harness.area->ignoresCreatureCollision(*harness.pc, *neutral));
    EXPECT_FALSE(harness.area->ignoresCreatureCollision(*neutral, *coop));

    // The clear-point probes skip friendlies only (upstream has no avoidance
    // force to read; its step test skips them through ignoresCreatureCollision).
    harness.pc->setPosition(glm::vec3(1.5f, 0.2f, 0.0f));
    EXPECT_TRUE(harness.area->isPointClearOfCreatures(*harness.pc, glm::vec3(3.0f, 0.0f, 0.0f)));
    EXPECT_FALSE(harness.area->isPointClearOfCreatures(*harness.pc, glm::vec3(7.0f, 0.0f, 0.0f)));
    harness.engine.options().game.friendlyCollisionOff = false;
}

TEST(C10Overlap, a_creature_overlapping_a_standing_one_slides_out_past_it) {
    // As measured at the Hidden Bek door (tar_m03aa): the walker stands 0.78 m from a posted guard, inside both
    // personal spaces, and its path leaves north-west, past the guard's side. That step must be walked.
    MovementHarness harness;
    harness.pc->setPosition(glm::vec3(-5.0f, -5.0f, 0.0f));
    auto walker = addFollower(harness, glm::vec3(0.0f, 0.0f, 0.0f));
    auto guard = harness.spawn(glm::vec3(0.33f, 0.70f, 0.0f));
    ASSERT_LT(glm::distance(glm::vec2(walker->position()), glm::vec2(guard->position())),
              walker->creaturePersonalSpace() + guard->creaturePersonalSpace());
    const glm::vec2 northWest = glm::normalize(glm::vec2(-0.8f, 0.6f));
    harness.area->moveCreature(walker, northWest, false, 0.5f);
    EXPECT_LT(walker->position().x, -0.1f);
}

TEST(C10Overlap, a_creature_touching_a_standing_one_slides_past_it) {
    // The measured case exactly: the walker has walked up to contact with the guard and its path goes on past it.
    MovementHarness harness;
    harness.pc->setPosition(glm::vec3(-5.0f, -5.0f, 0.0f));
    auto walker = addFollower(harness, glm::vec3(0.0f, 0.0f, 0.0f));
    const float contact = walker->creaturePersonalSpace() * 2.0f + 0.01f;
    const glm::vec2 toGuard = glm::normalize(glm::vec2(0.33f, 0.70f)) * contact;
    auto guard = harness.spawn(glm::vec3(toGuard, 0.0f));
    const glm::vec2 northWest = glm::normalize(glm::vec2(-0.8f, 0.6f));
    harness.area->moveCreature(walker, northWest, false, 0.5f);
    EXPECT_LT(walker->position().x, -0.1f);
}

TEST(C10Overlap, a_creature_overlapping_a_standing_one_is_still_stopped_walking_into_it) {
    MovementHarness harness;
    harness.pc->setPosition(glm::vec3(-5.0f, -5.0f, 0.0f));
    auto walker = addFollower(harness, glm::vec3(0.0f, 0.0f, 0.0f));
    auto guard = harness.spawn(glm::vec3(0.33f, 0.70f, 0.0f));
    const glm::vec2 atIt = glm::normalize(glm::vec2(0.33f, 0.70f));
    const float before = glm::distance(glm::vec2(walker->position()), glm::vec2(guard->position()));
    harness.area->moveCreature(walker, atIt, false, 0.5f);
    EXPECT_GE(glm::distance(glm::vec2(walker->position()), glm::vec2(guard->position())), before - 0.01f);
}

TEST(C10FriendlyCollision, option_off_lets_the_leader_walk_through_a_companion) {
    for (bool off : {false, true}) {
        MovementHarness harness;
        harness.engine.options().game.friendlyCollisionOff = off;
        harness.pc->setPosition(glm::vec3(-2.0f, 0.0f, 0.0f));
        auto companion = addFollower(harness, glm::vec3(0.0f, 0.0f, 0.0f));
        auto area = harness.area;
        // One straight step into the companion.
        // Two metres at the test services' 1 m/s walk.
        area->moveCreature(harness.pc, glm::vec2(1.0f, 0.0f), false, 2.0f);
        float x = harness.pc->position().x;
        if (off) {
            EXPECT_GT(x, -0.5f);
        } else {
            EXPECT_LT(x, -1.1f);
        }
        harness.engine.options().game.friendlyCollisionOff = false;
    }
}

} // namespace

// --- 7. A shut door between attacker and target --------------------------------

namespace {

// The sight line from anywhere meets door first while it is shut.
void blockSightWith(MovementHarness &harness, const std::shared_ptr<Door> &door) {
    ON_CALL(harness.sceneGraph, testLineOfSight(_, _, _))
        .WillByDefault(Invoke([door](const glm::vec3 &origin, const glm::vec3 &dest, scene::Collision &collision) {
            if (door->isOpen()) {
                return false;
            }
            collision.user = door.get();
            collision.intersection = 0.5f * (origin + dest);
            return true;
        }));
}

} // namespace

// T5: retired C10DoorBetween.an_attacker_opens_an_unlocked_door_before_it_attacks: owner decision 2026-10-29 after the door_between live check (tar_m10aa, tar_m05aa): keep upstream's rule. No blow passes a shut door; NPCs and companions open it through their OnBlocked script; the party leader waits at the door until the player clicks it, as in the original game

TEST(C10DoorBetween, no_attack_lands_through_a_locked_door) {
    MovementHarness harness;
    auto target = harness.spawn(glm::vec3(1.5f, 0.0f, 0.0f));
    target->setFaction(Faction::Hostile1);
    target->setMaxHitPoints(40);
    target->setCurrentHitPoints(40);
    auto door = harness.game->newDoor();
    door->setPosition(glm::vec3(0.75f, 0.0f, 0.0f));
    door->setLocked(true);
    harness.area->add(door);
    blockSightWith(harness, door);
    int hp = target->currentHitPoints();

    auto action = harness.game->newAction<AttackObjectAction>(target);
    harness.pc->addAction(action);
    for (int tick = 0; tick < 30 * 12; ++tick) {
        harness.pc->update(kTick);
        harness.game->combat().update(kTick);
    }
    EXPECT_FALSE(door->isOpening() || door->isOpen());
    EXPECT_EQ(hp, target->currentHitPoints());
}

namespace {

constexpr int kDoorTestPistol = 12;

std::shared_ptr<resource::TwoDA> pistolBaseItems() {
    resource::TwoDA::Builder builder;
    builder.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll",
                     "equipableslots", "itemclass", "numdice", "weapontype", "weaponwield",
                     "ammunitiontype", "bodyvar"});
    for (int i = 0; i <= kDoorTestPistol; ++i) {
        if (i == kDoorTestPistol) {
            builder.row({"23", "2", "2", "2", "6", "48", "w_blstrpstl", "1", "4", "4", "-1", ""});
        } else {
            builder.row({"", "", "", "", "", "", "", "", "", "", "", ""});
        }
    }
    return std::shared_ptr<resource::TwoDA>(builder.build());
}

} // namespace

// Behind a locked door the attacker does not stand in place: it walks the
// path to its target (in the game the path goes round the locked door, a path
// barrier). No blow lands while the door is on the sight line. Before, it
// stood for good (tar_m10aa: the PC 28 m from a rec-room Vulkar, 900 ticks).
TEST(C10DoorBetween, an_attacker_behind_a_locked_door_walks_toward_its_target) {
    MovementHarness harness;
    ON_CALL(harness.engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(pistolBaseItems()));
    auto gff = resource::Gff::Builder()
                   .field(resource::Gff::Field::newCExoString("Tag", "pistol"))
                   .field(resource::Gff::Field::newInt("BaseItem", kDoorTestPistol))
                   .field(resource::Gff::Field::newWord("StackSize", 1))
                   .build();
    auto pistol = harness.game->newItem();
    pistol->deserialize(*gff, SerializedIdentityContext::templateResource());
    ASSERT_TRUE(harness.pc->equip(InventorySlots::rightWeapon, pistol));

    auto target = harness.spawn(glm::vec3(10.0f, 0.0f, 0.0f));
    target->setFaction(Faction::Hostile1);
    target->setMaxHitPoints(40);
    target->setCurrentHitPoints(40);
    auto door = harness.game->newDoor();
    door->setPosition(glm::vec3(5.0f, 3.0f, 0.0f));
    door->setLocked(true);
    harness.area->add(door);
    blockSightWith(harness, door);
    float before = glm::distance(glm::vec2(harness.pc->position()), glm::vec2(target->position()));

    auto action = harness.game->newAction<AttackObjectAction>(target);
    harness.pc->addAction(action);
    for (int tick = 0; tick < 30 * 8; ++tick) {
        harness.pc->update(kTick);
        harness.game->combat().update(kTick);
    }
    float after = glm::distance(glm::vec2(harness.pc->position()), glm::vec2(target->position()));
    EXPECT_LT(after, before - 5.0f);
    EXPECT_FALSE(door->isOpening() || door->isOpen());
    EXPECT_EQ(40, target->currentHitPoints());
}

// T5: retired C10DoorBetween.a_ranged_attacker_walks_to_a_door_ahead_and_opens_it: owner decision 2026-10-29 after the door_between live check (tar_m10aa, tar_m05aa): keep upstream's rule. No blow passes a shut door; NPCs and companions open it through their OnBlocked script; the party leader waits at the door until the player clicks it, as in the original game

// An attack on a target no path reaches gives up, as a walk does, rather than
// holding the attacker for good. Before, the PC's attack on a guest locked in
// a side room of Davik's estate (tar08_davikguest03 behind ptar_lowdoor)
// never ended: 80 rounds, no move, no blow, and a companion's equip order
// queued behind such an attack never ran.
TEST(C10DoorBetween, an_attack_on_an_unreachable_target_gives_up) {
    MovementHarness harness;
    auto target = harness.spawn(glm::vec3(10.0f, 8.0f, 0.0f));
    target->setFaction(Faction::Hostile1);
    target->setMaxHitPoints(40);
    target->setCurrentHitPoints(40);

    auto action = harness.game->newAction<AttackObjectAction>(target);
    harness.pc->addAction(action);
    int tick = 0;
    for (; tick < 30 * 30 && !harness.pc->actions().empty(); ++tick) {
        harness.pc->update(kTick);
        harness.game->combat().update(kTick);
    }
    EXPECT_TRUE(harness.pc->actions().empty()) << "attack still queued after " << tick << " ticks";
    EXPECT_EQ(40, target->currentHitPoints());
}

// An attack whose walk ends short of its range check where it stands, again
// and again, gives up. A shut door on the line keeps the check from passing
// and the walk from getting nearer. Before, the attacker stood with the walk
// and the attack queued for good (tar_m04aa: Carth 2,400 ticks at
// tar04_maingate, blaster drawn, with Hendar's Fate beyond it).
TEST(C10DoorBetween, an_attack_walk_held_at_a_shut_door_gives_up) {
    MovementHarness harness;
    ON_CALL(harness.engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(pistolBaseItems()));
    auto gff = resource::Gff::Builder()
                   .field(resource::Gff::Field::newCExoString("Tag", "pistol"))
                   .field(resource::Gff::Field::newInt("BaseItem", kDoorTestPistol))
                   .field(resource::Gff::Field::newWord("StackSize", 1))
                   .build();
    auto pistol = harness.game->newItem();
    pistol->deserialize(*gff, SerializedIdentityContext::templateResource());
    ASSERT_TRUE(harness.pc->equip(InventorySlots::rightWeapon, pistol));

    auto target = harness.spawn(glm::vec3(2.5f, 0.0f, 0.0f));
    target->setFaction(Faction::Hostile1);
    target->setMaxHitPoints(40);
    target->setCurrentHitPoints(40);
    auto door = harness.game->newDoor();
    door->setPosition(glm::vec3(1.25f, 0.0f, 0.0f));
    harness.area->add(door);
    blockSightWith(harness, door);

    auto action = harness.game->newAction<AttackObjectAction>(target);
    harness.pc->addAction(action);
    int tick = 0;
    for (; tick < 30 * 20 && !harness.pc->actions().empty(); ++tick) {
        harness.pc->update(kTick);
        harness.game->combat().update(kTick);
    }
    EXPECT_TRUE(harness.pc->actions().empty()) << "attack still queued after " << tick << " ticks";
    EXPECT_EQ(40, target->currentHitPoints());
    EXPECT_FALSE(door->isOpening() || door->isOpen());
}

// A party member with a blaster that is not the player character, in range of its target but
// without a clear line to it, closes in until it sees it. Before, it turned
// to the target and waited where it stood for good (end_m01aa: Trask 20 m
// from end_reinforce4 for the whole Jedi-duel fight, 930+ ticks).
TEST(C10DoorBetween, a_ranged_party_member_without_sight_closes_in) {
    MovementHarness harness;
    ON_CALL(harness.engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(pistolBaseItems()));
    auto gff = resource::Gff::Builder()
                   .field(resource::Gff::Field::newCExoString("Tag", "pistol"))
                   .field(resource::Gff::Field::newInt("BaseItem", kDoorTestPistol))
                   .field(resource::Gff::Field::newWord("StackSize", 1))
                   .build();
    auto pistol = harness.game->newItem();
    pistol->deserialize(*gff, SerializedIdentityContext::templateResource());
    ASSERT_TRUE(harness.pc->equip(InventorySlots::rightWeapon, pistol));
    // A companion under the party AI: in the party, without the PC flag.
    harness.pc->setPC(false);
    harness.pc->setMaxHitPoints(20);
    harness.pc->setCurrentHitPoints(20);

    auto target = harness.spawn(glm::vec3(16.0f, 0.0f, 0.0f));
    target->setFaction(Faction::Hostile1);
    target->setMaxHitPoints(40);
    target->setCurrentHitPoints(40);
    // Something stands in the line from anywhere short of x = 6.
    ON_CALL(harness.sceneGraph, testLineOfSight(_, _, _))
        .WillByDefault(Invoke([](const glm::vec3 &origin, const glm::vec3 &dest, scene::Collision &collision) {
            if (origin.x >= 6.0f) {
                return false;
            }
            collision.user = nullptr;
            collision.intersection = glm::vec3(6.0f, origin.y, origin.z);
            return true;
        }));
    float before = glm::distance(glm::vec2(harness.pc->position()), glm::vec2(target->position()));
    ASSERT_LT(before, 23.0f) << "within the pistol's reach";

    harness.pc->addAction(harness.game->newAction<AttackObjectAction>(target));
    for (int tick = 0; tick < 10; ++tick) {
        harness.pc->update(kTick);
        harness.game->combat().update(kTick);
    }
    // (The harness walkmesh does not carry a walk under the merged movement
    // rules, so the test reads the order rather than the distance walked.)
    ASSERT_EQ(2u, harness.pc->actions().size());
    EXPECT_EQ(ActionType::MoveToObject, harness.pc->actions().front()->type()) << "it closes in for a clear line";
    EXPECT_EQ(ActionType::AttackObject, harness.pc->actions().back()->type());
}
// Interactions with a placeable no path reaches (a container in a room not
// yet open, as metalbox 102 is when coop_n2 sends Trask to it) give up as an
// attack does, instead of holding the queue: opening it, using it, and
// picking its lock. The lock order used to hold the creature for good.
namespace {

std::shared_ptr<Placeable> unreachableContainer(MovementHarness &harness, bool locked) {
    auto box = harness.game->newPlaceable();
    box->setPosition(glm::vec3(10.0f, 8.0f, 0.0f));
    box->setHasInventory(true);
    box->setLocked(locked);
    harness.area->add(box);
    return box;
}

int ticksUntilIdle(MovementHarness &harness) {
    int tick = 0;
    for (; tick < 30 * 30 && !harness.pc->actions().empty(); ++tick) {
        harness.pc->update(kTick);
        harness.game->combat().update(kTick);
    }
    return tick;
}

} // namespace

TEST(C10DoorBetween, opening_an_unreachable_container_gives_up) {
    MovementHarness harness;
    auto box = unreachableContainer(harness, false);
    harness.pc->addAction(harness.game->newAction<OpenContainerAction>(box));
    int ticks = ticksUntilIdle(harness);
    EXPECT_TRUE(harness.pc->actions().empty()) << "still queued after " << ticks << " ticks";
    EXPECT_GT(harness.pc->getDistanceTo(*box), 4.0f);
}

// A click on a container walks the leader up to it and only then opens it.
// A container's footprint is off the walkmesh, so the walk goes to the
// nearest ground beside it; before, that walk found no path and the click
// either opened the container from where the leader stood or did nothing.
TEST(C10DoorBetween, clicking_a_container_walks_to_it_before_opening) {
    MovementHarness harness;
    auto box = harness.game->newPlaceable();
    box->setPosition(glm::vec3(10.0f, 0.0f, 0.0f)); // on the walkmesh
    box->setHasInventory(true);
    harness.area->add(box);
    // MERGE-NOTE(next/D): upstream's OpenContainerAction has no setOnReached(); the
    // walk is checked through the action's completion and where the leader ends up.
    auto action = harness.game->newAction<OpenContainerAction>(box);
    harness.pc->addAction(action);
    harness.pc->update(kTick);
    EXPECT_FALSE(action->isCompleted()) << "opened on the first frame, from 10 m away";
    ticksUntilIdle(harness);
    EXPECT_TRUE(action->isCompleted());
    EXPECT_GE(harness.pc->position().x, 8.0f);
    EXPECT_LE(harness.pc->position().x, 10.0f);
}

// The opening tutorial may start while a click is walking to the locker.
// Opening that locker must wait for the dialogue, rather than orphaning it
// by replacing its screen and leaving Trask permanently in-conversation.
TEST(C10DoorBetween, a_queued_container_click_waits_for_the_tutorial_conversation) {
    MovementHarness harness;
    auto box = harness.game->newPlaceable();
    box->setPosition(glm::vec3(10.0f, 0.0f, 0.0f));
    box->setHasInventory(true);
    box->setUsable(true);
    harness.area->add(box);
    TestGameModule::setCurrentScreen(*harness.game, static_cast<int>(Game::Screen::InGame));
    auto action = harness.game->newAction<OpenContainerAction>(box);
    harness.pc->addAction(action);
    harness.pc->update(kTick);
    ASSERT_FALSE(action->isCompleted());

    TestGameModule::setCurrentScreen(*harness.game, static_cast<int>(Game::Screen::Conversation));
    auto pausedAt = harness.pc->position();
    for (int tick = 0; tick < 300; ++tick) {
        harness.pc->update(kTick);
    }
    EXPECT_EQ(Game::Screen::Conversation, harness.game->currentScreen());
    EXPECT_EQ(pausedAt, harness.pc->position());
    EXPECT_FALSE(action->isCompleted());
    ASSERT_FALSE(harness.pc->actions().empty());

    TestGameModule::setCurrentScreen(*harness.game, static_cast<int>(Game::Screen::InGame));
    ticksUntilIdle(harness);
    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(Game::Screen::Container, harness.game->currentScreen());
    EXPECT_GE(harness.pc->position().x, 8.0f);
}

TEST(C10DoorBetween, a_queued_container_click_stops_when_a_dialog_is_under_way) {
    MovementHarness harness;
    auto box = harness.game->newPlaceable();
    box->setPosition(glm::vec3(10.0f, 0.0f, 0.0f));
    box->setHasInventory(true);
    box->setUsable(true);
    harness.area->add(box);
    TestGameModule::setCurrentScreen(*harness.game, static_cast<int>(Game::Screen::InGame));
    auto action = harness.game->newAction<OpenContainerAction>(box);
    harness.pc->addAction(action);
    harness.pc->update(kTick);
    ASSERT_FALSE(action->isCompleted());

    harness.game->setDialogUnderWay(true);
    harness.pc->update(kTick);
    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(Creature::MovementType::None, harness.pc->movementType());
    EXPECT_EQ(Game::Screen::InGame, harness.game->currentScreen());
    EXPECT_FALSE(box->isOpen());
}

TEST(C10DoorBetween, clicking_a_container_off_the_walkmesh_walks_to_the_ground_beside_it) {
    MovementHarness harness;
    auto box = harness.game->newPlaceable();
    box->setPosition(glm::vec3(10.0f, 3.0f, 0.0f)); // 1 m past the corridor's edge
    box->setHasInventory(true);
    harness.area->add(box);
    // The pwk use point sits 1 m back, on the corridor; without it the
    // placeable's origin is off the ground and the walk gives up.
    harness.giveUsePoint(*box, glm::vec3(0.0f, -1.0f, 0.0f));
    // MERGE-NOTE(next/D): no setOnReached() upstream, as above.
    auto action = harness.game->newAction<OpenContainerAction>(box);
    harness.pc->addAction(action);
    harness.pc->update(kTick);
    EXPECT_FALSE(action->isCompleted());
    ticksUntilIdle(harness);
    ASSERT_TRUE(action->isCompleted());
    glm::vec3 openedAt = harness.pc->position();
    EXPECT_GT(openedAt.x, 7.0f);
    EXPECT_LT(glm::distance(glm::vec2(openedAt), glm::vec2(box->position())), 3.5f);
}

TEST(C10DoorBetween, using_a_placeable_off_the_walkmesh_walks_to_the_ground_beside_it) {
    MovementHarness harness;
    auto panel = harness.game->newPlaceable();
    panel->setPosition(glm::vec3(10.0f, 3.0f, 0.0f));
    harness.area->add(panel);
    harness.giveUsePoint(*panel, glm::vec3(0.0f, -1.0f, 0.0f));
    // MERGE-NOTE(next/D): upstream's ActionInteractObject queues an OpenContainerAction.
    auto action = harness.game->newAction<OpenContainerAction>(panel);
    harness.pc->addAction(action);
    harness.pc->update(kTick);
    EXPECT_FALSE(action->isCompleted());
    ticksUntilIdle(harness);
    EXPECT_GT(harness.pc->position().x, 7.0f);
}

TEST(C10DoorBetween, using_an_unreachable_placeable_gives_up) {
    MovementHarness harness;
    auto box = unreachableContainer(harness, false);
    harness.pc->addAction(harness.game->newAction<OpenContainerAction>(box));
    int ticks = ticksUntilIdle(harness);
    EXPECT_TRUE(harness.pc->actions().empty()) << "still queued after " << ticks << " ticks";
}

TEST(C10DoorBetween, a_queued_lockpick_does_not_open_its_container_over_a_conversation) {
    MovementHarness harness;
    auto box = harness.game->newPlaceable();
    box->setPosition(glm::vec3(10.0f, 0.0f, 0.0f));
    box->setHasInventory(true);
    box->setUsable(true);
    box->setLocked(true);
    harness.area->add(box);
    harness.pc->attributes().setSkillRank(SkillType::Security, 40);
    TestGameModule::setCurrentScreen(*harness.game, static_cast<int>(Game::Screen::InGame));
    auto action = harness.game->newAction<UnlockObjectAction>(box);
    harness.pc->addAction(action);
    harness.pc->update(kTick);
    ASSERT_FALSE(action->isCompleted());

    TestGameModule::setCurrentScreen(*harness.game, static_cast<int>(Game::Screen::Conversation));
    auto pausedAt = harness.pc->position();
    for (int tick = 0; tick < 300; ++tick) {
        harness.pc->update(kTick);
    }
    EXPECT_EQ(Game::Screen::Conversation, harness.game->currentScreen());
    EXPECT_EQ(pausedAt, harness.pc->position());
    EXPECT_TRUE(box->isLocked());
    EXPECT_FALSE(action->isCompleted());

    TestGameModule::setCurrentScreen(*harness.game, static_cast<int>(Game::Screen::InGame));
    ticksUntilIdle(harness);
    EXPECT_TRUE(action->isCompleted());
    EXPECT_FALSE(box->isLocked());
    EXPECT_EQ(Game::Screen::Container, harness.game->currentScreen());
}

TEST(C10DoorBetween, picking_the_lock_of_an_unreachable_container_gives_up) {
    MovementHarness harness;
    auto box = unreachableContainer(harness, true);
    harness.pc->addAction(harness.game->newAction<UseSkillAction>(SkillType::Security, box));
    int ticks = ticksUntilIdle(harness);
    EXPECT_TRUE(harness.pc->actions().empty()) << "still queued after " << ticks << " ticks";
    EXPECT_TRUE(box->isLocked());
}

// A lock with creatures standing between the picker and its use point: each
// walk there ends at them, short of the point, and the next one sets out the
// same way. The Security try gives up instead of walking at it for good
// (Trask at end_door10_cut2 with the player on the use point, perf audit).
TEST(C10DoorBetween, picking_the_lock_of_a_door_creatures_stand_in_front_of_gives_up) {
    MovementHarness harness;
    wallOfCreatures(harness);
    harness.pc->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    // Standing: a party member at zero vitality is down, and refused the try outright.
    harness.pc->setPC(false);
    harness.pc->setMaxHitPoints(10);
    harness.pc->setCurrentHitPoints(10);
    ASSERT_FALSE(harness.pc->isTemporarilyDead());
    auto door = harness.game->newDoor();
    door->setPosition(glm::vec3(10.0f, 0.0f, 0.0f));
    door->setLocked(true);
    harness.area->add(door);

    harness.pc->addAction(harness.game->newAction<UseSkillAction>(SkillType::Security, door));
    int ticks = ticksUntilIdle(harness);
    EXPECT_TRUE(harness.pc->actions().empty()) << "still queued after " << ticks << " ticks";
    EXPECT_TRUE(door->isLocked());
    EXPECT_FALSE(door->isOpen());
}

// A container with creatures standing between the opener and its use point:
// every walk there ends at them. Close by, it is opened from where the
// opener stands; before, the use waited for good for them to step away (the
// pass card's body bag in tar_m10aa with Carth on its use point).
namespace {

std::vector<std::shared_ptr<Creature>> wallOfCreaturesAt(MovementHarness &harness, float x) {
    std::vector<std::shared_ptr<Creature>> wall;
    for (float y = -2.0f; y <= 2.01f; y += 1.0f) {
        wall.push_back(harness.spawn(glm::vec3(x, y, 0.0f)));
    }
    return wall;
}

std::shared_ptr<Placeable> containerAt(MovementHarness &harness, float x) {
    auto box = harness.game->newPlaceable();
    box->setPosition(glm::vec3(x, 0.0f, 0.0f)); // on the walkmesh
    box->setHasInventory(true);
    box->setUsable(true);
    harness.area->add(box);
    return box;
}

} // namespace

TEST(C10DoorBetween, opening_a_container_held_up_close_by_opens_it_from_there) {
    MovementHarness harness;
    wallOfCreaturesAt(harness, 9.2f);
    auto box = containerAt(harness, 10.0f);
    auto action = harness.game->newAction<OpenContainerAction>(box);
    harness.pc->addAction(action);
    int ticks = ticksUntilIdle(harness);
    EXPECT_TRUE(action->isCompleted()) << "still queued after " << ticks << " ticks";
    EXPECT_LT(harness.pc->position().x, 9.2f) << "it did not pass the creatures";
    EXPECT_LT(glm::distance(glm::vec2(harness.pc->position()), glm::vec2(box->position())), 2.6f);
    EXPECT_TRUE(box->isOpen()) << "the leader opened it";
}

TEST(C10DoorBetween, opening_a_container_held_up_far_off_gives_up) {
    MovementHarness harness;
    wallOfCreaturesAt(harness, 5.0f);
    auto box = containerAt(harness, 10.0f);
    auto action = harness.game->newAction<OpenContainerAction>(box);
    harness.pc->addAction(action);
    int ticks = ticksUntilIdle(harness);
    EXPECT_TRUE(harness.pc->actions().empty()) << "still queued after " << ticks << " ticks";
    EXPECT_FALSE(box->isOpen());
    EXPECT_LT(harness.pc->position().x, 5.0f);
}

// The same for a ranged attacker in range with a wall in the way and no path
// to close in: the close-in walk is one walk, so its failures add up. Before,
// the walk into range ended "reached" every frame and reset them, and the PC
// stood for good 23 m from tar08_davikguest03 (locked in a side room).
TEST(C10DoorBetween, a_ranged_attack_with_no_line_of_fire_and_no_path_gives_up) {
    MovementHarness harness;
    ON_CALL(harness.engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(pistolBaseItems()));
    auto gff = resource::Gff::Builder()
                   .field(resource::Gff::Field::newCExoString("Tag", "pistol"))
                   .field(resource::Gff::Field::newInt("BaseItem", kDoorTestPistol))
                   .field(resource::Gff::Field::newWord("StackSize", 1))
                   .build();
    auto pistol = harness.game->newItem();
    pistol->deserialize(*gff, SerializedIdentityContext::templateResource());
    ASSERT_TRUE(harness.pc->equip(InventorySlots::rightWeapon, pistol));

    auto target = harness.spawn(glm::vec3(8.0f, 8.0f, 0.0f));
    target->setFaction(Faction::Hostile1);
    target->setMaxHitPoints(40);
    target->setCurrentHitPoints(40);
    ASSERT_LT(harness.pc->getDistanceTo(*target), harness.pc->maxAttackRange(*target));
    // A wall (no door) between the two.
    ON_CALL(harness.sceneGraph, testLineOfSight(_, _, _))
        .WillByDefault(Invoke([](const glm::vec3 &origin, const glm::vec3 &dest, scene::Collision &collision) {
            collision.user = nullptr;
            collision.intersection = 0.5f * (origin + dest);
            return true;
        }));

    auto action = harness.game->newAction<AttackObjectAction>(target);
    harness.pc->addAction(action);
    int tick = 0;
    for (; tick < 30 * 30 && !harness.pc->actions().empty(); ++tick) {
        harness.pc->update(kTick);
        harness.game->combat().update(kTick);
    }
    EXPECT_TRUE(harness.pc->actions().empty()) << "attack still queued after " << tick << " ticks";
    EXPECT_EQ(40, target->currentHitPoints());
}

// A cast at a target within its range but with no clear line to it, and no
// path to walk for one, gives up as the attack above does. Before, its walk
// for a clear line was set out again every frame and never given up: the
// PC's sonic grenade at the cook (vulkarcook) behind a shut ptar_secdoor
// (tar_m10aa, co-op g8_vulk12..19) held the PC on one spot for about 9000
// ticks while the party fought on without it.
TEST(C10DoorBetween, a_cast_with_no_clear_line_and_no_path_gives_up) {
    MovementHarness harness;
    auto target = harness.spawn(glm::vec3(8.0f, 8.0f, 0.0f));
    target->setFaction(Faction::Hostile1);
    target->setMaxHitPoints(40);
    target->setCurrentHitPoints(40);
    auto spell = std::make_shared<Spell>();
    spell->range = 20.0f;
    spell->castTime = 1.0f;
    ASSERT_LT(harness.pc->getDistanceTo(*target), spell->range) << "within the spell's range";
    // A wall (no door) between the two.
    ON_CALL(harness.sceneGraph, testLineOfSight(_, _, _))
        .WillByDefault(Invoke([](const glm::vec3 &origin, const glm::vec3 &dest, scene::Collision &collision) {
            collision.user = nullptr;
            collision.intersection = 0.5f * (origin + dest);
            return true;
        }));

    auto action = harness.game->newAction<CastSpellAtObjectAction>(spell, target, std::nullopt, /*cheat=*/true);
    harness.pc->addAction(action);
    int tick = 0;
    for (; tick < 30 * 30 && !harness.pc->actions().empty(); ++tick) {
        harness.pc->update(kTick);
        harness.game->combat().update(kTick);
    }
    EXPECT_TRUE(harness.pc->actions().empty()) << "cast still queued after " << tick << " ticks";
    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(40, target->currentHitPoints());
}

// Friendly collision on this build (t4fix item 8): upstream's
// findCreatureCollision blocks every live creature, a companion included, in
// K1 and K2 alike; friendlyCollisionOff is ours and lets party pairs pass.
// Upstream steps a creature only onto a room walkmesh (stepCreatureTo), so
// the step is given one here.
TEST(C10FriendlyCollision, the_leader_is_stopped_by_a_companion_as_upstream_unless_the_option_lets_it_through) {
    for (bool off : {false, true}) {
        MovementHarness harness;
        graphics::Walkmesh walkmesh;
        auto room = std::make_shared<scene::WalkmeshSceneNode>(
            std::shared_ptr<graphics::Walkmesh>(std::shared_ptr<void>(), &walkmesh), harness.sceneGraph, harness.engine.services().graphics, harness.engine.services().audio,
            harness.engine.services().resource);
        ON_CALL(harness.sceneGraph, findRoomWalkmesh(_)).WillByDefault(Return(room));
        harness.engine.options().game.friendlyCollisionOff = off;
        harness.pc->setPosition(glm::vec3(-2.0f, 0.0f, 0.0f));
        auto companion = addFollower(harness, glm::vec3(0.0f, 0.0f, 0.0f));
        // A party member at 0 HP is down and blocks nobody (upstream).
        companion->setMaxHitPoints(10);
        companion->setCurrentHitPoints(10);
        // One straight 3 m step through the companion's spot.
        harness.area->moveCreatureByDistance(harness.pc, glm::vec2(1.0f, 0.0f), 3.0f, Area::MoveFacing::Turn);
        const float x = harness.pc->position().x;
        if (off) {
            EXPECT_FLOAT_EQ(1.0f, x) << "the option off: through the companion";
        } else {
            EXPECT_LT(x, 0.0f) << "upstream: stopped at the companion";
            EXPECT_GT(x, -2.0f) << "it still stepped up to the companion";
        }
        harness.engine.options().game.friendlyCollisionOff = false;
    }
}

// Live (coop_guest_npc bridge, end_m01aa): the host's PC set out with a
// guest's Trask standing idle a metre away, bumped him, and took the way round
// whose corners lay off the walkmesh; the walk ended against a wall off the
// pathfinder's ground and no path could be planned from there again. A way
// round over ground the pathfinder does not walk counts as blocked, so the
// other side is taken. Here the companion stands up the corridor, near its
// edge, and the way past its far side would leave the corridor.
TEST(C10Avoidance, the_way_round_a_companion_keeps_to_the_walkmesh) {
    MovementHarness harness;
    harness.pc->setPosition(glm::vec3(-10.0f, 0.3f, 0.0f));
    const float bearing = glm::radians(57.0f);
    addFollower(harness, glm::vec3(-10.0f + std::cos(bearing), 0.3f + std::sin(bearing), 0.0f));
    auto action = harness.game->newAction<MoveToPointAction>(glm::vec3(10.0f, 0.3f, 0.0f));
    harness.pc->addAction(action);
    for (int tick = 0; tick < 30 * 30 && !action->isCompleted(); ++tick) {
        harness.pc->update(kTick);
    }
    EXPECT_TRUE(action->isCompleted());
    EXPECT_GT(harness.pc->position().x, 8.5f) << "walked past the companion";
    EXPECT_LE(glm::abs(harness.pc->position().y), 2.0f);
}

// Live (tar_m05aa, g10_chain_dan1 and g11 probes): the leader stood 0.81 m from an idle companion, inside the way
// round's hexagon, on the sewer floor at height 29. The way in from inside is the corner nearest the leader, but the
// corners were compared in three dimensions against the leader's flat (zero-height) point, so the lowest corner won:
// one across the companion's flank, whose leg ran straight into it. The second bump ended every walk at once and the
// leader never moved again. The corner is the nearest one seen from above, whatever the ground's height.
TEST(C10Avoidance, the_way_in_from_inside_the_hexagon_is_the_nearest_corner_seen_from_above) {
    const glm::vec3 companion(219.476f, 140.429f, 29.04f);
    const glm::vec3 stepDir(-0.93f, 0.37f, 0.0f);
    // Sloping sewer floor: lower to the east and the north, as measured.
    const auto ground = [](const glm::vec2 &p) { return 29.0f - 0.2f * (p.x - 219.476f) - 0.15f * (p.y - 140.429f); };
    const AvoidanceHex hex = computeAvoidanceHex(companion, stepDir, 0.955f, ground);
    const glm::vec3 leader(220.049f, 139.861f, 0.0f);   // taken flat, as findAvoidanceEntryAndExit does
    int nearest = 0;
    for (int i = 1; i < 6; ++i) {
        if (glm::distance2(glm::vec2(hex.v[i]), glm::vec2(leader)) < glm::distance2(glm::vec2(hex.v[nearest]), glm::vec2(leader))) {
            nearest = i;
        }
    }
    EXPECT_EQ(nearest, closestAvoidanceHexCorner(hex, leader));
}

// --- Attack range: a co-op player's character ---------------------------------

namespace {

// A foe that has come nearer to the attacker than its desired attack distance
// (1.6 m here: the harness creatures have no hit radius), well within reach.
std::shared_ptr<Creature> spawnFoeTooNear(MovementHarness &harness, const Creature &attacker) {
    auto foe = harness.spawn(attacker.position() + glm::vec3(1.0f, 0.0f, 0.0f));
    foe->setFaction(Faction::Hostile1);
    foe->setMaxHitPoints(40);
    foe->setCurrentHitPoints(40);
    return foe;
}

// One update of a fresh attack on the foe, as each round's new attack makes.
AttackApproachStep approachOnce(MovementHarness &harness, Creature &attacker, const std::shared_ptr<Creature> &foe) {
    auto attack = harness.game->newAction<AttackObjectAction>(foe);
    AttackApproach approach;
    return approachAttackTarget(attacker, *foe, kTick, approach, *harness.game, *attack, false);
}

} // namespace

// The rule this section is about: a creature outside the party does not attack
// from nearer than its desired distance, it walks back to it first; a party
// member attacks from where it stands.
TEST(C10AttackRange, a_creature_outside_the_party_backs_off_from_a_foe_too_near) {
    MovementHarness harness;
    auto outsider = harness.spawn(glm::vec3(9.0f, 0.0f, 0.0f));
    auto foe = spawnFoeTooNear(harness, *outsider);
    ASSERT_LT(outsider->getDistanceTo(*foe), outsider->desiredAttackRange(*foe) - 0.3f);
    ASSERT_LT(outsider->getDistanceTo(*foe), outsider->maxAttackRange(*foe));
    EXPECT_EQ(AttackApproachStep::Approaching, approachOnce(harness, *outsider, foe));
}

TEST(C10AttackRange, a_party_member_attacks_a_foe_too_near_from_where_it_stands) {
    MovementHarness harness;
    harness.pc->setPosition(glm::vec3(9.0f, 0.0f, 0.0f));
    auto foe = spawnFoeTooNear(harness, *harness.pc);
    EXPECT_EQ(AttackApproachStep::Reached, approachOnce(harness, *harness.pc, foe));
}

// A co-op guest's own character is not in the host's party table (a puppet
// marked as a co-op party character, CoopSession::hostSpawnGuest), and fights
// as a party member does. Before, it was held to the rule for creatures
// outside the party: each round's attack found any foe that had come nearer
// than the desired distance "too near" and walked the character back to that
// distance instead of swinging ("your character is frequently out of range
// and moves around for the perfect distance", playtest 2026-12-07, Taris).
TEST(C10AttackRange, a_coop_melee_order_can_approach_a_visible_enemy_before_perception_refresh) {
    MovementHarness harness;
    auto guest = harness.spawn(glm::vec3(-8.0f, 0.0f, 0.0f));
    guest->setFaction(Faction::Player);
    guest->setPuppet(true);
    auto foe = harness.spawn(glm::vec3(-2.0f, 0.0f, 0.0f));
    foe->setFaction(Faction::Hostile1);
    ASSERT_FALSE(guest->hasDetectedTarget(*foe));
    guest->setCoopPartyCharacter(true);
    ASSERT_TRUE(guest->hasDetectedTarget(*foe));
    EXPECT_EQ(AttackApproachStep::Approaching, approachOnce(harness, *guest, foe));
    foe->setPosition(glm::vec3(10.0f, 0.0f, 0.0f));
    EXPECT_FALSE(guest->hasDetectedTarget(*foe));
}

TEST(C10AttackRange, a_coop_players_character_attacks_a_foe_too_near_from_where_it_stands) {
    MovementHarness harness;
    auto guest = harness.spawn(glm::vec3(9.0f, 0.0f, 0.0f));
    guest->setFaction(Faction::Player);
    guest->setPuppet(true);
    guest->setCoopPartyCharacter(true);
    ASSERT_FALSE(harness.game->party().isMember(*guest));
    auto foe = spawnFoeTooNear(harness, *guest);
    ASSERT_LT(guest->getDistanceTo(*foe), guest->desiredAttackRange(*foe) - 0.3f);

    // Round after round, with the foe edging about inside the desired distance.
    const glm::vec3 stood = guest->position();
    for (int round = 0; round < 6; ++round) {
        foe->setPosition(guest->position() + glm::vec3(1.0f + 0.05f * static_cast<float>(round % 3), 0.0f, 0.0f));
        EXPECT_EQ(AttackApproachStep::Reached, approachOnce(harness, *guest, foe)) << "round " << round;
        EXPECT_EQ(Creature::MovementType::None, guest->movementType()) << "round " << round;
    }
    EXPECT_EQ(stood, guest->position()) << "it stood its ground";
}
