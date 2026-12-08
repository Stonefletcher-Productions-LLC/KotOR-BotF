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

#include "reone/game/coopcommandfeedback.h"

#include <algorithm>

using namespace reone::net;

namespace reone {

namespace game {

namespace {

/** How many commands the guest keeps at most (the host answers every one within a tick or two). */
constexpr size_t kMaxRecords = 64;
/** The window the order rate is counted over. */
constexpr double kRateWindowSeconds = 1.0;

} // namespace

CoopRepeat coopCommandRepeat(const Command &command) {
    switch (command.type) {
    case CommandType::Cancel:
        // Clear one action: each press takes another off the queue.
        return command.param == 2 ? CoopRepeat::Always : CoopRepeat::WhileUnanswered;
    case CommandType::MoveTo:
    case CommandType::Attack:
    case CommandType::UseItem:
    case CommandType::UseFeat:
    case CommandType::UsePower:
    case CommandType::SetMine:
    case CommandType::SwitchWeapons:
    case CommandType::StoreBuy:
    case CommandType::StoreSell:
    case CommandType::BenchCraft:
        return CoopRepeat::Spaced;
    case CommandType::PickSlot:
    case CommandType::LevelUp:
    case CommandType::OfferAnswer:
    case CommandType::PazaakResult:
    case CommandType::PickReply:
    case CommandType::MiniGameQuit:
    case CommandType::ReturnTrip:
    case CommandType::Regroup:
        return CoopRepeat::OneAtATime;
    default:
        return CoopRepeat::WhileUnanswered;
    }
}

bool coopCommandIsOrder(CommandType type) {
    switch (type) {
    case CommandType::MoveTo:
    case CommandType::Attack:
    case CommandType::UseObject:
    case CommandType::OpenDoor:
    case CommandType::Cancel:
    case CommandType::UseItem:
    case CommandType::UseFeat:
    case CommandType::UsePower:
    case CommandType::UseSkill:
    case CommandType::SwitchWeapons:
    case CommandType::SetMine:
    case CommandType::DisarmTrap:
        return true;
    default:
        return false;
    }
}

std::optional<QueueEntry> coopPendingQueueEntry(const Command &command) {
    QueueEntry entry;
    switch (command.type) {
    case CommandType::Attack:
        entry.kind = kQueueAttack;
        return entry;
    case CommandType::UseFeat:
        entry.kind = kQueueFeat;
        entry.param = static_cast<uint16_t>(command.param);
        return entry;
    case CommandType::UsePower:
        // A lightsaber form is chosen with no target and is no queued action.
        if (command.target == 0) {
            return std::nullopt;
        }
        entry.kind = kQueueSpell;
        entry.param = static_cast<uint16_t>(command.param);
        return entry;
    case CommandType::SwitchWeapons:
        entry.kind = kQueueSwap;
        return entry;
    default:
        return std::nullopt;
    }
}

QueueEntry coopItemUseQueueEntry(uint16_t spell) {
    return QueueEntry {kQueueSpell, spell};
}

std::string coopRejectionNotice(CommandReject reason) {
    switch (reason) {
    case CommandReject::NoSlot:
        return "You have no character to command yet";
    case CommandReject::NotControlled:
        return "That is not your character";
    case CommandReject::ActorUnavailable:
        return "Your character cannot act now";
    case CommandReject::TargetInvalid:
        return "Not a valid target now";
    case CommandReject::TargetTooFar:
        return "Too far away";
    case CommandReject::PointInvalid:
        return "Cannot do that there";
    case CommandReject::Busy:
        // The host's scene or load, or a scene that holds this player's own
        // character (it takes no orders until the scene lets it go).
        return "Not now: a scene or a load is running";
    case CommandReject::RateLimited:
        return "Too many orders at once: slow down";
    case CommandReject::NotSupported:
        return "The host cannot do that";
    case CommandReject::FeatUnavailable:
        return "Your character cannot use that feat now";
    case CommandReject::PowerUnavailable:
        return "Your character cannot use that power now";
    case CommandReject::SkillUnavailable:
        return "Your character cannot use that skill here";
    case CommandReject::NotEnoughCredits:
        return "Not enough credits";
    case CommandReject::StoreClosed:
        return "The store is closed";
    case CommandReject::GuestsCannotRace:
        return "Only the host can start this";
    case CommandReject::NotYourTerminal:
        return "The host operates this terminal";
    case CommandReject::MiniGameBusy:
        return "A minigame is running already";
    case CommandReject::ItemEquippedByPlayer:
        return "Another player has that equipped";
    default:
        // None; a stale answer to a prompt or a container that has closed
        // meanwhile; or a refusal the host explains in a notice of its own.
        return std::string();
    }
}

bool CoopCommandFeedback::same(const Command &a, const Command &b) {
    return a.type == b.type && a.actor == b.actor && a.target == b.target && a.param == b.param && a.run == b.run &&
           a.item == b.item && a.point.x == b.point.x && a.point.y == b.point.y && a.point.z == b.point.z;
}

CoopCommandFeedback::Admission CoopCommandFeedback::admit(const Command &command) {
    const CoopRepeat repeat = coopCommandRepeat(command);
    if (repeat != CoopRepeat::Always) {
        for (auto it = _records.rbegin(); it != _records.rend(); ++it) {
            bool twin = false;
            switch (repeat) {
            case CoopRepeat::OneAtATime:
                twin = !it->answered && it->command.type == command.type;
                break;
            case CoopRepeat::WhileUnanswered:
                twin = !it->answered && same(it->command, command);
                break;
            case CoopRepeat::Spaced:
                twin = same(it->command, command) && _now - it->at < static_cast<double>(kCoopRepeatInterval);
                break;
            default:
                break;
            }
            if (twin) {
                ++_coalesced;
                return {Verdict::Coalesced, it->command.seq};
            }
        }
    }
    if (coopCommandIsOrder(command.type)) {
        int recent = 0;
        for (const auto &record : _records) {
            if (coopCommandIsOrder(record.command.type) && _now - record.at < kRateWindowSeconds) {
                ++recent;
            }
        }
        if (recent >= kCoopClientOrdersPerSecond) {
            ++_throttled;
            return {Verdict::Throttled, 0};
        }
    }
    return {Verdict::Send, 0};
}

void CoopCommandFeedback::sent(const Command &command, std::optional<QueueEntry> shownAs) {
    if (command.type == CommandType::Cancel) {
        // The player's own order to clear: what was pending goes at once
        // (the host's queue as shown follows when the host has cleared it).
        if (command.param == 2) {
            for (auto it = _records.rbegin(); it != _records.rend(); ++it) {
                if (it->entryLive) {
                    it->entryLive = false;
                    break;
                }
            }
        } else {
            for (auto &record : _records) {
                record.entryLive = false;
            }
        }
    }
    Record record;
    record.command = command;
    record.at = _now;
    record.entry = shownAs ? shownAs : coopPendingQueueEntry(command);
    record.entryLive = record.entry.has_value();
    _records.push_back(std::move(record));
    while (_records.size() > kMaxRecords) {
        _records.pop_front();
    }
}

void CoopCommandFeedback::unsent(uint32_t seq) {
    _records.erase(std::remove_if(_records.begin(), _records.end(),
                                  [seq](const Record &record) { return record.command.seq == seq; }),
                   _records.end());
}

CoopCommandFeedback::Outcome CoopCommandFeedback::result(const CommandResult &result) {
    Outcome outcome;
    for (auto &record : _records) {
        if (record.command.seq != result.seq || record.answered) {
            continue;
        }
        record.answered = true;
        record.accepted = result.accepted;
        record.hostTick = result.hostTick;
        record.answeredAt = _now;
        _lastAnswerSeconds = static_cast<float>(_now - record.at);
        if (!result.accepted && record.entryLive) {
            record.entryLive = false;
            outcome.pendingRemoved = true;
        }
        outcome.known = true;
        outcome.command = record.command;
        break;
    }
    if (unanswered() == 0) {
        _slowTold = false;
    }
    return outcome;
}

void CoopCommandFeedback::update(float dt, uint32_t shownTick) {
    _now += static_cast<double>(std::max(0.0f, dt));
    for (auto it = _records.begin(); it != _records.end();) {
        if (!it->answered && _now - it->at > static_cast<double>(kCoopCommandLostSeconds)) {
            ++_lostPending;
            ++_lostTotal;
            it = _records.erase(it);
            continue;
        }
        if (it->entryLive && it->answered && it->accepted &&
            (shownTick >= it->hostTick || _now - it->answeredAt > static_cast<double>(kCoopPendingSettleSeconds))) {
            it->entryLive = false;
        }
        ++it;
    }
    if (unanswered() == 0) {
        _slowTold = false;
    }
    prune();
}

void CoopCommandFeedback::setEpoch(uint32_t generation, uint32_t connection) {
    if (_epochSet && generation == _generation && connection == _connection) {
        return;
    }
    bool first = !_epochSet;
    _epochSet = true;
    _generation = generation;
    _connection = connection;
    if (!first) {
        reset();
    }
}

void CoopCommandFeedback::reset() {
    _records.clear();
    _slowTold = false;
    _lostPending = 0;
}

void CoopCommandFeedback::prune() {
    // An answered command is kept while it still counts: for the order rate,
    // for a spaced repeat, or as a pending queue entry.
    _records.erase(std::remove_if(_records.begin(), _records.end(),
                                  [this](const Record &record) {
                                      return record.answered && !record.entryLive && _now - record.at >= kRateWindowSeconds;
                                  }),
                   _records.end());
    for (auto it = _notices.begin(); it != _notices.end();) {
        if (_now - it->second >= static_cast<double>(kCoopNoticeRepeatSeconds)) {
            it = _notices.erase(it);
        } else {
            ++it;
        }
    }
}

std::vector<CoopShownQueueEntry> CoopCommandFeedback::queue(const std::vector<QueueEntry> &host) const {
    std::vector<CoopShownQueueEntry> shown;
    for (const auto &entry : host) {
        if (shown.size() >= kMaxQueueEntries) {
            return shown;
        }
        shown.push_back({entry, false});
    }
    for (const auto &record : _records) {
        if (shown.size() >= kMaxQueueEntries) {
            break;
        }
        if (record.entryLive && record.entry) {
            shown.push_back({*record.entry, true});
        }
    }
    return shown;
}

bool CoopCommandFeedback::noticeDue(const std::string &text) {
    if (text.empty()) {
        return false;
    }
    auto it = _notices.find(text);
    if (it != _notices.end() && _now - it->second < static_cast<double>(kCoopNoticeRepeatSeconds)) {
        return false;
    }
    _notices[text] = _now;
    return true;
}

bool CoopCommandFeedback::takeSlow() {
    if (_slowTold || oldestWait() < kCoopCommandSlowSeconds) {
        return false;
    }
    _slowTold = true;
    return true;
}

int CoopCommandFeedback::takeLost() {
    int lost = _lostPending;
    _lostPending = 0;
    return lost;
}

size_t CoopCommandFeedback::unanswered() const {
    return static_cast<size_t>(std::count_if(_records.begin(), _records.end(),
                                             [](const Record &record) { return !record.answered; }));
}

size_t CoopCommandFeedback::pendingEntries() const {
    return static_cast<size_t>(std::count_if(_records.begin(), _records.end(),
                                             [](const Record &record) { return record.entryLive; }));
}

float CoopCommandFeedback::oldestWait() const {
    for (const auto &record : _records) {
        if (!record.answered) {
            return static_cast<float>(_now - record.at);
        }
    }
    return 0.0f;
}

} // namespace game

} // namespace reone
