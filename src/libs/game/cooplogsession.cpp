/* Copyright (c) 2026 The reone project contributors */

// Sharing logs with the host (cooplogshare.h, docs/COOP.md). A guest whose
// player agreed in the start-up prompt streams its logs to the host, paced so
// the game's own traffic goes first; the host writes each guest's into a
// folder of its own under coop-logs.

#include "reone/game/coopsession.h"

#include "reone/game/game.h"
#include "reone/system/logutil.h"

using namespace reone::net;

namespace reone {

namespace game {

namespace {

/** How often a guest sends the next part of its logs. */
constexpr auto kLogSendEvery = std::chrono::milliseconds(250);
/** Chunks per send: at most 4 x 8 KiB every quarter second, 128 KiB/s. */
constexpr int kLogChunksPerSend = 4;
/** No chunk goes while this much (bytes) waits to reach the host: game traffic first. */
constexpr size_t kLogSendBacklogBytes = 16 * 1024;

} // namespace

// Client

void CoopSession::clientUpdateLogShare() {
    if (!_game.coopLogConsent().share) {
        if (_logFeed) {
            _logFeed->setPaused(true);
        }
        return; // opt-in: the player has not agreed (or took it back)
    }
    if (_clientState != ClientState::Joined || !_transport || _config.logFile.empty()) {
        return;
    }
    if (!_logFeed) {
        std::vector<CoopLogOutbox::Source> sources {
            {LogFile::Current, _config.logFile},
            {LogFile::Previous, previousLogPath(_config.logFile)}};
        // The files are read on the feed's thread: none of it on this one.
        _logFeed = std::make_unique<CoopLogFeed>(std::make_unique<CoopLogOutbox>(std::move(sources), coopLogSecrets()),
                                                 static_cast<size_t>(kLogChunksPerSend), kLogSendEvery);
        info("Co-op: sharing this game's log with the host (the player agreed; coop_logshare.json)");
    } else {
        _logFeed->setPaused(false);
    }
    if (!_logShareAnnounced && _game.currentScreen() == Game::Screen::InGame) {
        // Once there is a HUD to show it on: a reminder that the log is shared.
        _logShareAnnounced = true;
        showNotice(NoticeKind::Info, "Your game log is shared with the host, for bug reports");
    }
    auto now = std::chrono::steady_clock::now();
    if (now < _logSendNext) {
        return;
    }
    _logSendNext = now + kLogSendEvery;
    if (!_logFeed->hasReady()) {
        return; // nothing read: spare a transport status query
    }
    size_t pending = _transport->pendingBytes(_hostConnection);
    for (int i = 0; i < kLogChunksPerSend && pending < kLogSendBacklogBytes; ++i) {
        auto chunk = _logFeed->take();
        if (!chunk) {
            break;
        }
        auto encoded = encode(*chunk);
        pending += encoded.size();
        send(_hostConnection, encoded);
    }
}

// Host

void CoopSession::hostHandleLogChunk(HostClient &client, const LogChunk &chunk) {
    if (_config.logInbox.empty()) {
        return; // this host keeps no logs
    }
    auto it = _logInboxes.find(client.clientId);
    if (it == _logInboxes.end()) {
        auto folder = _config.logInbox / coopLogFolderName(client.name);
        it = _logInboxes.emplace(client.clientId, CoopLogInbox(folder)).first;
        info("Co-op: " + client.name + " shares their log; it goes to " + folder.string());
    }
    auto &inbox = it->second;
    switch (inbox.accept(chunk)) {
    case CoopLogInbox::Result::Written:
        break;
    case CoopLogInbox::Result::OutOfOrder:
        hostViolation(client, "a log chunk out of order");
        break;
    case CoopLogInbox::Result::Full:
        break; // past the cap: the rest is dropped
    case CoopLogInbox::Result::Failed:
        warn("Co-op: cannot write " + client.name + "'s shared log to " + inbox.folder().string());
        _config.logInbox.clear(); // a full or read-only disk: stop trying, keep playing
        break;
    }
}

} // namespace game

} // namespace reone
