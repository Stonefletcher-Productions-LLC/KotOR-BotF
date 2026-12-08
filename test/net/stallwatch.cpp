/* Copyright (c) 2026 The reone project contributors */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "reone/net/stallwatch.h"

using namespace reone::net;

TEST(NetStallWatch, fast_calls_stay_silent_and_uncounted) {
    StallWatch watch(5.0, 1.0);
    EXPECT_DOUBLE_EQ(5.0, watch.thresholdMs());
    EXPECT_FALSE(watch.note("RunCallbacks", 0.0, 10.0));
    EXPECT_FALSE(watch.note("SendMessages (reliable)", 4.99, 10.1));
    EXPECT_EQ(0u, watch.stalls());
    EXPECT_DOUBLE_EQ(0.0, watch.worstMs());
    EXPECT_TRUE(watch.worstWhat().empty());
}

TEST(NetStallWatch, first_slow_call_logs_at_threshold_even_at_time_zero) {
    StallWatch watch(5.0, 1.0);
    auto line = watch.note("RunCallbacks", 5.0, 0.0);
    ASSERT_TRUE(line);
    EXPECT_EQ("RunCallbacks took 5.0 ms", *line);
    EXPECT_EQ(1u, watch.stalls());
    EXPECT_DOUBLE_EQ(5.0, watch.worstMs());
    EXPECT_EQ("RunCallbacks", watch.worstWhat());
}

TEST(NetStallWatch, quiet_window_coalesces_slow_calls_and_names_the_worst) {
    StallWatch watch(5.0, 1.0);

    auto first = watch.note("RunCallbacks", 12.3, 10.0);
    ASSERT_TRUE(first);
    EXPECT_EQ("RunCallbacks took 12.3 ms", *first);

    // Slow calls within quietSeconds are suppressed and folded into the next line.
    EXPECT_FALSE(watch.note("SendMessages (reliable)", 8.0, 10.1));
    EXPECT_FALSE(watch.note("GetConnectionRealTimeStatus", 73.4, 10.5));
    EXPECT_FALSE(watch.note("ReceiveMessagesOnConnection", 15.2, 10.99));
    EXPECT_EQ(4u, watch.stalls());
    EXPECT_DOUBLE_EQ(73.4, watch.worstMs());
    EXPECT_EQ("GetConnectionRealTimeStatus", watch.worstWhat());

    // Once quietSeconds elapses, the next slow call reports the skipped batch and its worst call.
    auto next = watch.note("RunCallbacks", 9.5, 11.0);
    ASSERT_TRUE(next);
    EXPECT_EQ("RunCallbacks took 9.5 ms; 3 more slow since the last line, the worst GetConnectionRealTimeStatus at 73.4 ms", *next);

    // Skipped counters reset after reporting.
    auto after = watch.note("SendMessages (unreliable)", 6.0, 12.0);
    ASSERT_TRUE(after);
    EXPECT_EQ("SendMessages (unreliable) took 6.0 ms", *after);
    EXPECT_EQ(6u, watch.stalls());
    EXPECT_DOUBLE_EQ(73.4, watch.worstMs());
    EXPECT_EQ("GetConnectionRealTimeStatus", watch.worstWhat());
}

TEST(NetStallWatch, stall_scope_logs_slow_scopes_and_skips_fast_ones) {
    std::vector<std::string> logged;
    auto record = [&](const std::string &line) { logged.push_back(line); };

    StallWatch highThreshold(60000.0, 1.0);
    {
        StallScope scope(highThreshold, "FastCall", record);
    }
    EXPECT_TRUE(logged.empty());
    EXPECT_EQ(0u, highThreshold.stalls());

    StallWatch zeroThreshold(0.0, 1.0);
    auto makeScope = [&](StallWatch &watch, const char *what) {
        return StallScope<decltype(record)>(watch, what, record);
    };
    {
        auto timed = makeScope(zeroThreshold, "SlowCall");
    }
    ASSERT_EQ(1u, logged.size());
    EXPECT_EQ(0u, logged.front().find("SlowCall took "));
    EXPECT_EQ(1u, zeroThreshold.stalls());
    EXPECT_EQ("SlowCall", zeroThreshold.worstWhat());
}
