/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/coopplayback.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace reone {

namespace game {

namespace coopplayback {

namespace {

/** The most arrivals kept, whatever the window: a burst after a long stall is hundreds. */
constexpr size_t kMaxArrivals = 256;

/** How far past the newest state the playhead is after \p starved ticks with nothing newer. */
double overrunAfter(double starved) {
    const double span = static_cast<double>(kExtrapolateTicks);
    if (starved >= span) {
        return static_cast<double>(kMaxOverrunTicks);
    }
    return starved - starved * starved / (2.0 * span);
}

} // namespace

void Clock::reset() {
    *this = Clock();
}

void Clock::arrival(uint32_t tick, double now) {
    if (_arrived && now - _lastArrival >= kStallArrivalTicks) {
        // A silence and the batch that ends it are a stall, not jitter, and
        // the host's time is read afresh from what comes now: its ticks may
        // have stood still meanwhile (a movie, a load).
        _arrivals.clear();
        _backlogUntil = now + kBurstSettleTicks;
        ++_stalls;
    }
    _arrived = true;
    _lastArrival = now;
    _lastArrivalTick = tick;
    Arrival arrival;
    arrival.at = now;
    arrival.tick = static_cast<double>(tick);
    arrival.backlog = now < _backlogUntil;
    _arrivals.push_back(arrival);
    while (_arrivals.size() > kMaxArrivals) {
        _arrivals.pop_front();
    }
    refresh(now);
}

void Clock::refresh(double now) {
    while (!_arrivals.empty() && now - _arrivals.front().at > kLatenessWindowTicks) {
        _arrivals.pop_front();
    }
    if (_arrivals.empty()) {
        // Nothing lately: the host's time runs on from the last reading.
        _lateness = 0.0f;
        _delay = kMinDelayTicks;
        return;
    }
    // The pace of the host's ticks: its own, unless both halves of what is
    // held say slower (a host that cannot keep up; a hitch slows one half).
    double pace = 1.0;
    const Arrival &first = _arrivals.front();
    const Arrival &last = _arrivals.back();
    const double span = last.at - first.at;
    if (span >= kHostRateSpanTicks) {
        const double middle = first.at + span * 0.5;
        auto mid = std::find_if(_arrivals.begin(), _arrivals.end(), [middle](const Arrival &arrival) { return arrival.at >= middle; });
        if (mid != _arrivals.end() && mid->at > first.at && last.at > mid->at) {
            const double older = (mid->tick - first.tick) / (mid->at - first.at);
            const double newer = (last.tick - mid->tick) / (last.at - mid->at);
            const double seen = std::max(older, newer);
            if (seen < kSlowHostRate) {
                pace = std::max(seen, kMinHostRate);
            }
        }
    }
    _hostRate = pace;

    // On time: the quickest of the last second, or of all that is left of a thin stream.
    bool recent = false;
    double base = 0.0;
    for (auto it = _arrivals.rbegin(); it != _arrivals.rend(); ++it) {
        if (recent && now - it->at > kBaseWindowTicks) {
            break;
        }
        const double offset = it->at - it->tick / pace;
        base = recent ? std::min(base, offset) : offset;
        recent = true;
    }
    _base = base;
    _haveBase = true;

    std::vector<float> late;
    late.reserve(_arrivals.size());
    for (const auto &arrival : _arrivals) {
        if (!arrival.backlog) {
            // In host ticks, as the delay is.
            late.push_back(static_cast<float>(std::max(0.0, (arrival.at - arrival.tick / pace - base) * pace)));
        }
    }
    if (late.empty()) {
        _lateness = 0.0f;
    } else {
        size_t index = static_cast<size_t>(std::ceil(kLatenessPercentile * static_cast<float>(late.size())));
        index = std::min(late.size() - 1, index > 0 ? index - 1 : 0);
        std::nth_element(late.begin(), late.begin() + static_cast<std::ptrdiff_t>(index), late.end());
        _lateness = late[index];
    }
    _delay = std::clamp(_lateness + kDelayMarginTicks, kMinDelayTicks, kMaxDelayTicks);
}

void Clock::snapTo(double tick) {
    _playhead = tick;
    _previous = tick;
    _started = true;
    _starved = 0.0;
    _rate = 1.0f;
}

void Clock::restart(uint32_t tick, double now, uint32_t shown) {
    // When that state came, if it was the last to come: it is on time.
    const double at = _arrived && _lastArrivalTick == tick ? _lastArrival : now;
    _arrivals.clear();
    _arrived = false;
    _backlogUntil = 0.0;
    _haveBase = false;
    _hostRate = 1.0;
    _starved = 0.0;
    arrival(tick, at);
    snapTo(std::max(static_cast<double>(shown), static_cast<double>(tick) - static_cast<double>(kMinDelayTicks)));
}

bool Clock::advance(double now, double dt, uint32_t newest, bool runOn) {
    refresh(now);
    const double held = static_cast<double>(newest);
    if (!_started) {
        snapTo(held);
        return true;
    }
    _previous = _playhead;
    if (!(dt > 0.0)) {
        return false;
    }
    // Where the playhead belongs: the delay behind the host's time, and
    // never ahead of what is held. With no arrival timed yet (states put
    // in by hand) the host is taken to be a tick past its newest state.
    const double step = dt * _hostRate; // the host's ticks in this time
    const double target = std::min(hostTime(now, held + step) - static_cast<double>(_delay), held);
    const double error = target - (_playhead + step);
    if (error > static_cast<double>(kSnapTicks)) {
        // Too far behind to catch up unseen (the end of a stall): jump.
        _playhead = target;
        _previous = target;
        _starved = 0.0;
        _rate = 1.0f;
        ++_snaps;
        return true;
    }
    _rate = 1.0f + std::clamp(kRateGain * static_cast<float>(error), -kMaxRateAdjust, kMaxRateAdjust);
    const double desired = _playhead + static_cast<double>(_rate) * step;
    if (desired <= held) {
        _playhead = desired;
        _starved = 0.0;
    } else {
        // Nothing newer to show: on past the newest state, slowing to a
        // stop, and never back.
        _starved += dt;
        _starvedTotal += dt;
        const double reach = runOn ? held + overrunAfter(_starved) : held;
        _playhead = std::max(_playhead, std::min(desired, reach));
    }
    return false;
}

float lerpFacing(float from, float to, float alpha) {
    constexpr float kPi = 3.14159265358979f;
    float delta = std::fmod(to - from, 2.0f * kPi);
    if (delta > kPi) {
        delta -= 2.0f * kPi;
    } else if (delta < -kPi) {
        delta += 2.0f * kPi;
    }
    return from + delta * alpha;
}

glm::vec3 Track::carriedOn(double playhead, float &overrun) const {
    overrun = static_cast<float>(std::clamp(playhead - static_cast<double>(_sampleTick), 0.0, static_cast<double>(kMaxOverrunTicks)));
    return _sample.position + _velocity * overrun;
}

void Track::advance(double playhead, uint32_t appliedTick, const Pose &applied, uint32_t nextTick, const Pose *next, float dt,
                    bool clockSnapped) {
    _jumped = false;
    if (!_valid || appliedTick < _sampleTick) {
        // First seen (or the host's ticks started over): where it is.
        *this = Track();
        _valid = true;
        _sampleTick = appliedTick;
        _sample = applied;
        _shown = applied;
        _previous = applied;
        _jumped = true;
        return;
    }
    _previous = _shown;
    // Where what was known a tick ago puts it now, before the news is taken in.
    float overrun = 0.0f;
    const glm::vec3 guessed = carriedOn(playhead, overrun);
    const bool wasExtrapolated = _extrapolated;

    bool jump = false;
    if (appliedTick != _sampleTick) {
        const float ticks = static_cast<float>(appliedTick - _sampleTick);
        const glm::vec3 moved = applied.position - _sample.position;
        if (glm::length(moved) > kTeleportMetresPerTick * ticks) {
            jump = true; // JumpToLocation, a scripted placement: not a walk
            _velocity = glm::vec3(0.0f);
        } else {
            _velocity = moved / ticks;
        }
        _sampleTick = appliedTick;
        _sample = applied;
    } else if (applied.position != _sample.position || applied.facing != _sample.facing) {
        // Moved with no newer state applied (handed over from this player's own control).
        jump = glm::length(applied.position - _sample.position) > kTeleportMetresPerTick;
        _velocity = glm::vec3(0.0f);
        _sample = applied;
    }

    Pose target;
    if (next && nextTick > _sampleTick) {
        const float span = static_cast<float>(nextTick - _sampleTick);
        const glm::vec3 ahead = next->position - _sample.position;
        if (glm::length(ahead) > kTeleportMetresPerTick * span) {
            // About to jump: it stands where it is until that state is applied.
            target = _sample;
            _hostStep = 0.0f;
        } else {
            const float share = static_cast<float>(std::clamp((playhead - static_cast<double>(_sampleTick)) / static_cast<double>(span), 0.0, 1.0));
            if (share >= 1.0f) {
                target = *next; // exactly, so one come to rest stands where its object does
            } else {
                target.position = _sample.position + ahead * share;
                target.facing = lerpFacing(_sample.facing, next->facing, share);
            }
            _hostStep = glm::length(glm::vec2(ahead)) / span;
        }
        _extrapolated = false;
        _overrun = 0.0f;
    } else {
        // No newer state: on at the speed that brought it here, for as far as the clock runs on.
        target.position = carriedOn(playhead, _overrun);
        target.facing = _sample.facing;
        _hostStep = glm::length(glm::vec2(_velocity));
        _extrapolated = true;
    }

    if (!jump) {
        if (clockSnapped) {
            _offset = _previous.position - target.position;
        } else if (wasExtrapolated) {
            _offset += guessed - target.position;
        }
        if (glm::length(_offset) > kCorrectionSnapDistance) {
            jump = true;
        }
    }
    if (jump) {
        _offset = glm::vec3(0.0f);
        _shown = target;
        _previous = target;
        _jumped = true;
        return;
    }
    if (_offset != glm::vec3(0.0f)) {
        _offset *= std::exp(-std::max(0.0f, dt) / kCorrectionTicks);
        if (glm::dot(_offset, _offset) < 1.0e-8f) {
            _offset = glm::vec3(0.0f);
        }
    }
    _shown.position = target.position + _offset;
    _shown.facing = target.facing;
}

Pose Track::at(float alpha) const {
    if (alpha >= 1.0f) {
        return _shown;
    }
    Pose pose;
    pose.position = _previous.position + (_shown.position - _previous.position) * alpha;
    pose.facing = lerpFacing(_previous.facing, _shown.facing, alpha);
    return pose;
}

} // namespace coopplayback

} // namespace game

} // namespace reone
