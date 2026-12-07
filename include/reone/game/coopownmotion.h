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

#pragma once

#include <cstdint>
#include <deque>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace reone {

namespace game {

// Guest's own movement (v0.2.14 playtest): how a co-op guest draws the
// creature its keys steer on the host, and when those keys go out. Pure:
// no Game, no network, so the tests drive it with a fake clock. The host
// stays authoritative; nothing here moves the creature in the world.
//
// Self-contained on purpose: full client-side prediction with
// reconciliation is to replace CoopOwnMotion as a whole.

// Steering sends

/** A direction change smaller than this rides on the next keepalive. */
constexpr float kSteerFacingStep = 0.035f; // about 2 degrees
/**
 * Changes go out at once, but no more often than this: under the host's
 * kMaxSteersPerSecond (40), so none is dropped there.
 */
constexpr float kSteerMinInterval = 1.0f / 30.0f;
/** A held direction repeats this often (the host stops after kSteerTimeoutSeconds without one). */
constexpr float kSteerKeepalive = 0.1f;

struct SteerSendInput {
    bool steering {false};   // a moving Steer is out: the host is moving the creature
    bool keys {false};       // movement keys held with a creature to drive
    float facing {0.0f};     // the direction the keys ask for now
    bool run {true};
    float sentFacing {0.0f}; // the direction last sent
    bool sentRun {true};
    float sinceSent {0.0f};  // seconds since the last Steer went out
};

enum class SteerSend {
    None,
    Start,    // keys down: reliable
    Stop,     // keys up: reliable
    Change,   // a new direction or gait
    Keepalive // the same again
};

/** What to send this frame (at most one Steer a frame). */
SteerSend coopSteerSendDue(const SteerSendInput &input);

// Drawing the own creature

/**
 * Draws the guest's own creature from the host's states of it.
 *
 * The states arrive about one a host tick, but unevenly: with arrival
 * jitter one client tick gets none and the next two. Drawn at the newest
 * state each tick (as before), the creature moved in 0x/2x steps. Here the
 * states are played from a small adaptive buffer instead (one to two ticks,
 * set by the measured spread of arrivals) and interpolated at a render
 * clock that runs at the tick rate, so each tick moves it the same.
 *
 * On top of that, while the keys are held, a short drawn-only look-ahead
 * (the lead) makes up for the round trip and the buffer. When the keys
 * come up the drawn point holds while the delayed states catch up with it,
 * instead of easing back on a timer (which showed as a small pull-back).
 *
 * A jump between two states of more than kSnapDistance (a teleport, a
 * jump to another area spot) shows at once.
 */
class CoopOwnMotion {
public:
    static constexpr float kSnapDistance = 2.0f;
    static constexpr float kMinDelayTicks = 1.0f;
    static constexpr float kMaxDelayTicks = 2.0f;
    /** The render clock snaps to its target when further off than this (ticks). */
    static constexpr float kClockSnapTicks = 4.0f;
    /** The render clock runs at most this much fast or slow to reach its target. */
    static constexpr float kClockTrim = 0.1f;
    /** Client ticks of arrivals the spread is measured over. */
    static constexpr int kArrivalWindow = 60;
    /** Seconds the lead takes to follow the keys (as the earlier prediction). */
    static constexpr float kLeadEase = 0.08f;
    /** Seconds an overshot lead takes to go once the states have stopped. */
    static constexpr float kLeadSettle = 0.15f;
    static constexpr float kMaxLead = 1.0f;

    struct Pose {
        glm::vec3 position {0.0f};
        float facing {0.0f};
    };

    /** Forget everything: another creature, another module. */
    void reset();

    /** Show the newest state on the next tick, then ease back to the delay (taking over from it). */
    void restart() { _snapPending = true; }

    /** A host state of the creature, as received (older than what is played: ignored). */
    void addState(uint32_t hostTick, const glm::vec3 &position, float facing);

    /**
     * One client tick. \p steering: the keys are held; \p leadTarget: the
     * look-ahead they ask for (zero when blocked). Moves the drawn pose from
     * previous() to current().
     */
    void tick(float tickSeconds, bool steering, const glm::vec2 &leadTarget);

    bool valid() const { return _valid; }
    /** The drawn pose at the start of this tick and at its end; drawn between by the tick's alpha. */
    const Pose &previous() const { return _previous; }
    const Pose &current() const { return _current; }
    Pose at(float alpha) const;

    /** The base (no lead) at the end of this tick. */
    const glm::vec3 &base() const { return _base; }
    const glm::vec2 &lead() const { return _lead; }
    /** How far behind the newest state the render clock aims to run, in host ticks. */
    float delayTicks() const { return _delay; }
    /** Whether the drawn pose differs from the newest state (it is still catching up). */
    bool settled() const;
    uint32_t newestTick() const { return _states.empty() ? 0 : _states.back().tick; }

    // Diagnostics, cumulative
    uint32_t statesThisTick() const { return _statesThisTick; }
    uint64_t snaps() const { return _snaps; }
    uint64_t starvedTicks() const { return _starved; }
    /** On the last tick: how far the drawn point moved back along the lead after the keys came up. */
    float pullBack() const { return _pullBack; }

private:
    struct State {
        uint32_t tick {0};
        glm::vec3 position {0.0f};
        float facing {0.0f};
    };

    std::deque<State> _states;
    bool _valid {false};
    bool _snapPending {false};
    double _renderTick {0.0};
    uint32_t _localTick {0};
    std::deque<int64_t> _offsets; // newest host tick minus local tick, per client tick
    float _delay {kMinDelayTicks};
    glm::vec3 _base {0.0f};
    glm::vec2 _lead {0.0f};
    int _stillTicks {0};
    Pose _previous;
    Pose _current;
    uint32_t _statesThisTick {0};
    uint32_t _statesPending {0};
    uint64_t _snaps {0};
    uint64_t _starved {0};
    float _pullBack {0.0f};

    Pose sample(double renderTick) const;
};

} // namespace game

} // namespace reone
