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

// Gate batch G1: the end_m01aa routines and the six end_m01ab adds.
// Behaviour notes: eval/spec/gate_g1.md.

#include <set>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/scene.h"

#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/moveawayfromobject.h"
#include "reone/game/action/randomwalk.h"
#include "reone/game/action/wait.h"
#include "reone/game/d20/spell.h"
#include "reone/game/equipmentoperation.h"
#include "reone/game/effect/beam.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/game/effect/forcepushtargeted.h"
#include "reone/game/effect/linkeffects.h"
#include "reone/game/effect/resurrection.h"
#include "reone/game/effect/stunned.h"
#include "reone/game/game.h"
#include "reone/game/location.h"
#include "reone/game/areamapstate.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/room.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/script/routines.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/scene/collision.h"
#include "reone/script/executioncontext.h"
#include "reone/script/variable.h"
#include "reone/system/randomutil.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace reone::script;
using namespace testing;

namespace {

/** Routine table bound to a game, as the VM calls it. */
class G1Harness : boost::noncopyable {
public:
    G1Harness() :
        _game(GameID::KotOR, "", testEngine().options(), testEngine().services(), _console),
        _routines(GameID::KotOR, &_game, &testEngine().services()) {
        _routines.init();
        // Upstream's creature and action updates read the module's area.
        _area = _game.newArea();
        TestGameModule::setActiveModuleArea(_game, _area);
    }

    Variable call(const std::string &name, std::vector<Variable> args, std::vector<Argument> scriptArgs = {}) {
        Routine &routine = _routines.get(_routines.getIndexByName(name));
        ExecutionContext execution;
        execution.routines = &_routines;
        execution.args = std::move(scriptArgs);
        return routine.invoke(args, execution);
    }

    Variable callAs(const std::shared_ptr<Object> &caller, const std::string &name, std::vector<Variable> args,
                    std::vector<Argument> scriptArgs = {}) {
        scriptArgs.insert(scriptArgs.begin(), Argument(ArgKind::Caller, Variable::ofObject(caller->id())));
        return call(name, std::move(args), std::move(scriptArgs));
    }

    /** Run a routine pair that keeps iteration state in one execution context. */
    ExecutionContext &context() { return _execution; }

    Variable callIn(const std::string &name, std::vector<Variable> args) {
        Routine &routine = _routines.get(_routines.getIndexByName(name));
        _execution.routines = &_routines;
        return routine.invoke(args, _execution);
    }

    Game &game() { return _game; }

private:
    StubConsole _console;
    Game _game;
    Routines _routines;
    ExecutionContext _execution;
    std::shared_ptr<Area> _area;
};

/** An area installed as the game's current module area. */
std::shared_ptr<Area> installArea(Game &game) {
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    return area;
}

std::shared_ptr<Creature> killed(Game &game) {
    auto creature = game.newCreature();
    creature->setPC(false);
    // Upstream objects start unraiseable; a template creature is raiseable.
    creature->setRaiseable(true);
    creature->damage(1, nullptr);
    return creature;
}

class CountingEffect : public Effect {
public:
    CountingEffect() :
        Effect(EffectType::Haste) {}

    EffectApplicationResult onApply(Object &, EffectInstance &) override {
        ++applied;
        return EffectApplicationResult::Retained;
    }
    void onRemove(Object &, const EffectInstance &) override { ++removed; }

    int applied {0};
    int removed {0};
};

/**
 * Removes \p effect with everything applied with it. Upstream applies a link as its members,
 * applications of their own sharing one id, and keeps no record of the link itself.
 */
void collectEffects(const std::shared_ptr<Effect> &effect, std::set<const Effect *> &out) {
    if (!effect) {
        return;
    }
    out.insert(effect.get());
    if (auto link = std::dynamic_pointer_cast<LinkEffectsEffect>(effect)) {
        collectEffects(link->childEffect(), out);
        collectEffects(link->parentEffect(), out);
    }
}

void removeEffect(Object &object, const std::shared_ptr<Effect> &effect) {
    std::set<const Effect *> members;
    collectEffects(effect, members);
    for (const auto &instance : object.effects()) {
        if (members.count(instance.effect.get())) {
            object.removeEffectsById(instance.id);
            return;
        }
    }
}

} // namespace

// Presentation-only and debug routines.

// sync-1108: upstream (#386) reports that the pattern was taken: 1.
TEST(GateG1Presentation, rumble_pattern_is_taken) {
    G1Harness harness;
    EXPECT_EQ(1, harness.call("PlayRumblePattern", {Variable::ofInt(16)}).intValue);
}

TEST(GateG1Presentation, subscreen_id_is_none_outside_the_menu) {
    G1Harness harness;
    EXPECT_EQ(0, harness.call("GetSubScreenID", {}).intValue);
    EXPECT_EQ(0, harness.game().subScreenId());
}

// T4: retired GateG1Presentation.tutorial_window_pops_once: upstream's ShowTutorialWindow maps K1's windows 0-2 to tutorial ids 9, 40 and 42 and queues them through Game::requestTutorialWindow, shown once per party (Party::isTutorialShown); our label lookup no longer backs the routine (Tranche4Routines.the_map_flag_and_tutorial_windows_follow_their_switches).

TEST(GateG1Presentation, tutorial_key_tokens_name_this_engines_keys) {
    EXPECT_EQ("Use the Movement keys (A and D) to avoid obstacles.",
              tutorialKeyText("Use the Movement keys (<MGActionLeft> and <MGActionRight>) to avoid obstacles."));
    EXPECT_EQ("W, S, A, D", tutorialKeyText("<ActionUp>, <ActionDown>, <ActionLeft>, <ActionRight>"));
    EXPECT_EQ("<Unknown> stays", tutorialKeyText("<Unknown> stays"));
}

// sync-1108: upstream keeps the return option on the party (Party::setReturn).
TEST(GateG1Presentation, return_strref_is_stored_on_the_party) {
    G1Harness harness;
    installArea(harness.game());
    auto &party = harness.game().party();

    harness.call("SetReturnStrref", {Variable::ofInt(0), Variable::ofInt(32228), Variable::ofInt(0)});
    EXPECT_FALSE(party.isReturnOffered());
    EXPECT_EQ(32228, party.returnStrRef());
    EXPECT_EQ(0, party.returnQueryStrRef());

    harness.call("SetReturnStrref", {Variable::ofInt(1), Variable::ofInt(100), Variable::ofInt(200)});
    EXPECT_TRUE(party.isReturnOffered());
    EXPECT_EQ(200, party.returnQueryStrRef());
}

// Map exploration.

TEST(GateG1Map, reveal_map_routine_reveals_the_whole_area) {
    G1Harness harness;
    auto area = installArea(harness.game());
    auto map = resource::Gff::Builder()
                   .field(resource::Gff::Field::newInt("MapResX", 4))
                   .field(resource::Gff::Field::newFloat("MapPt1X", 0.0f))
                   .field(resource::Gff::Field::newFloat("MapPt1Y", 0.0f))
                   .field(resource::Gff::Field::newFloat("MapPt2X", 1.0f))
                   .field(resource::Gff::Field::newFloat("MapPt2Y", 1.0f))
                   .field(resource::Gff::Field::newFloat("WorldPt1X", 0.0f))
                   .field(resource::Gff::Field::newFloat("WorldPt1Y", 0.0f))
                   .field(resource::Gff::Field::newFloat("WorldPt2X", 44.0f))
                   .field(resource::Gff::Field::newFloat("WorldPt2Y", 25.6f))
                   .build();
    auto are = resource::Gff::Builder().field(resource::Gff::Field::newStruct("Map", map)).build();
    area->mapState().load(resource::GameID::KotOR, "test", *are);
    ASSERT_TRUE(area->mapState().isLoaded());
    harness.call("RevealMap", {Variable::ofVector(glm::vec3(0.0f)), Variable::ofInt(-1)});
    EXPECT_EQ(area->mapState().storedColumns() * area->mapState().storedRows(), area->mapState().exploredCount());
}

// Music.

TEST(GateG1Music, routines_switch_the_area_music) {
    G1Harness harness;
    auto area = installArea(harness.game());

    // k_pend_camera: stop the level theme, start battle music.
    harness.call("MusicBackgroundStop", {Variable::ofObject(area->id())});
    harness.call("MusicBattlePlay", {Variable::ofObject(area->id())});
    EXPECT_FALSE(area->ambientAudio().musicPlaying);
    EXPECT_TRUE(area->ambientAudio().battleMusicPlaying);

    // k_pend_cut1_end: the reverse.
    harness.call("MusicBattleStop", {Variable::ofObject(area->id())});
    harness.call("MusicBackgroundPlay", {Variable::ofObject(area->id())});
    EXPECT_FALSE(area->ambientAudio().battleMusicPlaying);
    EXPECT_TRUE(area->ambientAudio().musicPlaying);
}

// Dialogue camera and participants.

TEST(GateG1Dialog, placeable_camera_needs_a_running_dialog) {
    G1Harness harness;
    installArea(harness.game());
    EXPECT_FALSE(harness.game().setDialogPlaceableCamera(19));
    harness.call("SetDialogPlaceableCamera", {Variable::ofInt(19)});
}

TEST(GateG1Dialog, orientation_lock_is_kept_per_dialog) {
    G1Harness harness;
    auto trask = harness.game().newCreature();
    auto door = harness.game().newItem();

    harness.call("SetLockOrientationInDialog", {Variable::ofObject(trask->id()), Variable::ofInt(1)});
    harness.call("SetLockHeadFollowInDialog", {Variable::ofObject(trask->id()), Variable::ofInt(1)});
    EXPECT_TRUE(harness.game().dialogLocks().isOrientationLocked(trask->id()));
    EXPECT_TRUE(harness.game().dialogLocks().isHeadFollowLocked(trask->id()));

    // Upstream rule: any object can be locked (ours locked creatures only).
    harness.call("SetLockOrientationInDialog", {Variable::ofObject(door->id()), Variable::ofInt(1)});
    EXPECT_TRUE(harness.game().dialogLocks().isOrientationLocked(door->id()));

    harness.call("SetLockHeadFollowInDialog", {Variable::ofObject(trask->id()), Variable::ofInt(0)});
    EXPECT_FALSE(harness.game().dialogLocks().isHeadFollowLocked(trask->id()));
    EXPECT_TRUE(harness.game().dialogLocks().isOrientationLocked(trask->id()));
}

TEST(GateG1Dialog, reset_dialog_state_releases_a_held_fade) {
    G1Harness harness;
    harness.game().globalFade().holdForDialog();
    ASSERT_TRUE(harness.game().globalFade().heldForDialog());
    harness.call("ResetDialogState", {});
    EXPECT_FALSE(harness.game().globalFade().heldForDialog());
}

// Creature state.

// Upstream keeps the raiseable and selectable-when-dead flags private (Object::setDestroyability);
// what shows is the destroyable flag and a flagged corpse staying selectable.
TEST(GateG1Creature, destroyable_flags) {
    G1Harness harness;
    auto henchman = harness.game().newCreature();
    EXPECT_TRUE(henchman->isDestroyable());

    harness.callAs(henchman, "SetIsDestroyable", {Variable::ofInt(0), Variable::ofInt(0), Variable::ofInt(1)});
    EXPECT_FALSE(henchman->isDestroyable());

    // A corpse with nothing to loot is still selectable when flagged.
    henchman->damage(1, nullptr);
    ASSERT_TRUE(henchman->isDead());
    EXPECT_TRUE(henchman->isSelectable());
}

// T4: retired GateG1Creature.lightsaber_override_persists: upstream keeps no override state; SetLightsaberPowered powers the hand items at once through Creature::overrideLightsabers.

TEST(GateG1Creature, stealth_xp_awarded_once) {
    G1Harness harness;
    auto area = installArea(harness.game());
    auto pc = harness.game().newCreature();
    // sync-1108: upstream's routines read the controlled creature's area and
    // pay out the target creature's own area.
    area->add(pc);
    harness.game().party().addMember(kNpcPlayer, pc);
    harness.game().party().setPlayer(pc);
    area->setStealthXPEnabled(true);
    area->setMaxStealthXP(80);
    area->setCurrentStealthXP(60);
    EXPECT_EQ(1, harness.call("GetStealthXPEnabled", {}).intValue);

    int before = harness.game().party().xp();
    harness.call("AwardStealthXP", {Variable::ofObject(pc->id())});
    EXPECT_EQ(before + 60, harness.game().party().xp());
    EXPECT_EQ(0, area->currentStealthXP());
    EXPECT_FALSE(area->isStealthXPEnabled());

    // Only once.
    harness.call("AwardStealthXP", {Variable::ofObject(pc->id())});
    EXPECT_EQ(before + 60, harness.game().party().xp());
}

TEST(GateG1Creature, stealth_xp_needs_a_creature_target) {
    G1Harness harness;
    auto area = installArea(harness.game());
    auto item = harness.game().newItem();
    area->setStealthXPEnabled(true);
    area->setMaxStealthXP(40); // upstream holds the pool to the maximum
    area->setCurrentStealthXP(40);
    harness.call("AwardStealthXP", {Variable::ofObject(item->id())});
    EXPECT_EQ(40, area->currentStealthXP());
}

// Persistent objects.

// T4: retired GateG1Persistent.iterates_trigger_tenants: upstream finds a persistent object's residents by its geometry over the area's objects (Area::getObjectInPersistentObject), not by trigger tenants; GateG1Persistent.non_persistent_objects_hold_nothing stays.

TEST(GateG1Persistent, non_persistent_objects_hold_nothing) {
    G1Harness harness;
    auto creature = harness.game().newCreature();
    EXPECT_EQ(kObjectInvalid,
              harness.call("GetFirstInPersistentObject",
                           {Variable::ofObject(creature->id()), Variable::ofInt(1), Variable::ofInt(0)})
                  .objectId);
    EXPECT_EQ(kObjectInvalid,
              harness.call("GetNextInPersistentObject",
                           {Variable::ofObject(creature->id()), Variable::ofInt(1), Variable::ofInt(0)})
                  .objectId);
}

// Events.

// T4: retired GateG1Events.item_activated_reads_event_arguments: upstream reads the activation from the module's item events, recorded by Module::receiveItemEvent from the ItemActivated signal, not from the script's arguments; the argument kinds stay covered by GateG1Events.item_activation_args_parse_from_strings.

TEST(GateG1Events, item_activation_args_parse_from_strings) {
    Argument activated = Argument::fromString("ItemActivated:42");
    EXPECT_EQ(ArgKind::ItemActivated, activated.kind);
    EXPECT_EQ(42u, activated.var.objectId);
    Argument activator = Argument::fromString("ItemActivator:7");
    EXPECT_EQ(ArgKind::ItemActivator, activator.kind);
    EXPECT_EQ(7u, activator.var.objectId);
    EXPECT_THAT(activated.toString(), HasSubstr("ItemActivated"));
}

// Effects.

TEST(GateG1Effects, resurrection_raises_the_dead_with_one_hit_point) {
    G1Harness harness;
    auto carth = killed(harness.game());
    ASSERT_TRUE(carth->isDead());
    carth->applyEffect(std::make_shared<ResurrectionEffect>(0), DurationType::Instant);
    EXPECT_FALSE(carth->isDead());
    EXPECT_EQ(1, carth->currentHitPoints());
}

// Upstream: Object::setDestroyability(destroyable, raiseable, selectableWhenDead).
TEST(GateG1Effects, resurrection_leaves_the_unraiseable_and_the_living) {
    G1Harness harness;
    auto corpse = killed(harness.game());
    corpse->setDestroyability(true, /*raiseable=*/false, false);
    corpse->applyEffect(std::make_shared<ResurrectionEffect>(0), DurationType::Instant);
    EXPECT_TRUE(corpse->isDead());

    auto living = harness.game().newCreature();
    living->setMaxHitPoints(20);
    living->setCurrentHitPoints(12);
    living->applyEffect(std::make_shared<ResurrectionEffect>(0), DurationType::Instant);
    EXPECT_EQ(12, living->currentHitPoints());
}

TEST(GateG1Effects, choke_holds_the_creature) {
    G1Harness harness;
    auto trask = harness.game().newCreature();
    ASSERT_FALSE(trask->isMovementRestricted());
    // MERGE-NOTE(next/D): upstream folds ChokeEffect into CreatureStateEffect.
    auto choke = std::make_shared<CreatureStateEffect>(CreatureState::Choke);
    trask->applyEffect(choke, DurationType::Permanent);
    EXPECT_EQ(static_cast<int>(CreatureState::Choke), trask->effectState());
    // Held: no actions, so no movement either.
    EXPECT_TRUE(trask->isMovementRestricted());
    removeEffect(*trask, choke);
    EXPECT_NE(static_cast<int>(CreatureState::Choke), trask->effectState());
    EXPECT_FALSE(trask->isMovementRestricted());
}

TEST(GateG1Effects, force_push_targeted_throws_away_from_the_centre) {
    // The push carries the creature over walkable ground.
    NiceMock<scene::MockSceneGraph> plane;
    auto walkmesh = std::make_shared<graphics::Walkmesh>();
    auto room = std::make_shared<Room>("plane", glm::vec3(0.0f), nullptr, nullptr);
    auto roomNode = std::make_shared<scene::WalkmeshSceneNode>(
        walkmesh, plane, testEngine().services().graphics, testEngine().services().audio, testEngine().services().resource);
    roomNode->setUser(*room);
    ON_CALL(plane, findRoomWalkmesh(_)).WillByDefault(Return(roomNode));
    ON_CALL(plane, findRoomFace(_, _, _))
        .WillByDefault(Return(std::optional<scene::RoomFace>(scene::RoomFace {0, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)})));
    ON_CALL(testEngine().sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(plane));
    ON_CALL(dynamic_cast<MockSurfaces &>(testEngine().services().game.surfaces), isWalkable(_))
        .WillByDefault(Return(true));
    G1Harness harness;
    // Only a world object pushes; the targeted form still names its centre.
    auto pusher = harness.game().newCreature();
    auto soldier = harness.game().newCreature();
    for (auto *creature : {pusher.get(), soldier.get()}) {
        creature->setPC(false);
        creature->setMaxHitPoints(10);
        creature->setCurrentHitPoints(10);
    }
    auto area = harness.game().module()->area();
    pusher->setPosition(glm::vec3(100.0f, 0.0f, 0.0f));
    area->add(pusher);
    area->add(soldier);
    soldier->setPosition(glm::vec3(1.0f, 0.0f, 0.0f));
    auto centre = std::make_shared<Location>(glm::vec3(0.0f), 0.0f);
    auto push = std::make_shared<ForcePushTargetedEffect>(centre, false);
    push->setSaveFacingCreator(pusher);
    soldier->applyEffect(push, DurationType::Temporary, 1.0f);
    EXPECT_TRUE(soldier->isForcePushed()) << "creator bound and push started";
    // The throw advances in the simulation tick at the default 5 m.
    for (int i = 0; i < 30; ++i) {
        soldier->update(1.0f / 30.0f);
    }
    EXPECT_NEAR(6.0f, soldier->position().x, 1e-3f);
    EXPECT_NEAR(0.0f, soldier->position().y, 1e-4f);

    // Facing the centre: (-sin f, cos f) points back at the origin.
    float facing = soldier->getFacing();
    EXPECT_NEAR(-1.0f, -std::sin(facing), 1e-4f);
}

TEST(GateG1Effects, force_push_targeted_leaves_the_dead) {
    G1Harness harness;
    auto corpse = killed(harness.game());
    corpse->setPosition(glm::vec3(2.0f, 0.0f, 0.0f));
    auto centre = std::make_shared<Location>(glm::vec3(0.0f), 0.0f);
    corpse->applyEffect(std::make_shared<ForcePushTargetedEffect>(centre, true), DurationType::Instant);
    for (int i = 0; i < 30; ++i) {
        corpse->update(1.0f / 30.0f);
    }
    EXPECT_FLOAT_EQ(2.0f, corpse->position().x);
}

TEST(GateG1Effects, link_applies_and_removes_both) {
    G1Harness harness;
    auto target = harness.game().newCreature();
    auto counting = std::make_shared<CountingEffect>();
    auto link = std::make_shared<LinkEffectsEffect>(std::make_shared<StunnedEffect>(), counting);
    target->applyEffect(link, DurationType::Permanent);
    EXPECT_EQ(1, counting->applied);
    // A linked stun still stops the creature.
    EXPECT_TRUE(target->hasEffect(EffectType::Stunned));
    EXPECT_TRUE(target->isMovementRestricted());

    removeEffect(*target, link);
    EXPECT_EQ(1, counting->removed);
    EXPECT_FALSE(target->hasEffect(EffectType::Stunned));
}

TEST(GateG1Effects, instant_link_applies_its_children_once) {
    G1Harness harness;
    auto target = harness.game().newCreature();
    auto counting = std::make_shared<CountingEffect>();
    auto nested = std::make_shared<LinkEffectsEffect>(counting, nullptr);
    target->applyEffect(std::make_shared<LinkEffectsEffect>(nested, nullptr), DurationType::Instant);
    EXPECT_EQ(1, counting->applied);
    // Upstream: what an instant member keeps is its own answer (this one says Retained).
}

TEST(GateG1Effects, beam_applies_without_gameplay_change) {
    G1Harness harness;
    auto target = harness.game().newCreature();
    target->setMaxHitPoints(10);
    target->setCurrentHitPoints(10);
    auto beam = std::make_shared<BeamEffect>(2038, nullptr, BodyNode::Hand, false);
    target->applyEffect(beam, DurationType::Temporary, 1.0f);
    EXPECT_EQ(10, target->currentHitPoints());
    EXPECT_FALSE(target->effects().empty());
    removeEffect(*target, beam);
    EXPECT_TRUE(target->effects().empty());
}

// Actions.

namespace {

std::shared_ptr<TwoDA> makeWeaponTable() {
    TwoDA::Builder builder;
    builder.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll",
                     "equipableslots", "itemclass", "numdice", "weapontype", "weaponwield",
                     "ammunitiontype", "bodyvar"});
    for (int i = 0; i <= 12; ++i) {
        if (i == 1) {
            builder.row({"1.5", "2", "2", "2", "4", "48", "w_stunbaton", "1", "1", "1", "-1", ""});
        } else if (i == 3) {
            builder.row({"1.5", "2", "2", "2", "6", "48", "w_vbroswrd", "1", "1", "2", "-1", ""});
        } else if (i == 8) {
            builder.row({"1.5", "2", "2", "2", "8", "48", "w_lghtsbr", "1", "1", "2", "-1", ""});
        } else if (i == 10) {
            builder.row({"23", "2", "2", "2", "8", "16", "w_blstrrfl", "1", "4", "5", "-1", ""});
        } else if (i == 12) {
            builder.row({"23", "2", "2", "2", "6", "48", "w_blstrpstl", "1", "4", "4", "-1", ""});
        } else {
            builder.row({"", "", "", "", "", "", "", "", "", "", "", ""});
        }
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<Item> makeWeapon(Game &game, std::string tag, int baseItem) {
    auto gff = Gff::Builder()
                   .field(Gff::Field::newCExoString("Tag", std::move(tag)))
                   .field(Gff::Field::newInt("BaseItem", baseItem))
                   .field(Gff::Field::newWord("StackSize", 1))
                   .build();
    auto item = game.newItem();
    item->deserialize(*gff, SerializedIdentityContext::templateResource());
    item->setDropable(true);
    return item;
}

class GateG1Weapons : public Test {
protected:
    G1Harness harness;

    void SetUp() override {
        EXPECT_CALL(testEngine().resourceModule().twoDas(), get("baseitems"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeWeaponTable()));
    }

    void TearDown() override {
        Mock::VerifyAndClearExpectations(&testEngine().resourceModule().twoDas());
        testEngine().resourceModule().twoDas().allowAnyLookup();
    }
};

} // namespace

TEST_F(GateG1Weapons, equip_most_damaging_actions_equip_the_weapon) {
    auto soldier = harness.game().newCreature();
    // A live creature in the area: a raw template creature starts down, and
    // its queued equip does not run.
    soldier->setPC(false);
    soldier->setMaxHitPoints(10);
    soldier->setCurrentHitPoints(10);
    harness.game().module()->area()->add(soldier);
    auto saber = makeWeapon(harness.game(), "saber", 8);
    auto pistol = makeWeapon(harness.game(), "pistol", 12);
    soldier->addItem(saber);
    soldier->addItem(pistol);

    // MERGE-NOTE(next/D): upstream has no EquipMostDamaging*Action; the routines choose
    // the weapon through equipMostDamaging*Weapon and queue an equip, run here by the
    // creature's own update.
    auto runQueued = [&]() {
        for (int i = 0; i < 30 && !soldier->actions().empty(); ++i) {
            TestGameModule::advanceWorldTime(harness.game(), 1.0f / 30.0f);
            soldier->update(1.0f / 30.0f);
        }
    };
    equipMostDamagingMeleeWeapon(harness.game(), *soldier, nullptr, false);
    runQueued();
    EXPECT_EQ(saber, soldier->getEquippedItem(InventorySlots::rightWeapon));

    EXPECT_TRUE(equipMostDamagingRangedWeapon(harness.game(), *soldier, nullptr));
    runQueued();
    EXPECT_EQ(pistol, soldier->getEquippedItem(InventorySlots::rightWeapon));

    // Already holding the best: nothing to do.
    EXPECT_FALSE(equipMostDamagingRangedWeapon(harness.game(), *soldier, nullptr));
    EXPECT_EQ(pistol, soldier->getEquippedItem(InventorySlots::rightWeapon));
}

TEST(GateG1Actions, move_away_chooses_a_point_at_range) {
    // A walkable plane with a pathfinder floor: upstream gives the flight up
    // where it cannot walk.
    NiceMock<scene::MockSceneGraph> plane;
    ON_CALL(plane, testElevation(_, _)).WillByDefault(Invoke([](const glm::vec3 &position, scene::Collision &collision) {
        collision.intersection = glm::vec3(position.x, position.y, 0.0f);
        collision.user = nullptr;
        return true;
    }));
    auto walkmesh = std::make_shared<graphics::Walkmesh>();
    auto room = std::make_shared<Room>("plane", glm::vec3(0.0f), nullptr, nullptr);
    auto roomNode = std::make_shared<scene::WalkmeshSceneNode>(
        walkmesh, plane, testEngine().services().graphics, testEngine().services().audio, testEngine().services().resource);
    roomNode->setUser(*room);
    ON_CALL(plane, findRoomWalkmesh(_)).WillByDefault(Return(roomNode));
    ON_CALL(plane, findRoomFace(_, _, _))
        .WillByDefault(Return(std::optional<scene::RoomFace>(scene::RoomFace {0, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)})));
    ON_CALL(testEngine().sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(plane));
    ON_CALL(dynamic_cast<MockSurfaces &>(testEngine().services().game.surfaces), isWalkable(_))
        .WillByDefault(Return(true));
    G1Harness harness;
    auto area = harness.game().module()->area();
    TestGameModule::addFlatPathfinderFloor(*area);
    auto coward = harness.game().newCreature();
    auto enemy = harness.game().newCreature();
    for (const auto &creature : {coward, enemy}) {
        creature->setPC(false);
        creature->setMaxHitPoints(10);
        creature->setCurrentHitPoints(10);
        area->add(creature);
    }
    coward->setPosition(glm::vec3(2.0f, 0.0f, 0.0f));
    enemy->setPosition(glm::vec3(0.0f));

    auto action = harness.game().newAction<MoveAwayFromObject>(enemy, true, 20.0f);
    action->execute(action, *coward, 1.0f / 30.0f);
    // MERGE-NOTE(next/D): upstream's MoveAwayFromObject exposes no destination(); only
    // that the flight is under way and heads away from the enemy is checked.
    EXPECT_FALSE(action->isCompleted());
    EXPECT_GE(coward->position().x, 2.0f);
    EXPECT_NEAR(0.0f, coward->position().y, 1e-4f);
}

TEST(GateG1Actions, move_away_completes_when_already_far_enough) {
    G1Harness harness;
    auto coward = harness.game().newCreature();
    auto enemy = harness.game().newCreature();
    coward->setPosition(glm::vec3(30.0f, 0.0f, 0.0f));
    auto action = harness.game().newAction<MoveAwayFromObject>(enemy, false, 20.0f);
    action->execute(action, *coward, 1.0f / 30.0f);
    EXPECT_TRUE(action->isCompleted());
}

TEST(GateG1Actions, random_walk_stays_near_its_anchor) {
    setRandomSeed(7);
    G1Harness harness;
    auto walker = harness.game().newCreature();
    walker->setPosition(glm::vec3(10.0f, 10.0f, 0.0f));
    // MERGE-NOTE(next/D): upstream's RandomWalkAction takes its home spot and exposes
    // no destination or radius; the walker's own position is checked instead.
    auto action = harness.game().newAction<RandomWalkAction>(walker->position());
    for (int i = 0; i < 20; ++i) {
        action->execute(action, *walker, 1.0f / 30.0f);
        EXPECT_EQ(glm::vec3(10.0f, 10.0f, 0.0f), action->home());
        float distance = glm::distance(glm::vec2(walker->position()), glm::vec2(10.0f, 10.0f));
        EXPECT_LE(distance, 10.0f);
    }
    // It keeps walking until something else is queued.
    EXPECT_FALSE(action->isCompleted());
}

TEST(GateG1Actions, random_walk_is_removed_by_any_new_command) {
    G1Harness harness;
    auto walker = harness.game().newCreature();
    walker->addAction(harness.game().newAction<RandomWalkAction>(walker->position()));
    ASSERT_EQ(1u, walker->actions().size());

    // A new random walk replaces the old one.
    walker->addAction(harness.game().newAction<RandomWalkAction>(walker->position()));
    ASSERT_EQ(1u, walker->actions().size());

    walker->addAction(harness.game().newAction<WaitAction>(1.0f));
    ASSERT_EQ(1u, walker->actions().size());
    EXPECT_EQ(ActionType::Wait, walker->actions().front()->type());
}

TEST(GateG1Actions, random_walk_draws_from_the_gameplay_stream) {
    auto destinations = [](uint32_t seed) {
        setRandomSeed(seed);
        G1Harness harness;
        auto walker = harness.game().newCreature();
        auto action = harness.game().newAction<RandomWalkAction>(walker->position());
        for (int i = 0; i < 30; ++i) {
            action->execute(action, *walker, 1.0f / 30.0f);
        }
        return walker->position();
    };
    EXPECT_EQ(destinations(3), destinations(3));
}

TEST(GateG1Actions, fake_cast_runs_its_timeline) {
    TestEngine &engine = testEngine();
    auto spell = std::make_shared<Spell>();
    spell->type = static_cast<SpellType>(9);
    spell->conjTime = 0.1f;
    spell->castTime = 0.2f;
    EXPECT_CALL(engine.gameModule().spells(), get(static_cast<SpellType>(9)))
        .Times(AnyNumber())
        .WillRepeatedly(Return(spell));

    G1Harness harness;
    auto area = harness.game().module()->area();
    auto jedi = harness.game().newCreature();
    auto trask = harness.game().newCreature();
    for (const auto &creature : {jedi, trask}) {
        creature->setPC(false);
        creature->setMaxHitPoints(10);
        creature->setCurrentHitPoints(10);
        area->add(creature);
    }
    trask->setPosition(glm::vec3(0.0f, 5.0f, 0.0f));
    int hitPoints = trask->currentHitPoints();

    // The script command schedules the fake cast on the creature's round.
    harness.callAs(jedi, "ActionCastFakeSpellAtObject",
                   {Variable::ofInt(9), Variable::ofObject(trask->id()), Variable::ofInt(0)});

    bool castRan = false;
    for (int i = 0; i < 180; ++i) {
        TestGameModule::advanceWorldTime(harness.game(), 1.0f / 30.0f);
        harness.game().combat().update(1.0f / 30.0f);
        for (const auto &action : jedi->actions()) {
            castRan = castRan || dyn_cast<CastSpellAtObjectAction>(action.get()) != nullptr;
        }
        if (auto current = jedi->getCurrentAction()) {
            castRan = castRan || dyn_cast<CastSpellAtObjectAction>(current.get()) != nullptr;
        }
        jedi->update(1.0f / 30.0f);
        trask->update(1.0f / 30.0f);
    }
    EXPECT_TRUE(castRan) << "the scheduled fake cast reached the caster's queue";
    // A fake cast shows the timeline and hurts no one.
    EXPECT_EQ(hitPoints, trask->currentHitPoints());
    Mock::VerifyAndClearExpectations(&engine.gameModule().spells());
}

TEST(GateG1Actions, fake_cast_of_an_unknown_spell_completes_at_once) {
    G1Harness harness;
    auto area = harness.game().module()->area();
    auto jedi = harness.game().newCreature();
    auto trask = harness.game().newCreature();
    for (const auto &creature : {jedi, trask}) {
        creature->setPC(false);
        creature->setMaxHitPoints(10);
        creature->setCurrentHitPoints(10);
        area->add(creature);
    }
    trask->setPosition(glm::vec3(0.0f, 5.0f, 0.0f));

    // spells.2da has no row for the power: the routine schedules nothing.
    harness.callAs(jedi, "ActionCastFakeSpellAtObject",
                   {Variable::ofInt(12345), Variable::ofObject(trask->id()), Variable::ofInt(0)});
    bool castRan = false;
    for (int i = 0; i < 60; ++i) {
        TestGameModule::advanceWorldTime(harness.game(), 1.0f / 30.0f);
        harness.game().combat().update(1.0f / 30.0f);
        for (const auto &action : jedi->actions()) {
            castRan = castRan || dyn_cast<CastSpellAtObjectAction>(action.get()) != nullptr;
        }
        jedi->update(1.0f / 30.0f);
        trask->update(1.0f / 30.0f);
    }
    EXPECT_FALSE(castRan);
    EXPECT_FALSE(jedi->isMovementRestricted());
}
