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
#include <functional>
#include <string>

#include <glm/vec3.hpp>

namespace reone {

namespace game {

/**
 * Client-side prediction of a guest's own steered creature, with the host
 * reconciling it (protocol 28).
 *
 * The guest numbers its simulation ticks (the input tick). Each Steer says
 * from which input tick it applies. The host steps the guest's creature once
 * per input tick, in input-tick order (HostSteerTimeline), and tells the
 * guest, in each snapshot, the newest input tick and seq it has stepped
 * (OwnAck). The guest steps its own creature the moment its keys change,
 * with the same movement code the host uses, keeps the inputs the host has
 * not stepped yet, and on each host state starts again from the host's pose
 * and replays them (GuestPredictor).
 *
 * Nothing here knows about the engine: the creature is a Body, so the same
 * code runs against a fake world in the tests.
 */
namespace cooppredict {

struct Pose {
    glm::vec3 position {0.0f};
    float facing {0.0f};
};

/** One steering input (net::Steer): it holds from `tick` until the next one. */
struct Input {
    uint32_t seq {0};
    uint32_t tick {0}; // the guest's input tick it applies from
    bool moving {false};
    float facing {0.0f}; // radians, direction (-sin, cos)
    bool run {true};
};

/** How the host's steering of a guest's creature stands (sent in OwnAck). */
enum class AckState : uint8_t {
    Idle = 0,     // not steering
    Steering = 1, // the host stepped it under the guest's keys
    Held = 2      // the host holds it (a scene, a stun, an action in progress, paralysis): the host owns its movement
};

const char *ackStateName(AckState state);

/** The host's word on the guest's own creature, at one snapshot tick. */
struct OwnAck {
    uint32_t seq {0};  // the newest steering input the host has applied
    uint32_t tick {0}; // the newest input tick the host has stepped (or stopped at)
    AckState state {AckState::Idle};
    float runSpeed {0.0f};  // m/s a run step covers (the walk speed when it may not run)
    float walkSpeed {0.0f}; // m/s a walk step covers
    Pose pose;              // where the host has it at that snapshot
};

/** The creature, as the prediction sees it. */
class Body {
public:
    virtual ~Body() = default;
    virtual Pose pose() const = 0;
    /** Put it there (a reset or a rewind), no collision. */
    virtual void place(const Pose &pose) = 0;
    /** One input tick of steering under `input` (moving), with the shared movement code. */
    virtual void step(const Input &input) = 0;
};

/** A Body made of three functions. */
class FunctionBody : public Body {
public:
    FunctionBody(std::function<Pose()> pose, std::function<void(const Pose &)> place, std::function<void(const Input &)> step) :
        _pose(std::move(pose)), _place(std::move(place)), _step(std::move(step)) {
    }
    Pose pose() const override { return _pose(); }
    void place(const Pose &pose) override { _place(pose); }
    void step(const Input &input) override { _step(input); }

private:
    std::function<Pose()> _pose;
    std::function<void(const Pose &)> _place;
    std::function<void(const Input &)> _step;
};

/**
 * Host: the steering inputs of one guest, stepped in the guest's input-tick
 * order. An input arrives a one-way trip after the guest applied it; one that
 * arrives late (after the host already stepped its tick under the previous
 * input) rewinds the few steps it should have changed and steps them again,
 * when nothing else moved the creature meanwhile, so a stop or a turn lands
 * where it did on the guest. One that arrives early waits for its tick.
 */
class HostSteerTimeline {
public:
    /** Steps the host can take back (about a quarter of a second at 30 ticks a second). */
    static constexpr int kMaxRewindTicks = 8;
    /** Inputs this many ticks ahead of the host make it take two steps a tick until it catches up. */
    static constexpr uint32_t kCatchUpTicks = 4;
    static constexpr size_t kMaxPending = 64;

    struct TickResult {
        int steps {0};   // steps taken (the creature moved under steering)
        int rewound {0}; // steps taken back for an input that arrived late
        bool held {false};
        bool stopped {false}; // a stop was reached this tick
    };

    /** A newer steering input (the caller drops stale seqs). */
    void receive(const Input &input);
    /**
     * One host tick. `allowed`: the host lets the creature move now; when it
     * does not, the inputs are spent without a step (the guest sees Held).
     */
    TickResult tick(Body &body, bool allowed);
    /** Ends the steering (a timeout, a refusal, another creature): what is pending goes. */
    void stop();
    void reset();

    bool active() const { return _active; }
    bool busy() const { return _active || !_pending.empty(); }
    uint32_t ackSeq() const { return _ackSeq; }
    uint32_t ackTick() const { return _ackTick; }
    uint32_t cursor() const { return _cursor; }
    const Input &current() const { return _current; }
    size_t pending() const { return _pending.size(); }

private:
    struct Stepped {
        uint32_t tick {0};
        Pose before;
        Pose after;
    };

    bool _active {false};
    uint32_t _cursor {0}; // the next input tick to step
    Input _current;
    std::deque<Input> _pending;
    std::deque<Stepped> _ring;
    uint32_t _ackSeq {0};
    uint32_t _ackTick {0};

    bool rewindable(uint32_t tick, const Body &body) const;
};

/** What a reconcile did. */
enum class Reconciled {
    None,      // nothing to reconcile (not predicting)
    Waiting,   // the host stepped that tick with an older input than this side's; it takes it back when that arrives
    Kept,      // the replay landed within kKeepDistance: nothing visible changes
    Corrected, // a small difference, smoothed out over kSmoothSeconds
    Snapped    // a large one (a teleport, a jump): shown at once
};

struct PredictStats {
    uint64_t reconciles {0};
    uint64_t kept {0};
    uint64_t corrections {0};
    uint64_t snaps {0};
    uint64_t replayed {0}; // inputs replayed in all
    uint64_t waited {0};   // host states passed over: stepped with an input older than this side's
    uint64_t blocked {0};  // times the host turned out to be blocked where this side was not
    uint64_t starts {0};
    uint64_t ends {0};
    double correctionSum {0.0}; // metres
    float correctionMax {0.0f};
};

/**
 * Guest: its own creature, stepped locally as its keys go, put right by the
 * host's states.
 */
class GuestPredictor {
public:
    /** A replay that lands this close to the shown pose changes nothing. */
    static constexpr float kKeepDistance = 0.07f;
    /** A correction larger than this is shown at once. */
    static constexpr float kSnapDistance = 2.0f;
    static constexpr float kSmoothSeconds = 0.1f;
    /** The host covered less than this share of what this side covered: blocked there. */
    static constexpr float kBlockedShare = 0.5f;
    /** Covered at least this far before a shortfall counts as blocked. */
    static constexpr float kBlockedMinimum = 0.05f;
    /** Ticks after a stop the host has to confirm it before the host's pose is taken anyway. */
    static constexpr int kSettleTicks = 30;
    static constexpr size_t kMaxHistory = 150;
    /**
     * Host states in a row passed over for an older input before one is taken
     * anyway (the host rewinds HostSteerTimeline::kMaxRewindTicks at most).
     */
    static constexpr int kMaxWaits = 10;

    /**
     * One guest tick, before the reconcile. `input` is the steering in force
     * (the last one sent: moving or a stop). `allowed` false (a scene, a
     * pause, a module change: `why`) ends the prediction at `host`, shown at once.
     */
    void tick(Body &body, const Input &input, bool allowed, const char *why, const Pose &host);
    /** A newer host state of the own creature. */
    Reconciled reconcile(Body &body, const OwnAck &ack);
    /** Ends the prediction at `host` (smoothed unless `snap`). */
    void end(Body &body, const Pose &host, bool snap, const char *why);
    /** Forgets everything (another creature, another module visit); the creature is left where it is. */
    void reset(const char *why);
    /** Start of each tick: the correction shown fades out over kSmoothSeconds. */
    void advance(float dt);

    bool active() const { return _active; }
    bool blocked() const { return _blocked; }
    const std::string &why() const { return _why; }
    /** Where the prediction showed the creature at the end of the previous tick and of this one. */
    const Pose &previous() const { return _previous; }
    const Pose &current() const { return _current; }
    /** The correction still shown, at `alpha` through the tick. */
    glm::vec3 offset(float alpha) const;
    bool smoothing() const { return _offset != glm::vec3(0.0f) || _offsetPrevious != glm::vec3(0.0f); }
    size_t unacknowledged() const { return _history.size(); }
    float runSpeed() const { return _runSpeed; }
    float walkSpeed() const { return _walkSpeed; }
    bool haveSpeeds() const { return _haveSpeeds; }
    const PredictStats &stats() const { return _stats; }
    uint64_t whyChanges() const { return _whyChanges; }
    /** How far the last reconcile's replay landed from where the creature was shown. */
    float lastError() const { return _lastError; }

private:
    struct Entry {
        Input input;
        float moved {0.0f};   // how far this side stepped it
        float nominal {0.0f}; // how far a step at the host's speed goes
    };

    bool _active {false};
    bool _held {false};    // the host holds it: no prediction until it steps again or the keys go
    bool _blocked {false}; // the host stands still where this side would walk on
    bool _stopping {false};
    uint32_t _stopTick {0};
    uint32_t _stopSeq {0};
    int _settle {0};
    int _waits {0};
    std::deque<Entry> _history;
    bool _haveAck {false};
    uint32_t _ackTick {0};
    Pose _ackPose;
    float _runSpeed {0.0f};
    float _walkSpeed {0.0f};
    bool _haveSpeeds {false};
    float _tickSeconds {1.0f / 30.0f};
    Pose _previous;
    Pose _current;
    glm::vec3 _offset {0.0f};
    glm::vec3 _offsetPrevious {0.0f};
    float _smoothLeft {0.0f};
    std::string _why {"idle"};
    uint64_t _whyChanges {0};
    float _lastError {0.0f};
    PredictStats _stats;

    void setWhy(const char *why);
    void addOffset(const glm::vec3 &offset);
};

} // namespace cooppredict

} // namespace game

} // namespace reone
