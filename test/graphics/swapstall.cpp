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

#include <gtest/gtest.h>

#include "reone/graphics/swapstall.h"

using namespace reone::graphics;

TEST(SwapStallWatch, ordinary_swaps_ask_for_nothing) {
    SwapStallWatch watch;
    for (float ms : {0.4f, 4.6f, 16.7f, 33.3f, 167.7f, 281.5f}) {
        EXPECT_FALSE(watch.onSwap(ms));
    }
    EXPECT_EQ(0, watch.rebuilds());
}

// The swap times of a stalled launch (engine.log, 2026-12-06).
TEST(SwapStallWatch, a_swap_that_waits_out_the_present_limit_asks_for_a_rebuild) {
    SwapStallWatch watch;
    EXPECT_FALSE(watch.onSwap(1.3f));
    EXPECT_TRUE(watch.onSwap(2000.7f));
    EXPECT_EQ(1, watch.attempts());
    EXPECT_FALSE(watch.onSwap(4.6f));
    EXPECT_EQ(0, watch.attempts());
    EXPECT_EQ(1, watch.rebuilds());
}

// The first swap after a load waits for the GPU, seven seconds on a busy
// machine: that is not the present limit.
TEST(SwapStallWatch, a_long_swap_that_is_not_the_present_limit_asks_for_nothing) {
    SwapStallWatch watch;
    EXPECT_FALSE(watch.onSwap(1500.0f));
    EXPECT_FALSE(watch.onSwap(7187.7f));
    EXPECT_FALSE(watch.onSwap(SwapStallWatch::kStallMaxMs + 0.1f));
    EXPECT_FALSE(watch.onSwap(SwapStallWatch::kStallMinMs - 0.1f));
    EXPECT_EQ(0, watch.rebuilds());
}

TEST(SwapStallWatch, a_rebuild_that_did_not_help_is_tried_again_a_few_times_then_left_alone) {
    SwapStallWatch watch;
    for (int i = 0; i < SwapStallWatch::kMaxAttempts; ++i) {
        EXPECT_TRUE(watch.onSwap(2004.5f));
    }
    for (int i = 0; i < 10; ++i) {
        EXPECT_FALSE(watch.onSwap(2004.5f));
    }
    EXPECT_EQ(SwapStallWatch::kMaxAttempts, watch.rebuilds());
}

TEST(SwapStallWatch, a_new_stall_after_fast_swaps_is_rebuilt_again) {
    SwapStallWatch watch;
    for (int i = 0; i < SwapStallWatch::kMaxAttempts + 2; ++i) {
        watch.onSwap(2001.0f);
    }
    EXPECT_FALSE(watch.onSwap(2001.0f));
    EXPECT_FALSE(watch.onSwap(5.0f));
    EXPECT_TRUE(watch.onSwap(2001.0f));
    EXPECT_EQ(SwapStallWatch::kMaxAttempts + 1, watch.rebuilds());
}
