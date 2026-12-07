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
#include <cstddef>

#include <glm/geometric.hpp>

namespace reone {

namespace game {

namespace cooppredict {

namespace {

/** A start this far behind the cursor is a steering that went on after a stop; further, the guest's ticks started over. */
constexpr uint32_t kResumeTicks = 300;

} // namespace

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

namespace {

/** The guest's keys differ: what a step under one does is not what it does under the other. */
bool differs(const Input &a, const Input &b) {
    return a.moving != b.moving || a.facing != b.facing || a.run != b.run;
}

} // namespace

SteerOrder::Take SteerOrder::take(uint32_t seq, uint32_t reliableSeq) {
    const bool reliable = reliableSeq != 0 && reliableSeq == seq;
    if (reliable) {
        _reliable = std::max(_reliable, seq); // in, whatever becomes of it
    }
    if (_seen && seq <= _newest) {
        return Take::Stale;
    }
    if (!reliable && reliableSeq > _reliable) {
        return Take::Early;
    }
    _seen = true;
    _newest = seq;
    return Take::Yes;
}

void SteerOrder::reset() {
    *this = SteerOrder();
}

void HostSteerTimeline::advanceClock(uint64_t now) {
    if (!_clockStarted) {
        _clockStarted = true;
        _creditNow = now;
        _now = now;
        return;
    }
    const uint32_t most = _active || _timedOut ? kMaxCreditTicks : kIdleCreditTicks;
    if (now > _creditNow) {
        const uint64_t gone = now - _creditNow;
        _credit = static_cast<uint32_t>(std::min<uint64_t>(most, static_cast<uint64_t>(_credit) + gone));
        _creditNow = now;
    }
    _credit = std::min(_credit, most);
    _now = std::max(_now, now);
}

void HostSteerTimeline::receive(const Input &received, uint64_t now) {
    advanceClock(now);
    Input input = received;
    input.tick = std::min(input.tick, kMaxTick); // the decode refuses more; a tool or a test, the same
    if (_active && _untimed && input.tick == 0) {
        input.tick = _cursor; // no tick (a tool, a test): from the next step
    }
    if (_active || !_pending.empty()) {
        // Steering under way: a tick before an input already received, or
        // behind what the host can take back, is taken as the earliest it
        // can be. (One far ahead is skipped to when its time comes: skip.)
        if (_active) {
            input.tick = std::max(input.tick, _cursor > static_cast<uint32_t>(kMaxRewindTicks) ? _cursor - kMaxRewindTicks : 0u);
        }
        input.tick = std::max(input.tick, _lastTick);
    }
    _lastTick = input.tick;
    _pending.push_back({input, _now});
    trim();
}

void HostSteerTimeline::trim() {
    while (_pending.size() > kMaxPending) {
        // A stop is never lost (the creature would run on): the oldest
        // moving input before the newest goes, its ticks under the one
        // before it.
        auto victim = std::find_if(_pending.begin(), _pending.end() - 1, [](const Pending &pending) { return pending.input.moving; });
        _pending.erase(victim != _pending.end() - 1 ? victim : _pending.begin());
    }
}

void HostSteerTimeline::rewind(Body &body, TickResult &result) {
    // Only steps nothing else has moved it since: a push, a scripted jump
    // or the unstick put it somewhere the rewind would undo.
    if (_ring.empty() || _ring.back().tick + 1 != _cursor || body.pose().position != _ring.back().after.position) {
        return;
    }
    // From the first step taken under other keys than the ones in force at
    // its tick. A late input older than the steps kept still changes the
    // oldest of them; a keepalive that says what was stepped changes none;
    // nor does one older (by seq) than what the step was taken under.
    size_t from = _ring.size();
    for (size_t i = 0; i < _ring.size() && from == _ring.size(); ++i) {
        const Input *inForce = nullptr;
        for (const auto &pending : _pending) {
            if (pending.input.tick > _ring[i].tick) {
                break;
            }
            if (pending.input.seq > _ring[i].input.seq) {
                inForce = &pending.input;
            }
        }
        if (inForce && differs(*inForce, _ring[i].input)) {
            from = i;
        }
    }
    if (from == _ring.size()) {
        return;
    }
    if (!body.rewindable()) {
        result.refused = true; // the host's leader: its steps wrote the party's trail
        return;
    }
    // Never back past a step into or out of a trigger, an encounter, an
    // area of effect or a door outline: stepped again, it would set it off
    // again. Also one that only crosses now: something created since (an
    // area of effect, a mine) or moved onto it.
    for (size_t i = _ring.size(); i-- > from;) {
        if (_ring[i].crossed || body.crosses(_ring[i].before, _ring[i].after)) {
            from = i + 1;
            result.kept = true;
            break;
        }
    }
    if (from == _ring.size()) {
        return;
    }
    body.place(_ring[from].before);
    result.rewound = static_cast<int>(_cursor - _ring[from].tick);
    // Those ticks were paid for: stepped again, they cost nothing more.
    _credit += static_cast<uint32_t>(result.rewound);
    _cursor = _ring[from].tick;
    _ring.erase(_ring.begin() + static_cast<std::ptrdiff_t>(from), _ring.end());
}

void HostSteerTimeline::take(const Input &input) {
    // Never back to an older input than the one in force (its seq: 0 for a tool's).
    if (input.seq == 0 || input.seq >= _current.seq) {
        _current = input;
    }
}

void HostSteerTimeline::skip(TickResult &result) {
    if (_untimed || _pending.empty()) {
        return;
    }
    const uint32_t newest = _pending.back().input.tick;
    if (newest <= _cursor || newest - _cursor <= _credit + kSkipSlackTicks) {
        return; // the saved ticks pay for it: caught up two steps a tick
    }
    // Left as far behind as the saved ticks pay for, then caught up.
    const uint32_t to = newest - _credit - kCatchUpTicks - kStartMarginTicks;
    while (!_pending.empty() && _pending.front().input.tick <= to) {
        take(_pending.front().input);
        _pending.pop_front();
    }
    result.skipped += static_cast<int>(std::min<uint32_t>(to - _cursor, 1u << 30)); // a hostile tick: still a count
    _cursor = to;
    _ring.clear();
}

HostSteerTimeline::TickResult HostSteerTimeline::tick(Body &body, bool allowed, uint64_t now) {
    advanceClock(now);
    TickResult result;
    if (!_active && _timedOut && !_pending.empty() && _pending.front().input.moving &&
        _pending.front().input.tick >= _cursor && _pending.front().input.tick - _cursor <= kMaxCreditTicks) {
        // Going on after the timeout: the ticks since, under the keys held
        // then, as the guest stepped them (the credit pays for them).
        _active = true;
        _resumable = false;
        _timedOut = false;
        _current = _held;
        _ring.clear();
    }
    // Not steering: the next moving input starts it; a stop is acknowledged.
    while (!_active && !_pending.empty()) {
        const Pending front = _pending.front();
        if (!front.input.moving) {
            _timedOut = false;
            _pending.pop_front();
            take(front.input);
            _ackSeq = std::max(_ackSeq, front.input.seq);
            _ackTick = front.input.tick;
            continue;
        }
        // Steering that goes on after the host stopped it (a timeout, a
        // refusal) never steps an input tick twice: a link that stalled
        // delivers ticks the host already stepped.
        const bool resume = _resumable && front.input.tick < _cursor && _cursor - front.input.tick <= kResumeTicks;
        if (!resume) {
            if (front.input.tick != 0 && _now < front.at + 1 + kStartMarginTicks) {
                return result; // the start margin (none for an input with no tick: a tool, a test)
            }
            _cursor = front.input.tick;
            _untimed = front.input.tick == 0;
        }
        _pending.pop_front();
        _active = true;
        _resumable = false;
        _timedOut = false;
        take(front.input);
        _ring.clear();
    }
    if (!_active) {
        return result;
    }
    skip(result);
    uint64_t target = static_cast<uint64_t>(_cursor) + 1; // one step a tick (64-bit: never wraps to nothing)
    if (!_untimed && !_pending.empty() &&
        static_cast<uint64_t>(_pending.back().input.tick) > static_cast<uint64_t>(_cursor) + kCatchUpTicks + kStartMarginTicks) {
        // Behind the guest (a stall here): a second step this tick.
        ++target;
    }
    if (allowed && !_pending.empty() && _pending.front().input.tick < _cursor) {
        // Late: it arrived after its tick was stepped under the previous
        // input. Those steps again, under it.
        rewind(body, result);
    }
    // Each step (or tick held) costs a host tick gone by: a guest whose
    // ticks run fast does not run its creature fast.
    // (An input with no tick, from a tool or a test, steps once a call.)
    // A stop ends it at its own tick, credit or none.
    while (_active && static_cast<uint64_t>(_cursor) < target) {
        // The inputs due by this tick (a late one that could not be rewound applies from now).
        while (!_pending.empty() && _pending.front().input.tick <= _cursor) {
            take(_pending.front().input);
            _pending.pop_front();
        }
        if (!_current.moving) {
            _active = false;
            _ackSeq = std::max(_ackSeq, _current.seq);
            _ackTick = _current.tick;
            _ring.clear();
            result.stopped = true;
            break;
        }
        if (_credit == 0 && !_untimed) {
            break;
        }
        if (allowed) {
            Stepped stepped;
            stepped.tick = _cursor;
            stepped.input = _current;
            stepped.before = body.pose();
            stepped.crossed = body.step(_current);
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
        _ackSeq = std::max(_ackSeq, _current.seq);
        _ackTick = _cursor;
        ++_cursor;
        if (_credit > 0) {
            --_credit;
        }
    }
    return result;
}

void HostSteerTimeline::timeout() {
    const bool steering = _active || !_pending.empty();
    const Input held = _current;
    stop();
    if (steering && held.moving) {
        _timedOut = true;
        _held = held;
    }
}

void HostSteerTimeline::stop() {
    _timedOut = false;
    if (_active || !_pending.empty()) {
        _resumable = true;
    }
    _active = false;
    _pending.clear();
    _ring.clear();
    _current.moving = false;
}

void HostSteerTimeline::reset() {
    stop();
    _resumable = false;
    _cursor = 0;
    _current = Input();
    _ackSeq = 0;
    _ackTick = 0;
    _now = 0;
    _lastTick = 0;
    _clockStarted = false;
    _creditNow = 0;
    _credit = 0;
    _untimed = false;
    _held = Input();
}

bool HostSteerTimeline::hasMovingInput() const {
    if (_active) {
        Input effective = _current;
        for (const auto &pending : _pending) {
            if (pending.input.tick > _cursor) {
                break;
            }
            if (pending.input.seq == 0 || pending.input.seq >= effective.seq) {
                effective = pending.input;
            }
        }
        return effective.moving;
    }
    return std::any_of(_pending.begin(), _pending.end(), [](const Pending &pending) { return pending.input.moving; });
}

// Guest

void StallHold::tick(uint32_t here, bool arrived, uint32_t ackTick, uint32_t elapsed, bool steering) {
    if (arrived) {
        _any = true;
        _since = 0;
        _steered = steering;
    } else if (_any) {
        _since += elapsed;
        _steered = _steered || steering;
    }
    const uint32_t lag = here > ackTick ? here - ackTick : 0;
    if (!_holding) {
        if (_any && _since >= GuestPredictor::kStallTicks && _steered) {
            _holding = true;
            _again = 0;
        } else if (arrived) {
            _lag = lag;
        }
        return;
    }
    if (_since >= GuestPredictor::kStallTicks) {
        _again = 0; // still stalled
        return;
    }
    // The host catches up two steps a tick, then keeps a few ticks further
    // behind than before (HostSteerTimeline::kCatchUpTicks).
    _again += elapsed;
    if (lag <= _lag + HostSteerTimeline::kCatchUpTicks + HostSteerTimeline::kStartMarginTicks + 2 ||
        _again >= GuestPredictor::kStallTicks) {
        _holding = false;
    }
}

void GuestInputs::schedule(Input &input, uint32_t inputTick) {
    uint32_t tick = inputTick + 1;
    if (at(tick).moving) {
        // A step is drawn in progress: it finishes as drawn, and this input
        // takes the step after. Taken back, the part already shown went
        // backwards (a stop, a turn, a run to a walk).
        ++tick;
    }
    tick = std::max(tick, _lastTick);
    input.tick = tick;
    _lastTick = tick;
    while (!_inputs.empty() && _inputs.back().tick == tick) {
        _inputs.pop_back(); // superseded before its tick
    }
    _inputs.push_back(input);
}

Input GuestInputs::at(uint32_t tick) const {
    Input result = _base;
    for (const auto &input : _inputs) {
        if (input.tick > tick) {
            break;
        }
        result = input;
    }
    return result;
}

void GuestInputs::advance(uint32_t tick) {
    while (!_inputs.empty() && _inputs.front().tick <= tick) {
        _base = _inputs.front();
        _inputs.pop_front();
    }
}

Input GuestInputs::latest() const {
    return _inputs.empty() ? _base : _inputs.back();
}

void GuestInputs::reset() {
    _base = Input();
    _inputs.clear();
    _lastTick = 0;
}

void GuestPredictor::setWhy(const char *why) {
    if (_why != why) {
        _why = why;
        ++_whyChanges;
    }
}

void GuestPredictor::addOffset(const glm::vec3 &offset) {
    _offset += offset;
    _offsetPrevious += offset;
    // A tenth of a second, or longer for a large one, so it never goes
    // faster than a run (handing back from the host can be a metre or so).
    _smoothLeft = std::max(kSmoothSeconds, glm::length(_offset) / kMaxCorrectionSpeed);
}

void GuestPredictor::advance(float dt) {
    _tickSeconds = dt;
    _offsetPrevious = _offset;
    // Linearly to nothing over kSmoothSeconds (a rounding error short of a
    // whole tick left counts as none: no sliver of a tick more).
    if (_smoothLeft > dt + 1e-6f) {
        _offset *= (_smoothLeft - dt) / _smoothLeft;
        _smoothLeft -= dt;
    } else {
        _offset = glm::vec3(0.0f);
        _smoothLeft = 0.0f;
    }
}

glm::vec3 GuestPredictor::offset(float alpha) const {
    return _offsetPrevious + (_offset - _offsetPrevious) * alpha;
}

void GuestPredictor::project(Body &body, const Input &next, const Input &latest, bool allowed) {
    const bool step = allowed && next.moving;
    if (_active) {
        _ahead = false;
        _base = _current;
        _next = _current;
        if (step && _blocked) {
            _next.facing = next.facing; // turning on the spot against what blocks it
        } else if (step) {
            body.step(next);
            _next = body.pose();
            body.place(_current);
        }
    } else {
        _base = body.pose();
        _next = _base;
        _ahead = step && !_held;
        if (_ahead) {
            body.step(next);
            _next = body.pose();
            body.place(_base);
        }
    }
    // It faces the way the keys say at once; the step that way follows.
    _facing = drawing() && allowed && latest.moving ? latest.facing : _next.facing;
}

void GuestPredictor::lookAhead(Body &body, const Input &next, const Input &latest, bool allowed, const glm::vec3 &shown) {
    if (_handBack) {
        // Handed back this tick: drawn from the host's states, which go from
        // `shown` now to the newest state over the tick. The offset taken
        // from the newest state holds at the tick's end; at its start it is
        // taken from `shown`, so the creature stays put in between.
        _handBack = false;
        const glm::vec3 difference = _handBackFrom - shown;
        if (glm::length(difference) <= kSnapDistance) {
            _offsetPrevious += difference;
        }
    }
    const bool was = drawing();
    project(body, next, latest, allowed);
    if (!was && drawing()) {
        // Taken over from the host's states: from where they showed it.
        const glm::vec3 difference = shown - _base.position;
        const float distance = glm::length(difference);
        if (distance > 1e-5f && distance <= kSnapDistance) {
            addOffset(difference);
        }
    }
}

void GuestPredictor::retarget(Body &body, const Input &next, const Input &latest, bool allowed, float alpha,
                              const glm::vec3 &shown) {
    const bool was = drawing();
    const glm::vec3 before = was ? _base.position + (_next.position - _base.position) * alpha : shown;
    project(body, next, latest, allowed);
    const glm::vec3 after = drawing() ? _base.position + (_next.position - _base.position) * alpha : shown;
    const glm::vec3 difference = before - after;
    const float distance = glm::length(difference);
    if (distance > 1e-5f && distance <= kSnapDistance) {
        addOffset(difference);
    }
}

Pose GuestPredictor::drawn(float alpha) const {
    Pose pose;
    pose.position = _base.position + (_next.position - _base.position) * alpha + offset(alpha);
    pose.facing = _facing;
    return pose;
}

void GuestPredictor::tick(Body &body, const Input &input, bool allowed, const char *why, const Pose &host) {
    if (!allowed) {
        // The host owns the movement (a scene, a pause): back to where the
        // host has it, smoothed; a jump past kSnapDistance shows at once.
        if (_active) {
            end(body, host, false, why);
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
            _ahead = false;
            _active = true;
            _blocked = false;
            _history.clear();
            ++_stats.starts;
            _current = body.pose();
            if (_haveAck && _ackState == AckState::Steering && input.tick > _ackTick + 1) {
                resume(body, input);
            }
        }
        Entry entry;
        entry.input = input;
        if (_haveSpeeds) {
            entry.nominal = (input.run ? _runSpeed : _walkSpeed) * _tickSeconds;
        }
        if (!_blocked) {
            const Pose before = body.pose();
            body.step(input);
            entry.delta = body.pose().position - before.position;
            entry.moved = glm::length(entry.delta);
        } else {
            // Blocked on the host: it turns there, as the host's step turns it.
            Pose turned = body.pose();
            turned.facing = input.facing;
            body.place(turned);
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

void GuestPredictor::resume(Body &body, const Input &input) {
    // Taking over while the host is still stepping it (it held the creature,
    // then let it go with the keys down): the host's pose is from its tick,
    // a round trip behind this one. The ticks between are stepped from there
    // under this input, as the host steps them, and the difference to where
    // it is shown fades out.
    const Pose shown = body.pose();
    body.place(_ackPose);
    const uint32_t from = std::max(_ackTick + 1, input.tick > kResumeMaxTicks ? input.tick - kResumeMaxTicks : 0u);
    for (uint32_t tick = from; tick < input.tick; ++tick) {
        Entry entry;
        entry.input = input;
        entry.input.tick = tick;
        entry.input.seq = 0; // the host's seq for these is not known: no waiting on them
        if (_haveSpeeds) {
            entry.nominal = (input.run ? _runSpeed : _walkSpeed) * _tickSeconds;
        }
        const Pose before = body.pose();
        body.step(entry.input);
        entry.delta = body.pose().position - before.position;
        entry.moved = glm::length(entry.delta);
        _history.push_back(entry);
    }
    const glm::vec3 difference = shown.position - body.pose().position;
    const float distance = glm::length(difference);
    // A taking over is no teleport: after a stall the host keeps a few ticks
    // further behind (StallHold), and a run's worth of those, with the round
    // trip, passes kSnapDistance. It fades, no faster than kMaxCorrectionSpeed.
    if (distance > 1e-5f && distance <= kResumeSmoothDistance) {
        addOffset(difference);
    }
    _current = body.pose();
}

Reconciled GuestPredictor::reconcile(Body &body, const OwnAck &ack) {
    _ackState = ack.state;
    // The host's speeds, nothing included: a creature that may not move (0)
    // is not predicted moving at the speeds it had before.
    _runSpeed = ack.runSpeed;
    _walkSpeed = ack.walkSpeed;
    _haveSpeeds = true;
    if (ack.state == AckState::Held) {
        _held = true;
        Reconciled out = Reconciled::None;
        if (_active) {
            ++_stats.reconciles;
            // The steps the host refused go back smoothly (a stun, a script
            // that moves it, an action it started): no jump when it hands back.
            end(body, ack.pose, false, "host_held");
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
    if (inForce != 0 && ack.seq < inForce) {
        // This side's own ticks too: a host that drops the steers (another
        // creature, a module change) never steps on, and its states would
        // be passed over for good.
        const uint32_t here = _history.empty() ? 0 : _history.back().input.tick;
        if (_waits == 0) {
            _waitFrom = ack.tick;
            _waitFromHere = here;
        }
        if (ack.tick < _waitFrom + kMaxWaitTicks && here < _waitFromHere + kMaxWaitTicks) {
            ++_waits;
            ++_stats.waited;
            return Reconciled::Waiting;
        }
    }
    _waits = 0;
    ++_stats.reconciles;

    // The inputs the host has stepped are done with; what this side covered
    // in the ticks the host stepped since its last word says whether the
    // host is blocked where this side is not (a door, a creature this side
    // does not know of).
    float covered = 0.0f;
    float nominal = 0.0f;
    glm::vec3 predictedDelta {0.0f};
    int coveredTicks = 0;
    while (!_history.empty() && _history.front().input.tick <= ack.tick) {
        if (_haveAck && _history.front().input.tick > _ackTick) {
            covered += _history.front().moved;
            nominal += _history.front().nominal;
            predictedDelta += _history.front().delta;
            ++coveredTicks;
        }
        _history.pop_front();
    }
    const bool steering = ack.state == AckState::Steering;
    if (_haveAck && coveredTicks > 0) {
        const float hostMoved = glm::length(ack.pose.position - _ackPose.position);
        // A host that walked where this side ran (a change it had not had)
        // is not blocked, nor one that was not stepping it then (it stopped
        // on its timeout, or had not started), nor tight turns / reversals
        // over a multi-tick ack gap whose net displacement cancels out.
        const float expectedChord = glm::length(predictedDelta);
        const float walked = _walkSpeed * _tickSeconds * static_cast<float>(coveredTicks);
        if (!_blocked && _ackSteering && steering && expectedChord > kBlockedMinimum && expectedChord >= 0.5f * covered &&
            hostMoved < kBlockedShare * (walked > 0.0f ? std::min(expectedChord, walked) : expectedChord)) {
            _blocked = true;
            ++_stats.blocked;
        } else if (_blocked && nominal > 0.0f && hostMoved >= kBlockedShare * nominal) {
            _blocked = false;
        }
    }
    _haveAck = true;
    _ackSteering = steering;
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
        _handBack = true;
        _handBackFrom = host.position;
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
    _ahead = false;
    _blocked = false;
    _stopping = false;
    _settle = 0;
    _waits = 0;
    _history.clear();
    _previous = _current = _base = _next = host;
    _facing = host.facing;
    setWhy(why);
}

void GuestPredictor::reset(const char *why) {
    if (_active) {
        ++_stats.ends;
    }
    _active = false;
    _ahead = false;
    _handBack = false;
    _held = false;
    _blocked = false;
    _stopping = false;
    _settle = 0;
    _waits = 0;
    _history.clear();
    _haveAck = false;
    _ackState = AckState::Idle;
    _ackSteering = false;
    _ackTick = 0;
    _offset = _offsetPrevious = glm::vec3(0.0f);
    _smoothLeft = 0.0f;
    setWhy(why);
}

} // namespace cooppredict

} // namespace game

} // namespace reone
