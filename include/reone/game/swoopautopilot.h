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

#include "minigame.h"

namespace reone {

namespace game {

/**
 * The harness swoop autopilot (`swoopauto`). It plays as a player would: it
 * reads what the race shows (the bike, its speed, the pads and obstacles
 * ahead) and writes only the player's keys into the input seam: the steering
 * and the shift key. It never changes the simulation.
 *
 * Shifting: the swoop runs OnFire (KotOR) or OnAccelerate (TSL) once per
 * press of the shift key. Each K1 gear accelerates more slowly than the one
 * below it and only raises the top speed, so the bike stays in a gear until
 * its speed stops rising at that gear's top, then shifts once.
 *
 * Steering: every tick it tries a set of steering plans over the next one and
 * a half seconds against the bike's lateral motion (the session's own
 * steering law) and takes the first step of the best: no obstacle hit, as
 * many accelerator pads as early as possible.
 */
class SwoopAutopilot {
public:
    /** What the caller knows about the race beyond the session. */
    struct Reading {
        bool replica {false};    // a co-op client's copy of the host's race: only positions and speed are live
        bool countingDown {false}; // the K1 countdown is running (a press then is a false start)
        bool tsl {false};
        float dt {1.0f / 30.0f}; // the time one call stands for
    };

    void reset();

    /** Writes this tick's steering and shift key into \p input. */
    void update(const MinigameSession &session, const Reading &reading, MinigameInput &input);

    /** Ticks the shift key stays down per press, and up after it. */
    static constexpr int kPressTicks = 3;
    static constexpr int kReleaseTicks = 3;
    /** A co-op client reads a speed steady this many ticks as the gear's top. */
    static constexpr int kSteadyTicks = 4;

private:
    int _shift {0};           // > 0: ticks the key is still down; < 0: ticks it is still up
    float _lastSpeed {-1.0f};
    int _steady {0};
    float _steer {0.0f};
    bool _hasLastX {false};
    float _lastX {0.0f};

    bool updateShift(const MinigameSession &session, const Reading &reading);
    float planSteer(const MinigameSession &session, float lateralVelocity, float dt, bool replica) const;
};

} // namespace game

} // namespace reone
