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

// Campaign batch C02: module and object events K1 data fills. The notes
// these pin are in eval/spec/c02_events.md.

#include <boost/json.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/action/closedoor.h"
#include "reone/game/action/opendoor.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/gui/conversation.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/encounter.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/script/routines.h"
#include "reone/resource/dialog.h"
#include "reone/resource/gff.h"
#include "reone/scene/node/camera.h"
#include "reone/script/executioncontext.h"
#include "reone/script/program.h"
#include "reone/system/clock.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {

constexpr int kLocalFirst = 50;
constexpr int kLocalSecond = 51;
constexpr int kLocalThird = 52;

// A probe script calls a no-argument routine and stores, on OBJECT_SELF,
// whether the result is the expected object (or the int result itself).
struct Observation {
    std::string routine;
    std::optional<uint32_t> equalsObject;
    int localIndex {0};
};

std::shared_ptr<script::ScriptProgram> probeProgram(
    const Routines &routines,
    const std::string &name,
    const std::vector<Observation> &observations) {
    auto program = std::make_shared<script::ScriptProgram>(name);
    int setLocalNumber = routines.getIndexByName("SetLocalNumber");
    for (const auto &observation : observations) {
        program->add(script::Instruction::newACTION(routines.getIndexByName(observation.routine), 0));
        if (observation.equalsObject) {
            program->add(script::Instruction::newCONSTO(static_cast<int>(*observation.equalsObject)));
            program->add(script::Instruction(script::InstructionType::EQUALOO));
        }
        program->add(script::Instruction::newCONSTI(observation.localIndex));
        program->add(script::Instruction::newCONSTO(static_cast<int>(script::kObjectSelf)));
        program->add(script::Instruction::newACTION(setLocalNumber, 3));
    }
    program->add(script::Instruction(script::InstructionType::RETN));
    return program;
}

// Script requests, in the order they were made, and per resref.
std::vector<std::string> &requestLog() {
    static std::vector<std::string> log;
    return log;
}

class C02Conversation : public Conversation {
public:
    C02Conversation(Game &game, ServicesView &services) :
        Conversation(game, services) {
    }

protected:
    void setReplyLines(std::vector<std::string> lines) override {}
    void setMessage(std::string message) override {}
    void setBarkText(std::string text, float duration, uint32_t speaker, bool ignoresDistance) override {}
};

// Upstream's temporary-death recovery samples the system clock: a clock the
// test steps.
class SteppedClock : public IClock {
public:
    void init() override {}
    uint32_t millis() const override { return _millis; }
    uint64_t micros() const override { return static_cast<uint64_t>(_millis) * 1000; }
    void advance(uint32_t milliseconds) { _millis += milliseconds; }

private:
    uint32_t _millis {0};
};

class C02EventsTest : public Test {
protected:
    void SetUp() override {
        requestLog().clear();
        _engine.init();
        auto &services = _engine.services();
        _system = std::make_unique<SystemServices>(_clock, services.system.threadPool);
        _services = std::make_unique<ServicesView>(services.game, services.movie, services.audio, services.graphics,
                                                   services.scene, services.gui, services.script, services.resource, *_system);
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), *_services, _console);
        TestGameModule::letConversationsSpeak(*_game);
        _game->initLocalServices();
        _routines = std::make_unique<Routines>(GameID::KotOR, _game.get(), &_engine.services());
        _routines->init();
        ON_CALL(_engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(_sceneGraph));
        _area = _game->newArea();
        TestGameModule::setActiveModuleArea(*_game, _area);
    }

    void countRequests(const std::string &resRef) {
        EXPECT_CALL(_engine.resourceModule().scripts(), get(resRef))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([](const std::string &key) {
                requestLog().push_back(key);
                return std::shared_ptr<script::ScriptProgram>();
            }));
    }

    void probe(const std::string &resRef, std::vector<Observation> observations) {
        auto program = probeProgram(*_routines, resRef, observations);
        EXPECT_CALL(_engine.resourceModule().scripts(), get(resRef))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([program](const std::string &key) {
                requestLog().push_back(key);
                return program;
            }));
    }

    int requests(const std::string &resRef) const {
        return static_cast<int>(std::count(requestLog().begin(), requestLog().end(), resRef));
    }

    std::shared_ptr<Creature> addCreature(const std::string &tag) {
        auto creature = _game->newCreature();
        creature->setTag(tag);
        _area->add(creature);
        return creature;
    }

    std::shared_ptr<Creature> addPartyMember(const std::string &tag, int npc) {
        auto creature = addCreature(tag);
        // Upstream creatures start as player characters, whose maximum is their level history: these fixtures
        // give NPC records (IsPC 0), so the base hit points count.
        creature->setPC(false);
        creature->setMaxHitPoints(10); // MERGE-NOTE(buildfix): upstream derives the maximum from the base
        creature->setCurrentHitPoints(10);
        if (npc != kNpcPlayer) {
            _game->party().addAvailableMember(npc, creature);
        }
        _game->party().addMember(npc, creature);
        if (npc == kNpcPlayer) {
            _game->party().setPlayer(creature);
        }
        return creature;
    }

    std::shared_ptr<Item> addItemTo(Object &owner, const std::string &tag) {
        auto item = _game->newItem();
        item->setTag(tag);
        owner.addItem(item);
        return item;
    }

    void loadModuleInfo(std::vector<Gff::Field> extra) {
        std::vector<Gff::Field> fields {Gff::Field::newResRef("Mod_Entry_Area", "entryarea")};
        for (auto &field : extra) {
            fields.push_back(std::move(field));
        }
        auto ifo = std::make_shared<Gff>(0xffffffff, std::move(fields));
        TestGameModule::loadModuleInfo(*_game->module(), "c02test", *ifo);
    }

    int invokeInt(const std::string &routine) {
        script::ExecutionContext ctx;
        return _routines->get(_routines->getIndexByName(routine)).invoke({}, ctx).intValue;
    }

    uint32_t invokeObject(const std::string &routine) {
        script::ExecutionContext ctx;
        return _routines->get(_routines->getIndexByName(routine)).invoke({}, ctx).objectId;
    }

    // Upstream: the downed get up once no hostile has seen the party for 5 s,
    // sampled every frame.
    void recoverFor(uint32_t milliseconds) {
        _game->updateTemporaryDeath();
        for (uint32_t elapsed = 0; elapsed < milliseconds; elapsed += 500) {
            _clock.advance(500);
            _game->updateTemporaryDeath();
        }
    }

    TestEngine _engine;
    SteppedClock _clock;
    std::unique_ptr<SystemServices> _system;
    std::unique_ptr<ServicesView> _services;
    StubConsole _console;
    NiceMock<scene::MockSceneGraph> _sceneGraph;
    std::unique_ptr<Game> _game;
    std::unique_ptr<Routines> _routines;
    std::shared_ptr<Area> _area;
};

// A square polygon of side 2 at the origin of its owner.
std::vector<std::shared_ptr<Gff>> squareGeometry(const char *x, const char *y, const char *z) {
    std::vector<std::shared_ptr<Gff>> points;
    for (auto [px, py] : std::vector<std::pair<float, float>> {{0, 0}, {2, 0}, {2, 2}, {0, 2}}) {
        points.push_back(Gff::Builder()
                             .field(Gff::Field::newFloat(x, px))
                             .field(Gff::Field::newFloat(y, py))
                             .field(Gff::Field::newFloat(z, 0.0f))
                             .build());
    }
    return points;
}

std::shared_ptr<Dialog> makeEndDialog() {
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = "c02_dialog";
    Dialog::EntryReplyLink start;
    start.index = 0;
    dialog->startEntries.push_back(start);
    dialog->entries.resize(2);
    dialog->replies.resize(2);
    dialog->entries[0].text = "first";
    dialog->entries[0].delay = 1;
    Dialog::EntryReplyLink reply0;
    reply0.index = 0;
    Dialog::EntryReplyLink reply1;
    reply1.index = 1;
    dialog->entries[0].replies = {reply0, reply1};
    dialog->replies[0].text = "go on";
    Dialog::EntryReplyLink toLast;
    toLast.index = 1;
    dialog->replies[0].entries.push_back(toLast);
    dialog->replies[1].text = "other";
    dialog->entries[1].text = "last";
    dialog->entries[1].delay = 1;
    return dialog;
}

} // namespace

// --- ifo:Mod_OnPlrDying, ifo:Mod_OnPlrDeath -------------------------------

// Upstream: a fallen party member lies downed (never dead) and signals the
// module on the event queue; Mod_OnPlrDeath runs at its delivery. K1 has no
// dying phase, so GetLastPlayerDying stays invalid.
TEST_F(C02EventsTest, player_death_signals_the_module_whose_death_script_runs_at_delivery) {
    loadModuleInfo({Gff::Field::newResRef("Mod_OnPlrDying", "c02_dying"),
                    Gff::Field::newResRef("Mod_OnPlrDeath", "c02_death")});
    auto module = _game->module();
    auto player = addPartyMember("player", kNpcPlayer);
    auto trask = addPartyMember("trask", 0);
    countRequests("k_hen_leadchng"); // the leader changes as the player falls
    countRequests("c02_dying");
    probe("c02_death", {{"GetLastPlayerDied", player->id(), kLocalSecond}});

    player->damage(100, nullptr);
    ASSERT_TRUE(player->isTemporarilyDead());
    EXPECT_FALSE(player->isDead());
    EXPECT_EQ(0, requests("c02_death"));

    module->dispatchDueSavedEvents();

    EXPECT_EQ(1, requests("c02_death"));
    EXPECT_EQ(0, requests("c02_dying"));
    // The script runs as the module.
    EXPECT_EQ(1, module->getLocalNumber(kLocalSecond));
    EXPECT_EQ(player->id(), invokeObject("GetLastPlayerDied"));
    EXPECT_EQ(script::kObjectInvalid, invokeObject("GetLastPlayerDying"));
}

TEST_F(C02EventsTest, player_death_is_not_raised_for_a_creature_outside_the_party) {
    loadModuleInfo({Gff::Field::newResRef("Mod_OnPlrDeath", "c02_death")});
    addPartyMember("player", kNpcPlayer);
    countRequests("c02_death");
    auto enemy = addCreature("enemy");

    enemy->damage(100, nullptr);
    _game->module()->updateEvents(0.0f);

    EXPECT_TRUE(enemy->isDead());
    EXPECT_EQ(0, requests("c02_death"));
    EXPECT_EQ(script::kObjectInvalid, invokeObject("GetLastPlayerDied"));
}

TEST_F(C02EventsTest, player_death_routines_report_invalid_before_any_death) {
    for (const char *name : {"GetLastPlayerDied", "GetLastPlayerDying", "GetLastRespawnButtonPresser",
                             "GetModuleItemAcquired", "GetModuleItemAcquiredFrom",
                             "GetModuleItemLost", "GetModuleItemLostBy"}) {
        EXPECT_EQ(script::kObjectInvalid, invokeObject(name)) << name;
    }
}

TEST_F(C02EventsTest, player_death_immortal_player_survives_zero_hit_points) {
    auto player = addPartyMember("player", kNpcPlayer);
    player->setImmortal(true);

    player->damage(100, nullptr);

    EXPECT_FALSE(player->isDead());
    EXPECT_EQ(0u, _game->module()->pendingModuleEventCount());
}

TEST_F(C02EventsTest, player_death_immortal_player_option_defaults_off) {
    EXPECT_FALSE(GameOptions().immortalPlayer);
}

// --- party death: leadership, recovery ------------------------------------

TEST_F(C02EventsTest, player_death_leader_falls_control_passes_to_a_standing_member) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto trask = addPartyMember("trask", 0);
    ASSERT_EQ(player, _game->party().getLeader());

    player->damage(100, nullptr);

    EXPECT_TRUE(player->isTemporarilyDead());
    EXPECT_EQ(trask, _game->party().getLeader());
}

// Upstream's recovery: once no hostile has seen a party member for 5 s.
TEST_F(C02EventsTest, player_death_fallen_member_gets_up_once_no_hostile_has_seen_the_party_for_five_seconds) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto trask = addPartyMember("trask", 0);

    trask->damage(100, nullptr);
    ASSERT_TRUE(trask->isTemporarilyDead());
    recoverFor(4000);
    EXPECT_TRUE(trask->isTemporarilyDead());
    recoverFor(2000); // the first recovery is refused until the creature is raiseable; the next succeeds

    EXPECT_FALSE(trask->isTemporarilyDead());
    EXPECT_EQ(1, trask->currentHitPoints());
}

TEST_F(C02EventsTest, player_death_fallen_member_stays_down_while_a_hostile_sees_the_party) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto trask = addPartyMember("trask", 0);
    auto enemy = addCreature("enemy"); // the reputes mock regards everyone outside the party as hostile

    enemy->setObjectSeen(player, true);

    trask->damage(100, nullptr);
    recoverFor(8000);
    EXPECT_TRUE(trask->isTemporarilyDead());

    enemy->setObjectSeen(player, false);
    recoverFor(6000);
    EXPECT_FALSE(trask->isTemporarilyDead());
}

// An enemy that is near but out of the fight (not in combat, not perceiving
// the party nor perceived by it: a dormant turret beyond a wall) does not keep
// a fallen member down (tar_m09aa, the elevator turrets).
TEST_F(C02EventsTest, player_death_fallen_member_gets_up_beside_an_unaware_enemy) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto trask = addPartyMember("trask", 0);
    auto enemy = addCreature("enemy");

    trask->damage(100, nullptr);
    recoverFor(6000);
    EXPECT_FALSE(trask->isTemporarilyDead());
    EXPECT_EQ(1, trask->currentHitPoints());
}

// Upstream's recovery asks only whether a hostile sees the party: a member
// left in combat with nothing to fight does not keep the fallen down
// (tar_m09aa: T3-M4 stayed in combat after the halls were cleared).
TEST_F(C02EventsTest, player_death_leftover_combat_does_not_keep_the_fallen_down) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto t3 = addPartyMember("t3m4", 7);
    t3->setCombatState(true);
    ASSERT_TRUE(t3->isInCombat());

    player->damage(100, nullptr);
    recoverFor(6000);

    EXPECT_FALSE(player->isTemporarilyDead());
    EXPECT_EQ(1, player->currentHitPoints());
}

// The dead pose follows the vitality, not only a raise: a downed member whose
// hit points come back above zero any other way (a rest, a level-up, a script)
// gets up. Left lying, the body keeps its dead clip, which is also what a
// co-op guest is shown of it.
TEST_F(C02EventsTest, player_death_downed_member_gets_up_when_its_vitality_returns_without_a_raise) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto trask = addPartyMember("trask", 0);

    player->damage(100, nullptr);
    ASSERT_TRUE(player->isTemporarilyDead());
    ASSERT_TRUE(player->liesDead());

    player->setCurrentHitPoints(5);

    EXPECT_FALSE(player->isTemporarilyDead());
    EXPECT_FALSE(player->isDead());
    EXPECT_FALSE(player->liesDead());
}

TEST_F(C02EventsTest, player_death_downed_member_stays_in_its_dead_pose_at_zero_or_less) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto trask = addPartyMember("trask", 0);

    trask->damage(100, nullptr);
    ASSERT_TRUE(trask->liesDead());

    trask->setCurrentHitPoints(-3);
    EXPECT_TRUE(trask->liesDead());
    trask->setCurrentHitPoints(0);
    EXPECT_TRUE(trask->liesDead());
}

// The existing rule stays: the raise at combat's end clears the pose.
TEST_F(C02EventsTest, player_death_recovered_member_no_longer_lies_in_its_dead_pose) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto trask = addPartyMember("trask", 0);

    trask->damage(100, nullptr);
    ASSERT_TRUE(trask->liesDead());
    recoverFor(6000);

    EXPECT_EQ(1, trask->currentHitPoints());
    EXPECT_FALSE(trask->liesDead());
}

// Review of #313: a creature outside the party is renamed "Remains" as it
// falls (kStrRefRemains) and a raise gives it back its name
// (applyResurrectionEffect). One whose vitality comes back without a raise
// got up still called "Remains".
TEST_F(C02EventsTest, a_non_party_creature_that_gets_up_takes_back_its_name) {
    loadModuleInfo({});
    addPartyMember("player", kNpcPlayer);
    ON_CALL(_engine.resourceModule().strings(), getText(_)).WillByDefault(Return(""));
    auto npc = addCreature("end_trask");
    npc->setPC(false);
    npc->setMaxHitPoints(10);
    npc->setCurrentHitPoints(10);
    npc->setName("Trask");

    npc->damage(100, nullptr);
    ASSERT_TRUE(npc->liesDead());
    ASSERT_NE(std::string("Trask"), npc->name()) << "named as remains as it fell";

    npc->setCurrentHitPoints(5);

    EXPECT_FALSE(npc->liesDead());
    EXPECT_EQ("Trask", npc->name());
}

// Review of #313: an immobile creature's missing legs come from its movement
// rate, not from a state effect (setMovementRate, RecomputedAIStateEffects at
// a load): getting up gave it the unrestricted mask and let a creature that
// never walks walk off.
TEST_F(C02EventsTest, an_immobile_creature_that_gets_up_stays_rooted) {
    loadModuleInfo({});
    addPartyMember("player", kNpcPlayer);
    ON_CALL(_engine.resourceModule().strings(), getText(_)).WillByDefault(Return(""));
    auto droid = addCreature("end_droid");
    droid->setPC(false);
    droid->setMaxHitPoints(10);
    droid->setCurrentHitPoints(10);
    droid->setWalkRate(1); // creaturespeed.2da's Immobile row
    ASSERT_FALSE(droid->canMove());

    droid->damage(100, nullptr);
    ASSERT_TRUE(droid->liesDead());
    droid->setCurrentHitPoints(5);

    EXPECT_FALSE(droid->liesDead());
    EXPECT_FALSE(droid->canMove()) << "up, but still without its legs";
}

// A hostile that sees a standing member keeps the fallen down too.
TEST_F(C02EventsTest, player_death_fallen_stay_down_while_a_hostile_sees_a_standing_member) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto t3 = addPartyMember("t3m4", 7);
    auto enemy = addCreature("enemy");
    enemy->setObjectSeen(t3, true);

    player->damage(100, nullptr);
    recoverFor(8000);

    EXPECT_TRUE(player->isTemporarilyDead());
}

TEST_F(C02EventsTest, recovery_diagnostics_belong_to_each_game_and_retire_with_its_session) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto companion = addPartyMember("companion", 0);
    auto enemy = addCreature("enemy");
    enemy->setObjectSeen(companion, true);
    player->damage(100, nullptr);
    recoverFor(8000);
    ASSERT_TRUE(player->isTemporarilyDead());
    auto heldBy = [](const Game &game) {
        return boost::json::parse(game.dumpStateJson(100.0f)).as_object().at("recoveryHeldBy");
    };
    ASSERT_EQ(enemy->id(), heldBy(*_game).to_number<uint32_t>());

    // Constructing another game must neither inherit the first game's blocker
    // nor erase it from the still-live first game.
    {
        Game other(GameID::KotOR, {}, _engine.options(), *_services, _console);
        EXPECT_TRUE(heldBy(other).is_null());
        EXPECT_EQ(enemy->id(), heldBy(*_game).to_number<uint32_t>());
    }
    EXPECT_EQ(enemy->id(), heldBy(*_game).to_number<uint32_t>());
    _game->retireActiveModuleRuntime();
    EXPECT_TRUE(heldBy(*_game).is_null());
    _game->resetGame();
    EXPECT_TRUE(heldBy(*_game).is_null());
}

// --- defeat, ifo:Mod_OnSpawnBtnDn, EndGame --------------------------------

// Upstream's death sequence replaced our fade and respawn press. With a
// co-op host's defeat handler installed, a party wipe goes to the session.
TEST_F(C02EventsTest, defeat_every_member_down_reports_the_wipe_to_the_coop_host) {
    loadModuleInfo({});
    auto player = addPartyMember("player", kNpcPlayer);
    auto trask = addPartyMember("trask", 0);
    _game->setPartyDefeatHandler([] {});

    player->damage(100, nullptr);
    _game->updateTemporaryDeath();
    EXPECT_FALSE(_game->partyDefeatPending()) << "one member still stands";

    trask->damage(100, nullptr);
    _game->updateTemporaryDeath();
    EXPECT_TRUE(_game->partyDefeatPending());
}

// T4: retired C02EventsTest.defeat_is_cancelled_when_somebody_stands_up_again: our defeat fade (Module::defeatState) is gone; upstream's death sequence (Game::updateTemporaryDeath, runDeathSequence) replaced it; the co-op wipe report is covered by C02EventsTest.defeat_every_member_down_reports_the_wipe_to_the_coop_host

// T5: retired C02EventsTest.end_game_routine_requests_the_end_for_the_next_tick: EndGame calls upstream's Game::endGame (private _endGamePending, no accessor); our Game::endGameRequested flag had no setter left and is removed

// --- ifo:Mod_OnAcquirItem, ifo:Mod_OnUnAqreItem ---------------------------

TEST_F(C02EventsTest, acquire_item_given_to_a_party_member_records_item_and_source) {
    loadModuleInfo({Gff::Field::newResRef("Mod_OnAcquirItem", "c02_acquire")});
    auto module = _game->module();
    auto player = addPartyMember("player", kNpcPlayer);
    auto giver = addCreature("giver");
    auto item = addItemTo(*giver, "ptar_sitharmor");
    probe("c02_acquire", {{"GetModuleItemAcquired", item->id(), kLocalFirst},
                          {"GetModuleItemAcquiredFrom", giver->id(), kLocalSecond}});

    ASSERT_TRUE(transferItemAndSignalDisturbed(*_game, item, *player, giver->id()));
    EXPECT_EQ(0, requests("c02_acquire"));
    module->updateEvents(0.0f);

    EXPECT_EQ(1, requests("c02_acquire"));
    EXPECT_EQ(1, module->getLocalNumber(kLocalFirst));
    EXPECT_EQ(1, module->getLocalNumber(kLocalSecond));
}

TEST_F(C02EventsTest, acquire_item_taken_from_a_container_reports_the_container) {
    loadModuleInfo({Gff::Field::newResRef("Mod_OnAcquirItem", "c02_acquire")});
    auto module = _game->module();
    auto player = addPartyMember("player", kNpcPlayer);
    auto locker = _game->newPlaceable();
    _area->add(locker);
    auto first = addItemTo(*locker, "first");
    auto second = addItemTo(*locker, "second");
    first->setDropable(true);
    second->setDropable(true);
    countRequests("c02_acquire");

    locker->moveDropableItemsTo(*player);
    module->updateEvents(0.0f);

    // One event per item.
    EXPECT_EQ(2, requests("c02_acquire"));
    EXPECT_EQ(second->id(), invokeObject("GetModuleItemAcquired"));
    EXPECT_EQ(locker->id(), invokeObject("GetModuleItemAcquiredFrom"));
}

TEST_F(C02EventsTest, acquire_item_created_on_a_party_member_has_no_source) {
    loadModuleInfo({Gff::Field::newResRef("Mod_OnAcquirItem", "c02_acquire")});
    auto player = addPartyMember("player", kNpcPlayer);
    auto item = addItemTo(*player, "g_i_progspike01");
    countRequests("c02_acquire");

    raisePartyItemEvents(*_game, item->tag(), item, nullptr, player.get());
    _game->module()->updateEvents(0.0f);

    EXPECT_EQ(1, requests("c02_acquire"));
    EXPECT_EQ(item->id(), invokeObject("GetModuleItemAcquired"));
    EXPECT_EQ(script::kObjectInvalid, invokeObject("GetModuleItemAcquiredFrom"));
}

TEST_F(C02EventsTest, acquire_item_moves_outside_or_within_the_party_raise_nothing) {
    loadModuleInfo({Gff::Field::newResRef("Mod_OnAcquirItem", "c02_acquire"),
                    Gff::Field::newResRef("Mod_OnUnAqreItem", "c02_lose")});
    auto player = addPartyMember("player", kNpcPlayer);
    auto trask = addPartyMember("trask", 0);
    auto a = addCreature("a");
    auto b = addCreature("b");
    auto item = addItemTo(*a, "thing");
    auto own = addItemTo(*player, "own");
    countRequests("c02_acquire");
    countRequests("c02_lose");

    ASSERT_TRUE(transferItemAndSignalDisturbed(*_game, item, *b, a->id()));
    ASSERT_TRUE(transferItemAndSignalDisturbed(*_game, own, *trask, player->id()));
    _game->module()->updateEvents(0.0f);

    EXPECT_EQ(0, requests("c02_acquire"));
    EXPECT_EQ(0, requests("c02_lose"));
}

TEST_F(C02EventsTest, lose_item_given_away_by_a_party_member_records_item_and_loser) {
    loadModuleInfo({Gff::Field::newResRef("Mod_OnUnAqreItem", "c02_lose")});
    auto module = _game->module();
    auto player = addPartyMember("player", kNpcPlayer);
    auto npc = addCreature("npc");
    auto item = addItemTo(*player, "k_computer_spike");
    probe("c02_lose", {{"GetModuleItemLost", item->id(), kLocalFirst},
                       {"GetModuleItemLostBy", player->id(), kLocalSecond}});

    ASSERT_TRUE(transferItemAndSignalDisturbed(*_game, item, *npc, player->id()));
    module->updateEvents(0.0f);

    EXPECT_EQ(1, requests("c02_lose"));
    EXPECT_EQ(1, module->getLocalNumber(kLocalFirst));
    EXPECT_EQ(1, module->getLocalNumber(kLocalSecond));
}

// --- ifo:Mod_OnClientEntr, ifo:Mod_OnClientLeav ---------------------------

TEST_F(C02EventsTest, client_enter_runs_as_the_module_with_the_entering_leader) {
    loadModuleInfo({Gff::Field::newResRef("Mod_OnClientEntr", "c02_enter")});
    auto module = _game->module();
    auto player = addPartyMember("player", kNpcPlayer);
    probe("c02_enter", {{"GetEnteringObject", player->id(), kLocalFirst}});

    module->runOnClientEnterScript(*player);

    EXPECT_EQ(1, requests("c02_enter"));
    EXPECT_EQ(1, module->getLocalNumber(kLocalFirst));
}

TEST_F(C02EventsTest, client_leave_runs_as_the_module_with_the_exiting_leader) {
    loadModuleInfo({Gff::Field::newResRef("Mod_OnClientLeav", "c02_leave")});
    auto module = _game->module();
    auto player = addPartyMember("player", kNpcPlayer);
    probe("c02_leave", {{"GetExitingObject", player->id(), kLocalFirst}});

    module->runOnClientLeaveScript(*player);

    EXPECT_EQ(1, requests("c02_leave"));
    EXPECT_EQ(1, module->getLocalNumber(kLocalFirst));
}

// --- ifo:Mod_OnHeartbeat ---------------------------------------------------

// Upstream: Module::update runs the heartbeat on the module's turn (it
// alternates with the area's) once six seconds of world time have passed.
TEST_F(C02EventsTest, module_heartbeat_runs_every_six_seconds_of_world_time) {
    loadModuleInfo({Gff::Field::newResRef("Mod_OnHeartbeat", "c02_heartbeat")});
    auto module = _game->module();
    // The module updates its player before the area and heartbeat.
    ON_CALL(_sceneGraph, newCamera()).WillByDefault(Invoke([this]() {
        return std::make_shared<scene::CameraSceneNode>(
            _sceneGraph, _services->graphics, _services->audio, _services->resource);
    }));
    _area->initCameras(glm::vec3(0.0f), 0.0f);
    TestGameModule::loadModulePlayer(*module);
    countRequests("c02_heartbeat");

    auto tick = [&](float seconds) {
        TestGameModule::advanceWorldTime(*_game, seconds);
        module->update(0.0f);
        module->update(0.0f);
    };

    tick(6.1f); // The first due heartbeat starts the clock.
    EXPECT_EQ(0, requests("c02_heartbeat"));
    tick(5.0f);
    EXPECT_EQ(0, requests("c02_heartbeat"));
    tick(1.2f);
    EXPECT_EQ(1, requests("c02_heartbeat"));
    tick(5.0f);
    EXPECT_EQ(1, requests("c02_heartbeat"));
    tick(1.2f);
    EXPECT_EQ(2, requests("c02_heartbeat"));
}

// --- utp:OnClosed -----------------------------------------------------------

// Upstream queues the close as an event; its script runs at the delivery.
TEST_F(C02EventsTest, placeable_closed_runs_at_the_event_delivery_with_the_closer) {
    auto player = addPartyMember("player", kNpcPlayer);
    // utp:OnClosed
    auto locker = _game->newPlaceable();
    locker->setOnClosed("c02_closed");
    _area->add(locker);
    probe("c02_closed", {{"GetLastClosedBy", player->id(), kLocalFirst}});

    locker->signalClosed(player->id());
    EXPECT_FALSE(locker->isOpen());
    EXPECT_EQ(0, requests("c02_closed"));

    _game->module()->dispatchDueSavedEvents();

    EXPECT_EQ(1, requests("c02_closed"));
    EXPECT_EQ(1, locker->getLocalNumber(kLocalFirst));
}

// A placeable keeps its last user: a conversation its OnUsed starts tests
// GetLastUsedBy in its conditions (Kashyyyk's swoop, kas25_bike_conv E1->R1
// k_pkas_check2: GetItemPossessedBy(GetLastUsedBy(), "kas25_datapad")).
TEST_F(C02EventsTest, placeable_reports_its_last_user_after_the_use_script) {
    auto player = addPartyMember("player", kNpcPlayer);
    auto swoop = _game->newPlaceable();
    _area->add(swoop);
    EXPECT_EQ(script::kObjectInvalid, swoop->lastUsedBy());

    swoop->runOnUsed(player);
    probe("c02_after_use", {{"GetLastUsedBy", player->id(), kLocalFirst}});
    _game->scriptRunner().run("c02_after_use", {{script::ArgKind::Caller, script::Variable::ofObject(swoop->id())}});

    EXPECT_EQ(player->id(), swoop->lastUsedBy());
    EXPECT_EQ(1, requests("c02_after_use"));
    EXPECT_EQ(1, swoop->getLocalNumber(kLocalFirst));
}

// The door stands in the area (upstream's door actions need it there).
TEST_F(C02EventsTest, door_closed_by_the_close_action_reports_the_closer) {
    auto npc = addCreature("npc");
    auto door = _game->newDoor();
    _area->add(door);
    door->setOnClosed("c02_door_closed");
    door->open();
    ASSERT_TRUE(door->isOpen());
    probe("c02_door_closed", {{"GetLastClosedBy", npc->id(), kLocalFirst}});
    npc->setPosition(door->position());

    auto action = _game->newAction<CloseDoorAction>(door);
    action->execute(action, *npc, 0.0f);

    EXPECT_EQ(1, requests("c02_door_closed"));
    EXPECT_EQ(1, door->getLocalNumber(kLocalFirst));
}

// --- utp:OnMeleeAttacked ----------------------------------------------------

TEST_F(C02EventsTest, placeable_melee_attacked_reports_the_attacker) {
    auto attacker = addCreature("attacker");
    auto target = _game->newPlaceable();
    target->setOnMeleeAttacked("c02_attacked"); // utp:OnMeleeAttacked
    probe("c02_attacked", {{"GetLastAttacker", attacker->id(), kLocalFirst}});

    target->runMeleeAttackedScript(attacker->id());

    EXPECT_EQ(1, requests("c02_attacked"));
    EXPECT_EQ(1, target->getLocalNumber(kLocalFirst));
}

// --- utp:OnEndDialogue ------------------------------------------------------

TEST_F(C02EventsTest, placeable_end_dialogue_every_placeable_hears_a_normal_end) {
    auto player = addPartyMember("player", kNpcPlayer);
    auto terminal = _game->newPlaceable();
    terminal->setOnEndDialogue("c02_enddlg"); // utp:OnEndDialogue
    _area->add(terminal);
    countRequests("c02_enddlg");
    countRequests(""); // the conversation's blank script slots

    C02Conversation conversation(*_game, *_services);
    conversation.start(makeEndDialog(), terminal);
    ASSERT_TRUE(conversation.isRunning());
    conversation.updateSimulation(2.0f);
    ASSERT_TRUE(conversation.pickReplyAtRow(0));
    conversation.updateSimulation(2.0f);
    ASSERT_FALSE(conversation.isRunning());

    // Upstream runs it at the end or with the queued events; once either way.
    _game->module()->dispatchDueSavedEvents();
    terminal->update(0.0f);
    EXPECT_EQ(1, requests("c02_enddlg"));
}

// --- ute:OnEntered ------------------------------------------------------------

// Upstream: the creature tells the encounter it entered or left (occupancy is
// the creature's), and the signal is delivered with the queued events.
TEST_F(C02EventsTest, encounter_entered_fires_once_per_entry_even_when_inactive) {
    auto player = addPartyMember("player", kNpcPlayer);
    auto encounter = _game->newEncounter();
    auto gff = Gff::Builder()
                   .field(Gff::Field::newResRef("OnEntered", "c02_enc_enter"))
                   .field(Gff::Field::newResRef("OnExit", "c02_enc_exit"))
                   .field(Gff::Field::newByte("Active", 0))
                   .field(Gff::Field::newByte("PlayerOnly", 1))
                   .field(Gff::Field::newFloat("XPosition", 10.0f))
                   .field(Gff::Field::newFloat("YPosition", 10.0f))
                   .field(Gff::Field::newList("Geometry", squareGeometry("X", "Y", "Z")))
                   .build();
    encounter->deserialize(*gff, SerializedIdentityContext::templateResource());
    _area->add(encounter);
    probe("c02_enc_enter", {{"GetEnteringObject", player->id(), kLocalFirst}});
    countRequests("c02_enc_exit");
    auto move = [&](glm::vec3 position) {
        player->setPosition(position);
        encounter->updateOccupancy(player, true);
        _game->module()->dispatchDueSavedEvents();
    };

    move(glm::vec3(0.0f));
    EXPECT_EQ(0, requests("c02_enc_enter"));

    move(glm::vec3(11.0f, 11.0f, 0.0f));
    move(glm::vec3(11.0f, 11.0f, 0.0f));
    EXPECT_EQ(1, requests("c02_enc_enter"));
    EXPECT_EQ(1, encounter->getLocalNumber(kLocalFirst));
    EXPECT_TRUE(encounter->isOccupant(player->id()));

    move(glm::vec3(20.0f, 20.0f, 0.0f));
    EXPECT_EQ(1, requests("c02_enc_exit"));
}

TEST_F(C02EventsTest, encounter_entered_player_only_ignores_other_creatures) {
    auto npc = addCreature("npc");
    auto encounter = _game->newEncounter();
    auto gff = Gff::Builder()
                   .field(Gff::Field::newResRef("OnEntered", "c02_enc_enter"))
                   .field(Gff::Field::newByte("PlayerOnly", 1))
                   .field(Gff::Field::newList("Geometry", squareGeometry("X", "Y", "Z")))
                   .build();
    encounter->deserialize(*gff, SerializedIdentityContext::templateResource());
    _area->add(encounter);
    countRequests("c02_enc_enter");

    npc->setPosition(glm::vec3(1.0f, 1.0f, 0.0f));
    encounter->update(0.0f);

    EXPECT_EQ(0, requests("c02_enc_enter"));
}

// --- utd:OnClick, utt:OnClick ---------------------------------------------

// The door stands in the area (upstream's door actions need it there).
// A party member's open reaching the door clicks it: utd:OnClick runs at once,
// before the lock is tried; a door still locked then fails to open, raised at
// the event delivery.
TEST_F(C02EventsTest, door_open_action_on_a_locked_door_runs_the_click_then_the_fail_script) {
    auto player = addPartyMember("player", kNpcPlayer);
    auto door = _game->newDoor();
    _area->add(door);
    door->setOnClick("c02_door_click"); // utd:OnClick
    door->setOnFailToOpen("c02_door_fail");
    door->setLocked(true);
    probe("c02_door_click", {{"GetClickingObject", player->id(), kLocalFirst}});
    countRequests("c02_door_fail");
    player->setPosition(door->position());

    auto action = _game->newAction<OpenDoorAction>(door);
    action->execute(action, *player, 0.0f);
    EXPECT_EQ(1, requests("c02_door_click"));
    EXPECT_EQ(1, door->getLocalNumber(kLocalFirst));
    EXPECT_EQ(0, requests("c02_door_fail"));
    _game->module()->dispatchDueSavedEvents();

    EXPECT_EQ(1, requests("c02_door_fail"));
    EXPECT_EQ(1, requests("c02_door_click"));
    EXPECT_TRUE(door->isLocked());
    EXPECT_EQ(DoorState::Closed, door->actionState());
}

// A click script that unlocks the door lets the same open go through: one
// click opens it.
TEST_F(C02EventsTest, door_whose_click_script_unlocks_it_opens_in_one_click) {
    auto player = addPartyMember("player", kNpcPlayer);
    auto door = _game->newDoor();
    _area->add(door);
    door->setOnClick("c02_door_unlock"); // utd:OnClick
    door->setOnFailToOpen("c02_door_fail");
    door->setLocked(true);
    auto unlock = std::make_shared<script::ScriptProgram>("c02_door_unlock");
    unlock->add(script::Instruction::newCONSTI(0));
    unlock->add(script::Instruction::newCONSTO(static_cast<int>(script::kObjectSelf)));
    unlock->add(script::Instruction::newACTION(_routines->getIndexByName("SetLocked"), 2));
    unlock->add(script::Instruction(script::InstructionType::RETN));
    EXPECT_CALL(_engine.resourceModule().scripts(), get("c02_door_unlock"))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([unlock](const std::string &key) {
            requestLog().push_back(key);
            return unlock;
        }));
    countRequests("c02_door_fail");
    player->setPosition(door->position());

    auto action = _game->newAction<OpenDoorAction>(door);
    action->execute(action, *player, 0.0f);
    _game->module()->dispatchDueSavedEvents();

    EXPECT_EQ(1, requests("c02_door_unlock"));
    EXPECT_FALSE(door->isLocked());
    EXPECT_NE(DoorState::Closed, door->actionState());
    EXPECT_EQ(0, requests("c02_door_fail"));
}

// The door stands in the area (upstream's door actions need it there).
TEST_F(C02EventsTest, door_click_is_not_run_for_a_creature_outside_the_party) {
    addPartyMember("player", kNpcPlayer);
    auto npc = addCreature("npc");
    auto door = _game->newDoor();
    _area->add(door);
    door->setOnClick("c02_door_click");
    countRequests("c02_door_click");
    npc->setPosition(door->position());

    auto action = _game->newAction<OpenDoorAction>(door);
    action->execute(action, *npc, 0.0f);

    EXPECT_EQ(0, requests("c02_door_click"));
}

TEST_F(C02EventsTest, trigger_click_is_loaded_and_runs_with_the_clicking_leader) {
    auto player = addPartyMember("player", kNpcPlayer);
    auto trigger = _game->newTrigger();
    auto gff = Gff::Builder()
                   .field(Gff::Field::newResRef("OnClick", "c02_trigger_click"))
                   .field(Gff::Field::newResRef("LinkedToModule", "danm14ac"))
                   .build();
    trigger->deserialize(*gff, SerializedIdentityContext::templateResource());
    ASSERT_TRUE(trigger->hasClickScript());
    probe("c02_trigger_click", {{"GetClickingObject", player->id(), kLocalFirst}});

    trigger->runClickScript(player->id());

    EXPECT_EQ(1, requests("c02_trigger_click"));
    EXPECT_EQ(1, trigger->getLocalNumber(kLocalFirst));
}

// --- utc:ScriptRested -------------------------------------------------------

// tar_m03ad k_ptar_puzzlebox reads GetLocked(OBJECT_SELF) on the puzzle box,
// and k_ptar_openbox / tar03_holo* lock and unlock placeables: SetLocked and
// GetLocked take a door or a placeable.
TEST_F(C02EventsTest, set_and_get_locked_work_on_placeables) {
    auto box = _game->newPlaceable();
    box->setHasInventory(true);
    _area->add(box);
    script::ExecutionContext ctx;
    auto &setLocked = _routines->get(_routines->getIndexByName("SetLocked"));
    auto &getLocked = _routines->get(_routines->getIndexByName("GetLocked"));

    setLocked.invoke({script::Variable::ofObject(box->id()), script::Variable::ofInt(1)}, ctx);
    EXPECT_TRUE(box->isLocked());
    EXPECT_EQ(1, getLocked.invoke({script::Variable::ofObject(box->id())}, ctx).intValue);

    setLocked.invoke({script::Variable::ofObject(box->id()), script::Variable::ofInt(0)}, ctx);
    EXPECT_FALSE(box->isLocked());
    EXPECT_EQ(0, getLocked.invoke({script::Variable::ofObject(box->id())}, ctx).intValue);
}
