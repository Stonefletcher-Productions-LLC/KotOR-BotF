/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>

#include <glm/glm.hpp>

namespace reone {

namespace game {

/**
 * How a co-op guest plays the host's states back (coopsession.cpp,
 * clientTick and present): a clock that runs a little behind the host and
 * a track per creature that says where it is drawn at the clock's time.
 *
 * No game state in here: times are host ticks (a thirtieth of a second),
 * as fractions, and positions are the host's.
 *
 * The clock holds the picture a target delay behind the host's time as the
 * arrivals show it. The delay follows how late snapshots have come lately;
 * the clock runs a little faster or slower to reach it and jumps only over
 * a large gap. With no newer state to show it runs on past the newest one
 * for a moment, slowing to a stop, and the tracks carry each creature on
 * at its last speed for that long.
 */
namespace coopplayback {

/** The delay behind the host's time, in ticks: never less, never more. */
constexpr float kMinDelayTicks = 2.0f;
constexpr float kMaxDelayTicks = 8.0f;
/** The delay is this much more than the lateness below. */
constexpr float kDelayMarginTicks = 1.5f;
/** Of the arrivals of the last kLatenessWindowTicks, this share came no later than the lateness the delay covers. */
constexpr float kLatenessPercentile = 0.9f;
constexpr double kLatenessWindowTicks = 60.0;
/** The quickest arrival of this long is "on time": lateness is counted from it. */
constexpr double kBaseWindowTicks = 30.0;
/** No arrival for this long is a stalled link (or an idle host), not jitter. */
constexpr double kStallArrivalTicks = 15.0;
/** What arrives this long after a stall is the link's backlog: it says nothing of its jitter. */
constexpr double kBurstSettleTicks = 6.0;
/**
 * A host whose ticks run slower than this share of a tick of this client's
 * time, over both halves of the lateness window when that spans at least
 * kHostRateSpanTicks, cannot keep its thirty ticks a second: its time is
 * read at the pace seen (not below kMinHostRate), so the playhead does not
 * run into the newest state all the time. One hitch slows only one half.
 */
constexpr double kSlowHostRate = 0.97;
constexpr double kMinHostRate = 0.25;
constexpr double kHostRateSpanTicks = 30.0;
/** The clock's speed changes by this share for each tick it is off its target, up to kMaxRateAdjust. */
constexpr float kRateGain = 0.03f;
constexpr float kMaxRateAdjust = 0.15f;
/** Further behind its target than this the clock jumps instead of catching up. */
constexpr float kSnapTicks = 12.0f;
/**
 * With nothing newer to show the clock runs on for this long, slowing down
 * evenly to a stop: it gets half as far past the newest state.
 */
constexpr float kExtrapolateTicks = 9.0f;
constexpr float kMaxOverrunTicks = kExtrapolateTicks * 0.5f;
/** A creature moved further than this per tick between two states jumped (15 m/s): it is not drawn on the way. */
constexpr float kTeleportMetresPerTick = 0.5f;
/** A guess that proved wrong by less than this is blended out, by more it is put right at once. */
constexpr float kCorrectionSnapDistance = 1.5f;
/** The blend's time constant, in ticks (a tenth of a second). */
constexpr float kCorrectionTicks = 3.0f;

class Clock {
public:
    /** A new module visit: nothing known of the link or of the host's time. */
    void reset();

    /** The state of host tick \p tick, newer than any before, arrived at \p now (this client's time, in ticks). */
    void arrival(uint32_t tick, double now);

    /** Show \p tick now: the first state of a visit, a movie. */
    void snapTo(double tick);

    /**
     * The host's time is read afresh: it is at \p tick at \p now, and what
     * arrived before says nothing of the link (the first state of a visit
     * took a second to apply, and a second of states came at once after it).
     * The playhead goes to the least delay behind, not before \p shown.
     */
    void restart(uint32_t tick, double now, uint32_t shown);

    /**
     * \p dt ticks of this client's time have passed, up to \p now; \p newest
     * is the newest host tick held. \p runOn: with nothing newer to show the
     * playhead may pass the newest state for a moment (not while the host is
     * known to hold its world: a pause, a movie). True when the playhead jumped.
     */
    bool advance(double now, double dt, uint32_t newest, bool runOn = true);

    /** The host time shown at the end of this tick and of the one before. */
    double playhead() const { return _playhead; }
    double previous() const { return _previous; }
    /** The host time shown \p alpha of the way through the tick. */
    double at(float alpha) const { return _previous + (_playhead - _previous) * static_cast<double>(alpha); }

    bool started() const { return _started; }
    /** The delay aimed for, in ticks. */
    float delay() const { return _delay; }
    /** The lateness it covers, in ticks. */
    float lateness() const { return _lateness; }
    /** How fast the playhead ran last tick: 1 is the host's own pace. */
    float rate() const { return _rate; }
    /** Past the newest state now, with nothing newer to show. */
    bool starving() const { return _starved > 0.0; }
    /** The host's time now as the arrivals show it; \p fallback with none yet. */
    double hostTime(double now, double fallback) const { return _haveBase ? (now - _base) * _hostRate : fallback; }
    /** The host's ticks per tick of this client's time: 1, or less for a host that runs slow. */
    double hostRate() const { return _hostRate; }

    uint64_t snaps() const { return _snaps; }
    uint64_t stalls() const { return _stalls; }
    double starvedTicks() const { return _starvedTotal; }

private:
    struct Arrival {
        double at {0.0};   // this client's time
        double tick {0.0}; // the host tick it carried
        bool backlog {false};
    };

    void refresh(double now);

    std::deque<Arrival> _arrivals;
    bool _haveBase {false};
    double _base {0.0}; // this client's time at the host's tick 0, by the quickest arrival
    double _hostRate {1.0};
    bool _arrived {false};
    double _lastArrival {0.0};
    uint32_t _lastArrivalTick {0};
    double _backlogUntil {0.0};
    float _lateness {0.0f};
    float _delay {kMinDelayTicks};
    bool _started {false};
    double _playhead {0.0};
    double _previous {0.0};
    double _starved {0.0};
    float _rate {1.0f};
    uint64_t _snaps {0};
    uint64_t _stalls {0};
    double _starvedTotal {0.0};
};

struct Pose {
    glm::vec3 position {0.0f};
    float facing {0.0f};
};

/** \p alpha of the way from one facing to the other, the short way round. */
float lerpFacing(float from, float to, float alpha);

/** Where one creature of the host's is drawn. */
class Track {
public:
    void reset() { *this = Track(); }
    bool valid() const { return _valid; }

    /**
     * One tick of this client. \p applied is the creature's pose in the
     * newest state at or before the playhead, the state of host tick
     * \p appliedTick; \p next its pose in the first state after the
     * playhead, of \p nextTick, or null with none held. \p clockSnapped:
     * the playhead jumped this tick.
     */
    void advance(double playhead, uint32_t appliedTick, const Pose &applied, uint32_t nextTick, const Pose *next, float dt,
                 bool clockSnapped);

    /** Drawn at the end of this tick and of the one before, and \p alpha of the way between. */
    const Pose &shown() const { return _shown; }
    const Pose &previous() const { return _previous; }
    Pose at(float alpha) const;

    /** Drawn somewhere else than a tick ago. */
    bool moving() const { return _previous.position != _shown.position || _previous.facing != _shown.facing; }
    /** How far the host moves it per tick where it is drawn now, in metres over the ground. */
    float hostStep() const { return _hostStep; }
    /** Carried on at its last speed: no newer state says where it is. */
    bool extrapolated() const { return _extrapolated && _overrun > 0.0f && _velocity != glm::vec3(0.0f); }
    /** Put where the host has it at once this tick: a jump, or a guess too far out. */
    bool jumped() const { return _jumped; }
    /** What is left to blend out of a guess that proved wrong, in metres. */
    float correction() const { return glm::length(_offset); }

private:
    glm::vec3 carriedOn(double playhead, float &overrun) const;

    bool _valid {false};
    uint32_t _sampleTick {0};
    Pose _sample;                // the host's pose at _sampleTick
    glm::vec3 _velocity {0.0f};  // per tick, over the states that led there
    glm::vec3 _offset {0.0f};    // drawn this far from the host's line while a wrong guess blends out
    Pose _shown;
    Pose _previous;
    float _hostStep {0.0f};
    float _overrun {0.0f};
    bool _extrapolated {false};
    bool _jumped {false};
};

} // namespace coopplayback

} // namespace game

} // namespace reone
