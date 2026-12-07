/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/coopsession.h"
#include "reone/game/game.h"
#include "reone/net/transport.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

namespace {

class FixedTickGame : public testing::Test {
protected:
    void SetUp() override {
        _engine.init();
        // The engine's own mode: whole fixed ticks from an accumulator.
        _engine.gameOptions().variableStep = false;
        _engine.gameOptions().maxTicksPerFrame = 5;
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
    }

    void frames(int count, float frameTime) {
        for (int i = 0; i < count; ++i) {
            _game->update(frameTime);
        }
    }

    TestEngine _engine;
    StubConsole _console;
    std::unique_ptr<Game> _game;
};

} // namespace

TEST_F(FixedTickGame, tick_count_follows_simulated_time_not_frame_count) {
    frames(60, 1.0f / 60.0f);
    EXPECT_EQ(30u, _game->tickCount());
    EXPECT_EQ(60u, _game->frameCount());

    frames(144, 1.0f / 144.0f);
    EXPECT_EQ(60u, _game->tickCount());
}

TEST_F(FixedTickGame, a_long_frame_runs_at_most_the_clamp) {
    _game->update(2.0f);
    EXPECT_EQ(5u, _game->tickCount());
}

TEST_F(FixedTickGame, closed_gate_runs_only_granted_ticks) {
    _game->setTickGate(true);
    frames(30, 1.0f / 60.0f);
    EXPECT_EQ(0u, _game->tickCount());

    _game->grantTicks(3);
    frames(30, 1.0f / 60.0f);
    EXPECT_EQ(3u, _game->tickCount());
    EXPECT_EQ(0u, _game->tickAllowance());

    // A grant is spent at the tick rate, never faster: four ticks at 144 Hz
    // frames take about 19 frames, and a single long frame still clamps.
    _game->grantTicks(4);
    frames(10, 1.0f / 144.0f);
    EXPECT_EQ(5u, _game->tickCount());
    _game->update(1.0f);
    EXPECT_EQ(7u, _game->tickCount());

    _game->setTickGate(false);
    frames(2, 1.0f / 60.0f);
    EXPECT_EQ(8u, _game->tickCount());
}

// A co-op host hears how many ticks each frame ran: a frame that catches up
// sends one snapshot for its ticks, not one each (CoopSession::afterTick).
TEST_F(FixedTickGame, a_co_op_host_is_told_the_ticks_of_each_frame) {
    CoopConfig config;
    config.role = CoopRole::Host;
    config.build = "build-A";
    config.playerName = "Host";
    auto [host, client] = net::createLoopbackPair(); // nobody joins: the other end only stays open
    auto session = std::make_shared<CoopSession>(*_game, config, std::move(host));
    _game->setCoopSession(session);

    _game->update(0.04f);  // one tick
    _game->update(0.1f);   // three, back to back
    _game->update(0.005f); // too short for one
    EXPECT_EQ(4u, _game->tickCount());
    auto pacing = session->statusJson().at("pacing").as_object();
    EXPECT_EQ(3, pacing.at("maxTicksPerFrame").to_number<int64_t>());
    const auto &frames = pacing.at("ticksPerFrame").as_object();
    EXPECT_EQ(1, frames.at("0").to_number<int64_t>());
    EXPECT_EQ(1, frames.at("1").to_number<int64_t>());
    EXPECT_EQ(0, frames.at("2").to_number<int64_t>());
    EXPECT_EQ(1, frames.at("3+").to_number<int64_t>());
    EXPECT_EQ(0, pacing.at("snapshotsSuperseded").to_number<int64_t>()) << "nobody to send to";

    _game->setCoopSession(nullptr);
}
