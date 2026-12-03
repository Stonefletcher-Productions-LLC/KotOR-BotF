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

#include "reone/game/combatqueue.h"

#include "reone/game/action.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/action/usetalentonobject.h"
#include "reone/game/combat.h"
#include "reone/game/d20/spell.h"
#include "reone/game/game.h"
#include "reone/game/object.h"
#include "reone/game/object/creature.h"
#include "reone/game/savedruntime.h"
#include "reone/system/smallvector.h"

namespace reone {

namespace game {

namespace combatqueue {

net::QueueKind kindForActionType(ActionType type) {
    switch (type) {
    case ActionType::AttackObject:
        return net::kQueueAttack;
    case ActionType::SwitchWeapons:
        return net::kQueueSwap;
    case ActionType::UseFeat:
        return net::kQueueFeat;
    case ActionType::CastSpellAtObject:
        return net::kQueueSpell;
    default:
        return net::kQueueOther;
    }
}

net::QueueEntry entryFor(const Action &action) {
    // A talent the party AI picked is a dispatcher: show what it runs.
    if (action.type() == ActionType::UseTalentOnObject) {
        const auto &sub = static_cast<const UseTalentOnObjectAction &>(action).subAction();
        if (sub) {
            return entryFor(*sub);
        }
        return {net::kQueueOther, 0};
    }
    net::QueueEntry entry;
    entry.kind = kindForActionType(action.type());
    if (entry.kind == net::kQueueFeat) {
        entry.param = static_cast<uint16_t>(static_cast<const UseFeatAction &>(action).feat());
    } else if (entry.kind == net::kQueueSpell) {
        const auto &spell = static_cast<const CastSpellAtObjectAction &>(action).spell();
        entry.param = spell ? static_cast<uint16_t>(spell->type) : 0;
    }
    return entry;
}

// MERGE-NOTE: built as upstream's HUD builds the host's own queue
// (HUD::refreshActionQueueItems): the round action under way, then each entry
// the round dispatcher still has pending. A slot the HUD draws no icon for
// is left out.
static std::optional<net::QueueEntry> pendingEntry(const Combat::PendingEntry &entry, bool dispatcher) {
    switch (entry.type) {
    case SavedScheduledAction::kAttackType:
        return net::QueueEntry {net::kQueueAttack, 0};
    case SavedScheduledAction::kCastSpellType:
    case SavedScheduledAction::kItemCastSpellType:
    case SavedScheduledAction::kFeatAttackType:
        if (entry.command) {
            return entryFor(entry.command->get().combatAction());
        }
        return std::nullopt;
    case SavedScheduledAction::kSwitchWeaponsType:
        if (dispatcher) {
            return net::QueueEntry {net::kQueueSwap, 0};
        }
        return std::nullopt;
    default:
        return std::nullopt;
    }
}

std::vector<net::QueueEntry> entriesOf(const Game &game, const Creature &creature) {
    std::vector<net::QueueEntry> entries;
    auto add = [&entries](std::optional<net::QueueEntry> entry) {
        if (entry && entry->kind != net::kQueueOther && entries.size() < net::kMaxQueueEntries) {
            entries.push_back(*entry);
        }
    };
    const auto &combat = game.combat();
    const auto current = combat.currentRoundAction(creature);
    SmallVector<Combat::PendingEntry, net::kMaxQueueEntries> pending;
    combat.pendingScheduled(creature, pending);
    bool currentShown = false;
    for (const auto &node : creature.actions().nodes) {
        if (entries.size() >= net::kMaxQueueEntries) {
            break;
        }
        if (!node->action || node->action->isCompleted() || node->action->isCancelled()) {
            continue;
        }
        const SavedActionType type = node->type();
        const bool dispatcher = type == SavedActionType::CombatDispatch;
        const bool cast = type == SavedActionType::CastSpell || type == SavedActionType::ItemCastSpell;
        if (((dispatcher && current) || cast || type == SavedActionType::AttackObject) && !currentShown) {
            currentShown = true;
            if (cast) {
                add(entryFor(node->action->combatAction()));
            } else if (current) {
                add(pendingEntry(*current, dispatcher));
            } else if (type == SavedActionType::AttackObject) {
                // Under upstream's rounds (#383) an attack can wait for its
                // round to start; it is still the attack the player queued.
                add(net::QueueEntry {net::kQueueAttack, 0});
            }
        }
        if (!dispatcher) {
            continue;
        }
        if (pending.empty()) {
            if (!currentShown) {
                add(net::QueueEntry {net::kQueueAttack, 0});
            }
            continue;
        }
        for (const auto &entry : pending) {
            add(pendingEntry(entry, true));
        }
    }
    return entries;
}

} // namespace combatqueue

} // namespace game

} // namespace reone
