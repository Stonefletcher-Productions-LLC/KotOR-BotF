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

/** A creature on an open plane; the host's may have a wall at x = wallX the guest's does not. */
class FakeBody : public Body {
public:
    Pose p;
    float wallX {std::numeric_limits<float>::infinity()};

    Pose pose() const override { return p; }
    void place(const Pose &pose) override { p = pose; }
    void step(const Input &input) override {
        const float speed = input.run ? kRunSpeed : kWalkSpeed;
        glm::vec3 next = p.position + glm::vec3(-std::sin(input.facing), std::cos(input.facing), 0.0f) * (speed * kDt);
        if (next.x > wallX) {
            next.x = wallX;
        }
        p.position = next;
        p.facing = input.facing;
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
    uint32_t guestTicks {0};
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
            if (_now >= _nextHost) {
                _nextHost += kTickMicros;
                hostTick();
            }
            if (_now >= _nextFrame) {
                _nextFrame += frameMicros;
                guestFrame();
            }
        }
    }

    double now() const { return static_cast<double>(_now) / 1e6; }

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
                timeline.receive(input);
                if (input.moving) {
                    _hostLastInput = hostTicks;
                }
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
        hostEvents(hostTicks, host);
        if (timeline.active() && hostTicks > _hostLastInput + 12) {
            // kSteerTimeoutSeconds: the updates stopped coming.
            timeline.stop();
            ++hostTimeouts;
        }
        const bool allowed = hostAllows(hostTicks);
        const auto result = timeline.tick(host, allowed);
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
        // The ticks due
        while (_now >= _nextGuest) {
            _lastGuestTick = _nextGuest;
            _nextGuest += kTickMicros;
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

TEST(CoopPredictHost, steps_once_a_tick_from_the_input_s_own_tick) {
    HostSteerTimeline timeline;
    FakeBody body;
    timeline.receive({1, 10, true, kEast, true});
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
    timeline.receive({1, 10, true, kEast, true});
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
    timeline.receive({1, 10, true, kEast, true});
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
    timeline.receive({1, 10, true, kEast, true});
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
    timeline.receive({1, 10, true, kEast, true});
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
    timeline.receive({1, 10, true, kEast, true});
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
void expectSmoothPath(int64_t oneWayMicros, int64_t jitterMicros) {
    Sim sim;
    sim.oneWayMicros = oneWayMicros;
    sim.jitterMicros = jitterMicros;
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
