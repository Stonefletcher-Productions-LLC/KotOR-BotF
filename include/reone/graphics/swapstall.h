/*
 * Copyright (c) 2020-2023 The reone project contributors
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

namespace graphics {

/**
 * Tells a present queue that stopped moving from a slow frame, by the time
 * each buffer swap takes.
 *
 * On Windows a driver may present an OpenGL window through a DXGI flip
 * swapchain (NVIDIA does). Each present then first waits for an earlier one
 * to reach the screen, for 2000 ms at most (the D3D present limit). When the
 * presents handed to the desktop compositor are never completed, every swap
 * waits out that limit: the window stays black and the engine runs at a frame
 * every two seconds, for good. Giving the window another size makes the
 * driver build the swapchain again, and the frames flow.
 *
 * A swap that takes about that limit is taken for such a stall, and the
 * window is to be rebuilt. A rebuild that did not help is tried again a few
 * times, then left alone until the swaps are fast again: a display that is
 * asleep also holds every present up, and no rebuild wakes it.
 */
class SwapStallWatch {
public:
    /** Shortest and longest swap taken for a timed-out present, in milliseconds. */
    static constexpr float kStallMinMs = 1900.0f;
    static constexpr float kStallMaxMs = 2500.0f;
    /** Rebuilds tried on end before the stall is left alone. */
    static constexpr int kMaxAttempts = 8;

    /**
     * Notes the time one buffer swap took.
     *
     * @return whether the window's presentation should be rebuilt now
     */
    bool onSwap(float milliseconds) {
        if (milliseconds < kStallMinMs || milliseconds > kStallMaxMs) {
            // A fast swap, or a long one that is not the present limit (a
            // load): the queue moves.
            _attempts = 0;
            return false;
        }
        if (_attempts >= kMaxAttempts) {
            return false;
        }
        ++_attempts;
        ++_rebuilds;
        return true;
    }

    /** Rebuilds asked for on end, without a fast swap in between. */
    int attempts() const { return _attempts; }

    /** Rebuilds asked for since the watch was made. */
    int rebuilds() const { return _rebuilds; }

private:
    int _attempts {0};
    int _rebuilds {0};
};

} // namespace graphics

} // namespace reone
