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

#include <gtest/gtest.h>

#include <glm/geometric.hpp>
#include <glm/gtc/constants.hpp>

#include "reone/game/coopownmotion.h"
#include "reone/game/cooppredict.h"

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
            if (input.seq > _hostSeq) { // the host keeps the newest seq
                _hostSeq = input.seq;
                timeline.receive(input, hostNow);
                if (input.moving) {
                    _hostLastInput = hostTicks;
                }
            } else {
                // Overtaken (a reliable start or change behind an unreliable
                // keepalive): the timeline puts it in its tick's place.
                timeline.receive(input, hostNow);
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

    bool sendInput(bool moving, float facing, bool run, bool reliable) {
        Input input;
        input.seq = ++_seq;
        input.moving = moving;
        input.facing = facing;
        input.run = run;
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
            changed = sendInput(false, _sentFacing, _sentRun, true);
            break;
        case SteerSend::Start:
            _steering = true;
            changed = sendInput(true, k.facing, k.run, true);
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
            predictor.retarget(guest, inputs.at(guestTicks + 1), inputs.latest(), allowed, _lastAlpha,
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

    /** A tick the guest's clock dropped: counted and stepped, nothing else (clientPredictTick). */
    void guestTickDropped() {
        ++guestTicks;
        predictor.advance(kDt);
        Input input = inputs.at(guestTicks);
        input.tick = guestTicks;
        inputs.advance(guestTicks);
        const Pose hostPose = _haveNewest ? _newest.ack.pose : guest.pose();
        predictor.tick(guest, input, guestAllows(guestTicks), "not_in_game", hostPose);
    }

    void guestTick() {
        ++guestTicks;
        // The host's state shown at the start of the tick (replica.previousPosition).
        _tickStart = _replica;
        predictor.advance(kDt);
        Input input = inputs.at(guestTicks);
        input.tick = guestTicks;
        inputs.advance(guestTicks);
        const bool allowed = guestAllows(guestTicks);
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

TEST(CoopPredictHost, a_start_overtaken_by_a_keepalive_still_steps_from_its_own_tick) {
    // CI on #272 (the lossy run): a reliable start behind an unreliable
    // keepalive sent after it was spent as stale, and the host started three
    // ticks late. In its tick's place, it steps every tick the guest did.
    HostSteerTimeline timeline;
    FakeBody body;
    timeline.receive({2, 13, true, kEast, true}, 100);
    timeline.receive({1, 10, true, kEast, true}, 100);
    for (uint64_t now = 101; now <= 120; ++now) {
        timeline.tick(body, true, now);
    }
    ASSERT_TRUE(timeline.active());
    EXPECT_GT(timeline.cursor(), 13u);
    EXPECT_NEAR(0.2f * static_cast<float>(timeline.cursor() - 10u), body.p.position.x, 1e-4f) << "from tick 10";
    EXPECT_EQ(2u, timeline.ackSeq());
}

TEST(CoopPredictHost, a_change_overtaken_by_a_keepalive_is_stepped_at_its_tick) {
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 3; ++i) {
        timeline.tick(body, true); // 10..12
    }
    timeline.receive({3, 15, true, kNorth, true}); // the keepalive after the turn
    timeline.receive({2, 14, true, kNorth, true}); // the turn, late
    for (int i = 0; i < 6; ++i) {
        timeline.tick(body, true);
    }
    EXPECT_NEAR(0.2f * 4.0f, body.p.position.x, 1e-4f) << "east for ticks 10..13";
    EXPECT_GT(body.p.position.y, 0.0f) << "north from 14";
    EXPECT_EQ(3u, timeline.ackSeq());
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

TEST(CoopPredictHost, an_input_tick_far_ahead_is_taken_within_a_second) {
    // Review of #272, finding 3: the host trusted Steer.tick. A tick far
    // ahead waited for ever, and a stop that far ahead never ended it.
    HostSteerTimeline timeline;
    FakeBody body;
    startSteering(timeline, body, {1, 10, true, kEast, true});
    for (int i = 0; i < 3; ++i) {
        timeline.tick(body, true); // 10..12
    }
    timeline.receive({2, 100000, true, kNorth, true});
    int ticks = 0;
    while (body.p.position.y == 0.0f && ticks < 100) {
        timeline.tick(body, true);
        ++ticks;
    }
    EXPECT_LE(ticks, static_cast<int>(HostSteerTimeline::kMaxAheadTicks) + 6) << "turned within about a second";
    EXPECT_LT(timeline.cursor(), 13u + HostSteerTimeline::kMaxAheadTicks + 10u);
    timeline.receive({3, 2000000, false, kNorth, true});
    for (uint32_t i = 0; i < HostSteerTimeline::kStopWaitTicks && timeline.active(); ++i) {
        timeline.tick(body, true);
    }
    EXPECT_FALSE(timeline.active()) << "a stop that far ahead ends it within kStopWaitTicks of arriving";
    EXPECT_EQ(3u, timeline.ackSeq());
    const auto stopped = body.p;
    timeline.tick(body, true);
    EXPECT_LT(distance(stopped, body.p), 1e-6f);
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
