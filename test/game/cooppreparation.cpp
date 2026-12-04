/* Copyright (c) 2026 The reone project contributors */

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>

#include <gtest/gtest.h>

#include "reone/game/cooppreparation.h"
#include "reone/net/fingerprint.h"

using namespace reone;
using namespace reone::game;

TEST(CoopPreparation, k2_fingerprint_uses_effective_gameplay_merge_not_a_presentation_path) {
    const std::filesystem::path configured("synthetic-k2");
    EXPECT_TRUE(coopK2GameplayPath(false, configured).empty());
    EXPECT_TRUE(coopK2GameplayPath(false, {}).empty());
    EXPECT_EQ(configured, coopK2GameplayPath(true, configured));
    EXPECT_THROW(coopK2GameplayPath(true, {}), std::invalid_argument);
}

namespace {
template <class Predicate>
bool eventually(Predicate predicate) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!predicate()) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }
        std::this_thread::yield();
    }
    return true;
}
}

TEST(CoopPreparation, polling_and_progress_do_not_wait_for_the_worker) {
    std::atomic<bool> entered {false};
    std::atomic<bool> release {false};
    CoopPreparation job([&](const CoopPreparation::Progress &progress) {
        progress(1234);
        entered = true;
        while (!release && progress(0)) {
            std::this_thread::yield();
        }
        CoopPreparedFiles result;
        result.build = "prepared";
        return result;
    });
    ASSERT_TRUE(eventually([&]() { return entered.load(); }));
    EXPECT_EQ(1234u, job.bytes());
    // The control/render owner can continue processing work while I/O is busy.
    for (int heartbeat = 0; heartbeat < 1000; ++heartbeat) {
        EXPECT_FALSE(job.take());
    }
    release = true;
    ASSERT_TRUE(eventually([&]() { return job.ready(); }));
    auto result = job.take();
    ASSERT_TRUE(result);
    EXPECT_EQ("prepared", result->build);
    EXPECT_FALSE(job.take()) << "a completion is consumed once";
}

TEST(CoopPreparation, tracking_task_exposes_phase_and_cache_hits_while_the_worker_runs) {
    std::atomic<bool> release {false};
    std::atomic<bool> entered {false};
    CoopPreparation job([&](const CoopPreparation::Progress &progress,
                            const CoopPreparation::FileVerified &fileVerified,
                            const CoopPreparation::PhaseChanged &phaseChanged) {
        phaseChanged(CoopPreparation::Phase::K1);
        progress(4096);
        fileVerified(false);
        fileVerified(true);
        fileVerified(true);
        entered = true;
        while (!release && progress(0)) {
            std::this_thread::yield();
        }
        return CoopPreparedFiles {};
    });
    ASSERT_TRUE(eventually([&]() { return entered.load(); }));
    EXPECT_EQ(CoopPreparation::Phase::K1, job.phase());
    EXPECT_STREQ("k1", CoopPreparation::phaseName(job.phase()));
    EXPECT_EQ(4096u, job.bytes());
    EXPECT_EQ(3u, job.filesVerified());
    EXPECT_EQ(2u, job.cacheHits());
    release = true;
    ASSERT_TRUE(eventually([&]() { return job.ready(); }));
    EXPECT_TRUE(job.take());
    EXPECT_EQ(2u, job.cacheHits()) << "the last progress survives completion";
}

TEST(CoopPreparation, a_new_phase_resets_progress_for_the_next_input) {
    std::atomic<int> step {0};
    std::atomic<bool> release {false};
    CoopPreparation job([&](const CoopPreparation::Progress &progress,
                            const CoopPreparation::FileVerified &fileVerified,
                            const CoopPreparation::PhaseChanged &phaseChanged) {
        phaseChanged(CoopPreparation::Phase::K1);
        progress(1000);
        fileVerified(true);
        step = 1;
        while (!release && progress(0)) {
            std::this_thread::yield();
        }
        phaseChanged(CoopPreparation::Phase::K2);
        progress(50);
        fileVerified(false);
        step = 2;
        while (!release && progress(0)) {
            std::this_thread::yield();
        }
        return CoopPreparedFiles {};
    });
    ASSERT_TRUE(eventually([&]() { return step.load() == 1; }));
    EXPECT_EQ(CoopPreparation::Phase::K1, job.phase());
    EXPECT_EQ(1000u, job.bytes());
    EXPECT_EQ(1u, job.filesVerified());
    EXPECT_EQ(1u, job.cacheHits());
    release = true;
    ASSERT_TRUE(eventually([&]() { return step.load() == 2; }));
    EXPECT_EQ(CoopPreparation::Phase::K2, job.phase());
    EXPECT_EQ(50u, job.bytes()) << "K2 progress does not inherit K1's totals";
    EXPECT_EQ(1u, job.filesVerified());
    EXPECT_EQ(0u, job.cacheHits());
    EXPECT_TRUE(eventually([&]() { return job.ready(); }));
    job.take();
}

TEST(CoopPreparation, cancellation_wins_over_a_completed_result_and_a_new_request_is_independent) {
    CoopPreparation old([](const CoopPreparation::Progress &) {
        CoopPreparedFiles result;
        result.k1.present = true;
        result.build = "obsolete";
        return result;
    });
    ASSERT_TRUE(eventually([&]() { return old.ready(); }));
    old.cancel();
    auto cancelled = old.take();
    ASSERT_TRUE(cancelled);
    EXPECT_TRUE(cancelled->cancelled);
    EXPECT_FALSE(cancelled->k1.present);
    EXPECT_TRUE(cancelled->build.empty());
    CoopPreparation retry([](const CoopPreparation::Progress &) {
        CoopPreparedFiles result;
        result.build = "retry";
        return result;
    });
    ASSERT_TRUE(eventually([&]() { return retry.ready(); }));
    auto prepared = retry.take();
    ASSERT_TRUE(prepared);
    EXPECT_FALSE(prepared->cancelled);
    EXPECT_EQ("retry", prepared->build);
}

TEST(CoopPreparation, destruction_cancels_then_joins_and_worker_errors_are_data) {
    std::atomic<bool> entered {false};
    std::atomic<bool> exited {false};
    {
        CoopPreparation job([&](const CoopPreparation::Progress &progress) {
            entered = true;
            while (progress(0)) {
                std::this_thread::yield();
            }
            exited = true;
            return CoopPreparedFiles {};
        });
        ASSERT_TRUE(eventually([&]() { return entered.load(); }));
    }
    EXPECT_TRUE(exited);
    CoopPreparation failing([](const CoopPreparation::Progress &) -> CoopPreparedFiles {
        throw std::runtime_error("synthetic unreadable input");
    });
    ASSERT_TRUE(eventually([&]() { return failing.ready(); }));
    auto result = failing.take();
    ASSERT_TRUE(result);
    EXPECT_EQ("synthetic unreadable input", result->error);
}

TEST(CoopPreparation, cancelled_hashes_never_certify_partial_content) {
    auto root = std::filesystem::current_path() /
                ("reone-coop-preparation-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root / "override");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); }
    } cleanup {root};
    std::ofstream(root / "chitin.key", std::ios::binary) << "key";
    std::ofstream(root / "dialog.tlk", std::ios::binary) << "tlk";
    std::ofstream(root / "override" / "large.ncs", std::ios::binary) << std::string(200000, 'x');
    uint64_t read = 0;
    auto cancelled = net::fingerprintInstall(root, [&](uint64_t bytes) { read += bytes; return read < 65536; });
    EXPECT_FALSE(cancelled.present);
    EXPECT_LE(read, 65542u) << "cancellation is checked between 64 KiB chunks";
    auto expected = net::fingerprintInstall(root);
    ASSERT_TRUE(expected.present);
    read = 0;
    auto observed = net::fingerprintInstall(root, [&](uint64_t bytes) { read += bytes; return true; });
    EXPECT_EQ(200006u, read);
    EXPECT_EQ(expected.key, observed.key);
    EXPECT_EQ(expected.modules, observed.modules);
    EXPECT_EQ(expected.tlk, observed.tlk);
}
