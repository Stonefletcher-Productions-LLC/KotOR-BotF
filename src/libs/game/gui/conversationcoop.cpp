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

// Co-op fork: the parts of Conversation that upstream does not have. The
// conversation itself is upstream's (gui/conversation.cpp); it calls in here
// through a few marked hooks (eval/spec/hook_census.md):
//  - fixed-step entry timing (updateSimulation);
//  - the co-op client's replica of the host's conversation;
//  - the harness and diagnostics API (inspectionState, pickReplyAtRow,
//    endHistory), and SetDialogPlaceableCamera, which the host replicates.

#include "reone/game/gui/conversation.h"

#include "reone/game/coopsession.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/module.h"
#include "reone/system/logutil.h"

using namespace reone::resource;

namespace reone {

namespace game {

// The camera angles of the replica's entries follow the host's rules, from
// the same seed. Matches the first-shot angle in conversation.cpp.
static constexpr int kReplicaFirstShotCameraAngle = 2;
static constexpr size_t kMaxEndHistory = 256;
// A replica's pick holds further picks of the same entry this long at most
// (a reply that leads back to the same entry shows no new one).
static constexpr std::chrono::milliseconds kReplicaPickHold {1000};

void Conversation::updateSimulation(float dt) {
    if (_replica) {
        return;
    }
    if (_dialog && !_owner.empty() && !_owner.resolve()) {
        // The owner vanished mid-conversation.
        finish();
        return;
    }
    // The first line waits for the dialog gate (upstream #494), checked once
    // per step as Conversation::update checks it per frame.
    if (_unspokenStartEntry) {
        if (_game.passDialogGate()) {
            const int entry = *_unspokenStartEntry;
            _unspokenStartEntry.reset();
            loadEntry(entry, true);
        }
        return;
    }
    if (_currentVoice != _timedVoice) {
        _timedVoice = _currentVoice;
        _voiceElapsed = 0.0f;
    }
    if (_currentVoice) {
        _voiceElapsed += dt;
    }
    updateEntryTiming(dt);
}

bool Conversation::isVoicePlaying() const {
    if (!_currentVoice) {
        return false;
    }
    if (!_fixedStepTiming) {
        return _currentVoice->isPlaying();
    }
    // A voice started since the last step has had no time yet.
    const float elapsed = _currentVoice == _timedVoice ? _voiceElapsed : 0.0f;
    return elapsed < _currentVoice->duration();
}

bool Conversation::isReplyListShown() const {
    return _entryEnded && !_autoPickFirstReply && !_replies.empty();
}

bool Conversation::pickReplyAtRow(int row) {
    if (row < 0 || row >= static_cast<int>(listedReplyCount())) {
        return false;
    }
    pickReply(row);
    return true;
}

void Conversation::recordEnd(bool aborted) {
    if (!isRunning()) {
        return;
    }
    EndRecord record;
    record.dialog = _dialog->resRef;
    const auto &entries = _dialog->entries;
    if (_currentEntry && !entries.empty() && _currentEntry >= entries.data() && _currentEntry < entries.data() + entries.size()) {
        record.entry = static_cast<int>(_currentEntry - entries.data());
    }
    record.normal = !aborted;
    record.tick = _game.tickCount();
    if (_endHistory.size() >= kMaxEndHistory) {
        _endHistory.erase(_endHistory.begin());
    }
    _endHistory.push_back(std::move(record));
}

// Co-op replica

bool Conversation::handleReplicaInput(const input::Event &event) {
    return event.type == input::EventType::MouseButtonDown && event.button.button == input::MouseButton::Left;
}

void Conversation::pickReplicaReply(int index) {
    // A co-op client watches: the host picks, unless the host handed this
    // player the terminal (then the pick goes to the host).
    auto *coop = _game.coop();
    if (!coop) {
        return;
    }
    // One pick an entry: the host's answer shows a moment later (the round
    // trip and the picture's delay), and a second press meanwhile would pick
    // a reply of the entry after, at the same row, unseen.
    const int entry = currentEntryIndex();
    const auto now = std::chrono::steady_clock::now();
    if (entry >= 0 && entry == _replicaPickEntry && now - _replicaPickAt < kReplicaPickHold) {
        debug(LogChannel::Conversation, "Reply %d not sent: a pick for entry %d is on its way", index, entry);
        return;
    }
    if (!coop->clientPickReply(index)) {
        debug(LogChannel::Conversation, "Reply %d not sent: this player has no terminal", index);
        return;
    }
    _replicaPickEntry = entry;
    _replicaPickAt = now;
}

void Conversation::startReplica(const std::shared_ptr<Dialog> &dialog, const std::shared_ptr<Object> &owner) {
    if (_replica && _dialog) {
        endReplica();
    }
    ++_generation;
    debug(LogChannel::Conversation, "Start replica %s", dialog->resRef);
    _replica = true;
    _paused = false;
    _dialog = dialog;
    _owner = owner;
    _currentEntry = nullptr;
    _shotCamera = CameraType::Dialog;
    _animatedView = false;
    seedCameraAngles();
    _replies.clear();
    _entryEnded = false;
    _replicaPickEntry = -1;
    if (owner) {
        owner->setIsInConversation(true);
    }
    loadCameraModel();
    onStart();
}

int Conversation::currentEntryIndex() const {
    if (!_dialog || !_currentEntry || _dialog->entries.empty() || _currentEntry < _dialog->entries.data() ||
        _currentEntry >= _dialog->entries.data() + _dialog->entries.size()) {
        return -1;
    }
    return static_cast<int>(_currentEntry - _dialog->entries.data());
}

void Conversation::showReplicaEntry(int entry, const std::vector<int> &replies, bool entryEnded,
                                    std::optional<int> placeableCamera) {
    if (!_replica || !_dialog || entry < 0 || entry >= static_cast<int>(_dialog->entries.size())) {
        return;
    }
    bool newEntry = entry != currentEntryIndex();
    if (newEntry && _entryEnded) {
        // The entry before ended with its replies listed, and the host has
        // taken one: they go, with the top panel over them, as on the host.
        onReplicaRepliesWithdrawn();
    }
    if (newEntry) {
        _currentEntry = &_dialog->getEntry(entry);
        _entryEnded = false;
        _replicaPickEntry = -1; // the host moved on: this entry's replies may be picked
        setMessage(_game.substituteCustomTokens(_currentEntry->text));
    }
    _placeableCamera = placeableCamera;
    std::vector<const Dialog::EntryReply *> listed;
    for (int index : replies) {
        if (index >= 0 && index < static_cast<int>(_dialog->replies.size())) {
            listed.push_back(&_dialog->getReply(index));
        }
    }
    // A sole reply whose text resolves to nothing is taken when the entry ends.
    const bool autoPick = listed.size() == 1ll && _game.substituteCustomTokens(listed.front()->text).empty();
    // The host's state comes again whenever any of it changes (the entry
    // ending, a camera cut): the same replies again are left as listed, so
    // the list is not built anew under the pointer and keeps its selection.
    if (newEntry || listed != _replies || autoPick != _autoPickFirstReply) {
        _replies = std::move(listed);
        _autoPickFirstReply = autoPick;
        refreshReplies();
    }
    if (newEntry) {
        // The entry before is over, whether or not its end showed here. A
        // host that skips a line stops its voice, ends it and takes its sole
        // empty reply in one step (always so in an animated cutscene), so the
        // next entry is the first this replica hears of the skip. An entry
        // without a voice of its own leaves the one before playing
        // (loadVoiceOver), and a voice still decoding would start late: the
        // skipped line went on over the host's next ones (v0.2.17 playtest).
        stopVoice();
        // MERGE-NOTE: the replica plays the entry's own sound, without the
        // TSL sound variation number the host draws.
        // Decoded off the main thread: the host times the line, so nothing
        // here waits on the voice, and its decode is not this frame's to pay.
        loadVoiceOver(_currentEntry->sound, true);
        // The replica frames its entries by the host's rules. The drawn
        // camera angle is the replica's own draw from the same seed, not
        // replicated; it can differ from the host's after reply lists the
        // replica never saw.
        const int drawnAngle = drawCameraAngle();
        int &angle = _entryCameraAngles.try_emplace(entry, _currentEntry->cameraAngle).first->second;
        if (angle == 0) {
            angle = _firstEntryShot ? kReplicaFirstShotCameraAngle : drawnAngle;
        }
        _firstEntryShot = false;
        _entryCameraAngle = angle;
        if (isAnimatedCameraShot()) {
            _animatedView = true;
        } else {
            takeCameraShot(*_currentEntry, _entryCameraAngle);
        }
        applyShotVideoEffect();
        onLoadEntry();
    }
    if (entryEnded && !_entryEnded) {
        _entryEnded = true;
        stopVoice();
        onEntryEnded();
    }
}

void Conversation::giveWayToHost() {
    if (!_replica && isRunning()) {
        finish(/*runsEndScript=*/false, /*aborted=*/true);
    }
}

void Conversation::endReplica() {
    if (!_replica) {
        return;
    }
    ++_generation;
    _entryEnded = true;
    _paused = false;
    _placeableCamera.reset();
    stopVoice();
    _lipAnimation.reset();
    _game.disableVideoEffect();
    if (_dialog) {
        onFinish();
    }
    if (auto owner = _owner.resolve()) {
        owner->setIsInConversation(false);
    }
    _replica = false;
    if (_game.currentScreen() == Game::Screen::Conversation) {
        _game.openInGame();
    }
}

} // namespace game

} // namespace reone
