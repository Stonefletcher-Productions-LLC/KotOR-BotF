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

// NWScript routines implemented in tranche 2 (docs/routines_missing.md): effect
// subtype and duration queries, stealth XP, and faction queries.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <map>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/effect.h"
#include "reone/game/effect/regenerate.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/script/routines.h"
#include "reone/script/executioncontext.h"
#include "reone/script/variable.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace reone::script;
using namespace testing;

namespace {

class Tranche2Routines : public TestWithParam<GameID> {
protected:
    void SetUp() override {
        engine.init();
        game = std::make_unique<Game>(GetParam(), std::filesystem::path {}, engine.options(), engine.services(), console);
        game->initLocalServices();
        ON_CALL(engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(sceneGraph));
        routines = std::make_unique<Routines>(GetParam(), game.get(), &engine.services());
        routines->init();
        area = game->newArea();
        TestGameModule::setActiveModuleArea(*game, area);
        // Upstream's faction routines answer only for the factions repute.2da knows.
        IReputes::State known;
        known.factions.resize(32);
        ON_CALL(static_cast<MockReputes &>(engine.services().game.reputes), state()).WillByDefault(Return(known));
    }

    std::shared_ptr<Creature> addCreature(Faction faction = Faction::Friendly1) {
        auto creature = game->newCreature();
        creature->setFaction(faction);
        area->add(creature);
        return creature;
    }

    /** An NPC record (upstream creatures start as player characters). */
    std::shared_ptr<Creature> addNpc(Faction faction) {
        auto creature = addCreature(faction);
        creature->setPC(false);
        return creature;
    }

    Variable call(const std::string &name, std::vector<Variable> args) {
        int index = routines->getIndexByName(name);
        EXPECT_GE(index, 0) << name << " is not registered";
        return routines->get(index).invoke(args, execution);
    }

    static Variable object(const std::shared_ptr<Object> &o) { return Variable::ofObject(o->id()); }
    static Variable i(int v) { return Variable::ofInt(v); }

    std::shared_ptr<Effect> regenerate() { return std::make_shared<RegenerateEffect>(1, 1.0f); }

    TestEngine engine;
    StubConsole console;
    std::unique_ptr<Game> game;
    std::unique_ptr<Routines> routines;
    NiceMock<scene::MockSceneGraph> sceneGraph;
    std::shared_ptr<Area> area;
    ExecutionContext execution;
};

constexpr int kSubtypeMagical = 8;
constexpr int kSubtypeSupernatural = 16;
constexpr int kSubtypeExtraordinary = 24;

} // namespace

// Effects

// Upstream: a new effect value has no subtype until a script marks it.
TEST_P(Tranche2Routines, an_effect_value_starts_out_without_a_subtype_and_unapplied) {
    auto effect = regenerate();
    EXPECT_EQ(static_cast<int>(EffectCategory::None), call("GetEffectSubType", {Variable::ofEffect(effect)}).intValue);
    EXPECT_EQ(static_cast<int>(DurationType::Instant), call("GetEffectDurationType", {Variable::ofEffect(effect)}).intValue);
}

// Upstream hands back a marked copy of the effect value.
TEST_P(Tranche2Routines, subtype_routines_mark_the_effect_and_hand_it_back) {
    auto effect = regenerate();
    Variable supernatural = call("SupernaturalEffect", {Variable::ofEffect(effect)});
    ASSERT_NE(nullptr, supernatural.engineType);
    EXPECT_EQ(kSubtypeSupernatural, call("GetEffectSubType", {supernatural}).intValue);
    EXPECT_EQ(kSubtypeExtraordinary, call("GetEffectSubType", {call("ExtraordinaryEffect", {supernatural})}).intValue);
    EXPECT_EQ(kSubtypeMagical, call("GetEffectSubType", {call("MagicalEffect", {supernatural})}).intValue);
}

// The applied effects a script walks keep the subtype and report the duration type.
TEST_P(Tranche2Routines, applying_an_effect_keeps_its_subtype_and_reports_the_duration_type) {
    auto creature = addCreature();
    Variable marked = call("SupernaturalEffect", {Variable::ofEffect(regenerate())});
    creature->applyEffect(std::static_pointer_cast<Effect>(marked.engineType), DurationType::Temporary, 30.0f);
    creature->applyEffect(regenerate(), DurationType::Permanent);
    const int unmarked = call("GetEffectSubType", {Variable::ofEffect(regenerate())}).intValue;

    std::map<int, int> subtypeByDuration;
    Variable effect = call("GetFirstEffect", {object(creature)});
    for (int n = 0; n < 4 && call("GetIsEffectValid", {effect}).intValue; ++n) {
        subtypeByDuration[call("GetEffectDurationType", {effect}).intValue] = call("GetEffectSubType", {effect}).intValue;
        effect = call("GetNextEffect", {object(creature)});
    }
    ASSERT_EQ(2u, subtypeByDuration.size());
    EXPECT_EQ(kSubtypeSupernatural, subtypeByDuration[static_cast<int>(DurationType::Temporary)]);
    EXPECT_EQ(unmarked, subtypeByDuration[static_cast<int>(DurationType::Permanent)]);
}

TEST_P(Tranche2Routines, saved_effect_values_report_their_recorded_duration_and_subtype) {
    // Upstream keeps the category and the duration type apart on the record.
    EffectInstance instance = regenerate()->saveFacingInstance();
    instance.setCategory(EffectCategory::Supernatural);
    instance.setDurationType(DurationType::Temporary);
    auto saved = std::make_shared<SavedEffectValue>(instance);
    EXPECT_EQ(static_cast<int>(DurationType::Temporary), call("GetEffectDurationType", {Variable::ofEffect(saved)}).intValue);
    EXPECT_EQ(kSubtypeSupernatural, call("GetEffectSubType", {Variable::ofEffect(saved)}).intValue);

    // The routines hand back a marked copy; the duration type carries over.
    Variable extraordinary = call("ExtraordinaryEffect", {Variable::ofEffect(saved)});
    EXPECT_EQ(kSubtypeExtraordinary, call("GetEffectSubType", {extraordinary}).intValue);
    EXPECT_EQ(static_cast<int>(DurationType::Temporary), call("GetEffectDurationType", {extraordinary}).intValue);
}

// Stealth XP

TEST_P(Tranche2Routines, stealth_xp_maximum_and_decrement_read_back_what_was_set) {
    // sync-1108: upstream's stealth XP routines act on the controlled creature's area.
    auto leader = addCreature();
    game->party().addMember(kNpcPlayer, leader);
    game->party().setPlayer(leader);
    EXPECT_EQ(0, call("GetMaxStealthXP", {}).intValue);
    area->setMaxStealthXP(150);
    EXPECT_EQ(150, call("GetMaxStealthXP", {}).intValue);

    EXPECT_EQ(0, call("GetStealthXPDecrement", {}).intValue);
    call("SetStealthXPDecrement", {i(7)});
    EXPECT_EQ(7, call("GetStealthXPDecrement", {}).intValue);
    EXPECT_EQ(7, area->stealthXPDecrement());
}

// Factions

// Upstream: bPCOnly picks the members whose player-character flag matches it
// (default 1: the player characters), in the order they joined the faction.
TEST_P(Tranche2Routines, faction_members_are_cycled_in_join_order_and_only_player_characters_by_default) {
    auto pc = addCreature(Faction::Player);
    game->party().addMember(kNpcPlayer, pc);
    game->party().setPlayer(pc);
    auto companion = addNpc(Faction::Player);
    auto guard = addNpc(Faction::Hostile1);
    auto other = addNpc(Faction::Player);

    // The members that are not player characters.
    std::vector<uint32_t> found;
    Variable member = call("GetFirstFactionMember", {object(pc), i(0)});
    while (member.objectId != kObjectInvalid && found.size() < 8) {
        found.push_back(member.objectId);
        member = call("GetNextFactionMember", {object(pc), i(0)});
    }
    EXPECT_EQ((std::vector<uint32_t> {companion->id(), other->id()}), found);

    // The default is the player characters.
    found.clear();
    member = call("GetFirstFactionMember", {object(companion)});
    while (member.objectId != kObjectInvalid && found.size() < 8) {
        found.push_back(member.objectId);
        member = call("GetNextFactionMember", {object(companion)});
    }
    EXPECT_EQ((std::vector<uint32_t> {pc->id()}), found);

    // A faction of one, and nothing for an invalid object.
    EXPECT_EQ(guard->id(), call("GetFirstFactionMember", {object(guard), i(0)}).objectId);
    EXPECT_EQ(kObjectInvalid, call("GetNextFactionMember", {object(guard), i(0)}).objectId);
    EXPECT_EQ(kObjectInvalid, call("GetFirstFactionMember", {Variable::ofObject(kObjectInvalid)}).objectId);
}

TEST_P(Tranche2Routines, a_new_first_call_restarts_the_cycle) {
    auto a = addNpc(Faction::Hostile1);
    auto b = addNpc(Faction::Hostile1);
    EXPECT_EQ(a->id(), call("GetFirstFactionMember", {object(a), i(0)}).objectId);
    EXPECT_EQ(a->id(), call("GetFirstFactionMember", {object(a), i(0)}).objectId);
    EXPECT_EQ(b->id(), call("GetNextFactionMember", {object(a), i(0)}).objectId);
    EXPECT_EQ(kObjectInvalid, call("GetNextFactionMember", {object(a), i(0)}).objectId);
}

TEST_P(Tranche2Routines, faction_averages_are_whole_numbers_over_every_member) {
    auto a = addCreature(Faction::Hostile1);
    auto b = addCreature(Faction::Hostile1);
    auto c = addCreature(Faction::Hostile1);
    addCreature(Faction::Friendly1)->setXP(9999); // another faction: not counted
    a->setXP(100);
    b->setXP(200);
    c->setXP(201);
    a->setGoodEvil(10);
    b->setGoodEvil(20);
    c->setGoodEvil(25);

    EXPECT_EQ(167, call("GetFactionAverageXP", {object(a)}).intValue);
    // Upstream answers an ALIGNMENT_* constant: each member below 41 is dark side (3).
    EXPECT_EQ(3, call("GetFactionAverageGoodEvilAlignment", {object(b)}).intValue);
    EXPECT_EQ(0, call("GetFactionAverageLevel", {object(c)}).intValue);
    for (const char *name : {"GetFactionAverageXP", "GetFactionAverageGoodEvilAlignment", "GetFactionAverageLevel"}) {
        EXPECT_EQ(-1, call(name, {Variable::ofObject(kObjectInvalid)}).intValue) << name;
    }
}

// Upstream: GetReputation(oSource, oTarget) answers how oTarget's faction
// regards oSource's; without a source, neutral (50); without a target, -1.
TEST_P(Tranche2Routines, reputation_is_how_the_targets_faction_regards_the_sources) {
    auto guard = addCreature(Faction::Hostile1);
    auto trader = addCreature(Faction::Friendly1);
    auto pc = addCreature(Faction::Player);
    auto &reputes = static_cast<MockReputes &>(engine.services().game.reputes);
    ON_CALL(reputes, getReputation(Faction::Friendly1, Faction::Hostile1)).WillByDefault(Return(20));
    ON_CALL(reputes, getReputation(Faction::Hostile1, Faction::Friendly1)).WillByDefault(Return(70));
    ON_CALL(reputes, getReputation(Faction::Hostile1, Faction::Player)).WillByDefault(Return(5));
    ON_CALL(reputes, getReputation(Faction::Player, Faction::Hostile1)).WillByDefault(Return(140));

    EXPECT_EQ(20, call("GetReputation", {object(guard), object(trader)}).intValue);
    EXPECT_EQ(70, call("GetReputation", {object(trader), object(guard)}).intValue);
    // A relationship with the player's faction is read from the player's side, unclamped.
    EXPECT_EQ(140, call("GetReputation", {object(guard), object(pc)}).intValue);
    EXPECT_EQ(140, call("GetReputation", {object(pc), object(guard)}).intValue);
    EXPECT_EQ(50, call("GetReputation", {Variable::ofObject(kObjectInvalid), object(pc)}).intValue);
    EXPECT_EQ(-1, call("GetReputation", {object(guard), Variable::ofObject(kObjectInvalid)}).intValue);
}

INSTANTIATE_TEST_SUITE_P(BothGames, Tranche2Routines, Values(GameID::KotOR, GameID::TSL));
