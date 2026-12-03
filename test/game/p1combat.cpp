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

// Playtest 1 combat fixes (batch P1-Combat, eval/spec/p1_combat.md).

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/scene.h"

#include "reone/game/action/attackobject.h"
#include "reone/game/action/wait.h"
#include "reone/game/attack.h"
#include "reone/game/combat.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/game/reputes.h"
#include "reone/resource/2da.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

// The K1 repute.2da rows that matter here: row index is the faction id, and
// there is no Player column (the Player row supplies it).
std::shared_ptr<TwoDA> makeK1Repute() {
    std::vector<std::string> columns {"label", "hostile_1", "friendly_1", "hostile_2", "friendly_2", "neutral"};
    std::vector<TwoDA::Row> rows {
        TwoDA::newRow("0", {"player", "0", "100", "0", "100", "50"}),
        TwoDA::newRow("1", {"hostile_1", "100", "0", "0", "0", "50"}),
        TwoDA::newRow("2", {"friendly_1", "0", "100", "0", "0", "50"}),
        TwoDA::newRow("3", {"hostile_2", "0", "0", "100", "0", "50"}),
        TwoDA::newRow("4", {"friendly_2", "0", "0", "0", "100", "50"}),
        TwoDA::newRow("5", {"neutral", "50", "50", "50", "50", "100"})};
    return std::make_shared<TwoDA>(std::move(columns), std::move(rows));
}

std::unique_ptr<Reputes> makeReputes(TestEngine &engine) {
    EXPECT_CALL(engine.resourceModule().twoDas(), get("repute"))
        .WillOnce(Return(makeK1Repute()));
    auto reputes = std::make_unique<Reputes>(engine.services().resource.twoDas);
    reputes->init();
    return reputes;
}

} // namespace

// Item 7: Trask's template is faction Neutral; with Trask leading the Sith
// looked friendly. A party member counts as the player faction. (Upstream's
// repute table already makes Neutral and Hostile_1 enemies, so the "neutral
// outside the party" half of our old test is gone; the party half stands.)
TEST(P1Combat, PartyMemberUsesPlayerFactionForReputation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto reputes = makeReputes(engine);

    auto pc = game.newCreature();
    pc->setFaction(Faction::Player);
    auto trask = game.newCreature();
    trask->setFaction(Faction::Neutral);
    auto sith = game.newCreature();
    sith->setFaction(Faction::Hostile1);

    // Outside the party Trask answers for his own faction.
    EXPECT_EQ(Faction::Neutral, trask->reputationFaction());

    game.party().addMember(kNpcPlayer, pc);
    game.party().addAvailableMember(0, trask);
    ASSERT_TRUE(game.party().addMember(0, trask));

    EXPECT_EQ(Faction::Player, trask->reputationFaction());
    EXPECT_TRUE(reputes->getIsEnemy(*sith, *trask));
    EXPECT_TRUE(reputes->getIsEnemy(*trask, *sith));
    EXPECT_TRUE(reputes->getIsFriend(*trask, *pc));
    EXPECT_TRUE(reputes->getIsFriend(*pc, *trask));
    // The stored faction is untouched.
    EXPECT_EQ(Faction::Neutral, trask->faction());

    // Leaving the party restores the template faction's view.
    game.party().removeMember(0);
    EXPECT_EQ(Faction::Neutral, trask->reputationFaction());
    EXPECT_FALSE(reputes->getIsFriend(*trask, *pc));
}

// T4: retired P1Combat.NoDamageWeaponHasNoBaseFloor: weaponBaseDamage and its one-point floor are gone on purpose: upstream's computeWeaponDamage (attack.cpp) rolls no dice for a NoDamage weapon and floors nothing, so end_onedam deals its +1

// Item 11: a round dropped before it finished (a leader switch clears every
// member's queue) left both sides in combat mode for good, with nothing to
// end it. Upstream's round outlives the cleared queue but runs out on its own
// (within one 3 s round), and the participants then leave combat: the
// softlock stays fixed under upstream's round model.
TEST(P1Combat, CancelledRoundLetsParticipantsLeaveCombat) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Upstream runs scripts and keeps creatures in an area.
    static NiceMock<scene::MockSceneGraph> sceneGraph; // outlives the test: the engine is shared
    ON_CALL(engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(sceneGraph));
    game.initLocalServices();
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto attacker = game.newCreature();
    area->add(attacker);
    auto target = game.newCreature();
    area->add(target);
    auto action = game.newAction<AttackObjectAction>(target);
    attacker->addAction(action);
    game.combat().addAction(action, *attacker);
    ASSERT_TRUE(attacker->isInCombat());
    ASSERT_TRUE(target->isInCombat());

    attacker->clearAllActions();
    auto step = [&](float seconds) {
        for (float t = 0.0f; t < seconds; t += 0.5f) {
            game.combat().update(0.5f);
            attacker->update(0.5f);
            target->update(0.5f);
        }
    };
    step(3.0f);
    EXPECT_EQ(0u, game.combat().roundCount());
    step(12.0f);
    EXPECT_FALSE(attacker->isInCombat());
    EXPECT_FALSE(target->isInCombat());
}

// Item 11: Cancel Combat clears the queue and leaves combat mode at once.
TEST(P1Combat, CancelCombatLeavesCombatNow) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Upstream runs scripts and keeps creatures in an area.
    static NiceMock<scene::MockSceneGraph> sceneGraph; // outlives the test: the engine is shared
    ON_CALL(engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(sceneGraph));
    game.initLocalServices();
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto attacker = game.newCreature();
    area->add(attacker);
    auto target = game.newCreature();
    area->add(target);
    auto action = game.newAction<AttackObjectAction>(target);
    attacker->addAction(action);
    game.combat().addAction(action, *attacker);
    ASSERT_TRUE(attacker->isInCombat());

    attacker->cancelCombatNow();
    EXPECT_FALSE(attacker->isInCombat());
    EXPECT_TRUE(attacker->actions().empty());
    EXPECT_FALSE(attacker->getAttackTarget());
}

// Item 10: auto-combat is per character and off by default. A leader without
// it drops a pending hand-over (the player is in charge); with it, the
// hand-over stays until the queue is empty.
TEST(P1Combat, AutoCombatIsPerCharacterAndGatesTheLeaderHandover) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Upstream runs scripts and keeps creatures in an area.
    static NiceMock<scene::MockSceneGraph> sceneGraph; // outlives the test: the engine is shared
    ON_CALL(engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(sceneGraph));
    game.initLocalServices();
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto pc = game.newCreature();
    // Standing: upstream refuses the actions of a member at 0 vitality (temporarily dead).
    // An NPC record, so the base hit points count (a PC's maximum is its level history).
    pc->setPC(false);
    pc->setMaxHitPoints(20);
    pc->setCurrentHitPoints(20);
    area->add(pc);
    auto other = game.newCreature();
    area->add(other);
    game.party().addMember(kNpcPlayer, pc);
    ASSERT_EQ(pc, game.party().getLeader());
    EXPECT_FALSE(pc->autoCombat());

    pc->requestCombatHandover();
    pc->update(0.1f);
    EXPECT_FALSE(pc->isCombatHandoverPending());

    game.setAutoCombat(*pc, true);
    EXPECT_TRUE(pc->autoCombat());
    EXPECT_FALSE(other->autoCombat());
    // A queued player action runs first: the hand-over waits for it.
    // (sync-1108: a wait; upstream refuses an attack on a friend at once.)
    pc->addAction(game.newAction<WaitAction>(5.0f));
    pc->update(0.1f);
    EXPECT_TRUE(pc->isCombatHandoverPending());
    pc->clearAllActions();
    pc->update(0.1f);
    EXPECT_FALSE(pc->isCombatHandoverPending());
}
