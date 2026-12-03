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

// Gameplay data K1 ships that the engine now reads, second part (campaign
// batch C11b, eval/spec/c11_data.md).

#include <algorithm>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"

#include "reone/game/action/useskill.h"
#include "reone/game/animationutil.h"
#include "reone/game/attack.h"
#include "reone/game/combattables.h"
#include "reone/game/creaturestates.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/skill.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/game/effect/stunned.h"
#include "reone/game/gameclock.h"
#include "reone/game/object/placeable.h"
#include "reone/game/presentationpointer.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/script/routines.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/scene/node/dummy.h"
#include "reone/scene/node/model.h"
#include "reone/scene/collision.h"
#include "reone/scene/node/trigger.h"
#include "reone/script/executioncontext.h"
#include "reone/script/program.h"
#include "reone/script/routine.h"
#include "reone/script/variable.h"
#include "reone/system/randomutil.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace reone::scene;
using namespace reone::script;
using namespace testing;

namespace {

constexpr int kNpcPlayer = -1;
constexpr int kLocalFirst = 21;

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

// The first rows of K1's traps.2da that the tests use.
std::shared_ptr<TwoDA> makeK1Traps() {
    std::vector<std::vector<std::string>> rows;
    for (int i = 0; i < 12; ++i) {
        rows.push_back({"TRAP_" + std::to_string(i), "k_trp_generic", "15", "20", "20", "1278",
                        "g_i_trapkit00" + std::to_string(i % 10), "", "1278", "v_mnfrag", "cb_gr_fragment"});
    }
    // Row 3, the minor fragmentation mine, as K1 ships it.
    rows[3] = {"TRAP_FRAGMENTATION_MINE_MINOR", "k_trp_generic", "15", "20", "20", "1281",
               "g_i_trapkit004", "", "1281", "v_mnfrag", "cb_gr_fragment"};
    return makeTable(
        {"label", "trapscript", "setdc", "detectdcmod", "disarmdcmod", "trapname", "resref",
         "iconresref", "name", "model", "explosionsound"},
        rows);
}

// A script that stores (routine result == expected) in a local number of the caller.
std::shared_ptr<ScriptProgram> probeProgram(
    const Routines &routines, const std::string &name,
    const std::string &routine, uint32_t expected, int localIndex) {
    auto program = std::make_shared<ScriptProgram>(name);
    program->add(Instruction::newACTION(routines.getIndexByName(routine), 0));
    program->add(Instruction::newCONSTO(static_cast<int>(expected)));
    program->add(Instruction(InstructionType::EQUALOO));
    program->add(Instruction::newCONSTI(localIndex));
    program->add(Instruction::newCONSTO(static_cast<int>(kObjectSelf)));
    program->add(Instruction::newACTION(routines.getIndexByName("SetLocalNumber"), 3));
    program->add(Instruction(InstructionType::RETN));
    return program;
}

class C11bTraps : public Test {
protected:
    void SetUp() override {
        _requests.clear();
        _engine.init();
        // T4: upstream reads traps.2da once, when the game's tables load
        // (Game::initTables), so the rows are served before that.
        EXPECT_CALL(_engine.resourceModule().twoDas(), get("traps"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeK1Traps()));
        std::vector<std::vector<std::string>> baseItems(60, {"0x00002", "i_generic", "99"});
        EXPECT_CALL(_engine.resourceModule().twoDas(), get("baseitems"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeTable({"equipableslots", "itemclass", "stacking"}, baseItems)));
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        _game->initLocalServices();
        // Game::initTables also reads the key bindings.
        for (const char *table : {"keymap", "bindablekeys"}) {
            ON_CALL(_engine.resourceModule().twoDas(), get(std::string(table))).WillByDefault(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
        }
        TestGameModule::initTables(*_game);
        _routines = std::make_unique<Routines>(GameID::KotOR, _game.get(), &_engine.services());
        _routines->init();
        _engine.gameOptions().clientDifficulty = 1;

        ON_CALL(_engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(_sceneGraph));
        // Real trigger shapes, so creatures walking in are detected.
        ON_CALL(_sceneGraph, newTrigger(_)).WillByDefault(Invoke([this](std::vector<glm::vec3> geometry) {
            return std::make_shared<TriggerSceneNode>(
                std::move(geometry), _sceneGraph, _engine.services().graphics,
                _engine.services().audio, _engine.services().resource);
        }));
        // T4: upstream shows every trap trigger's traps.2da model.
        _trapModel = std::make_shared<graphics::Model>(
            "v_mnfrag", 0,
            std::make_shared<graphics::ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr),
            std::vector<std::shared_ptr<graphics::Animation>> {}, "", 1.0f);
        _trapModel->init();
        EXPECT_CALL(_engine.resourceModule().models(), get(_)).Times(AnyNumber());
        ON_CALL(_engine.resourceModule().models(), get("v_mnfrag")).WillByDefault(Return(_trapModel));
        ON_CALL(_sceneGraph, newModel(_, _)).WillByDefault(Invoke([this](std::shared_ptr<graphics::Model> model, ModelUsage usage) {
            auto node = std::make_shared<ModelSceneNode>(
                model, usage, _sceneGraph, _engine.services().graphics,
                _engine.services().audio, _engine.services().resource);
            node->init();
            _sceneNodes.push_back(node);
            return node;
        }));
        // A real graph owns the nodes it makes and a model keeps only raw
        // pointers to its children, so the test keeps them alive.
        ON_CALL(_sceneGraph, newDummy(_)).WillByDefault(Invoke([this](graphics::ModelNode &modelNode) {
            auto node = std::make_shared<DummySceneNode>(
                modelNode, _sceneGraph, _engine.services().graphics,
                _engine.services().audio, _engine.services().resource);
            _sceneNodes.push_back(node);
            return node;
        }));
        ON_CALL(_sceneGraph, testElevation(_, _)).WillByDefault(Invoke([](const glm::vec3 &position, Collision &collision) {
            collision.intersection = glm::vec3(position.x, position.y, 0.0f);
            collision.user = nullptr;
            return true;
        }));
        ON_CALL(_sceneGraph, testWalk(_, _, _, _)).WillByDefault(Return(false));
        // Every faction a test names is an NPC faction of the reputation
        // table, so standings are read from getReputation.
        IReputes::State factions;
        factions.factions.resize(32);
        ON_CALL(reputes(), state()).WillByDefault(Return(factions));
        // Every skill has a row (upstream gives a skill without one no rank).
        ON_CALL(static_cast<MockSkills &>(_engine.services().game.skills), get(_))
            .WillByDefault(Return(std::make_shared<Skill>()));
        // Scripts a test does not count load as nothing.
        EXPECT_CALL(_engine.resourceModule().scripts(), get(_)).Times(AnyNumber());
        // Hostile unless both sides share the player's faction.
        EXPECT_CALL(reputes(), getReputation(_, _))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([](Faction source, Faction target) {
                return source == target ? 100 : 0;
            }));

        _area = _game->newArea();
        TestGameModule::setActiveModuleArea(*_game, _area);
    }

    void TearDown() override {
        Mock::VerifyAndClearExpectations(&_engine.resourceModule().twoDas());
        _engine.resourceModule().twoDas().allowAnyLookup();
    }

    MockReputes &reputes() {
        return static_cast<MockReputes &>(_engine.services().game.reputes);
    }

    void countRequests(const std::string &resRef) {
        EXPECT_CALL(_engine.resourceModule().scripts(), get(resRef))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const std::string &key) {
                _requests.push_back(key);
                return std::shared_ptr<ScriptProgram>();
            }));
    }

    void probe(const std::string &resRef, const std::string &routine, uint32_t expected) {
        auto program = probeProgram(*_routines, resRef, routine, expected, kLocalFirst);
        EXPECT_CALL(_engine.resourceModule().scripts(), get(resRef))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this, program](const std::string &key) {
                _requests.push_back(key);
                return program;
            }));
    }

    int requests(const std::string &resRef) const {
        return static_cast<int>(std::count(_requests.begin(), _requests.end(), resRef));
    }

    std::shared_ptr<Creature> addCreature(const std::string &tag, Faction faction, glm::vec3 position = glm::vec3(0.0f)) {
        auto creature = _game->newCreature();
        creature->setTag(tag);
        creature->setFaction(faction);
        creature->setPosition(position);
        creature->setMaxHitPoints(20);
        creature->setCurrentHitPoints(20);
        // Abilities of 10: skill ranks carry no ability modifier.
        for (int ability = 0; ability <= static_cast<int>(Ability::Charisma); ++ability) {
            creature->attributes().setAbilityScore(static_cast<Ability>(ability), 10);
        }
        _area->add(creature);
        return creature;
    }

    std::shared_ptr<Creature> addPlayer(glm::vec3 position = glm::vec3(0.0f)) {
        auto player = addCreature("player", Faction::Player, position);
        _game->party().addMember(kNpcPlayer, player);
        _game->party().setPlayer(player);
        return player;
    }

    // A K1 trap trigger: a 2 × 2 m square at the origin, UTT fields as
    // g_t_trap004 (a minor fragmentation mine) has them, DCs 20/20.
    std::shared_ptr<Trigger> addTrap(std::vector<Gff::Field> extra = {}) {
        std::vector<Gff::Field> fields {
            Gff::Field::newInt("Type", 2),
            Gff::Field::newByte("TrapFlag", 1),
            Gff::Field::newByte("TrapType", 3),
            Gff::Field::newByte("TrapDetectable", 1),
            Gff::Field::newByte("TrapDetectDC", 20),
            Gff::Field::newByte("TrapDisarmable", 1),
            Gff::Field::newByte("DisarmDC", 20),
            Gff::Field::newByte("TrapOneShot", 1),
            Gff::Field::newDword("Faction", static_cast<uint32_t>(Faction::Trap))};
        // A test's field replaces the default of the same name.
        for (auto &field : extra) {
            fields.erase(std::remove_if(fields.begin(), fields.end(), [&field](const Gff::Field &existing) {
                             return existing.label == field.label;
                         }),
                         fields.end());
            fields.push_back(std::move(field));
        }
        auto builder = Gff::Builder();
        for (auto &field : fields) {
            builder.field(std::move(field));
        }
        std::vector<std::shared_ptr<Gff>> points;
        for (auto point : {glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(1.0f, 1.0f), glm::vec2(-1.0f, 1.0f)}) {
            points.push_back(Gff::Builder().type(3)
                                 .field(Gff::Field::newFloat("PointX", point.x))
                                 .field(Gff::Field::newFloat("PointY", point.y))
                                 .field(Gff::Field::newFloat("PointZ", 0.0f))
                                 .build());
        }
        builder.field(Gff::Field::newList("Geometry", std::move(points)));
        auto gff = builder.build();
        auto trap = _game->newTrigger();
        trap->deserialize(*gff, SerializedIdentityContext::templateResource());
        _area->add(trap);
        return trap;
    }

    std::shared_ptr<Item> addMine(Object &owner, int trapRow, int stack = 2) {
        std::vector<std::shared_ptr<Gff>> properties {
            Gff::Builder().type(0)
                .field(Gff::Field::newWord("PropertyName", 46)) // iprp Trap
                .field(Gff::Field::newWord("Subtype", trapRow))
                .build()};
        auto gff = Gff::Builder()
                       .field(Gff::Field::newCExoString("Tag", "g_i_trapkit004"))
                       .field(Gff::Field::newInt("BaseItem", 0))
                       .field(Gff::Field::newWord("StackSize", stack))
                       .field(Gff::Field::newList("PropertiesList", std::move(properties)))
                       .build();
        auto item = _game->newItem();
        item->deserialize(*gff, SerializedIdentityContext::templateResource());
        owner.addItem(item);
        return item;
    }

    Variable call(const std::string &name, std::vector<Variable> args, std::shared_ptr<Object> caller = nullptr) {
        Routine &routine = _routines->get(_routines->getIndexByName(name));
        ExecutionContext execution;
        execution.routines = _routines.get();
        if (caller) {
            execution.args.push_back(Argument(ArgKind::Caller, Variable::ofObject(caller->id())));
        }
        return routine.invoke(args, execution);
    }

    // Demolitions work on a trap until the action is done (it walks up, works
    // 4.5 s, then resolves).
    void runSkill(Creature &actor, const std::shared_ptr<Trigger> &trap, int subSkill = 0) {
        auto action = _game->newAction<UseSkillAction>(SkillType::Demolitions, trap, subSkill);
        for (int i = 0; i < 100 && !action->isCompleted(); ++i) {
            action->execute(action, actor, 0.1f);
        }
        EXPECT_TRUE(action->isCompleted());
    }

    // Steps of 10 cm, testing the triggers after each as movement does.
    void walk(const std::shared_ptr<Creature> &creature, glm::vec2 dir, int steps) {
        for (int i = 0; i < steps; ++i) {
            creature->setPosition(creature->position() + glm::vec3(dir * 0.1f, 0.0f));
            TestGameModule::checkTriggers(*_area, creature);
        }
    }

    TestEngine _engine;
    StubConsole _console;
    std::unique_ptr<Game> _game;
    std::unique_ptr<Routines> _routines;
    NiceMock<MockSceneGraph> _sceneGraph;
    std::shared_ptr<graphics::Model> _trapModel;
    std::vector<std::shared_ptr<SceneNode>> _sceneNodes;
    std::shared_ptr<Area> _area;
    std::vector<std::string> _requests;
};

} // namespace

void reone::game::TestGameModule::checkTriggers(Area &area, const std::shared_ptr<Object> &object) {
    area.checkTriggersIntersection(object);
}

void reone::game::TestGameModule::updateMineCheck(Creature &creature, float dt) {
    creature.updateMineCheck(dt);
}

void reone::game::TestGameModule::initTables(Game &game) {
    game.initTables();
}

// Rules -----------------------------------------------------------------------

// T4: the C11b rule helpers gave way to upstream's Trap record and
// UseSkillAction (K1: no skill XP, DCs read as stored, a DC above 35 cannot be
// disarmed). The rules are exercised through the trap fixtures below:
// T4: retired C11bTrapRules.disarm_succeeds_at_the_dc_and_sets_off_the_trap_below_dc_minus_ten: C11bTraps.disarming_out_of_combat_takes_twenty, C11bTraps.a_badly_failed_disarm_sets_the_trap_off_on_the_disarmer
// T4: retired C11bTrapRules.recover_is_ten_harder_and_sets_off_the_trap_below_that_minus_five: C11bTraps.recovering_is_ten_harder_and_gives_the_traps_kit
// T4: retired C11bTrapRules.only_a_rolled_set_mine_fails_critically: C11bTraps.an_ordinary_set_mine_failure_keeps_the_item, C11bTraps.a_mine_laid_by_the_player_is_set_off_by_a_hostile_walking_in
// T4: retired C11bTrapRules.skill_xp_is_level_times_ten_or_fifteen_for_a_hard_trap: upstream awards skill XP in TSL only; C11bTraps.disarming_out_of_combat_takes_twenty checks K1 awards none
// T4: retired C11bTrapRules.difficulty_shifts_every_dc_by_five: upstream shifts DCs in TSL only (Trap::detectDC); C11bTraps.disarm_dc_comes_from_the_2da_not_the_trigger checks K1 does not
// T4: retired C11bTrapRules.a_trap_fires_on_a_hostile_of_another_faction: C11bTraps.a_hostile_entering_runs_the_traps_2da_script_once, C11bTraps.a_creature_of_the_traps_own_faction_does_not_set_it_off
// T4: retired C11bTrapRules.detection_is_awareness_plus_d10_against_the_dc: C11bTraps.a_party_member_near_the_trap_detects_it_for_the_whole_party, C11bTraps.a_low_awareness_never_beats_a_high_dc

// Firing ----------------------------------------------------------------------

TEST_F(C11bTraps, a_hostile_entering_runs_the_traps_2da_script_once) {
    auto trap = addTrap();
    auto player = addPlayer(glm::vec3(-3.0f, 0.0f, 0.0f));
    probe("k_trp_generic", "GetEnteringObject", player->id());

    walk(player, glm::vec2(1.0f, 0.0f), 30);

    EXPECT_EQ(1, requests("k_trp_generic"));
    EXPECT_EQ(1, trap->getLocalNumber(kLocalFirst));
    // One-shot: walking back in does nothing.
    walk(player, glm::vec2(-1.0f, 0.0f), 30);
    walk(player, glm::vec2(1.0f, 0.0f), 30);
    EXPECT_EQ(1, requests("k_trp_generic"));
}

TEST_F(C11bTraps, on_trap_triggered_replaces_the_2da_script) {
    auto trap = addTrap({Gff::Field::newResRef("OnTrapTriggered", "c11_ontrap")});
    auto player = addPlayer(glm::vec3(-3.0f, 0.0f, 0.0f));
    countRequests("c11_ontrap");
    countRequests("k_trp_generic");

    walk(player, glm::vec2(1.0f, 0.0f), 30);

    EXPECT_EQ(1, requests("c11_ontrap"));
    EXPECT_EQ(0, requests("k_trp_generic"));
}

TEST_F(C11bTraps, a_creature_of_the_traps_own_faction_does_not_set_it_off) {
    auto trap = addTrap();
    auto ally = addCreature("trapper", Faction::Trap, glm::vec3(-3.0f, 0.0f, 0.0f));
    countRequests("k_trp_generic");

    walk(ally, glm::vec2(1.0f, 0.0f), 30);

    EXPECT_EQ(0, requests("k_trp_generic"));
    EXPECT_TRUE(trap->isTrap());
}

TEST_F(C11bTraps, the_traps_key_held_by_the_party_disarms_it_instead) {
    auto trap = addTrap({Gff::Field::newCExoString("KeyName", "trapkey"),
                         Gff::Field::newResRef("OnDisarm", "c11_disarmed")});
    auto player = addPlayer(glm::vec3(-3.0f, 0.0f, 0.0f));
    auto key = _game->newItem();
    key->setTag("trapkey");
    player->addItem(key);
    countRequests("k_trp_generic");
    probe("c11_disarmed", "GetLastDisarmed", player->id());

    walk(player, glm::vec2(1.0f, 0.0f), 30);

    EXPECT_EQ(0, requests("k_trp_generic"));
    EXPECT_EQ(1, requests("c11_disarmed"));
    EXPECT_EQ(1, trap->getLocalNumber(kLocalFirst));
}

// Detection -------------------------------------------------------------------

// T4: rewritten on upstream's per-creature mine check (Creature::updateMineCheck:
// d10 + 10 + Awareness against the DC, within 20 m, for the whole party).
TEST_F(C11bTraps, a_party_member_near_the_trap_detects_it_for_the_whole_party) {
    auto trap = addTrap();
    auto player = addPlayer(glm::vec3(2.5f, 0.0f, 0.0f));
    auto companion = addCreature("carth", Faction::Player, glm::vec3(30.0f, 0.0f, 0.0f));
    _game->party().addAvailableMember(0, companion);
    _game->party().addMember(0, companion);
    player->attributes().setSkillRank(SkillType::Awareness, 20); // 20 + d10 + 10 beats DC 20

    TestGameModule::updateMineCheck(*player, 0.2f);

    EXPECT_TRUE(trap->isTrapDetectedByParty());
    EXPECT_TRUE(trap->isTrapDetectedBy(*companion));
    EXPECT_EQ(1, call("GetTrapDetectedBy", {Variable::ofObject(trap->id()), Variable::ofObject(companion->id())}).intValue);
}

TEST_F(C11bTraps, nobody_detects_a_trap_out_of_range_or_undetectable) {
    auto far = addTrap();
    auto hidden = addTrap({Gff::Field::newByte("TrapDetectable", 0)});
    auto player = addPlayer(glm::vec3(25.0f, 0.0f, 0.0f));
    player->attributes().setSkillRank(SkillType::Awareness, 40);

    TestGameModule::updateMineCheck(*player, 0.2f);
    EXPECT_FALSE(far->isTrapDetectedByParty());

    player->setPosition(glm::vec3(0.0f));
    TestGameModule::updateMineCheck(*player, 0.2f);
    EXPECT_TRUE(far->isTrapDetectedByParty());
    EXPECT_FALSE(hidden->isTrapDetectedByParty());
}

TEST_F(C11bTraps, a_low_awareness_never_beats_a_high_dc) {
    // Upstream's detect DC is traps.2da's detectdcmod: 40 on every row here.
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeTable({"trapscript", "setdc", "detectdcmod", "disarmdcmod", "trapname", "resref", "model"},
                                         std::vector<std::vector<std::string>>(13, {"k_trp_generic", "15", "40", "20", "1", "", "v_mnfrag"}))));
    TestGameModule::initTables(*_game);
    auto trap = addTrap();
    auto player = addPlayer(glm::vec3(0.0f));
    player->attributes().setSkillRank(SkillType::Awareness, 5); // at most 5 + 20
    for (int i = 0; i < 20; ++i) {
        TestGameModule::updateMineCheck(*player, 0.2f);
    }
    EXPECT_FALSE(trap->isTrapDetectedByParty());
}

// Disarm, recover, flag -------------------------------------------------------

// T4: rewritten on upstream's UseSkillAction (Demolitions, take 20 out of
// combat; untrained Demolitions cannot be used).
TEST_F(C11bTraps, disarming_out_of_combat_takes_twenty) {
    auto trap = addTrap({Gff::Field::newResRef("OnDisarm", "c11_disarmed")});
    auto player = addPlayer(glm::vec3(0.0f));
    player->attributes().setSkillRank(SkillType::Demolitions, 1); // 20 + 1 against DC 20
    countRequests("c11_disarmed");
    countRequests("k_trp_generic");
    int xp = _game->party().xp();

    runSkill(*player, trap);
    // sync-1108: upstream (#425) signals the disarm as a script event.
    _game->module()->dispatchDueSavedEvents();

    EXPECT_EQ(1, requests("c11_disarmed"));
    EXPECT_EQ(0, requests("k_trp_generic"));
    // K1 gives no experience for a disarm (upstream: TSL only).
    EXPECT_EQ(xp, _game->party().xp());
}

// T4: upstream takes a trap trigger's DCs from traps.2da (Trigger::deserialize,
// Trap::loadTypeDCs), not from the UTT; our "the UTT's DisarmDC is the DC" rule
// gave way.
TEST_F(C11bTraps, disarm_dc_comes_from_the_2da_not_the_trigger) {
    // traps.2da row 3: disarmdcmod 20, detectdcmod 20; the UTT says 31 and 40.
    auto trap = addTrap({Gff::Field::newByte("DisarmDC", 31), Gff::Field::newByte("TrapDetectDC", 40)});
    auto player = addPlayer(glm::vec3(0.0f));
    player->attributes().setSkillRank(SkillType::Demolitions, 1);
    countRequests("k_trp_generic");
    // K1 reads the DCs as stored, whatever the difficulty.
    _engine.gameOptions().clientDifficulty = 2;
    EXPECT_EQ(20, call("GetTrapDisarmDC", {Variable::ofObject(trap->id())}).intValue);
    EXPECT_EQ(20, call("GetTrapDetectDC", {Variable::ofObject(trap->id())}).intValue);

    // 20 + 1 beats the 2da's 20 though not the UTT's 31.
    runSkill(*player, trap);

    EXPECT_EQ(0, requests("k_trp_generic"));
}

TEST_F(C11bTraps, a_badly_failed_disarm_sets_the_trap_off_on_the_disarmer) {
    // Upstream's disarm DC is traps.2da's disarmdcmod: 45 on every row here.
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeTable({"trapscript", "setdc", "detectdcmod", "disarmdcmod", "trapname", "resref", "model"},
                                         std::vector<std::vector<std::string>>(13, {"k_trp_generic", "15", "20", "45", "1", "", "v_mnfrag"}))));
    TestGameModule::initTables(*_game);
    auto trap = addTrap();
    auto player = addPlayer(glm::vec3(0.0f));
    player->attributes().setSkillRank(SkillType::Demolitions, 1); // 21 < 45 - 10
    probe("k_trp_generic", "GetEnteringObject", player->id());

    runSkill(*player, trap);

    EXPECT_EQ(1, requests("k_trp_generic"));
    EXPECT_EQ(1, trap->getLocalNumber(kLocalFirst));
}

TEST_F(C11bTraps, recovering_is_ten_harder_and_gives_the_traps_kit) {
    auto trap = addTrap();
    auto player = addPlayer(glm::vec3(0.0f));
    player->attributes().setSkillRank(SkillType::Demolitions, 10); // 30 against 20 + 10
    EXPECT_CALL(_engine.resourceModule().gffs(), get("g_i_trapkit004", ResType::Uti)).Times(AtLeast(1));

    runSkill(*player, trap, static_cast<int>(SubSkill::RecoverTrap));
}

TEST_F(C11bTraps, flagging_marks_the_trap) {
    auto trap = addTrap();
    auto player = addPlayer(glm::vec3(0.0f));
    player->attributes().setSkillRank(SkillType::Demolitions, 1); // 21 against 20 - 5

    runSkill(*player, trap, static_cast<int>(SubSkill::FlagTrap));

    EXPECT_EQ(1, call("GetTrapFlagged", {Variable::ofObject(trap->id())}).intValue);
    EXPECT_TRUE(trap->isTrap());
}

// Routines --------------------------------------------------------------------

TEST_F(C11bTraps, trap_routines_read_the_trigger) {
    auto trap = addTrap({Gff::Field::newCExoString("KeyName", "trapkey")});
    auto plain = _game->newTrigger();
    Variable trapArg = Variable::ofObject(trap->id());

    EXPECT_EQ(3, call("GetTrapBaseType", {trapArg}).intValue);
    EXPECT_EQ(1, call("GetIsTrapped", {trapArg}).intValue);
    EXPECT_EQ(0, call("GetIsTrapped", {Variable::ofObject(plain->id())}).intValue);
    EXPECT_EQ(1, call("GetTrapDetectable", {trapArg}).intValue);
    EXPECT_EQ(1, call("GetTrapDisarmable", {trapArg}).intValue);
    EXPECT_EQ(1, call("GetTrapOneShot", {trapArg}).intValue);
    EXPECT_EQ("trapkey", call("GetTrapKeyTag", {trapArg}).strValue);
    EXPECT_EQ(kObjectInvalid, call("GetTrapCreator", {trapArg}).objectId);
}

TEST_F(C11bTraps, set_trap_detected_by_a_pc_shows_it_to_the_party) {
    auto trap = addTrap();
    auto player = addPlayer(glm::vec3(10.0f, 0.0f, 0.0f));
    EXPECT_EQ(1, call("SetTrapDetectedBy", {Variable::ofObject(trap->id()), Variable::ofObject(player->id())}).intValue);
    EXPECT_TRUE(trap->isTrapDetectedByParty());
}

// Mines -----------------------------------------------------------------------

// T4: retired C11bTraps.a_mine_item_names_its_traps_row_by_its_first_property: mineTrapRow is gone; upstream reads the kit's first active property in UseSkillAction, covered by C11bTraps.a_mine_laid_by_the_player_is_set_off_by_a_hostile_walking_in

// T4: rewritten on upstream's UseSkillAction set-mine path (Area::spawnMine).
TEST_F(C11bTraps, a_mine_laid_by_the_player_is_set_off_by_a_hostile_walking_in) {
    auto player = addPlayer(glm::vec3(0.0f));
    player->attributes().setSkillRank(SkillType::Demolitions, 4);
    auto mine = addMine(*player, 3, 2);
    auto hostile = addCreature("sith", Faction::Hostile1, glm::vec3(10.0f, 1.0f, 0.0f));
    probe("k_trp_generic", "GetEnteringObject", hostile->id());

    auto action = _game->newAction<UseSkillAction>(SkillType::Demolitions, player, 0, mine);
    action->setMinePoint(glm::vec3(0.0f, 1.0f, 0.0f));
    for (int i = 0; i < 100 && !action->isCompleted(); ++i) {
        action->execute(action, *player, 0.1f);
    }
    ASSERT_TRUE(action->isCompleted());
    // Take 20 + 4 = 24 against setdc 15: laid, one mine used up.
    EXPECT_EQ(1, mine->stackSize());
    std::shared_ptr<Trigger> laid;
    for (const auto &object : _area->getObjectsByType(ObjectType::Trigger)) {
        laid = std::static_pointer_cast<Trigger>(object);
    }
    ASSERT_TRUE(laid);
    EXPECT_TRUE(laid->isTrap());
    EXPECT_EQ(Faction::Player, laid->faction());
    EXPECT_EQ(player->id(), call("GetTrapCreator", {Variable::ofObject(laid->id())}).objectId);
    EXPECT_EQ(24 + 20, laid->trapDetectDC());
    EXPECT_EQ(24 + 20, laid->trapDisarmDC());

    // The setter walking over it does nothing; the hostile sets it off.
    walk(player, glm::vec2(0.0f, 1.0f), 50);
    EXPECT_EQ(0, requests("k_trp_generic"));
    walk(hostile, glm::vec2(-1.0f, 0.0f), 100);
    EXPECT_EQ(1, requests("k_trp_generic"));
    EXPECT_EQ(1, laid->getLocalNumber(kLocalFirst));
}

TEST_F(C11bTraps, an_ordinary_set_mine_failure_keeps_the_item) {
    // Every row's setdc 125: take 20 + 1 cannot set it, and out of combat
    // that is a plain failure, so the kit is kept.
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeTable({"trapscript", "setdc", "detectdcmod", "disarmdcmod", "trapname", "resref", "model"},
                                         std::vector<std::vector<std::string>>(13, {"k_trp_generic", "125", "140", "130", "1", "", "v_mnfrag"}))));
    TestGameModule::initTables(*_game);
    auto player = addPlayer(glm::vec3(0.0f));
    player->attributes().setSkillRank(SkillType::Demolitions, 1);
    auto mine = addMine(*player, 3, 1);

    auto action = _game->newAction<UseSkillAction>(SkillType::Demolitions, player, 0, mine);
    for (int i = 0; i < 100 && !action->isCompleted(); ++i) {
        action->execute(action, *player, 0.1f);
    }

    ASSERT_TRUE(action->isCompleted());
    EXPECT_EQ(1, mine->stackSize());
    EXPECT_EQ(player->id(), mine->owner());
    EXPECT_TRUE(_area->getObjectsByType(ObjectType::Trigger).empty());
}

// Item properties: on hit ---------------------------------------------------

namespace {

class C11bOnHit : public C11bTraps {
protected:
    void SetUp() override {
        C11bTraps::SetUp();
        EXPECT_CALL(_engine.resourceModule().twoDas(), get("iprp_onhit"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeTable({"name", "label", "cost", "param1resref"},
                                             {{"885", "Sleep", "2", "1"}, {"886", "Stun", "1", "1"}, {"887", "Paralyze", "2", "1"},
                                              {"888", "Confusion", "1", "1"}, {"891", "Fear", "1", "1"}, {"893", "Slow", "1", "1"},
                                              {"902", "AbilityDrain", "2.5", "2"}, {"903", "ItemPoison", "2", "10"},
                                              {"905", "SlayRG", "3", "5"}, {"906", "SlayAG", "4", "3"}, {"1087", "Instant_Death", "", ""}})));
        EXPECT_CALL(_engine.resourceModule().twoDas(), get("iprp_onhitdur"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeTable({"name", "label", "cost", "effectchance", "durationrounds"},
                                             {{"806", "25%", "", "25", "2"}, {"812", "100%", "", "100", "2"}})));
        std::vector<std::vector<std::string>> costTables(26, {"", "", "0"});
        costTables[25] = {"IPRP_ONHITDC", "OnHitDC_saves", "0"};
        EXPECT_CALL(_engine.resourceModule().twoDas(), get("iprp_costtable"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeTable({"name", "label", "clientload"}, costTables)));
        EXPECT_CALL(_engine.resourceModule().twoDas(), get("iprp_onhitdc"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeTable({"name", "label", "value"},
                                             {{"1090", "10", "10"}, {"1094", "100", "100"}})));
    }

    std::shared_ptr<Item> onHitWeapon(int subtype, int param1Value, int costValue) {
        std::vector<std::shared_ptr<Gff>> properties {
            Gff::Builder().type(0)
                .field(Gff::Field::newWord("PropertyName", 32))
                .field(Gff::Field::newWord("Subtype", subtype))
                .field(Gff::Field::newByte("CostTable", 25))
                .field(Gff::Field::newWord("CostValue", costValue))
                .field(Gff::Field::newByte("Param1", 1))
                .field(Gff::Field::newByte("Param1Value", param1Value))
                .build()};
        auto gff = Gff::Builder()
                       .field(Gff::Field::newCExoString("Tag", "stunsaber"))
                       .field(Gff::Field::newInt("BaseItem", 0))
                       .field(Gff::Field::newList("PropertiesList", std::move(properties)))
                       .build();
        auto item = _game->newItem();
        item->deserialize(*gff, SerializedIdentityContext::templateResource());
        return item;
    }
};

} // namespace

// T4: the C11b on-hit rules (OnHitKind, onHitRule, applyOnHitProperties) gave
// way to upstream's attack resolution (AttackBuffer::resolveItemOnHitProperties,
// applyItemOnHitApplications). Rewritten on what upstream exposes: the
// iprp_onhitdur table and the application of an admitted on-hit effect.
TEST_F(C11bOnHit, a_timed_kind_reads_chance_and_duration_from_iprp_onhitdur) {
    _engine.initCombatTables();
    const auto &tables = _engine.gameModule().combatTables();
    EXPECT_EQ(25, tables.onHitDuration(0).chance);
    EXPECT_EQ(2, tables.onHitDuration(0).rounds);
    EXPECT_EQ(100, tables.onHitDuration(1).chance);
    // A row past the table never fires.
    EXPECT_EQ(0, tables.onHitDuration(7).chance);
    EXPECT_EQ(0, tables.onHitDuration(7).rounds);
}
// T4: retired C11bOnHit.a_timed_kind_without_a_duration_row_never_fires: C11bOnHit.a_timed_kind_reads_chance_and_duration_from_iprp_onhitdur (a row past iprp_onhitdur is zero)

TEST_F(C11bOnHit, an_admitted_stun_stuns_the_target_for_its_duration) {
    auto attacker = addCreature("attacker", Faction::Hostile1);
    auto target = addCreature("target", Faction::Player);
    ItemOnHitApplication stun;
    stun.subtype = ItemOnHitSubtype::Stun;
    stun.duration = 6.0f;
    stun.creator = RuntimeObjectRef<Object>(attacker);

    applyItemOnHitApplications({stun}, *target, *_game, _engine.services());

    EXPECT_TRUE(target->hasEffect(EffectType::Stunned));
}

TEST_F(C11bOnHit, instant_death_kills_and_item_poison_poisons) {
    auto attacker = addCreature("attacker", Faction::Hostile1);
    auto poisoned = addCreature("poisoned", Faction::Player);
    // poison.2da row 0 with a save no one makes.
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("poison"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeTable({"label", "dc_save", "duration", "period", "dam_hp"}, {{"Mild", "100", "30", "6", "1"}})));
    ItemOnHitApplication poison;
    poison.subtype = ItemOnHitSubtype::ItemPoison;
    poison.creator = RuntimeObjectRef<Object>(attacker);
    applyItemOnHitApplications({poison}, *poisoned, *_game, _engine.services());
    EXPECT_TRUE(poisoned->hasEffect(EffectType::Poison));

    auto killed = addCreature("killed", Faction::Player);
    ItemOnHitApplication death;
    death.subtype = ItemOnHitSubtype::InstantDeath;
    death.creator = RuntimeObjectRef<Object>(attacker);
    applyItemOnHitApplications({death}, *killed, *_game, _engine.services());
    EXPECT_TRUE(killed->isDead());
}

// modulesave: deletesavegrouponenter ------------------------------------------

TEST(C11bModuleSave, entering_a_module_drops_its_delete_groups_cached_states) {
    TwoDA::Builder builder;
    builder.columns({"modulename", "includeinsave", "autosaveonenter", "areaname", "savegroup", "deletesavegrouponenter"});
    builder.row("end_m01aa", {"end_m01aa", "1", "force", "10221", "1", ""});
    builder.row("end_m01ab", {"end_m01ab", "1", "force", "41920", "1", ""});
    builder.row("tar_m02aa", {"tar_m02aa", "1", "force", "1", "2", ""});
    builder.row("tar_m02af", {"tar_m02af", "1", "no", "35891", "2", "1"});
    std::shared_ptr<TwoDA> table(builder.build());

    EXPECT_EQ((std::vector<std::string> {"end_m01aa", "end_m01ab"}), modulesDeletedOnEnter(*table, "TAR_M02AF"));
    EXPECT_TRUE(modulesDeletedOnEnter(*table, "tar_m02aa").empty());
    EXPECT_TRUE(modulesDeletedOnEnter(*table, "unknown").empty());
}

// The IFO clock -----------------------------------------------------------------

TEST(C11bClock, calendar_days_count_twelve_months_of_twenty_eight) {
    EXPECT_EQ(0u, calendarDayIndex(0, 1, 1));
    EXPECT_EQ(28u * 5u, calendarDayIndex(0, 6, 1));
    EXPECT_EQ((1372u * 12u + 5u) * 28u, calendarDayIndex(1372, 6, 1));
}

TEST(C11bClock, day_state_splits_at_dawn_and_dusk) {
    EXPECT_TRUE(dayStateAt(6, 6, 18).dawn);
    EXPECT_TRUE(dayStateAt(13, 6, 18).day);
    EXPECT_TRUE(dayStateAt(18, 6, 18).dusk);
    EXPECT_TRUE(dayStateAt(23, 6, 18).night);
    EXPECT_TRUE(dayStateAt(2, 6, 18).night);
    // Equal hours: always day.
    DayState always = dayStateAt(0, 0, 0);
    EXPECT_TRUE(always.day);
    EXPECT_FALSE(always.dawn || always.dusk || always.night);
}

TEST_F(C11bTraps, set_time_only_moves_forward) {
    uint32_t hourMs = _game->minutesPerHour() * 60000u;
    call("SetTime", {Variable::ofInt(13), Variable::ofInt(0), Variable::ofInt(0), Variable::ofInt(0)});
    EXPECT_EQ(13, call("GetTimeHour", {}).intValue);
    uint32_t day = _game->worldTimeDay();
    call("SetTime", {Variable::ofInt(5), Variable::ofInt(0), Variable::ofInt(0), Variable::ofInt(0)});
    EXPECT_EQ(5, call("GetTimeHour", {}).intValue);
    EXPECT_EQ(day + 1, _game->worldTimeDay());
    EXPECT_EQ(5u * hourMs, _game->worldTimeOfDay());
}

// statescripts, removefxondeath, formations, cls_spgn_jedi ------------------

// T4: FrightenedEffect is upstream's CreatureStateEffect(CreatureState::Fear).
TEST_F(C11bTraps, a_frightened_creature_runs_the_fear_state_script) {
    auto creature = addCreature("coward", Faction::Hostile1);
    EXPECT_FALSE(stateScriptRow(*creature));
    creature->applyEffect(_game->newEffect<CreatureStateEffect>(CreatureState::Fear), DurationType::Temporary, 6.0f);
    EXPECT_EQ(2, stateScriptRow(*creature).value_or(-1));

    EXPECT_CALL(_engine.resourceModule().twoDas(), get("statescripts"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeTable({"statename", "scriptname"},
                                         {{"Normal", ""}, {"SW_PHYCHIC_STATIC", "k_sup_static"}, {"SW_FEAR", "k_sup_fear"}})));
    EXPECT_EQ("k_sup_fear", stateScriptName(_engine.services().resource.twoDas, 2));
}

TEST_F(C11bTraps, death_removes_all_but_equipped_innate_and_listed_effects) {
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("removefxondeath"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeTable({"label", "effecttype"}, {{"EFFECT_DISGUISE", "62"}, {"EFFECT_BEAM", "21"}})));
    auto creature = addCreature("victim", Faction::Hostile1);
    creature->applyEffect(_game->newEffect<CreatureStateEffect>(CreatureState::Fear), DurationType::Temporary, 60.0f);
    creature->applyEffect(_game->newEffect<StunnedEffect>(), DurationType::Innate);

    removeEffectsOnDeath(_engine.services().resource.twoDas, *creature);

    EXPECT_FALSE(creature->hasEffect(EffectType::Frightened));
    EXPECT_TRUE(creature->hasEffect(EffectType::Stunned));
    EXPECT_EQ((std::set<int> {21, 62}), effectTypesKeptOnDeath(_engine.services().resource.twoDas));
}

TEST_F(C11bTraps, a_formation_slot_is_distance_at_facing_plus_angle) {
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("formations"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeTable({"label", "angle_1", "distance_1", "angle_2", "distance_2"},
                                         {{"FORMATION_WEDGE", "225", "2", "90", "3"}})));
    auto &twoDas = _engine.services().resource.twoDas;
    // Facing 0 looks along +Y: angle 90 is 3 m straight ahead.
    auto ahead = formationSlot(twoDas, 0, 2, glm::vec3(1.0f, 1.0f, 0.0f), 0.0f);
    ASSERT_TRUE(ahead);
    EXPECT_NEAR(1.0f, ahead->x, 1e-4f);
    EXPECT_NEAR(4.0f, ahead->y, 1e-4f);
    // 225: behind and to the left.
    auto wedge = formationSlot(twoDas, 0, 1, glm::vec3(0.0f), 0.0f);
    ASSERT_TRUE(wedge);
    EXPECT_LT(wedge->x, 0.0f);
    EXPECT_LT(wedge->y, 0.0f);
    EXPECT_FALSE(formationSlot(twoDas, 0, 3, glm::vec3(0.0f), 0.0f));
}

// T4: powerGainAllowed is gone; upstream's CreatureClass::loadPowerGains reads
// cls_spgn_jedi the same way (no power level: no power gained).
TEST(C11bClasses, cls_spgn_jedi_gates_force_power_gain_by_level) {
    NiceMock<MockStrings> strings;
    NiceMock<MockTwoDAs> twoDas;
    const std::vector<std::string> columns = {
        "name", "description", "hitdie", "skillpointbase", "str", "dex", "con", "int", "wis", "cha",
        "skillstable", "savingthrowtable", "attackbonustable", "featstable", "featgain", "spellgaintable"};
    std::vector<std::vector<std::string>> rows(17, std::vector<std::string>(columns.size()));
    rows[static_cast<int>(ClassType::JediGuardian)] = {"1", "2", "10", "1", "10", "10", "10", "10", "10", "10", "jgd", "save", "attack", "", "", "JGD"};
    ON_CALL(twoDas, get("classes")).WillByDefault(Return(makeTable(columns, rows)));
    ON_CALL(twoDas, get("skills")).WillByDefault(Return(makeTable({}, {})));
    ON_CALL(twoDas, get("save")).WillByDefault(Return(makeTable({"level", "fortsave", "refsave", "willsave"}, {{"1", "0", "0", "0"}})));
    ON_CALL(twoDas, get("attack")).WillByDefault(Return(makeTable({"bab"}, {{"0"}})));
    ON_CALL(twoDas, get("classpowergain")).WillByDefault(Return(makeTable({"label", "jgd"}, {{"1", "2"}, {"2", "1"}, {"3", "1"}})));
    ON_CALL(twoDas, get("cls_spgn_jedi")).WillByDefault(Return(makeTable({"level", "numspelllevels"}, {{"1", "1"}, {"2", "0"}, {"3", "1"}})));

    Classes classes(strings, twoDas);
    auto guardian = classes.get(ClassType::JediGuardian);
    ASSERT_TRUE(guardian);
    EXPECT_EQ(2, guardian->getPowerGain(1));
    EXPECT_EQ(0, guardian->getPowerGain(2));
    EXPECT_EQ(1, guardian->getPowerGain(3));
}

// Fields ------------------------------------------------------------------------

// T4: placeableStateAnimation is gone: upstream keeps a placeable's pose as an
// animation ID (the GIT "Animation" field) and names its animations.2da row.
TEST(C11bFields, placeable_animation_ids_name_their_animations_rows) {
    EXPECT_EQ(304, placeableAnimationRow(10000)); // default
    EXPECT_EQ(307, placeableAnimationRow(10072)); // dead
    EXPECT_EQ(308, placeableAnimationRow(10073)); // on
    EXPECT_EQ(309, placeableAnimationRow(10074)); // off
    EXPECT_EQ(310, placeableAnimationRow(10075)); // open
    EXPECT_EQ(311, placeableAnimationRow(10076)); // close
    EXPECT_EQ("default", placeableFallbackClip(10075));
}

TEST_F(C11bTraps, a_trap_shows_the_disarm_cursor_from_cursors_2da) {
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("cursors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeTable({"label", "resref", "cursorid"},
                                         {{"None", "", ""}, {"Transition", "gui_mp_transu", "21"}, {"Use", "gui_mp_useu", "25"},
                                          {"Examine", "", "17"}, {"Talk", "", "11"}, {"Walk", "", "3"}, {"XWalk", "", "5"},
                                          {"Attack", "", "7"}, {"Magic", "", "29"}, {"NoUse", "", "27"}, {"Trap", "gui_mp_disarmu", "33"}})));
    auto trap = addTrap({Gff::Field::newByte("Cursor", 2)});
    EXPECT_EQ(10, trap->cursorRow());
    auto &twoDas = _engine.services().resource.twoDas;
    EXPECT_EQ(resource::CursorType::DisableMine, cursorTypeForCursorsRow(twoDas, trap->cursorRow()));
    EXPECT_EQ(resource::CursorType::Door, cursorTypeForCursorsRow(twoDas, 1));
    EXPECT_EQ(resource::CursorType::None, cursorTypeForCursorsRow(twoDas, 0));
}

TEST(C11bFields, a_module_in_loadscreens_uses_its_image) {
    TwoDA::Builder builder;
    builder.columns({"bmpresref", "musicresref"});
    builder.row("default", {"LOAD_DEFAULT", "mus_loadscreen"});
    builder.row("manm26mg", {"LOAD_SWOOP", "mus_loadscreen"});
    std::shared_ptr<TwoDA> table(builder.build());
    EXPECT_EQ("load_swoop", loadScreenImage(table.get(), "MANM26MG"));
    EXPECT_EQ("load_end_m01aa", loadScreenImage(table.get(), "end_m01aa"));
    EXPECT_EQ("load_end_m01aa", loadScreenImage(nullptr, "end_m01aa"));

    TwoDA::Builder hintBuilder;
    hintBuilder.columns({"gameplayhint", "storyhint"});
    hintBuilder.row({"48412", "38103"});
    std::shared_ptr<TwoDA> hints(hintBuilder.build());
    EXPECT_EQ(48412, loadScreenHint(*hints, 0));
    EXPECT_EQ(-1, loadScreenHint(*hints, 1));
}

// T4: upstream counts the icons on the creature (Creature::addEffectIcon), so
// the icons are laid directly rather than through a FrightenedEffect.
TEST_F(C11bTraps, effect_icons_come_from_effecticon_by_priority) {
    EXPECT_CALL(_engine.resourceModule().twoDas(), get("effecticon"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeTable({"label", "iconresref", "good", "description", "priority"},
                                         {{"NULL_ICON", "", "", "", ""}, {"AFFLICTION", "ip_affliction", "0", "", "70"},
                                          {"SPEED_BURST", "ip_speedburst", "1", "", "20"}})));
    auto creature = addCreature("buffed", Faction::Player);
    creature->addEffectIcon(1);
    creature->addEffectIcon(2);

    auto icons = creatureEffectIcons(_engine.services().resource.twoDas, *creature);
    ASSERT_EQ(2u, icons.size());
    EXPECT_EQ("ip_speedburst", icons[0].icon);
    EXPECT_TRUE(icons[0].good);
    EXPECT_EQ("ip_affliction", icons[1].icon);
}
