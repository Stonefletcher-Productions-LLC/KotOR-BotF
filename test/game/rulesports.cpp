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

// Rules ported piece by piece from the vrifftech fork's rules rewrite (bc1b6d7e9, with its
// follow-up 64f5cb984), rewritten for this fork (eval/spec/vrifftech_rules_triage.md).

#include <limits>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/action/attackobject.h"
#include "reone/game/combat.h"
#include "reone/game/combatfeedback.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/spell.h"
#include "reone/game/effect/blind.h"
#include "reone/game/effect/forcebody.h"
#include "reone/game/effect/heal.h"
#include "reone/game/effect/healforcepoints.h"
#include "reone/game/effect/immunity.h"
#include "reone/game/effect/paralyze.h"
#include "reone/game/game.h"
#include "reone/game/messagelog.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/resource/2da.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

class RulesPorts : public Test {
protected:
    void start(GameID id = GameID::KotOR) {
        _game.reset();
        _engine.init();
        _game = std::make_unique<Game>(id, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        EXPECT_CALL(_engine.resourceModule().strings(), getText(_)).Times(AnyNumber()).WillRepeatedly(Return(std::string()));
        text(1483, "<CUSTOM0> is immune to Paralysis");
        text(1480, "<CUSTOM0> is immune to critical hits");
        text(1495, "<CUSTOM0> : Healed <CUSTOM1> hit points.");
        text(1031, "<CUSTOM0> regains <CUSTOM1> Force Points.");
    }

    void TearDown() override {
        if (_game) {
            Mock::VerifyAndClearExpectations(&_engine.resourceModule().strings());
        }
    }

    void text(int strRef, const std::string &value) {
        EXPECT_CALL(_engine.resourceModule().strings(), getText(strRef)).Times(AnyNumber()).WillRepeatedly(Return(value));
    }

    std::shared_ptr<Creature> creature(const std::string &name) {
        auto result = _game->newCreature();
        // Upstream creatures start as player characters, whose maximum is their level history.
        result->setPC(false);
        result->setName(name);
        result->setMaxHitPoints(100);
        result->setCurrentHitPoints(100);
        return result;
    }

    std::shared_ptr<Creature> leader(const std::string &name) {
        auto result = creature(name);
        _game->party().addMember(kNpcPlayer, result);
        return result;
    }

    std::vector<std::string> lines() const {
        std::vector<std::string> result;
        for (const auto &entry : _game->messageLog().entries()) {
            result.push_back(entry.text);
        }
        return result;
    }

    std::shared_ptr<Effect> paralyzeFrom(const std::shared_ptr<Object> &creator) {
        auto effect = std::make_shared<ParalyzeEffect>();
        effect->setSaveFacingCreator(creator);
        return effect;
    }

    TestEngine _engine;
    StubConsole _console;
    std::unique_ptr<Game> _game;
};

} // namespace

// --- Combat feedback ----------------------------------------------------------------

TEST_F(RulesPorts, an_effect_refused_by_immunity_tells_the_immune_leader) {
    start();
    auto pc = leader("Revan");
    auto caster = creature("Sith");
    pc->applyEffect(std::make_shared<ImmunityEffect>(ImmunityType::Paralysis), DurationType::Permanent);

    pc->applyEffect(paralyzeFrom(caster), DurationType::Temporary, 6.0f);

    EXPECT_FALSE(pc->hasEffect(EffectType::Paralyze));
    EXPECT_THAT(lines(), ElementsAre("Revan is immune to Paralysis"));
}

TEST_F(RulesPorts, an_effect_refused_by_immunity_tells_its_creator_once) {
    start();
    auto pc = leader("Revan");
    auto droid = creature("Droid");
    droid->applyEffect(std::make_shared<ImmunityEffect>(ImmunityType::Paralysis), DurationType::Permanent);
    droid->applyEffect(paralyzeFrom(pc), DurationType::Temporary, 6.0f);
    EXPECT_THAT(lines(), ElementsAre("Droid is immune to Paralysis"));

    // Neither the target nor the creator is the leader: no line.
    auto other = creature("Other");
    droid->applyEffect(paralyzeFrom(other), DurationType::Temporary, 6.0f);
    EXPECT_EQ(1u, lines().size());
}

// Upstream's immunity lines are internal to combatfeedback.cpp (our effectImmunityStrRef is gone):
// an immunity type without a line of its own is checked through what the log shows.
TEST_F(RulesPorts, immunity_types_without_a_line_of_their_own_report_nothing) {
    start();
    auto pc = leader("Revan");
    auto caster = creature("Sith");
    pc->applyEffect(std::make_shared<ImmunityEffect>(ImmunityType::Blindness), DurationType::Permanent);
    auto blind = std::make_shared<BlindEffect>();
    blind->setSaveFacingCreator(caster);
    pc->applyEffect(blind, DurationType::Temporary, 6.0f);
    EXPECT_FALSE(pc->hasEffect(EffectType::Blindness));
    EXPECT_TRUE(lines().empty());
}

TEST_F(RulesPorts, healing_names_the_hit_points_restored) {
    start();
    auto pc = leader("Revan");
    pc->setCurrentHitPoints(90);
    pc->applyEffect(std::make_shared<HealEffect>(25), DurationType::Instant);
    EXPECT_EQ(100, pc->currentHitPoints());
    EXPECT_THAT(lines(), ElementsAre("Revan : Healed 10 hit points."));

    // Upstream rule: a heal at full vitality is still reported, as nothing restored.
    pc->applyEffect(std::make_shared<HealEffect>(5), DurationType::Instant);
    EXPECT_THAT(lines(), ElementsAre("Revan : Healed 10 hit points.", "Revan : Healed 0 hit points."));
}

TEST_F(RulesPorts, force_healing_tells_only_the_healed_creatures_player_in_tsl) {
    start(GameID::TSL);
    auto &resources = _engine.services().resource;
    Classes classes(resources.strings, resources.twoDas);
    CreatureClass consular(ClassType::JediConsular, classes, resources.strings, resources.twoDas);
    auto pc = leader("Exile");
    auto ally = creature("Ally");
    constexpr int allyNpc = 0;
    ASSERT_TRUE(_game->party().addAvailableMember(allyNpc, ally));
    ASSERT_TRUE(_game->party().addMember(allyNpc, ally));
    ASSERT_EQ(pc, _game->party().getLeader());
    for (auto *member : {pc.get(), ally.get()}) {
        member->attributes().addClassLevels(&consular, 1);
        member->addBaseForcePoints(50);
        member->setCurrentForcePoints(10);
        ASSERT_EQ(10, member->currentForce());
    }

    ally->applyEffect(std::make_shared<HealForcePointsEffect>(5), DurationType::Instant);
    EXPECT_EQ(15, ally->currentForce());
    EXPECT_TRUE(lines().empty());
    pc->applyEffect(std::make_shared<HealForcePointsEffect>(5), DurationType::Instant);
    EXPECT_EQ(15, pc->currentForce());
    EXPECT_THAT(lines(), ElementsAre("Exile regains 5 Force Points."));
}

TEST_F(RulesPorts, kotor_shows_no_force_healing_line) {
    start(GameID::KotOR);
    auto &resources = _engine.services().resource;
    Classes classes(resources.strings, resources.twoDas);
    CreatureClass consular(ClassType::JediConsular, classes, resources.strings, resources.twoDas);
    auto pc = leader("Revan");
    pc->attributes().addClassLevels(&consular, 1);
    pc->addBaseForcePoints(50);
    pc->setCurrentForcePoints(10);
    ASSERT_EQ(10, pc->currentForce());

    pc->applyEffect(std::make_shared<HealForcePointsEffect>(5), DurationType::Instant);
    EXPECT_EQ(15, pc->currentForce());
    EXPECT_TRUE(lines().empty());
}

TEST(RulesPortsLog, an_empty_line_is_not_written) {
    MessageLog log;
    log.add(MessageLog::kFeedbackMessageType, MessageLog::Style::Normal, "");
    EXPECT_TRUE(log.entries().empty());
    log.add(MessageLog::kFeedbackMessageType, MessageLog::Style::Normal, "x");
    EXPECT_EQ(1u, log.entries().size());
}

// --- String tokens 26 and 27 ----------------------------------------------------------

// Upstream reads stringtokens.2da in Game::initTables, which only Game::init
// runs, so the test serves the table and then runs the game's table init.
TEST_F(RulesPorts, the_bounty_token_reads_the_nar_shaddaa_global_in_tsl) {
    for (GameID id : {GameID::TSL, GameID::KotOR}) {
        start(id);
        TwoDA::Builder builder;
        builder.columns({"token", "actioncode", "default", "strref1", "strref2", "strref3", "strref4"});
        builder.row({"BountyValue", "27", "-1", "-1", "-1", "-1", "-1"});
        std::shared_ptr<TwoDA> table(builder.build());
        EXPECT_CALL(_engine.resourceModule().twoDas(), get("stringtokens")).Times(AnyNumber()).WillRepeatedly(Return(table));
        // Game::initTables also reads the key bindings.
        for (const char *keys : {"keymap", "bindablekeys"}) {
            ON_CALL(_engine.resourceModule().twoDas(), get(std::string(keys))).WillByDefault(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
        }
        TestGameModule::initTables(*_game);
        _game->setGlobalNumber("300NAR_Bounty", 7);
        EXPECT_EQ(id == GameID::TSL ? std::string("3500") : std::string(kUnrecognizedToken),
                  _game->substituteCustomTokens("<BountyValue>"));
        Mock::VerifyAndClearExpectations(&_engine.resourceModule().twoDas());
        _engine.resourceModule().twoDas().allowAnyLookup();
    }
}

// --- Cast costs -----------------------------------------------------------------------

// T4: retired RulesPorts.a_casts_force_point_cost_is_recorded_as_it_begins: our cast-begin record is gone on purpose; upstream works the recorded cost out of the spell when asked (Creature::recordedSpellForcePointCost).

// --- Combat rounds ----------------------------------------------------------------------

// T4: retired RulesPorts.a_command_cleared_after_its_turn_lets_its_round_run_out,
// RulesPorts.a_command_cleared_before_its_turn_leaves_its_round_at_once,
// RulesPorts.a_round_whose_target_is_down_ends_when_its_command_does and
// RulesPorts.a_creature_that_is_down_leaves_its_side_of_the_round: they read our round bookkeeping
// (abandoned sides, a waiting attacker joining the old round), which upstream's CombatRound
// replaced; its round lifetimes are covered by CombatRoundReferences.* (completed_or_dequeued_actions_do_not_keep_rounds_alive,
// dead_but_live_target_is_a_gameplay_condition, retired_target_prunes_round_and_cancels_without_damage).

