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

// Rules driven by 2DA columns K1 defines (campaign batch C01).

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/resource.h"

#include "reone/game/d20/classes.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/skills.h"
#include "reone/game/d20/spells.h"
#include "reone/game/effect/abilitydecrease.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/game/effect/linkeffects.h"
#include "reone/game/effect/poison.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/game/script/routines.h"
#include "reone/script/executioncontext.h"
#include "reone/script/routine.h"
#include "reone/script/variable.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

std::shared_ptr<TwoDA> makeTable(
    const std::vector<std::string> &columns,
    const std::vector<std::vector<std::string>> &rows) {
    TwoDA::Builder builder;
    builder.columns(columns);
    for (const auto &row : rows) {
        builder.row(row);
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

// classes.2da with a soldier (row 0) and a Jedi Consular (row 4).
std::shared_ptr<TwoDA> makeClassesTable() {
    const std::vector<std::string> columns = {
        "name", "description", "hitdie", "skillpointbase", "str", "dex", "con", "int", "wis", "cha",
        "skillstable", "savingthrowtable", "attackbonustable", "featstable", "featgain", "spellgaintable",
        "forcedie", "spellcaster"};
    std::vector<std::vector<std::string>> rows(9, std::vector<std::string>(columns.size()));
    rows[0] = {"1", "2", "10", "4", "14", "10", "10", "10", "10", "10", "sol", "save", "attack", "sol", "", "", "0", "0"};
    rows[4] = {"1", "2", "6", "2", "10", "10", "10", "10", "14", "10", "jcn", "save", "attack", "jcn", "", "JCN", "8", "1"};
    // A class with a force die but no spellcasting gets no force points.
    rows[6] = {"1", "2", "12", "2", "10", "10", "10", "10", "10", "10", "sol", "save", "attack", "", "", "", "5", "0"};
    return makeTable(columns, rows);
}

// feat.2da: 4 rows; the soldier is granted feat 1 at level 1 and feat 3 at
// level 2, and recommends 2 then 1.
std::shared_ptr<TwoDA> makeFeatTable() {
    return makeTable(
        {"label", "sol_list", "sol_granted", "sol_recom", "jcn_list", "jcn_granted", "jcn_recom"},
        {{"f0", "0", "-1", "", "0", "-1", ""},
         {"f1", "3", "1", "2", "4", "-1", ""},
         {"f2", "1", "-1", "1", "3", "1", "1"},
         {"f3", "3", "2", "", "4", "", ""}});
}

std::shared_ptr<TwoDA> makeSkillsTable() {
    return makeTable(
        {"label", "sol_class", "sol_reco", "jcn_class", "jcn_reco"},
        {{"computeruse", "0", "3", "1", ""},
         {"demolitions", "1", "1", "0", ""},
         {"stealth", "0", "", "0", ""},
         {"awareness", "1", "2", "1", "1"}});
}

class ClassRules : public Test {
protected:
    NiceMock<MockStrings> strings;
    NiceMock<MockTwoDAs> twoDas;
    std::unique_ptr<Classes> classes;

    void SetUp() override {
        ON_CALL(twoDas, get("classes")).WillByDefault(Return(makeClassesTable()));
        ON_CALL(twoDas, get("skills")).WillByDefault(Return(makeSkillsTable()));
        ON_CALL(twoDas, get("feat")).WillByDefault(Return(makeFeatTable()));
        ON_CALL(twoDas, get("save")).WillByDefault(Return(makeTable({"level", "fortsave", "refsave", "willsave"}, {{"1", "0", "0", "0"}})));
        ON_CALL(twoDas, get("attack")).WillByDefault(Return(makeTable({"bab"}, {{"0"}})));
        classes = std::make_unique<Classes>(strings, twoDas);
    }
};

class FakeFeats : public IFeats {
public:
    std::set<FeatType> selectable;
    // A feat that needs another (prerequisite -> dependant).
    std::map<FeatType, FeatType> requires;

    void init() {}
    std::shared_ptr<Feat> get(FeatType) const override { return nullptr; }
    int getLevelUpChoiceCount(const CreatureAttributes &, const CreatureClass &) const override { return 0; }
    // MERGE-NOTE(buildfix): upstream's IFeats choice interface.
    std::vector<FeatType> getChoosableFeats(const FeatChoice &choice) const override {
        std::vector<FeatType> result;
        for (auto type : selectable) {
            if (choice.attributes.hasFeat(type) || choice.chosen.get().count(type)) {
                continue;
            }
            auto it = requires.find(type);
            if (it == requires.end() || choice.attributes.hasFeat(it->second)) {
                result.push_back(type);
            }
        }
        return result;
    }
    bool hasPrerequisites(FeatType, const CreatureAttributes &, const std::set<FeatType> &, const std::set<FeatType> &) const override { return true; }
    std::vector<FeatDisplayEntry> getLevelUpDisplayEntries(const CreatureAttributes &, const CreatureClass &) const override { return {}; }
    std::vector<FeatChartRow> getFeatChart(const CreatureAttributes &, const CreatureClass &, const std::string &, bool) const override { return {}; }
    std::vector<FeatChartRow> getOwnedFeatChart(const CreatureAttributes &, const std::set<FeatType> &) const override { return {}; }
    std::vector<FeatType> addGrantedFeats(CreatureAttributes &, std::optional<RacialType>, int, const std::string &, bool) const override { return {}; }
};

} // namespace

TEST_F(ClassRules, force_die_counts_only_for_spellcaster_classes) {
    auto soldier = classes->get(ClassType::Soldier);
    auto consular = classes->get(ClassType::JediConsular);
    auto combatDroid = classes->get(ClassType::CombatDroid);
    ASSERT_TRUE(soldier && consular && combatDroid);

    EXPECT_FALSE(soldier->isSpellCaster());
    EXPECT_EQ(0, soldier->forcePointsPerLevel());
    EXPECT_TRUE(consular->isSpellCaster());
    EXPECT_EQ(8, consular->forcePointsPerLevel());
    EXPECT_EQ(0, combatDroid->forcePointsPerLevel());

    CreatureAttributes attributes;
    attributes.addClassLevels(soldier.get(), 3);
    attributes.addClassLevels(consular.get(), 2);
    EXPECT_EQ(16, attributes.getAggregateForceDie());
}

// Upstream reads the grant level (getFeatGrantedLevel, covered by GrantedFeatsTest); our
// grantFeatsUpToLevel (co-op progression and companion auto-level) adds them by class level.
TEST_F(ClassRules, granted_feats_follow_class_level) {
    auto soldier = classes->get(ClassType::Soldier);
    ASSERT_TRUE(soldier);

    EXPECT_EQ(1, soldier->getFeatGrantedLevel(static_cast<FeatType>(1)).value_or(-1));
    EXPECT_EQ(2, soldier->getFeatGrantedLevel(static_cast<FeatType>(3)).value_or(-1));
    EXPECT_FALSE(soldier->getFeatGrantedLevel(static_cast<FeatType>(0)));

    CreatureAttributes attributes;
    soldier->grantFeatsUpToLevel(attributes, 1);
    EXPECT_TRUE(attributes.hasFeat(static_cast<FeatType>(1)));
    EXPECT_FALSE(attributes.hasFeat(static_cast<FeatType>(3)));
    soldier->grantFeatsUpToLevel(attributes, 2);
    EXPECT_TRUE(attributes.hasFeat(static_cast<FeatType>(1)));
    EXPECT_TRUE(attributes.hasFeat(static_cast<FeatType>(3)));
    EXPECT_FALSE(attributes.hasFeat(static_cast<FeatType>(0)));

    // Another class's grant column is its own.
    auto consular = classes->get(ClassType::JediConsular);
    EXPECT_EQ(1, consular->getFeatGrantedLevel(static_cast<FeatType>(2)).value_or(-1));
    EXPECT_FALSE(consular->getFeatGrantedLevel(static_cast<FeatType>(1)));
}

TEST_F(ClassRules, recommendations_are_ordered_by_priority) {
    auto soldier = classes->get(ClassType::Soldier);
    ASSERT_TRUE(soldier);
    EXPECT_THAT(soldier->recommendedFeats(), ElementsAre(static_cast<FeatType>(2), static_cast<FeatType>(1)));
    EXPECT_THAT(soldier->recommendedSkills(), ElementsAre(SkillType::Demolitions, SkillType::Awareness, SkillType::ComputerUse));

    auto consular = classes->get(ClassType::JediConsular);
    EXPECT_THAT(consular->recommendedSkills(), ElementsAre(SkillType::Awareness));
}

// Feat 1 stands in for feat 0, which upstream's isValidFeat reads as no feat.
TEST_F(ClassRules, recommended_feats_skip_non_candidates_and_respect_count) {
    auto soldier = classes->get(ClassType::Soldier);
    ASSERT_TRUE(soldier);
    FakeFeats feats;
    feats.selectable = {static_cast<FeatType>(1), static_cast<FeatType>(2)};
    CreatureAttributes attributes;

    EXPECT_THAT(pickRecommendedFeats(feats, attributes, *soldier, 1), ElementsAre(static_cast<FeatType>(2)));
    EXPECT_THAT(pickRecommendedFeats(feats, attributes, *soldier, 5),
                ElementsAre(static_cast<FeatType>(2), static_cast<FeatType>(1)));

    // Feat 0 needs feat 2: it becomes a candidate once 2 is picked first.
    feats.requires[static_cast<FeatType>(1)] = static_cast<FeatType>(2);
    EXPECT_THAT(pickRecommendedFeats(feats, attributes, *soldier, 2),
                ElementsAre(static_cast<FeatType>(2), static_cast<FeatType>(1)));

    attributes.addFeat(static_cast<FeatType>(2));
    EXPECT_THAT(pickRecommendedFeats(feats, attributes, *soldier, 2), ElementsAre(static_cast<FeatType>(1)));
}

TEST(SkillRules, recommended_allocation_fills_each_skill_to_its_cap_in_order) {
    std::map<SkillType, int> ranks {{SkillType::Stealth, 1}};
    auto cost = [](SkillType skill) { return skill == SkillType::Awareness ? 2 : 1; };
    auto cap = [](SkillType skill) { return skill == SkillType::Demolitions ? 4 : 2; };

    int left = allocateRecommendedSkills(
        {SkillType::Demolitions, SkillType::Awareness, SkillType::Stealth}, ranks, 7, cost, cap);

    EXPECT_EQ(4, ranks[SkillType::Demolitions]);
    EXPECT_EQ(1, ranks[SkillType::Awareness]); // 3 points left: one rank at cost 2
    EXPECT_EQ(2, ranks[SkillType::Stealth]);   // the last point
    EXPECT_EQ(0, left);
}

// T4: retired SkillRules.skill_value_applies_use_rules: computeSkillValue and the armour-check/droid/NPC use flags it read are gone on purpose; upstream's Skill keeps only untrained and the key ability, read by Creature::getUnopposedSkillRank (RulesTest.skill_effects_follow_the_same_source_rule).

// Upstream reads poison.2da into CombatTables::poison (our loadPoisonProfile is gone).
TEST(PoisonRules, profile_reads_poison_row) {
    TestEngine engine;
    engine.init();
    auto poison = makeTable(
        {"label", "name", "dc_save", "duration", "period", "dam_hp", "dam_fp", "dam_str", "dam_dex", "dam_con", "dam_int", "dam_wis", "dam_chr"},
        {{"mild", "100", "15", "36", "12", "0", "0", "1", "1", "0", "0", "0", "1"},
         {"dmg", "", "25", "30", "3", "4", "2", "0", "0", "0", "0", "0", "0"}});
    ON_CALL(engine.resourceModule().twoDas(), get(std::string("poison"))).WillByDefault(Return(poison));
    engine.initCombatTables();
    const auto &tables = engine.gameModule().combatTables();
    auto mild = tables.poison(0);
    EXPECT_EQ(100, mild.nameStrRef);
    EXPECT_EQ(15, mild.difficultyClass);
    EXPECT_EQ(36, mild.duration);
    EXPECT_EQ(12, mild.period);
    EXPECT_EQ(1, mild.abilityDamage[static_cast<int>(Ability::Strength)]);
    EXPECT_EQ(0, mild.abilityDamage[static_cast<int>(Ability::Constitution)]);
    EXPECT_EQ(1, mild.abilityDamage[static_cast<int>(Ability::Charisma)]);
    auto damage = tables.poison(1);
    EXPECT_EQ(4, damage.hitPointDamage);
    EXPECT_EQ(2, damage.forcePointDamage);
    // Outside the table: a blank poison.
    auto outside = tables.poison(2);
    EXPECT_EQ(0, outside.difficultyClass);
    EXPECT_EQ(0, outside.hitPointDamage);
}

namespace {

std::shared_ptr<TwoDA> makeRestrictedBaseItems() {
    // row 0: armour needing feats 5 and 6, denied to subrace 1 (Wookiee);
    // row 1: melee weapon for non-droids; row 2: droid-only item.
    return makeTable(
        {"equipableslots", "itemclass", "stacking", "reqfeat0", "reqfeat1", "reqfeat2", "droidorhuman", "denysubrace", "armorcheckpen"},
        {{"0x00002", "a_armor", "1", "5", "6", "", "1", "0x00000002", "3"},
         {"0x00030", "w_sword", "99", "", "", "", "1", "0x00000000", ""},
         {"0x00001", "d_scope", "", "", "", "", "2", "0x00000000", ""}});
}

std::shared_ptr<Item> makeItem(Game &game, int baseItem) {
    auto gff = Gff::Builder()
                   .field(Gff::Field::newCExoString("Tag", "item" + std::to_string(baseItem)))
                   .field(Gff::Field::newInt("BaseItem", baseItem))
                   .field(Gff::Field::newWord("StackSize", 1))
                   .build();
    auto item = game.newItem();
    item->deserialize(*gff, SerializedIdentityContext::templateResource());
    return item;
}

class RulesEngine : public TestEngine {
public:
    RulesEngine() { init(); }
};

class ItemRules : public Test {
protected:
    RulesEngine engine;
    StubConsole console;
    Game game {GameID::KotOR, "", engine.options(), engine.services(), console};
    void SetUp() override {
        EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeRestrictedBaseItems()));
    }
};

} // namespace

TEST_F(ItemRules, baseitems_stacking_is_the_stack_limit_when_maxstack_is_absent) {
    EXPECT_EQ(1, makeItem(game, 0)->maxStackSize());
    EXPECT_EQ(99, makeItem(game, 1)->maxStackSize());
    EXPECT_EQ(std::numeric_limits<uint16_t>::max(), makeItem(game, 2)->maxStackSize());
}

// Upstream's evaluateEquipmentAdmission replaced our getItemUseRestriction: a missing required
// feat is a Proficiency refusal, and the droid/human and subrace limits are Race refusals.
TEST_F(ItemRules, use_limits_follow_required_feats_body_type_and_subrace) {
    auto armor = makeItem(game, 0);
    auto sword = makeItem(game, 1);
    auto scope = makeItem(game, 2);
    EXPECT_THAT(armor->requiredFeats(), ElementsAre(static_cast<FeatType>(5), static_cast<FeatType>(6)));
    EXPECT_EQ(3, armor->armorCheckPenalty());

    auto human = game.newCreature();
    human->setRacialType(RacialType::Human);
    EXPECT_EQ(EquipmentCandidateReason::Proficiency, evaluateEquipmentAdmission(*human, *armor));
    human->attributes().addFeat(static_cast<FeatType>(5));
    EXPECT_EQ(EquipmentCandidateReason::Proficiency, evaluateEquipmentAdmission(*human, *armor));
    human->attributes().addFeat(static_cast<FeatType>(6));
    EXPECT_EQ(EquipmentCandidateReason::None, evaluateEquipmentAdmission(*human, *armor));
    EXPECT_EQ(EquipmentCandidateReason::None, evaluateEquipmentAdmission(*human, *sword));
    EXPECT_EQ(EquipmentCandidateReason::Race, evaluateEquipmentAdmission(*human, *scope));

    // A creature's subrace is set only by deserialization here: the Wookiee refusal is the
    // subrace mask the item reads (bit 1), which meetsRaceLimits tests.
    EXPECT_EQ(1u << static_cast<int>(Subrace::Wookie), armor->deniedSubraces());

    auto droid = game.newCreature();
    droid->setRacialType(RacialType::Droid);
    EXPECT_EQ(EquipmentCandidateReason::Race, evaluateEquipmentAdmission(*droid, *sword));
    EXPECT_EQ(EquipmentCandidateReason::None, evaluateEquipmentAdmission(*droid, *scope));

    // The equipment screen will not equip it.
    auto decision = evaluateEquipmentCandidate(*droid, InventorySlots::rightWeapon, sword.get());
    EXPECT_FALSE(decision.valid);
    EXPECT_EQ(EquipmentCandidateReason::Race, decision.reason);
}

// Upstream's PoisonEffect reads its poison.2da row from the combat tables (our PoisonProfile is
// gone): the first dose lands at once, then one a period until the duration runs out.
TEST_F(ItemRules, poison_doses_each_period_until_its_duration) {
    auto poison = makeTable(
        {"label", "name", "dc_save", "duration", "period", "dam_hp", "dam_fp", "dam_str", "dam_dex", "dam_con", "dam_int", "dam_wis", "dam_chr"},
        {{"strong", "", "1000", "9", "3", "4", "0", "0", "0", "0", "0", "0", "0"}});
    EXPECT_CALL(engine.resourceModule().twoDas(), get("poison")).Times(AnyNumber()).WillRepeatedly(Return(poison));
    engine.initCombatTables();
    // Upstream's creature updates read the module's area; effects run on the world clock.
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto victim = game.newCreature();
    victim->setPC(false);
    auto advance = [&](float seconds) {
        TestGameModule::advanceWorldTime(game, seconds);
        TestGameModule::dispatchSnapshotEvents(*game.module());
        victim->update(seconds);
    };
    victim->setMaxHitPoints(100);
    victim->setCurrentHitPoints(100);

    victim->applyEffect(std::make_shared<PoisonEffect>(static_cast<Poison>(0)), DurationType::Permanent);
    EXPECT_TRUE(victim->hasEffect(EffectType::Poison));
    // The first dose lands on the next update.
    advance(0.1f);
    EXPECT_EQ(96, victim->currentHitPoints());
    // More doses follow until it wears off; then nothing more.
    for (int i = 0; i < 30 && victim->hasEffect(EffectType::Poison); ++i) {
        advance(1.0f);
    }
    EXPECT_FALSE(victim->hasEffect(EffectType::Poison));
    const int last = victim->currentHitPoints();
    EXPECT_LT(last, 96);
    EXPECT_EQ(0, last % 4);
    advance(3.0f);
    EXPECT_EQ(last, victim->currentHitPoints());
}

TEST(FeatRules, attack_feats_follow_usetype_and_show_highest_owned_tier) {
    std::map<FeatType, std::shared_ptr<Feat>> table;
    auto add = [&table](int id, int useType, int successor) {
        auto feat = std::make_shared<Feat>();
        feat->useType = useType;
        feat->successor = static_cast<FeatType>(successor);
        table[static_cast<FeatType>(id)] = feat;
    };
    add(28, 0, 17); // power attack -> improved
    add(17, 0, 83); // improved -> master
    add(83, 0, 0);  // master: blank successor reads as 0
    add(8, 0, 19);  // critical strike -> improved (not owned)
    add(29, 1, 18); // power blast
    add(5, -1, 0);  // not an attack feat
    auto lookup = [&table](FeatType type) {
        auto it = table.find(type);
        return it != table.end() ? it->second : nullptr;
    };
    std::set<FeatType> owned {static_cast<FeatType>(28), static_cast<FeatType>(17), static_cast<FeatType>(8),
                              static_cast<FeatType>(29), static_cast<FeatType>(5)};

    EXPECT_THAT(selectAttackFeats(owned, false, lookup),
                ElementsAre(static_cast<FeatType>(8), static_cast<FeatType>(17)));
    EXPECT_THAT(selectAttackFeats(owned, true, lookup), ElementsAre(static_cast<FeatType>(29)));

    owned.insert(static_cast<FeatType>(83));
    owned.insert(static_cast<FeatType>(0));
    EXPECT_THAT(selectAttackFeats(owned, false, lookup),
                ElementsAre(static_cast<FeatType>(8), static_cast<FeatType>(83)));
}

namespace {

class FakeSpells : public ISpells {
public:
    std::map<SpellType, std::shared_ptr<Spell>> spells;
    // power -> prerequisite
    std::map<SpellType, SpellType> requires;

    std::shared_ptr<Spell> get(SpellType type) const override {
        auto it = spells.find(type);
        return it != spells.end() ? it->second : nullptr;
    }
    bool isLevelUpCandidate(SpellType, const CreatureAttributes &, const CreatureClass &, const std::set<SpellType> &) const override { return false; }
    std::vector<SpellType> getLevelUpCandidates(const CreatureAttributes &, const CreatureClass &, const std::set<SpellType> &chosen) const override {
        std::vector<SpellType> result;
        for (const auto &[type, spell] : spells) {
            auto need = requires.find(type);
            if (chosen.count(type) == 0 && (need == requires.end() || chosen.count(need->second) > 0)) {
                result.push_back(type);
            }
        }
        return result;
    }
    std::vector<SpellDisplayEntry> getLevelUpDisplayEntries(const CreatureAttributes &, const CreatureClass &, const std::set<SpellType> &) const override { return {}; }
    std::vector<PowerChartRow> getPowerChart(const CreatureClass &) const override { return {}; }
    std::vector<PowerChartRow> getKnownPowerChart(const std::function<bool(const Spell &)> &, bool) const override { return {}; }
    const RangeRow &range(int) const override {
        static const RangeRow kNone;
        return kNone;
    }
    std::optional<std::reference_wrapper<const RangeRow>> findRange(int) const override { return std::nullopt; }
    std::vector<SpellType> addGrantedPowers(CreatureAttributes &) const override { return {}; }
    std::vector<SpellType> getAutoLevelUpPowers(const CreatureAttributes &, const CreatureClass &, Alignment, int, bool, const std::set<SpellType> &, const std::function<bool(SpellType)> &) const override { return {}; }
};

} // namespace

TEST_F(ClassRules, recommended_powers_follow_the_alignment_order) {
    auto consular = classes->get(ClassType::JediConsular);
    ASSERT_TRUE(consular);
    FakeSpells spells;
    auto add = [&spells](int id, int dark, int light) {
        auto spell = std::make_shared<Spell>();
        if (dark > 0) {
            spell->darkRecommendation = dark;
        }
        if (light > 0) {
            spell->lightRecommendation = light;
        }
        spells.spells[static_cast<SpellType>(id)] = spell;
    };
    add(10, 0, 1);  // light side's first choice
    add(9, 1, 0);   // dark side's first choice
    add(23, 2, 2);  // second for both
    add(12, 3, 0);  // dark only, needs 23
    spells.requires[static_cast<SpellType>(12)] = static_cast<SpellType>(23);
    CreatureAttributes attributes;

    EXPECT_THAT(pickRecommendedPowers(spells, attributes, *consular, 2, false),
                ElementsAre(static_cast<SpellType>(10), static_cast<SpellType>(23)));
    EXPECT_THAT(pickRecommendedPowers(spells, attributes, *consular, 3, true),
                ElementsAre(static_cast<SpellType>(9), static_cast<SpellType>(23), static_cast<SpellType>(12)));
    // Unranked powers are never picked, even when points remain.
    EXPECT_THAT(pickRecommendedPowers(spells, attributes, *consular, 5, false),
                ElementsAre(static_cast<SpellType>(10), static_cast<SpellType>(23)));
}

// Upstream's range lookup is internal to Spells::init: the letters are checked through the
// range each spell reads. Upstream rule: a personal (P) range reads the touch row.
TEST(SpellRules, spell_range_letters_resolve_through_ranges) {
    NiceMock<MockTextures> textures;
    NiceMock<MockAudioClips> audioClips;
    NiceMock<MockModels> models;
    NiceMock<MockStrings> strings;
    NiceMock<MockTwoDAs> twoDas;
    std::vector<std::vector<std::string>> rangeRows(20, {"", "0", ""});
    rangeRows[1] = {"SpellRngTouch", "2.25", "1"};
    rangeRows[2] = {"SpellRngShort", "10", ""};
    rangeRows[3] = {"SpellRngMed", "15", ""};
    rangeRows[4] = {"SpellRngLong", "30", ""};
    rangeRows[19] = {"SpellRngThrow", "12", ""};
    ON_CALL(twoDas, get("ranges")).WillByDefault(Return(makeTable({"label", "primaryrange", "secondaryrange"}, rangeRows)));
    ON_CALL(twoDas, get("spells")).WillByDefault(Return(makeTable(
        {"label", "range", "dark_recom", "light_recom"},
        {{"cure", "T", "", "4"}, {"push", "M", "7", ""}, {"self", "P", "", ""}, {"short", "S", "", ""},
         {"long", "L", "", ""}, {"throw", "W", "", ""}, {"none", "", "", ""}})));
    Spells spells(textures, audioClips, models, strings, twoDas);
    spells.init(GameID::KotOR);
    auto range = [&spells](int row) { return spells.get(static_cast<SpellType>(row))->range; };
    EXPECT_FLOAT_EQ(2.25f, range(0));
    EXPECT_FLOAT_EQ(1.0f, spells.get(static_cast<SpellType>(0))->minimumRange.value_or(-1.0f));
    EXPECT_FLOAT_EQ(15.0f, range(1));
    EXPECT_FLOAT_EQ(2.25f, range(2));
    EXPECT_FLOAT_EQ(10.0f, range(3));
    EXPECT_FLOAT_EQ(30.0f, range(4));
    EXPECT_FLOAT_EQ(12.0f, range(5));
    EXPECT_FLOAT_EQ(0.0f, range(6));
    EXPECT_EQ(4, spells.get(static_cast<SpellType>(0))->lightRecommendation);
    EXPECT_EQ(7, spells.get(static_cast<SpellType>(1))->darkRecommendation);
}

// sync-1108: retired RaceRules.playable_racial_type_follows_racialtypes_playerrace: upstream answers from the
// race table the game services load at init (IRaces, Creature::hasPlayerRace), not from a 2DA read per call.

// Upstream's SetEffectIcon links an icon marker to the effect instead of storing the icon on it.
TEST(EffectIconRules, set_effect_icon_links_the_icon_to_the_effect) {
    StubConsole console;
    auto &engine = testEngine();
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    Routines routines(GameID::KotOR, &game, &engine.services());
    routines.init();
    auto effect = std::make_shared<AbilityDecreaseEffect>(Ability::Dexterity, 3);
    script::Routine &routine = routines.get(routines.getIndexByName("SetEffectIcon"));
    script::ExecutionContext execution;
    execution.routines = &routines;
    auto result = routine.invoke({script::Variable::ofEffect(effect), script::Variable::ofInt(41)}, execution);
    auto link = std::dynamic_pointer_cast<LinkEffectsEffect>(result.engineType);
    ASSERT_TRUE(link);
    // The link holds its own copy of the effect.
    ASSERT_TRUE(link->parentEffect());
    EXPECT_EQ(EffectType::AbilityDecrease, link->parentEffect()->type());
    auto icon = std::dynamic_pointer_cast<EffectIconMarkerEffect>(link->childEffect());
    ASSERT_TRUE(icon);
    EXPECT_EQ(41, icon->saveFacingInstance().integerParameter(0));
}
