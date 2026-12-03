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

// Content toggles (eval/spec/content_toggles.md): every toggle off is
// upstream's behaviour, on is ours; k2_content_in_k1 brings K2's feats,
// forms and the Grey save into K1's rules.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/resource.h"

#include "reone/game/attack.h"
#include "reone/game/cameo.h"
#include "reone/game/combattables.h"
#include "reone/game/contenttoggles.h"
#include "reone/game/d20/forms.h"
#include "reone/game/d20/prestige.h"
#include "reone/game/d20/spell.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/game/effect/immunity.h"
#include "reone/game/forcerules.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/physicalcombatrules.h"
#include "reone/game/saveprovenance.h"
#include "reone/game/usersettings.h"
#include "reone/net/protocol.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/resource/k2merge.h"
#include "reone/resource/provider/textures.h"

using namespace reone;
using namespace reone::game;

namespace {

class TableSet : public resource::ITwoDAs {
public:
    void clear() override {}
    std::shared_ptr<resource::TwoDA> get(const std::string &key) override {
        auto it = tables.find(key);
        return it != tables.end() ? it->second : nullptr;
    }
    std::map<std::string, std::shared_ptr<resource::TwoDA>> tables;
};

// A K1 game with the K2 merge mounted: the merged feat table holds our Grey
// row (row 2). Restores the shared test engine's services on the way out.
struct K1WithMerge {
    TestEngine &engine {testEngine()};
    StubConsole console;
    TableSet k1;
    TableSet k2;
    std::unique_ptr<resource::K2MergedTwoDAs> merged;
    resource::K2MergedTwoDAs *previousMerge {nullptr};
    std::unique_ptr<Game> game;

    explicit K1WithMerge(bool mount = true, resource::GameID id = resource::GameID::KotOR) {
        k1.tables["feat"] = resource::TwoDA::Builder().columns({"label", "name", "icon"}).row({"A", "1", "i_a"}).build();
        k2.tables["feat"] = resource::TwoDA::Builder()
                                .columns({"label", "name", "icon"})
                                .row({"A", "1", "i_a"})
                                .row({"B", "2", "i_b"})
                                .build();
        merged = std::make_unique<resource::K2MergedTwoDAs>(k1, k2);
        previousMerge = engine.services().resource.k2Merge;
        engine.services().resource.k2Merge = mount ? merged.get() : nullptr;
        game = std::make_unique<Game>(id, "", engine.options(), engine.services(), console);
    }
    ~K1WithMerge() {
        game.reset();
        engine.services().resource.k2Merge = previousMerge;
    }

    void set(const char *key, bool on) {
        game->userSettings().setBool(findContentToggle(key)->settingKey, on);
        game->refreshContentToggles();
    }
    int greyRow() { return merged->ownRowIndex("feat", prestige::kGreyFeatLabel); }
};

constexpr int kTestSaber = 8;
constexpr int kTestPistol = 12;

// A lightsaber (row 8) and a blaster pistol (row 12).
std::shared_ptr<resource::TwoDA> weaponsTable() {
    resource::TwoDA::Builder builder;
    builder.columns({"maxattackrange", "damageflags", "dietoroll", "equipableslots", "itemclass", "numdice",
                     "weapontype", "weaponwield"});
    for (int i = 0; i <= kTestPistol; ++i) {
        if (i == kTestSaber) {
            builder.row({"1.5", "2", "8", "48", "w_lghtsbr", "1", "1", "2"});
        } else if (i == kTestPistol) {
            builder.row({"23", "2", "6", "48", "w_blstrpstl", "1", "4", "4"});
        } else {
            builder.row({"", "", "", "", "", "", "", ""});
        }
    }
    return builder.build();
}

std::shared_ptr<Item> wield(Game &game, Creature &creature, int baseItem) {
    ON_CALL(testEngine().resourceModule().twoDas(), get("baseitems")).WillByDefault(testing::Return(weaponsTable()));
    auto gff = resource::Gff::Builder()
                   .field(resource::Gff::Field::newInt("BaseItem", baseItem))
                   .field(resource::Gff::Field::newWord("StackSize", 1))
                   .build();
    auto item = game.newItem();
    item->deserialize(*gff, SerializedIdentityContext::templateResource());
    TestGameModule::equipForTest(creature, InventorySlots::rightWeapon, item);
    return item;
}

} // namespace

// --- The struct ----------------------------------------------------------------

TEST(ContentToggles, every_toggle_is_on_by_default_and_upstream_is_all_off) {
    ContentToggles defaults;
    for (const auto &info : contentToggleInfos()) {
        EXPECT_TRUE(defaults.*info.field) << info.key;
        EXPECT_FALSE(ContentToggles::upstream().*info.field) << info.key;
    }
    EXPECT_EQ(5u, contentToggleInfos().size());
    UserSettings empty;
    EXPECT_EQ(defaults, ContentToggles::fromSettings(empty));
}

TEST(ContentToggles, settings_keys_and_the_wire_bits_round_trip) {
    UserSettings settings;
    settings.setBool("content.k2_content_in_k1", false);
    settings.setBool("content.k2_feat_icons_blue", false);
    auto toggles = ContentToggles::fromSettings(settings);
    EXPECT_FALSE(toggles.k2ContentInK1);
    EXPECT_TRUE(toggles.k2UiArtInK1);
    EXPECT_TRUE(toggles.k1HudParity);
    EXPECT_FALSE(toggles.k2FeatIconsBlue);
    EXPECT_TRUE(toggles.cameos);
    EXPECT_EQ(toggles, ContentToggles::fromBits(toggles.toBits()));
    EXPECT_EQ(0x1f, ContentToggles().toBits());
    EXPECT_EQ(0, ContentToggles::upstream().toBits());
    // The Gameplay page's Cameos box and the Content page share one setting.
    EXPECT_STREQ(kCameosSettingName, findContentToggle("cameos")->settingKey);
    EXPECT_EQ(nullptr, findContentToggle("graphics_preset"));
}

TEST(ContentToggles, k2_rules_apply_in_tsl_always_and_in_k1_only_merged_with_the_toggle) {
    ContentToggles on;
    auto off = on;
    off.k2ContentInK1 = false;
    EXPECT_TRUE(k2RulesApply(true, false, off));
    EXPECT_TRUE(k2RulesApply(false, true, on));
    EXPECT_FALSE(k2RulesApply(false, true, off));
    EXPECT_FALSE(k2RulesApply(false, false, on));
    EXPECT_FALSE(k2ContentInK1Applies(true, true, on));
    EXPECT_TRUE(k2ContentInK1Applies(false, true, on));
}

TEST(ContentToggles, the_host_sends_its_toggles_in_module_info_as_an_optional_trailing_byte) {
    net::ModuleInfo info;
    info.generation = 3;
    info.module = "end_m01aa";
    net::ModuleInfo decoded;
    ASSERT_TRUE(net::decode(net::encode(info), decoded));
    EXPECT_FALSE(decoded.contentToggles.has_value()); // absent: the guest keeps its own settings
    ContentToggles host;
    host.cameos = false;
    info.contentToggles = host.toBits();
    ASSERT_TRUE(net::decode(net::encode(info), decoded));
    ASSERT_TRUE(decoded.contentToggles.has_value());
    EXPECT_EQ(host, ContentToggles::fromBits(*decoded.contentToggles));
    // Stray bytes are still refused: a lone byte, the marker alone, one byte more.
    auto bytes = net::encode(info);
    auto markerOnly = std::vector<uint8_t>(bytes.begin(), bytes.end() - 1);
    EXPECT_FALSE(net::decode(markerOnly, decoded));
    auto longer = bytes;
    longer.push_back(0);
    EXPECT_FALSE(net::decode(longer, decoded));
    info.contentToggles.reset();
    auto stray = net::encode(info);
    stray.push_back(0);
    EXPECT_FALSE(net::decode(stray, decoded));
}

// --- The Game queries ------------------------------------------------------------

TEST(ContentToggles, k2_content_in_k1_needs_k1_the_merge_and_the_toggle) {
    {
        K1WithMerge k1;
        EXPECT_TRUE(k1.game->k2ContentInK1());
        EXPECT_TRUE(k1.game->k2Rules());
        k1.set("k2_content_in_k1", false);
        EXPECT_FALSE(k1.game->k2ContentInK1());
        EXPECT_FALSE(k1.game->k2Rules()); // upstream: K1's rules
    }
    {
        K1WithMerge unmerged(false);
        EXPECT_FALSE(unmerged.game->k2ContentInK1());
        EXPECT_FALSE(unmerged.game->k2Rules());
    }
    {
        K1WithMerge tsl(false, resource::GameID::TSL);
        tsl.set("k2_content_in_k1", false);
        EXPECT_FALSE(tsl.game->k2ContentInK1());
        EXPECT_TRUE(tsl.game->k2Rules()); // TSL is unchanged either way
    }
}

TEST(ContentToggles, toggles_change_only_when_read_again_at_a_module_load) {
    K1WithMerge k1;
    k1.game->userSettings().setBool("content.k1_hud_parity", false);
    EXPECT_TRUE(k1.game->contentToggles().k1HudParity); // not read yet
    k1.game->refreshContentToggles();
    EXPECT_FALSE(k1.game->contentToggles().k1HudParity);
}

TEST(ContentToggles, k1_hud_parity_off_leaves_k1_without_the_1_to_7_and_switch_keys) {
    K1WithMerge k1;
    EXPECT_TRUE(k1.game->k1HudParityKeys());
    k1.set("k1_hud_parity", false);
    EXPECT_FALSE(k1.game->k1HudParityKeys());
    K1WithMerge tsl(false, resource::GameID::TSL);
    tsl.set("k1_hud_parity", false);
    EXPECT_TRUE(tsl.game->k1HudParityKeys()); // a K1 toggle: TSL keeps them
}

TEST(ContentToggles, k2_ui_art_off_keeps_a_k1_session_on_k1s_ui) {
    auto &engine = testEngine();
    auto previousHud = engine.options().game.hud;
    auto *previousGuis = engine.services().gui.k2Guis;
    engine.options().game.hud = HudProfile::K2;
    engine.services().gui.k2Guis = &engine.services().gui.guis; // a K2 GUI set is configured
    {
        K1WithMerge on;
        on.game->refreshContentToggles();
        EXPECT_EQ(resource::GameID::TSL, on.game->hudPresentationId());
    }
    {
        K1WithMerge off;
        off.set("k2_ui_art_in_k1", false);
        EXPECT_EQ(resource::GameID::KotOR, off.game->hudPresentationId());
    }
    engine.options().game.hud = previousHud;
    engine.services().gui.k2Guis = previousGuis;
}

TEST(ContentToggles, k2_feat_icons_blue_off_never_recolours) {
    graphics::GraphicsOptions options;
    resource::MockResources resources;
    resource::Textures textures(options, resources);
    textures.setK1IconPalette(true); // the K2 merge under a K1 HUD
    EXPECT_TRUE(textures.recoloursIcons());
    textures.setK1IconPaletteAllowed(false);
    EXPECT_FALSE(textures.recoloursIcons());
    textures.setK1IconPaletteAllowed(true);
    textures.setK1IconPalette(false); // no merge: never, toggle or not
    EXPECT_FALSE(textures.recoloursIcons());
}

TEST(ContentToggles, cameos_off_wants_no_cameo) {
    CameoInput input;
    input.module = "sta_m45aa";
    input.globalBoolean = [](const std::string &) { return false; };
    input.globalNumber = [](const std::string &) { return 0; };
    EXPECT_FALSE(cameosWanted(input).empty());
    input.enabled = ContentToggles::upstream().cameos;
    EXPECT_TRUE(cameosWanted(input).empty());
}

// --- K2 content in K1: the combat effects --------------------------------------------

TEST(ContentToggles, k2_feat_mobility_speeds_a_k1_creature_only_with_the_toggle) {
    K1WithMerge k1;
    auto creature = k1.game->newCreature();
    creature->attributes().addFeat(FeatType::Mobility);
    const float base = creature->movementRate(false);
    EXPECT_FLOAT_EQ(base + 0.1f, creature->movementRate(true));
    k1.set("k2_content_in_k1", false);
    EXPECT_FLOAT_EQ(base, creature->movementRate(true)); // upstream K1: no Mobility
}

TEST(ContentToggles, force_potency_raises_a_k1_power_cost_only_with_the_toggle) {
    K1WithMerge k1;
    auto creature = k1.game->newCreature();
    Spell power;
    power.forcePointCost = 10;
    creature->setActiveForm(forms::kPotency);
    EXPECT_EQ(12, adjustedForcePointCost(creature->spellForcePointCostTerms(power, false)));
    k1.set("k2_content_in_k1", false);
    EXPECT_EQ(10, adjustedForcePointCost(creature->spellForcePointCostTerms(power, false)));
}

TEST(ContentToggles, the_grey_feat_adds_one_to_every_save_while_neutral_only_with_the_toggle) {
    K1WithMerge k1;
    const int grey = k1.greyRow();
    ASSERT_GE(grey, 0);
    auto creature = k1.game->newCreature();
    creature->setGoodEvil(50);
    const int before = creature->getSavingThrow(SavingThrow::Will);
    creature->attributes().addFeat(static_cast<FeatType>(grey));
    EXPECT_TRUE(creature->hasGreyFeat());
    EXPECT_EQ(before + 1, creature->getSavingThrow(SavingThrow::Will));
    EXPECT_EQ(1, creature->k2ContentSaveBonus(std::nullopt));
    creature->setGoodEvil(80); // out of the neutral band
    EXPECT_EQ(0, creature->k2ContentSaveBonus(std::nullopt));
    creature->setGoodEvil(50);
    k1.set("k2_content_in_k1", false);
    EXPECT_EQ(0, creature->k2ContentSaveBonus(std::nullopt));
    EXPECT_EQ(before, creature->getSavingThrow(SavingThrow::Will));
}

TEST(ContentToggles, form_rules_take_k2s_numbers_only_where_k2_rules_apply) {
    // The upstream rule functions the K1 call sites now give k2Rules().
    for (bool k2 : {false, true}) {
        EXPECT_EQ(k2 ? 2 : 0, getLightsaberFormAttackBonus(k2, true, CombatForm::SaberVShien, false));
        EXPECT_EQ(k2 ? 3 : 0, getLightsaberFormDamageBonus(k2, true, CombatForm::SaberIIMakashi));
        EXPECT_EQ(k2 ? 4 : 0, getCriticalConfirmationBonus(k2, true, CombatForm::SaberVIIJuyo));
        EXPECT_EQ(k2, grantsJuyoExtraOnHandAttack(k2, true, CombatForm::SaberVIIJuyo));
        EXPECT_EQ(k2 ? 3 : 0, getTargetingAttackBonus(k2, true, 3));
    }
}

TEST(ContentToggles, k2_resistance_feats_in_k1_keep_k1s_flat_terms) {
    // No K2 feats: exactly K1's flat 2 + 2.
    auto k1 = getResistanceFeatReduction(false, 40, 0, true, true, false, false);
    auto mixed = getK1ResistanceWithK2Feats(40, 0, true, true, false, false);
    EXPECT_EQ(k1.total(), mixed.total());
    // Inner Strength III: 15% of 40 = 6, then K1's Improved Toughness 2.
    auto inner = getK1ResistanceWithK2Feats(40, 3, true, false, false, false);
    EXPECT_EQ(6, inner.percentage);
    EXPECT_EQ(2, inner.improvedToughness);
    // Wookiee Toughness III: 8 plus 10% of what is left above it.
    auto wookiee = getK1ResistanceWithK2Feats(40, 0, false, true, false, true);
    EXPECT_EQ(8 + (40 - 8) * 10 / 100, wookiee.endurance);
}

// --- K2 content in K1: the TSL-only rules (features audit item 4) ----------------------

TEST(ContentToggles, k1_regeneration_counts_the_k2_regeneration_feats_and_forms_only_with_the_toggle) {
    K1WithMerge k1;
    auto creature = k1.game->newCreature();
    RegenerationRates rates;
    rates.healthRegen = {0.0f, 2.0f}; // in combat, out of combat
    rates.forceRegen = {0.0f, 1.0f};
    creature->attributes().addFeat(FeatType::RegenerateVitalityPoints);
    creature->attributes().addFeat(FeatType::RegenerateForcePoints);
    creature->setActiveForm(forms::kAffinity);
    // Vitality +0.5 of the out-of-combat rate; Affinity regenerates in combat at
    // 0.6 of it, the feat adds 0.25.
    EXPECT_FLOAT_EQ(1.0f, creature->k1HitPointRegenPercent(rates, true));
    EXPECT_FLOAT_EQ(3.0f, creature->k1HitPointRegenPercent(rates, false));
    EXPECT_FLOAT_EQ(0.85f, creature->k1ForcePointRegenPercent(rates, true));
    EXPECT_FLOAT_EQ(1.25f, creature->k1ForcePointRegenPercent(rates, false));
    creature->setActiveForm(forms::kChannel); // +0.5, in combat and out
    EXPECT_FLOAT_EQ(0.75f, creature->k1ForcePointRegenPercent(rates, true));
    EXPECT_FLOAT_EQ(1.75f, creature->k1ForcePointRegenPercent(rates, false));
    k1.set("k2_content_in_k1", false); // upstream: the table's rows alone
    EXPECT_FLOAT_EQ(0.0f, creature->k1HitPointRegenPercent(rates, true));
    EXPECT_FLOAT_EQ(2.0f, creature->k1HitPointRegenPercent(rates, false));
    EXPECT_FLOAT_EQ(0.0f, creature->k1ForcePointRegenPercent(rates, true));
    EXPECT_FLOAT_EQ(1.0f, creature->k1ForcePointRegenPercent(rates, false));
}

TEST(ContentToggles, close_combat_feats_change_k1s_situational_attack_bonuses_only_with_the_toggle) {
    K1WithMerge k1;
    auto shooter = k1.game->newCreature();
    auto target = k1.game->newCreature();
    shooter->setPosition(glm::vec3(0.0f));
    target->setPosition(glm::vec3(1.0f, 0.0f, 0.0f));
    auto pistol = wield(*k1.game, *shooter, kTestPistol);
    ASSERT_TRUE(pistol->isRanged());
    shooter->attributes().addFeat(FeatType::CloseCombat);
    shooter->attributes().addFeat(FeatType::ImprovedCloseCombat);
    // K1's point-blank bonus and TSL's +1 for each feat.
    EXPECT_EQ(12, shooter->getAttackBonusBreakdown(*target, pistol, false).closeProximityRangedBonus);
    // A melee attack on the shooter: K1's 10, less TSL's 2 for each of its feats.
    auto brawler = k1.game->newCreature();
    EXPECT_EQ(6, brawler->getAttackBonusBreakdown(*shooter, nullptr, false).meleeOnRangedBonus);
    k1.set("k2_content_in_k1", false);
    EXPECT_EQ(10, shooter->getAttackBonusBreakdown(*target, pistol, false).closeProximityRangedBonus);
    EXPECT_EQ(10, brawler->getAttackBonusBreakdown(*shooter, nullptr, false).meleeOnRangedBonus);
}

TEST(ContentToggles, k2_deflection_terms_count_in_a_k1_deflection_roll_only_with_the_toggle) {
    K1WithMerge k1;
    auto shooter = k1.game->newCreature();
    auto jedi = k1.game->newCreature();
    jedi->setFacing(0.0f);
    shooter->setFacing(3.14159265f); // face to face
    wield(*k1.game, *jedi, kTestSaber);
    jedi->attributes().addFeat(FeatType::JediDefense);
    jedi->attributes().addSpell(SpellType::ForceRedirection);
    jedi->setActiveForm(forms::kSoresu);
    shooter->attributes().addFeat(FeatType::PreciseShot);
    DeflectionBreakdown record;
    jedi->resolveRangedDefense(*shooter, 0, 100, record);
    EXPECT_EQ(3, record.redirectionBonus);
    EXPECT_EQ(4, record.formBonus);
    EXPECT_EQ(-2, record.shooterFeatPenalty);
    k1.set("k2_content_in_k1", false); // upstream K1: Jedi Defense alone
    DeflectionBreakdown upstream;
    jedi->resolveRangedDefense(*shooter, 0, 100, upstream);
    EXPECT_EQ(0, upstream.redirectionBonus);
    EXPECT_EQ(0, upstream.formBonus);
    EXPECT_EQ(0, upstream.shooterFeatPenalty);
}

TEST(ContentToggles, survival_raises_a_wounded_k1_creatures_saves_only_with_the_toggle) {
    K1WithMerge k1;
    auto creature = k1.game->newCreature();
    creature->setPC(false); // a PC's maximum is its level history
    creature->setMaxHitPoints(100);
    creature->setCurrentHitPoints(5); // below a tenth: +5
    const int before = creature->getSavingThrow(SavingThrow::Fortitude);
    creature->attributes().addFeat(FeatType::Survival);
    EXPECT_EQ(before + 5, creature->getSavingThrow(SavingThrow::Fortitude));
    k1.set("k2_content_in_k1", false);
    EXPECT_EQ(before, creature->getSavingThrow(SavingThrow::Fortitude));
}

// sync-1108: retired ContentToggles.total_defense_raises_k1_defense_only_with_the_toggle: upstream removed Total Defense (#383).

TEST(ContentToggles, mandalorian_courage_and_k2s_mind_trick_state_apply_in_k1_only_with_the_toggle) {
    K1WithMerge k1;
    auto creature = k1.game->newCreature();
    creature->attributes().addFeat(FeatType::MandalorianCourage);
    EXPECT_TRUE(hasStateSpecificImmunity(*creature, CreatureState::Fear, std::nullopt));
    EXPECT_TRUE(hasStateSpecificImmunity(*creature, CreatureState::Horrified, std::nullopt));
    auto tricked = k1.game->newCreature();
    tricked->applyEffect(k1.game->newEffect<CreatureStateEffect>(CreatureState::MindTrick), DurationType::Temporary, 5.0f);
    EXPECT_TRUE(tricked->hasEffect(EffectType::MindTrick));
    k1.set("k2_content_in_k1", false); // upstream K1: no such feat or state
    EXPECT_FALSE(hasStateSpecificImmunity(*creature, CreatureState::Fear, std::nullopt));
    EXPECT_FALSE(hasStateSpecificImmunity(*creature, CreatureState::Horrified, std::nullopt));
    auto untouched = k1.game->newCreature();
    untouched->applyEffect(k1.game->newEffect<CreatureStateEffect>(CreatureState::MindTrick), DurationType::Temporary, 5.0f);
    EXPECT_FALSE(untouched->hasEffect(EffectType::MindTrick));
}

// The Mind Trick and Droid Scramble states read K2's gameeffects.2da rows
// (26, 25) for an immunity where K2's rules apply; upstream K1 has no such row.
TEST(ContentToggles, mind_trick_and_droid_scramble_read_their_immunity_rows_in_k1_only_with_the_toggle) {
    K1WithMerge k1;
    auto &twoDas = k1.engine.resourceModule().twoDas();
    // Column 1 is immunity 0, column 2 immunity 1 (Mind Spells).
    resource::TwoDA::Builder table;
    table.columns({"label", "all", "mind"});
    for (int row = 0; row < 27; ++row) {
        table.row({"", "", row >= 25 ? "1" : ""});
    }
    ON_CALL(twoDas, get(std::string("gameeffects"))).WillByDefault(testing::Return(std::shared_ptr<resource::TwoDA>(table.build())));
    k1.engine.initCombatTables();

    auto immune = k1.game->newCreature();
    immune->applyEffect(k1.game->newEffect<ImmunityEffect>(ImmunityType::MindSpells), DurationType::Permanent);
    auto trick = k1.game->newEffect<CreatureStateEffect>(CreatureState::MindTrick);
    auto scramble = k1.game->newEffect<CreatureStateEffect>(CreatureState::DroidScramble);
    EXPECT_TRUE(immune->isEffectLinkImmune(*trick));
    EXPECT_TRUE(immune->isEffectLinkImmune(*scramble));
    k1.set("k2_content_in_k1", false); // upstream K1: no row for either
    EXPECT_FALSE(immune->isEffectLinkImmune(*trick));
    EXPECT_FALSE(immune->isEffectLinkImmune(*scramble));

    // A K1 table that stops short of the rows reads as no immunity, never out of range.
    k1.set("k2_content_in_k1", true);
    resource::TwoDA::Builder shortTable;
    shortTable.columns({"label", "all", "mind"});
    for (int row = 0; row < 20; ++row) {
        shortTable.row({"", "", ""});
    }
    ON_CALL(twoDas, get(std::string("gameeffects"))).WillByDefault(testing::Return(std::shared_ptr<resource::TwoDA>(shortTable.build())));
    k1.engine.initCombatTables();
    EXPECT_FALSE(immune->isEffectLinkImmune(*trick));

    ON_CALL(twoDas, get(std::string("gameeffects"))).WillByDefault(testing::Return(std::shared_ptr<resource::TwoDA>()));
    k1.engine.initCombatTables();
}

TEST(ContentToggles, the_merges_appended_feat_rows_are_hidden_in_k1_level_up_only_with_the_toggle_off) {
    K1WithMerge k1;
    // The merged feat table: K1's row 0, then the appended K2 row and our Grey row.
    EXPECT_FALSE(k1.game->hidesK2Row("feat", 0));
    EXPECT_FALSE(k1.game->hidesK2Row("feat", 1));
    k1.set("k2_content_in_k1", false);
    EXPECT_FALSE(k1.game->hidesK2Row("feat", 0));
    EXPECT_TRUE(k1.game->hidesK2Row("feat", 1));
    EXPECT_TRUE(k1.game->hidesK2Row("feat", k1.greyRow()));
    K1WithMerge unmerged(false);
    unmerged.set("k2_content_in_k1", false);
    EXPECT_FALSE(unmerged.game->hidesK2Row("feat", 1)); // upstream: no merge, nothing to hide
    K1WithMerge tsl(false, resource::GameID::TSL);
    tsl.set("k2_content_in_k1", false);
    EXPECT_FALSE(tsl.game->hidesK2Row("feat", 1));
}
