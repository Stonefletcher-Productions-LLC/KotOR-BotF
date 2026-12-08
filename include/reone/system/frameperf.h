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

#include <array>
#include <chrono>
#include <cstdint>
#include <string>

namespace reone {

/**
 * Frame-time instrumentation (eval/spec/p2_timing.md): per-frame phase times,
 * rolling frame-time statistics and a hitch log.
 *
 * Only the thread that calls beginFrame (the main thread) records; scopes and
 * counters on other threads are ignored, so worker-thread loads never charge
 * the frame. Phases may nest: Resource, Script and Shader time is inclusive in
 * whichever outer phase was running.
 */
namespace frameperf {

enum class Phase {
    Input,
    Sim,      // fixed ticks: Game::tick
    Present,  // per-frame presentation in Game::update
    Render,   // scene and GUI draw calls
    Swap,     // buffer swap: GPU wait and vsync
    Audio,
    Resource, // resource lookups that reached an archive or folder
    Script,   // script virtual machine runs
    Shader,   // shader program compiles and links
    // Parts of Sim, for the hitch breakdown.
    SimModule,    // module and area update: objects, actions, perception, triggers
    SimCombat,    // combat rounds
    SimEvents,    // due script events
    SimAnimation, // model animation and skeletons
    SimSave,      // a pending save written at the tick's stable point
    Coop,         // co-op session work (network poll, snapshots, steering); inclusive in Sim or Present when it runs there
    // Parts of Coop, for the hitch breakdown.
    CoopNet,  // the network poll and every message it handled (a module load a message starts included)
    CoopTick, // a client's tick: the host's state applied, gaits, prediction
    CoopBind, // a client giving a host object its local copy: a spawn and its first state; inclusive in CoopNet or CoopTick
    Pace,     // a deliberate wait: the frame rate of an unfocused co-op session
    Record,   // the co-op recorder's once-a-second line, built on the frame (a writer thread saves it)
    Count
};

constexpr int kPhaseCount = static_cast<int>(Phase::Count);

/** Frames longer than this are hitches: logged with their breakdown. */
constexpr float kHitchMilliseconds = 50.0f;

/** A named resource load and how long it took, for the hitch breakdown. */
struct NamedLoad {
    std::string name;
    float milliseconds {0.0f};
};

constexpr int kSlowestLoads = 3;

struct FrameRecord {
    uint64_t frame {0};
    float milliseconds {0.0f};
    int ticks {0};
    int resourceLoads {0};
    int scriptRuns {0};
    int shaderCompiles {0};
    int textureUploads {0}; // textures given pixels: the driver readies each on its first draw, in that frame's swap
    bool load {false}; // a synchronous module load or a movie start
    bool unfocused {false}; // the window was without focus
    std::array<float, kPhaseCount> phases {};
    std::array<NamedLoad, kSlowestLoads> slowestLoads {}; // outermost named loads, slowest first
};

const char *phaseName(Phase phase);

/** Starts a frame on the calling thread, which becomes the recording thread. */
void beginFrame(uint64_t frame);

/** Ends the frame; returns its record. Frames over the hitch threshold are logged. */
const FrameRecord &endFrame();

/** Marks the frame just ended as a load frame: kept out of the statistics. */
void markLastFrameLoad();

void addPhaseTime(Phase phase, float milliseconds);
void addTicks(int ticks);
void countResourceLoad();
void countScriptRun();
void countShaderCompile();
void countTextureUpload();
/** The frame runs without window focus: said on its hitch line and counted in the breakdown. */
void markUnfocused();
void noteLoad(const std::string &name, float milliseconds);

bool isRecordingThread();

/** Enters a phase on the recording thread; true when it is the outermost entry. */
bool enterPhase(Phase phase);
void leavePhase(Phase phase);

/**
 * RAII phase timer. Only the outermost scope of a phase is timed, so a model
 * load that loads its textures is counted once.
 */
class Scope {
public:
    explicit Scope(Phase phase, const std::string *name = nullptr) :
        _phase(phase),
        _name(name),
        _recording(isRecordingThread()) {
        if (_recording) {
            _outermost = enterPhase(phase);
            if (_outermost) {
                _start = std::chrono::steady_clock::now();
            }
        }
    }

    ~Scope() {
        if (!_recording) {
            return;
        }
        if (_outermost) {
            auto elapsed = std::chrono::steady_clock::now() - _start;
            float ms = std::chrono::duration<float, std::milli>(elapsed).count();
            addPhaseTime(_phase, ms);
            if (_name) {
                noteLoad(*_name, ms);
            }
        }
        leavePhase(_phase);
    }

    /** A resource scope that names what it loads. */
    Scope(Phase phase, const std::string &name) :
        Scope(phase, &name) {
    }

    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    Phase _phase;
    const std::string *_name;
    bool _recording;
    bool _outermost {false};
    std::chrono::steady_clock::time_point _start;
};

struct Stats {
    int frames {0};
    int loadFrames {0};
    float minMs {0.0f};
    float avgMs {0.0f};
    float p95Ms {0.0f};
    float p99Ms {0.0f};
    float maxMs {0.0f};
    int over20 {0};
    int over33 {0};
    int over50 {0};
    int hitches {0};
};

/** Statistics over the frames since the last window reset (load frames excluded). */
Stats windowStats();

/** Statistics over the whole session (load frames excluded). */
Stats sessionStats();

/** Starts a new statistics window. */
void resetWindow();

/**
 * One line of JSON with the window and session statistics and the hitches
 * recorded since the last call with consume = true (at most 32).
 */
std::string json(bool consumeHitches);

/** The mean and the longest time per frame of one quantity. */
struct MeanMax {
    float meanMs {0.0f};
    float maxMs {0.0f};
};

/**
 * Per-frame costs over the frames ended since the last call: the co-op
 * recorder's once-a-second breakdown. Load frames are counted, not averaged.
 * Its own window: the `perf` command's window is not reset by it.
 */
struct Breakdown {
    int frames {0};
    int loadFrames {0};
    int ticks {0};
    MeanMax frame;
    MeanMax sim;     // fixed ticks, co-op work in them included
    MeanMax coop;    // co-op session work, wherever it ran
    MeanMax present; // per-frame presentation in Game::update
    MeanMax render;  // scene, GUI and the off-screen frame copy; the swap excluded
    MeanMax swap;    // buffer swap: GPU wait and v-sync
    // Finer parts, for telling one cause of a long frame from another.
    MeanMax coopNet;   // network poll and message handling
    MeanMax coopTick;  // a client's tick: state apply, gaits, prediction
    MeanMax coopBind;  // a client binding or spawning the local copy of a host object
    MeanMax animation; // model animation and skeletons
    MeanMax resource;  // synchronous resource loads, wherever they ran
    MeanMax pace;      // the deliberate wait of an unfocused session
    int unfocusedFrames {0}; // frames run without window focus
    int textureUploads {0};  // textures given pixels
};

/** Returns the breakdown since the last call and starts a new one. */
Breakdown takeBreakdown();

/** Forgets everything (tests). */
void reset();

/** Percentile of a sorted sample, nearest rank; exposed for tests. */
float percentile(const float *sorted, int count, float p);

} // namespace frameperf

} // namespace reone
