/* Copyright (c) 2026 The reone project contributors */

// The host's logs: its quest journal and its message log.
//
// A guest's client runs no scripts. AddJournalQuestEntry, a conversation
// node's quest entry, the lines of a conversation and the feedback and combat
// lines all happen on the host, so a guest's Quests and Messages screens were
// empty (playtest 2026-12-07, "guest cant see quests", "guest cant see
// messages / dialogue"). The host sends each client its journal when it
// changes (JournalState) and the lines its message log gained (MessageLines).
// The client puts the journal in place of its own, again after each of its
// loads, and adds the lines to its own lists.

#include "reone/game/coopsession.h"

#include <algorithm>

#include "reone/game/game.h"
#include "reone/game/journal.h"
#include "reone/game/messagelog.h"

namespace reone {

namespace game {

using namespace net;

static constexpr uint64_t kJournalCheckTicks = 10;

// Journal

static JournalState coopJournalState(const Journal &journal) {
    JournalState state;
    for (const auto &quest : journal.quests()) {
        if (state.quests.size() >= kMaxJournalQuests) {
            break;
        }
        if (quest.plotId.empty() || quest.plotId.size() > kMaxPlotIdBytes) {
            continue;
        }
        JournalQuest entry;
        entry.plotId = quest.plotId;
        entry.state = quest.state;
        entry.date = quest.date;
        entry.time = quest.time;
        state.quests.push_back(std::move(entry));
    }
    return state;
}

void CoopSession::hostSendJournal() {
    uint64_t tick = _game.tickCount();
    bool due = _journalBytes.empty() || tick >= _journalCheckTick + kJournalCheckTicks;
    if (due) {
        _journalCheckTick = tick;
        _journalBytes = encode(coopJournalState(_game.journal()));
    }
    for (auto &[connection, client] : _clients) {
        if (client.welcomed && client.journalSent != _journalBytes) {
            client.journalSent = _journalBytes;
            send(connection, _journalBytes);
        }
    }
}

void CoopSession::clientApplyJournal() {
    if (!isClient() || !_hostJournal) {
        return;
    }
    std::vector<Journal::Quest> quests;
    quests.reserve(_hostJournal->quests.size());
    for (const auto &entry : _hostJournal->quests) {
        Journal::Quest quest;
        quest.plotId = entry.plotId;
        quest.state = entry.state;
        quest.date = entry.date;
        quest.time = entry.time;
        quests.push_back(std::move(quest));
    }
    // A load on this client (a module the host moved to) resets the journal:
    // the host's goes back in place.
    if (_game.journal().replaceQuests(std::move(quests))) {
        ++_journalsApplied;
    }
}

// Message log

void CoopSession::hostSendMessageLines() {
    const MessageLog &log = _game.messageLog();
    const auto &entries = log.entries();
    const auto &dialog = log.dialogEntries();
    for (auto &[connection, client] : _clients) {
        if (!client.welcomed) {
            continue;
        }
        MessageLines message;
        message.reset = !client.messagesStarted || client.messageClearsSent != log.clears();
        // The newest lines of a list are its last: what was written since
        // this client was last sent the log, or the whole log on a reset.
        size_t newEntries = entries.size();
        size_t newDialog = dialog.size();
        if (!message.reset) {
            newEntries = static_cast<size_t>(std::min<uint64_t>(log.entriesWritten() - client.messageEntriesSent, entries.size()));
            newDialog = static_cast<size_t>(std::min<uint64_t>(log.dialogEntriesWritten() - client.messageDialogSent, dialog.size()));
        }
        client.messagesStarted = true;
        client.messageClearsSent = log.clears();
        client.messageEntriesSent = log.entriesWritten();
        client.messageDialogSent = log.dialogEntriesWritten();
        if (!message.reset && newEntries == 0 && newDialog == 0) {
            continue;
        }
        for (size_t i = dialog.size() - newDialog; i < dialog.size(); ++i) {
            MessageLine line;
            line.dialog = true;
            line.speaker = dialog[i].speaker;
            line.text = dialog[i].text;
            message.lines.push_back(std::move(line));
        }
        for (size_t i = entries.size() - newEntries; i < entries.size(); ++i) {
            MessageLine line;
            line.type = entries[i].type;
            line.style = static_cast<uint8_t>(entries[i].style);
            line.buffer = static_cast<uint8_t>(entries[i].buffer);
            line.text = entries[i].text;
            message.lines.push_back(std::move(line));
        }
        send(connection, encode(message));
    }
}

static void addMessageLine(MessageLog &log, const MessageLine &line) {
    if (line.dialog) {
        log.addDialog(line.speaker, line.text);
    } else {
        log.add(line.type, static_cast<MessageLog::Style>(line.style), line.text,
                static_cast<MessageLog::Buffer>(line.buffer));
    }
}

void CoopSession::clientHandleMessageLines(const MessageLines &lines) {
    if (!isClient()) {
        return;
    }
    MessageLog &log = _game.messageLog();
    if (lines.reset) {
        // A join, or the host's log emptied by a load: its lists are the log.
        log.clear();
        _hostMessageLines.clear();
    }
    _messageClearsSeen = log.clears();
    for (const auto &line : lines.lines) {
        addMessageLine(log, line);
        _hostMessageLines.push_back(line);
        ++_messageLinesApplied;
    }
    while (_hostMessageLines.size() > kMaxMessageLines) {
        _hostMessageLines.pop_front();
    }
}

void CoopSession::clientRestoreMessageLines() {
    if (!isClient()) {
        return;
    }
    MessageLog &log = _game.messageLog();
    if (log.clears() == _messageClearsSeen) {
        return;
    }
    // This client's lists were emptied (its game reset for a load or a new
    // character) after the host's lines arrived: they go back.
    _messageClearsSeen = log.clears();
    for (const auto &line : _hostMessageLines) {
        addMessageLine(log, line);
    }
}

} // namespace game

} // namespace reone
