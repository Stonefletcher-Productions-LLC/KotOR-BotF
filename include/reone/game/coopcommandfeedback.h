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

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "reone/net/protocol.h"

namespace reone {

namespace game {

// Guest's command feedback (v0.2.14 playtest): what a co-op guest keeps about
// the commands it sent until the host answers them, so a press is
// acknowledged in its own frame and a repeat neither floods the host nor is
// lost without a word. Pure: no Game, no network, so the tests drive it with
// a fake clock. Nothing here decides an outcome; the host does.

/** An identical order pressed again sooner than this is the same press (a double click, a held key). */
constexpr float kCoopRepeatInterval = 0.12f;
/**
 * Orders for the creature a guest sends per second at most: under the host's
 * kCoopMaxCommandsPerSecond (15), so the host refuses none for its rate.
 */
constexpr int kCoopClientOrdersPerSecond = 12;
/** A command unanswered for this long is a wait worth telling the player about. */
constexpr float kCoopCommandSlowSeconds = 0.75f;
/** A command unanswered for this long is given up: it no longer shows as pending or holds back a repeat. */
constexpr float kCoopCommandLostSeconds = 6.0f;
/** An accepted order shows as pending for this long at most while the host's queue catches up. */
constexpr float kCoopPendingSettleSeconds = 1.5f;
/** The same notice is not raised again sooner than this. */
constexpr float kCoopNoticeRepeatSeconds = 3.0f;

/** How a command pressed again is treated while an earlier one is on its way. */
enum class CoopRepeat {
    Always,          // every press is its own order (clear one action)
    Spaced,          // a press adds another, but not within kCoopRepeatInterval of the same one (attack, a power, buy)
    WhileUnanswered, // the same one again changes nothing until the host has answered (open this door, take this item)
    OneAtATime       // one of its kind at a time whatever it names (a reply pick, a prompt's answer)
};

CoopRepeat coopCommandRepeat(const net::Command &command);

/** Is this an order for the player's creature (counted against kCoopClientOrdersPerSecond), not a session request? */
bool coopCommandIsOrder(net::CommandType type);

/**
 * What the command shows as in the action queue while the host has not listed
 * it; none for one the queue never shows. An item use names its item, not the
 * spell the host's queue lists it by (combatqueue::entryFor): its sender gives
 * that entry (coopItemUseQueueEntry, CoopCommandFeedback::sent).
 */
std::optional<net::QueueEntry> coopPendingQueueEntry(const net::Command &command);

/**
 * An item use (a grenade, a medpac) as the host's queue lists it: the cast of
 * the item's spell (CastSpellAtObject, kQueueSpell), which the HUD draws with
 * the item's icon.
 */
net::QueueEntry coopItemUseQueueEntry(uint16_t spell);

/** What to tell the player about a refusal; empty for none. */
std::string coopRejectionNotice(net::CommandReject reason);

/** One slot of the guest's action queue as drawn. */
struct CoopShownQueueEntry {
    net::QueueEntry entry;
    bool pending {false}; // the guest's own, not yet in the host's queue as shown
};

class CoopCommandFeedback {
public:
    enum class Verdict {
        Send,      // goes to the host now
        Coalesced, // the same press as one on its way: acknowledged, not sent again
        Throttled  // too many orders this second: not sent
    };
    struct Admission {
        Verdict verdict {Verdict::Send};
        uint32_t seq {0}; // Coalesced: the sequence number of the one on its way
    };
    struct Outcome {
        bool known {false};       // a command this kept
        net::Command command;     // which one
        bool pendingRemoved {false}; // its pending queue entry went with the refusal
    };

    /** May this command (not numbered yet) go out now? */
    Admission admit(const net::Command &command);
    /**
     * The command went out under command.seq. \p shownAs is what it shows as
     * in the action queue until the host lists it, where the command alone
     * does not say (an item use); otherwise coopPendingQueueEntry.
     */
    void sent(const net::Command &command, std::optional<net::QueueEntry> shownAs = std::nullopt);
    /** The command was not sent after all (the transport refused it). */
    void unsent(uint32_t seq);
    /** The host's answer arrived. */
    Outcome result(const net::CommandResult &result);
    /**
     * A frame passed. shownTick is the host tick the guest's picture shows:
     * an accepted order's pending entry goes once the picture has reached
     * the tick the host took it at, for the host's queue lists it from there.
     */
    void update(float dt, uint32_t shownTick);
    /**
     * The world the commands were for: a module visit and a connection. A
     * change forgets everything on its way (the host answers none of it).
     */
    void setEpoch(uint32_t generation, uint32_t connection);
    void reset();

    /** The host's queue as the guest's picture has it, then the guest's own pending orders, kMaxQueueEntries at most. */
    std::vector<CoopShownQueueEntry> queue(const std::vector<net::QueueEntry> &host) const;

    /** May this notice be raised now? False within kCoopNoticeRepeatSeconds of the same text. */
    bool noticeDue(const std::string &text);
    /** True once per wait: a command has gone unanswered for kCoopCommandSlowSeconds. */
    bool takeSlow();
    /** How many commands were given up unanswered since the last call. */
    int takeLost();

    size_t unanswered() const;
    size_t pendingEntries() const;
    /** Seconds the oldest unanswered command has waited; 0 with none. */
    float oldestWait() const;
    uint64_t coalesced() const { return _coalesced; }
    uint64_t throttled() const { return _throttled; }
    uint64_t lost() const { return _lostTotal; }
    /** Seconds from send to answer of the last answered command; -1 before any. */
    float lastAnswerSeconds() const { return _lastAnswerSeconds; }

private:
    struct Record {
        net::Command command;
        double at {0.0};
        bool answered {false};
        bool accepted {false};
        uint32_t hostTick {0};
        double answeredAt {0.0};
        std::optional<net::QueueEntry> entry;
        bool entryLive {false};
    };

    static bool same(const net::Command &a, const net::Command &b);
    void prune();

    std::deque<Record> _records;
    std::map<std::string, double> _notices;
    double _now {0.0};
    uint32_t _generation {0};
    uint32_t _connection {0};
    bool _epochSet {false};
    bool _slowTold {false};
    int _lostPending {0};
    uint64_t _coalesced {0};
    uint64_t _throttled {0};
    uint64_t _lostTotal {0};
    float _lastAnswerSeconds {-1.0f};
};

} // namespace game

} // namespace reone
