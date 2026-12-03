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

#include <gtest/gtest.h>

#include "reone/game/coopcommand.h"
#include "reone/game/pathfinder.h"

using namespace reone;
using namespace reone::game;

namespace {

// A walkable quad (two faces) from (x0, y0) to (x1, y1), its height z0 at x0
// and z1 at x1 (a ramp when they differ), as its own room.
void addQuad(Uniwalk &uni, float x0, float y0, float x1, float y1, float z0, float z1) {
    uint32_t base = static_cast<uint32_t>(uni.vertices.size());
    uni.vertices.push_back({x0, y0, z0});
    uni.vertices.push_back({x0, y1, z0});
    uni.vertices.push_back({x1, y1, z1});
    uni.vertices.push_back({x1, y0, z1});
    uint32_t first = static_cast<uint32_t>(uni.faces.size());
    Uniface a {{base, base + 1, base + 2}};
    Uniface b {{base, base + 2, base + 3}};
    for (Uniface *face : {&a, &b}) {
        for (uint32_t i = 0; i < 3; ++i) {
            face->adjecent[i] = UINT32_MAX;
        }
    }
    uni.faces.push_back(a);
    uni.faces.push_back(b);
    uni.rooms.push_back({first, first + 2, {x0, y0, std::min(z0, z1)}, {x1, y1, std::max(z0, z1)}});
}

// A lower floor (z = 0, x 0..4), a ramp up (x 4..6) and a raised floor
// (z = 2, x 6..10): the shape of a village floor below a gate's raised floor.
void buildTwoLevels(Pathfinder &pf) {
    addQuad(pf.uni, 0.0f, 0.0f, 4.0f, 4.0f, 0.0f, 0.0f);
    addQuad(pf.uni, 4.0f, 0.0f, 6.0f, 4.0f, 0.0f, 2.0f);
    addQuad(pf.uni, 6.0f, 0.0f, 10.0f, 4.0f, 2.0f, 2.0f);
    uniwalkFinalize(pf.uni);
}

} // namespace

TEST(CoopWalkTarget, a_point_on_a_raised_floor_sent_at_the_walkers_height_goes_to_that_floor) {
    // A guest that sends only x, y (its own creature's height as z) asks for
    // a point of the raised floor: the host walks it up there, as its own
    // moveto would, instead of refusing "no walkable ground within 2 m".
    Pathfinder pf;
    buildTwoLevels(pf);
    const glm::vec3 from {1.0f, 2.0f, 0.0f};

    auto target = coopWalkTarget(pf, from, {8.0f, 2.0f, 0.0f});
    ASSERT_TRUE(target.has_value());
    EXPECT_NEAR(target->x, 8.0f, 1e-4f);
    EXPECT_NEAR(target->y, 2.0f, 1e-4f);
    EXPECT_NEAR(target->z, 2.0f, 1e-3f);
}

TEST(CoopWalkTarget, a_picked_height_is_kept_and_a_walker_above_reaches_the_floor_below) {
    Pathfinder pf;
    buildTwoLevels(pf);

    // The client sent the raised floor's own height: the point as sent.
    auto picked = coopWalkTarget(pf, {1.0f, 2.0f, 0.0f}, {8.0f, 2.0f, 2.0f});
    ASSERT_TRUE(picked.has_value());
    EXPECT_NEAR(picked->z, 2.0f, 1e-4f);

    // From the raised floor down to the lower one.
    auto down = coopWalkTarget(pf, {8.0f, 2.0f, 2.0f}, {1.0f, 2.0f, 2.0f});
    ASSERT_TRUE(down.has_value());
    EXPECT_NEAR(down->x, 1.0f, 1e-4f);
    EXPECT_NEAR(down->y, 2.0f, 1e-4f);
}

TEST(CoopWalkTarget, a_point_just_off_a_raised_floor_snaps_onto_it) {
    Pathfinder pf;
    buildTwoLevels(pf);

    // Half a metre past the raised floor's far edge, sent at the lower height.
    auto target = coopWalkTarget(pf, {1.0f, 2.0f, 0.0f}, {10.5f, 2.0f, 0.0f});
    ASSERT_TRUE(target.has_value());
    EXPECT_LE(target->x, 10.0f + 1e-3f);
    EXPECT_GE(target->x, 8.5f);
    EXPECT_NEAR(target->z, 2.0f, 1e-3f);

    // Nothing walkable within 2 m: refused.
    EXPECT_FALSE(coopWalkTarget(pf, {1.0f, 2.0f, 0.0f}, {14.0f, 2.0f, 0.0f}).has_value());
}

TEST(CoopWalkTarget, a_floor_the_walker_cannot_reach_gives_way_to_one_it_can) {
    // A gallery at z = 8 over the floor, not joined to it: a point under the
    // gallery picked at the gallery's height walks to the floor below.
    Pathfinder pf;
    addQuad(pf.uni, 0.0f, 0.0f, 10.0f, 4.0f, 0.0f, 0.0f);
    addQuad(pf.uni, 4.0f, 0.0f, 6.0f, 4.0f, 8.0f, 8.0f);
    uniwalkFinalize(pf.uni);

    auto heights = coopWalkableHeightsAt(pf, 5.0f, 2.0f);
    ASSERT_EQ(2u, heights.size());
    EXPECT_NEAR(heights[0], 0.0f, 1e-4f);
    EXPECT_NEAR(heights[1], 8.0f, 1e-4f);

    auto target = coopWalkTarget(pf, {1.0f, 2.0f, 0.0f}, {5.0f, 2.0f, 8.0f});
    ASSERT_TRUE(target.has_value());
    EXPECT_NEAR(target->x, 5.0f, 1e-4f);
    EXPECT_NEAR(target->z, 0.0f, 1e-4f);
}

TEST(CoopWalkTarget, no_walkmesh_leaves_the_point_as_sent) {
    Pathfinder pf;
    auto target = coopWalkTarget(pf, {0.0f, 0.0f, 0.0f}, {3.0f, 4.0f, 5.0f});
    ASSERT_TRUE(target.has_value());
    EXPECT_EQ(glm::vec3(3.0f, 4.0f, 5.0f), *target);
}
