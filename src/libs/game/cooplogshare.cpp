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

#include "reone/game/cooplogshare.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <sstream>

#include <boost/json.hpp>

#include "reone/system/threadutil.h"

namespace reone {

namespace game {

namespace {

constexpr char kHomePlaceholder[] = "<home>";
constexpr char kUserPlaceholder[] = "<user>";
constexpr size_t kMinSecretLength = 3;

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string envValue(const char *name) {
    const char *value = std::getenv(name);
    return value ? std::string(value) : std::string();
}

void addSecret(std::vector<std::string> &secrets, std::string value) {
    while (value.size() > 1 && (value.back() == '\\' || value.back() == '/')) {
        value.pop_back();
    }
    if (value.size() < kMinSecretLength) {
        return;
    }
    if (std::find(secrets.begin(), secrets.end(), value) == secrets.end()) {
        secrets.push_back(std::move(value));
    }
}

bool isFolder(const std::string &secret) {
    return secret.find('\\') != std::string::npos || secret.find('/') != std::string::npos;
}

} // namespace

CoopLogConsent loadCoopLogConsent(const std::filesystem::path &file) {
    CoopLogConsent consent;
    if (file.empty()) {
        return consent;
    }
    try {
        std::ifstream in(file, std::ios::binary);
        if (!in) {
            return consent;
        }
        std::stringstream text;
        text << in.rdbuf();
        auto value = boost::json::parse(text.str());
        const auto *object = value.if_object();
        if (!object) {
            return consent;
        }
        if (const auto *share = object->if_contains("share"); share && share->is_bool()) {
            consent.share = share->as_bool();
        }
        if (const auto *ask = object->if_contains("askAtStart"); ask && ask->is_bool()) {
            consent.askAtStart = ask->as_bool();
        }
    } catch (const std::exception &) {
        return CoopLogConsent();
    }
    return consent;
}

bool saveCoopLogConsent(const std::filesystem::path &file, const CoopLogConsent &consent) {
    if (file.empty()) {
        return false;
    }
    try {
        boost::json::object object;
        object["share"] = consent.share;
        object["askAtStart"] = consent.askAtStart;
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << boost::json::serialize(object);
        return static_cast<bool>(out);
    } catch (const std::exception &) {
        return false;
    }
}

std::filesystem::path previousLogPath(const std::filesystem::path &log) {
    auto previous = log;
    previous.replace_extension(".prev" + log.extension().string());
    return previous;
}

void keepPreviousLog(const std::filesystem::path &log) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(log, ec) || std::filesystem::file_size(log, ec) == 0 || ec) {
        return;
    }
    auto previous = previousLogPath(log);
    std::filesystem::remove(previous, ec);
    std::filesystem::rename(log, previous, ec);
}

std::vector<std::string> coopLogSecrets() {
    std::vector<std::string> secrets;
    // Folders first: a home folder holds the user name, and goes whole.
    for (const char *name : {"USERPROFILE", "HOME"}) {
        auto home = envValue(name);
        if (home.empty()) {
            continue;
        }
        addSecret(secrets, home);
        auto forward = home;
        std::replace(forward.begin(), forward.end(), '\\', '/');
        addSecret(secrets, forward);
        auto backward = home;
        std::replace(backward.begin(), backward.end(), '/', '\\');
        addSecret(secrets, backward);
    }
    for (const char *name : {"USERNAME", "USER", "LOGNAME"}) {
        addSecret(secrets, envValue(name));
    }
    // Longest first, so a folder goes before the name inside it.
    std::stable_sort(secrets.begin(), secrets.end(), [](const auto &a, const auto &b) { return a.size() > b.size(); });
    return secrets;
}

std::string redactCoopLog(std::string text, const std::vector<std::string> &secrets) {
    for (const auto &secret : secrets) {
        if (secret.size() < kMinSecretLength) {
            continue;
        }
        const std::string needle = lower(secret);
        const std::string placeholder = isFolder(secret) ? kHomePlaceholder : kUserPlaceholder;
        std::string haystack = lower(text);
        std::string out;
        out.reserve(text.size());
        size_t from = 0;
        for (size_t at = haystack.find(needle); at != std::string::npos; at = haystack.find(needle, from)) {
            out.append(text, from, at - from);
            out += placeholder;
            from = at + needle.size();
        }
        if (from == 0) {
            continue;
        }
        out.append(text, from, std::string::npos);
        text = std::move(out);
    }
    return text;
}

// Guest

CoopLogOutbox::CoopLogOutbox(std::vector<Source> sources, std::vector<std::string> secrets, uint64_t maxBytesPerFile, size_t readBytes) :
    _secrets(std::move(secrets)),
    _maxBytesPerFile(maxBytesPerFile),
    _readBytes(std::clamp<size_t>(readBytes, 64, net::kMaxLogChunkText)) {
    // The previous log goes first: it is the one a crash left.
    std::stable_sort(sources.begin(), sources.end(), [](const auto &a, const auto &b) {
        return a.file == net::LogFile::Previous && b.file != net::LogFile::Previous;
    });
    for (auto &source : sources) {
        if (source.path.empty()) {
            continue;
        }
        State state;
        state.source = std::move(source);
        _states.push_back(std::move(state));
    }
}

void CoopLogOutbox::restartNumbering() {
    for (auto &state : _states) {
        state.seq = 0;
    }
}

std::optional<net::LogChunk> CoopLogOutbox::next() {
    for (auto &state : _states) {
        if (auto chunk = nextFrom(state)) {
            return chunk;
        }
    }
    return std::nullopt;
}

std::optional<net::LogChunk> CoopLogOutbox::nextFrom(State &state) {
    if (state.finished) {
        return std::nullopt;
    }
    if (state.sent >= _maxBytesPerFile) {
        state.finished = true;
        return std::nullopt;
    }
    std::error_code ec;
    auto size = std::filesystem::file_size(state.source.path, ec);
    if (ec) {
        if (state.source.file == net::LogFile::Previous) {
            state.finished = true; // no previous run, or its log is gone
        }
        return std::nullopt;
    }
    if (state.started && size < state.offset) {
        state.offset = 0; // the file started over
    }
    if (size == 0 || (state.started && size == state.offset)) {
        state.started = true;
        if (state.source.file == net::LogFile::Previous) {
            state.finished = true;
        }
        return std::nullopt;
    }
    std::ifstream in(state.source.path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    if (!state.started) {
        state.started = true;
        if (size > _maxBytesPerFile) {
            // Too long to send whole: its newest part, from a line's start.
            state.offset = size - _maxBytesPerFile;
            in.seekg(static_cast<std::streamoff>(state.offset));
            std::string skipped;
            std::getline(in, skipped);
            state.offset = in.eof() ? size : state.offset + skipped.size() + 1;
            in.clear();
        }
    }
    if (size < state.offset) {
        state.offset = 0; // the file started over
    }
    uint64_t available = std::min<uint64_t>(size - state.offset, _maxBytesPerFile - state.sent);
    if (available == 0) {
        if (state.source.file == net::LogFile::Previous) {
            state.finished = true;
        }
        return std::nullopt;
    }
    size_t want = static_cast<size_t>(std::min<uint64_t>(available, _readBytes));
    while (true) {
        std::string bytes(want, '\0');
        in.clear();
        in.seekg(static_cast<std::streamoff>(state.offset));
        in.read(bytes.data(), static_cast<std::streamsize>(want));
        bytes.resize(static_cast<size_t>(in.gcount()));
        if (bytes.empty()) {
            return std::nullopt;
        }
        auto lastNewline = bytes.rfind('\n');
        bool wholeFile = state.source.file == net::LogFile::Previous && state.offset + bytes.size() >= size;
        if (lastNewline != std::string::npos) {
            if (!wholeFile) {
                bytes.resize(lastNewline + 1);
            }
        } else if (bytes.size() == available && available < _readBytes && !wholeFile) {
            return std::nullopt; // a line still being written
        }
        // else: one line longer than a chunk (or the previous log's last, unended line) goes as it is.
        auto text = redactCoopLog(bytes, _secrets);
        if (text.size() > net::kMaxLogChunkText) {
            if (want <= 64) {
                text.resize(net::kMaxLogChunkText);
            } else {
                want /= 2;
                continue; // redaction made it too long: a smaller read
            }
        }
        state.offset += bytes.size();
        state.sent += bytes.size();
        _bytesSent += bytes.size();
        net::LogChunk chunk;
        chunk.file = state.source.file;
        chunk.seq = state.seq++;
        chunk.text = std::move(text);
        return chunk;
    }
}

CoopLogFeed::CoopLogFeed(std::unique_ptr<CoopLogOutbox> outbox, size_t readAhead, std::chrono::milliseconds lookEvery) :
    _outbox(std::move(outbox)),
    _readAhead(std::max<size_t>(1, readAhead)),
    _lookEvery(std::max(std::chrono::milliseconds(1), lookEvery)),
    _thread(startThread("logshare", [this]() { run(); })) {
}

CoopLogFeed::~CoopLogFeed() {
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _stop = true;
    }
    _changed.notify_all();
    if (_thread.joinable()) {
        _thread.join();
    }
}

bool CoopLogFeed::hasReady() const {
    std::lock_guard<std::mutex> lock(_mutex);
    return !_ready.empty();
}

std::optional<net::LogChunk> CoopLogFeed::take() {
    std::optional<net::LogChunk> chunk;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_ready.empty()) {
            return std::nullopt;
        }
        chunk = std::move(_ready.front());
        _ready.pop_front();
    }
    _changed.notify_all(); // room for the reader to read one more
    auto index = static_cast<size_t>(chunk->file);
    if (index < _nextSeq.size()) {
        chunk->seq = _nextSeq[index]++;
    }
    return chunk;
}

void CoopLogFeed::setPaused(bool paused) {
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_paused == paused) {
            return;
        }
        _paused = paused;
    }
    _changed.notify_all();
}

void CoopLogFeed::restartNumbering() {
    _nextSeq.fill(0);
}

bool CoopLogFeed::waitReady(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(_mutex);
    _changed.wait_for(lock, timeout, [this]() { return _stop || !_ready.empty(); });
    return !_ready.empty();
}

void CoopLogFeed::run() {
    std::unique_lock<std::mutex> lock(_mutex);
    while (!_stop) {
        if (_paused || _ready.size() >= _readAhead) {
            _changed.wait(lock, [this]() { return _stop || (!_paused && _ready.size() < _readAhead); });
            continue;
        }
        lock.unlock();
        std::optional<net::LogChunk> chunk;
        if (_outbox) {
            try {
                chunk = _outbox->next(); // the file work, with nothing held
            } catch (const std::exception &) {
                // A log that cannot be read now is looked at again later.
            }
        }
        lock.lock();
        if (_stop) {
            break;
        }
        if (chunk) {
            _ready.push_back(std::move(*chunk));
            _changed.notify_all();
        } else if (!_paused) {
            // Nothing new (or a line still being written): look again in a while.
            _changed.wait_for(lock, _lookEvery, [this]() { return _stop || _paused; });
        }
    }
}

// Host

CoopLogInbox::CoopLogInbox(std::filesystem::path folder, uint64_t maxBytesPerFile) :
    _folder(std::move(folder)),
    _maxBytesPerFile(maxBytesPerFile) {
}

const char *CoopLogInbox::fileName(net::LogFile file) {
    return file == net::LogFile::Previous ? "engine.prev.log" : "engine.log";
}

CoopLogInbox::Result CoopLogInbox::accept(const net::LogChunk &chunk) {
    auto index = static_cast<size_t>(chunk.file);
    if (index >= _nextSeq.size() || chunk.seq != _nextSeq[index]) {
        return Result::OutOfOrder;
    }
    ++_nextSeq[index];
    if (_bytes[index] + chunk.text.size() > _maxBytesPerFile) {
        return Result::Full;
    }
    std::error_code ec;
    std::filesystem::create_directories(_folder, ec);
    std::ofstream out(_folder / fileName(chunk.file), std::ios::binary | std::ios::app);
    out.write(chunk.text.data(), static_cast<std::streamsize>(chunk.text.size()));
    if (!out) {
        return Result::Failed;
    }
    _bytes[index] += chunk.text.size();
    _bytesWritten += chunk.text.size();
    return Result::Written;
}

std::string coopLogFolderName(const std::string &playerName) {
    std::string name;
    for (unsigned char c : playerName) {
        if (std::isalnum(c) || c == '-' || c == '_') {
            name += static_cast<char>(c);
        } else if (c == ' ') {
            name += '_';
        }
        // Anything else (dots, slashes, colons) could climb out of the folder: dropped.
    }
    while (!name.empty() && name.back() == '_') {
        name.pop_back();
    }
    while (!name.empty() && name.front() == '_') {
        name.erase(name.begin());
    }
    if (name.size() > 32) {
        name.resize(32);
    }
    return name.empty() ? std::string("player") : name;
}

std::filesystem::path coopLogSessionFolder(const std::filesystem::path &root) {
    auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local {};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local);
    return root / "coop-logs" / stamp;
}

} // namespace game

} // namespace reone
