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
 * guest's ticks a little after the host's, and the session's steering rules
 * on both ends (clientSteer's sends, hostHandleSteer's stale drop,
 * hostApplySteering's held state, a snapshot every host tick).
 */
class Sim {
public:
    int64_t oneWayMicros {0};
    int64_t jitterMicros {0};
    std::function<Keys(uint32_t)> keys = [](uint32_t) { return Keys(); };
    std::function<bool(uint32_t)> hostAllows = [](uint32_t) { return true; };
    std::function<void(uint32_t, FakeBody &)> hostEvents = [](uint32_t, FakeBody &) {};
    std::function<bool(uint32_t)> guestAllows = [](uint32_t) { return true; };
    std::function<void(uint32_t)> afterGuestTick = [](uint32_t) {};

    FakeBody host;
    FakeBody guest;
    HostSteerTimeline timeline;
    GuestPredictor predictor;
    uint32_t hostTicks {0};
    uint32_t guestTicks {0};
    float maxError {0.0f};
    int reconciled {0};

    void run(double seconds) {
        const int64_t end = _now + static_cast<int64_t>(seconds * 1e6);
        for (; _now < end; _now += 1000) {
            deliver();
            if (_now >= _nextHost) {
                _nextHost += kTickMicros;
                hostTick();
            }
            if (_now >= _nextGuest) {
                _nextGuest += kTickMicros;
                guestTick();
            }
        }
    }

private:
    struct Snap {
        uint32_t tick {0};
        OwnAck ack;
    };

    int64_t _now {0};
    int64_t _nextHost {kTickMicros};
    int64_t _nextGuest {kTickMicros + 10000}; // 10 ms after the host's
    std::mt19937 _rng {20261206};
    std::multimap<int64_t, Input> _toHost;
    std::multimap<int64_t, Snap> _toGuest;
    int64_t _lastReliable {0};
    uint32_t _hostSeq {0};
    uint64_t _heldUntil {0};
    Snap _newest;
    bool _haveNewest {false};
    uint32_t _reconciledTick {0};
    // The guest's sending (clientSteer).
    bool _steering {false};
    float _timer {0.0f};
    Input _committed;
    uint32_t _seq {0};

    int64_t delay() {
        int64_t jitter = 0;
        if (jitterMicros > 0) {
            jitter = std::uniform_int_distribution<int64_t>(-jitterMicros, jitterMicros)(_rng);
        }
        return std::max<int64_t>(0, oneWayMicros + jitter);
    }

    void send(const Input &input, bool reliable) {
        int64_t at = _now + delay();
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
        _toGuest.emplace(_now + delay(), snap);
    }

    void guestTick() {
        ++guestTicks;
        predictor.advance(kDt);
        const Keys k = keys(guestTicks);
        const bool allowed = guestAllows(guestTicks);
        const bool moving = k.moving && allowed;
        if (!moving) {
            if (_steering) {
                _steering = false;
                _committed.seq = ++_seq;
                _committed.tick = guestTicks;
                _committed.moving = false;
                send(_committed, true);
            }
        } else {
            _timer += kDt;
            const bool start = !_steering;
            const bool changed = k.run != _committed.run || std::fabs(k.facing - _committed.facing) > 0.035f;
            if (start || (changed && _timer >= 0.05f) || _timer >= 0.1f) {
                _steering = true;
                _committed.seq = ++_seq;
                _committed.tick = guestTicks;
                _committed.moving = true;
                _committed.facing = k.facing;
                _committed.run = k.run;
                send(_committed, start);
                _timer = 0.0f;
            }
        }
        Input input = _committed;
        input.tick = guestTicks;
        input.moving = _steering;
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
        if (!predictor.active() && _haveNewest) {
            guest.place(_newest.ack.pose); // not predicted: the host's replication places it
        }
        afterGuestTick(guestTicks);
    }
};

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
    EXPECT_GT(sim.reconciled, 100);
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
            EXPECT_FALSE(sim.predictor.smoothing()) << "a scene shows the host's place at once";
        }
    };
    sim.run(4.5);
    EXPECT_FALSE(sim.predictor.active());
    EXPECT_LT(distance(sim.guest.p, sim.host.p), 1e-4f);
}
