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

#pragma once

#include <cstdint>

namespace reone {

namespace game {

// Guest's own movement (v0.2.14 playtest): when the keys that steer a co-op
// guest's creature on the host go out. Pure: no Game, no network, so the
// tests drive it with a fake clock. How the creature is drawn is the
// client-side prediction's (cooppredict.h), which replaced the drawn-only
// smoothing that was here.

// Steering sends

/** A direction change smaller than this rides on the next keepalive. */
constexpr float kSteerFacingStep = 0.035f; // about 2 degrees
/**
 * Changes go out at once, but no more often than this: under the host's
 * kMaxSteersPerSecond (40), so none is dropped there.
 */
constexpr float kSteerMinInterval = 1.0f / 30.0f;
/** A held direction repeats this often (the host stops after kSteerTimeoutSeconds without one). */
constexpr float kSteerKeepalive = 0.1f;

struct SteerSendInput {
    bool steering {false};   // a moving Steer is out: the host is moving the creature
    bool keys {false};       // movement keys held with a creature to drive
    float facing {0.0f};     // the direction the keys ask for now
    bool run {true};
    float sentFacing {0.0f}; // the direction last sent
    bool sentRun {true};
    float sinceSent {0.0f};  // seconds since the last Steer went out
};

enum class SteerSend {
    None,
    Start,    // keys down: reliable
    Stop,     // keys up: reliable
    Change,   // a new direction or gait
    Keepalive // the same again
};

/** What to send this frame (at most one Steer a frame). */
SteerSend coopSteerSendDue(const SteerSendInput &input);

} // namespace game

} // namespace reone
