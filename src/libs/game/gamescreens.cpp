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

// The gameplay screens scripts open (store, level-up, upgrade bench,
// credits) and the movie queue. Behaviour notes: eval/spec/gui_screens.md.
//
// A script asks for a screen from inside a tick; the request is honoured at
// the start of a later tick (processPendingScreens), once the world view is
// showing. Trades, accepted levels and assembled upgrades run from the
// screens' buttons and the harness commands: the input/command path between
// ticks.

#include "reone/game/game.h"

#include "reone/game/coopsession.h"

#include <boost/format.hpp>

#include "reone/audio/mixer.h"
#include "reone/game/d20/classes.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/store.h"
#include "reone/game/party.h"
#include "reone/resource/provider/movies.h"
#include "reone/system/logutil.h"

namespace reone {

namespace game {

bool Game::pendingScreenMayOpen() const {
    return _screen == Screen::InGame && _module && !_movie && _nextModule.empty();
}

void Game::processPendingScreens() {
    if (!pendingScreenMayOpen()) {
        return;
    }
    if (_pendingLevelUp) {
        _pendingLevelUp = false;
        auto player = _party.player();
        if (player && player->isLevelUpPending()) {
            openLevelUp(player);
        }
    }
}

// --- Level-up ---------------------------------------------------------------

bool Game::requestLevelUpScreen() {
    auto player = _party.player();
    if (!player || !player->isLevelUpPending()) {
        return false;
    }
    _pendingLevelUp = true;
    return true;
}

std::string Game::levelUpThroughScreen(const std::shared_ptr<Creature> &member, bool recommended, int prestigeClass,
                                       const LevelUpPlan *plan) {
    if (!member || !member->isLevelUpPending()) {
        return "";
    }
    int before = member->attributes().getAggregateLevel();
    int beforeMaxHP = member->maxHitPoints();
    int beforeMaxFP = member->maxForcePoints();
    openLevelUp(member);
    if (!_charGen || _screen != Screen::CharacterGeneration) {
        return "";
    }
    CharacterGeneration &charGen = *_charGen;
    LevelUpMenu &menu = charGen.levelUpMenu();
    std::string steps;
    // The K2 prestige step (K2 systems merge), when the level-up opens on it.
    if (charGen.isPrestigeScreenOpen()) {
        auto &prestige = charGen.prestige();
        if (prestigeClass >= 0 && prestige.select(static_cast<ClassType>(prestigeClass)) && prestige.accept()) {
            steps += str(boost::format(" prestige=%d") % prestigeClass);
        } else {
            prestige.skip();
            steps += " prestige=declined";
        }
    }
    // Each step as a player takes it: open it, Recommended, Accept.
    if (menu.hasAttributes()) {
        charGen.openAbilities();
        if (plan && !plan->attributes.empty()) {
            std::string raised;
            for (auto ability : plan->attributes) {
                while (charGen.abilities().addPoint(ability)) {
                    raised += (raised.empty() ? "" : ",") + std::to_string(static_cast<int>(ability));
                }
            }
            steps += " attributes[" + raised + "]";
        } else {
            charGen.abilities().applyRecommended();
            steps += " attributes";
        }
        if (!charGen.abilities().accept()) {
            charGen.openSteps();
        }
    }
    charGen.openSkills();
    if (plan && !plan->skills.empty()) {
        std::string raised;
        for (auto skill : plan->skills) {
            while (charGen.skills().addPoint(skill)) {
                raised += (raised.empty() ? "" : ",") + std::to_string(static_cast<int>(skill));
            }
        }
        steps += " skills[" + raised + "]";
    } else {
        if (recommended) {
            charGen.skills().applyRecommended();
        }
        steps += " skills";
    }
    charGen.skills().accept();
    if (menu.hasFeats()) {
        charGen.openFeats();
        if (plan && !plan->feats.empty()) {
            std::string chosen;
            for (auto feat : charGen.feats().applyPlan(plan->feats)) {
                chosen += (chosen.empty() ? "" : ",") + std::to_string(static_cast<int>(feat));
            }
            steps += " feats[" + chosen + "]";
        } else {
            charGen.feats().applyRecommended();
        }
        // Upstream's accept() says when picks are left; ask first.
        if (charGen.feats().remainingPicks() == 0) {
            charGen.feats().accept();
            steps += " feats";
        } else {
            charGen.openSteps();
        }
    }
    if (menu.hasPowers()) {
        charGen.openPowers();
        if (plan && !plan->powers.empty()) {
            std::string chosen;
            for (auto power : charGen.powers().applyPlan(plan->powers)) {
                chosen += (chosen.empty() ? "" : ",") + std::to_string(static_cast<int>(power));
            }
            steps += " powers[" + chosen + "]";
        } else {
            charGen.powers().applyRecommended();
        }
        if (charGen.powers().accept()) {
            steps += " powers";
        } else {
            charGen.openSteps();
        }
    }
    charGen.finish();
    auto clazz = member->attributes().getEffectiveClass();
    return str(boost::format("levelup %s %d -> %d class=%d hp=%d->%d fp=%d->%d steps:%s%s") %
               member->tag() % before % member->attributes().getAggregateLevel() %
               static_cast<int>(clazz) % beforeMaxHP % member->maxHitPoints() %
               beforeMaxFP % member->maxForcePoints() % steps %
               (member->isLevelUpPending() ? " (another level pending)" : ""));
}

// --- Store ------------------------------------------------------------------

void Game::openStore(const std::shared_ptr<Store> &store, const std::shared_ptr<Creature> &customer,
                     int bonusMarkUp, int bonusMarkDown) {
    if (!store) {
        return;
    }
    store->setBonusMarks(bonusMarkUp, bonusMarkDown);
    openStore(store);
    if (_screen == Screen::Store && customer) {
        _storeSession.open(store, customer);
    }
}

StoreSession::Result Game::storeBuy(const std::shared_ptr<Item> &item) {
    // The local player is the host (co-op item 4); a networked client's
    // request would name its own creature here.
    return _storeSession.buy(item, _party.getLeader().get());
}

StoreSession::Result Game::storeSell(const std::shared_ptr<Item> &item) {
    return _storeSession.sell(item, _party.getLeader().get());
}

// --- Upgrade bench ----------------------------------------------------------

void Game::closeUpgradeScreen() {
    if (_upgrade && _upgrade->guest()) {
        // The guest closed its bench: tell the host, then drop the stand-ins.
        if (_coop && _coop->isClient()) {
            _coop->clientBenchClose();
        }
        _upgrade->leaveGuest();
    }
    if (_upgrade) {
        _upgrade->bench().cancel();
    }
    if (_screen == Screen::Upgrade) {
        openInGame();
    }
}

void Game::showGuestBench() {
    if (!_coop || !_coop->isClient() || !_coop->benchScreen().open()) {
        return;
    }
    if (!_upgrade) {
        _upgrade = tryLoadGUI<GuestBenchGUI>();
    }
    if (!_upgrade) {
        return;
    }
    if (_screen == Screen::Upgrade && _upgrade->guest()) {
        _upgrade->refreshGuest();
        return;
    }
    stopMovement();
    setRelativeMouseMode(false);
    setCursorType(resource::CursorType::Default);
    _upgrade->openGuest();
    changeScreen(Screen::Upgrade);
}

void Game::closeGuestBench() {
    if (!_upgrade || !_upgrade->guest()) {
        return;
    }
    _upgrade->leaveGuest();
    if (_screen == Screen::Upgrade) {
        openInGame();
    }
}

bool Game::assembleUpgrades() {
    if (!_upgrade) {
        return false;
    }
    auto &bench = _upgrade->bench();
    auto item = bench.item();
    std::string wearer;
    if (item && _coop && _coop->pairedMode() && _coop->hostItemWornByGuest(item->id(), wearer)) {
        return false;
    }
    return bench.assemble();
}

// --- Movie queue ------------------------------------------------------------

void Game::skipMovie() {
    if (!_movie) {
        return;
    }
    if (_coop && _coop->isClient()) {
        // Design item 7: only the host can skip.
        return;
    }
    // A queued movie flagged not skippable ignores the skip.
    if (!_movieSkippable) {
        return;
    }
    _movie->finish();
}

} // namespace game

} // namespace reone
