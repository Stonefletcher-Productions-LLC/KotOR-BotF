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

// Client-side prediction of a guest's own creature (protocol 28): the host's
// input-tick timeline and the guest's predictor, run against a fake world on
// a fake clock, with a link of chosen latency and jitter between them.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <random>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include "reone/game/coopownmotion.h"
#include "reone/game/cooppredict.h"
#include "reone/game/shaperules.h"

using namespace reone::game;
using namespace reone::game::cooppredict;

namespace {

constexpr int kTickRate = 30;
constexpr float kDt = 1.0f / static_cast<float>(kTickRate);
constexpr float kRunSpeed = 6.0f; // 0.2 m a tick
constexpr float kWalkSpeed = 2.0f;
constexpr int64_t kTickMicros = 1000000 / kTickRate;
constexpr float kEast = -glm::half_pi<float>(); // direction (-sin, cos) = (1, 0)
constexpr float kNorth = 0.0f;                  // (0, 1)

/**
 * A creature on an open plane; the host's may have a wall at x = wallX the
 * guest's does not, and a trigger beyond x = triggerX whose OnEnter counts
 * each step into it (as Area::checkTriggersIntersection runs it).
 */
class FakeBody : public Body {
public:
    Pose p;
    float wallX {std::numeric_limits<float>::infinity()};
    float triggerX {std::numeric_limits<float>::infinity()};
    int enters {0};

    Pose pose() const override { return p; }
    void place(const Pose &pose) override { p = pose; }
    bool step(const Input &input) override {
        const float speed = input.run ? kRunSpeed : kWalkSpeed;
        glm::vec3 next = p.position + glm::vec3(-std::sin(input.facing), std::cos(input.facing), 0.0f) * (speed * kDt);
        if (next.x > wallX) {
            next.x = wallX;
        }
        const bool wasIn = p.position.x >= triggerX;
        const bool isIn = next.x >= triggerX;
        if (isIn && !wasIn) {
            ++enters;
        }
        p.position = next;
        p.facing = input.facing;
        return wasIn != isIn;
    }
    bool crosses(const Pose &from, const Pose &to) const override {
        return (from.position.x >= triggerX) != (to.position.x >= triggerX);
    }
    bool rewindable() const override { return !leads; }

    bool leads {false}; // the host's party leader
};

struct Keys {
    bool moving {false};
    float facing {0.0f};
    bool run {true};
};

/**
 * A host and a guest ticking at the same rate on a microsecond clock, the
 * guest's ticks a little after the host's and its frames in between, with
 * the session's steering rules on both ends: the guest's frame (clientSteer:
 * coopSteerSendDue, GuestInputs, a retarget on each send; then its ticks;
 * then present), its tick (clientPredictTick, the reconcile of the newest
 * host state, lookAhead), and the host's tick (hostHandleSteer's stale drop,
 * hostApplySteering's timeout and held state, a snapshot every tick).
 */
class Sim {
public:
    int64_t oneWayMicros {0};
    int64_t jitterMicros {0};
    int64_t frameMicros {6944}; // 144 fps
    /** Nothing gets through in either direction from stallFrom until stallUntil; then all of it, in order. */
    int64_t stallFrom {-1};
    int64_t stallUntil {-1};
    /** Frame hitches: no host (guest) frame from hitchFrom until hitchUntil; then at most kMaxTicksPerFrame ticks, the rest dropped. */
    int64_t hostHitchFrom {-1};
    int64_t hostHitchUntil {-1};
    int64_t guestHitchFrom {-1};
    int64_t guestHitchUntil {-1};
    /** Reliable messages sent from reliableDelayFrom until reliableDelayUntil arrive reliableDelayMicros later (lost and resent). */
    int64_t reliableDelayFrom {-1};
    int64_t reliableDelayUntil {-1};
    int64_t reliableDelayMicros {0};
    /** The share of the guest's unreliable updates lost. */
    double loss {0.0};
    /**
     * The host sends a snapshot every 1 to this many ticks, at random (#278:
     * one a host frame, of its newest tick). 1: every tick.
     */
    int hostSnapshotEvery {1};
    /** The keys by the input tick whose step is in progress (sampled every frame). */
    std::function<Keys(uint32_t)> keys = [](uint32_t) { return Keys(); };
    /** The keys by the time, when set (for changes between ticks). */
    std::function<Keys(double)> keysAt;
    std::function<bool(uint32_t)> hostAllows = [](uint32_t) { return true; };
    std::function<void(uint32_t, FakeBody &)> hostEvents = [](uint32_t, FakeBody &) {};
    std::function<bool(uint32_t)> guestAllows = [](uint32_t) { return true; };
    std::function<void(uint32_t)> afterGuestTick = [](uint32_t) {};
    /** Each frame: the time, the drawn pose. */
    std::function<void(double, const Pose &)> afterFrame = [](double, const Pose &) {};

    FakeBody host;
    FakeBody guest;
    HostSteerTimeline timeline;
    GuestPredictor predictor;
    GuestInputs inputs;
    uint32_t hostTicks {0};
    uint64_t hostNow {0}; // the host's ticks, with the ones a hitch dropped (CoopSession::hostSteerNow)
    uint32_t guestTicks {0};
    int rewound {0};
    float maxError {0.0f};
    int reconciled {0};
    int frames {0};
    /** The largest move of the drawn creature from one frame to the next (snaps aside), metres. */
    float maxFrameStep {0.0f};
    int hostTimeouts {0};
    int skipped {0};      // input ticks the host skipped
    int hostEarly {0};    // keepalives the host dropped ahead of their reliable steer
    bool sawStall {false}; // the guest held its prediction for want of host states
    Pose drawn;

    void run(double seconds) {
        const int64_t end = _now + static_cast<int64_t>(seconds * 1e6);
        for (; _now < end; _now += 1000) {
            deliver();
            if (_now >= _nextHost && !(_now >= hostHitchFrom && _now < hostHitchUntil)) {
                // The ticks due (FixedStepClock): after a hitch, at most
                // kMaxTicksPerFrame of them, the rest dropped.
                int due = 0;
                while (_now >= _nextHost) {
                    _nextHost += kTickMicros;
                    ++due;
                }
                const int ran = std::min(due, kMaxTicksPerFrame);
                hostNow += static_cast<uint64_t>(due - ran);
                for (int i = 0; i < ran; ++i) {
                    hostTick();
                }
            }
            if (_now >= _nextFrame) {
                _nextFrame += frameMicros;
                if (!(_now >= guestHitchFrom && _now < guestHitchUntil)) {
                    guestFrame();
                }
            }
        }
    }

    double now() const { return static_cast<double>(_now) / 1e6; }

    static constexpr int kMaxTicksPerFrame = 5; // FixedStepClock::kDefaultMaxSteps

private:
    struct Snap {
        uint32_t tick {0};
        OwnAck ack;
    };

    int64_t _now {0};
    int64_t _nextHost {kTickMicros};
    int64_t _nextGuest {kTickMicros + 10000}; // 10 ms after the host's
    int64_t _nextFrame {0};
    int64_t _lastFrame {0};
    int64_t _lastGuestTick {10000};
    float _lastAlpha {0.0f};
    std::mt19937 _rng {20261206};
    std::mt19937 _paceRng {278};
    int _snapshotWait {0};
    std::multimap<int64_t, Input> _toHost;
    SteerOrder _order;
    uint32_t _reliableSent {0};
    StallHold _hold;
    uint32_t _holdSeenTick {0}; // the newest host state the hold has seen
    std::multimap<int64_t, Snap> _toGuest;
    int64_t _lastReliable {0};
    uint32_t _hostSeq {0};
    uint32_t _hostLastInput {0};
    uint64_t _heldUntil {0};
    Snap _newest;
    bool _haveNewest {false};
    uint32_t _reconciledTick {0};
    // The guest's sending (clientSteer).
    bool _steering {false};
    float _sinceSent {0.0f};
    float _sentFacing {0.0f};
    bool _sentRun {true};
    uint32_t _seq {0};
    bool _drawnValid {false};
    Pose _tickStart;
    Pose _replica;
    uint64_t _snapsSeen {0};

    int64_t arrival() {
        int64_t jitter = 0;
        if (jitterMicros > 0) {
            jitter = std::uniform_int_distribution<int64_t>(-jitterMicros, jitterMicros)(_rng);
        }
        int64_t at = _now + std::max<int64_t>(0, oneWayMicros + jitter);
        if (at >= stallFrom && at < stallUntil) {
            at = stallUntil;
        }
        return at;
    }

    void send(const Input &input, bool reliable) {
        if (!reliable && loss > 0.0 && std::uniform_real_distribution<double>(0.0, 1.0)(_rng) < loss) {
            return;
        }
        int64_t at = arrival();
        if (reliable && _now >= reliableDelayFrom && _now < reliableDelayUntil) {
            at += reliableDelayMicros;
        }
        if (reliable) {
            // Reliable messages arrive in order.
            at = std::max(at, _lastReliable);
            _lastReliable = at;
        }
        _toHost.emplace(at, input);
    }

    void deliver() {
        while (!_toHost.empty() && _toHost.begin()->first <= _now) {
            const Input input = _toHost.begin()->second;
            _toHost.erase(_toHost.begin());
            // hostHandleSteer: in seq order, no keepalive ahead of the
            // reliable steer before it.
            const auto take = _order.take(input.seq, input.reliableSeq);
            if (take == SteerOrder::Take::Yes) {
                _hostSeq = input.seq;
                timeline.receive(input, hostNow);
                if (input.moving) {
                    _hostLastInput = hostTicks;
                }
            } else if (take == SteerOrder::Take::Early) {
                ++hostEarly;
            }
        }
        while (!_toGuest.empty() && _toGuest.begin()->first <= _now) {
            const Snap snap = _toGuest.begin()->second;
            _toGuest.erase(_toGuest.begin());
            if (!_haveNewest || snap.tick > _newest.tick) {
                _newest = snap;
                _haveNewest = true;
            }
        }
    }

    void hostTick() {
        ++hostTicks;
        ++hostNow;
        hostEvents(hostTicks, host);
        if (timeline.active() && hostTicks > _hostLastInput + 12) {
            // kSteerTimeoutSeconds: the updates stopped coming.
            timeline.timeout();
            ++hostTimeouts;
        }
        const bool allowed = hostAllows(hostTicks);
        const auto result = timeline.tick(host, allowed, hostNow);
        rewound += result.rewound;
        skipped += result.skipped;
        if (!allowed || result.held) {
            _heldUntil = hostTicks + 8;
        }
        Snap snap;
        snap.tick = hostTicks;
        snap.ack.seq = timeline.ackSeq();
        snap.ack.tick = timeline.ackTick();
        snap.ack.state = result.steps > 0 ? AckState::Steering : (hostTicks < _heldUntil ? AckState::Held : AckState::Idle);
        snap.ack.runSpeed = kRunSpeed;
        snap.ack.walkSpeed = kWalkSpeed;
        snap.ack.pose = host.pose();
        if (_snapshotWait > 0) {
            --_snapshotWait; // within the same host frame: not sent
            return;
        }
        if (hostSnapshotEvery > 1) {
            _snapshotWait = std::uniform_int_distribution<int>(0, hostSnapshotEvery - 1)(_paceRng);
        }
        _toGuest.emplace(arrival(), snap);
    }

    bool sendInput(bool moving, float facing, bool run, bool reliable, bool startOrStop = false) {
        Input input;
        input.seq = ++_seq;
        input.moving = moving;
        input.facing = facing;
        input.run = run;
        if (reliable && startOrStop) {
            _reliableSent = input.seq; // clientSendSteer: the newest start or stop
        }
        input.reliableSeq = _reliableSent;
        inputs.schedule(input, guestTicks);
        send(input, reliable);
        _sentFacing = facing;
        _sentRun = run;
        _sinceSent = 0.0f;
        return true;
    }

    void guestFrame() {
        ++frames;
        const float frameSeconds = static_cast<float>(_now - _lastFrame) / 1e6f;
        _lastFrame = _now;
        // clientSteer
        const Keys k = keysAt ? keysAt(now()) : keys(guestTicks + 1);
        const bool allowed = guestAllows(guestTicks + 1);
        SteerSendInput in;
        in.steering = _steering;
        in.keys = k.moving && allowed;
        in.facing = k.facing;
        in.run = k.run;
        in.sentFacing = _sentFacing;
        in.sentRun = _sentRun;
        _sinceSent += frameSeconds;
        in.sinceSent = _sinceSent;
        bool changed = false;
        switch (coopSteerSendDue(in)) {
        case SteerSend::Stop:
            _steering = false;
            changed = sendInput(false, _sentFacing, _sentRun, true, true);
            break;
        case SteerSend::Start:
            _steering = true;
            changed = sendInput(true, k.facing, k.run, true, true);
            break;
        case SteerSend::Change:
            changed = sendInput(true, k.facing, k.run, true);
            break;
        case SteerSend::Keepalive:
            changed = sendInput(true, k.facing, k.run, false);
            break;
        case SteerSend::None:
            break;
        }
        if (changed) {
            predictor.retarget(guest, inputs.at(guestTicks + 1), inputs.latest(), allowed && !stalled(), _lastAlpha,
                               _tickStart.position + (guest.pose().position - _tickStart.position) * _lastAlpha);
        }
        // The ticks due: after a hitch at most kMaxTicksPerFrame, the rest
        // dropped by the clock, and counted and stepped (clientPredictTick).
        int due = 0;
        while (_now >= _nextGuest) {
            _lastGuestTick = _nextGuest;
            _nextGuest += kTickMicros;
            ++due;
        }
        const int ran = std::min(due, kMaxTicksPerFrame);
        for (int i = ran; i < due; ++i) {
            guestTickDropped();
        }
        for (int i = 0; i < ran; ++i) {
            guestTick();
        }
        // present
        const float alpha = std::clamp(static_cast<float>(_now - _lastGuestTick) / static_cast<float>(kTickMicros), 0.0f, 1.0f);
        _lastAlpha = alpha;
        Pose pose;
        if (predictor.drawing()) {
            pose = predictor.drawn(alpha);
        } else {
            // The host's states, drawn between ticks as present() does.
            pose = guest.pose();
            pose.position = _tickStart.position + (pose.position - _tickStart.position) * alpha + predictor.offset(alpha);
        }
        if (_drawnValid && predictor.stats().snaps == _snapsSeen) {
            maxFrameStep = std::max(maxFrameStep, glm::length(pose.position - drawn.position));
        }
        _snapsSeen = predictor.stats().snaps;
        drawn = pose;
        _drawnValid = true;
        afterFrame(now(), pose);
    }

    /** clientPredictTick: the hold, a guest input tick at a time, while it steers. */
    void holdTick() {
        const bool arrived = _haveNewest && _newest.tick != _holdSeenTick;
        _holdSeenTick = _haveNewest ? _newest.tick : 0;
        _hold.tick(guestTicks + 1, arrived, _haveNewest ? _newest.ack.tick : 0, 1, _steering);
    }

    /** A stalled link, or the host's catch-up after it (clientPredictBlocker's "stalled"). */
    bool stalled() const {
        return _hold.holding();
    }

    /** A tick the guest's clock dropped: counted and stepped, nothing else (clientPredictTick). */
    void guestTickDropped() {
        holdTick();
        ++guestTicks;
        predictor.advance(kDt);
        Input input = inputs.at(guestTicks);
        input.tick = guestTicks;
        inputs.advance(guestTicks);
        const Pose hostPose = _haveNewest ? _newest.ack.pose : guest.pose();
        predictor.tick(guest, input, guestAllows(guestTicks) && !stalled(), "not_in_game", hostPose);
    }

    void guestTick() {
        holdTick();
        ++guestTicks;
        // The host's state shown at the start of the tick (replica.previousPosition).
        _tickStart = _replica;
        predictor.advance(kDt);
        Input input = inputs.at(guestTicks);
        input.tick = guestTicks;
        inputs.advance(guestTicks);
        const bool allowed = guestAllows(guestTicks) && !stalled(); // clientPredictBlocker
        if (stalled()) {
            sawStall = true;
        }
        const Pose hostPose = _haveNewest ? _newest.ack.pose : guest.pose();
        predictor.tick(guest, input, allowed, "not_in_game", hostPose);
        if (_haveNewest && _newest.tick > _reconciledTick) {
            _reconciledTick = _newest.tick;
            const auto out = predictor.reconcile(guest, _newest.ack);
            if (out == Reconciled::Kept || out == Reconciled::Corrected) {
                maxError = std::max(maxError, predictor.lastError());
                ++reconciled;
            }
        }
        if (_haveNewest) {
            _replica = _newest.ack.pose; // replica.state: the newest state, applied
            if (!predictor.active()) {
                guest.place(_replica); // not predicted: the host's replication places it
            }
        }
        predictor.lookAhead(guest, inputs.at(guestTicks + 1), inputs.latest(), allowed, _tickStart.position);
        afterGuestTick(guestTicks);
    }
};

/** One frame's move at a run, with room for a frame of 8 ms and a correction fading out. */
constexpr float kRunFrameStep = kRunSpeed * 0.008f;

float distance(const Pose &a, const Pose &b) {
    return glm::length(a.position - b.position);
}

} // namespace

// The host's timeline

namespace {

/** A start arrives: the host holds it for the start margin, stepping nothing. */
void startSteering(HostSteerTimeline &timeline, FakeBody &body, const Input &start) {
    timeline.receive(start);
    for (uint32_t i = 0; i < HostSteerTimeline::kStartMarginTicks; ++i) {
        const auto result = timeline.tick(body, true);
        EXPECT_EQ(0, result.steps) << "held for the start margin";
        EXPECT_FALSE(timeline.active());
    }
}

} // namespace

TEST(CoopPredictHost, steps_once_a_tick_from_the_input_s_own_tick) {
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 5; ++i) {
        auto result = timeline.tick(body, true);
        EXPECT_EQ(1, result.steps);
    }
    EXPECT_EQ(15u, timeline.cursor());
    EXPECT_EQ(14u, timeline.ackTick());
    EXPECT_EQ(1u, timeline.ackSeq());
    EXPECT_NEAR(1.0f, body.p.position.x, 1e-5f);
}

TEST(CoopPredictHost, a_stop_that_arrives_after_its_tick_takes_back_the_steps_past_it) {
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 5; ++i) {
        timeline.tick(body, true); // ticks 10..14
    }
    timeline.receive({2, 12, false, kEast, true}); // the guest stopped at its tick 12
    auto result = timeline.tick(body, true);
    EXPECT_EQ(3, result.rewound);
    EXPECT_TRUE(result.stopped);
    EXPECT_FALSE(timeline.active());
    EXPECT_EQ(12u, timeline.ackTick());
    EXPECT_EQ(2u, timeline.ackSeq());
    EXPECT_NEAR(0.4f, body.p.position.x, 1e-5f) << "two steps, ticks 10 and 11, as on the guest";
}

TEST(CoopPredictHost, an_input_that_arrives_early_waits_for_its_tick) {
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    timeline.tick(body, true);                       // 10 east
    timeline.receive({2, 13, true, kNorth, true});   // from 13, north
    timeline.tick(body, true);                       // 11 east
    timeline.tick(body, true);                       // 12 east
    EXPECT_NEAR(0.6f, body.p.position.x, 1e-5f);
    EXPECT_NEAR(0.0f, body.p.position.y, 1e-5f);
    timeline.tick(body, true); // 13 north
    EXPECT_NEAR(0.6f, body.p.position.x, 1e-5f);
    EXPECT_NEAR(0.2f, body.p.position.y, 1e-5f);
}

TEST(CoopPredictHost, a_late_input_is_not_rewound_over_a_move_it_did_not_make) {
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 4; ++i) {
        timeline.tick(body, true);
    }
    body.p.position.y = 5.0f; // a push, a scripted jump
    timeline.receive({2, 11, false, kEast, true});
    auto result = timeline.tick(body, true);
    EXPECT_EQ(0, result.rewound);
    EXPECT_FALSE(timeline.active());
    EXPECT_NEAR(0.8f, body.p.position.x, 1e-5f);
    EXPECT_FLOAT_EQ(5.0f, body.p.position.y);
}

TEST(CoopPredictHost, a_held_creature_spends_the_inputs_without_a_step) {
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    auto result = timeline.tick(body, false);
    EXPECT_TRUE(result.held);
    EXPECT_EQ(0, result.steps);
    EXPECT_EQ(10u, timeline.ackTick());
    EXPECT_FLOAT_EQ(0.0f, body.p.position.x);
}

// Host and guest together

TEST(CoopPredict, with_no_latency_the_prediction_matches_the_host_exactly) {
    Sim sim;
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 70;
        k.facing = tick < 35 ? kEast : kNorth;
        k.run = tick < 50;
        return k;
    };
    sim.run(3.0);
    EXPECT_GT(sim.reconciled, 30);
    EXPECT_LT(sim.maxError, 1e-5f);
    EXPECT_EQ(0u, sim.predictor.stats().corrections);
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_FALSE(sim.predictor.active());
    EXPECT_EQ("idle", sim.predictor.why());
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-5f);
    EXPECT_GT(sim.host.p.position.x, 5.0f) << "it ran";
}

TEST(CoopPredict, steady_running_at_100_ms_round_trip_with_jitter_shows_no_correction) {
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.jitterMicros = 15000;
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 125;
        k.facing = kEast;
        return k;
    };
    float lead = 0.0f;
    sim.afterGuestTick = [&](uint32_t tick) {
        if (tick == 60) {
            // The guest's creature runs ahead of the host's by about the round trip.
            lead = sim.guest.p.position.x - sim.host.p.position.x;
            EXPECT_TRUE(sim.predictor.active());
            EXPECT_EQ("on", sim.predictor.why());
        }
    };
    sim.run(5.0);
    EXPECT_GT(lead, 0.15f);
    EXPECT_GT(sim.reconciled, 80);
    EXPECT_LT(sim.maxError, GuestPredictor::kKeepDistance);
    EXPECT_EQ(0u, sim.predictor.stats().corrections);
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_GT(sim.predictor.stats().replayed, 100u);
    EXPECT_FALSE(sim.predictor.active());
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f) << "the stop landed where the guest stopped";
}

TEST(CoopPredict, turns_and_gait_changes_at_100_ms_round_trip_with_jitter_land_where_the_guest_put_them) {
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.jitterMicros = 15000;
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 120;
        k.facing = (tick / 20) % 2 ? kNorth : kEast;
        k.run = (tick / 30) % 2 == 0;
        return k;
    };
    sim.run(5.0);
    EXPECT_EQ(0u, sim.predictor.stats().corrections);
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_LT(sim.maxError, GuestPredictor::kKeepDistance);
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}

TEST(CoopPredict, a_block_only_the_host_knows_of_is_one_smooth_correction) {
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.host.wallX = 3.0f; // a door the guest's copy shows open, a creature it does not have
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 80;
        k.facing = kEast;
        return k;
    };
    bool sawSmoothing = false;
    bool sawBlocked = false;
    sim.afterGuestTick = [&](uint32_t tick) {
        sawSmoothing = sawSmoothing || sim.predictor.smoothing();
        if (tick == 60) {
            sawBlocked = sim.predictor.blocked();
            EXPECT_EQ("host_blocked", sim.predictor.why());
            EXPECT_NEAR(3.0f, sim.guest.p.position.x, 1e-4f) << "shown against the block, where the host has it";
            EXPECT_FALSE(sim.predictor.smoothing()) << "the correction faded out within a tenth of a second";
        }
    };
    sim.run(4.0);
    EXPECT_TRUE(sawBlocked);
    EXPECT_TRUE(sawSmoothing);
    EXPECT_EQ(1u, sim.predictor.stats().corrections);
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_GT(sim.predictor.stats().correctionMax, GuestPredictor::kKeepDistance);
    EXPECT_LT(sim.predictor.stats().correctionMax, GuestPredictor::kSnapDistance);
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}

TEST(CoopPredict, a_teleport_on_the_host_snaps) {
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 90;
        k.facing = kEast;
        return k;
    };
    sim.hostEvents = [](uint32_t tick, FakeBody &body) {
        if (tick == 40) {
            body.p.position += glm::vec3(50.0f, 20.0f, 0.0f); // a scripted jump
        }
    };
    sim.run(4.0);
    EXPECT_EQ(1u, sim.predictor.stats().snaps);
    EXPECT_EQ(0u, sim.predictor.stats().corrections);
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
    EXPECT_GT(sim.guest.p.position.x, 50.0f);
}

TEST(CoopPredict, a_stun_on_the_host_stops_the_prediction_until_the_host_steps_again) {
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 140;
        k.facing = kEast;
        return k;
    };
    sim.hostAllows = [](uint32_t tick) { return tick < 40 || tick >= 70; };
    bool checkedHeld = false;
    bool checkedAgain = false;
    sim.afterGuestTick = [&](uint32_t tick) {
        if (tick == 60) {
            checkedHeld = true;
            EXPECT_FALSE(sim.predictor.active());
            EXPECT_EQ("host_held", sim.predictor.why());
            EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f) << "shown where the host holds it";
        }
        if (tick == 110) {
            checkedAgain = true;
            EXPECT_TRUE(sim.predictor.active());
            EXPECT_EQ("on", sim.predictor.why());
        }
    };
    sim.run(5.5);
    EXPECT_TRUE(checkedHeld);
    EXPECT_TRUE(checkedAgain);
    EXPECT_GE(sim.predictor.stats().ends, 2u);
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}

TEST(CoopPredict, a_scene_on_the_guest_stops_the_prediction_at_once) {
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 100;
        k.facing = kEast;
        return k;
    };
    sim.guestAllows = [](uint32_t tick) { return tick < 40 || tick >= 60; };
    sim.afterGuestTick = [&](uint32_t tick) {
        if (tick == 40) {
            EXPECT_FALSE(sim.predictor.active());
            EXPECT_EQ("not_in_game", sim.predictor.why());
            EXPECT_LT(distance(sim.guest.p, sim.host.p), 0.5f) << "where the host has it";
        }
    };
    sim.run(4.5);
    EXPECT_FALSE(sim.predictor.active());
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_LT(sim.maxFrameStep, 2.0f * kRunFrameStep) << "back to the host's place without a jump";
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}

TEST(CoopPredictHost, steering_again_after_a_timeout_never_steps_an_input_tick_twice) {
    // A link that stalled past the host's timeout delivers its backlog: the
    // keepalives' ticks are ones the host already stepped before it stopped.
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 5; ++i) {
        timeline.tick(body, true); // 10..14
    }
    timeline.stop(); // the timeout
    EXPECT_EQ(15u, timeline.cursor());
    timeline.receive({2, 12, true, kEast, true});
    timeline.receive({3, 16, true, kEast, true});
    auto result = timeline.tick(body, true);
    EXPECT_EQ(1, result.steps);
    EXPECT_EQ(15u, timeline.ackTick());
    EXPECT_EQ(2u, timeline.ackSeq());
    EXPECT_NEAR(1.2f, body.p.position.x, 1e-5f) << "six steps for ticks 10..15, none twice";
}

TEST(CoopPredictHost, keepalives_again_after_a_timeout_step_the_ticks_between_under_the_keys_held) {
    // CI on #272 (the lossy run): lost keepalives timed the host out, and the
    // next one started afresh from its own tick, skipping the ticks the guest
    // stepped in between (a snap). The guest's changes go reliably, so it
    // held the same keys meanwhile.
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 5; ++i) {
        timeline.tick(body, true); // 10..14
    }
    timeline.timeout();
    EXPECT_FALSE(timeline.active());
    for (int i = 0; i < 10; ++i) {
        EXPECT_EQ(0, timeline.tick(body, true).steps) << "stopped meanwhile";
    }
    timeline.receive({5, 25, true, kEast, true});
    for (int i = 0; i < 20 && timeline.cursor() <= 26u; ++i) {
        timeline.tick(body, true);
    }
    EXPECT_GT(timeline.cursor(), 26u);
    EXPECT_NEAR(0.2f * static_cast<float>(timeline.cursor() - 10u), body.p.position.x, 1e-4f)
        << "each tick from 10 stepped once: none skipped, none twice";
    EXPECT_EQ(5u, timeline.ackSeq());
}

TEST(CoopPredictHost, a_stop_after_a_timeout_ends_it_and_nothing_resumes) {
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 5; ++i) {
        timeline.tick(body, true);
    }
    timeline.timeout();
    timeline.receive({5, 20, false, kEast, true});
    timeline.tick(body, true);
    EXPECT_EQ(5u, timeline.ackSeq());
    const auto stopped = body.p;
    timeline.receive({6, 40, true, kEast, true}); // a fresh start, with its margin
    for (uint32_t i = 0; i < HostSteerTimeline::kStartMarginTicks; ++i) {
        EXPECT_EQ(0, timeline.tick(body, true).steps);
    }
    EXPECT_LT(distance(stopped, body.p), 1e-6f) << "the ticks before the stop are not stepped again";
}

TEST(CoopPredictHost, a_keepalive_ahead_of_the_reliable_steer_before_it_waits_for_it) {
    // Re-review of #272, bug 3: after a timeout, a keepalive that overtook
    // the stop and the start in retransmit resumed the run under the keys
    // held before, stepping ticks the guest stood still.
    SteerOrder order;
    EXPECT_EQ(SteerOrder::Take::Yes, order.take(1, 1));   // a start, reliable
    EXPECT_EQ(SteerOrder::Take::Yes, order.take(2, 1));   // a keepalive after it
    EXPECT_EQ(SteerOrder::Take::Early, order.take(5, 4)); // ahead of the stop (3) and the start (4)
    EXPECT_EQ(SteerOrder::Take::Yes, order.take(3, 3));
    EXPECT_EQ(SteerOrder::Take::Early, order.take(6, 4)) << "the start is not in yet";
    EXPECT_EQ(SteerOrder::Take::Yes, order.take(4, 4));
    EXPECT_EQ(SteerOrder::Take::Yes, order.take(7, 4));
    EXPECT_EQ(7u, order.newest());
}

TEST(CoopPredictHost, an_older_steer_is_spent_even_across_a_stop_and_a_start) {
    // Re-review of #272, bug 2: run 1's keepalive arriving after its stop and
    // run 2's start went in before the start, and the host stepped the ticks
    // the guest stood still under run 1's keys.
    SteerOrder order;
    ASSERT_EQ(SteerOrder::Take::Yes, order.take(4, 4)); // run 1's start
    ASSERT_EQ(SteerOrder::Take::Yes, order.take(6, 6)); // its stop
    ASSERT_EQ(SteerOrder::Take::Yes, order.take(7, 7)); // run 2's start
    EXPECT_EQ(SteerOrder::Take::Stale, order.take(5, 4)) << "run 1's keepalive, late";
    EXPECT_EQ(SteerOrder::Take::Stale, order.take(7, 7)) << "the same one twice";
    EXPECT_EQ(SteerOrder::Take::Yes, order.take(9, 0)) << "no reliable seq (a tool, a test, a new connection): taken";
}

TEST(CoopPredictHost, an_older_input_never_replaces_the_newer_one_in_force) {
    // Re-review of #272, bug 2: an older input that came due replaced the
    // newer one in force, and a rewind stepped a turn's ticks again under the
    // keys from before it. (SteerOrder keeps such inputs out; the timeline
    // holds to it anyway.)
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 3; ++i) {
        timeline.tick(body, true); // 10..12
    }
    timeline.receive({6, 13, true, kNorth, true}); // a turn
    for (int i = 0; i < 4; ++i) {
        timeline.tick(body, true); // 13..16, north
    }
    const auto turned = body.p;
    timeline.receive({5, 11, true, kEast, true}); // older, from before the turn
    const auto result = timeline.tick(body, true);
    EXPECT_EQ(0, result.rewound);
    EXPECT_EQ(1, result.steps);
    EXPECT_EQ(6u, timeline.ackSeq()) << "never back";
    EXPECT_NEAR(turned.position.x, body.p.position.x, 1e-5f) << "still north";
    EXPECT_GT(body.p.position.y, turned.position.y);
}

TEST(CoopPredictHost, a_stop_is_never_lost_to_a_flood_of_inputs) {
    // Re-review of #272, bug 4: over kMaxPending the oldest input went, a
    // stop with it.
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    timeline.tick(body, true); // 10
    uint32_t seq = 1;
    timeline.receive({++seq, 11, false, kEast, true}); // the stop, due next
    const uint32_t stop = seq;
    for (size_t i = 0; i < HostSteerTimeline::kMaxPending + 40; ++i) {
        timeline.receive({++seq, 12, true, kNorth, true});
    }
    EXPECT_LE(timeline.pending(), HostSteerTimeline::kMaxPending);
    const auto result = timeline.tick(body, true); // 11
    EXPECT_TRUE(result.stopped);
    EXPECT_EQ(stop, timeline.ackSeq());
}

TEST(CoopPredictHost, after_a_stall_longer_than_the_saved_ticks_each_key_lands_at_its_own_tick_again) {
    // Re-review of #272, bug 1: past the saved ticks the host clamped each
    // new input to a second ahead of where it was, and stayed that far
    // behind: every key the guest pressed went in a second late. Now it
    // skips the ticks it cannot pay for.
    HostSteerTimeline timeline;
    FakeBody body;
    uint64_t now = 0;
    uint32_t guestTick = 10;
    uint32_t seq = 1;
    timeline.receive({seq, guestTick, true, kEast, true}, now);
    int skipped = 0;
    auto hostTick = [&]() {
        ++now;
        ++guestTick;
        const auto result = timeline.tick(body, true, now);
        skipped += result.skipped;
        return result;
    };
    for (int i = 0; i < 30; ++i) {
        if (i % 3 == 0) {
            timeline.receive({++seq, guestTick + 1, true, kEast, true}, now);
        }
        hostTick();
    }
    // Six seconds: nothing comes, the host times out (hostApplySteering),
    // and then all of it at once, turns and all.
    std::vector<Input> backlog;
    for (int i = 0; i < 180; ++i) {
        if (i % 3 == 0) {
            backlog.push_back({++seq, guestTick + 1, true, (i / 15) % 2 ? kNorth : kEast, true});
        }
        hostTick();
        if (i == 12) {
            timeline.timeout();
        }
    }
    for (const auto &input : backlog) {
        timeline.receive(input, now);
    }
    for (int i = 0; i < 90; ++i) {
        if (i % 3 == 0) {
            timeline.receive({++seq, guestTick + 1, true, kEast, true}, now);
        }
        hostTick();
    }
    EXPECT_GT(skipped, 0) << "the ticks past the saved ones went unstepped";
    EXPECT_LE(guestTick - timeline.cursor(), 12u) << "level with the guest again, not a second (60 ticks) behind";
    // A turn now lands at the guest's tick for it.
    const uint32_t turnTick = guestTick + 1;
    timeline.receive({++seq, turnTick, true, kNorth, true}, now);
    const uint32_t turn = seq;
    int ticks = 0;
    while (timeline.ackSeq() != turn && ticks < 30) {
        hostTick();
        ++ticks;
    }
    EXPECT_EQ(turn, timeline.ackSeq());
    EXPECT_EQ(turnTick, timeline.ackTick()) << "stepped at its own tick, as the guest predicted it";
    EXPECT_LE(ticks, 14);
}

TEST(CoopPredictHost, steering_that_stood_still_for_seconds_gets_no_double_speed) {
    // Re-review of #272: host ticks gone by were saved while idle too, so a
    // guest that stood two seconds could then send inputs far ahead and
    // move at twice the speed for two seconds.
    HostSteerTimeline timeline;
    FakeBody body;
    uint64_t now = 0;
    timeline.receive({1, 0, false, kEast, true}, now); // idle, with the clock running
    for (int i = 0; i < 60; ++i) {
        timeline.tick(body, true, ++now);
    }
    timeline.receive({2, 100, true, kEast, true}, now);
    timeline.receive({3, 140, true, kEast, true}, now); // 40 ticks ahead: 60 saved would pay for running them all at twice the speed
    int steps = 0;
    int ticks = 0;
    for (; ticks < 30; ++ticks) {
        steps += timeline.tick(body, true, ++now).steps;
    }
    EXPECT_LE(steps, ticks + static_cast<int>(HostSteerTimeline::kIdleCreditTicks)) << "no more than the idle credit ahead";
}

TEST(CoopPredictHost, stop_and_start_in_retransmit_behind_a_keepalive_after_a_timeout_step_no_ticks_stood_still) {
    // Re-review of #272, bug 3, end to end: the session's SteerOrder in front
    // of the timeline (hostHandleSteer).
    HostSteerTimeline timeline;
    SteerOrder order;
    FakeBody body;
    auto deliver = [&](const Input &input) {
        if (order.take(input.seq, input.reliableSeq) == SteerOrder::Take::Yes) {
            timeline.receive(input);
        }
    };
    deliver({1, 10, true, kEast, true, 1});
    for (uint32_t i = 0; i < HostSteerTimeline::kStartMarginTicks; ++i) {
        timeline.tick(body, true);
    }
    for (int i = 0; i < 5; ++i) {
        timeline.tick(body, true); // 10..14
    }
    timeline.timeout(); // keepalives lost
    const auto stood = body.p;
    // The guest let go at 16 (stop 3) and pressed again at 30 (start 4); a
    // keepalive of the new run (5) arrives first, both in retransmit.
    deliver({5, 33, true, kEast, true, 4});
    for (int i = 0; i < 5; ++i) {
        EXPECT_EQ(0, timeline.tick(body, true).steps) << "not resumed under the old keys";
    }
    deliver({3, 16, false, kEast, true, 3});
    deliver({4, 30, true, kEast, true, 4});
    timeline.tick(body, true);
    EXPECT_LT(distance(stood, body.p), 1e-6f) << "ticks 15..29 stood still, as on the guest";
}

TEST(CoopPredictHost, a_keepalive_that_arrives_late_takes_nothing_back) {
    // Review of #272, finding 1: a late keepalive rewound the steps past its
    // tick and stepped them again, under the same keys. A step into a
    // trigger, stepped again from outside, ran its OnEnter twice.
    HostSteerTimeline timeline;
    FakeBody body;
    body.triggerX = 0.5f;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 5; ++i) {
        timeline.tick(body, true); // 10..14; into the trigger at 12
    }
    ASSERT_EQ(1, body.enters);
    timeline.receive({2, 11, true, kEast, true}); // the link held it back
    const auto result = timeline.tick(body, true);
    EXPECT_EQ(0, result.rewound) << "what it says was stepped already";
    EXPECT_EQ(1, result.steps);
    EXPECT_EQ(1, body.enters);
    EXPECT_EQ(2u, timeline.ackSeq());
    EXPECT_NEAR(1.2f, body.p.position.x, 1e-5f);
}

TEST(CoopPredictHost, a_late_change_is_not_rewound_past_a_step_into_a_trigger) {
    HostSteerTimeline timeline;
    FakeBody body;
    body.triggerX = 0.5f;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 5; ++i) {
        timeline.tick(body, true); // 10..14; into the trigger at 12
    }
    timeline.receive({2, 11, true, kEast, false}); // a walk from 11
    const auto result = timeline.tick(body, true);
    EXPECT_EQ(2, result.rewound) << "13 and 14 again; 12 went into the trigger and stays";
    EXPECT_TRUE(result.kept);
    EXPECT_EQ(3, result.steps);
    EXPECT_EQ(1, body.enters) << "its OnEnter ran once";
    EXPECT_NEAR(0.6f + 3.0f * kWalkSpeed * kDt, body.p.position.x, 1e-5f);
}

TEST(CoopPredictHost, a_late_change_is_not_rewound_past_a_step_into_something_created_since) {
    // Re-review of #272: an area of effect or a mine created around the
    // running creature after it stepped in. The step did not cross anything
    // when taken; taken back and stepped again, it enters, and OnEnter runs
    // again.
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 6; ++i) {
        timeline.tick(body, true); // 10..15: x = 0.2 .. 1.2
    }
    body.triggerX = 0.5f; // created now: tick 12's step (0.4 to 0.6) went in
    timeline.receive({2, 11, true, kNorth, true}); // a turn at 11, late
    const auto result = timeline.tick(body, true);
    EXPECT_TRUE(result.kept);
    EXPECT_EQ(3, result.rewound) << "13..15 again, not 11 and 12";
    EXPECT_EQ(0, body.enters) << "not stepped in again";
    EXPECT_GE(body.p.position.x, 0.5f);
}

TEST(CoopPredictHost, the_host_s_party_leader_is_never_rewound) {
    // Re-review of #272: in story mode the host can make the guest's
    // companion its leader (a dialogue's character switch, a leader's death,
    // the party screen). Its steps wrote the leader's trail.
    HostSteerTimeline timeline;
    FakeBody body;
    body.leads = true;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 5; ++i) {
        timeline.tick(body, true); // 10..14
    }
    const auto before = body.p;
    timeline.receive({2, 12, false, kEast, true}); // a stop at 12, late
    const auto result = timeline.tick(body, true);
    EXPECT_TRUE(result.refused);
    EXPECT_EQ(0, result.rewound);
    EXPECT_TRUE(result.stopped) << "the stop still ends it, from now";
    EXPECT_LT(distance(before, body.p), 1e-6f);
}

TEST(CoopPredictHost, inputs_3_to_9_ticks_late_are_rewound_as_far_as_the_steps_kept) {
    // Review of #272, finding 4: an input later than the steps kept was not
    // rewound at all; it now takes back all of them.
    for (uint32_t late : {3u, 5u, 8u, 9u}) {
        HostSteerTimeline timeline;
        FakeBody body;
        startSteering(timeline, body, {1, 10, true, kEast, true});
        for (int i = 0; i < 15; ++i) {
            timeline.tick(body, true); // 10..24
        }
        ASSERT_EQ(25u, timeline.cursor());
        timeline.receive({2, 25 - late, true, kNorth, true});
        const auto result = timeline.tick(body, true);
        const uint32_t rewound = std::min(late, static_cast<uint32_t>(HostSteerTimeline::kMaxRewindTicks));
        EXPECT_EQ(static_cast<int>(rewound), result.rewound) << late << " ticks late";
        // Ticks 10..25: east up to the turn (or the oldest step kept), north from there.
        const float north = static_cast<float>(rewound + 1);
        const float east = 16.0f - north;
        EXPECT_NEAR(east * kRunSpeed * kDt, body.p.position.x, 1e-4f) << late << " ticks late";
        EXPECT_NEAR(north * kRunSpeed * kDt, body.p.position.y, 1e-4f) << late << " ticks late";
    }
}

TEST(CoopPredictHost, an_input_tick_far_ahead_is_skipped_to_and_steps_no_faster) {
    // Review of #272, finding 3: the host trusted Steer.tick. A tick far
    // ahead waited for ever, and a stop that far ahead never ended it. Now
    // the ticks between are skipped, unstepped (re-review, bugs 1 and 4).
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    int steps = 0;
    int ticks = 0;
    for (int i = 0; i < 3; ++i) {
        steps += timeline.tick(body, true).steps; // 10..12
        ++ticks;
    }
    timeline.receive({2, 0x80000000u, true, kNorth, true});
    int turnedIn = 0;
    while (body.p.position.y == 0.0f && turnedIn < 30) {
        steps += timeline.tick(body, true).steps;
        ++ticks;
        ++turnedIn;
    }
    EXPECT_LE(turnedIn, static_cast<int>(HostSteerTimeline::kCatchUpTicks + HostSteerTimeline::kStartMarginTicks + 3))
        << "turned within a few ticks";
    timeline.receive({3, 0xF0000000u, false, kNorth, true});
    for (uint32_t i = 0; i < HostSteerTimeline::kSkipSlackTicks && timeline.active(); ++i) {
        steps += timeline.tick(body, true).steps;
        ++ticks;
    }
    EXPECT_FALSE(timeline.active()) << "a stop that far ahead ends it within a few ticks";
    EXPECT_EQ(3u, timeline.ackSeq());
    EXPECT_LE(steps, ticks + static_cast<int>(HostSteerTimeline::kIdleCreditTicks)) << "never faster than the host's ticks";
    const auto stopped = body.p;
    timeline.tick(body, true);
    EXPECT_LT(distance(stopped, body.p), 1e-6f);
}

TEST(CoopPredictHost, a_step_that_goes_nowhere_crosses_nothing) {
    // A blocked step, or one standing still in an area of effect: the
    // rewind's crossing checks (Area::stepCrossesOccupancy) get from == to.
    // Nothing is crossed, and nothing divides by its length.
    const glm::vec3 centre(0.0f);
    for (const glm::vec3 &at : {glm::vec3(0.5f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(3.0f, 0.0f, 0.0f)}) {
        EXPECT_FALSE(shape::crossesSphere(at, at, centre, 1.0f)) << at.x << ": inside, on the surface, outside";
    }
    const std::vector<glm::vec3> square {{-1.0f, -1.0f, 0.0f}, {1.0f, -1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {-1.0f, 1.0f, 0.0f}};
    for (const glm::vec2 &at : {glm::vec2(0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(3.0f, 0.0f)}) {
        EXPECT_FALSE(shape::crossesOutline(at, at, square)) << at.x << ": inside, on an edge, outside";
    }
    // And a real step across still crosses.
    EXPECT_TRUE(shape::crossesSphere(glm::vec3(0.5f, 0.0f, 0.0f), glm::vec3(1.5f, 0.0f, 0.0f), centre, 1.0f));
    EXPECT_TRUE(shape::crossesOutline(glm::vec2(0.5f, 0.0f), glm::vec2(1.5f, 0.0f), square));
}

TEST(CoopPredictHost, the_largest_input_tick_still_takes_a_stop) {
    // Re-review of #272: a start at 0xFFFFFFFF made the next step's tick
    // wrap to 0; nothing was stepped or taken again, a stop included, and the
    // creature stayed steered for good. The decode refuses ticks past
    // kMaxTick; the timeline takes none as later anyway.
    for (const uint32_t at : {HostSteerTimeline::kMaxTick - 2, HostSteerTimeline::kMaxTick, 0xFFFFFFFFu}) {
        HostSteerTimeline timeline;
        FakeBody body;
        startSteering(timeline, body, {1, at, true, kEast, true});
        int steps = 0;
        for (int i = 0; i < 4; ++i) {
            steps += timeline.tick(body, true).steps;
        }
        EXPECT_GT(steps, 0) << at;
        EXPECT_TRUE(timeline.active()) << at;
        timeline.receive({2, 0xFFFFFFFFu, false, kEast, true});
        for (int i = 0; i < 4 && timeline.active(); ++i) {
            timeline.tick(body, true);
        }
        EXPECT_FALSE(timeline.active()) << at << ": the stop is taken";
        EXPECT_EQ(2u, timeline.ackSeq()) << at;
        const auto stopped = body.p;
        timeline.tick(body, true);
        EXPECT_LT(distance(stopped, body.p), 1e-6f) << at;
    }
}

TEST(CoopPredictHost, a_guest_whose_ticks_run_fast_does_not_run_fast) {
    HostSteerTimeline timeline;
    FakeBody body;
    uint32_t guestTick = 10;
    uint32_t seq = 1;
    timeline.receive({seq, guestTick, true, kEast, true});
    constexpr int kHostTicks = 300;
    int steps = 0;
    for (int i = 0; i < kHostTicks; ++i) {
        guestTick += 3; // three input ticks to each host tick
        timeline.receive({++seq, guestTick, true, kEast, true});
        steps += timeline.tick(body, true).steps;
        ASSERT_LE(timeline.pending(), HostSteerTimeline::kMaxPending);
    }
    EXPECT_LE(steps, kHostTicks) << "never more steps than host ticks";
    EXPECT_GE(steps, kHostTicks - 10);
    EXPECT_NEAR(static_cast<float>(steps) * kRunSpeed * kDt, body.p.position.x, 1e-2f);
}

TEST(CoopPredictHost, ticks_a_host_hitch_dropped_are_caught_up_and_no_more) {
    HostSteerTimeline timeline;
    FakeBody body;
    uint64_t now = 0;
    uint32_t guestTick = 10;
    uint32_t seq = 1;
    timeline.receive({seq, guestTick, true, kEast, true}, now);
    int steps = 0;
    auto hostTick = [&](uint64_t dropped) {
        now += 1 + dropped;
        guestTick += static_cast<uint32_t>(1 + dropped); // the guest's ticks went on meanwhile
        timeline.receive({++seq, guestTick, true, kEast, true}, now);
        steps += timeline.tick(body, true, now).steps;
    };
    for (int i = 0; i < 30; ++i) {
        hostTick(0);
    }
    const uint32_t behind = guestTick - timeline.cursor();
    hostTick(20); // a hitch: 20 ticks dropped
    EXPECT_GT(guestTick - timeline.cursor(), 15u);
    for (int i = 0; i < 40; ++i) {
        hostTick(0);
    }
    // Two steps a tick until it is no further behind than a catch-up starts at.
    EXPECT_GE(guestTick - timeline.cursor(), behind);
    EXPECT_LE(guestTick - timeline.cursor(), HostSteerTimeline::kCatchUpTicks + HostSteerTimeline::kStartMarginTicks);
    EXPECT_EQ(static_cast<int>(timeline.cursor()) - 10, steps) << "every input tick stepped once";
}

TEST(CoopPredictHost, has_moving_input_distinguishes_moves_from_stops) {
    HostSteerTimeline timeline;
    FakeBody body;
    EXPECT_FALSE(timeline.busy());
    EXPECT_FALSE(timeline.hasMovingInput());

    // A lone stop while idle keeps the timeline busy until acknowledged, but is not moving input.
    timeline.receive({1, 10, false, kEast, true});
    EXPECT_TRUE(timeline.busy());
    EXPECT_FALSE(timeline.hasMovingInput());
    timeline.tick(body, true);
    EXPECT_FALSE(timeline.busy());
    EXPECT_FALSE(timeline.hasMovingInput());

    // A start waiting in the start margin counts as moving input.
    timeline.receive({2, 12, true, kEast, true});
    EXPECT_TRUE(timeline.busy());
    EXPECT_FALSE(timeline.active());
    EXPECT_TRUE(timeline.hasMovingInput());
    for (uint32_t i = 0; i < HostSteerTimeline::kStartMarginTicks; ++i) {
        timeline.tick(body, true);
    }
    timeline.tick(body, true); // tick 12 stepped; cursor is now 13
    ASSERT_TRUE(timeline.active());
    ASSERT_EQ(13u, timeline.cursor());
    EXPECT_TRUE(timeline.hasMovingInput());

    // A future stop still lets the current tick step.
    timeline.receive({3, 14, false, kEast, true});
    EXPECT_TRUE(timeline.hasMovingInput());
    timeline.tick(body, true); // tick 13 stepped; cursor is now 14, where the stop is due
    ASSERT_TRUE(timeline.active());
    ASSERT_EQ(14u, timeline.cursor());
    EXPECT_FALSE(timeline.hasMovingInput()) << "stop due at cursor ends steering without stepping";
    const auto stopResult = timeline.tick(body, true);
    EXPECT_TRUE(stopResult.stopped);
    EXPECT_EQ(0, stopResult.steps);
    EXPECT_FALSE(timeline.active());
    EXPECT_FALSE(timeline.hasMovingInput());

    // A late stop while active also reports false, unless superseded by a newer moving input at <= cursor.
    startSteering(timeline, body, {4, 20, true, kEast, true});
    timeline.tick(body, true); // 20
    timeline.tick(body, true); // 21; cursor is 22
    ASSERT_EQ(22u, timeline.cursor());
    timeline.receive({5, 21, false, kEast, true});
    EXPECT_FALSE(timeline.hasMovingInput()) << "late stop at tick < cursor";
    timeline.receive({6, 22, true, kNorth, true});
    EXPECT_TRUE(timeline.hasMovingInput()) << "newer moving input at cursor overrides the stop";
    timeline.tick(body, true);

    // After a timeout, a lone stop is not moving input, while a moving keepalive is.
    timeline.timeout();
    EXPECT_FALSE(timeline.busy());
    EXPECT_FALSE(timeline.hasMovingInput());
    timeline.receive({7, 30, false, kNorth, true});
    EXPECT_TRUE(timeline.busy());
    EXPECT_FALSE(timeline.hasMovingInput());
    timeline.tick(body, true);
    EXPECT_FALSE(timeline.busy());

    timeline.receive({8, 35, true, kEast, true});
    EXPECT_TRUE(timeline.busy());
    EXPECT_TRUE(timeline.hasMovingInput());
}

// The guest on its own

TEST(CoopPredictGuest, an_input_sent_while_a_step_is_drawn_lets_that_step_finish) {
    GuestInputs inputs;
    Input start {1, 0, true, kEast, true};
    inputs.schedule(start, 10);
    EXPECT_EQ(11u, start.tick) << "a start shows from the step in progress";
    Input turn {2, 0, true, kNorth, true};
    inputs.schedule(turn, 10);
    EXPECT_EQ(12u, turn.tick) << "the step drawn east finishes east";
    Input stop {3, 0, false, kNorth, true};
    inputs.schedule(stop, 11);
    EXPECT_EQ(13u, stop.tick);
    EXPECT_TRUE(inputs.at(11).moving);
    EXPECT_FLOAT_EQ(kEast, inputs.at(11).facing);
    EXPECT_FLOAT_EQ(kNorth, inputs.at(12).facing);
    EXPECT_FALSE(inputs.at(13).moving);
    EXPECT_FALSE(inputs.latest().moving);
    Input again {4, 0, true, kEast, true};
    inputs.schedule(again, 11);
    EXPECT_EQ(13u, again.tick) << "never before an input already sent; the stop is superseded";
    EXPECT_TRUE(inputs.at(13).moving);
    inputs.advance(12);
    EXPECT_FLOAT_EQ(kNorth, inputs.at(12).facing);
    EXPECT_TRUE(inputs.at(20).moving);
}

TEST(CoopPredictGuest, a_reconcile_replays_the_unacknowledged_inputs_from_the_host_s_pose) {
    GuestPredictor predictor;
    FakeBody body;
    for (uint32_t tick = 1; tick <= 5; ++tick) {
        predictor.advance(kDt);
        predictor.tick(body, {1, tick, true, kEast, true}, true, "on", body.p);
    }
    EXPECT_NEAR(1.0f, body.p.position.x, 1e-5f);
    OwnAck ack;
    ack.seq = 1;
    ack.tick = 2;
    ack.state = AckState::Steering;
    ack.runSpeed = kRunSpeed;
    ack.walkSpeed = kWalkSpeed;
    ack.pose.position = glm::vec3(0.5f, 0.0f, 0.0f); // the host 0.1 m further (a push)
    ack.pose.facing = kEast;
    EXPECT_EQ(Reconciled::Corrected, predictor.reconcile(body, ack));
    EXPECT_EQ(3u, predictor.unacknowledged());
    EXPECT_EQ(3u, predictor.stats().replayed);
    EXPECT_NEAR(1.1f, body.p.position.x, 1e-5f) << "the host's pose and ticks 3..5 again";
}

TEST(CoopPredictGuest, a_wait_for_the_host_to_take_an_input_ends_by_this_side_s_ticks_too) {
    // Re-review of #272: the wait ended only by the host's ack tick. A host
    // that drops the steers (another creature, a module change) sends the
    // same ack tick for ever, and every state was passed over.
    GuestPredictor predictor;
    FakeBody body;
    uint32_t tick = 0;
    auto step = [&](uint32_t seq, float facing) {
        ++tick;
        predictor.advance(kDt);
        predictor.tick(body, {seq, tick, true, facing, true}, true, "on", body.p);
    };
    for (int i = 0; i < 3; ++i) {
        step(1, kEast);
    }
    step(2, kNorth); // a turn at tick 4
    OwnAck ack;
    ack.seq = 1; // the host never takes the turn
    ack.tick = 4;
    ack.state = AckState::Steering;
    ack.runSpeed = kRunSpeed;
    ack.walkSpeed = kWalkSpeed;
    ack.pose = body.p;
    EXPECT_EQ(Reconciled::Waiting, predictor.reconcile(body, ack));
    int waited = 1;
    for (int i = 0; i < 40; ++i) {
        step(2, kNorth);
        if (predictor.reconcile(body, ack) != Reconciled::Waiting) {
            break;
        }
        ++waited;
    }
    EXPECT_LE(waited, static_cast<int>(GuestPredictor::kMaxWaitTicks) + 1) << "no longer than its own ticks allow";
}

TEST(CoopPredictGuest, a_stall_holds_the_prediction_until_the_host_is_level_again) {
    // Re-review of #272, bug 1: clientPredictBlocker's "stalled".
    StallHold hold;
    uint32_t here = 100;
    for (int i = 0; i < 10; ++i, ++here) {
        hold.tick(here, true, here - 5); // the host 5 ticks behind
        EXPECT_FALSE(hold.holding());
    }
    for (uint32_t i = 1; i < GuestPredictor::kStallTicks; ++i, ++here) {
        hold.tick(here, false, 0);
        EXPECT_FALSE(hold.holding()) << "a hiccup is no stall";
    }
    hold.tick(here++, false, 0);
    EXPECT_TRUE(hold.holding()) << "a stall past the host's saved ticks";
    for (int i = 0; i < 20; ++i, ++here) {
        hold.tick(here, true, here - 60); // states again; the host catching up
        EXPECT_TRUE(hold.holding());
    }
    hold.tick(here, true, here - 13);
    EXPECT_FALSE(hold.holding()) << "level again, give or take its catch-up margin";
    ++here;

    // A host that never comes level (it skipped, and keeps further behind):
    // the hold ends anyway.
    for (uint32_t i = 0; i < GuestPredictor::kStallTicks; ++i, ++here) {
        hold.tick(here, false, 0);
    }
    ASSERT_TRUE(hold.holding());
    int ticks = 0;
    while (hold.holding() && ticks < 200) {
        hold.tick(here, true, here - 70);
        ++here;
        ++ticks;
    }
    EXPECT_EQ(static_cast<int>(GuestPredictor::kStallTicks), ticks);
    hold.reset();
    EXPECT_FALSE(hold.holding());
}

TEST(CoopPredictGuest, a_gap_in_the_host_s_states_while_standing_still_holds_nothing) {
    // Re-review of #272: the hold engaged after any 2.2 s without states,
    // steering or not, and the first key after it went unpredicted for a
    // round trip.
    StallHold hold;
    uint32_t here = 100;
    hold.tick(here++, true, 95, 1, false);
    for (uint32_t i = 0; i < 3 * GuestPredictor::kStallTicks; ++i) {
        hold.tick(here++, false, 0, 1, false);
    }
    EXPECT_FALSE(hold.holding()) << "standing still: nothing to pull back";
    // Steering into the same gap: the link is stalled, and it holds.
    hold.tick(here++, false, 0, 1, true);
    EXPECT_TRUE(hold.holding());
}

TEST(CoopPredictGuest, a_stall_hold_counts_input_ticks_not_calls) {
    // Re-review of #272: once a call, a frame hitch's dropped ticks went
    // uncounted (and a movie's frames counted as ticks; the session now
    // resets it there).
    StallHold hold;
    hold.tick(100, true, 95);
    hold.tick(100 + GuestPredictor::kStallTicks - 1, false, 0, GuestPredictor::kStallTicks - 1);
    EXPECT_FALSE(hold.holding());
    hold.tick(100 + GuestPredictor::kStallTicks, false, 0, 1);
    EXPECT_TRUE(hold.holding()) << "kStallTicks input ticks, in two calls";
}

TEST(CoopPredictGuest, a_small_error_fades_over_a_few_frames_and_a_large_one_snaps) {
    GuestPredictor predictor;
    FakeBody body;
    const Input east {1, 0, true, kEast, true};
    uint32_t tick = 0;
    auto step = [&]() {
        ++tick;
        predictor.advance(kDt);
        Input input = east;
        input.tick = tick;
        predictor.tick(body, input, true, "on", body.p);
    };
    step();
    step();
    OwnAck ack;
    ack.seq = 1;
    ack.tick = 2;
    ack.state = AckState::Steering;
    ack.runSpeed = kRunSpeed;
    ack.walkSpeed = kWalkSpeed;
    ack.pose.position = body.p.position + glm::vec3(0.0f, 0.3f, 0.0f);
    ack.pose.facing = kEast;
    EXPECT_EQ(Reconciled::Corrected, predictor.reconcile(body, ack));
    predictor.lookAhead(body, east, east, true, body.p.position);
    // Drawn where it was, then the 0.3 m fades out within a tenth of a second.
    EXPECT_NEAR(0.0f, predictor.drawn(0.0f).position.y, 1e-5f);
    float last = 0.3f;
    int frames = 0;
    while (predictor.smoothing() && frames < 100) {
        step();
        predictor.lookAhead(body, east, east, true, body.p.position);
        for (float alpha : {0.25f, 0.5f, 0.75f, 1.0f}) {
            const float left = 0.3f - predictor.drawn(alpha).position.y;
            EXPECT_LE(left, last + 1e-5f) << "it only fades";
            EXPECT_LE(last - left, 0.3f * 0.5f) << "never more than half of it in one frame";
            last = left;
            ++frames;
        }
    }
    EXPECT_FALSE(predictor.smoothing());
    EXPECT_LE(frames, 16) << "gone within about 0.1 s";
    EXPECT_NEAR(0.0f, last, 1e-5f);

    ack.tick = tick;
    ack.pose.position = body.p.position + glm::vec3(5.0f, 0.0f, 0.0f); // a teleport
    EXPECT_EQ(Reconciled::Snapped, predictor.reconcile(body, ack));
    EXPECT_FALSE(predictor.smoothing()) << "shown there at once";
    EXPECT_LT(distance(body.p, ack.pose), 1e-5f);
}

TEST(CoopPredictGuest, reversal_over_multi_tick_ack_gap_does_not_trigger_blocked_while_obstacle_does) {
    constexpr float kWest = glm::half_pi<float>(); // direction (-sin, cos) = (-1, 0)
    GuestPredictor predictor;
    FakeBody body;

    // Establish an active steering ack at tick 1.
    predictor.advance(kDt);
    predictor.tick(body, {1, 1, true, kEast, true}, true, "on", body.p);
    OwnAck ack;
    ack.seq = 1;
    ack.tick = 1;
    ack.state = AckState::Steering;
    ack.runSpeed = kRunSpeed;
    ack.walkSpeed = kWalkSpeed;
    ack.pose = body.p;
    EXPECT_EQ(Reconciled::Kept, predictor.reconcile(body, ack));
    const Pose startPose = body.p;

    // Run east for 2 ticks, then immediately back west for 2 ticks across a 4-tick ack gap.
    for (uint32_t tick = 2; tick <= 3; ++tick) {
        predictor.advance(kDt);
        predictor.tick(body, {1, tick, true, kEast, true}, true, "on", startPose);
    }
    for (uint32_t tick = 4; tick <= 5; ++tick) {
        predictor.advance(kDt);
        predictor.tick(body, {2, tick, true, kWest, true}, true, "on", startPose);
    }
    EXPECT_NEAR(startPose.position.x, body.p.position.x, 1e-5f);

    // Host arrives at the same spot after the 4-tick reversal (zero net displacement).
    ack.seq = 2;
    ack.tick = 5;
    ack.pose.position = startPose.position;
    ack.pose.facing = kWest;
    EXPECT_EQ(Reconciled::Kept, predictor.reconcile(body, ack));
    EXPECT_FALSE(predictor.blocked()) << "tight reversal must not false-trigger host_blocked";
    EXPECT_EQ(0u, predictor.stats().blocked);
    EXPECT_EQ("on", predictor.why());

    // Genuine obstacle blocking: guest runs straight east for 4 ticks while host stays put.
    for (uint32_t tick = 6; tick <= 9; ++tick) {
        predictor.advance(kDt);
        predictor.tick(body, {3, tick, true, kEast, true}, true, "on", startPose);
    }
    ack.seq = 3;
    ack.tick = 9;
    ack.pose.position = startPose.position;
    ack.pose.facing = kEast;
    predictor.reconcile(body, ack);
    EXPECT_TRUE(predictor.blocked()) << "genuine obstacle still sets blocked";
    EXPECT_EQ(1u, predictor.stats().blocked);
    EXPECT_EQ("host_blocked", predictor.why());
}

TEST(CoopPredict, a_key_shows_in_the_frame_it_goes_down) {
    Sim sim;
    sim.oneWayMicros = 75000;
    sim.jitterMicros = 20000;
    const double down = 0.5155; // half way through a tick
    sim.keysAt = [&](double t) {
        Keys k;
        k.moving = t >= down && t < 1.5;
        k.facing = kEast;
        return k;
    };
    double turned = -1.0;
    double moved = -1.0;
    sim.afterFrame = [&](double t, const Pose &pose) {
        if (turned < 0.0 && std::fabs(pose.facing - kEast) < 1e-4f) {
            turned = t;
        }
        if (moved < 0.0 && pose.position.x > 1e-4f) {
            moved = t;
        }
    };
    sim.run(3.0);
    ASSERT_GE(turned, down);
    ASSERT_GE(moved, down);
    EXPECT_LT(turned - down, 0.009) << "turned in the frame the key went down";
    EXPECT_LT(moved - down, 0.017) << "moving by the next frame, not a round trip later";
    EXPECT_LT(sim.maxFrameStep, 1.5f * kRunFrameStep) << "and without a jump";
    EXPECT_EQ(0u, sim.predictor.stats().corrections);
}

namespace {

/** A path with every change between ticks: a start, a turn, run to walk and back, a stop. */
Keys pathKeys(double t) {
    Keys k;
    k.moving = t >= 0.2013 && t < 2.3063;
    k.facing = t < 0.9021 ? kEast : kNorth;
    k.run = !(t >= 1.4037 && t < 1.8049);
    return k;
}

/** Drives `pathKeys` over a link and checks the drawn creature never jumps or goes back. */
void expectSmoothPath(int64_t oneWayMicros, int64_t jitterMicros, int hostSnapshotEvery = 1) {
    Sim sim;
    sim.oneWayMicros = oneWayMicros;
    sim.jitterMicros = jitterMicros;
    sim.hostSnapshotEvery = hostSnapshotEvery;
    sim.keysAt = pathKeys;
    float backX = 0.0f;
    float backY = 0.0f;
    bool first = true;
    Pose last;
    sim.afterFrame = [&](double, const Pose &pose) {
        if (!first) {
            // East, then north: it never goes west or south.
            backX = std::max(backX, last.position.x - pose.position.x);
            backY = std::max(backY, last.position.y - pose.position.y);
        }
        first = false;
        last = pose;
    };
    sim.run(4.0);
    const std::string link = std::to_string(oneWayMicros * 2 / 1000) + " ms round trip";
    EXPECT_EQ(0u, sim.predictor.stats().snaps) << link;
    EXPECT_EQ(0u, sim.predictor.stats().corrections) << link;
    EXPECT_LT(sim.maxError, GuestPredictor::kKeepDistance) << link;
    EXPECT_LT(sim.maxFrameStep, 1.5f * kRunFrameStep) << link << ": no pop";
    EXPECT_LT(backX, 1e-3f) << link << ": a turn does not pull it back";
    EXPECT_LT(backY, 1e-3f) << link << ": a stop or a walk does not pull it back";
    EXPECT_FALSE(sim.predictor.active()) << link;
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f) << link << ": it stopped where the host stopped it";
    EXPECT_LT(distance(sim.drawn, sim.host.p), 1e-4f) << link << ": and is drawn there";
    EXPECT_GT(sim.host.p.position.y, 3.0f) << link << ": it went north";
}

} // namespace

TEST(CoopPredict, at_50_ms_round_trip_with_jitter_starts_turns_gait_changes_and_stops_never_pop) {
    expectSmoothPath(25000, 10000);
}

TEST(CoopPredict, at_150_ms_round_trip_with_jitter_starts_turns_gait_changes_and_stops_never_pop) {
    expectSmoothPath(75000, 25000);
}

TEST(CoopPredict, at_300_ms_round_trip_with_jitter_starts_turns_gait_changes_and_stops_never_pop) {
    expectSmoothPath(150000, 40000);
}

TEST(CoopPredict, a_snapshot_a_host_frame_with_ticks_skipped_still_never_pops) {
    // #278: one snapshot a host frame, of its newest tick, so the acks skip
    // up to 3 ticks and come at the host's frame times.
    expectSmoothPath(75000, 25000, 4);
    expectSmoothPath(150000, 40000, 4);
}

TEST(CoopPredict, a_wall_both_sides_know_of_is_no_correction) {
    // Walls, doors and walkmesh edges: the guest steps with the host's
    // collision, so running into one is no surprise to either.
    Sim sim;
    sim.oneWayMicros = 75000;
    sim.jitterMicros = 25000;
    sim.host.wallX = 2.0f;
    sim.guest.wallX = 2.0f;
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 90;
        k.facing = tick < 60 ? kEast : kNorth;
        return k;
    };
    sim.run(4.0);
    EXPECT_EQ(0u, sim.predictor.stats().corrections);
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_EQ(0u, sim.predictor.stats().blocked);
    EXPECT_LT(sim.maxFrameStep, 1.5f * kRunFrameStep);
    EXPECT_NEAR(2.0f, sim.host.p.position.x, 1e-5f);
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}

TEST(CoopPredict, a_two_second_stall_neither_snaps_nor_steps_the_stalled_ticks_twice) {
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.jitterMicros = 15000;
    sim.stallFrom = 1000000;
    sim.stallUntil = 3000000;
    sim.keysAt = [](double t) {
        Keys k;
        k.moving = t >= 0.2013 && t < 4.0;
        k.facing = t < 2.0 ? kEast : kNorth; // a turn in the middle of the stall
        return k;
    };
    sim.run(6.0);
    EXPECT_GE(sim.hostTimeouts, 1) << "the host stopped it while nothing came";
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_EQ(0u, sim.predictor.stats().corrections);
    EXPECT_LT(sim.maxFrameStep, 1.5f * kRunFrameStep);
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f) << "the host walked the backlog where the guest went";
    EXPECT_FALSE(sim.predictor.active());
}

TEST(CoopPredict, a_turn_held_up_in_retransmit_is_carried_by_the_keepalives_after_it) {
    // Re-review of #272, item 4: a keepalive names only the newest start or
    // stop, not a change. Named, a turn held up 2 s in retransmit held back
    // every keepalive after it: the host ran on under the old keys until its
    // timeout, and the guest snapped metres when the turn came.
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.reliableDelayFrom = 950000;
    sim.reliableDelayUntil = 1050000;
    sim.reliableDelayMicros = 2000000;
    sim.keysAt = [](double t) {
        Keys k;
        k.moving = t >= 0.2013 && t < 4.0;
        k.facing = t < 1.0 ? kEast : kNorth;
        return k;
    };
    sim.run(6.0);
    EXPECT_EQ(0, sim.hostEarly) << "nothing waits for a change";
    EXPECT_EQ(0, sim.hostTimeouts);
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_LE(sim.predictor.stats().corrections, 2u) << "the turn a keepalive late: one small correction";
    EXPECT_LT(sim.maxError, GuestPredictor::kSnapDistance);
    EXPECT_FALSE(sim.predictor.active());
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}

TEST(CoopPredict, a_stop_and_start_held_up_in_retransmit_overrun_by_the_timeout_at_most) {
    // Re-review of #272, item 4: the keepalives after a start held up in
    // retransmit wait for it (Early), so the host hears nothing and times
    // out, as with a lost link; it has run on past the stop until then, as a
    // stop held up always made it. When the stop and the start come it goes
    // on from the start's tick, steps nothing the guest stood still, and the
    // guest takes its place once.
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.reliableDelayFrom = 950000;
    sim.reliableDelayUntil = 1600000;
    sim.reliableDelayMicros = 1500000;
    sim.keysAt = [](double t) {
        Keys k;
        k.moving = (t >= 0.2013 && t < 1.0) || (t >= 1.5 && t < 4.5);
        k.facing = kEast;
        return k;
    };
    bool marked = false;
    uint64_t snapsThen = 0;
    uint64_t correctionsThen = 0;
    sim.afterFrame = [&](double t, const Pose &) {
        if (!marked && t >= 3.6) {
            marked = true;
            snapsThen = sim.predictor.stats().snaps;
            correctionsThen = sim.predictor.stats().corrections;
        }
    };
    sim.run(6.5);
    EXPECT_GT(sim.hostEarly, 0) << "the keepalives after the start waited for it";
    EXPECT_GE(sim.hostTimeouts, 1);
    // The overrun: what the host steps from the stop to its timeout, 12
    // ticks or so at a run.
    EXPECT_LE(sim.predictor.stats().snaps, 2u);
    EXPECT_EQ(snapsThen, sim.predictor.stats().snaps) << "none once both are in";
    EXPECT_EQ(correctionsThen, sim.predictor.stats().corrections);
    EXPECT_FALSE(sim.predictor.active());
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f) << "and they agree";
}

namespace {

/**
 * Re-review of #272, bug 1: a stall past the host's saved ticks, with a turn
 * every half second throughout. The guest holds its prediction while the
 * host is gone and hands back; the host skips what it cannot pay for, then
 * every key lands at its own tick again: no snaps or corrections after.
 */
void expectLongStallRecovers(double stallSeconds) {
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.jitterMicros = 15000;
    sim.stallFrom = 1000000;
    sim.stallUntil = 1000000 + static_cast<int64_t>(stallSeconds * 1e6);
    const double stallEnd = 1.0 + stallSeconds;
    const double recovered = stallEnd + 3.0;
    const double letGo = stallEnd + 5.0;
    sim.keysAt = [&](double t) {
        Keys k;
        k.moving = t >= 0.2013 && t < letGo;
        k.facing = (static_cast<int>((t - 0.2013) / 0.5) % 2) != 0 ? kNorth : kEast;
        return k;
    };
    bool marked = false;
    uint64_t snapsThen = 0;
    uint64_t correctionsThen = 0;
    uint32_t maxLag = 0;
    sim.afterFrame = [&](double t, const Pose &) {
        if (!marked && t >= recovered) {
            marked = true;
            snapsThen = sim.predictor.stats().snaps;
            correctionsThen = sim.predictor.stats().corrections;
            sim.maxFrameStep = 0.0f; // from here on
        }
    };
    sim.afterGuestTick = [&](uint32_t tick) {
        if (marked && sim.now() < letGo && sim.timeline.active()) {
            maxLag = std::max(maxLag, tick > sim.timeline.cursor() ? tick - sim.timeline.cursor() : 0u);
        }
    };
    sim.run(letGo + 2.0);
    const std::string stall = std::to_string(stallSeconds) + " s stall";
    ASSERT_TRUE(marked);
    EXPECT_GE(sim.hostTimeouts, 1) << stall;
    EXPECT_TRUE(sim.sawStall) << stall << ": the guest held its prediction";
    EXPECT_GT(sim.skipped, 0) << stall << ": the host skipped the ticks it could not pay for";
    EXPECT_LE(sim.predictor.stats().snaps, 2u) << stall << ": at most the pull back to where the host was";
    EXPECT_EQ(snapsThen, sim.predictor.stats().snaps) << stall << ": none once recovered";
    EXPECT_EQ(correctionsThen, sim.predictor.stats().corrections) << stall << ": each turn at its own tick, as predicted";
    EXPECT_LE(maxLag, 12u) << stall << ": the host level with the guest again, not a second behind";
    EXPECT_LT(sim.maxFrameStep, 1.5f * kRunFrameStep) << stall << ": no pop once recovered";
    EXPECT_FALSE(sim.predictor.active()) << stall;
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f) << stall << ": it stopped where the host stopped it";
}

} // namespace

TEST(CoopPredict, a_four_second_stall_with_turns_recovers_and_keys_land_at_their_ticks_again) {
    expectLongStallRecovers(4.0);
}

TEST(CoopPredict, a_six_second_stall_with_turns_recovers_and_keys_land_at_their_ticks_again) {
    expectLongStallRecovers(6.0);
}

TEST(CoopPredict, a_script_moving_it_on_the_host_hands_back_without_a_jump) {
    // The host owns it for a while (an action, a script that moves it): the
    // guest stops predicting, follows the host, and takes over again from
    // where the host left it.
    Sim sim;
    sim.oneWayMicros = 75000;
    sim.jitterMicros = 25000;
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 150;
        k.facing = kEast;
        return k;
    };
    sim.hostAllows = [](uint32_t tick) { return tick < 40 || tick >= 70; };
    sim.hostEvents = [](uint32_t tick, FakeBody &body) {
        if (tick >= 45 && tick < 65) {
            body.p.position.y += 0.025f; // walked aside by a script, half a metre in all
        }
    };
    bool held = false;
    bool resumed = false;
    sim.afterGuestTick = [&](uint32_t tick) {
        held = held || sim.predictor.why() == "host_held";
        if (held && sim.predictor.active()) {
            resumed = true;
        }
    };
    sim.run(6.0);
    EXPECT_TRUE(held);
    EXPECT_TRUE(resumed);
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_LT(sim.maxFrameStep, 2.0f * kRunFrameStep) << "no jump when it is handed over or back";
    EXPECT_NEAR(0.5f, sim.host.p.position.y, 1e-4f);
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}

TEST(CoopPredict, inputs_up_to_9_ticks_late_and_lost_updates_neither_snap_nor_part_the_two) {
    // Review of #272, finding 4: one-way 60 to 240 ms, a sixth of the
    // unreliable updates lost.
    Sim sim;
    sim.oneWayMicros = 150000;
    sim.jitterMicros = 90000;
    sim.loss = 1.0 / 6.0;
    sim.keysAt = pathKeys;
    sim.run(5.0);
    // A lost turn reaches the host with the next keepalive, up to 0.1 s
    // later: a correction of up to about 0.85 m, smoothed, never a snap.
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_LT(sim.predictor.stats().correctionMax, 1.0f);
    EXPECT_LT(sim.maxFrameStep, 3.0f * kRunFrameStep);
    EXPECT_FALSE(sim.predictor.active());
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}

TEST(CoopPredict, a_frame_hitch_on_the_guest_neither_loses_its_ticks_nor_corrects) {
    // Review of #272, finding 5: the ticks a hitch dropped were not counted,
    // so the guest's input ticks fell behind the host's for good.
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.jitterMicros = 10000;
    sim.guestHitchFrom = 1000000;
    sim.guestHitchUntil = 1250000; // seven or eight ticks: five run, the rest dropped (and no host timeout)
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 100;
        k.facing = tick < 60 ? kEast : kNorth;
        return k;
    };
    sim.run(4.5);
    EXPECT_NEAR(static_cast<float>(sim.hostTicks), static_cast<float>(sim.guestTicks), 2.0f) << "the guest's ticks kept to the clock";
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_EQ(0u, sim.predictor.stats().corrections);
    EXPECT_FALSE(sim.predictor.active());
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}

TEST(CoopPredict, a_frame_hitch_on_the_host_is_caught_up_without_a_correction) {
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.jitterMicros = 10000;
    sim.hostHitchFrom = 1000000;
    sim.hostHitchUntil = 1300000;
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 100;
        k.facing = tick < 60 ? kEast : kNorth;
        return k;
    };
    sim.run(4.5);
    EXPECT_GT(sim.hostNow, static_cast<uint64_t>(sim.hostTicks)) << "the clock dropped ticks";
    EXPECT_EQ(0u, sim.predictor.stats().snaps);
    EXPECT_EQ(0u, sim.predictor.stats().corrections);
    EXPECT_FALSE(sim.predictor.active());
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}

TEST(CoopPredict, a_pause_on_the_host_spends_the_keys_held_during_it) {
    // Review of #272, finding 2: after the host's pause the guest's creature
    // ran on, through the keys held during it. Paused, the host spends them
    // without a step (hostApplySteering), as it does for a stun.
    Sim sim;
    sim.oneWayMicros = 50000;
    sim.keys = [](uint32_t tick) {
        Keys k;
        k.moving = tick >= 5 && tick < 60;
        k.facing = kEast;
        return k;
    };
    sim.hostAllows = [](uint32_t tick) { return tick < 30 || tick >= 90; }; // paused, and the keys go meanwhile
    float atPause = 0.0f;
    sim.afterGuestTick = [&](uint32_t tick) {
        if (tick == 40) {
            atPause = sim.host.p.position.x;
        }
    };
    sim.run(5.0);
    EXPECT_GT(atPause, 0.5f);
    EXPECT_NEAR(atPause, sim.host.p.position.x, 1e-4f) << "nothing walked after the pause";
    EXPECT_FALSE(sim.timeline.active());
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}
