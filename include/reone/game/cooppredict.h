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
 * (OwnAck). The guest steps its own creature with the same movement code the
 * host uses, keeps the inputs the host has not stepped yet, and on each host
 * state starts again from the host's pose and replays them (GuestPredictor).
 *
 * The keys go out in the frame they change (GuestInputs says from which
 * input tick), and the guest draws its creature one step ahead of the last
 * tick: between ticks N and N+1 it shows the step of tick N+1 in progress,
 * so a key shows in the frame it goes down.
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
    uint32_t reliableSeq {0}; // net::Steer.reliableSeq: the newest start or stop sent up to this one
};

/**
 * Host: which of a guest's steers to take (net::Steer.seq, .reliableSeq).
 * Starts, changes and stops go reliably, in order; keepalives unreliably,
 * and one can overtake a reliable steer sent before it (lost once and sent
 * again). Overtaking a stop and a start, it would resume the run under the
 * keys from before and step ticks the guest stood still: a steer is dropped
 * until the start or stop it names is in (Early), as a lost keepalive is.
 * Overtaking only a change it is taken: it carries all the keys. An older
 * seq than one taken is spent (Stale). So the timeline gets the steers in
 * seq order.
 */
class SteerOrder {
public:
    enum class Take {
        Yes,
        Stale, // older than one taken
        Early  // ahead of the start or stop before it
    };

    Take take(uint32_t seq, uint32_t reliableSeq);
    void reset();

    uint32_t newest() const { return _newest; }

private:
    bool _seen {false};
    uint32_t _newest {0};
    uint32_t _reliable {0}; // the newest start or stop in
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
    /**
     * One input tick of steering under `input` (moving), with the shared
     * movement code. Returns whether the step went into or out of something
     * that notices (a trigger, an encounter, an area of effect): the host
     * never takes such a step back, or the trigger's OnEnter runs again.
     */
    virtual bool step(const Input &input) = 0;
    /**
     * Whether a step taken from `from` to `to` goes into or out of something
     * that notices as things stand now: one created since it was taken (an
     * area of effect, a mine, a trigger) or moved onto it. Such a step is not
     * taken back either.
     */
    virtual bool crosses(const Pose &from, const Pose &to) const { return false; }
    /**
     * Whether its steps may be taken back at all. The host's own party
     * leader may not: its steps also wrote the party's trail.
     */
    virtual bool rewindable() const { return true; }
};

/** A Body made of three functions. */
class FunctionBody : public Body {
public:
    FunctionBody(std::function<Pose()> pose, std::function<void(const Pose &)> place, std::function<bool(const Input &)> step) :
        _pose(std::move(pose)), _place(std::move(place)), _step(std::move(step)) {
    }
    Pose pose() const override { return _pose(); }
    void place(const Pose &pose) override { _place(pose); }
    bool step(const Input &input) override { return _step(input); }
    bool crosses(const Pose &from, const Pose &to) const override { return _crosses && _crosses(from, to); }
    bool rewindable() const override { return _rewindable; }

    void setCrosses(std::function<bool(const Pose &, const Pose &)> crosses) { _crosses = std::move(crosses); }
    void setRewindable(bool rewindable) { _rewindable = rewindable; }

private:
    std::function<Pose()> _pose;
    std::function<void(const Pose &)> _place;
    std::function<bool(const Input &)> _step;
    std::function<bool(const Pose &, const Pose &)> _crosses;
    bool _rewindable {true};
};

/**
 * Host: the steering inputs of one guest, stepped in the guest's input-tick
 * order. An input arrives a one-way trip after the guest applied it; one that
 * arrives late (after the host already stepped its tick under the previous
 * input) rewinds the few steps it should have changed and steps them again,
 * when nothing else moved the creature meanwhile, so a stop or a turn lands
 * where it did on the guest. One that arrives early waits for its tick.
 *
 * The inputs come in seq order (SteerOrder drops the rest).
 *
 * The guest's ticks are not trusted: each step costs a host tick gone by
 * (`now`: the host's ticks, with the ones a frame hitch dropped), saved up
 * for at most kMaxCreditTicks while steering, so a guest whose ticks run
 * fast does not run its creature fast. Further behind the guest's newest
 * input than the saved ticks can pay for (a stall longer than them, ticks
 * that run fast), the host skips the ticks it cannot pay for, stepping
 * nothing: from then on it applies each key at its own tick again, where
 * the guest's prediction put it, rather than for good a second late.
 */
class HostSteerTimeline {
public:
    /** Steps the host can take back (about a quarter of a second at 30 ticks a second). */
    static constexpr int kMaxRewindTicks = 8;
    /** Inputs this many ticks ahead of the host (past the start margin) make it take two steps a tick until it catches up. */
    static constexpr uint32_t kCatchUpTicks = 4;
    /**
     * A start waits this many host ticks after the one it arrived in: the
     * inputs that follow it arrive up to that much later than it did and
     * still land on their ticks, with no rewind.
     */
    static constexpr uint32_t kStartMarginTicks = 2;
    /**
     * Host ticks gone by without a step are saved up to this many (two
     * seconds) while steering or timed out: after a stall the host catches
     * up that far, and skips the rest.
     */
    static constexpr uint32_t kMaxCreditTicks = 60;
    /**
     * Not steering, only this many (a start that came late, behind a lost
     * and resent packet): a guest that stood still for seconds does not get
     * to run at twice the speed for as long.
     */
    static constexpr uint32_t kIdleCreditTicks = kMaxRewindTicks + kStartMarginTicks;
    /**
     * Behind the guest's newest input by more than the saved ticks and this
     * many, the host skips ticks (the jitter of the inputs' arrival fits in it).
     */
    static constexpr uint32_t kSkipSlackTicks = kCatchUpTicks + kStartMarginTicks + kMaxRewindTicks;
    static constexpr size_t kMaxPending = 256;
    /** No input tick is taken as later than this (net::kMaxSteerTick): the cursor never wraps. */
    static constexpr uint32_t kMaxTick = 0x7FFFFFFFu;

    struct TickResult {
        int steps {0};   // steps taken (the creature moved under steering)
        int rewound {0}; // steps taken back for an input that arrived late
        int skipped {0}; // input ticks skipped unstepped: further behind than the saved ticks pay for
        bool held {false};
        bool stopped {false}; // a stop was reached this tick
        bool kept {false};    // a late input was not rewound past a step into or out of a trigger
        bool refused {false}; // a late input was not rewound at all: the creature leads the host's party
    };

    /**
     * A steering input, arriving at host time `now`, newer than the ones
     * before it (SteerOrder). Its tick is taken as no earlier than theirs,
     * nor than the host can take back.
     */
    void receive(const Input &input, uint64_t now);
    /** The same, at the time of the last tick. */
    void receive(const Input &input) { receive(input, _now); }
    /**
     * One host tick, at host time `now` (one more each tick, more after a
     * frame hitch dropped some). `allowed`: the host lets the creature move
     * now; when it does not, the inputs are spent without a step (the guest
     * sees Held).
     */
    TickResult tick(Body &body, bool allowed, uint64_t now);
    /** The same, one tick after the last. */
    TickResult tick(Body &body, bool allowed) { return tick(body, allowed, _now + 1); }
    /**
     * Ends the steering (a timeout, a refusal, another creature): what is
     * pending goes. The cursor stays: steering that starts again never steps
     * an input tick twice (a link that stalled past the host's timeout and
     * then delivered its backlog walked the stalled ticks over again).
     */
    void stop();
    /**
     * The guest's updates stopped coming (the host's timeout): stop(), but
     * steering that goes on within kMaxCreditTicks steps the ticks in between
     * under the keys held before. The guest's changes go reliably and a
     * keepalive is taken only once the reliable steer before it is in
     * (SteerOrder), so it held those keys meanwhile.
     */
    void timeout();
    void reset();

    bool active() const { return _active; }
    bool busy() const { return _active || !_pending.empty(); }
    /** Whether ticking now can still drive movement (false when idle with only stops pending, or stopping immediately at `_cursor`). */
    bool hasMovingInput() const;
    uint32_t ackSeq() const { return _ackSeq; }
    uint32_t ackTick() const { return _ackTick; }
    uint32_t cursor() const { return _cursor; }
    const Input &current() const { return _current; }
    size_t pending() const { return _pending.size(); }

private:
    struct Pending {
        Input input;
        uint64_t at {0}; // host time it arrived
    };

    struct Stepped {
        uint32_t tick {0};
        Input input; // stepped under
        bool crossed {false};
        Pose before;
        Pose after;
    };

    bool _active {false};
    bool _resumable {false}; // stopped by the host (a timeout, a refusal), not by the guest's stop
    bool _timedOut {false};  // stopped by timeout(): the keys held then (_held) go on
    bool _untimed {false};   // started by an input with no tick (a tool, a test): one step a call, no credit
    Input _held;
    uint32_t _cursor {0};    // the next input tick to step
    Input _current;
    std::deque<Pending> _pending;
    std::deque<Stepped> _ring;
    uint32_t _ackSeq {0};
    uint32_t _ackTick {0};
    uint64_t _now {0};
    uint32_t _lastTick {0}; // of the newest input received
    bool _clockStarted {false};
    uint64_t _creditNow {0};
    uint32_t _credit {0}; // host ticks gone by and not yet stepped (at most kMaxCreditTicks)

    void advanceClock(uint64_t now);
    /** Over kMaxPending: the oldest moving input that is not the newest goes, never a stop. */
    void trim();
    /** The input in force from now, unless it is older (by seq) than the one in force. */
    void take(const Input &input);
    /** Further behind the newest input than the saved ticks pay for: those ticks go unstepped. */
    void skip(TickResult &result);
    /** Takes back the steps a late input should have changed (none past one that crossed something). */
    void rewind(Body &body, TickResult &result);
};

/**
 * Guest: which input tick each steering input applies from. Sent between
 * ticks N and N+1, it applies from N+1, whose step is drawn in progress:
 * a start shows in this frame. While a step is already drawn in progress
 * (the keys were down), it applies from N+2: the step finishes as drawn, so
 * a stop, a turn or a run to a walk never takes back what was shown. The
 * ticks never go down, so the host meets them in order.
 */
class GuestInputs {
public:
    /** Sets `input.tick` for an input sent between ticks `inputTick` and `inputTick` + 1, and keeps it. */
    void schedule(Input &input, uint32_t inputTick);
    /** The input in force at `tick`. */
    Input at(uint32_t tick) const;
    /** The last input sent (in force once its tick comes). */
    Input latest() const;
    /** Forgets the inputs before the one in force at `tick`. */
    void advance(uint32_t tick);
    void reset();

private:
    Input _base; // in force before the first one kept
    std::deque<Input> _inputs;
    uint32_t _lastTick {0};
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
    /** A correction fades out no faster than this, m/s. */
    static constexpr float kMaxCorrectionSpeed = 6.0f;
    /**
     * The host covered less than this share of what this side covered, and
     * of a walk over the same ticks, both states under steering: blocked
     * there. (A host walking where this side runs, a lost change, is not.)
     */
    static constexpr float kBlockedShare = 0.5f;
    /** Covered at least this far before a shortfall counts as blocked. */
    static constexpr float kBlockedMinimum = 0.05f;
    /** Ticks after a stop the host has to confirm it before the host's pose is taken anyway. */
    static constexpr int kSettleTicks = 30;
    static constexpr size_t kMaxHistory = 150;
    /**
     * Input ticks of host states passed over for an older input before one
     * is taken anyway: the host rewinds HostSteerTimeline::kMaxRewindTicks
     * at most, and holds a start kStartMarginTicks. Ticks, not states: the
     * host may send fewer states than ticks.
     */
    static constexpr uint32_t kMaxWaitTicks = HostSteerTimeline::kMaxRewindTicks + HostSteerTimeline::kStartMarginTicks;
    /**
     * No host state for this many ticks (a stalled link): the prediction
     * holds and hands back. The host steps a stalled run on until its
     * timeout and then catches up kMaxCreditTicks at most, skipping the
     * rest: predicted further, it would be pulled back metres.
     */
    static constexpr uint32_t kStallTicks = HostSteerTimeline::kMaxCreditTicks + HostSteerTimeline::kSkipSlackTicks / 2;
    /** At most this many ticks the host is ahead are stepped on taking over from it. */
    static constexpr uint32_t kResumeMaxTicks = 30;
    /** Taking over (resume), a difference up to this fades rather than jumps. */
    static constexpr float kResumeSmoothDistance = 2.0f * kSnapDistance;

    /**
     * One guest tick, before the reconcile. `input` is the steering in force
     * at this input tick (GuestInputs::at). `allowed` false (a scene, a
     * pause, a module change: `why`) ends the prediction at `host`.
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
    /**
     * After the tick (and its reconcile): the step of the next tick under
     * `next` (the input in force then), drawn in progress until that tick
     * takes it for real; it faces the way `latest` (the last input sent)
     * says. The body is left where it was. `shown`: where the creature is
     * drawn now without the prediction (the host's states between ticks);
     * a start from there is smoothed.
     */
    void lookAhead(Body &body, const Input &next, const Input &latest, bool allowed, const glm::vec3 &shown);
    /**
     * A new input between ticks, `alpha` through the tick: the step drawn in
     * progress again, the difference to what was drawn this frame smoothed
     * out, so a start shows in this frame without a pop.
     */
    void retarget(Body &body, const Input &next, const Input &latest, bool allowed, float alpha, const glm::vec3 &shown);
    /** Whether the creature is drawn from the prediction (drawn()). */
    bool drawing() const { return _active || _ahead; }
    /** Where to draw it, `alpha` through the tick: the step in progress plus the correction still shown. */
    Pose drawn(float alpha) const;

    bool active() const { return _active; }
    bool blocked() const { return _blocked; }
    const std::string &why() const { return _why; }
    /** The predicted pose at the end of the previous tick and of this one. */
    const Pose &previous() const { return _previous; }
    const Pose &current() const { return _current; }
    /** The pose the step in progress ends at (lookAhead). */
    const Pose &next() const { return _next; }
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
        glm::vec3 delta {0.0f}; // displacement this side stepped
        float moved {0.0f};     // how far this side stepped it
        float nominal {0.0f};   // how far a step at the host's speed goes
    };

    bool _active {false};
    bool _ahead {false};   // not active yet, but a start's first step is drawn in progress
    bool _handBack {false}; // ended smoothed this tick: lookAhead moves the offset onto the drawn states
    glm::vec3 _handBackFrom {0.0f};
    bool _held {false};    // the host holds it: no prediction until it steps again or the keys go
    bool _blocked {false}; // the host stands still where this side would walk on
    bool _stopping {false};
    uint32_t _stopTick {0};
    uint32_t _stopSeq {0};
    int _settle {0};
    int _waits {0};
    uint32_t _waitFrom {0}; // the input tick of the first host state passed over
    uint32_t _waitFromHere {0}; // this side's input tick then
    std::deque<Entry> _history;
    bool _haveAck {false};
    AckState _ackState {AckState::Idle};
    bool _ackSteering {false}; // the last host state taken was stepped under steering
    uint32_t _ackTick {0};
    Pose _ackPose;
    float _runSpeed {0.0f};
    float _walkSpeed {0.0f};
    bool _haveSpeeds {false};
    float _tickSeconds {1.0f / 30.0f};
    Pose _previous;
    Pose _current;
    Pose _base; // the step in progress starts here (current(), or the body before a start)
    Pose _next; // and ends here
    float _facing {0.0f}; // the facing drawn
    glm::vec3 _offset {0.0f};
    glm::vec3 _offsetPrevious {0.0f};
    float _smoothLeft {0.0f};
    std::string _why {"idle"};
    uint64_t _whyChanges {0};
    float _lastError {0.0f};
    PredictStats _stats;

    void setWhy(const char *why);
    void resume(Body &body, const Input &input);
    /** The step in progress under `next` (lookAhead without the smoothing). */
    void project(Body &body, const Input &next, const Input &latest, bool allowed);
    void addOffset(const glm::vec3 &offset);
};

/**
 * Guest: holds the prediction through a stalled link (no newer host state
 * for GuestPredictor::kStallTicks) and through the host's catch-up after it,
 * until the host's states are about as far behind this side's ticks as they
 * were before (or for kStallTicks after they come again, at most). Held,
 * the creature is handed back to the host's states: the host skips what it
 * cannot catch up (HostSteerTimeline), so a prediction carried on blind was
 * pulled back further the longer the stall.
 */
class StallHold {
public:
    /**
     * Each client tick: this side's input tick, whether a newer host state
     * came since the last call, the newest one's OwnAck::tick, the input
     * ticks gone by since the last call (a frame hitch drops some), and
     * whether this side is steering. A gap in the host's states while this
     * side stood still holds nothing: there is no prediction to pull back.
     * (The session resets it while the host's movie plays, the world is
     * paused or this side is not in the game.)
     */
    void tick(uint32_t here, bool arrived, uint32_t ackTick, uint32_t elapsed = 1, bool steering = true);
    bool holding() const { return _holding; }
    void reset() { *this = StallHold(); }

private:
    bool _any {false};    // a host state came at all
    uint32_t _since {0};  // ticks since the newest came
    uint32_t _lag {0};    // how far its tick was behind this side's, while the link ran
    bool _holding {false};
    uint32_t _again {0};  // ticks held since states came again
    bool _steered {false}; // this side steered since the newest state came
};

} // namespace cooppredict

} // namespace game

} // namespace reone
