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

namespace reone {

namespace game {

/**
 * Keeps a co-op guest's loading screen up from the end of its module load
 * until the host's first state is in.
 *
 * The first state of a visit binds every object the host has to a local one
 * and builds the ones this install's module does not hold: the party, the
 * guests' characters, whatever the host spawned. Their templates, models and
 * textures load there. Applied after the loading screen had gone, that was
 * the first thing the player saw of each area: a frame of 1.3 to 1.5 s
 * (playtest 2026-12-06). Behind the loading screen it is part of the load.
 *
 * The hold ends by itself after kMaxSeconds, so a host that sends nothing
 * (it left, the link dropped) cannot leave the guest on the loading screen.
 */
class CoopArrivalHold {
public:
    /** No state within this long of the load's end: the world is shown as loaded. */
    static constexpr double kMaxSeconds = 5.0;

    /** The module load of a co-op guest ended at \p now (seconds, any steady clock). */
    void begin(double now) {
        _held = true;
        _since = now;
    }

    bool held() const {
        return _held;
    }

    /**
     * Asked every frame. True once, on the frame the hold ends: the first
     * state is applied, the session is no longer a guest's, or the wait is
     * over. The caller then shows the world.
     */
    bool release(bool guestSession, bool firstStateApplied, double now) {
        if (!_held) {
            return false;
        }
        if (guestSession && !firstStateApplied && now - _since < kMaxSeconds) {
            return false;
        }
        _held = false;
        return true;
    }

    /** Whether the wait, not a state, ended a hold released at \p now. */
    bool timedOut(double now) const {
        return now - _since >= kMaxSeconds;
    }

    void cancel() {
        _held = false;
    }

private:
    bool _held {false};
    double _since {0.0};
};

} // namespace game

} // namespace reone
