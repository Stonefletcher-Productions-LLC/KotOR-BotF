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

// Playtest 1 gameplay fixes (batch P1-Game, eval/spec/p1_game.md).

#include <gtest/gtest.h>

#include "reone/game/game.h"
#include "reone/game/areamapstate.h"
#include "reone/resource/gff.h"

using namespace reone;
using namespace reone::game;

TEST(P1GameAutosave, ModuleSaveRules) {
    EXPECT_EQ(AutosaveOnEnter::Force, parseAutosaveOnEnter(std::string("force")));
    EXPECT_EQ(AutosaveOnEnter::Yes, parseAutosaveOnEnter(std::string("YES")));
    EXPECT_EQ(AutosaveOnEnter::No, parseAutosaveOnEnter(std::string("no")));
    EXPECT_EQ(AutosaveOnEnter::Missing, parseAutosaveOnEnter(std::nullopt));

    // force always saves; no never does.
    EXPECT_TRUE(shouldAutosaveOnEnter(AutosaveOnEnter::Force, false, false));
    EXPECT_FALSE(shouldAutosaveOnEnter(AutosaveOnEnter::No, true, true));
    // yes waits 15 minutes and needs the AutoSave option.
    EXPECT_FALSE(shouldAutosaveOnEnter(AutosaveOnEnter::Yes, true, false));
    EXPECT_FALSE(shouldAutosaveOnEnter(AutosaveOnEnter::Yes, false, true));
    EXPECT_TRUE(shouldAutosaveOnEnter(AutosaveOnEnter::Yes, true, true));
    // A module with no row waits 15 minutes only.
    EXPECT_TRUE(shouldAutosaveOnEnter(AutosaveOnEnter::Missing, false, true));
    EXPECT_FALSE(shouldAutosaveOnEnter(AutosaveOnEnter::Missing, true, false));
}

// A KotOR map whose canvas pixels are world units: MapResX 16 gives a
// 16 x 9 grid, stored as 17 x 10 cells.
static std::shared_ptr<resource::Gff> pixelMapAre(int resX = 16) {
    using resource::Gff;
    auto map = Gff::Builder()
                   .field(Gff::Field::newInt("MapResX", resX))
                   .field(Gff::Field::newInt("NorthAxis", 0))
                   .field(Gff::Field::newFloat("MapPt1X", 0.0f))
                   .field(Gff::Field::newFloat("MapPt1Y", 0.0f))
                   .field(Gff::Field::newFloat("MapPt2X", 1.0f))
                   .field(Gff::Field::newFloat("MapPt2Y", 1.0f))
                   .field(Gff::Field::newFloat("WorldPt1X", 0.0f))
                   .field(Gff::Field::newFloat("WorldPt1Y", 0.0f))
                   .field(Gff::Field::newFloat("WorldPt2X", 440.0f))
                   .field(Gff::Field::newFloat("WorldPt2Y", 256.0f))
                   .build();
    return Gff::Builder().field(Gff::Field::newStruct("Map", map)).build();
}

static AreaMapState pixelMap(int resX = 16) {
    AreaMapState state;
    state.load(resource::GameID::KotOR, "test", *pixelMapAre(resX));
    return state;
}

// Ported from our MapExploration to upstream's AreaMapState (#448).

TEST(P1GameMapFog, PartyRevealUncoversTheCellsAroundAMember) {
    auto grid = pixelMap();
    ASSERT_TRUE(grid.isLoaded());
    EXPECT_EQ(17, grid.storedColumns());
    EXPECT_EQ(10, grid.storedRows());
    EXPECT_EQ(0, grid.exploredCount());
    grid.setExplored(glm::vec2(220.0f, 128.0f), AreaMapState::kPartyRevealRadius);
    EXPECT_TRUE(grid.isExplored(glm::vec2(220.0f, 128.0f)));
    EXPECT_GE(grid.exploredCount(), 3);
    EXPECT_LE(grid.exploredCount(), 5);
    EXPECT_FALSE(grid.isExplored(glm::vec2(10.0f, 10.0f)));
    // Off the map: nothing.
    grid.setExplored(glm::vec2(-500.0f, 900.0f), 0);
    EXPECT_LE(grid.exploredCount(), 5);
    grid.setFullyExplored();
    EXPECT_EQ(17 * 10, grid.exploredCount());
}

TEST(P1GameMapFog, SavedGridRoundTrips) {
    auto grid = pixelMap();
    grid.setExplored(glm::vec2(40.0f, 230.0f), 3);
    grid.setExplored(glm::vec2(350.0f, 50.0f), 1);
    auto git = resource::Gff::Builder().field(resource::Gff::Field::newStruct("AreaMap", grid.writeToGit())).build();

    auto restored = pixelMap();
    restored.loadFromGit(*git);
    EXPECT_EQ(grid.exploredCount(), restored.exploredCount());
    EXPECT_EQ(grid.bytes(), restored.bytes());
    // A grid of another size is not applied.
    auto other = pixelMap(40);
    other.loadFromGit(*git);
    EXPECT_EQ(0, other.exploredCount());
}

TEST(P1GameMapFog, SharedGridBytesAggregateAndApply) {
    // The host's grid is the union of what each player's character revealed;
    // a client applies it exactly (replace), never adds cells of its own.
    auto host = pixelMap();
    host.setExplored(glm::vec2(80.0f, 50.0f), AreaMapState::kPartyRevealRadius);  // the host's character
    host.setExplored(glm::vec2(350.0f, 180.0f), AreaMapState::kPartyRevealRadius); // a guest's character
    auto bytes = host.bytes();
    EXPECT_EQ((17u * 10u + 7u) / 8u, bytes.size());

    auto client = pixelMap();
    client.setExplored(glm::vec2(220.0f, 128.0f), 2); // local-only cells vanish when the host's grid arrives
    ASSERT_TRUE(client.setBytes(17, 10, bytes));
    EXPECT_EQ(host.exploredCount(), client.exploredCount());
    EXPECT_EQ(bytes, client.bytes());
    EXPECT_FALSE(client.isExplored(glm::vec2(220.0f, 128.0f)));

    // merge is a union; a wrong size or short buffer changes nothing.
    auto other = pixelMap();
    other.setExplored(glm::vec2(220.0f, 128.0f), 1);
    ASSERT_TRUE(client.mergeBytes(17, 10, other.bytes()));
    EXPECT_EQ(host.exploredCount() + other.exploredCount(), client.exploredCount());
    int before = client.exploredCount();
    EXPECT_FALSE(client.setBytes(40, 20, bytes));
    EXPECT_FALSE(client.setBytes(17, 10, std::vector<uint8_t>(10, 0xff)));
    EXPECT_FALSE(client.mergeBytes(17, 10, std::vector<uint8_t>(10, 0xff)));
    EXPECT_EQ(before, client.exploredCount());
    // An area without a map takes nothing.
    AreaMapState none;
    EXPECT_FALSE(none.setBytes(17, 10, bytes));
    EXPECT_TRUE(none.bytes().empty());
}
