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

/**
 * K2's two weapon sets, available in K1 sessions: the swap itself, who may
 * request it and when it runs, and K1 save persistence of the second set.
 * Rules: eval/spec/weapon_sets.md.
 */

#include "../fixtures/engine.h"
#include "reone/game/action/switchweapons.h"
#include "reone/game/action/wait.h"
#include "reone/game/combat.h"
#include "reone/game/coopreplication.h"
#include "reone/game/game.h"
#include "reone/game/modulesnapshot.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/party.h"
#include "reone/game/savedruntime.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/net/protocol.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/model.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/system/smallvector.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

std::vector<reone::game::TestGameModule::QueuedOneShot> reone::game::TestGameModule::queuedOneShots(const Creature &creature) {
    std::vector<QueuedOneShot> result;
    for (const auto &entry : creature._fireForgetQueue) {
        result.push_back(QueuedOneShot {entry.clip, entry.start, !entry.sound.expired()});
    }
    return result;
}

void reone::game::TestGameModule::deserializeSavedEquipment(
    Creature &creature, const Gff &gff, const SerializedIdentityContext &identityContext) {
    creature.deserializeOwnedItemsAndEquipment(gff, identityContext, false);
}

namespace {

constexpr int kPistol = 12;
constexpr int kSaber = 8;

std::shared_ptr<TwoDA> makeBaseItemsTable() {
    TwoDA::Builder builder;
    builder.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll",
                     "equipableslots", "itemclass", "numdice", "weapontype", "weaponwield",
                     "ammunitiontype", "bodyvar"});
    for (int i = 0; i <= 12; ++i) {
        if (i == kSaber) {
            builder.row({"1.5", "2", "2", "2", "8", "48", "w_lghtsbr", "1", "1", "2", "-1", ""});
        } else if (i == kPistol) {
            builder.row({"23", "2", "2", "2", "6", "48", "w_blstrpstl", "1", "4", "4", "-1", ""});
        } else {
            builder.row({"", "", "", "", "", "", "", "", "", "", "", ""});
        }
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<Item> makeItem(Game &game, std::string tag, int baseItem) {
    auto gff = Gff::Builder()
                   .field(Gff::Field::newCExoString("Tag", std::move(tag)))
                   .field(Gff::Field::newInt("BaseItem", baseItem))
                   .field(Gff::Field::newWord("StackSize", 1))
                   .build();
    auto item = game.newItem();
    item->deserialize(*gff, SerializedIdentityContext::templateResource());
    return item;
}

std::string tagAt(const Creature &creature, int slot) {
    auto item = creature.getEquippedItem(slot);
    return item ? item->tag() : "";
}

class WeaponSets : public Test {
protected:
    TestEngine &engine {testEngine()};
    StubConsole console;
    Game game {GameID::KotOR, "", engine.options(), engine.services(), console};

    void SetUp() override {
        EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeBaseItemsTable()));
    }

    std::shared_ptr<Creature> armedCreature() {
        auto creature = game.newCreature();
        // Upstream creatures start as IsPC=1, whose equip level gate a level-0 creature fails.
        creature->setPC(false);
        EXPECT_TRUE(creature->equip(InventorySlots::rightWeapon, makeItem(game, "pistol_a", kPistol)));
        EXPECT_TRUE(creature->equip(InventorySlots::leftWeapon, makeItem(game, "pistol_b", kPistol)));
        EXPECT_TRUE(creature->equip(InventorySlots::rightWeapon2, makeItem(game, "saber", kSaber)));
        return creature;
    }

    /** Upstream queues the swap as a SwitchWeapons action (swapWeaponSets clears the queue first); run it. */
    static bool swapNow(Creature &creature) {
        if (!creature.swapWeaponSets()) {
            return false;
        }
        auto action = creature.getCurrentAction();
        if (!action || action->type() != ActionType::SwitchWeapons) {
            return false;
        }
        action->execute(action, creature, 0.0f);
        return true;
    }

    /** Runs the front action once, as the action queue would. */
    static void runFront(Creature &creature) {
        auto action = creature.getCurrentAction();
        ASSERT_TRUE(action);
        action->execute(action, creature, 0.0f);
    }
};

} // namespace

TEST_F(WeaponSets, k1_session_equips_the_second_set) {
    auto creature = armedCreature();
    EXPECT_EQ("saber", tagAt(*creature, InventorySlots::rightWeapon2));
    EXPECT_TRUE(creature->equip(InventorySlots::leftWeapon2, makeItem(game, "saber_b", kSaber)));
    EXPECT_EQ("saber_b", tagAt(*creature, InventorySlots::leftWeapon2));
}

TEST_F(WeaponSets, swap_exchanges_sets_including_empty_slots) {
    auto creature = armedCreature();
    ASSERT_TRUE(swapNow(*creature));
    EXPECT_EQ("saber", tagAt(*creature, InventorySlots::rightWeapon));
    EXPECT_EQ("", tagAt(*creature, InventorySlots::leftWeapon));
    EXPECT_EQ("pistol_a", tagAt(*creature, InventorySlots::rightWeapon2));
    EXPECT_EQ("pistol_b", tagAt(*creature, InventorySlots::leftWeapon2));
    for (auto &[slot, item] : creature->equipment()) {
        EXPECT_TRUE(item->isEquipped()) << slot;
        EXPECT_EQ(creature->id(), item->owner()) << slot;
    }

    ASSERT_TRUE(swapNow(*creature));
    EXPECT_EQ("pistol_a", tagAt(*creature, InventorySlots::rightWeapon));
    EXPECT_EQ("pistol_b", tagAt(*creature, InventorySlots::leftWeapon));
    EXPECT_EQ("saber", tagAt(*creature, InventorySlots::rightWeapon2));
    EXPECT_EQ("", tagAt(*creature, InventorySlots::leftWeapon2));
    EXPECT_EQ(3u, creature->equipment().size());
}

TEST_F(WeaponSets, swap_with_both_sets_empty_changes_nothing) {
    auto creature = game.newCreature();
    EXPECT_FALSE(creature->swapWeaponSets());
    EXPECT_TRUE(creature->equipment().empty());
}

TEST_F(WeaponSets, script_switch_does_not_clear_queue) {
    auto creature = armedCreature();
    creature->addAction(game.newAction<WaitAction>(5.0f));
    creature->addAction(game.newAction<SwitchWeaponsAction>());
    ASSERT_EQ(2u, creature->actions().size());
    EXPECT_EQ(ActionType::Wait, creature->actions().front()->type());
    // It runs when it reaches the front, not before.
    EXPECT_EQ("pistol_a", tagAt(*creature, InventorySlots::rightWeapon));
    auto swap = creature->actions().back();
    swap->execute(swap, *creature, 0.0f);
    EXPECT_TRUE(swap->isCompleted());
    EXPECT_EQ("saber", tagAt(*creature, InventorySlots::rightWeapon));
}

TEST_F(WeaponSets, player_request_out_of_combat_clears_queue_and_swaps) {
    auto creature = armedCreature();
    // Upstream's request reads the module's area (its player restrict mode).
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    area->add(creature);
    // The player's request is the leader's: out of combat upstream clears the leader's queue first.
    ASSERT_TRUE(game.party().addMember(kNpcPlayer, creature));
    game.party().setPlayer(creature);
    creature->addAction(game.newAction<WaitAction>(5.0f));
    requestWeaponSwitch(game, *creature);
    ASSERT_EQ(1u, creature->actions().size());
    EXPECT_EQ(ActionType::SwitchWeapons, creature->actions().front()->type());
    runFront(*creature);
    EXPECT_EQ("saber", tagAt(*creature, InventorySlots::rightWeapon));
}

TEST_F(WeaponSets, player_request_in_combat_waits_behind_current_action_then_resumes_attack) {
    auto creature = armedCreature();
    auto enemy = game.newCreature();
    // Upstream's combat works on creatures standing in the module's area.
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    area->add(creature);
    area->add(enemy);
    creature->setCombatState(true);
    creature->beginCombatAttack(*enemy, FeatType::Invalid);
    creature->addAction(game.newAction<WaitAction>(5.0f));
    requestWeaponSwitch(game, *creature);
    // Upstream's request: the swap waits on the round dispatcher behind the Wait.
    ASSERT_EQ(2u, creature->actions().size());
    EXPECT_EQ(ActionType::Wait, creature->actions().front()->type());
    EXPECT_EQ(SavedActionType::CombatDispatch, creature->actions().nodes.back()->type());
    SmallVector<Combat::PendingEntry, 4> pending;
    game.combat().pendingScheduled(*creature, pending);
    ASSERT_EQ(1u, pending.size());
    EXPECT_EQ(SavedScheduledAction::kSwitchWeaponsType, pending.front().type);
    EXPECT_EQ("pistol_a", tagAt(*creature, InventorySlots::rightWeapon));

    // The entry's swap, as the dispatcher runs it (Combat: addSwitchWeaponsAction(true)).
    ASSERT_TRUE(creature->addSwitchWeaponsAction(true));
    auto swap = creature->actions().front();
    ASSERT_EQ(ActionType::SwitchWeapons, swap->type());
    swap->execute(swap, *creature, 0.0f);
    EXPECT_EQ("saber", tagAt(*creature, InventorySlots::rightWeapon));
    // Upstream's swap clears the queue (the Wait goes too) and resumes the fight
    // with an attack entry on the round of the creature's last round target
    // (swapWeaponSets in items.cpp), where ours queued an AttackObject behind the
    // swap. This fixture runs no round, so there is no round target to resume.
    EXPECT_TRUE(creature->actions().empty());
}

TEST_F(WeaponSets, k1_save_round_trips_second_set) {
    auto area = game.newArea();
    auto player = game.newCreature();
    TestGameModule::configureModuleSnapshot(game, area, player, "end_m01aa", "end_m01aa");
    TestGameModule::addSnapshotObject(*area, player);
    auto creature = armedCreature();
    creature->setTag("armed");
    TestGameModule::addSnapshotObject(*area, creature);

    auto saved = ModuleSnapshotBuilder(game, "end_m01aa").build();
    ASSERT_TRUE(saved) << saved.message;
    std::shared_ptr<Gff> record;
    for (const auto &entry : saved.snapshot->git->getList("Creature List")) {
        if (entry->getString("Tag") == "armed") {
            record = entry;
        }
    }
    ASSERT_TRUE(record);
    std::set<uint32_t> slotBits;
    for (const auto &item : record->getList("Equip_ItemList")) {
        slotBits.insert(item->type());
    }
    EXPECT_EQ((std::set<uint32_t> {1u << InventorySlots::rightWeapon,
                                   1u << InventorySlots::leftWeapon,
                                   1u << InventorySlots::rightWeapon2}),
              slotBits);

    auto loaded = game.newCreature();
    TestGameModule::deserializeSavedEquipment(*loaded, *record, SerializedIdentityContext::moduleGraph("end_m01aa"));
    EXPECT_EQ("pistol_a", tagAt(*loaded, InventorySlots::rightWeapon));
    EXPECT_EQ("pistol_b", tagAt(*loaded, InventorySlots::leftWeapon));
    EXPECT_EQ("saber", tagAt(*loaded, InventorySlots::rightWeapon2));
    EXPECT_EQ("", tagAt(*loaded, InventorySlots::leftWeapon2));
}

TEST_F(WeaponSets, old_k1_save_without_second_set_loads_empty) {
    auto item = Gff::Builder()
                    .type(1u << InventorySlots::rightWeapon)
                    .field(Gff::Field::newDword("ObjectId", 7001))
                    .field(Gff::Field::newCExoString("Tag", "pistol_a"))
                    .field(Gff::Field::newInt("BaseItem", kPistol))
                    .field(Gff::Field::newWord("StackSize", 1))
                    .build();
    auto record = Gff::Builder()
                      .field(Gff::Field::newList("Equip_ItemList", {item}))
                      .field(Gff::Field::newList("ItemList", {}))
                      .build();
    auto loaded = game.newCreature();
    loaded->setPC(false); // upstream's IsPC=1 equip level gate
    TestGameModule::deserializeSavedEquipment(*loaded, *record, SerializedIdentityContext::moduleGraph("end_m01aa"));
    EXPECT_EQ("pistol_a", tagAt(*loaded, InventorySlots::rightWeapon));
    EXPECT_FALSE(loaded->getEquippedItem(InventorySlots::rightWeapon2));
    EXPECT_FALSE(loaded->getEquippedItem(InventorySlots::leftWeapon2));
    // Swapping into the empty set leaves the creature unarmed, and back again.
    ASSERT_TRUE(swapNow(*loaded));
    EXPECT_FALSE(loaded->getEquippedItem(InventorySlots::rightWeapon));
    EXPECT_EQ("pistol_a", tagAt(*loaded, InventorySlots::rightWeapon2));
}

// A swap presents once: the old set put away, then the new one drawn
// (playtest 2026-12-06: a co-op guest's swap showed the put-away alone, its
// draw sped up to 50 ms behind it, and the put-away made the draw's sound).
namespace {

std::shared_ptr<TwoDA> makeHumanoidAppearanceTable() {
    TwoDA::Builder builder;
    builder.columns({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex", "creperspace"});
    for (int i = 0; i < 3; ++i) {
        builder.row({"S", "1", "1", "-1", "", "", "", "0.6"});
    }
    // Row 3: a body model, so the clips are the humanoid ones (equip, gNw1).
    builder.row({"B", "1", "1", "-1", "", "", "", "0.6"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<graphics::Animation> makeClip(std::string name) {
    auto root = std::make_shared<graphics::ModelNode>(
        0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    root->vectorTracks()[graphics::ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    root->vectorTracks()[graphics::ControllerTypes::position].add(1.5f, glm::vec3(1.0f));
    return std::make_shared<graphics::Animation>(std::move(name), 1.5f, 0.0f, "root_node", std::move(root),
                                                 std::vector<graphics::Animation::Event> {});
}

bool isWeaponDraw(const std::string &clip) {
    return clip.size() == 4 && clip[0] == 'g' && clip[2] == 'w' && clip[3] == '1';
}

class WeaponSetSwapPresentation : public WeaponSets {
protected:
    graphics::GraphicsOptions graphicsOptions;
    std::unique_ptr<scene::SceneGraph> graph;
    std::shared_ptr<scene::ModelSceneNode> node;

    void SetUp() override {
        WeaponSets::SetUp();
        EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeHumanoidAppearanceTable()));
        EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
        EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
            .Times(AnyNumber());
        // A module: the draw asks whether the player drives the leader.
        TestGameModule::setActiveModuleArea(game, game.newArea());
    }

    /** A humanoid with a live model carrying the put-away (equip) and every weapon class's draw. */
    std::shared_ptr<Creature> humanoid() {
        auto creature = game.newCreature();
        auto gff = Gff::Builder()
                       .field(Gff::Field::newDword("Appearance_Type", 3))
                       .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                       .field(Gff::Field::newByte("BodyBag", 0xff))
                       .field(Gff::Field::newByte("PerceptionRange", 0xff))
                       .build();
        creature->deserialize(*gff, SerializedIdentityContext::templateResource());
        EXPECT_EQ(Creature::ModelType::Character, creature->modelType());
        creature->setPC(false);
        std::vector<std::shared_ptr<graphics::Animation>> clips {makeClip("pause1"), makeClip("equip")};
        for (int wield = 1; wield <= 9; ++wield) {
            clips.push_back(makeClip("g" + std::to_string(wield) + "w1"));
        }
        auto root = std::make_shared<graphics::ModelNode>(
            0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto model = std::make_shared<graphics::Model>(
            "body", graphics::MdlClassification::character, root, std::move(clips), "", 1.0f);
        graph = std::make_unique<scene::SceneGraph>(
            "test",
            engine.sceneModule().renderPipelineFactory(),
            graphicsOptions,
            engine.services().graphics,
            engine.services().audio,
            engine.services().resource);
        node = graph->newModel(model, scene::ModelUsage::Creature);
        TestGameModule::setAreaRuntimeSceneNode(*creature, node);
        return creature;
    }
};

} // namespace

TEST_F(WeaponSetSwapPresentation, puts_the_old_set_away_then_draws_the_new_one_at_its_own_pace) {
    auto creature = humanoid();
    ASSERT_TRUE(creature->equip(InventorySlots::rightWeapon, makeItem(game, "pistol_a", kPistol)));
    ASSERT_TRUE(creature->equip(InventorySlots::leftWeapon, makeItem(game, "pistol_b", kPistol)));
    ASSERT_TRUE(creature->equip(InventorySlots::rightWeapon2, makeItem(game, "saber", kSaber)));

    swapWeaponSets(game, *creature);
    ASSERT_EQ("saber", tagAt(*creature, InventorySlots::rightWeapon));

    // One put-away and one draw, not a draw per hand change: the draw starts
    // as the put-away ends, so the queue does not speed it up to catch up.
    auto queued = TestGameModule::queuedOneShots(*creature);
    ASSERT_EQ(2u, queued.size());
    EXPECT_EQ("equip", queued[0].clip);
    EXPECT_TRUE(isWeaponDraw(queued[1].clip)) << queued[1].clip;
    EXPECT_EQ(queued[0].start + 1500u, queued[1].start);
    // Not a party member: neither sounds.
    EXPECT_FALSE(queued[0].sounds);
    EXPECT_FALSE(queued[1].sounds);

    // And back: the saber is put away, the pistols drawn.
    creature->flushFireForgetQueue();
    const std::string saberDraw = queued[1].clip;
    swapWeaponSets(game, *creature);
    ASSERT_EQ("pistol_a", tagAt(*creature, InventorySlots::rightWeapon));
    queued = TestGameModule::queuedOneShots(*creature);
    ASSERT_EQ(2u, queued.size());
    EXPECT_EQ("equip", queued[0].clip);
    EXPECT_TRUE(isWeaponDraw(queued[1].clip)) << queued[1].clip;
    EXPECT_NE(saberDraw, queued[1].clip);
    EXPECT_EQ(queued[0].start + 1500u, queued[1].start);
}

TEST_F(WeaponSetSwapPresentation, from_empty_hands_only_draws_and_into_empty_hands_only_puts_away) {
    auto creature = humanoid();
    ASSERT_TRUE(creature->equip(InventorySlots::rightWeapon2, makeItem(game, "saber", kSaber)));

    swapWeaponSets(game, *creature);
    ASSERT_EQ("saber", tagAt(*creature, InventorySlots::rightWeapon));
    auto queued = TestGameModule::queuedOneShots(*creature);
    ASSERT_EQ(1u, queued.size());
    EXPECT_TRUE(isWeaponDraw(queued[0].clip)) << queued[0].clip;

    creature->flushFireForgetQueue();
    swapWeaponSets(game, *creature);
    ASSERT_FALSE(creature->getEquippedItem(InventorySlots::rightWeapon));
    queued = TestGameModule::queuedOneShots(*creature);
    ASSERT_EQ(1u, queued.size());
    EXPECT_EQ("equip", queued[0].clip);
    EXPECT_FALSE(queued[0].sounds);
}

TEST_F(WeaponSetSwapPresentation, a_party_members_drawn_weapon_sounds_with_its_draw_not_the_put_away) {
    auto creature = humanoid();
    // As the game seats its player character: a member, and the player who
    // holds the party's items (a member's unequip puts its items there).
    ASSERT_TRUE(game.party().addMember(kNpcPlayer, creature));
    game.party().setPlayer(creature);
    ASSERT_TRUE(creature->equip(InventorySlots::rightWeapon, makeItem(game, "pistol_a", kPistol)));
    ASSERT_TRUE(creature->equip(InventorySlots::rightWeapon2, makeItem(game, "saber", kSaber)));

    swapWeaponSets(game, *creature);
    ASSERT_EQ("saber", tagAt(*creature, InventorySlots::rightWeapon));
    auto queued = TestGameModule::queuedOneShots(*creature);
    ASSERT_EQ(2u, queued.size());
    EXPECT_EQ("equip", queued[0].clip);
    EXPECT_FALSE(queued[0].sounds);
    EXPECT_TRUE(isWeaponDraw(queued[1].clip)) << queued[1].clip;
    EXPECT_TRUE(queued[1].sounds);
}

TEST_F(WeaponSetSwapPresentation, a_single_hand_change_still_draws_at_once) {
    auto creature = humanoid();
    ASSERT_TRUE(creature->equip(InventorySlots::rightWeapon, makeItem(game, "saber", kSaber)));
    // Outside a swap the hold is off: a hand change draws as upstream's does.
    creature->playWeaponDraw();
    auto queued = TestGameModule::queuedOneShots(*creature);
    ASSERT_EQ(1u, queued.size());
    EXPECT_TRUE(isWeaponDraw(queued[0].clip)) << queued[0].clip;
}

// A co-op client rebuilds a creature's model when its weapons change, which
// drops the host's clip; the session then starts the clip again.
TEST_F(WeaponSetSwapPresentation, a_client_model_rebuilt_by_a_weapon_change_needs_the_hosts_clip_again) {
    auto creature = humanoid();
    net::EntityState state;
    state.anim = "equip";
    // The rebuilt model plays nothing.
    EXPECT_TRUE(CoopReplication::equipmentRebuiltWithoutClip(*creature, state, net::kFieldWeapons));
    // A record carrying the clip applies it itself; one changing no equipment rebuilt nothing.
    EXPECT_FALSE(CoopReplication::equipmentRebuiltWithoutClip(*creature, state, net::kFieldWeapons | net::kFieldAnim));
    EXPECT_FALSE(CoopReplication::equipmentRebuiltWithoutClip(*creature, state, net::kFieldPosition));
    // A model still playing a clip keeps it.
    node->playAnimation("equip", nullptr, scene::AnimationProperties::fromFlags(scene::AnimationFlags::propagate));
    EXPECT_FALSE(CoopReplication::equipmentRebuiltWithoutClip(*creature, state, net::kFieldWeapons));
    // No clip of the host's to restart.
    state.anim.clear();
    EXPECT_FALSE(CoopReplication::equipmentRebuiltWithoutClip(*creature, state, net::kFieldWeapons));
}

// A pause holds every model's animation, so a model an equipment change
// rebuilds meanwhile got no clip until play resumed and stood in its bind
// pose (playtest v0.2.17, 2026-12-07: "swapping weapons while paused puts you
// in tpose"). The host's bare model also sent its guests no clip to show.
TEST_F(WeaponSetSwapPresentation, a_model_rebuilt_by_an_equipment_change_while_paused_keeps_its_clip_and_pose) {
    // An appearance with a body model, so the change rebuilds the model.
    TwoDA::Builder builder;
    builder.columns({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex", "creperspace", "modela"});
    for (int i = 0; i < 3; ++i) {
        builder.row({"S", "1", "1", "-1", "", "", "", "0.6", ""});
    }
    builder.row({"B", "1", "1", "-1", "", "", "", "0.6", "body"});
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(builder.build())));
    std::shared_ptr<graphics::Model> body;
    EXPECT_CALL(engine.resourceModule().models(), get("body"))
        .Times(AnyNumber())
        .WillRepeatedly([&body](const std::string &) { return body; });
    auto creature = humanoid();
    const auto rebuiltBody = [] {
        auto root = std::make_shared<graphics::ModelNode>(
            0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        return std::make_shared<graphics::Model>(
            "body", graphics::MdlClassification::character, root,
            std::vector<std::shared_ptr<graphics::Animation>> {makeClip("pause1"), makeClip("equip")}, "", 1.0f);
    };
    const auto rootX = [this] {
        auto root = node->getNodeByName("root_node");
        return root ? root->localTransform()[3].x : -1.0f;
    };
    const auto loop = scene::AnimationProperties::fromFlags(scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate);

    // Standing in its pause, 0.6 s into the clip (which moves the root 1 in 1.5 s).
    node->playAnimation("pause1", nullptr, loop);
    node->update(0.6f);
    ASSERT_NEAR(0.4f, rootX(), 1e-4f);

    // In play the next update gives the new model its clip, as before.
    auto first = rebuiltBody();
    body = first;
    ASSERT_TRUE(creature->equip(InventorySlots::rightWeapon, makeItem(game, "pistol_a", kPistol)));
    ASSERT_EQ(first.get(), &node->model());
    EXPECT_FALSE(node->baseAnimationChannel());

    // Paused, nothing updates it: the new model keeps the clip where it stood,
    // and is posed with it.
    node->playAnimation("pause1", nullptr, loop);
    node->update(0.6f);
    ASSERT_NEAR(0.4f, rootX(), 1e-4f);
    game.setPausedNow(true);
    auto second = rebuiltBody();
    body = second;
    ASSERT_TRUE(creature->equip(InventorySlots::leftWeapon, makeItem(game, "pistol_b", kPistol)));
    ASSERT_EQ(second.get(), &node->model());
    auto base = node->baseAnimationChannel();
    ASSERT_TRUE(base);
    EXPECT_EQ("pause1", base->get().anim->name());
    EXPECT_EQ(second->getAnimation("pause1").get(), base->get().anim);
    EXPECT_NEAR(0.6f, base->get().time, 1e-4f);
    EXPECT_NEAR(0.4f, rootX(), 1e-4f);
    // The host has its clip to send, and a guest's copy needs no restart.
    net::EntityState state;
    state.anim = "pause1";
    EXPECT_FALSE(CoopReplication::equipmentRebuiltWithoutClip(*creature, state, net::kFieldWeapons));

    // Play resumed, the clip goes on from there.
    game.setPausedNow(false);
    node->update(0.3f);
    EXPECT_NEAR(0.6f, rootX(), 1e-4f);
}

// Review of #320: the pause above freezes every model's animation, so a change
// while it holds poses the rebuilt model by hand. A store, container or upgrade
// screen freezes the area the same way, and so does a time stop: gear swapped
// there left the character in its bind pose until the screen closed
// (Game::isWorldFrozen; the scene's update roots).
TEST_F(WeaponSetSwapPresentation, a_model_rebuilt_while_a_screen_or_a_time_stop_freezes_the_world_keeps_its_clip_and_pose) {
    TwoDA::Builder builder;
    builder.columns({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex", "creperspace", "modela"});
    for (int i = 0; i < 3; ++i) {
        builder.row({"S", "1", "1", "-1", "", "", "", "0.6", ""});
    }
    builder.row({"B", "1", "1", "-1", "", "", "", "0.6", "body"});
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(builder.build())));
    std::shared_ptr<graphics::Model> body;
    EXPECT_CALL(engine.resourceModule().models(), get("body"))
        .Times(AnyNumber())
        .WillRepeatedly([&body](const std::string &) { return body; });
    auto creature = humanoid();
    const auto rebuiltBody = [] {
        auto root = std::make_shared<graphics::ModelNode>(
            0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        return std::make_shared<graphics::Model>(
            "body", graphics::MdlClassification::character, root,
            std::vector<std::shared_ptr<graphics::Animation>> {makeClip("pause1"), makeClip("equip")}, "", 1.0f);
    };
    const auto rootX = [this] {
        auto root = node->getNodeByName("root_node");
        return root ? root->localTransform()[3].x : -1.0f;
    };
    const auto loop = scene::AnimationProperties::fromFlags(scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate);
    // Standing in its pause, 0.6 s into the clip (which moves the root 1 in 1.5 s).
    node->playAnimation("pause1", nullptr, loop);
    node->update(0.6f);
    ASSERT_NEAR(0.4f, rootX(), 1e-4f);

    // A change under a frozen world rebuilds the model; it keeps the clip where
    // it stood, and is posed with it, though nothing updates it.
    const auto swappedWhileFrozen = [&](int slot, const char *tag, float expectedTime, float expectedX) {
        auto rebuilt = rebuiltBody();
        body = rebuilt;
        ASSERT_TRUE(creature->equip(slot, makeItem(game, tag, kPistol)));
        ASSERT_EQ(rebuilt.get(), &node->model());
        auto base = node->baseAnimationChannel();
        ASSERT_TRUE(base);
        EXPECT_EQ("pause1", base->get().anim->name());
        EXPECT_EQ(rebuilt->getAnimation("pause1").get(), base->get().anim);
        EXPECT_NEAR(expectedTime, base->get().time, 1e-4f);
        EXPECT_NEAR(expectedX, rootX(), 1e-4f);
    };

    // Gear swapped on a store screen, the world standing still behind it.
    TestGameModule::setCurrentScreen(game, static_cast<int>(Game::Screen::Store));
    swappedWhileFrozen(InventorySlots::rightWeapon, "pistol_a", 0.6f, 0.4f);
    TestGameModule::setCurrentScreen(game, static_cast<int>(Game::Screen::InGame));

    // Play running between freezes: the clip goes on from where it stood.
    node->update(0.3f);
    ASSERT_NEAR(0.6f, rootX(), 1e-4f);

    // And in a time stop, which no pause request of the player's causes.
    game.toggleTimeStop();
    swappedWhileFrozen(InventorySlots::leftWeapon, "pistol_b", 0.9f, 0.6f);
    game.toggleTimeStop();

    // Play running, the clip goes on from where it stood.
    node->update(0.3f);
    EXPECT_NEAR(0.8f, rootX(), 1e-4f);
}
