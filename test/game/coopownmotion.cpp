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

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

#include <gtest/gtest.h>

#include "reone/game/coopownmotion.h"
#include "reone/net/protocol.h"

using namespace reone::game;

namespace {

// v0.2.14 playtest: the guest's own character stuttered while running with
// the keys, on a clean link. The host's states of it arrive about one a
// tick, but unevenly; drawn at the newest state each tick it moved in
// 0x/2x steps. These run a fake clock: a host ticking at 30 Hz, its
// states arriving a tick late plus a jitter of zero or one tick.

constexpr float kTick = 1.0f / 30.0f;
constexpr float kSpeed = 5.0f; // a run, m/s
constexpr int kLatency = 1;    // host to guest, ticks
constexpr int kInputLatency = 1; // guest to host, ticks

/** Zero or one tick, fixed (a small LCG): some client ticks get no state, the next two. */
std::vector<int> jitterSequence(int count) {
    std::vector<int> jitter;
    uint32_t state = 12345u;
    for (int i = 0; i < count; ++i) {
        state = state * 1103515245u + 12345u;
        jitter.push_back(static_cast<int>((state >> 16) & 1u));
    }
    return jitter;
}

struct Spread {
    double mean {0.0};
    double sd {0.0};
    float min {0.0f};
    float max {0.0f};
};

Spread spreadOf(const std::vector<float> &steps) {
    Spread s;
    if (steps.empty()) {
        return s;
    }
    double sum = 0.0;
    double squares = 0.0;
    s.min = steps.front();
    s.max = steps.front();
    for (float step : steps) {
        sum += step;
        squares += static_cast<double>(step) * step;
        s.min = std::min(s.min, step);
        s.max = std::max(s.max, step);
    }
    s.mean = sum / steps.size();
    s.sd = std::sqrt(std::max(0.0, squares / steps.size() - s.mean * s.mean));
    return s;
}

} // namespace

TEST(CoopOwnMotion, steady_running_under_arrival_jitter_moves_evenly_each_frame) {
    const int ticks = 420;
    const int warmUp = 120;
    auto jitter = jitterSequence(ticks + 8);
    std::multimap<int, int> arrivals; // client tick -> host tick
    for (int h = 1; h <= ticks; ++h) {
        arrivals.emplace(h + kLatency + jitter[h], h);
    }
    auto hostX = [](int h) { return kSpeed * kTick * h; };

    CoopOwnMotion motion;
    int newest = 0;
    float oldPrevious = 0.0f;
    float oldCurrent = 0.0f;
    float oldDrawn = 0.0f;
    float newDrawn = 0.0f;
    int noState = 0;
    int twoStates = 0;
    std::vector<float> oldSteps;
    std::vector<float> newSteps;
    uint64_t starvedWarmingUp = 0;
    for (int c = 1; c <= ticks; ++c) {
        int got = 0;
        auto range = arrivals.equal_range(c);
        for (auto it = range.first; it != range.second; ++it) {
            motion.addState(static_cast<uint32_t>(it->second), glm::vec3(hostX(it->second), 0.0f, 0.0f), 0.0f);
            newest = std::max(newest, it->second);
            ++got;
        }
        // The old drawing: the newest state, from where the last tick left it.
        oldPrevious = oldCurrent;
        oldCurrent = hostX(newest);
        float leadTicks = static_cast<float>(kLatency + kInputLatency) + motion.delayTicks();
        motion.tick(kTick, true, glm::vec2(kSpeed * kTick * leadTicks, 0.0f));
        if (c == warmUp) {
            starvedWarmingUp = motion.starvedTicks();
        }
        if (c > warmUp) {
            noState += got == 0;
            twoStates += got >= 2;
        }
        for (float alpha : {0.5f, 1.0f}) {
            float oldX = oldPrevious + (oldCurrent - oldPrevious) * alpha;
            float newX = motion.at(alpha).position.x;
            if (c > warmUp) {
                oldSteps.push_back(std::fabs(oldX - oldDrawn));
                newSteps.push_back(std::fabs(newX - newDrawn));
            }
            oldDrawn = oldX;
            newDrawn = newX;
        }
    }
    ASSERT_GT(noState, 20) << "the jitter leaves ticks without a state";
    ASSERT_GT(twoStates, 20) << "and ticks with two";

    float expected = kSpeed * kTick * 0.5f; // a frame's worth of the run
    auto before = spreadOf(oldSteps);
    auto after = spreadOf(newSteps);
    // The bound: steps within 10% of each other's mean.
    EXPECT_GT(before.sd / before.mean, 0.1) << "the old drawing steps unevenly (min " << before.min << ", max " << before.max << ")";
    EXPECT_LT(after.sd / after.mean, 0.1) << "min " << after.min << ", max " << after.max;
    EXPECT_NEAR(expected, after.mean, expected * 0.05);
    EXPECT_GT(after.min, expected * 0.8f) << "no frame stands still";
    EXPECT_LT(after.max, expected * 1.2f) << "and none jumps";
    EXPECT_EQ(starvedWarmingUp, motion.starvedTicks()) << "the buffer never runs dry on this link";
    EXPECT_GE(motion.delayTicks(), CoopOwnMotion::kMinDelayTicks);
    EXPECT_LE(motion.delayTicks(), CoopOwnMotion::kMaxDelayTicks);
}

TEST(CoopOwnMotion, a_teleport_shows_at_once) {
    CoopOwnMotion motion;
    int h = 0;
    for (; h < 90; ++h) {
        motion.addState(static_cast<uint32_t>(h + 1), glm::vec3(kSpeed * kTick * h, 0.0f, 0.0f), 0.0f);
        motion.tick(kTick, true, glm::vec2(0.5f, 0.0f));
    }
    ASSERT_GT(glm::length(motion.lead()), 0.1f);
    glm::vec3 there(50.0f, 20.0f, 1.0f);
    motion.addState(static_cast<uint32_t>(h + 1), there, 1.0f);
    motion.tick(kTick, true, glm::vec2(0.5f, 0.0f));
    EXPECT_LT(glm::distance(there, motion.current().position), 0.001f) << "no slide across the area";
    EXPECT_LT(glm::distance(there, motion.at(0.5f).position), 0.001f) << "nor drawn between the two";
    EXPECT_EQ(glm::vec2(0.0f), motion.lead());
    EXPECT_EQ(1u, motion.snaps());

    // And it runs on from there.
    for (int i = 1; i <= 30; ++i) {
        motion.addState(static_cast<uint32_t>(h + 1 + i), there + glm::vec3(kSpeed * kTick * i, 0.0f, 0.0f), 1.0f);
        motion.tick(kTick, true, glm::vec2(0.0f));
    }
    EXPECT_EQ(1u, motion.snaps());
    EXPECT_GT(motion.current().position.x, there.x + 0.5f);
}

TEST(CoopOwnMotion, only_a_jump_past_the_snap_distance_snaps) {
    CoopOwnMotion motion;
    motion.addState(1, glm::vec3(0.0f), 0.0f);
    motion.tick(kTick, false, glm::vec2(0.0f));
    motion.addState(2, glm::vec3(1.5f, 0.0f, 0.0f), 0.0f);
    motion.tick(kTick, false, glm::vec2(0.0f));
    EXPECT_EQ(0u, motion.snaps()) << "a stumble, a quick step: played";
    motion.addState(3, glm::vec3(4.0f, 0.0f, 0.0f), 0.0f);
    motion.tick(kTick, false, glm::vec2(0.0f));
    EXPECT_EQ(1u, motion.snaps()) << "2.5 m in a tick: a teleport";
    EXPECT_FLOAT_EQ(4.0f, motion.current().position.x);
}

TEST(CoopOwnMotion, stopping_does_not_overshoot_or_pull_back) {
    const int releaseTick = 150;
    const int ticks = 260;
    auto jitter = jitterSequence(ticks + 8);
    // The host moves the creature until the stop reaches it.
    const int stopHostTick = releaseTick + kInputLatency;
    auto hostX = [&](int h) { return kSpeed * kTick * std::min(h, stopHostTick); };
    std::multimap<int, int> arrivals;
    for (int h = 1; h <= ticks; ++h) {
        arrivals.emplace(h + kLatency + jitter[h], h);
    }
    const float finalX = hostX(stopHostTick);

    CoopOwnMotion motion;
    float drawnMax = -1.0f;
    float pullBack = 0.0f;
    float overshoot = 0.0f;
    float drawnAtRelease = 0.0f;
    for (int c = 1; c <= ticks; ++c) {
        auto range = arrivals.equal_range(c);
        for (auto it = range.first; it != range.second; ++it) {
            motion.addState(static_cast<uint32_t>(it->second), glm::vec3(hostX(it->second), 0.0f, 0.0f), 0.0f);
        }
        bool steering = c < releaseTick;
        // As the session asks: the round trip and the drawn delay.
        float leadTicks = static_cast<float>(kLatency + kInputLatency) + motion.delayTicks();
        motion.tick(kTick, steering, glm::vec2(kSpeed * kTick * leadTicks, 0.0f));
        for (float alpha : {0.5f, 1.0f}) {
            float x = motion.at(alpha).position.x;
            if (c >= releaseTick) {
                pullBack = std::max(pullBack, drawnMax - x);
                overshoot = std::max(overshoot, x - finalX);
            } else {
                drawnAtRelease = x;
            }
            drawnMax = std::max(drawnMax, x);
        }
    }
    EXPECT_NEAR(finalX, drawnAtRelease, 0.25f) << "the lead had it where the host stops it";
    EXPECT_LT(overshoot, 0.05f);
    EXPECT_LT(pullBack, 0.05f) << "no step back once the keys come up";
    EXPECT_NEAR(finalX, motion.current().position.x, 0.01f) << "it ends where the host has it";
    EXPECT_TRUE(motion.settled());
}

TEST(CoopOwnMotion, a_lead_too_long_settles_back_smoothly_once_the_states_stop) {
    CoopOwnMotion motion;
    uint32_t h = 1;
    for (; h < 60; ++h) {
        motion.addState(h, glm::vec3(kSpeed * kTick * h, 0.0f, 0.0f), 0.0f);
        motion.tick(kTick, true, glm::vec2(0.6f, 0.0f)); // far more than the round trip
    }
    float stopX = kSpeed * kTick * (h - 1);
    float last = motion.current().position.x;
    float biggestStepBack = 0.0f;
    for (int i = 0; i < 60; ++i, ++h) {
        motion.addState(h, glm::vec3(stopX, 0.0f, 0.0f), 0.0f);
        motion.tick(kTick, false, glm::vec2(0.0f));
        biggestStepBack = std::max(biggestStepBack, last - motion.current().position.x);
        last = motion.current().position.x;
    }
    EXPECT_NEAR(stopX, last, 0.01f);
    EXPECT_LT(biggestStepBack, 0.15f) << "eased, not jumped";
    EXPECT_TRUE(motion.settled());
}

TEST(CoopOwnMotion, a_reset_forgets_the_creature) {
    CoopOwnMotion motion;
    motion.addState(5, glm::vec3(1.0f), 0.0f);
    motion.tick(kTick, true, glm::vec2(0.3f, 0.0f));
    motion.reset();
    EXPECT_FALSE(motion.valid());
    EXPECT_EQ(0u, motion.newestTick());
}

// Steering sends

TEST(CoopSteerSend, keys_down_and_up_go_out_in_the_same_frame) {
    SteerSendInput input;
    input.keys = true;
    input.sinceSent = 0.0f;
    EXPECT_EQ(SteerSend::Start, coopSteerSendDue(input));
    input.steering = true;
    input.keys = false;
    EXPECT_EQ(SteerSend::Stop, coopSteerSendDue(input)) << "a stop is never held back";
    input.steering = false;
    EXPECT_EQ(SteerSend::None, coopSteerSendDue(input));
}

TEST(CoopSteerSend, a_direction_change_goes_out_in_the_frame_it_happens) {
    SteerSendInput input;
    input.steering = true;
    input.keys = true;
    input.sentFacing = 0.0f;
    input.facing = 0.0f;
    input.sinceSent = 1.0f / 60.0f;
    EXPECT_EQ(SteerSend::None, coopSteerSendDue(input)) << "the same direction: nothing new";

    // A frame later the keys turn: out this frame, not at the next tick or
    // keepalive (the old send waited up to 50 ms plus a tick).
    input.facing = 1.0f;
    input.sinceSent = 2.0f / 60.0f;
    EXPECT_EQ(SteerSend::Change, coopSteerSendDue(input));
    input.facing = 0.0f;
    input.run = false;
    EXPECT_EQ(SteerSend::Change, coopSteerSendDue(input)) << "walk/run too";
}

TEST(CoopSteerSend, a_held_direction_repeats_as_a_keepalive) {
    SteerSendInput input;
    input.steering = true;
    input.keys = true;
    input.sinceSent = kSteerKeepalive;
    EXPECT_EQ(SteerSend::Keepalive, coopSteerSendDue(input));
    input.sinceSent = 0.05f;
    EXPECT_EQ(SteerSend::None, coopSteerSendDue(input));
}

TEST(CoopSteerSend, turning_every_frame_stays_under_the_host_s_limit) {
    // A mouse-look turn changes the direction every frame: at 60 and 144 fps
    // at most one Steer a frame, and fewer a second than the host takes.
    for (float fps : {60.0f, 144.0f}) {
        SteerSendInput input;
        input.steering = true;
        input.keys = true;
        int sent = 0;
        int frames = static_cast<int>(fps);
        int longestWait = 0;
        int waited = 0;
        for (int frame = 0; frame < frames; ++frame) {
            input.facing += 0.1f;
            input.sinceSent += 1.0f / fps;
            if (coopSteerSendDue(input) != SteerSend::None) {
                ++sent;
                input.sentFacing = input.facing;
                input.sinceSent = 0.0f;
                waited = 0;
            } else {
                longestWait = std::max(longestWait, ++waited);
            }
        }
        EXPECT_LT(sent, reone::net::kMaxSteersPerSecond) << fps << " fps";
        EXPECT_GE(sent, 25) << fps << " fps: changes still go out about every 33 ms";
        if (fps == 60.0f) {
            EXPECT_LE(longestWait, 1) << "every other frame at 60 fps";
        }
    }
}
