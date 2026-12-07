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

// How a co-op guest plays the host's states back: the playback clock and a
// creature's track, fed snapshots over a link that is late and bursty.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "reone/game/coopplayback.h"

using namespace reone::game::coopplayback;

namespace {

/** A run's speed in metres per tick (5.4 m/s). */
constexpr float kRun = 0.18f;
/** A frame of the guest, in ticks: 75 frames a second. */
constexpr double kFrame = 0.4;
/** The link's own delay, in ticks. */
constexpr double kTransit = 1.3;

/** The same numbers every run. */
class Dice {
public:
    explicit Dice(uint32_t seed) :
        _state(seed) {}

    /** 0 up to, not including, 1. */
    double roll() {
        _state = _state * 1664525u + 1013904223u;
        return static_cast<double>(_state >> 8) / 16777216.0;
    }

private:
    uint32_t _state;
};

/**
 * A guest as CoopSession::clientTick and present run one, for one creature:
 * states arrive, the clock moves once a tick, the newest state it has
 * reached is applied and the creature is drawn every frame.
 */
class Guest {
public:
    void arrive(uint32_t tick, const Pose &pose) {
        if (tick > _lastArrival) {
            clock.arrival(tick, _time + _alpha);
            _lastArrival = tick;
        }
        if (!_applied || tick > _appliedTick) {
            _buffer[tick] = pose;
        }
    }

    void tick() {
        _time += 1.0;
        _alpha = 0.0;
        if (_buffer.empty() && !_applied) {
            return;
        }
        const uint32_t newest = _buffer.empty() ? _appliedTick : _buffer.rbegin()->first;
        bool snapped = false;
        if (!_applied) {
            clock.snapTo(newest);
            snapped = true;
        } else {
            snapped = clock.advance(_time, 1.0, newest);
        }
        const auto play = static_cast<uint32_t>(std::max(0.0, std::floor(clock.playhead())));
        auto due = _buffer.upper_bound(play);
        if (due != _buffer.begin()) {
            --due;
            _appliedTick = due->first;
            _appliedPose = due->second;
            _applied = true;
            _buffer.erase(_buffer.begin(), std::next(due));
        }
        const Pose *next = _buffer.empty() ? nullptr : &_buffer.begin()->second;
        track.advance(clock.playhead(), _appliedTick, _appliedPose, next ? _buffer.begin()->first : 0, next, 1.0f, snapped);
        if (track.jumped()) {
            ++jumps;
        }
    }

    /** The frame at \p time: the ticks due by then, and where it draws the creature. */
    Pose frame(double time) {
        while (_time + 1.0 <= time) {
            tick();
        }
        _alpha = time - _time;
        return track.at(static_cast<float>(_alpha));
    }

    double time() const { return _time; }
    bool applied() const { return _applied; }
    uint32_t appliedTick() const { return _appliedTick; }

    Clock clock;
    Track track;
    int jumps {0};

private:
    std::map<uint32_t, Pose> _buffer;
    bool _applied {false};
    uint32_t _appliedTick {0};
    Pose _appliedPose;
    uint32_t _lastArrival {0};
    double _time {0.0};
    double _alpha {0.0};
};

/**
 * A host that sends the state of every tick as the tick ends, over a link
 * that delivers in order: a late one holds those behind it, and they come
 * together.
 */
class World {
public:
    /** Where the host has the creature at a tick. */
    std::function<Pose(uint32_t)> where = [](uint32_t tick) {
        Pose pose;
        pose.position = glm::vec3(kRun * static_cast<float>(tick), 0.0f, 0.0f);
        return pose;
    };
    /** How much later than the link's own delay the state of a tick would come by itself, in ticks. */
    std::function<double(uint32_t)> late = [](uint32_t) { return 0.0; };
    /** Does the state of this tick get through? */
    std::function<bool(uint32_t)> delivered = [](uint32_t) { return true; };
    /** The host's ticks per tick of real time: 1, or less for a host that cannot keep up. */
    double pace {1.0};

    Guest guest;
    /** Every frame's place of the creature, once it is known. */
    std::vector<Pose> drawn;

    /** Frames until \p until, in ticks of the host's time. */
    void run(double until) {
        while (_time + kFrame <= until) {
            _time += kFrame;
            while (static_cast<double>(_sent + 1) / pace <= _time) {
                ++_sent;
                // In order: never before the one sent before it.
                _lastArrival = std::max(_lastArrival, static_cast<double>(_sent) / pace + kTransit + late(_sent));
                if (delivered(_sent)) {
                    _onTheWay.push_back({_sent, _lastArrival});
                }
            }
            size_t arrived = 0;
            while (arrived < _onTheWay.size() && _onTheWay[arrived].second <= _time) {
                guest.arrive(_onTheWay[arrived].first, where(_onTheWay[arrived].first));
                ++arrived;
            }
            _onTheWay.erase(_onTheWay.begin(), _onTheWay.begin() + static_cast<std::ptrdiff_t>(arrived));
            const Pose pose = guest.frame(_time);
            if (guest.track.valid()) {
                drawn.push_back(pose);
            }
        }
    }

    double time() const { return _time; }
    uint32_t sent() const { return _sent; }
    /** How far behind the host's time the guest shows the world, in ticks. */
    double shownBehind() const { return guest.time() - guest.clock.playhead(); }

private:
    double _time {0.0};
    uint32_t _sent {0};
    double _lastArrival {0.0};
    std::vector<std::pair<uint32_t, double>> _onTheWay;
};

/** The largest step back and forward along x between two frames. */
struct Steps {
    float back {0.0f};
    float forward {0.0f};
};

Steps stepsOf(const std::vector<Pose> &drawn, size_t from = 0) {
    Steps steps;
    for (size_t i = std::max<size_t>(from, 1); i < drawn.size(); ++i) {
        const float step = drawn[i].position.x - drawn[i - 1].position.x;
        steps.back = std::max(steps.back, -step);
        steps.forward = std::max(steps.forward, step);
    }
    return steps;
}

} // namespace

TEST(CoopPlayback, a_walk_is_drawn_every_frame_at_an_even_pace_over_an_even_link) {
    World world;
    world.run(300.0);
    ASSERT_GT(world.drawn.size(), 600u);

    // Once the clock has settled: every frame a frame's worth of the walk.
    const size_t settled = world.drawn.size() / 2;
    for (size_t i = settled + 1; i < world.drawn.size(); ++i) {
        const float step = world.drawn[i].position.x - world.drawn[i - 1].position.x;
        EXPECT_NEAR(kRun * static_cast<float>(kFrame), step, 0.004f) << "frame " << i;
    }
    EXPECT_FLOAT_EQ(kMinDelayTicks, world.guest.clock.delay()) << "a clean link: the least delay";
    EXPECT_NEAR(1.0f, world.guest.clock.rate(), 0.01f);
    EXPECT_EQ(0u, world.guest.clock.snaps());
    EXPECT_EQ(1, world.guest.jumps) << "its first sight only";
    // As far behind as the delay says: the link's own delay and the minimum.
    EXPECT_NEAR(kTransit + static_cast<double>(kMinDelayTicks), world.shownBehind(), 0.75);
}

TEST(CoopPlayback, a_walk_stays_continuous_over_a_late_and_bursty_link) {
    // The link measured at the v0.2.14 playtest: every arrival a little
    // uneven, some 7% of them 100-313 ms late in bursts (one held up, the
    // next ones behind it), and now and then a state lost.
    World world;
    Dice dice(20261206u);
    std::map<uint32_t, double> lateness;
    world.late = [&](uint32_t tick) {
        auto found = lateness.find(tick);
        if (found == lateness.end()) {
            double late = dice.roll() * 0.8;
            if (dice.roll() < 0.012) {
                late += 3.0 + dice.roll() * 6.4;
            }
            found = lateness.emplace(tick, late).first;
        }
        return found->second;
    };
    Dice loss(77u);
    std::map<uint32_t, bool> lost;
    world.delivered = [&](uint32_t tick) {
        auto found = lost.find(tick);
        if (found == lost.end()) {
            found = lost.emplace(tick, loss.roll() < 0.03).first;
        }
        return !found->second;
    };
    world.run(1800.0); // a minute
    ASSERT_GT(world.drawn.size(), 4000u);

    const auto steps = stepsOf(world.drawn);
    EXPECT_LE(steps.back, 0.001f) << "never a step back on a straight walk";
    EXPECT_LE(steps.forward, 1.6f * kRun * static_cast<float>(kFrame)) << "never a jump: at most a little faster than the host walks";
    EXPECT_EQ(0u, world.guest.clock.snaps()) << "late is caught up with, not jumped over";
    EXPECT_EQ(1, world.guest.jumps);
    EXPECT_GT(world.guest.clock.starvedTicks(), 0.0) << "some bursts outlast the buffer: carried on, not frozen";
    EXPECT_LE(world.guest.clock.delay(), kMaxDelayTicks);
    // Where the host has it, give or take the delay.
    const float hostX = kRun * static_cast<float>(world.sent());
    EXPECT_LT(world.drawn.back().position.x, hostX);
    EXPECT_GT(world.drawn.back().position.x, hostX - kRun * (kMaxDelayTicks + 12.0f));
}

TEST(CoopPlayback, the_delay_follows_the_link_s_lateness_and_returns_to_the_minimum_on_a_clean_link) {
    World world;
    Dice dice(5u);
    std::map<uint32_t, double> lateness;
    bool clean = false;
    world.late = [&](uint32_t tick) {
        if (clean) {
            return 0.0;
        }
        auto found = lateness.find(tick);
        if (found == lateness.end()) {
            found = lateness.emplace(tick, dice.roll() < 0.15 ? 3.0 + dice.roll() * 3.0 : dice.roll() * 0.5).first;
        }
        return found->second;
    };
    world.run(240.0);
    EXPECT_GT(world.guest.clock.delay(), 3.0f) << "a late link is played further behind";
    EXPECT_LE(world.guest.clock.delay(), kMaxDelayTicks);
    EXPECT_GT(world.guest.clock.lateness(), 1.0f);

    // The link is clean from here on.
    clean = true;
    const size_t from = world.drawn.size();
    world.run(240.0 + 75.0); // two and a half seconds
    EXPECT_FLOAT_EQ(kMinDelayTicks, world.guest.clock.delay()) << "what was late has left the window";
    world.run(240.0 + 180.0); // six seconds
    EXPECT_FLOAT_EQ(kMinDelayTicks, world.guest.clock.delay());
    EXPECT_NEAR(kTransit + static_cast<double>(kMinDelayTicks), world.shownBehind(), 0.75) << "and the playhead has caught up to it";
    EXPECT_EQ(0u, world.guest.clock.snaps());
    const auto steps = stepsOf(world.drawn, from);
    EXPECT_LE(steps.back, 0.001f);
    EXPECT_LE(steps.forward, (1.0f + kMaxRateAdjust + 0.05f) * kRun * static_cast<float>(kFrame)) << "caught up a little faster, never in a jump";
}

TEST(CoopPlayback, a_creature_whose_next_state_is_late_is_carried_on_and_stops_at_the_cap) {
    World world;
    world.run(90.0);
    ASSERT_FALSE(world.guest.clock.starving());
    const uint32_t last = world.sent();
    const float lastX = kRun * static_cast<float>(last);

    // The link goes silent for two seconds.
    world.late = [](uint32_t) { return 1000.0; };
    const size_t from = world.drawn.size();
    world.run(150.0);
    ASSERT_EQ(last, world.guest.appliedTick());
    EXPECT_TRUE(world.guest.clock.starving());
    EXPECT_TRUE(world.guest.track.extrapolated());

    const float endX = world.drawn.back().position.x;
    EXPECT_GT(endX, lastX + kRun * (kMaxOverrunTicks - 0.5f)) << "on past the last state, at the speed it had";
    EXPECT_LE(endX, lastX + kRun * kMaxOverrunTicks + 0.001f) << "but no further than the cap";
    const auto steps = stepsOf(world.drawn, from);
    EXPECT_LE(steps.back, 0.0001f);
    EXPECT_LE(steps.forward, 1.2f * kRun * static_cast<float>(kFrame)) << "it slows to a stop: no faster than it walked";
    // Stopped: the last second of frames all in one place.
    for (size_t i = world.drawn.size() - 60; i < world.drawn.size(); ++i) {
        EXPECT_FLOAT_EQ(endX, world.drawn[i].position.x);
    }
    EXPECT_EQ(1, world.guest.jumps);
}

TEST(CoopPlayback, a_guess_that_proved_wrong_is_blended_out_not_snapped) {
    // The creature stopped where the last state before the silence had it.
    static constexpr uint32_t kStop = 90;
    World world;
    world.where = [](uint32_t tick) {
        Pose pose;
        pose.position = glm::vec3(kRun * static_cast<float>(std::min(tick, kStop)), 0.0f, 0.0f);
        return pose;
    };
    world.late = [](uint32_t tick) { return tick > kStop && tick <= kStop + 9 ? 9.0 : 0.0; };
    world.run(96.0);
    const float stopX = kRun * static_cast<float>(kStop);
    ASSERT_GT(world.drawn.back().position.x, stopX + 0.05f) << "carried on past where it stopped: nothing said it had";

    const size_t from = world.drawn.size();
    world.run(140.0);
    EXPECT_NEAR(stopX, world.drawn.back().position.x, 0.002f) << "back where the host has it";
    float largest = 0.0f;
    for (size_t i = from; i < world.drawn.size(); ++i) {
        largest = std::max(largest, std::fabs(world.drawn[i].position.x - world.drawn[i - 1].position.x));
    }
    EXPECT_LT(largest, 0.12f) << "over a few frames, not in one";
    EXPECT_EQ(1, world.guest.jumps) << "no jump for an error this small";
    EXPECT_FLOAT_EQ(0.0f, world.guest.track.correction());
}

TEST(CoopPlayback, a_real_jump_is_shown_at_once_and_not_drawn_on_the_way) {
    // JumpToLocation: 50 m in one tick, then the walk goes on.
    static constexpr uint32_t kJump = 100;
    World world;
    world.where = [](uint32_t tick) {
        Pose pose;
        pose.position = glm::vec3(kRun * static_cast<float>(tick) + (tick >= kJump ? 50.0f : 0.0f), 0.0f, 0.0f);
        return pose;
    };
    world.run(160.0);
    const float before = kRun * static_cast<float>(kJump - 1);
    const float after = kRun * static_cast<float>(kJump) + 50.0f;
    int nearSide = 0;
    int farSide = 0;
    for (const auto &pose : world.drawn) {
        const float x = pose.position.x;
        EXPECT_FALSE(x > before + 0.01f && x < after - 0.01f) << "drawn on the way at " << x;
        nearSide += x <= before + 0.01f ? 1 : 0;
        farSide += x >= after - 0.01f ? 1 : 0;
    }
    EXPECT_GT(nearSide, 100);
    EXPECT_GT(farSide, 100);
    EXPECT_EQ(2, world.guest.jumps) << "its first sight, and the jump";
    EXPECT_FLOAT_EQ(0.0f, world.guest.track.correction());
    EXPECT_EQ(0u, world.guest.clock.snaps());
}

TEST(CoopPlayback, after_a_long_stall_the_clock_jumps_to_the_newest_state_and_the_delay_stays_short) {
    World world;
    world.run(90.0);
    const float delay = world.guest.clock.delay();
    ASSERT_FLOAT_EQ(kMinDelayTicks, delay);

    // Five seconds held by the link, then all of it at once.
    world.late = [](uint32_t tick) { return tick > 90 && tick <= 240 ? 240.0 - static_cast<double>(tick) : 0.0; };
    world.run(236.0);
    ASSERT_EQ(90u, world.guest.appliedTick());
    world.run(246.0);
    EXPECT_EQ(1u, world.guest.clock.snaps()) << "seconds of old states are not played back";
    EXPECT_EQ(1u, world.guest.clock.stalls());
    EXPECT_GE(world.guest.appliedTick(), 236u);
    EXPECT_FLOAT_EQ(delay, world.guest.clock.delay()) << "one stall is not jitter";
    EXPECT_EQ(2, world.guest.jumps) << "too far to blend: put where the host has it";

    world.run(330.0);
    EXPECT_FLOAT_EQ(delay, world.guest.clock.delay());
    EXPECT_NEAR(kTransit + static_cast<double>(kMinDelayTicks), world.shownBehind(), 0.75);
    EXPECT_EQ(1u, world.guest.clock.snaps());
}

TEST(CoopPlayback, a_host_that_runs_slow_is_played_back_at_its_own_pace) {
    // A host that manages 27 ticks a second: its time is not this guest's.
    // Read as thirty a second, the playhead ran into the newest state all
    // the time and the walk went on in fits and starts.
    World world;
    world.pace = 0.9;
    world.run(300.0);
    const double starved = world.guest.clock.starvedTicks();
    const size_t from = world.drawn.size();
    world.run(900.0);
    EXPECT_NEAR(0.9, world.guest.clock.hostRate(), 0.03);
    EXPECT_DOUBLE_EQ(starved, world.guest.clock.starvedTicks()) << "never out of states once its pace is known";
    EXPECT_FLOAT_EQ(kMinDelayTicks, world.guest.clock.delay()) << "an even stream, only slower";
    EXPECT_EQ(0u, world.guest.clock.snaps());
    const float nominal = kRun * static_cast<float>(kFrame) * 0.9f;
    for (size_t i = from; i < world.drawn.size(); ++i) {
        const float step = world.drawn[i].position.x - world.drawn[i - 1].position.x;
        EXPECT_NEAR(nominal, step, 0.1f * nominal) << "frame " << i;
    }
}

TEST(CoopPlayback, facing_turns_the_short_way_round) {
    constexpr float kPi = 3.14159265358979f;
    // From just short of half a turn one way to just short of it the other: through the back, not the front.
    const float half = lerpFacing(3.0f, -3.0f, 0.5f);
    EXPECT_NEAR(kPi, std::fabs(half), 0.01f);
    EXPECT_NEAR(0.25f, lerpFacing(0.5f, 0.0f, 0.5f), 0.0001f);
    EXPECT_FLOAT_EQ(1.0f, lerpFacing(1.0f, 2.0f, 0.0f));

    // And so does a creature drawn between two states.
    Track track;
    Pose from;
    from.facing = 3.0f;
    Pose to;
    to.facing = -3.0f;
    track.advance(10.0, 10, from, 11, &to, 1.0f, true);
    track.advance(10.5, 10, from, 11, &to, 1.0f, false);
    EXPECT_NEAR(kPi, std::fabs(track.shown().facing), 0.01f);
    const float between = track.at(0.5f).facing;
    EXPECT_GT(std::fabs(between), 2.99f) << "never round by the front";
}

TEST(CoopPlayback, a_creature_at_rest_is_drawn_exactly_where_its_state_has_it) {
    Track track;
    Pose here;
    here.position = glm::vec3(3.25f, -7.5f, 0.125f);
    here.facing = 1.2345f;
    track.advance(20.0, 20, here, 21, &here, 1.0f, true);
    for (int i = 1; i <= 5; ++i) {
        track.advance(20.0 + 0.3 * i, 20, here, 22, &here, 1.0f, false);
        EXPECT_EQ(here.position, track.shown().position);
        EXPECT_EQ(here.facing, track.shown().facing);
        EXPECT_FALSE(track.moving());
    }
    // And with no newer state at all.
    track.advance(24.0, 20, here, 0, nullptr, 1.0f, false);
    EXPECT_EQ(here.position, track.shown().position);
    EXPECT_FALSE(track.moving());
    EXPECT_FALSE(track.extrapolated()) << "standing still is not carried on anywhere";
}

// The first state of a visit binds and builds every object: a second and
// more behind the loading screen (#275), and what the host sent meanwhile
// comes at once after it. The clock starts from the newest of that.
TEST(CoopPlayback, the_clock_starts_afresh_from_what_came_while_the_first_state_was_applied) {
    Clock clock;
    clock.arrival(100, 0.5);
    EXPECT_TRUE(clock.advance(1.0, 1.0, 100)) << "the first state shows at once";
    EXPECT_DOUBLE_EQ(100.0, clock.playhead());

    // Applying it took 1.4 s, none of it this client's time; then 42 states at once.
    for (uint32_t tick = 101; tick <= 142; ++tick) {
        clock.arrival(tick, 1.5);
    }
    clock.restart(142, 2.0, 100);
    EXPECT_DOUBLE_EQ(142.0 - static_cast<double>(kMinDelayTicks), clock.playhead());
    EXPECT_DOUBLE_EQ(clock.playhead(), clock.previous());
    EXPECT_FLOAT_EQ(kMinDelayTicks, clock.delay()) << "what came together says nothing of the link";
    EXPECT_FLOAT_EQ(0.0f, clock.lateness());
    EXPECT_EQ(0u, clock.snaps());

    // The stream goes on evenly: no catching up, no jump, nothing run past.
    double now = 2.0;
    for (uint32_t tick = 143; tick <= 202; ++tick) {
        clock.arrival(tick, now + 0.5);
        now += 1.0;
        EXPECT_FALSE(clock.advance(now, 1.0, tick)) << "tick " << tick;
        EXPECT_NEAR(1.0f, clock.rate(), 0.03f) << "tick " << tick;
        EXPECT_FALSE(clock.starving()) << "tick " << tick;
        EXPECT_LE(clock.playhead(), static_cast<double>(tick));
    }
    EXPECT_EQ(0u, clock.snaps());
    EXPECT_EQ(0u, clock.stalls());
    EXPECT_FLOAT_EQ(kMinDelayTicks, clock.delay());
    EXPECT_NEAR(static_cast<double>(kMinDelayTicks), clock.hostTime(now, 0.0) - clock.playhead(), 0.25);

    // Nothing newer than what is shown (the host holds its world): it stands there.
    Clock held;
    held.arrival(100, 0.5);
    held.advance(1.0, 1.0, 100);
    held.restart(100, 2.0, 100);
    EXPECT_DOUBLE_EQ(100.0, held.playhead());
}
