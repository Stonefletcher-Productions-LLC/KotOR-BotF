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

// NWScript routines implemented in tranche 4 (docs/routines_missing.md): the
// remaining string, message, creature, party, item and placeable routines.
// Where the public documentation is silent the chosen behaviour is stated in
// the test and in docs/routines_missing.md.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/effect/savingthrowincrease.h"
#include "reone/game/equipmentoperation.h"
#include "reone/game/event.h"
#include "reone/game/game.h"
#include "reone/game/journal.h"
#include "reone/game/party.h"
#include "reone/game/types.h"
#include "reone/game/location.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/encounter.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/trigger.h"
#include "reone/game/object/waypoint.h"
#include "reone/game/script/routines.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/script/executioncontext.h"
#include "reone/script/variable.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace reone::script;
using namespace testing;

namespace {

class Tranche4Routines : public TestWithParam<GameID> {
protected:
    void SetUp() override {
        engine.init();
        for (const char *table : {"genericdoors", "placeables"}) {
            TwoDA::Builder builder;
            builder.columns({"modelname"});
            builder.row({""});
            ON_CALL(engine.resourceModule().twoDas(), get(std::string(table)))
                .WillByDefault(Return(std::shared_ptr<TwoDA>(builder.build())));
        }
        TwoDA::Builder baseItems;
        baseItems.columns({"weapontype", "itemclass"});
        baseItems.row({"0", "armor"});
        baseItems.row({"4", "pistol"}); // WeaponType::Ranged
        ON_CALL(engine.resourceModule().twoDas(), get(std::string("baseitems")))
            .WillByDefault(Return(std::shared_ptr<TwoDA>(baseItems.build())));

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

    /** The party's player, who leads it. */
    std::shared_ptr<Creature> addLeader() {
        auto creature = addCreature();
        game->party().addMember(kNpcPlayer, creature);
        game->party().setPlayer(creature);
        return creature;
    }

    std::vector<std::string> feedback() const {
        std::vector<std::string> lines;
        for (const auto &entry : game->messageLog().entries()) {
            lines.push_back(entry.text);
        }
        return lines;
    }

    std::shared_ptr<Creature> addCreature(const glm::vec3 &position = glm::vec3(0.0f)) {
        auto creature = game->newCreature();
        creature->setPosition(position);
        area->add(creature);
        return creature;
    }

    Variable call(const std::string &name, std::vector<Variable> args) {
        int index = routines->getIndexByName(name);
        EXPECT_GE(index, 0) << name << " is not registered";
        return routines->get(index).invoke(args, execution);
    }

    static Variable object(const std::shared_ptr<Object> &o) { return Variable::ofObject(o->id()); }
    static Variable i(int v) { return Variable::ofInt(v); }
    static Variable at(float x, float y) {
        return Variable::ofLocation(std::make_shared<Location>(glm::vec3(x, y, 0.0f), 0.0f));
    }

    TestEngine engine;
    StubConsole console;
    NiceMock<scene::MockSceneGraph> sceneGraph;
    std::unique_ptr<Game> game;
    std::unique_ptr<Routines> routines;
    std::shared_ptr<Area> area;
    ExecutionContext execution;
};

constexpr int kObjectTypeCreature = 1;
constexpr int kObjectTypeWaypoint = 32;

} // namespace

// Strings

TEST_P(Tranche4Routines, insert_string_clamps_the_position_to_the_string) {
    auto insert = [&](const char *dest, const char *s, int position) {
        return call("InsertString", {Variable::ofString(dest), Variable::ofString(s), i(position)}).strValue;
    };
    // sync-1108: upstream (#387): only a position inside the destination takes the string.
    EXPECT_EQ("abXYcd", insert("abcd", "XY", 2));
    EXPECT_EQ("XYabcd", insert("abcd", "XY", 0));
    EXPECT_EQ("abcd", insert("abcd", "XY", 4));
    EXPECT_EQ("abcd", insert("abcd", "XY", -3));
    EXPECT_EQ("abcd", insert("abcd", "XY", 99));
    EXPECT_EQ("", insert("", "XY", 5));
}

TEST_P(Tranche4Routines, int_to_hex_string_is_0x_and_eight_lower_case_digits) {
    auto hex = [&](int value) { return call("IntToHexString", {i(value)}).strValue; };
    EXPECT_EQ("0x0000007b", hex(123));
    EXPECT_EQ("0x00000000", hex(0));
    EXPECT_EQ("0xffffffff", hex(-1));
    EXPECT_EQ("0x7fffffff", hex(2147483647));
}

// T4: retired Tranche4Routines.patterns_match_wildcards_blocks_and_alternatives_ignoring_case: our pattern matcher is gone; TestStringAgainstPattern parses with upstream's ListenPattern, covered by ListenPattern.* and ListenRoutines.test_string_against_pattern_is_one_or_zero_and_stateless (listenpattern.cpp)

// T4: retired Tranche4Routines.matched_substrings_follow_the_pattern_pieces_of_the_latest_test: upstream keeps the matched substrings on the listener a shout matched (Object::matchedSubstrings), not from TestStringAgainstPattern; covered by ListenPattern.pieces_start_with_full_string_in_original_case and Shout.delivery_sets_fields_and_runs_on_dialog

// Logging and messages

// Upstream: a message to the controlled creature goes to the feedback list;
// to anyone else it is dropped.
TEST_P(Tranche4Routines, messages_to_the_leader_reach_the_feedback_list_and_log_entries_do_not_throw) {
    auto player = addLeader();
    auto other = addCreature();
    call("SendMessageToPC", {object(player), Variable::ofString("hello")});
    EXPECT_EQ((std::vector<std::string> {"hello"}), feedback());
    call("SendMessageToPC", {object(other), Variable::ofString("not you")});
    call("SendMessageToPC", {Variable::ofObject(kObjectInvalid), Variable::ofString("nobody")});
    EXPECT_EQ(1u, feedback().size());
    EXPECT_NO_THROW(call("WriteTimestampedLogEntry", {Variable::ofString("an entry")}));
}

// Upstream (the engine's rule): the text goes to the feedback list, only for
// the controlled creature and only when it is not broadcast to the faction.
TEST_P(Tranche4Routines, floating_text_on_the_leader_goes_to_the_feedback_list) {
    auto leader = addLeader();
    auto other = addCreature();
    call("FloatingTextStringOnCreature", {Variable::ofString("Ouch"), object(leader), i(0)});
    EXPECT_EQ((std::vector<std::string> {"Ouch"}), feedback());
    call("FloatingTextStringOnCreature", {Variable::ofString("Faction"), object(leader), i(1)});
    call("FloatingTextStringOnCreature", {Variable::ofString("Other"), object(other), i(0)});
    call("FloatingTextStringOnCreature", {Variable::ofString("Nope"), Variable::ofObject(kObjectInvalid), i(0)});
    EXPECT_EQ(1u, feedback().size());
}

TEST_P(Tranche4Routines, intentionally_stubbed_routines_answer_their_documented_defaults) {
    EXPECT_EQ(1, call("StopRumblePattern", {i(1)}).intValue); // sync-1108: upstream #386
    EXPECT_EQ("", call("RandomName", {}).strValue);
    EXPECT_NO_THROW(call("ExportAllCharacters", {}));
    EXPECT_NO_THROW(call("SuppressStatusSummaryEntry", {i(1)}));
}


// Factions

// T4: retired Tranche4Routines.faction_rankings_pick_by_challenge_rating_damage_and_defense: our ranking rules (challenge rating, hit points, defense) are gone on purpose; upstream's selectFactionMember ranks by the engine's own scores (spell level, damage, armour class)

// Upstream: a faction holds no gold of its own (0 for any resident creature,
// -1 without one); the player's faction is led by its player character, any
// other by its member of the highest challenge rating.
TEST_P(Tranche4Routines, faction_gold_is_zero_and_the_leader_is_the_pc_or_the_highest_rating) {
    auto player = addCreature();
    player->setFaction(Faction::Player);
    auto enemy = addCreature();
    enemy->setFaction(Faction::Hostile1);
    enemy->setPC(false);
    auto captain = addCreature();
    captain->setFaction(Faction::Hostile1);
    captain->setPC(false);
    enemy->setChallengeRating(1.0f);
    captain->setChallengeRating(3.0f);
    game->party().giveGold(250);
    EXPECT_EQ(0, call("GetFactionGold", {object(player)}).intValue);
    EXPECT_EQ(0, call("GetFactionGold", {object(enemy)}).intValue);
    EXPECT_EQ(-1, call("GetFactionGold", {Variable::ofObject(kObjectInvalid)}).intValue);
    EXPECT_EQ(captain->id(), call("GetFactionLeader", {object(enemy)}).objectId);
    EXPECT_EQ(player->id(), call("GetFactionLeader", {object(player)}).objectId);
    EXPECT_EQ(-1, call("GetFactionMostFrequentClass", {Variable::ofObject(kObjectInvalid)}).intValue);
}

TEST_P(Tranche4Routines, nobody_is_levelling_up_outside_the_level_up_screen) {
    EXPECT_EQ(kObjectInvalid, call("GetPCLevellingUp", {}).objectId);
}

// Creature queries

TEST_P(Tranche4Routines, creature_flags_and_settings_read_back) {
    if (GetParam() != GameID::TSL) {
        GTEST_SKIP() << "KotOR II routines";
    }
    auto creature = addCreature();
    auto other = addCreature();
    EXPECT_EQ(255, call("GetMetaMagicFeat", {}).intValue) << "upstream: no metamagic outside a cast";
    EXPECT_EQ(0, call("GetIsXBox", {}).intValue);
    EXPECT_EQ(0, call("IsStealthed", {object(creature)}).intValue);
    EXPECT_EQ(0, call("IsRunning", {object(creature)}).intValue);
    // Upstream: the movement-rate row of the creature's appearance (none in this fixture).
    EXPECT_EQ(creature->movementRateRow(), call("GetMovementRate", {object(creature)}).intValue);

    call("SetHealTarget", {object(creature), object(other)});
    EXPECT_EQ(other->id(), call("GetHealTarget", {object(creature)}).objectId);
    call("SetHealTarget", {object(creature), Variable::ofObject(kObjectInvalid)});
    EXPECT_EQ(kObjectInvalid, call("GetHealTarget", {object(creature)}).objectId);

    call("SetBonusForcePoints", {object(creature), i(10)});
    call("AddBonusForcePoints", {object(creature), i(5)});
    EXPECT_EQ(15, call("GetBonusForcePoints", {object(creature)}).intValue);
    call("AddBonusForcePoints", {object(creature), i(-100)});
    EXPECT_EQ(-85, call("GetBonusForcePoints", {object(creature)}).intValue) << "upstream keeps a negative bonus";

    EXPECT_NO_THROW(call("SetCreatureAILevel", {object(creature), i(3)}));
    EXPECT_NO_THROW(call("ResetCreatureAILevel", {object(creature)}));

    EXPECT_EQ(creature->creaturePersonalSpace(), call("GetObjectPersonalSpace", {object(creature)}).floatValue);
    EXPECT_EQ(0.0f, call("GetObjectPersonalSpace", {Variable::ofObject(kObjectInvalid)}).floatValue);
    EXPECT_EQ(0, call("GetCombatActionsPending", {object(creature)}).intValue);
    EXPECT_EQ(0, call("GetHasFeatEffect", {i(1), object(creature)}).intValue);
    EXPECT_EQ(creature->attributes().getAggregateLevel(), call("GetCasterLevel", {object(creature)}).intValue);
}

TEST_P(Tranche4Routines, caster_level_metamagic_and_speed_apply_to_both_games) {
    auto creature = addCreature();
    EXPECT_EQ(255, call("GetMetaMagicFeat", {}).intValue) << "upstream: no metamagic outside a cast";
    EXPECT_EQ(creature->attributes().getAggregateLevel(), call("GetCasterLevel", {object(creature)}).intValue);
    EXPECT_EQ(0, call("GetCasterLevel", {object(area)}).intValue);
    EXPECT_EQ(creature->movementRateRow(), call("GetMovementRate", {object(creature)}).intValue);
    EXPECT_EQ(0, call("GetMovementRate", {object(area)}).intValue) << "upstream: 0 for anything but a creature";
}

TEST_P(Tranche4Routines, adjusting_attributes_skills_and_saves_changes_the_creature) {
    if (GetParam() != GameID::TSL) {
        GTEST_SKIP() << "KotOR II routines";
    }
    auto creature = addCreature();
    auto strength = creature->attributes().getAbilityScore(Ability::Strength);
    call("AdjustCreatureAttributes", {object(creature), i(0), i(3)});
    EXPECT_EQ(strength + 3, creature->attributes().getAbilityScore(Ability::Strength));
    call("AdjustCreatureAttributes", {object(creature), i(0), i(-1000)});
    EXPECT_EQ(strength + 3 - 1000, creature->attributes().getAbilityScore(Ability::Strength)) << "upstream does not floor it";

    // sync-1108: upstream's AdjustCreatureSkills (#387) adjusts only a skill the
    // skills table knows, without a floor; the fixture's table knows none.
    call("AdjustCreatureSkills", {object(creature), i(1), i(4)});
    EXPECT_EQ(0, creature->attributes().getSkillRank(SkillType::Demolitions));

    call("ModifyReflexSavingThrowBase", {object(creature), i(3)});
    call("ModifyWillSavingThrowBase", {object(creature), i(2)});
    call("ModifyFortitudeSavingThrowBase", {object(creature), i(-5)});
    // Upstream keeps these as the creature's saving throw bonuses.
    const int reflex = call("GetReflexSavingThrow", {object(creature)}).intValue;
    const int will = call("GetWillSavingThrow", {object(creature)}).intValue;
    call("ModifyReflexSavingThrowBase", {object(creature), i(2)});
    call("ModifyWillSavingThrowBase", {object(creature), i(-1)});
    EXPECT_EQ(reflex + 2, call("GetReflexSavingThrow", {object(creature)}).intValue);
    EXPECT_EQ(will - 1, call("GetWillSavingThrow", {object(creature)}).intValue);
}

TEST_P(Tranche4Routines, feats_and_powers_can_be_granted_outright) {
    if (GetParam() != GameID::TSL) {
        GTEST_SKIP() << "KotOR II routines";
    }
    // Upstream grants a feat feat.2da knows, and teaches a power to the creature's last class only.
    ON_CALL(engine.gameModule().feats(), get(static_cast<FeatType>(7))).WillByDefault(Return(std::make_shared<Feat>()));
    auto creature = addCreature();
    call("GrantFeat", {i(7), object(creature)});
    EXPECT_TRUE(creature->attributes().hasFeat(static_cast<FeatType>(7)));
    call("GrantSpell", {i(3), object(creature)});
    EXPECT_FALSE(creature->attributes().hasSpell(static_cast<SpellType>(3))) << "no class to learn it";
    call("GrantFeat", {i(8), object(creature)});
    EXPECT_FALSE(creature->attributes().hasFeat(static_cast<FeatType>(8))) << "not in feat.2da";
    EXPECT_NO_THROW(call("GrantFeat", {i(7), Variable::ofObject(kObjectInvalid)}));
}

// T4: retired Tranche4Routines.line_of_sight_and_random_destinations_without_a_scene_are_open: our "open without a scene" answers are gone; upstream's HasLineOfSight asks Area::isEyeLineClear for a caller in the area and GetRandomDestination searches the room walkmeshes

TEST_P(Tranche4Routines, last_weapon_used_is_what_the_creature_last_attacked_with) {
    // Upstream records the weapon of the attack's type (1: the right hand) when the attack is made.
    auto gff = Gff::Builder()
                   .field(Gff::Field::newInt("BaseItem", 1))
                   .field(Gff::Field::newWord("StackSize", 1))
                   .build();
    auto blaster = game->newItem();
    blaster->deserialize(*gff, SerializedIdentityContext::templateResource());
    auto creature = addCreature();
    EXPECT_EQ(kObjectInvalid, call("GetLastWeaponUsed", {object(creature)}).objectId);
    TestGameModule::equipForTest(*creature, InventorySlots::rightWeapon, blaster);
    creature->recordAttackWeapon(1);
    EXPECT_EQ(blaster->id(), call("GetLastWeaponUsed", {object(creature)}).objectId);
    creature->recordAttackWeapon(2);
    EXPECT_EQ(kObjectInvalid, call("GetLastWeaponUsed", {object(creature)}).objectId) << "nothing in the left hand";
    EXPECT_EQ(kObjectInvalid, call("GetLastWeaponUsed", {Variable::ofObject(kObjectInvalid)}).objectId);
}

// Upstream (the engine's rule): GetFirstAttacker / GetNextAttacker walk the
// attackers but always answer OBJECT_INVALID.
TEST_P(Tranche4Routines, attacker_walks_always_answer_invalid) {
    auto victim = addCreature();
    auto first = addCreature();
    first->setAttemptedAttackTarget(victim->id());
    EXPECT_EQ(kObjectInvalid, call("GetFirstAttacker", {object(victim)}).objectId);
    EXPECT_EQ(kObjectInvalid, call("GetNextAttacker", {object(victim)}).objectId);
}

TEST_P(Tranche4Routines, hearing_follows_the_creatures_perception) {
    auto listener = addCreature();
    auto noise = addCreature();
    EXPECT_EQ(0, call("GetObjectHeard", {object(noise), object(listener)}).intValue);
    listener->setObjectHeard(noise, true);
    EXPECT_EQ(1, call("GetObjectHeard", {object(noise), object(listener)}).intValue);
}

// T4: retired Tranche4Routines.weapon_effectiveness_needs_a_live_target: our live-target rule is gone; upstream asks the caller's Creature::isWeaponEffective against the target (no caller: 0)

TEST_P(Tranche4Routines, touch_attacks_answer_miss_hit_or_critical_and_need_a_target) {
    auto attacker = addCreature();
    auto target = addCreature();
    execution.args.push_back(Argument(ArgKind::Caller, Variable::ofObject(attacker->id())));
    for (int n = 0; n < 40; ++n) {
        int melee = call("TouchAttackMelee", {object(target)}).intValue;
        int ranged = call("TouchAttackRanged", {object(target), i(0)}).intValue;
        EXPECT_GE(melee, 0);
        EXPECT_LE(melee, 2);
        EXPECT_GE(ranged, 0);
        EXPECT_LE(ranged, 2);
    }
    EXPECT_EQ(0, call("TouchAttackMelee", {Variable::ofObject(kObjectInvalid)}).intValue);
}

// Locks

TEST_P(Tranche4Routines, locks_remember_who_locked_and_unlocked_them) {
    auto door = game->newDoor();
    area->add(door);
    auto player = addCreature();
    EXPECT_EQ(kObjectInvalid, door->lastLockedBy());
    door->setLocked(true);
    door->runLockScript(true, player->id());
    EXPECT_EQ(player->id(), door->lastLockedBy());
    door->runLockScript(false, player->id());
    EXPECT_EQ(player->id(), door->lastUnlockedBy());

    execution.args.push_back(Argument(ArgKind::Caller, Variable::ofObject(door->id())));
    EXPECT_EQ(player->id(), call("GetLastLocked", {}).objectId);
    EXPECT_EQ(player->id(), call("GetLastUnlocked", {}).objectId);
}

// Encounters, placeables, items

TEST_P(Tranche4Routines, encounter_spawn_counts_read_and_write_waves) {
    auto encounter = game->newEncounter();
    area->add(encounter);
    call("SetEncounterSpawnsMax", {i(5), object(encounter)});
    call("SetEncounterSpawnsCurrent", {i(2), object(encounter)});
    EXPECT_EQ(5, call("GetEncounterSpawnsMax", {object(encounter)}).intValue);
    EXPECT_EQ(2, call("GetEncounterSpawnsCurrent", {object(encounter)}).intValue);
    EXPECT_EQ(0, call("GetEncounterSpawnsMax", {object(addCreature())}).intValue);
}

TEST_P(Tranche4Routines, placeable_illumination_inventory_and_actions) {
    auto placeable = game->newPlaceable();
    area->add(placeable);
    // sync-1108: upstream answers a light state only for an appearance with a
    // light (placeables.2da); the fixture's has none.
    call("SetPlaceableIllumination", {object(placeable), i(1)});
    EXPECT_EQ(0, call("GetPlaceableIllumination", {object(placeable)}).intValue);

    EXPECT_EQ(0, call("GetHasInventory", {object(placeable)}).intValue);
    placeable->setHasInventory(true);
    EXPECT_EQ(1, call("GetHasInventory", {object(placeable)}).intValue);
    EXPECT_EQ(1, call("GetHasInventory", {object(addCreature())}).intValue);
    EXPECT_EQ(0, call("GetHasInventory", {object(area)}).intValue);

    // The placeable is not usable or locked here, so no action is possible.
    for (int action = 0; action < 4; ++action) {
        EXPECT_EQ(0, call("GetIsPlaceableObjectActionPossible", {object(placeable), i(action)}).intValue) << action;
    }
    EXPECT_EQ(0, call("GetIsPlaceableObjectActionPossible", {object(addCreature()), i(0)}).intValue);
}

TEST_P(Tranche4Routines, item_properties_and_armour_class_values) {
    auto property = [](int name, int costValue) {
        return Gff::Builder()
            .field(Gff::Field::newWord("PropertyName", name))
            .field(Gff::Field::newByte("CostTable", 0))
            .field(Gff::Field::newWord("CostValue", costValue))
            .build();
    };
    auto gff = Gff::Builder()
                   .field(Gff::Field::newInt("BaseItem", 0))
                   .field(Gff::Field::newWord("StackSize", 1))
                   .field(Gff::Field::newList("PropertiesList", {property(static_cast<int>(ItemProperty::AcBonus), 2),
                                                                 property(static_cast<int>(ItemProperty::AbilityBonus), 1)}))
                   .build();
    auto item = game->newItem();
    item->deserialize(*gff, SerializedIdentityContext::templateResource());
    EXPECT_EQ(1, call("GetItemHasItemProperty", {object(item), i(static_cast<int>(ItemProperty::AcBonus))}).intValue);
    EXPECT_EQ(1, call("GetItemHasItemProperty", {object(item), i(static_cast<int>(ItemProperty::AbilityBonus))}).intValue);
    EXPECT_EQ(0, call("GetItemHasItemProperty", {object(item), i(static_cast<int>(ItemProperty::DecreasedAc))}).intValue);
    EXPECT_EQ(0, call("GetItemHasItemProperty", {object(addCreature()), i(1)}).intValue);
    EXPECT_EQ(2, call("GetItemACValue", {object(item)}).intValue) << "upstream: every AC bonus counts";
    EXPECT_EQ(0, call("GetItemACValue", {object(addCreature())}).intValue);
}

// sync-1108: retired Tranche4Routines.a_pile_of_credits_is_worth_its_stack_size: upstream's GetGoldPieceValue (#449) is Item::cost, the added cost scaled by ChangeItemCost.

// Party and journal

TEST_P(Tranche4Routines, influence_is_clamped_and_modified_by_companion) {
    if (GetParam() != GameID::TSL) {
        GTEST_SKIP() << "KotOR II routines";
    }
    EXPECT_EQ(-1, call("GetInfluence", {i(2)}).intValue) << "upstream: never set";
    call("SetInfluence", {i(2), i(150)});
    EXPECT_EQ(100, call("GetInfluence", {i(2)}).intValue);
    call("ModifyInfluence", {i(2), i(-30)});
    EXPECT_EQ(70, call("GetInfluence", {i(2)}).intValue);
    call("ModifyInfluence", {i(2), i(-300)});
    EXPECT_EQ(0, call("GetInfluence", {i(2)}).intValue);
    call("SetInfluence", {i(-1), i(50)});
    EXPECT_EQ(0, call("GetInfluence", {i(-1)}).intValue);
    EXPECT_EQ(0, call("GetInfluence", {i(9999)}).intValue);
}

// sync-1108: retired Tranche4Routines.crafting_materials_are_the_party_pools_in_pieces_of_twenty_credits: upstream (#449) answers the caller creature's held count (Party::creatureCount) and the caller item's value; covered by upstream's inventoryroutines tests.

// sync-1108: retired Tranche4Routines.journal_world_entries_are_added_replaced_and_deleted: upstream keeps world entries on the module (Module::addWorldJournalEntry); Journal::worldEntries is now unused.

// sync-1108: retired Tranche4Routines.a_quest_entry_remembers_its_picture: upstream's SetJournalQuestEntryPicture is a no-op; Journal::entryPicture is now unused.

TEST_P(Tranche4Routines, the_map_flag_and_tutorial_windows_follow_their_switches) {
    if (GetParam() == GameID::TSL) {
        call("DisableMap", {i(1)});
        EXPECT_TRUE(game->party().persistedState().mapDisabled);
        call("DisableMap", {i(0)});
        EXPECT_FALSE(game->party().persistedState().mapDisabled);
    }
    EXPECT_TRUE(game->tutorialWindowsEnabled());
    call("SetTutorialWindowsEnabled", {i(0)});
    EXPECT_FALSE(game->tutorialWindowsEnabled());
    EXPECT_FALSE(game->showTutorialWindow(0));
}

TEST_P(Tranche4Routines, simple_world_switches_are_stored_for_scripts) {
    call("SetButtonMashCheck", {i(1)});
    EXPECT_EQ(1, call("GetButtonMashCheck", {}).intValue);
    call("SetButtonMashCheck", {i(0)});
    EXPECT_EQ(0, call("GetButtonMashCheck", {}).intValue);
    EXPECT_EQ("", call("GetLastConversation", {}).strValue);
    EXPECT_NE(nullptr, call("GetStartingLocation", {}).engineType);
}

TEST_P(Tranche4Routines, a_creature_can_be_hidden_and_the_destroyed_effect_ids_are_ignored_when_unknown) {
    if (GetParam() != GameID::TSL) {
        GTEST_SKIP() << "KotOR II routines";
    }
    auto creature = addCreature();
    EXPECT_NO_THROW(call("EnableRendering", {object(creature), i(0)}));
    EXPECT_NO_THROW(call("RemoveEffectByID", {object(creature), i(12345)}));
    EXPECT_NO_THROW(call("ForceHeartbeat", {object(creature)}));
    EXPECT_NO_THROW(call("ExploreAreaForPlayer", {object(area), object(creature)}));
}

// Upstream: only a trapped door, placeable or trigger answers, from its trap.
TEST_P(Tranche4Routines, owner_demolitions_reads_the_trap_only) {
    if (GetParam() != GameID::TSL) {
        GTEST_SKIP() << "KotOR II routines";
    }
    auto creature = addCreature();
    creature->attributes().setSkillRank(SkillType::Demolitions, 6);
    EXPECT_EQ(0, call("GetOwnerDemolitionsSkill", {object(creature)}).intValue);
    EXPECT_EQ(0, call("GetOwnerDemolitionsSkill", {Variable::ofObject(kObjectInvalid)}).intValue);
}

// T4: retired Tranche4Routines.events_for_conversation_and_item_activation_carry_their_kind: upstream builds both as numbered signal events (newEvent of SavedSignalEventType), not EventKind values; covered by ListenRoutines.event_conversation_is_type_7_without_parameters

// Equipment and item spells

TEST_P(Tranche4Routines, last_item_equipped_is_the_item_most_recently_put_on) {
    TwoDA::Builder baseItems;
    baseItems.columns({"weapontype", "itemclass", "equipableslots", "weaponwield", "numdice", "dietoroll", "maxattackrange",
                       "crithitmult", "critthreat", "damageflags", "ammunitiontype", "bodyvar"});
    baseItems.row({"1", "w_stunbaton", "48", "1", "1", "4", "1.5", "2", "2", "2", "-1", ""});
    ON_CALL(engine.resourceModule().twoDas(), get(std::string("baseitems")))
        .WillByDefault(Return(std::shared_ptr<TwoDA>(baseItems.build())));
    auto makeBaton = [&] {
        auto gff = Gff::Builder()
                       .field(Gff::Field::newInt("BaseItem", 0))
                       .field(Gff::Field::newWord("StackSize", 1))
                       .build();
        auto item = game->newItem();
        item->deserialize(*gff, SerializedIdentityContext::templateResource());
        return item;
    };
    auto creature = addCreature();
    creature->setPC(false); // no minimum equip level
    EXPECT_EQ(kObjectInvalid, call("GetLastItemEquipped", {}).objectId) << "nothing equipped yet";

    auto first = makeBaton();
    auto second = makeBaton();
    // Upstream: an equipment operation signals the module; the record is set at the delivery.
    creature->addItem(first);
    creature->addItem(second);
    ASSERT_EQ(EquipmentOperationOutcome::Applied, applyEquipmentOperation(*game, *creature, *creature, first, InventorySlots::rightWeapon));
    game->module()->dispatchDueSavedEvents();
    auto worn = creature->getEquippedItem(InventorySlots::rightWeapon);
    ASSERT_TRUE(worn);
    EXPECT_EQ(worn->id(), call("GetLastItemEquipped", {}).objectId);
    (void)second;
}

// T4: retired Tranche4Routines.spell_cast_item_is_the_item_argument_of_the_impact_script: upstream reads the caller's spell script context (Object::spellScriptContext), which the spell impact delivery sets; the ArgKind::SpellCastItem argument it read is gone

INSTANTIATE_TEST_SUITE_P(BothGames, Tranche4Routines, Values(GameID::KotOR, GameID::TSL));
