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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <set>
#include <sstream>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "reone/game/action/attackobject.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/followleader.h"
#include "reone/game/action/movetopoint.h"
#include "reone/game/action/randomwalk.h"
#include "reone/game/action/startconversation.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/action/usetalentonobject.h"
#include "reone/game/action/wait.h"
#include "reone/game/animations.h"
#include "reone/game/attack.h"
#include "reone/game/castspell.h"
#include "reone/game/d20/spell.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/script/routines.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/resource/types.h"
#include "reone/script/executioncontext.h"
#include "reone/system/logger.h"
#include "reone/system/randomutil.h"

// Attack animation selection stays internal to the action implementation. The
// variant is rolled inside the action, so calling these helpers is the only way
// to exercise a specific roll.
#include "../../src/libs/game/action/attackanimations.h"

using namespace reone;
using namespace reone::game;
using namespace testing;

TEST(CombatRoundReferences, live_participants_resolve_and_reach_execution_state) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    auto action = game.newAction<AttackObjectAction>(target);

    const CombatRound &round = game.combat().addAction(action, *attacker);
    ASSERT_EQ(1u, round.actions.size());
    EXPECT_EQ(attacker, round.actions.front().attacker.resolve());
    EXPECT_EQ(target, round.actions.front().target.resolve());

    game.combat().update(0.0f);

    EXPECT_TRUE(round.canExecute(*action));
    EXPECT_EQ(1u, game.combat().roundCount());
}

TEST(CombatRoundReferences, retired_target_prunes_round_and_cancels_without_damage) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    target->setCurrentHitPoints(12);
    auto action = game.newAction<AttackObjectAction>(target);
    const CombatRound &round = game.combat().addAction(action, *attacker);

    game.destroyRuntimeObjectGraph(target);

    ASSERT_TRUE(target);
    EXPECT_FALSE(target->isRuntimeLive());
    EXPECT_FALSE(round.actions.front().target.resolve());
    game.combat().update(0.0f);

    EXPECT_TRUE(action->isCancelled());
    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(12, target->currentHitPoints());
    // The attacker's round runs on to its end.
    game.combat().update(3.1f);
    EXPECT_EQ(0u, game.combat().roundCount());
}

TEST(CombatRoundReferences, retired_attacker_prunes_round_despite_strong_storage) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    auto action = game.newAction<AttackObjectAction>(target);
    const CombatRound &round = game.combat().addAction(action, *attacker);

    game.destroyRuntimeObjectGraph(attacker);

    ASSERT_TRUE(attacker);
    EXPECT_FALSE(attacker->isRuntimeLive());
    EXPECT_FALSE(round.actions.front().attacker.resolve());
    game.combat().update(0.0f);

    EXPECT_TRUE(action->isCancelled());
    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(0u, game.combat().roundCount());
}

TEST(CombatRoundReferences, dead_but_live_target_is_a_gameplay_condition) {
    TestEngine engine;
    engine.init();
    // Dying reads the effects death keeps and the body's destroy delay.
    ON_CALL(engine.resourceModule().twoDas(), get("removefxondeath"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"label", "effecttype"})
                                                                   .row({"EFFECT_DISGUISE", "62"})
                                                                   .row({"EFFECT_BEAM", "21"})
                                                                   .build())));
    ON_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"destroyobjectdelay"})
                                                                   .row({""})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // The body's destruction is queued on the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    target->setCurrentHitPoints(1);
    auto action = game.newAction<AttackObjectAction>(target);
    const CombatRound &round = game.combat().addAction(action, *attacker);

    target->damage(std::numeric_limits<int>::max(), attacker);
    ASSERT_TRUE(target->isDead());
    ASSERT_TRUE(target->isRuntimeLive());
    game.combat().update(0.0f);

    EXPECT_EQ(target, round.actions.front().target.resolve());
    EXPECT_FALSE(action->isCancelled());
    EXPECT_EQ(1u, game.combat().roundCount());
}

TEST(CombatRoundReferences, action_dependencies_cancel_attack_and_feat_targets) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto attacker = game.newCreature();
    auto attackTarget = game.newCreature();
    auto featTarget = game.newCreature();
    auto attack = game.newAction<AttackObjectAction>(attackTarget);
    auto feat = game.newAction<UseFeatAction>(FeatType::PowerAttack, featTarget);

    game.destroyRuntimeObjectGraph(attackTarget);
    game.destroyRuntimeObjectGraph(featTarget);
    ASSERT_FALSE(attack->runtimeDependenciesLive());
    ASSERT_FALSE(feat->runtimeDependenciesLive());

    attack->execute(attack, *attacker, 0.0f);
    feat->execute(feat, *attacker, 0.0f);

    EXPECT_TRUE(attack->isCancelled());
    EXPECT_TRUE(feat->isCancelled());
    EXPECT_FALSE(attack->target());
    EXPECT_FALSE(feat->target());
}

TEST(CombatRoundReferences, completed_or_dequeued_actions_do_not_keep_rounds_alive) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto queuedAttacker = game.newCreature();
    auto queuedTarget = game.newCreature();
    auto queued = game.newAction<AttackObjectAction>(queuedTarget);
    queuedAttacker->addAction(queued);
    game.combat().addAction(queued, *queuedAttacker);
    ASSERT_EQ(1u, game.combat().roundCount());

    queuedAttacker->clearAllActions(/*force=*/true);
    game.combat().update(0.0f);

    EXPECT_TRUE(queued->isCancelled());
    EXPECT_TRUE(queued->isCompleted());
    // A cleared command leaves its round running to its normal end.
    EXPECT_EQ(1u, game.combat().roundCount());
    game.combat().update(3.1f);
    EXPECT_EQ(0u, game.combat().roundCount());

    auto completedAttacker = game.newCreature();
    auto completedTarget = game.newCreature();
    auto completed = game.newAction<AttackObjectAction>(completedTarget);
    game.combat().addAction(completed, *completedAttacker);
    completed->complete();

    game.combat().update(0.0f);
    // A finished command does not end its round early either.
    EXPECT_EQ(1u, game.combat().roundCount());
    game.combat().update(3.1f);

    EXPECT_EQ(0u, game.combat().roundCount());

    auto cancelledAttacker = game.newCreature();
    auto cancelledTarget = game.newCreature();
    auto cancelled = game.newAction<AttackObjectAction>(cancelledTarget);
    game.combat().addAction(cancelled, *cancelledAttacker);
    cancelled->markCancelled();

    game.combat().update(0.0f);

    EXPECT_TRUE(cancelled->isCompleted());
    // A cancelled command leaves its round running to its end too.
    EXPECT_EQ(1u, game.combat().roundCount());
    game.combat().update(3.1f);
    EXPECT_EQ(0u, game.combat().roundCount());
}

TEST(Action, use_talent_dispatch_to_use_feat) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto sceneGraph = std::make_shared<NiceMock<scene::MockSceneGraph>>();
    ON_CALL(engine.sceneModule().graphs(), get(_))
        .WillByDefault([sceneGraph](const std::string &) -> scene::ISceneGraph & {
            return *sceneGraph;
        });
    auto area = game.newArea();
    auto player = game.newCreature();
    auto target = game.newCreature();
    area->add(player);
    area->add(target);
    auto talent = game.newTalent(TalentType::Feat, static_cast<int>(FeatType::PowerAttack));
    auto action = game.newAction<UseTalentOnObjectAction>(std::move(talent), target, *player);
    auto subAction = action->subAction();
    ASSERT_TRUE(subAction);
    EXPECT_EQ(ActionType::UseFeat, subAction->type());
    EXPECT_EQ(subAction.get(), &action->combatAction());
    EXPECT_TRUE(action->saveFacingState());

    EXPECT_FALSE(action->isCompleted());
    EXPECT_FALSE(subAction->isCompleted());

    // Cycle through combat states
    for (int i = 0; i < 10; ++i) {
        action->execute(action, *player, 1.0f);
        game.combat().update(2.0f);
    }

    EXPECT_TRUE(action->isCompleted());
    EXPECT_TRUE(subAction->isCompleted());
}

TEST(Action, use_talent_dispatch_to_cast_spell) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto spell = std::make_shared<Spell>();
    spell->type = SpellType::LightSaberThrow;
    spell->castTime = 1.0f;
    spell->conjTime = 1.0f;

    EXPECT_CALL(engine.gameModule().spells(), get(SpellType::LightSaberThrow))
        .Times(AnyNumber())
        .WillRepeatedly(Return(spell));

    auto sceneGraph = std::make_shared<NiceMock<scene::MockSceneGraph>>();
    ON_CALL(engine.sceneModule().graphs(), get(_))
        .WillByDefault([sceneGraph](const std::string &) -> scene::ISceneGraph & {
            return *sceneGraph;
        });
    auto area = game.newArea();
    auto player = game.newCreature();
    auto target = game.newCreature();
    area->add(player);
    area->add(target);
    auto talent = game.newTalent(TalentType::Spell, static_cast<int>(SpellType::LightSaberThrow));
    auto action = game.newAction<UseTalentOnObjectAction>(std::move(talent), target, *player);
    auto subAction = action->subAction();
    ASSERT_TRUE(subAction);
    EXPECT_EQ(ActionType::CastSpellAtObject, subAction->type());
    EXPECT_EQ(subAction.get(), &action->combatAction());
    auto saved = action->saveFacingState();
    ASSERT_TRUE(saved);
    EXPECT_EQ(15u, saved->actionId);
    ASSERT_TRUE(saved->cast);
    const auto command = SavedSpellCommand::fromAction(*saved);
    ASSERT_TRUE(command);
    EXPECT_EQ(static_cast<int>(SpellType::LightSaberThrow), command->spellId);
    EXPECT_EQ(target->id(), command->target.id);

    EXPECT_FALSE(action->isCompleted());
    EXPECT_FALSE(subAction->isCompleted());

    // Cycle through combat states
    for (int i = 0; i < 10; ++i) {
        action->execute(action, *player, 1.0f);
        game.combat().update(2.0f);
    }

    EXPECT_TRUE(action->isCompleted());
    EXPECT_TRUE(subAction->isCompleted());
}

namespace {

constexpr char kScriptedDialog[] = "hk50";

// A conversation-start action queued on a speaker and aimed at a listener, in
// the shape scripts use: a named dialogue, as K2 103PER k_102exit and
// a_hk50forcedlg both do.
//
// The speaker is left with an approach still to make, which is what makes the
// action's fate observable either way: discarded actions complete, whereas an
// honored one stays in progress while its speaker walks over. The guard runs
// before the approach, so it behaves the same whichever start range a script
// asks for.
std::shared_ptr<StartConversationAction> makeScriptedStartConversation(
    Game &game,
    const std::shared_ptr<Object> &listener) {

    return game.newAction<StartConversationAction>(
        listener,
        kScriptedDialog,
        /*privateConversation=*/false,
        resource::ConversationType::Cinematic,
        /*ignoreStartRange=*/false);
}

// Restricted movement keeps that approach unfinished for a whole test, so
// assertions stay on the action rather than on pathfinding.
std::shared_ptr<Creature> makeApproachingSpeaker(Game &game) {
    auto speaker = game.newCreature();
    speaker->setMovementRestricted(true);
    return speaker;
}

void setScreen(Game &game, Game::Screen screen) {
    TestGameModule::setCurrentScreen(game, static_cast<int>(screen));
}

} // namespace

// A. An already-running conversation rejects a newly executed
// ActionStartConversation. The action is dropped outright rather than beginning
// the approach it would otherwise begin, no dialogue is resolved or loaded, and
// the running conversation keeps the screen.
TEST(Action, start_conversation_is_discarded_while_a_conversation_is_active) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::TSL, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().gffs(), get(_, resource::ResType::Dlg)).Times(0);

    auto speaker = makeApproachingSpeaker(game);
    auto listener = game.newCreature();
    setScreen(game, Game::Screen::Conversation);
    ASSERT_TRUE(game.isConversationActive());

    auto action = makeScriptedStartConversation(game, listener);
    action->execute(action, *speaker, 1.0f);

    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(Game::Screen::Conversation, game.currentScreen());
    EXPECT_TRUE(game.isConversationActive());
}

// B. The rejected action is dropped, not deferred. Once the running
// conversation ends, the action must not come back to life - if it did, K2
// 103PER would answer its own recovery call the instant a_tlkhk50 finished and
// HK-50 would immediately re-greet the player.
TEST(Action, discarded_start_conversation_does_not_run_after_the_conversation_ends) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::TSL, "", engine.options(), engine.services(), console);
    // Creatures update in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    EXPECT_CALL(engine.resourceModule().gffs(), get(_, resource::ResType::Dlg)).Times(0);

    auto speaker = makeApproachingSpeaker(game);
    auto listener = game.newCreature();
    setScreen(game, Game::Screen::Conversation);

    auto action = makeScriptedStartConversation(game, listener);
    speaker->addAction(action);

    // Executed while the conversation owns the screen: rejected on the spot.
    speaker->update(1.0f);
    EXPECT_TRUE(action->isCompleted());

    // A completed action is reaped on the following update, leaving the queue
    // empty rather than holding the conversation call open.
    speaker->update(1.0f);
    EXPECT_TRUE(speaker->actions().empty());

    // The conversation ends and the queue is pumped again.
    setScreen(game, Game::Screen::InGame);
    ASSERT_FALSE(game.isConversationActive());
    speaker->update(1.0f);
    speaker->update(1.0f);

    EXPECT_TRUE(speaker->actions().empty());
    EXPECT_EQ(Game::Screen::InGame, game.currentScreen());
}

// C. The complement of A, and the check that the guard rejects nothing it
// should not: with no conversation running, the very same action survives and
// its speaker sets about approaching the listener instead of being discarded.
// The listener stands beyond the speaker's use range, which would end the walk.
TEST(Action, start_conversation_survives_when_no_conversation_is_active) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::TSL, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().gffs(), get(_, resource::ResType::Dlg)).Times(0);

    auto speaker = makeApproachingSpeaker(game);
    auto listener = game.newCreature();
    listener->setPosition(glm::vec3(20.0f, 0.0f, 0.0f));
    setScreen(game, Game::Screen::InGame);
    ASSERT_FALSE(game.isConversationActive());

    auto action = makeScriptedStartConversation(game, listener);
    action->execute(action, *speaker, 1.0f);

    EXPECT_FALSE(action->isCompleted());
}

// D. Routine 701 reports whether a conversation is under way.
TEST(Action, get_is_conversation_active_reports_the_shared_predicate) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::TSL, "", engine.options(), engine.services(), console);
    Routines routines(resource::GameID::TSL, &game, &engine.services());
    routines.init();
    script::Routine &routine = routines.get(701);
    ASSERT_EQ("GetIsConversationActive", routine.name());

    script::ExecutionContext ctx;

    game.setDialogUnderWay(false);
    EXPECT_EQ(0, routine.invoke({}, ctx).intValue);

    game.setDialogUnderWay(true);
    EXPECT_EQ(1, routine.invoke({}, ctx).intValue);
}

namespace {

// A leader far enough away that a follower still has ground to cover, so an
// honored FollowLeader stays in progress rather than completing on arrival.
constexpr float kFarFromLeader = 10.0f * kDefaultFollowDistance;

} // namespace

// E. FollowLeader has no leader to follow while the party is empty - before it
// is first populated, after a module transition resets it, and once the last
// member is removed. The action is dropped there instead of dereferencing the
// absent leader, and nothing else is promoted in its place.
TEST(Action, follow_leader_is_discarded_when_the_party_has_no_leader) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto follower = makeApproachingSpeaker(game);
    ASSERT_TRUE(game.party().isEmpty());
    ASSERT_FALSE(game.party().getLeader());

    auto action = game.newAction<FollowLeaderAction>();
    action->execute(action, *follower, 1.0f);

    EXPECT_TRUE(action->isCompleted());
}

// F. The complement of E, and the check that the guard drops nothing it should
// not: with a leader in the party the action survives and its follower (a
// party member, as only members follow) sets about the approach instead of
// being discarded.
TEST(Action, follow_leader_survives_when_the_party_has_a_leader) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto leader = game.newCreature();
    leader->setPosition(glm::vec3(kFarFromLeader, 0.0f, 0.0f));
    game.party().addMember(kNpcPlayer, leader);
    ASSERT_EQ(leader, game.party().getLeader());

    auto follower = makeApproachingSpeaker(game);
    ASSERT_TRUE(game.party().addAvailableMember(0, follower));
    ASSERT_TRUE(game.party().addMember(0, follower));
    // A follower standing still glances at the leader within its head arc.
    ON_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(
            resource::TwoDA::Builder().columns({"head_arc_h"}).row({"40"}).build())));

    auto action = game.newAction<FollowLeaderAction>();
    action->execute(action, *follower, 1.0f);

    EXPECT_FALSE(action->isCompleted());
}

// G. Following does not finish on arrival: a party member already within
// following distance of the leader keeps the action running, as the follow
// command stays in progress while the member stands with the leader.
TEST(Action, follow_leader_keeps_running_once_the_follower_is_with_the_leader) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto leader = game.newCreature();
    game.party().addMember(kNpcPlayer, leader);
    auto follower = game.newCreature();
    ASSERT_TRUE(game.party().addAvailableMember(0, follower));
    ASSERT_TRUE(game.party().addMember(0, follower));
    ASSERT_EQ(leader->position(), follower->position());

    auto action = game.newAction<FollowLeaderAction>();
    action->execute(action, *follower, 1.0f);

    EXPECT_FALSE(action->isCompleted());
}

// F. "All commands will remove a RandomWalk() from the action queue if there
// is one in place" (nwscript.nss, ActionRandomWalk).
TEST(Action, a_queued_action_removes_a_random_walk_with_its_moves_and_pauses) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto walker = game.newCreature();
    auto walk = game.newAction<RandomWalkAction>(glm::vec3(0.0f));
    walker->addAction(walk);
    // The pause a walk queues before itself while it runs.
    ASSERT_TRUE(walker->addActionBefore(*walk, game.newAction<WaitAction>(3.0f)));
    ASSERT_EQ(2u, walker->actions().size());

    walker->addAction(game.newAction<MoveToPointAction>(glm::vec3(5.0f, 0.0f, 0.0f), false));

    ASSERT_EQ(1u, walker->actions().size());
    EXPECT_EQ(ActionType::MoveToPoint, walker->actions().front()->type());
    EXPECT_TRUE(walk->isCancelled());
}

TEST(Action, an_action_queued_on_top_removes_a_random_walk) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto walker = game.newCreature();
    walker->addAction(game.newAction<RandomWalkAction>(glm::vec3(0.0f)));

    walker->addActionOnTop(game.newAction<WaitAction>(1.0f));

    ASSERT_EQ(1u, walker->actions().size());
    EXPECT_EQ(ActionType::Wait, walker->actions().front()->type());
}

TEST(Action, a_new_random_walk_replaces_the_queued_one_and_keeps_other_actions) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);

    auto walker = game.newCreature();
    auto wait = game.newAction<WaitAction>(1.0f);
    walker->addAction(wait);
    auto first = game.newAction<RandomWalkAction>(glm::vec3(0.0f));
    walker->addAction(first);
    auto second = game.newAction<RandomWalkAction>(glm::vec3(1.0f, 0.0f, 0.0f));

    walker->addAction(second);

    ASSERT_EQ(2u, walker->actions().size());
    EXPECT_EQ(wait, walker->actions()[0]);
    EXPECT_EQ(second, walker->actions()[1]);
    EXPECT_FALSE(wait->isCancelled());
}

namespace {

// Authored attack animations this selector may choose from. Variant 0 is not
// authored in any family, in either game. K2 authors further non-cinematic
// variants for some families, which this selector deliberately leaves unused.
const std::set<std::string> kAuthoredAttackAnims {
    "g1a1", "g1a2",                               // stun baton
    "g2a1", "g2a2", "m2a1", "m2a2",               // single sword
    "g3a1", "g3a2", "m3a1", "m3a2",               // double bladed sword
    "g4a1", "g4a2", "m4a1", "m4a2",               // dual swords
    "g8a1", "g8a2",                               // unarmed
    "c2a1", "c2a2", "c2a3", "c2a4", "c2a5",       // single sword duel
    "c3a1", "c3a2", "c3a3", "c3a4", "c3a5",       // double bladed duel
    "c4a1", "c4a2", "c4a3", "c4a4", "c4a5",       // dual swords duel
    "c10a1", "c10a2", "c10a3", "c10a4", "c10a5"}; // complex unarmed duel

constexpr int kFirstVariantRoll = 1;
constexpr int kLastVariantRoll = 5;

} // namespace

TEST(AttackAnimation, non_cinematic_melee_attacks_never_request_variant_zero) {
    const CreatureWieldType wields[] {
        CreatureWieldType::SingleSword,
        CreatureWieldType::DoubleBladedSword,
        CreatureWieldType::DualSwords};

    for (auto wield : wields) {
        for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
            // A door or a placeable has no wield of its own.
            std::string generic = getMeleeAttackAnim(wield, CreatureWieldType::None, roll, /*duel=*/false);
            // A creature attacked outside a duel.
            std::string monster = getMeleeAttackAnim(wield, CreatureWieldType::SingleSword, roll, /*duel=*/false);
            std::string stunBaton = getStunBatonAttackAnim(roll);
            std::string unarmed = getUnarmedAttackAnim(
                CreatureWieldType::HandToHand, CreatureWieldType::None, roll, /*duel=*/false);

            for (const std::string &anim : {generic, monster, stunBaton, unarmed}) {
                EXPECT_THAT(anim, Not(EndsWith("a0"))) << "roll " << roll;
                EXPECT_EQ(1u, kAuthoredAttackAnims.count(anim)) << anim << " is not an authored animation";
            }
        }
    }
}

TEST(AttackAnimation, a_roll_of_three_selects_an_authored_variant) {
    // A roll of 3 used to reduce to variant 0, which exists in no animation
    // family, so the attacker played nothing at all.
    EXPECT_EQ("g1a1", getStunBatonAttackAnim(3));
    EXPECT_EQ("g2a1", getMeleeAttackAnim(CreatureWieldType::SingleSword, CreatureWieldType::None, 3, /*duel=*/false));
    EXPECT_EQ("m2a1", getMeleeAttackAnim(CreatureWieldType::SingleSword, CreatureWieldType::SingleSword, 3, /*duel=*/false));
    EXPECT_EQ("g8a1", getUnarmedAttackAnim(CreatureWieldType::HandToHand, CreatureWieldType::None, 3, /*duel=*/false));
}

TEST(AttackAnimation, stun_baton_attacks_select_authored_variants) {
    // Every roll has to land on an animation the models author.
    std::set<std::string> selected;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        selected.insert(getStunBatonAttackAnim(roll));
    }

    EXPECT_EQ((std::set<std::string> {"g1a1", "g1a2"}), selected);
}

TEST(AttackAnimation, generic_single_sword_attacks_select_authored_variants) {
    std::set<std::string> selected;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        selected.insert(getMeleeAttackAnim(
            CreatureWieldType::SingleSword, CreatureWieldType::None, roll, /*duel=*/false));
    }

    EXPECT_EQ((std::set<std::string> {"g2a1", "g2a2"}), selected);
}

TEST(AttackAnimation, non_duel_creature_attacks_select_authored_monster_variants) {
    std::set<std::string> selected;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        selected.insert(getMeleeAttackAnim(
            CreatureWieldType::SingleSword, CreatureWieldType::SingleSword, roll, /*duel=*/false));
    }

    EXPECT_EQ((std::set<std::string> {"m2a1", "m2a2"}), selected);
}

TEST(AttackAnimation, unarmed_attacks_select_authored_variants) {
    std::set<std::string> selected;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        selected.insert(getUnarmedAttackAnim(
            CreatureWieldType::HandToHand, CreatureWieldType::None, roll, /*duel=*/false));
        // A complex unarmed attacker outside a duel falls back to the same set.
        selected.insert(getUnarmedAttackAnim(
            CreatureWieldType::HandToHandComplex, CreatureWieldType::SingleSword, roll, /*duel=*/false));
    }

    EXPECT_EQ((std::set<std::string> {"g8a1", "g8a2"}), selected);
}

TEST(AttackAnimation, duels_still_select_all_five_cinematic_variants) {
    std::set<std::string> selected;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        selected.insert(getMeleeAttackAnim(
            CreatureWieldType::SingleSword, CreatureWieldType::DualSwords, roll, /*duel=*/true));
    }

    EXPECT_EQ((std::set<std::string> {"c2a1", "c2a2", "c2a3", "c2a4", "c2a5"}), selected);

    // Complex unarmed duels keep their own cinematic variants.
    std::set<std::string> unarmed;
    for (int roll = kFirstVariantRoll; roll <= kLastVariantRoll; ++roll) {
        unarmed.insert(getUnarmedAttackAnim(
            CreatureWieldType::HandToHandComplex, CreatureWieldType::HandToHandComplex, roll, /*duel=*/true));
    }

    EXPECT_EQ((std::set<std::string> {"c10a1", "c10a2", "c10a3", "c10a4", "c10a5"}), unarmed);
}

namespace {

constexpr uint32_t kD20SeedSearchLimit = 1'000'000;

uint32_t findD20Seed(int firstRoll, int secondRoll = 0) {
    for (uint32_t seed = 0; seed < kD20SeedSearchLimit; ++seed) {
        setRandomSeed(seed);
        if (randomInt(1, 20) != firstRoll) {
            continue;
        }
        if (secondRoll == 0 || randomInt(1, 20) == secondRoll) {
            return seed;
        }
    }
    return std::numeric_limits<uint32_t>::max();
}

AttackResultType rollUnarmedAttack(
    Creature &attacker,
    Object &target,
    int firstRoll,
    int secondRoll = 0) {

    // std::default_random_engine and uniform_int_distribution do not provide a
    // portable seed-to-roll mapping, so locate a suitable seed for this STL.
    uint32_t seed = findD20Seed(firstRoll, secondRoll);
    if (seed == std::numeric_limits<uint32_t>::max()) {
        ADD_FAILURE() << "Could not find seed for d20 sequence "
                      << firstRoll << ", " << secondRoll;
        return AttackResultType::Invalid;
    }

    setRandomSeed(seed);
    AttackBuffer attacks;
    attacks.addPhysicalAttacks(attacker, target);
    return attacks.result();
}

std::shared_ptr<resource::TwoDA> retailImpactAnimations() {
    resource::TwoDA::Builder builder;
    builder.columns({"name", "attack"});
    const std::map<int, std::string> attacks {
        {87, "g1a1"},   // stun baton
        {114, "f2a2"},  // Flurry
        {122, "g2a1"},  // single weapon
        {204, "g4a1"},  // dual wield
        {247, "g8a1"},  // unarmed
    };
    for (int row = 0; row <= 247; ++row) {
        auto found = attacks.find(row);
        builder.row({
            found == attacks.end()
                ? "anim" + std::to_string(row)
                : found->second,
            found == attacks.end() ? "0" : "1",
        });
    }
    return builder.build();
}

std::shared_ptr<resource::TwoDA> retailImpactTimes() {
    resource::TwoDA::Builder builder;
    builder.columns({"hits", "hit1", "hit2", "hit3"});
    builder.row("87", {"1", "500", "", ""});
    builder.row("114", {"1", "767", "", ""});
    builder.row("122", {"1", "500", "", ""});
    builder.row("204", {"1", "500", "", ""});
    builder.row("247", {"1", "500", "", ""});
    return builder.build();
}

Animations loadRetailImpactFixture(TestEngine &engine) {
    auto animations = retailImpactAnimations();
    auto combatAnimations = retailImpactTimes();
    EXPECT_CALL(engine.resourceModule().twoDas(), get("animations"))
        .WillOnce(Return(animations));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("combatanimations"))
        .WillOnce(Return(combatAnimations));
    Animations result(engine.resourceModule().twoDas());
    result.init();
    return result;
}

} // namespace

TEST(PhysicalAttackResolution, natural_one_and_twenty_override_totals) {
    TestEngine engine;
    engine.init();
    // Attack and defense include the racial ability adjustments.
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    target->setObjectSeen(attacker, true);

    attacker->attributes().setAbilityScore(Ability::Strength, 100);
    target->attributes().setAbilityScore(Ability::Dexterity, 10);
    EXPECT_EQ(
        AttackResultType::Miss,
        rollUnarmedAttack(*attacker, *target, 1));

    attacker->attributes().setAbilityScore(Ability::Strength, 3);
    target->attributes().setAbilityScore(Ability::Dexterity, 100);
    EXPECT_EQ(
        AttackResultType::HitSuccessful,
        rollUnarmedAttack(*attacker, *target, 20, 1));
}

TEST(PhysicalAttackResolution, ordinary_rolls_compare_against_defense) {
    TestEngine engine;
    engine.init();
    // Attack and defense include the racial ability adjustments.
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    attacker->attributes().setAbilityScore(Ability::Strength, 10);
    target->attributes().setAbilityScore(Ability::Dexterity, 10);
    target->setObjectSeen(attacker, true);

    EXPECT_EQ(
        AttackResultType::Miss,
        rollUnarmedAttack(*attacker, *target, 9));
    EXPECT_EQ(
        AttackResultType::HitSuccessful,
        rollUnarmedAttack(*attacker, *target, 10));
}

TEST(PhysicalAttackResolution, critical_threat_requires_confirmation) {
    TestEngine engine;
    engine.init();
    // Attack and defense include the racial ability adjustments.
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // A confirmed critical hit checks whether the leader hears the attacker in the active area.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    attacker->attributes().setAbilityScore(Ability::Strength, 10);
    target->attributes().setAbilityScore(Ability::Dexterity, 10);
    target->setObjectSeen(attacker, true);

    EXPECT_EQ(
        AttackResultType::CriticalHit,
        rollUnarmedAttack(*attacker, *target, 20, 10));
    EXPECT_EQ(
        AttackResultType::HitSuccessful,
        rollUnarmedAttack(*attacker, *target, 20, 9));
}

namespace {

// Reads the combat channel's info lines for as long as it lives, then puts the
// test run's shared logger back as TestEngine leaves it.
class CombatLogCapture {
public:
    CombatLogCapture() {
        resetLogger();
        auto stream = std::make_unique<std::ostringstream>();
        _log = stream.get();
        Logger::instance.init(LogSeverity::Info, {LogChannel::Combat}, std::move(stream));
    }

    ~CombatLogCapture() {
        _log = nullptr;
        resetLogger();
        Logger::instance.init(LogSeverity::None, {}, std::nullopt);
    }

    /** The lines written since the last call. */
    std::string take() {
        Logger::instance.flush();
        std::string text = _log->str();
        _log->str("");
        return text;
    }

private:
    std::ostringstream *_log {nullptr};

    static void resetLogger() {
        Logger::instance.~Logger();
        new (&Logger::instance) Logger();
    }
};

size_t countOf(const std::string &text, const std::string &part) {
    size_t count = 0;
    for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) {
        ++count;
    }
    return count;
}

} // namespace

TEST(PhysicalAttackResolution, each_attack_roll_writes_one_log_line) {
    TestEngine engine;
    engine.init();
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    attacker->attributes().setAbilityScore(Ability::Strength, 10);
    target->attributes().setAbilityScore(Ability::Dexterity, 10);
    target->setObjectSeen(attacker, true);
    const std::string who = "Attack: " + attacker->name() + "[" + attacker->tag() + "#" + std::to_string(attacker->id()) +
                            "] -> " + target->name() + "[" + target->tag() + "#" + std::to_string(target->id()) +
                            "] melee: ";
    CombatLogCapture log;

    // A miss names the roll, the bonus, the total, the defense and no damage.
    ASSERT_EQ(AttackResultType::Miss, rollUnarmedAttack(*attacker, *target, 9));
    std::string lines = log.take();
    EXPECT_EQ(1u, countOf(lines, "Attack: ")) << lines;
    EXPECT_THAT(lines, HasSubstr(who + "d20=9 +0 = 9 vs def 10: miss\n"));

    // A hit adds the damage dealt.
    ASSERT_EQ(AttackResultType::HitSuccessful, rollUnarmedAttack(*attacker, *target, 10));
    lines = log.take();
    EXPECT_EQ(1u, countOf(lines, "Attack: ")) << lines;
    EXPECT_THAT(lines, HasSubstr(who + "d20=10 +0 = 10 vs def 10: hit, dmg "));

    // Natural 1 and natural 20 read as automatic.
    ASSERT_EQ(AttackResultType::Miss, rollUnarmedAttack(*attacker, *target, 1));
    lines = log.take();
    EXPECT_THAT(lines, HasSubstr(who + "d20=1 +0 = 1 vs def 10: auto-miss\n"));

    ASSERT_EQ(AttackResultType::HitSuccessful, rollUnarmedAttack(*attacker, *target, 20, 9));
    lines = log.take();
    EXPECT_EQ(1u, countOf(lines, "Attack: ")) << lines;
    EXPECT_THAT(lines, HasSubstr(who + "d20=20 +0 = 20 vs def 10: auto-hit, dmg "));
}

namespace {

constexpr int kTestPistol = 12;
constexpr int kTestSaber = 8;

std::shared_ptr<resource::TwoDA> deflectionBaseItemsTable() {
    resource::TwoDA::Builder builder;
    builder.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll",
                     "equipableslots", "itemclass", "numdice", "weapontype", "weaponwield",
                     "ammunitiontype", "bodyvar"});
    for (int i = 0; i <= kTestPistol; ++i) {
        if (i == kTestSaber) {
            builder.row({"1.5", "2", "2", "2", "8", "48", "w_lghtsbr", "1", "1", "2", "-1", ""});
        } else if (i == kTestPistol) {
            builder.row({"23", "2", "2", "2", "6", "48", "w_blstrpstl", "1", "4", "4", "-1", ""});
        } else {
            builder.row({"", "", "", "", "", "", "", "", "", "", "", ""});
        }
    }
    return std::shared_ptr<resource::TwoDA>(builder.build());
}

std::shared_ptr<Item> makeDeflectionTestItem(Game &game, std::string tag, int baseItem) {
    auto gff = resource::Gff::Builder()
                   .field(resource::Gff::Field::newCExoString("Tag", std::move(tag)))
                   .field(resource::Gff::Field::newInt("BaseItem", baseItem))
                   .field(resource::Gff::Field::newWord("StackSize", 1))
                   .build();
    auto item = game.newItem();
    item->deserialize(*gff, SerializedIdentityContext::templateResource());
    return item;
}

// The target's defense against a blaster shot of the given attack total,
// with its d20 coming up defenseRoll. A blaster round runs
// through discharges the test services do not provide, so the defense is
// asked directly, as computeAttack asks it once the attack roll is known.
AttackResultType defendShot(Creature &target, Creature &shooter, int defenseRoll, int attackTotal) {
    uint32_t seed = findD20Seed(defenseRoll);
    if (seed == std::numeric_limits<uint32_t>::max()) {
        ADD_FAILURE() << "Could not find seed for d20 " << defenseRoll;
        return AttackResultType::Invalid;
    }
    setRandomSeed(seed);
    DeflectionBreakdown record;
    return target.resolveRangedDefense(shooter, static_cast<int>(DamageType::Blaster), attackTotal, record);
}

} // namespace

// Upstream's rule (Creature::resolveRangedDefense): a K1 target with a
// lightsaber and a Jedi Defense feat, facing the shot, rolls a d20 plus its
// base attack bonus and Dexterity against the attack total. Reaching it parries
// the bolt; beating it by 6 sends it back (Deflected). Ours keyed this on the
// lightsaber proficiency feat and only deflected.
TEST(BlasterDeflection, a_lightsaber_wielder_with_proficiency_can_deflect_a_blaster_bolt) {
    // Attack and defense need the combat tables and the racial adjustments.
    TestEngine engine;
    engine.init();
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    ON_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(deflectionBaseItemsTable()));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    attacker->attributes().setAbilityScore(Ability::Dexterity, 10);
    target->attributes().setAbilityScore(Ability::Dexterity, 10);
    target->setObjectSeen(attacker, true);
    // Apart, so ranged combat's close-proximity bonus does not confound the roll.
    attacker->setPosition(glm::vec3(0.0f, 0.0f, 0.0f));
    target->setPosition(glm::vec3(0.0f, 50.0f, 0.0f));
    // Face to face: the target faces the shot.
    attacker->setFacing(0.0f);
    target->setFacing(3.14159265f);

    EXPECT_TRUE(attacker->equip(InventorySlots::rightWeapon, makeDeflectionTestItem(game, "pistol", kTestPistol)));
    EXPECT_TRUE(target->equip(InventorySlots::rightWeapon, makeDeflectionTestItem(game, "saber", kTestSaber)));
    target->attributes().addFeat(FeatType::JediDefense);

    // Against an attack total of 12 (no base attack bonus or Dexterity on
    // either side): 20 beats it by 6 or more, 14 reaches it, 2 falls short and
    // leaves the shot to the attack roll (Invalid).
    EXPECT_EQ(AttackResultType::Deflected, defendShot(*target, *attacker, 20, 12));
    EXPECT_EQ(AttackResultType::Parried, defendShot(*target, *attacker, 14, 12));
    EXPECT_EQ(AttackResultType::Invalid, defendShot(*target, *attacker, 2, 12));

    // Turned away from the shot it defends against nothing.
    target->setFacing(0.0f);
    EXPECT_EQ(AttackResultType::Invalid, defendShot(*target, *attacker, 20, 12));
}

TEST(BlasterDeflection, a_target_without_a_lightsaber_or_proficiency_cannot_deflect) {
    // Attack and defense need the combat tables and the racial adjustments.
    TestEngine engine;
    engine.init();
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    ON_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(deflectionBaseItemsTable()));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    attacker->attributes().setAbilityScore(Ability::Dexterity, 10);
    target->attributes().setAbilityScore(Ability::Dexterity, 10);
    target->setObjectSeen(attacker, true);
    attacker->setPosition(glm::vec3(0.0f, 0.0f, 0.0f));
    target->setPosition(glm::vec3(0.0f, 50.0f, 0.0f));
    attacker->setFacing(0.0f);
    target->setFacing(3.14159265f);

    EXPECT_TRUE(attacker->equip(InventorySlots::rightWeapon, makeDeflectionTestItem(game, "pistol", kTestPistol)));
    // No lightsaber equipped, and no Jedi Defense feat.
    EXPECT_EQ(AttackResultType::Invalid, defendShot(*target, *attacker, 20, 15));

    // Has the feat now, but still no lightsaber equipped.
    target->attributes().addFeat(FeatType::JediDefense);
    EXPECT_EQ(AttackResultType::Invalid, defendShot(*target, *attacker, 20, 15));

    // A lightsaber without the feat does not defend either.
    auto other = game.newCreature();
    other->attributes().setAbilityScore(Ability::Dexterity, 10);
    other->setObjectSeen(attacker, true);
    other->setPosition(glm::vec3(0.0f, 50.0f, 0.0f));
    other->setFacing(3.14159265f);
    EXPECT_TRUE(other->equip(InventorySlots::rightWeapon, makeDeflectionTestItem(game, "saber", kTestSaber)));
    EXPECT_EQ(AttackResultType::Invalid, defendShot(*other, *attacker, 20, 15));
}

// T4: retired BlasterDeflection.resolve_and_feat_bonus_pure_functions: resolveBlasterDeflection and blasterDeflectionFeatBonus are gone; upstream's Creature::resolveRangedDefense is covered by the two tests above (K2's Deflect feat bonus is k2Rules-only there)

TEST(AttackImpactTiming, uses_retail_combat_animation_hit_columns) {
    TestEngine engine;
    engine.init();
    Animations animations = loadRetailImpactFixture(engine);

    // These values are shared by the shipped K1/K2 tables. The special feat
    // row demonstrates that the animation, not the weapon base item, owns the
    // timing authority.
    EXPECT_EQ(500, animations.getMeleeImpactTime("g2a1", 0));
    EXPECT_EQ(500, animations.getMeleeImpactTime("g4a1", 0));
    EXPECT_EQ(500, animations.getMeleeImpactTime("g8a1", 0));
    EXPECT_EQ(767, animations.getMeleeImpactTime("f2a2", 0));
}

TEST(AttackImpactTiming, missing_rows_and_shots_use_retail_zero_fallback) {
    TestEngine engine;
    engine.init();
    Animations animations = loadRetailImpactFixture(engine);

    EXPECT_EQ(0, animations.getMeleeImpactTime("not_authored", 0));
    EXPECT_EQ(0, animations.getMeleeImpactTime("g2a1", 1));
}

TEST(AttackImpactTiming, melee_damage_waits_for_the_authored_impact) {
    TestEngine engine;
    engine.init();
    // Attack and defense include the racial ability adjustments.
    ON_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                                                                   .row({"0", "0", "0", "0", "0", "0"})
                                                                   .build())));
    engine.initCombatTables();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Combat runs in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto attacker = game.newCreature();
    auto target = game.newCreature();
    attacker->applyAssuredHit();
    target->setCurrentHitPoints(20);

    AttackBuffer attacks;
    attacks.addPhysicalAttacks(*attacker, *target);
    attacks.resolve(*attacker, *target);
    NiceMock<MockAnimations> animations;
    ON_CALL(animations, getMeleeImpactTime("g8a1", 0))
        .WillByDefault(Return(500));
    attacks.prepareMeleeSequence(animations, {"g8a1"});

    // The released hit's damage is an event of the module, due at once.
    EXPECT_EQ(0u, attacks.signalReadyMelee(
                      499, false, game, engine.services(), *attacker, *target));
    game.module()->dispatchDueSavedEvents();
    EXPECT_EQ(20, target->currentHitPoints());
    EXPECT_EQ(0u, attacks.signalReadyMelee(
                      500, false, game, engine.services(), *attacker, *target));
    game.module()->dispatchDueSavedEvents();
    EXPECT_EQ(20, target->currentHitPoints());
    EXPECT_EQ(1u, attacks.signalReadyMelee(
                      501, false, game, engine.services(), *attacker, *target));
    game.module()->dispatchDueSavedEvents();
    EXPECT_LT(target->currentHitPoints(), 20);
}

namespace {

// An action whose step runs a script on its actor, as a walk runs the OnEnter
// of a trigger it crosses. The script clears the actor's actions.
class ClearingStepAction : public game::Action {
public:
    ClearingStepAction(Game &game, ServicesView &services, bool foreign) :
        game::Action(game, services, ActionType::Wait), _foreign(foreign) {}

    void execute(std::shared_ptr<game::Action> self, Object &actor, float dt) override {
        if (_foreign) {
            Object::ForeignScriptScope scope(actor);
            actor.clearAllActions();
        } else {
            actor.clearAllActions();
        }
    }

private:
    bool _foreign;
};

} // namespace

// T4: retired Action.clear_all_actions_from_the_executing_action_keeps_that_action: upstream's rule (Object::removeActions): ClearAllActions takes every clearable node, the running one included, so the executing action is not kept; that clear is what Action.clear_all_actions_from_a_trigger_crossed_by_the_executing_action_clears_it asserts

// k_ptar_henstr_en (tar_m04aa): the PC walking to Trewin crosses tar04_henstr,
// whose OnEnter clears the PC's actions and has Hester start her scene. The
// OnEnter is not the walk's own script, so the walk is cleared with its
// conversation admission, and Hester's conversation can be admitted.
TEST(Action, clear_all_actions_from_a_trigger_crossed_by_the_executing_action_clears_it) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    // Upstream runs a creature's actions in the active module's area.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto actor = game.newCreature();
    auto listener = game.newCreature();
    auto walk = game.newAction<StartConversationAction>(
        listener, "", false, resource::ConversationType::Cinematic, false);
    walk->admit();
    ASSERT_TRUE(game.globalFade().dialogPending());
    auto step = game.newAction<ClearingStepAction>(/*foreign=*/true);
    actor->addAction(step);
    actor->addAction(walk);

    actor->update(1.0f);

    EXPECT_TRUE(actor->actions().empty());
    EXPECT_TRUE(step->isCancelled());
    EXPECT_TRUE(walk->isCancelled());
    EXPECT_FALSE(game.globalFade().dialogPending());
    EXPECT_TRUE(game.globalFade().admitDialog());
}

namespace {

// A single-use medpac: ActivateItem (spell subtype), one charge.
std::shared_ptr<Item> makeMedpac(Game &game, SpellType spell) {
    auto property = resource::Gff::Builder()
                        .field(resource::Gff::Field::newWord("PropertyName", static_cast<int>(ItemProperty::ActivateItem)))
                        .field(resource::Gff::Field::newWord("Subtype", static_cast<int>(spell)))
                        .field(resource::Gff::Field::newByte("CostTable", 3))
                        .field(resource::Gff::Field::newWord("CostValue", 1))
                        .build();
    auto gff = resource::Gff::Builder()
                   .field(resource::Gff::Field::newCExoString("Tag", "g_i_medeqpmnt01"))
                   .field(resource::Gff::Field::newInt("BaseItem", kTestPistol))
                   .field(resource::Gff::Field::newWord("StackSize", 1))
                   .field(resource::Gff::Field::newList("PropertiesList", {std::move(property)}))
                   .build();
    auto item = game.newItem();
    item->deserialize(*gff, SerializedIdentityContext::templateResource());
    return item;
}

std::shared_ptr<Spell> stubHealingSpell(TestEngine &engine, SpellType type) {
    auto spell = std::make_shared<Spell>();
    spell->type = type;
    spell->castTime = 1.0f;
    spell->conjTime = 1.0f;
    EXPECT_CALL(engine.gameModule().spells(), get(_)).Times(AnyNumber()).WillRepeatedly(Return(spell));
    return spell;
}

} // namespace

// K1 has one party inventory, which the player character holds: a companion
// the player leads is offered the party's medpacs, and using one takes it out
// of that inventory. Before, single-player offered a companion leader only
// its own items, so with Carth leading the party's medpacs were out of reach
// (the tar_m05aa raid wipe), and an item use from the shared inventory was
// dropped at the conjure step unless co-op or Smarter companions was on.
TEST(Action, a_companion_uses_a_medpac_from_the_shared_party_inventory) {
    TestEngine &engine = testEngine();
    ON_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(deflectionBaseItemsTable()));
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    game.initLocalServices();
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto spell = stubHealingSpell(engine, SpellType::LightSaberThrow);

    auto player = game.newCreature();
    auto carth = game.newCreature();
    // A zero-HP party member counts as knocked out and cannot be the cast target.
    player->setCurrentHitPoints(10);
    carth->setCurrentHitPoints(5);
    area->add(player);
    area->add(carth);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(2, carth);
    game.party().addMember(2, carth);
    auto medpac = makeMedpac(game, SpellType::LightSaberThrow);
    player->addItem(medpac);
    ASSERT_EQ(1u, player->itemAttributes().healingSpells().size());

    EXPECT_EQ(player, game.party().sharedItemHolder(*carth));
    EXPECT_EQ(nullptr, game.party().sharedItemHolder(*player));
    auto offered = game.party().usableItemSpells(*carth, ItemAttributes::Kind::Healing);
    ASSERT_EQ(1u, offered.size());
    EXPECT_EQ(medpac, offered.begin()->first);

    auto action = game.newAction<CastSpellAtObjectAction>(spell, carth, std::optional<std::shared_ptr<Item>>(medpac));
    for (int i = 0; i < 10 && !action->isCompleted(); ++i) {
        action->execute(action, *carth, 1.0f);
        game.combat().update(2.0f);
    }
    ASSERT_EQ(0, medpac->stackSize());
    // Item consumption retires the medpac through the module's event queue.
    game.module()->dispatchDueSavedEvents();
    EXPECT_TRUE(player->items().empty());
    EXPECT_TRUE(player->itemAttributes().healingSpells().empty());
}

// Owner decision 2026-11-18: an energy shield worn on an arm is offered by the
// defensive slot and used in place; a shield in the pack still is.
TEST(Action, a_shield_worn_on_an_arm_is_offered_for_use_and_stays_worn) {
    TestEngine &engine = testEngine();
    ON_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(deflectionBaseItemsTable()));
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto spell = stubHealingSpell(engine, SpellType::LightSaberThrow);
    spell->itemTargeting = 1;

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    auto worn = makeMedpac(game, SpellType::LightSaberThrow);
    worn->setTag("worn_shield");
    TestGameModule::equipForTest(*player, InventorySlots::leftArm, worn);
    auto carried = makeMedpac(game, SpellType::LightSaberThrow);
    carried->setTag("pack_shield");
    player->addItem(carried);

    // Both are in the defensive list; before, only the pack's was.
    auto offered = game.party().usableItemSpells(*player, ItemAttributes::Kind::Defensive);
    ASSERT_EQ(2u, offered.size());
    EXPECT_TRUE(offered.count(worn));
    EXPECT_TRUE(offered.count(carried));
    EXPECT_EQ(1u, game.party().wornItemSpells(*player, ItemAttributes::Kind::Defensive).size());
    EXPECT_TRUE(game.party().wornItemSpells(*player, ItemAttributes::Kind::Healing).empty());

    // Starting a cast with the worn shield leaves it on the arm.
    auto action = game.newAction<CastSpellAtObjectAction>(spell, player, std::optional<std::shared_ptr<Item>>(worn));
    for (int i = 0; i < 10 && !action->isCompleted(); ++i) {
        action->execute(action, *player, 1.0f);
        game.combat().update(2.0f);
    }
    EXPECT_EQ(worn, player->getEquippedItem(InventorySlots::leftArm));
    EXPECT_TRUE(worn->isEquipped());
}

// An item in the head or weapon slot is not usable in place; only the arms and the belt are.
TEST(Action, only_arm_and_belt_items_are_used_in_place) {
    TestEngine &engine = testEngine();
    ON_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(deflectionBaseItemsTable()));
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    auto spell = stubHealingSpell(engine, SpellType::LightSaberThrow);
    spell->itemTargeting = 1;
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    TestGameModule::equipForTest(*player, InventorySlots::rightWeapon, makeMedpac(game, SpellType::LightSaberThrow));
    EXPECT_TRUE(game.party().usableItemSpells(*player, ItemAttributes::Kind::Defensive).empty());
    EXPECT_TRUE(isWornActivationSlot(InventorySlots::rightArm));
    EXPECT_TRUE(isWornActivationSlot(InventorySlots::belt));
    EXPECT_FALSE(isWornActivationSlot(InventorySlots::body));
}

// A creature outside the party has no claim on the party's items.
TEST(Action, a_creature_outside_the_party_is_not_offered_the_party_inventory) {
    TestEngine &engine = testEngine();
    ON_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillByDefault(Return(deflectionBaseItemsTable()));
    StubConsole console;
    Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
    stubHealingSpell(engine, SpellType::LightSaberThrow);

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    player->addItem(makeMedpac(game, SpellType::LightSaberThrow));
    auto stranger = game.newCreature();

    EXPECT_EQ(nullptr, game.party().sharedItemHolder(*stranger));
    EXPECT_TRUE(game.party().usableItemSpells(*stranger, ItemAttributes::Kind::Healing).empty());
    EXPECT_EQ(1u, game.party().usableItemSpells(*player, ItemAttributes::Kind::Healing).size());
}

// GetIsPC is true for the party leader the player has switched to (tar02_openbase:
// T3-M4 leading opens the Sith base).
TEST(Action, get_is_pc_counts_the_companion_the_player_leads) {
    TestEngine &engine = testEngine();
    StubConsole console;
    for (bool t3Leads : {false, true}) {
        Game game(resource::GameID::KotOR, "", engine.options(), engine.services(), console);
        Routines routines(resource::GameID::KotOR, &game, &engine.services());
        routines.init();
        script::Routine &routine = routines.get(routines.getIndexByName("GetIsPC"));

        auto player = game.newCreature();
        auto t3 = game.newCreature();
        auto carth = game.newCreature();
        game.party().addAvailableMember(7, t3);
        game.party().addAvailableMember(2, carth);
        // The leader is the first member (what switchLeader rotates to).
        if (t3Leads) {
            game.party().addMember(7, t3);
            game.party().addMember(kNpcPlayer, player);
        } else {
            game.party().addMember(kNpcPlayer, player);
            game.party().addMember(7, t3);
        }
        game.party().setPlayer(player);
        game.party().addMember(2, carth);
        ASSERT_EQ(t3Leads ? t3 : player, game.party().getLeader());

        script::ExecutionContext ctx;
        ctx.routines = &routines;
        auto isPC = [&](const std::shared_ptr<Creature> &c) {
            return routine.invoke({script::Variable::ofObject(c->id())}, ctx).intValue;
        };
        // Upstream's K1 rule: only the creature the player controls is the PC,
        // so the player character is not while T3-M4 leads (was: both).
        EXPECT_EQ(t3Leads ? 0 : 1, isPC(player));
        EXPECT_EQ(t3Leads ? 1 : 0, isPC(t3));
        EXPECT_EQ(0, isPC(carth));
    }
}


// T4: retired CastAnimation.a_fake_cast_holds_the_caster_for_conjure_then_cast_time: FakeCast and Spell::conjAnim are gone; upstream's fake cast is CastSpellAtObjectAction(fake) via ActionCastFakeSpellAtObject, whose timeline test is GateG1Actions.fake_cast_runs_its_timeline (gateg1.cpp, to be rewritten there)

// Co-op fork: Mika stands behind the cantina's bar in korr_m33aa, on ground
// no way reaches, and the walk to her gave the conversation up from 11 m.
// The speaker walks instead to the point on the line nearest her that a way
// reaches.
TEST(ConversationWalkPoint, the_nearest_reachable_point_on_the_line_to_a_partner_behind_a_counter) {
    // given: a speaker at y = 0 and a partner at y = 11; ground beyond
    // y = 5.2 (the counter and what lies behind it) is reached by no way
    const glm::vec3 from {0.0f, 0.0f, 0.0f};
    const glm::vec3 partner {0.0f, 11.0f, 0.0f};
    auto beforeCounter = [](const glm::vec3 &point) { return point.y <= 5.2f; };

    // when
    auto point = nearestReachableAlong(from, partner, 0.5f, beforeCounter);

    // then: the point is before the counter, as near the partner as a way goes
    ASSERT_TRUE(point.has_value());
    EXPECT_NEAR(5.0f, point->y, 1e-4f);

    // and a reachable partner is the point itself, an unreachable line gives none
    auto anywhere = [](const glm::vec3 &) { return true; };
    EXPECT_NEAR(11.0f, nearestReachableAlong(from, partner, 0.5f, anywhere)->y, 1e-4f);
    auto nowhere = [](const glm::vec3 &) { return false; };
    EXPECT_FALSE(nearestReachableAlong(from, partner, 0.5f, nowhere).has_value());
}
