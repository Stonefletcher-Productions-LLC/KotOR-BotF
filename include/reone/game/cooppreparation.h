/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <atomic>
#include <exception>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <stdexcept>
#include <thread>
#include <utility>

#include "reone/net/protocol.h"

namespace reone::game {

/** Use the loaded merge service's state, not a configured path or toggle alone. */
inline std::filesystem::path coopK2GameplayPath(bool effectiveMerge, const std::filesystem::path &loadedPath) {
    if (!effectiveMerge) return {};
    if (loadedPath.empty()) throw std::invalid_argument("The active K2 gameplay merge has no resource path to fingerprint");
    return loadedPath;
}

struct CoopPreparedFiles {
    net::Fingerprint k1;
    net::Fingerprint k2;
    std::string build;
    std::string error;
    bool cancelled {false};
};

/** A file-only worker. Its task must capture paths/values, never Game or services. */
class CoopPreparation {
public:
    /** Which input is being prepared; a warm scan can take minutes here. */
    enum class Phase { Starting, Engine, K1, K2 };

    using Progress = std::function<bool(uint64_t)>;
    using FileVerified = std::function<void(bool fromCache)>;
    using PhaseChanged = std::function<void(Phase)>;
    using Task = std::function<CoopPreparedFiles(const Progress &)>;
    using FileTrackingTask = std::function<CoopPreparedFiles(const Progress &, const FileVerified &, const PhaseChanged &)>;

    explicit CoopPreparation(Task task) :
        CoopPreparation([task = std::move(task)](const Progress &progress, const FileVerified &, const PhaseChanged &) {
            return task(progress);
        }) {
    }

    explicit CoopPreparation(FileTrackingTask task) :
        _worker([this, task = std::move(task)]() {
            try {
                _result = task([this](uint64_t bytes) {
                    _bytes.fetch_add(bytes, std::memory_order_relaxed);
                    return !_cancelled.load(std::memory_order_relaxed);
                }, [this](bool fromCache) {
                    _filesVerified.fetch_add(1, std::memory_order_relaxed);
                    if (fromCache) {
                        _cacheHits.fetch_add(1, std::memory_order_relaxed);
                    }
                }, [this](Phase phase) {
                    // Counters describe the current input, so a warm K2 scan does
                    // not present K1's file total as its own progress.
                    _bytes.store(0, std::memory_order_relaxed);
                    _filesVerified.store(0, std::memory_order_relaxed);
                    _cacheHits.store(0, std::memory_order_relaxed);
                    // Publish the phase last so a reader that sees the new phase
                    // also sees zeroed counters, never the previous input's totals.
                    _phase.store(phase, std::memory_order_release);
                });
            } catch (const std::exception &e) {
                _result.error = e.what();
            } catch (...) {
                _result.error = "file preparation failed";
            }
            _ready.store(true, std::memory_order_release);
        }) {
    }

    ~CoopPreparation() {
        cancel();
        // File hashing checks cancellation between bounded reads and directory
        // entries. Never destroy worker state before its last read returns.
        if (_worker.joinable()) {
            _worker.join();
        }
    }

    CoopPreparation(const CoopPreparation &) = delete;
    CoopPreparation &operator=(const CoopPreparation &) = delete;
    void cancel() { _cancelled.store(true, std::memory_order_relaxed); }
    bool cancelled() const { return _cancelled.load(std::memory_order_relaxed); }
    bool ready() const { return _ready.load(std::memory_order_acquire); }
    uint64_t bytes() const { return _bytes.load(std::memory_order_relaxed); }
    uint64_t filesVerified() const { return _filesVerified.load(std::memory_order_relaxed); }
    uint64_t cacheHits() const { return _cacheHits.load(std::memory_order_relaxed); }
    Phase phase() const { return _phase.load(std::memory_order_acquire); }

    static const char *phaseName(Phase phase) {
        switch (phase) {
        case Phase::Engine: return "engine";
        case Phase::K1: return "k1";
        case Phase::K2: return "k2";
        default: return "starting";
        }
    }

    /** Main-thread poll: never waits for unfinished hashing. */
    std::optional<CoopPreparedFiles> take() {
        if (!ready() || _taken) {
            return std::nullopt;
        }
        _worker.join();
        _taken = true;
        if (cancelled()) {
            // Cancel can race with completion; a completed cancelled result
            // must never create a session for an obsolete user request.
            CoopPreparedFiles cancelledResult;
            cancelledResult.cancelled = true;
            return cancelledResult;
        }
        return std::move(_result);
    }

private:
    std::atomic<bool> _cancelled {false};
    std::atomic<bool> _ready {false};
    std::atomic<uint64_t> _bytes {0};
    std::atomic<uint64_t> _filesVerified {0};
    std::atomic<uint64_t> _cacheHits {0};
    std::atomic<Phase> _phase {Phase::Starting};
    CoopPreparedFiles _result;
    bool _taken {false};
    std::thread _worker;
};

} // namespace reone::game
