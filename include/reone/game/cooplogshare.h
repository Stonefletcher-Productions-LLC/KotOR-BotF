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
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "reone/net/protocol.h"

namespace reone {

namespace game {

/**
 * Sharing logs with the host (docs/COOP.md, "Sharing logs with the host").
 *
 * A guest whose player agreed streams its engine.log, and the run before's
 * engine.prev.log, to the host it joins, so the host holds every player's
 * log of a session for bug reports and crash triage. It is opt-in: nothing is
 * sent until the player says yes in the prompt shown at every start (until
 * they tick "Don't show this again"). The user name and the home folder are
 * replaced before a line leaves the PC.
 */

/** The player's answer to the log-sharing prompt. */
struct CoopLogConsent {
    bool share {false};     // opt-in: no log leaves this PC until the player agrees
    bool askAtStart {true}; // show the prompt at each start; "Don't show this again" clears it
};

/** The file the answer is kept in, next to reone.cfg. */
constexpr char kCoopLogConsentFileName[] = "coop_logshare.json";

/** The saved answer, or the defaults (not shared, ask) when there is none or it can't be read. */
CoopLogConsent loadCoopLogConsent(const std::filesystem::path &file);
/** False when the file could not be written. */
bool saveCoopLogConsent(const std::filesystem::path &file, const CoopLogConsent &consent);

/** The run before's log, kept beside the log the engine writes. */
std::filesystem::path previousLogPath(const std::filesystem::path &log);

/**
 * Moves last run's log aside (engine.log -> engine.prev.log) before the logger
 * truncates it, so a crash's log is still there after the restart.
 */
void keepPreviousLog(const std::filesystem::path &log);

/**
 * What a shared log must not carry: this PC's user name and home folder, in
 * both slash styles. Names under three characters are left alone: replacing
 * them would wreck the log.
 */
std::vector<std::string> coopLogSecrets();

/** Replaces every secret (case-insensitive) with <home> for a folder or <user> for a name. */
std::string redactCoopLog(std::string text, const std::vector<std::string> &secrets);

/** The most of one file a guest sends in a session; a longer log sends its newest part. */
constexpr uint64_t kCoopLogShareMaxBytes = 32ull * 1024 * 1024;
/** The most of one file a host keeps from one guest (redaction may lengthen a log a little). */
constexpr uint64_t kCoopLogKeepMaxBytes = 40ull * 1024 * 1024;

/**
 * Guest: reads its logs and hands out the next chunk to send. Only whole lines
 * go (a line still being written waits), except a line longer than a chunk.
 * The current log is followed as it grows; the previous one is sent once.
 */
class CoopLogOutbox {
public:
    struct Source {
        net::LogFile file {net::LogFile::Current};
        std::filesystem::path path;
    };

    CoopLogOutbox(std::vector<Source> sources, std::vector<std::string> secrets,
                  uint64_t maxBytesPerFile = kCoopLogShareMaxBytes,
                  size_t readBytes = 4096);

    /** The next chunk, or none when everything is sent up to the last whole line. */
    std::optional<net::LogChunk> next();

    /** A new connection numbers its chunks from 0 again; what was sent stays sent. */
    void restartNumbering();

    /** Log bytes read and sent so far, over every file. */
    uint64_t bytesSent() const { return _bytesSent; }

private:
    struct State {
        Source source;
        bool started {false};
        bool finished {false}; // the previous log, once read to its end; any file at its cap
        uint64_t offset {0};
        uint64_t sent {0};
        uint32_t seq {0};
    };

    std::vector<State> _states;
    std::vector<std::string> _secrets;
    uint64_t _maxBytesPerFile;
    size_t _readBytes;
    uint64_t _bytesSent {0};

    std::optional<net::LogChunk> nextFrom(State &state);
};

/**
 * Guest: the outbox, read on a thread of its own. Reading a log is file work
 * (its size, an open, a read), and a file the logger has just written to can
 * take tens of milliseconds to open, at times seconds. Done on the game's
 * thread four times a second, a new log line cost a frame hitch a quarter
 * second later, and the line that logged the hitch cost the next (v0.2.17
 * playtest: 2 s frames in a row, each 250 ms after the last one's log line).
 *
 * The thread keeps a few chunks read ahead; take() hands out the next and
 * never touches a file. Chunks come in the order the outbox read them and are
 * numbered as they are taken, so a restart of the numbering also holds for
 * the chunks read before it.
 */
class CoopLogFeed {
public:
    explicit CoopLogFeed(std::unique_ptr<CoopLogOutbox> outbox, size_t readAhead = 4,
                         std::chrono::milliseconds lookEvery = std::chrono::milliseconds(250));
    ~CoopLogFeed();

    CoopLogFeed(const CoopLogFeed &) = delete;
    CoopLogFeed &operator=(const CoopLogFeed &) = delete;

    /** True when at least one chunk is already read and waiting to be taken. Never waits for a file. */
    bool hasReady() const;

    /** The next chunk that is read already, or none. Never waits for a file. */
    std::optional<net::LogChunk> take();

    /** Pause or resume background reading (e.g. when the player withdraws or restores consent). */
    void setPaused(bool paused);

    /** A new connection numbers its chunks from 0 again; what was taken stays taken. */
    void restartNumbering();

    /** Waits until a chunk is ready to take, at most this long (tests). */
    bool waitReady(std::chrono::milliseconds timeout);

private:
    std::unique_ptr<CoopLogOutbox> _outbox; // the reading thread's alone, once it runs
    size_t _readAhead;
    std::chrono::milliseconds _lookEvery;
    std::array<uint32_t, 2> _nextSeq {0, 0}; // the taking thread's alone

    mutable std::mutex _mutex;
    std::condition_variable _changed;
    std::deque<net::LogChunk> _ready;
    bool _paused {false};
    bool _stop {false};
    std::thread _thread; // last: it starts when everything above exists

    void run();
};

/**
 * Host: one guest's shared logs, written to a folder of its own. Each file's
 * chunks must come in order from 0; anything else is the guest misbehaving.
 */
class CoopLogInbox {
public:
    enum class Result {
        Written,
        OutOfOrder, // a gap or a replay: a protocol violation
        Full,       // past the cap: dropped, quietly
        Failed      // the disk refused it
    };

    explicit CoopLogInbox(std::filesystem::path folder, uint64_t maxBytesPerFile = kCoopLogKeepMaxBytes);

    Result accept(const net::LogChunk &chunk);

    const std::filesystem::path &folder() const { return _folder; }
    uint64_t bytesWritten() const { return _bytesWritten; }

    /** The file a chunk of the given log is written to inside the folder. */
    static const char *fileName(net::LogFile file);

private:
    std::filesystem::path _folder;
    uint64_t _maxBytesPerFile;
    std::array<uint32_t, 2> _nextSeq {0, 0};
    std::array<uint64_t, 2> _bytes {0, 0};
    uint64_t _bytesWritten {0};
};

/** A player name made safe as a folder name; never empty. */
std::string coopLogFolderName(const std::string &playerName);

/** The host's folder for this session's logs: <root>/coop-logs/<local date-time>. */
std::filesystem::path coopLogSessionFolder(const std::filesystem::path &root);

} // namespace game

} // namespace reone
