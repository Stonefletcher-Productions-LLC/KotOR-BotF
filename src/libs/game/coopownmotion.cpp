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

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

namespace reone {

namespace game {

namespace {

float angleBetween(float a, float b) {
    float d = std::fmod(std::fabs(a - b), 2.0f * glm::pi<float>());
    return d > glm::pi<float>() ? 2.0f * glm::pi<float>() - d : d;
}

float lerpFacing(float from, float to, float t) {
    float d = std::remainder(to - from, 2.0f * glm::pi<float>());
    return from + d * t;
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

void CoopOwnMotion::reset() {
    *this = CoopOwnMotion();
}

void CoopOwnMotion::addState(uint32_t hostTick, const glm::vec3 &position, float facing) {
    if (!_states.empty() && hostTick <= _states.back().tick) {
        return; // a late resend: a newer state is here already
    }
    if (_valid && !_states.empty() && glm::distance(position, _states.back().position) > kSnapDistance) {
        // A teleport or a jump across the area: shown at once, not slid to.
        _states.clear();
        _snapPending = true;
        ++_snaps;
    }
    _states.push_back(State {hostTick, position, facing});
    while (_states.size() > 64) {
        _states.pop_front();
    }
    ++_statesPending;
}

CoopOwnMotion::Pose CoopOwnMotion::sample(double renderTick) const {
    Pose pose;
    if (_states.empty()) {
        return pose;
    }
    if (renderTick <= static_cast<double>(_states.front().tick)) {
        pose.position = _states.front().position;
        pose.facing = _states.front().facing;
        return pose;
    }
    for (size_t i = 1; i < _states.size(); ++i) {
        const auto &a = _states[i - 1];
        const auto &b = _states[i];
        if (renderTick <= static_cast<double>(b.tick)) {
            float t = static_cast<float>((renderTick - static_cast<double>(a.tick)) / static_cast<double>(b.tick - a.tick));
            pose.position = a.position + (b.position - a.position) * t;
            pose.facing = lerpFacing(a.facing, b.facing, t);
            return pose;
        }
    }
    pose.position = _states.back().position;
    pose.facing = _states.back().facing;
    return pose;
}

void CoopOwnMotion::tick(float tickSeconds, bool steering, const glm::vec2 &leadTarget) {
    ++_localTick;
    _statesThisTick = _statesPending;
    _statesPending = 0;
    _pullBack = 0.0f;
    _previous = _current;
    if (_states.empty()) {
        return;
    }
    uint32_t newest = _states.back().tick;

    // The spread of arrivals: newest host tick against this client's ticks.
    // Its earliest line (the highest offset) is when a state can be had; the
    // render clock runs the spread behind it (one to two ticks), so a state
    // arriving late is still in time.
    int64_t offset = static_cast<int64_t>(newest) - static_cast<int64_t>(_localTick);
    if (!_offsets.empty()) {
        auto range = std::minmax_element(_offsets.begin(), _offsets.end());
        if (offset < *range.first - static_cast<int64_t>(kClockSnapTicks) || offset > *range.second + static_cast<int64_t>(kClockSnapTicks)) {
            _offsets.clear(); // the host held its ticks (a load, a pause): measure again
        }
    }
    _offsets.push_back(offset);
    while (_offsets.size() > static_cast<size_t>(kArrivalWindow)) {
        _offsets.pop_front();
    }
    auto [lo, hi] = std::minmax_element(_offsets.begin(), _offsets.end());
    _delay = std::clamp(static_cast<float>(*hi - *lo), kMinDelayTicks, kMaxDelayTicks);
    double target = static_cast<double>(static_cast<int64_t>(_localTick) + *hi) - static_cast<double>(_delay);

    bool snapped = false;
    if (!_valid || _snapPending) {
        // From the newest state: nothing shown goes backwards. The clock
        // eases back to its delay from there.
        _renderTick = static_cast<double>(newest);
        _valid = true;
        _snapPending = false;
        snapped = true;
    } else {
        // Against where a plain tick's advance would put it.
        double error = target - (_renderTick + 1.0);
        double rate = 1.0 + std::clamp(error * 0.1, -static_cast<double>(kClockTrim), static_cast<double>(kClockTrim));
        _renderTick += rate;
        if (std::fabs(target - _renderTick) > kClockSnapTicks) {
            _renderTick = target;
        }
    }
    if (_renderTick > static_cast<double>(newest)) {
        _renderTick = static_cast<double>(newest); // nothing newer to show: hold
        ++_starved;
    }
    while (_states.size() > 2 && static_cast<double>(_states[1].tick) <= _renderTick) {
        _states.pop_front();
    }

    Pose base = sample(_renderTick);
    glm::vec3 previousBase = _base;
    _base = base.position;
    glm::vec2 baseStep(_base.x - previousBase.x, _base.y - previousBase.y);
    glm::vec2 previousLead = _lead;
    if (snapped) {
        _lead = glm::vec2(0.0f);
        _stillTicks = 0;
    } else if (steering) {
        float k = std::min(1.0f, tickSeconds / kLeadEase);
        _lead += (leadTarget - _lead) * k;
        _stillTicks = 0;
    } else if (_lead != glm::vec2(0.0f)) {
        // Keys up: the host's states still carry the creature on for the
        // round trip and the buffer, as far as the lead ran ahead. The drawn
        // point holds while they catch up with it; what is left once they
        // stop (a wall, a lead too long) settles.
        float length = glm::length(_lead);
        glm::vec2 direction = _lead / length;
        float along = glm::dot(baseStep, direction);
        if (along > 0.0f) {
            length = std::max(0.0f, length - along);
        }
        _stillTicks = glm::length(baseStep) < 1e-4f ? _stillTicks + 1 : 0;
        if (_stillTicks >= 2) {
            length *= std::max(0.0f, 1.0f - tickSeconds / kLeadSettle);
        }
        _lead = length < 0.005f ? glm::vec2(0.0f) : direction * length;
        glm::vec2 drawnStep = baseStep + (_lead - previousLead);
        _pullBack = std::max(0.0f, -glm::dot(drawnStep, direction));
    }
    float length = glm::length(_lead);
    if (length > kMaxLead) {
        _lead *= kMaxLead / length;
    }
    _current.position = _base + glm::vec3(_lead, 0.0f);
    _current.facing = base.facing;
    if (snapped) {
        _previous = _current;
    }
}

CoopOwnMotion::Pose CoopOwnMotion::at(float alpha) const {
    Pose pose;
    float t = std::clamp(alpha, 0.0f, 1.0f);
    pose.position = _previous.position + (_current.position - _previous.position) * t;
    pose.facing = lerpFacing(_previous.facing, _current.facing, t);
    return pose;
}

bool CoopOwnMotion::settled() const {
    if (!_valid || _states.empty()) {
        return true;
    }
    return _lead == glm::vec2(0.0f) && glm::distance(_current.position, _states.back().position) < 0.01f;
}

} // namespace game

} // namespace reone
