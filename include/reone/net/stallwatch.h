/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace reone {

namespace net {

/**
 * Names the network call that held the frame (v0.2.17 playtest: frame hitches
 * the profiler could only file under "coop:net", and a network library that
 * warned its lock was held without saying by what). Each timed call is noted
 * here; one at or over the threshold gives a line for the log that names it.
 *
 * At most one line goes per quietSeconds: a stalled machine makes every call
 * slow, and a line per call would flood the log. The slow calls passed over
 * are counted into the next line, with the worst of them by name.
 */
class StallWatch {
public:
    explicit StallWatch(double thresholdMs = 5.0, double quietSeconds = 1.0) :
        _thresholdMs(thresholdMs),
        _quietSeconds(quietSeconds) {
    }

    /** The log line for this call, where it was slow and a line is due. */
    std::optional<std::string> note(std::string_view what, double elapsedMs, double nowSeconds) {
        if (elapsedMs < _thresholdMs) {
            return std::nullopt;
        }
        ++_stalls;
        if (_stalls == 1 || elapsedMs > _worstMs) {
            _worstMs = elapsedMs;
            _worstWhat = what;
        }
        if (_logged && nowSeconds - _lastLine < _quietSeconds) {
            ++_skipped;
            if (_skipped == 1 || elapsedMs > _skippedWorstMs) {
                _skippedWorstMs = elapsedMs;
                _skippedWorstWhat = what;
            }
            return std::nullopt;
        }
        std::string line(what);
        line += " took " + milliseconds(elapsedMs);
        if (_skipped > 0) {
            line += "; " + std::to_string(_skipped) + " more slow since the last line, the worst " + _skippedWorstWhat + " at " +
                    milliseconds(_skippedWorstMs);
        }
        _logged = true;
        _lastLine = nowSeconds;
        _skipped = 0;
        _skippedWorstMs = 0.0;
        _skippedWorstWhat.clear();
        return line;
    }

    double thresholdMs() const { return _thresholdMs; }
    /** Every call at or over the threshold, logged or not. */
    uint64_t stalls() const { return _stalls; }
    double worstMs() const { return _worstMs; }
    const std::string &worstWhat() const { return _worstWhat; }

private:
    double _thresholdMs;
    double _quietSeconds;
    bool _logged {false};
    double _lastLine {0.0};
    uint64_t _stalls {0};
    double _worstMs {0.0};
    std::string _worstWhat;
    uint64_t _skipped {0};
    double _skippedWorstMs {0.0};
    std::string _skippedWorstWhat;

    static std::string milliseconds(double value) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.1f ms", value);
        return text;
    }
};

/**
 * Times the scope it lives in against a watch; a slow one hands its line to
 * log(line). The name must outlive the scope (a literal, or a name table's).
 */
template <class Log>
class StallScope {
public:
    StallScope(StallWatch &watch, std::string_view what, Log log) :
        _watch(watch),
        _what(what),
        _log(std::move(log)),
        _start(std::chrono::steady_clock::now()) {
    }

    StallScope(const StallScope &) = delete;
    StallScope &operator=(const StallScope &) = delete;

    ~StallScope() {
        auto now = std::chrono::steady_clock::now();
        double elapsedMs = std::chrono::duration<double, std::milli>(now - _start).count();
        if (elapsedMs < _watch.thresholdMs()) {
            return; // the usual case: nothing but two clock reads
        }
        if (auto line = _watch.note(_what, elapsedMs, std::chrono::duration<double>(now.time_since_epoch()).count())) {
            _log(*line);
        }
    }

private:
    StallWatch &_watch;
    std::string_view _what;
    Log _log;
    std::chrono::steady_clock::time_point _start;
};

template <class Log>
StallScope(StallWatch &, std::string_view, Log) -> StallScope<Log>;

} // namespace net

} // namespace reone
