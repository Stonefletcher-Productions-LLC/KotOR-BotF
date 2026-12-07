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

#include <gtest/gtest.h>

#include "reone/game/coopownmotion.h"
#include "reone/net/protocol.h"

using namespace reone::game;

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
