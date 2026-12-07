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

#include "reone/game/coopownmotion.h"

#include <cmath>

#include <glm/gtc/constants.hpp>

namespace reone {

namespace game {

namespace {

float angleBetween(float a, float b) {
    float d = std::fmod(std::fabs(a - b), 2.0f * glm::pi<float>());
    return d > glm::pi<float>() ? 2.0f * glm::pi<float>() - d : d;
}

} // namespace

SteerSend coopSteerSendDue(const SteerSendInput &input) {
    if (!input.keys) {
        return input.steering ? SteerSend::Stop : SteerSend::None;
    }
    if (!input.steering) {
        return SteerSend::Start;
    }
    // (A millisecond short counts: two 60 Hz frames are the interval.)
    if (input.sinceSent < kSteerMinInterval - 0.001f) {
        return SteerSend::None;
    }
    if (input.run != input.sentRun || angleBetween(input.facing, input.sentFacing) > kSteerFacingStep) {
        return SteerSend::Change;
    }
    return input.sinceSent >= kSteerKeepalive ? SteerSend::Keepalive : SteerSend::None;
}

} // namespace game

} // namespace reone
