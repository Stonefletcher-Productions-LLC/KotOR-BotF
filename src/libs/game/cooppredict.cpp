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

#include "reone/game/cooppredict.h"

#include <algorithm>

#include <glm/geometric.hpp>

namespace reone {

namespace game {

namespace cooppredict {

const char *ackStateName(AckState state) {
    switch (state) {
    case AckState::Idle:
        return "idle";
    case AckState::Steering:
        return "steering";
    case AckState::Held:
        return "held";
    }
    return "unknown";
}

// Host

void HostSteerTimeline::receive(const Input &input) {
    _pending.push_back(input);
    while (_pending.size() > kMaxPending) {
        _pending.pop_front();
    }
}

bool HostSteerTimeline::rewindable(uint32_t tick, const Body &body) const {
    if (_ring.empty() || tick < _ring.front().tick || tick >= _cursor || _ring.back().tick + 1 != _cursor) {
        return false;
    }
    // Only steps nothing else has moved it since: a push, a scripted jump
    // or the unstick put it somewhere the rewind would undo.
    return body.pose().position == _ring.back().after.position;
}

HostSteerTimeline::TickResult HostSteerTimeline::tick(Body &body, bool allowed) {
    TickResult result;
    // Not steering: the next moving input starts it from its own tick; a
    // stop is acknowledged.
    while (!_active && !_pending.empty()) {
        const Input input = _pending.front();
        _pending.pop_front();
        if (input.moving) {
            _active = true;
            _cursor = input.tick;
            _current = input;
            _ring.clear();
        } else {
            _current = input;
            _ackSeq = input.seq;
            _ackTick = input.tick;
        }
    }
    if (!_active) {
        return result;
    }
    uint32_t target = _cursor + 1; // one step a tick
    if (!_pending.empty() && _pending.back().tick > _cursor + kCatchUpTicks) {
        // Behind the guest (a stall here): a second step this tick.
        ++target;
    }
    if (!_pending.empty() && _pending.front().tick < _cursor && allowed && rewindable(_pending.front().tick, body)) {
        // It arrived after its tick was stepped under the previous input:
        // those steps again, under it.
        const uint32_t late = _pending.front().tick;
        auto it = std::find_if(_ring.begin(), _ring.end(), [late](const Stepped &s) { return s.tick == late; });
        if (it != _ring.end()) {
            body.place(it->before);
            result.rewound = static_cast<int>(_cursor - late);
            _ring.erase(it, _ring.end());
            _cursor = late;
        }
    }
    while (_active && _cursor < target) {
        // The inputs due by this tick (a late one that could not be rewound applies from now).
        while (!_pending.empty() && _pending.front().tick <= _cursor) {
            _current = _pending.front();
            _pending.pop_front();
        }
        if (!_current.moving) {
            _active = false;
            _ackSeq = _current.seq;
            _ackTick = _current.tick;
            _ring.clear();
            result.stopped = true;
            break;
        }
        if (allowed) {
            Stepped stepped;
            stepped.tick = _cursor;
            stepped.before = body.pose();
            body.step(_current);
            stepped.after = body.pose();
            _ring.push_back(stepped);
            while (_ring.size() > static_cast<size_t>(kMaxRewindTicks)) {
                _ring.pop_front();
            }
            ++result.steps;
        } else {
            _ring.clear();
            result.held = true;
        }
        _ackSeq = _current.seq;
        _ackTick = _cursor;
        ++_cursor;
    }
    return result;
}

void HostSteerTimeline::stop() {
    _active = false;
    _pending.clear();
    _ring.clear();
    _current.moving = false;
}

void HostSteerTimeline::reset() {
    stop();
    _cursor = 0;
    _current = Input();
    _ackSeq = 0;
    _ackTick = 0;
}

// Guest

void GuestPredictor::setWhy(const char *why) {
    if (_why != why) {
        _why = why;
        ++_whyChanges;
    }
}

void GuestPredictor::addOffset(const glm::vec3 &offset) {
    _offset += offset;
    _offsetPrevious += offset;
    _smoothLeft = kSmoothSeconds;
}

void GuestPredictor::advance(float dt) {
    _tickSeconds = dt;
    _offsetPrevious = _offset;
    if (_smoothLeft > 0.0f) {
        const float k = _smoothLeft > dt ? (_smoothLeft - dt) / _smoothLeft : 0.0f;
        _offset *= k;
        _smoothLeft = std::max(0.0f, _smoothLeft - dt);
    }
    if (_smoothLeft <= 0.0f) {
        _offset = glm::vec3(0.0f);
    }
}

glm::vec3 GuestPredictor::offset(float alpha) const {
    return _offsetPrevious + (_offset - _offsetPrevious) * alpha;
}

void GuestPredictor::tick(Body &body, const Input &input, bool allowed, const char *why, const Pose &host) {
    if (!allowed) {
        if (_active) {
            end(body, host, true, why);
        } else {
            setWhy(why);
            _previous = _current = body.pose();
        }
        _held = false;
        return;
    }
    if (input.moving) {
        _stopping = false;
        _settle = 0;
        if (!_active) {
            if (_held) {
                // The host holds it: shown where the host has it until the
                // host steps it again or the keys go.
                setWhy("host_held");
                _previous = _current = body.pose();
                return;
            }
            _active = true;
            _blocked = false;
            _history.clear();
            ++_stats.starts;
            _current = body.pose();
        }
        Entry entry;
        entry.input = input;
        if (_haveSpeeds) {
            entry.nominal = (input.run ? _runSpeed : _walkSpeed) * _tickSeconds;
        }
        if (!_blocked) {
            const Pose before = body.pose();
            body.step(input);
            entry.moved = glm::length(body.pose().position - before.position);
        }
        _history.push_back(entry);
        while (_history.size() > kMaxHistory) {
            _history.pop_front();
        }
        setWhy(_blocked ? "host_blocked" : "on");
    } else {
        _held = false;
        if (!_active) {
            setWhy("idle");
            _previous = _current = body.pose();
            return;
        }
        if (!_stopping) {
            _stopping = true;
            _stopTick = input.tick;
            _stopSeq = input.seq;
            _settle = 0;
        }
        if (++_settle > kSettleTicks) {
            // The host never confirmed the stop (its steering timed out first).
            end(body, host, false, "idle");
            return;
        }
        setWhy("settling");
    }
    _previous = _current;
    _current = body.pose();
}

Reconciled GuestPredictor::reconcile(Body &body, const OwnAck &ack) {
    if (ack.runSpeed > 0.0f) {
        _runSpeed = ack.runSpeed;
        _walkSpeed = ack.walkSpeed;
        _haveSpeeds = true;
    }
    if (ack.state == AckState::Held) {
        _held = true;
        Reconciled out = Reconciled::None;
        if (_active) {
            ++_stats.reconciles;
            end(body, ack.pose, true, "host_held");
            out = Reconciled::Snapped;
        } else {
            setWhy("host_held");
        }
        _haveAck = true;
        _ackTick = ack.tick;
        _ackPose = ack.pose;
        return out;
    }
    if (ack.state == AckState::Steering) {
        _held = false;
    }
    if (!_active) {
        _haveAck = true;
        _ackTick = ack.tick;
        _ackPose = ack.pose;
        return Reconciled::None;
    }
    // The input in force here at the tick the host has stepped. A host that
    // stepped it under an older one (this side's input arrived just after its
    // tick) takes that step back when it does arrive (HostSteerTimeline): its
    // state in between is passed over rather than shown.
    uint32_t inForce = 0;
    if (_stopping && ack.tick >= _stopTick) {
        inForce = _stopSeq;
    } else {
        for (auto it = _history.rbegin(); it != _history.rend(); ++it) {
            if (it->input.tick <= ack.tick) {
                inForce = it->input.seq;
                break;
            }
        }
    }
    if (inForce != 0 && ack.seq < inForce && _waits < kMaxWaits) {
        ++_waits;
        ++_stats.waited;
        return Reconciled::Waiting;
    }
    _waits = 0;
    ++_stats.reconciles;

    // The inputs the host has stepped are done with; what this side covered
    // in the ticks the host stepped since its last word says whether the
    // host is blocked where this side is not (a door, a creature this side
    // does not know of).
    float covered = 0.0f;
    float nominal = 0.0f;
    int coveredTicks = 0;
    while (!_history.empty() && _history.front().input.tick <= ack.tick) {
        if (_haveAck && _history.front().input.tick > _ackTick) {
            covered += _history.front().moved;
            nominal += _history.front().nominal;
            ++coveredTicks;
        }
        _history.pop_front();
    }
    if (_haveAck && coveredTicks > 0) {
        const float hostMoved = glm::length(ack.pose.position - _ackPose.position);
        if (!_blocked && covered > kBlockedMinimum && hostMoved < kBlockedShare * covered) {
            _blocked = true;
            ++_stats.blocked;
        } else if (_blocked && nominal > 0.0f && hostMoved >= kBlockedShare * nominal) {
            _blocked = false;
        }
    }
    _haveAck = true;
    _ackTick = ack.tick;
    _ackPose = ack.pose;

    // From the host's pose, the inputs it has not stepped yet.
    const Pose shown = body.pose();
    body.place(ack.pose);
    if (!_blocked) {
        for (const auto &entry : _history) {
            body.step(entry.input);
            ++_stats.replayed;
        }
    }
    const Pose replayed = body.pose();
    const glm::vec3 difference = shown.position - replayed.position;
    const float error = glm::length(difference);
    _lastError = error;
    Reconciled out;
    if (error <= kKeepDistance) {
        body.place(shown);
        ++_stats.kept;
        out = Reconciled::Kept;
    } else if (error > kSnapDistance) {
        ++_stats.snaps;
        _offset = _offsetPrevious = glm::vec3(0.0f);
        _smoothLeft = 0.0f;
        _previous = replayed;
        out = Reconciled::Snapped;
    } else {
        ++_stats.corrections;
        _stats.correctionSum += error;
        _stats.correctionMax = std::max(_stats.correctionMax, error);
        addOffset(difference);
        _previous.position -= difference;
        out = Reconciled::Corrected;
    }
    _current = body.pose();
    if (_stopping) {
        if (ack.state == AckState::Idle && ack.tick >= _stopTick && ack.seq >= _stopSeq) {
            // The host took the stop: its replication shows it from here on.
            end(body, ack.pose, false, "idle");
        }
    } else {
        setWhy(_blocked ? "host_blocked" : "on");
    }
    return out;
}

void GuestPredictor::end(Body &body, const Pose &host, bool snap, const char *why) {
    const Pose shown = body.pose();
    body.place(host);
    const glm::vec3 difference = shown.position - host.position;
    const float distance = glm::length(difference);
    if (!snap && distance <= kSnapDistance) {
        if (distance > 0.0f) {
            addOffset(difference);
        }
    } else {
        _offset = _offsetPrevious = glm::vec3(0.0f);
        _smoothLeft = 0.0f;
        if (distance > kKeepDistance) {
            ++_stats.snaps;
        }
    }
    if (_active) {
        ++_stats.ends;
    }
    _active = false;
    _blocked = false;
    _stopping = false;
    _settle = 0;
    _waits = 0;
    _history.clear();
    _previous = _current = host;
    setWhy(why);
}

void GuestPredictor::reset(const char *why) {
    if (_active) {
        ++_stats.ends;
    }
    _active = false;
    _held = false;
    _blocked = false;
    _stopping = false;
    _settle = 0;
    _waits = 0;
    _history.clear();
    _haveAck = false;
    _ackTick = 0;
    _offset = _offsetPrevious = glm::vec3(0.0f);
    _smoothLeft = 0.0f;
    setWhy(why);
}

} // namespace cooppredict

} // namespace game

} // namespace reone
