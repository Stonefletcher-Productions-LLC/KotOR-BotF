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

// Campaign batch C09: AI and combat routines (objects in a shape,
// encounters, GetIsInCombat, GetLastAttacker). The notes these pin are in
// eval/spec/c09_ai_combat.md.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <set>

#include "../fixtures/engine.h"

#include "reone/game/action/usetalentonobject.h"
#include "reone/game/game.h"
#include "reone/game/location.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/encounter.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/party.h"
#include "reone/game/script/routines.h"
#include "reone/game/talent.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/scene/collision.h"
#include "reone/script/executioncontext.h"
#include "reone/script/program.h"
#include "reone/system/randomutil.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace reone::script;
using namespace testing;

namespace {

constexpr int kShapeSpellCylinder = 0;
constexpr int kShapeCone = 1;
constexpr int kShapeCube = 2;
constexpr int kShapeSpellCone = 3;
constexpr int kShapeSphere = 4;

constexpr int kObjectTypeCreature = 1;
constexpr int kObjectTypePlaceable = 64;
constexpr int kObjectTypeAll = 32767;

// sync-1108: the ShapeQuery rule tests went with shapequery.h, which nothing
// but them used (added_files_census.md section 5); the routines are tested below.

std::shared_ptr<TwoDA> standInTable(const std::vector<std::string> &columns,
                                    const std::vector<std::vector<std::string>> &rows) {
    TwoDA::Builder builder;
    builder.columns(columns);
    for (const auto &row : rows) {
        builder.row(row);
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

// A spawnable UTC: enough fields for Creature::loadFromBlueprint to make a live
// creature, without equipment or scripts.
std::shared_ptr<Gff> spawnedCreatureTemplate() {
    auto scoundrel = Gff::Builder()
                         .type(2)
                         .field(Gff::Field::newInt("Class", 2))
                         .field(Gff::Field::newShort("ClassLevel", 1))
                         .build();
    return Gff::Builder()
        .field(Gff::Field::newCExoString("Tag", "g"))
        .field(Gff::Field::newWord("Appearance_Type", 10))
        .field(Gff::Field::newShort("HitPoints", 5))
        .field(Gff::Field::newShort("MaxHitPoints", 5))
        .field(Gff::Field::newShort("CurrentHitPoints", 5))
        .field(Gff::Field::newList("ClassList", {scoundrel}))
        .build();
}

// --- Routine fixture -----------------------------------------------------------

class C09Test : public Test {
protected:
    virtual GameID gameId() const { return GameID::KotOR; }

    void SetUp() override {
        requests().clear();
        _engine.init();
        _game = std::make_unique<Game>(gameId(), std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        _game->initLocalServices();
        _routines = std::make_unique<Routines>(gameId(), _game.get(), &_engine.services());
        _routines->init();
        ON_CALL(_engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(_sceneGraph));
        // Walkable ground everywhere except x > 100 (for spawn searches).
        ON_CALL(_sceneGraph, testElevation(_, _))
            .WillByDefault(Invoke([](const glm::vec3 &position, scene::Collision &collision) {
                if (position.x > 100.0f) {
                    return false;
                }
                collision.intersection = glm::vec3(position.x, position.y, 0.0f);
                collision.user = nullptr;
                return true;
            }));
        // MERGE-NOTE(buildfix): upstream's IReputes asks about creatures.
        ON_CALL(_engine.gameModule().reputes(), getIsEnemy(An<const Creature &>(), An<const Creature &>()))
            .WillByDefault(Invoke([](const Creature &source, const Creature &target) {
                bool sourceHostile = source.faction() == Faction::Hostile1;
                bool targetHostile = target.faction() == Faction::Hostile1;
                return sourceHostile != targetHostile;
            }));
        EXPECT_CALL(_engine.resourceModule().scripts(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([](const std::string &key) {
                requests().push_back(key);
                return std::shared_ptr<script::ScriptProgram>();
            }));
        _area = _game->newArea();
        TestGameModule::setActiveModuleArea(*_game, _area);
    }

    static std::vector<std::string> &requests() {
        static std::vector<std::string> log;
        return log;
    }

    int requestCount(const std::string &resRef) const {
        return static_cast<int>(std::count(requests().begin(), requests().end(), resRef));
    }

    std::shared_ptr<Creature> addCreature(const std::string &tag, glm::vec3 position, Faction faction = Faction::Hostile1) {
        auto creature = _game->newCreature();
        creature->setTag(tag);
        creature->setPosition(position);
        creature->setFaction(faction);
        _area->add(creature);
        return creature;
    }

    std::shared_ptr<Creature> addPlayer(glm::vec3 position) {
        auto creature = addCreature("player", position, Faction::Player);
        // Upstream creatures start as player characters, whose maximum is their level history: these fixtures
        // give NPC records (IsPC 0), so the base hit points count.
        creature->setPC(false);
        creature->setMaxHitPoints(10); // MERGE-NOTE(buildfix): upstream derives the maximum from the base
        creature->setCurrentHitPoints(10);
        _game->party().addMember(kNpcPlayer, creature);
        _game->party().setPlayer(creature);
        return creature;
    }

    Variable call(const std::string &name, std::vector<Variable> args, const std::shared_ptr<Object> &caller = nullptr,
                  std::vector<Argument> extra = {}) {
        if (caller) {
            _execution.args.erase(
                std::remove_if(_execution.args.begin(), _execution.args.end(), [](const Argument &arg) {
                    return arg.kind == ArgKind::Caller;
                }),
                _execution.args.end());
            _execution.args.insert(_execution.args.begin(), Argument(ArgKind::Caller, Variable::ofObject(caller->id())));
        }
        for (auto &arg : extra) {
            _execution.args.push_back(arg);
        }
        _execution.routines = _routines.get();
        return _routines->get(_routines->getIndexByName(name)).invoke(args, _execution);
    }

    std::vector<Variable> shapeArgs(int shape, float size, glm::vec3 target, int lineOfSight, int filter, glm::vec3 origin = glm::vec3(0.0f)) {
        return {Variable::ofInt(shape),
                Variable::ofFloat(size),
                Variable::ofLocation(std::make_shared<Location>(target, 0.0f)),
                Variable::ofInt(lineOfSight),
                Variable::ofInt(filter),
                Variable::ofVector(origin)};
    }

    std::vector<uint32_t> iterateShape(std::vector<Variable> args, const std::shared_ptr<Object> &caller = nullptr) {
        std::vector<uint32_t> result;
        uint32_t id = call("GetFirstObjectInShape", args, caller).objectId;
        while (id != kObjectInvalid && result.size() < 32) {
            result.push_back(id);
            id = call("GetNextObjectInShape", args, caller).objectId;
        }
        return result;
    }

    std::shared_ptr<Encounter> addEncounter(std::vector<Gff::Field> extra) {
        auto encounter = _game->newEncounter();
        std::vector<Gff::Field> fields {
            Gff::Field::newInt("Faction", static_cast<int>(Faction::Hostile1)),
            Gff::Field::newFloat("XPosition", 0.0f),
            Gff::Field::newFloat("YPosition", 0.0f),
            Gff::Field::newList("Geometry", squareGeometry(10.0f))};
        for (auto &field : extra) {
            fields.push_back(std::move(field));
        }
        auto gff = std::make_shared<Gff>(0xffffffff, std::move(fields));
        encounter->deserialize(*gff, SerializedIdentityContext::templateResource());
        _area->add(encounter);
        return encounter;
    }

    // The resources a spawning encounter needs: a UTC per creature, the
    // appearance and class tables a creature is read with, and a room under
    // every candidate.
    void serveSpawnResources() {
        auto &gffs = _engine.resourceModule().gffs();
        ON_CALL(gffs, get("g", ResType::Utc)).WillByDefault(Return(spawnedCreatureTemplate()));
        auto &twoDas = _engine.resourceModule().twoDas();
        std::vector<std::vector<std::string>> appearanceRows(1000, {"S", "1", "1", "-1", "", "", ""});
        ON_CALL(twoDas, get("appearance"))
            .WillByDefault(Return(standInTable({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex"},
                                               appearanceRows)));
        ON_CALL(twoDas, get("classes")).WillByDefault(Return(standInTable({"label"}, {{"scoundrel"}})));
        auto roomWalkmesh = std::make_shared<graphics::Walkmesh>();
        auto roomNode = std::make_shared<scene::WalkmeshSceneNode>(
            roomWalkmesh, _sceneGraph, _engine.services().graphics, _engine.services().audio, _engine.services().resource);
        ON_CALL(_sceneGraph, findRoomWalkmesh(_)).WillByDefault(Return(roomNode));
        ON_CALL(_sceneGraph, findRoomFace(_, _, _))
            .WillByDefault(Return(std::optional<scene::RoomFace>(scene::RoomFace {0, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)})));
        ON_CALL(dynamic_cast<MockSurfaces &>(_engine.services().game.surfaces), isWalkable(_))
            .WillByDefault(Return(true));
    }

    static std::vector<std::shared_ptr<Gff>> squareGeometry(float side) {
        std::vector<std::shared_ptr<Gff>> points;
        for (auto [px, py] : std::vector<std::pair<float, float>> {{0, 0}, {side, 0}, {side, side}, {0, side}}) {
            points.push_back(Gff::Builder()
                                 .field(Gff::Field::newFloat("X", px))
                                 .field(Gff::Field::newFloat("Y", py))
                                 .field(Gff::Field::newFloat("Z", 0.0f))
                                 .build());
        }
        return points;
    }

    static std::vector<std::shared_ptr<Gff>> creatureList(std::vector<std::tuple<std::string, float, bool>> rows) {
        std::vector<std::shared_ptr<Gff>> list;
        for (auto &[resRef, cr, single] : rows) {
            list.push_back(Gff::Builder()
                               .field(Gff::Field::newResRef("ResRef", resRef))
                               .field(Gff::Field::newFloat("CR", cr))
                               .field(Gff::Field::newByte("SingleSpawn", single ? 1 : 0))
                               .build());
        }
        return list;
    }

    static std::vector<std::shared_ptr<Gff>> spawnPoints(std::vector<glm::vec3> points) {
        std::vector<std::shared_ptr<Gff>> list;
        for (auto &point : points) {
            list.push_back(Gff::Builder()
                               .field(Gff::Field::newFloat("X", point.x))
                               .field(Gff::Field::newFloat("Y", point.y))
                               .field(Gff::Field::newFloat("Z", point.z))
                               .field(Gff::Field::newFloat("Orientation", 0.0f))
                               .build());
        }
        return list;
    }

    std::vector<std::string> pendingResRefs(const Encounter &encounter) const {
        std::vector<std::string> result;
        for (const auto &spawn : encounter.pendingSpawns()) {
            result.push_back(spawn.resRef);
        }
        return result;
    }

    std::vector<std::shared_ptr<Creature>> spawnedBy(const Encounter &encounter) {
        std::vector<std::shared_ptr<Creature>> result;
        for (auto &object : _area->getObjectsByType(ObjectType::Creature)) {
            auto creature = std::static_pointer_cast<Creature>(object);
            if (creature->encounterId() == encounter.id()) {
                result.push_back(creature);
            }
        }
        return result;
    }

    TestEngine _engine;
    StubConsole _console;
    NiceMock<scene::MockSceneGraph> _sceneGraph;
    std::unique_ptr<Game> _game;
    std::unique_ptr<Routines> _routines;
    std::shared_ptr<Area> _area;
    ExecutionContext _execution;
};

// Upstream chooses a TSL wave by creature count; a K1 wave needs points from
// the hostiles around whoever entered.
class C09TslTest : public C09Test {
protected:
    GameID gameId() const override { return GameID::TSL; }
};

// --- Get{First,Next}ObjectInShape -----------------------------------------------

TEST_F(C09Test, shape_iteration_honours_the_object_filter) {
    auto creature = addCreature("c", glm::vec3(1.0f, 0.0f, 0.0f));
    auto placeable = _game->newPlaceable();
    placeable->setPosition(glm::vec3(2.0f, 0.0f, 0.0f));
    _area->add(placeable);

    auto creaturesOnly = iterateShape(shapeArgs(kShapeSphere, 5.0f, glm::vec3(0.0f), 0, kObjectTypeCreature));
    EXPECT_EQ(std::vector<uint32_t>({creature->id()}), creaturesOnly);

    auto both = iterateShape(shapeArgs(kShapeSphere, 5.0f, glm::vec3(0.0f), 0, kObjectTypeCreature | kObjectTypePlaceable));
    EXPECT_EQ(std::vector<uint32_t>({creature->id(), placeable->id()}), both);
}

TEST_F(C09Test, shape_iteration_walks_objects_in_ascending_x) {
    auto east = addCreature("east", glm::vec3(3.0f, 0.0f, 0.0f));
    auto west = addCreature("west", glm::vec3(-3.0f, 0.0f, 0.0f));
    auto middle = addCreature("middle", glm::vec3(0.5f, 1.0f, 0.0f));
    addCreature("far", glm::vec3(30.0f, 0.0f, 0.0f));

    auto found = iterateShape(shapeArgs(kShapeSphere, 5.0f, glm::vec3(0.0f), 0, kObjectTypeCreature));
    EXPECT_EQ(std::vector<uint32_t>({west->id(), middle->id(), east->id()}), found);
}

TEST_F(C09Test, next_object_in_shape_tests_its_own_arguments_after_the_cursor) {
    auto a = addCreature("a", glm::vec3(1.0f, 0.0f, 0.0f));
    addCreature("b", glm::vec3(2.0f, 0.0f, 0.0f));
    auto c = addCreature("c", glm::vec3(3.0f, 0.0f, 0.0f));

    EXPECT_EQ(a->id(), call("GetFirstObjectInShape", shapeArgs(kShapeSphere, 5.0f, glm::vec3(0.0f), 0, 1)).objectId);
    // A smaller sphere around c skips b but keeps the cursor.
    EXPECT_EQ(c->id(), call("GetNextObjectInShape", shapeArgs(kShapeSphere, 0.5f, glm::vec3(3.0f, 0.0f, 0.0f), 0, 1)).objectId);
    EXPECT_EQ(kObjectInvalid, call("GetNextObjectInShape", shapeArgs(kShapeSphere, 5.0f, glm::vec3(0.0f), 0, 1)).objectId);
}

TEST_F(C09Test, nested_shape_scan_lets_the_outer_scan_carry_on) {
    // GN_FindGrenadeTarget: a 40 m scan that runs a 4 m scan around each
    // candidate. The outer Next resumes after the inner scan's last result.
    auto a = addCreature("a", glm::vec3(1.0f, 0.0f, 0.0f));
    auto b = addCreature("b", glm::vec3(2.0f, 0.0f, 0.0f));
    auto far = addCreature("far", glm::vec3(20.0f, 0.0f, 0.0f));
    auto outer = shapeArgs(kShapeSphere, 40.0f, glm::vec3(0.0f), 0, 1);

    EXPECT_EQ(a->id(), call("GetFirstObjectInShape", outer).objectId);
    auto inner = shapeArgs(kShapeSphere, 4.0f, a->position(), 0, 1);
    EXPECT_EQ(a->id(), call("GetFirstObjectInShape", inner).objectId);
    EXPECT_EQ(b->id(), call("GetNextObjectInShape", inner).objectId);
    EXPECT_EQ(kObjectInvalid, call("GetNextObjectInShape", inner).objectId);

    EXPECT_EQ(far->id(), call("GetNextObjectInShape", outer).objectId);
    EXPECT_EQ(kObjectInvalid, call("GetNextObjectInShape", outer).objectId);
}

// Upstream: GetNextObjectInShape without a GetFirst starts from the beginning.
TEST_F(C09Test, next_object_in_shape_without_first_starts_from_the_beginning) {
    auto a = addCreature("a", glm::vec3(1.0f, 0.0f, 0.0f));
    EXPECT_EQ(a->id(), call("GetNextObjectInShape", shapeArgs(kShapeSphere, 5.0f, glm::vec3(0.0f), 0, 1)).objectId);
}

// Upstream (the engine's rule): the line-of-sight argument is accepted but
// does not filter.
TEST_F(C09Test, line_of_sight_argument_does_not_filter) {
    auto behindWall = addCreature("hidden", glm::vec3(4.0f, 0.0f, 0.0f));
    ON_CALL(_sceneGraph, testLineOfSight(_, _, _))
        .WillByDefault(Invoke([](const glm::vec3 &origin, const glm::vec3 &, scene::Collision &collision) {
            collision.user = nullptr;
            collision.intersection = origin + glm::vec3(1.0f, 0.0f, 0.0f);
            return true;
        }));

    EXPECT_EQ(behindWall->id(), call("GetFirstObjectInShape", shapeArgs(kShapeSphere, 5.0f, glm::vec3(0.0f), 0, 1)).objectId);
    EXPECT_EQ(behindWall->id(), call("GetFirstObjectInShape", shapeArgs(kShapeSphere, 5.0f, glm::vec3(0.0f), 1, 1)).objectId);
}

// T4: retired C09Test.line_of_sight_is_raised_only_vertically: upstream casts no line-of-sight ray for shape queries (the argument does not filter); covered by C09Test.line_of_sight_argument_does_not_filter

TEST_F(C09Test, spell_cone_starts_at_the_caller_not_vorigin) {
    auto caster = addCreature("caster", glm::vec3(0.0f), Faction::Player);
    auto ahead = addCreature("ahead", glm::vec3(5.0f, 0.5f, 0.0f));
    addCreature("behind", glm::vec3(-5.0f, 0.0f, 0.0f));

    // vOrigin points the other way; the caller's position wins. Upstream counts
    // the caller at the apex as inside.
    auto found = iterateShape(shapeArgs(kShapeSpellCone, 10.0f, glm::vec3(8.0f, 0.0f, 0.0f), 0, 1, glm::vec3(20.0f, 0.0f, 0.0f)), caster);
    EXPECT_EQ(std::vector<uint32_t>({caster->id(), ahead->id()}), found);
}

// --- Encounters -------------------------------------------------------------------

// A TSL wave: the single-spawn creatures first, in list order, then each
// creature's guaranteed count, the rest drawn at random from the others.
TEST_F(C09TslTest, encounter_choice_takes_single_spawns_then_fills_from_the_pool) {
    addPlayer(glm::vec3(5.0f, 5.0f, 0.0f));
    auto encounter = addEncounter({
        Gff::Field::newByte("Active", 0),
        Gff::Field::newByte("PlayerOnly", 1),
        Gff::Field::newInt("MaxCreatures", 4),
        Gff::Field::newInt("RecCreatures", 4),
        Gff::Field::newList("CreatureList", creatureList({{"grunt", 2.0f, false}, {"boss", 8.0f, true}, {"lieutenant", 5.0f, true}}))});
    setRandomSeed(1);

    encounter->setActive(true);

    EXPECT_EQ((std::vector<std::string> {"boss", "lieutenant", "grunt", "grunt"}), pendingResRefs(*encounter));
}

TEST_F(C09TslTest, encounter_choice_count_lies_between_rec_and_max) {
    addPlayer(glm::vec3(5.0f, 5.0f, 0.0f));
    std::set<size_t> counts;
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        auto encounter = addEncounter({
            Gff::Field::newByte("Active", 0),
            Gff::Field::newByte("PlayerOnly", 1),
            Gff::Field::newInt("MaxCreatures", 6),
            Gff::Field::newInt("RecCreatures", 3),
            Gff::Field::newList("CreatureList", creatureList({{"rakghoul", 2.0f, false}, {"rakghoul_big", 3.0f, true}}))});
        setRandomSeed(seed);
        encounter->setActive(true);
        auto chosen = pendingResRefs(*encounter);
        EXPECT_GE(chosen.size(), 3u);
        EXPECT_LE(chosen.size(), 6u);
        ASSERT_FALSE(chosen.empty());
        EXPECT_EQ("rakghoul_big", chosen.front());
        EXPECT_EQ(1, std::count(chosen.begin(), chosen.end(), "rakghoul_big"));
        counts.insert(chosen.size());
    }
    EXPECT_GT(counts.size(), 1u);
}

TEST_F(C09TslTest, encounter_of_only_single_spawns_never_repeats_one) {
    addPlayer(glm::vec3(5.0f, 5.0f, 0.0f));
    auto encounter = addEncounter({
        Gff::Field::newByte("Active", 0),
        Gff::Field::newByte("PlayerOnly", 1),
        Gff::Field::newInt("MaxCreatures", 5),
        Gff::Field::newInt("RecCreatures", 5),
        Gff::Field::newList("CreatureList", creatureList({{"a", 1.0f, true}, {"b", 6.0f, true}}))});
    setRandomSeed(3);
    encounter->setActive(true);
    EXPECT_EQ(std::vector<std::string>({"b", "a"}), pendingResRefs(*encounter)) << "highest challenge rating first";
}

// Upstream: the entering creature signals the encounter; at the delivery a
// wave is chosen (TSL: by count) and the encounter has started.
TEST_F(C09TslTest, active_encounter_starts_when_a_hostile_party_member_enters) {
    auto player = addPlayer(glm::vec3(-20.0f, 0.0f, 0.0f));
    auto encounter = addEncounter({
        Gff::Field::newByte("Active", 1),
        Gff::Field::newByte("PlayerOnly", 1),
        Gff::Field::newInt("MaxCreatures", 2),
        Gff::Field::newInt("RecCreatures", 2),
        Gff::Field::newList("CreatureList", creatureList({{"vulkar", 1.0f, false}})),
        Gff::Field::newList("SpawnPointList", spawnPoints({glm::vec3(30.0f, 5.0f, 0.0f)}))});
    setRandomSeed(1);

    encounter->updateOccupancy(player, true);
    _game->module()->dispatchDueSavedEvents();
    EXPECT_FALSE(encounter->isStarted());

    player->setPosition(glm::vec3(5.0f, 5.0f, 0.0f));
    encounter->updateOccupancy(player, true);
    _game->module()->dispatchDueSavedEvents();
    EXPECT_TRUE(encounter->isStarted());
    EXPECT_EQ((std::vector<std::string> {"vulkar", "vulkar"}), pendingResRefs(*encounter));

    auto joined = addCreature("vulkar", glm::vec3(30.0f, 5.0f, 0.0f));
    joined->joinEncounter(*encounter);
    EXPECT_EQ(1, call("GetIsEncounterCreature", {Variable::ofObject(joined->id())}).intValue);
    EXPECT_EQ(0, call("GetIsEncounterCreature", {Variable::ofObject(player->id())}).intValue);
}

TEST_F(C09Test, player_only_encounter_ignores_a_hostile_non_party_creature) {
    auto encounter = addEncounter({
        Gff::Field::newByte("Active", 1),
        Gff::Field::newByte("PlayerOnly", 1),
        Gff::Field::newInt("MaxCreatures", 1),
        Gff::Field::newInt("RecCreatures", 1),
        Gff::Field::newList("CreatureList", creatureList({{"x", 1.0f, false}}))});
    addCreature("stranger", glm::vec3(5.0f, 5.0f, 0.0f), Faction::Player);
    encounter->update(0.0f);
    EXPECT_FALSE(encounter->isStarted());
}

TEST_F(C09Test, encounter_is_not_set_off_by_a_creature_friendly_to_its_faction) {
    auto encounter = addEncounter({
        Gff::Field::newByte("Active", 1),
        Gff::Field::newByte("PlayerOnly", 0),
        Gff::Field::newInt("MaxCreatures", 1),
        Gff::Field::newInt("RecCreatures", 1),
        Gff::Field::newList("CreatureList", creatureList({{"x", 1.0f, false}}))});
    addCreature("ally", glm::vec3(5.0f, 5.0f, 0.0f), Faction::Hostile1);
    encounter->update(0.0f);
    EXPECT_FALSE(encounter->isStarted());
}

TEST_F(C09TslTest, set_encounter_active_spawns_at_once_for_an_occupant) {
    auto player = addPlayer(glm::vec3(5.0f, 5.0f, 0.0f));
    auto encounter = addEncounter({
        Gff::Field::newByte("Active", 0),
        Gff::Field::newByte("PlayerOnly", 1),
        Gff::Field::newInt("MaxCreatures", 1),
        Gff::Field::newInt("RecCreatures", 1),
        Gff::Field::newList("CreatureList", creatureList({{"shyrack", 6.0f, false}}))});
    encounter->update(0.0f); // inactive, so nothing
    EXPECT_FALSE(encounter->isStarted());
    EXPECT_EQ(0, call("GetEncounterActive", {Variable::ofObject(encounter->id())}).intValue);

    call("SetEncounterActive", {Variable::ofInt(1), Variable::ofObject(encounter->id())});

    EXPECT_EQ(1, call("GetEncounterActive", {Variable::ofObject(encounter->id())}).intValue);
    EXPECT_TRUE(encounter->isStarted());
    EXPECT_EQ(1u, encounter->pendingSpawns().size());
}

TEST_F(C09Test, set_encounter_active_on_a_creature_does_nothing) {
    auto creature = addCreature("end_bridgesith", glm::vec3(0.0f));
    call("SetEncounterActive", {Variable::ofInt(1), Variable::ofObject(creature->id())});
    EXPECT_EQ(0, call("GetEncounterActive", {Variable::ofObject(creature->id())}).intValue);
}

TEST_F(C09Test, set_encounter_active_defaults_to_the_caller) {
    auto encounter = addEncounter({Gff::Field::newByte("Active", 0)});
    call("SetEncounterActive", {Variable::ofInt(1), Variable::ofObject(kObjectSelf)}, encounter);
    EXPECT_TRUE(encounter->isActive());
}

// Upstream: a spawned creature leaving its encounter (its death does that)
// takes it off the count; the last one exhausts the encounter, which switches
// it off and raises OnExhausted with the queued events.
TEST_F(C09Test, last_spawned_death_exhausts_and_switches_the_encounter_off) {
    auto player = addPlayer(glm::vec3(5.0f, 5.0f, 0.0f));
    auto encounter = addEncounter({
        Gff::Field::newByte("Active", 1),
        Gff::Field::newByte("PlayerOnly", 1),
        Gff::Field::newByte("Started", 1),
        Gff::Field::newInt("NumberSpawned", 2),
        Gff::Field::newInt("MaxCreatures", 2),
        Gff::Field::newInt("RecCreatures", 2),
        Gff::Field::newResRef("OnExhausted", "c09_exhausted"),
        Gff::Field::newList("CreatureList", creatureList({{"g", 1.0f, false}}))});
    std::vector<std::shared_ptr<Creature>> spawned {addCreature("g", glm::vec3(1.0f)), addCreature("g", glm::vec3(2.0f))};
    for (auto &creature : spawned) {
        creature->joinEncounter(*encounter);
    }

    spawned[0]->leaveEncounter();
    _game->module()->dispatchDueSavedEvents();
    EXPECT_EQ(1, encounter->numberSpawned());
    EXPECT_EQ(0, requestCount("c09_exhausted"));

    spawned[1]->leaveEncounter();
    _game->module()->dispatchDueSavedEvents();
    EXPECT_EQ(0, encounter->numberSpawned());
    EXPECT_EQ(1, requestCount("c09_exhausted"));
    EXPECT_FALSE(encounter->isActive());
    EXPECT_FALSE(encounter->isStarted());

    // Switched off, it chooses no new wave while the player stays inside.
    encounter->update(0.0f);
    EXPECT_TRUE(encounter->pendingSpawns().empty());
}

// T4: retired C09Test.removing_a_spawned_creature_alive_does_not_exhaust: our dead-or-alive distinction is gone: upstream exhausts the encounter whenever its last spawned creature leaves (Encounter::removeSpawnedCreature); covered by C09Test.last_spawned_death_exhausts_and_switches_the_encounter_off

// A continuous encounter that resets re-arms once its reset time has passed
// since the exhaustion, on world time (upstream).
TEST_F(C09TslTest, resetting_encounter_rearms_after_reset_time) {
    auto player = addPlayer(glm::vec3(5.0f, 5.0f, 0.0f));
    // The exhaustion stamp needs both a day and a time of day.
    TestGameModule::advanceWorldTime(*_game, 24.0f * 60.0f * 60.0f + 10.0f);
    auto encounter = addEncounter({
        Gff::Field::newByte("Active", 1),
        Gff::Field::newByte("PlayerOnly", 1),
        Gff::Field::newByte("Started", 1),
        Gff::Field::newInt("NumberSpawned", 1),
        Gff::Field::newByte("Reset", 1),
        Gff::Field::newInt("ResetTime", 30),
        Gff::Field::newInt("Respawns", -1),
        Gff::Field::newInt("SpawnOption", 1),
        Gff::Field::newInt("MaxCreatures", 1),
        Gff::Field::newInt("RecCreatures", 1),
        Gff::Field::newList("CreatureList", creatureList({{"g", 1.0f, false}}))});
    auto spawned = addCreature("g", glm::vec3(1.0f));
    spawned->joinEncounter(*encounter);
    spawned->leaveEncounter();
    EXPECT_FALSE(encounter->isActive());

    TestGameModule::advanceWorldTime(*_game, 29.0f);
    encounter->update(0.0f);
    EXPECT_FALSE(encounter->isActive());
    TestGameModule::advanceWorldTime(*_game, 2.0f);
    encounter->update(0.0f); // re-armed; the player inside sets it off again
    EXPECT_TRUE(encounter->isActive());
    EXPECT_TRUE(encounter->isStarted());
    EXPECT_EQ(1u, encounter->pendingSpawns().size());
}

// TSL counts its wave by the creature list, so a fresh encounter arms without
// the K1 points budget. The test still needs a UTC to spawn and a room to place
// on; both are served here.
TEST_F(C09TslTest, encounter_spawns_stand_on_free_ground_near_their_point) {
    serveSpawnResources();
    auto player = addPlayer(glm::vec3(5.0f, 5.0f, 0.0f));
    auto encounter = addEncounter({
        Gff::Field::newByte("Active", 1),
        Gff::Field::newByte("PlayerOnly", 1),
        Gff::Field::newInt("MaxCreatures", 3),
        Gff::Field::newInt("RecCreatures", 3),
        Gff::Field::newList("CreatureList", creatureList({{"g", 1.0f, false}})),
        Gff::Field::newList("SpawnPointList", spawnPoints({glm::vec3(30.0f, 5.0f, 0.0f)}))});
    // The player steps inside: the entered signal records who is there and arms
    // the encounter, which then spawns one creature per update.
    encounter->updateOccupancy(player, true);
    _game->module()->dispatchDueSavedEvents();
    for (int i = 0; i < 4; ++i) {
        encounter->update(0.0f);
    }
    auto spawned = spawnedBy(*encounter);
    ASSERT_EQ(3u, spawned.size());
    // K2 behaviour: the point itself, then the nearest free ring spot.
    EXPECT_FLOAT_EQ(30.0f, spawned[0]->position().x);
    EXPECT_FLOAT_EQ(5.0f, spawned[0]->position().y);
    for (size_t i = 1; i < spawned.size(); ++i) {
        float offset = glm::distance(glm::vec2(spawned[i]->position()), glm::vec2(30.0f, 5.0f));
        EXPECT_GE(offset, 1.0f);
        EXPECT_LT(offset, 20.0f * 1.5f);
        for (size_t j = 0; j < i; ++j) {
            EXPECT_GT(glm::distance(spawned[i]->position(), spawned[j]->position()), 0.1f);
        }
    }
    (void)player;
}

TEST_F(C09TslTest, encounter_with_fewer_creatures_than_points_skips_to_the_second_point) {
    serveSpawnResources();
    auto player = addPlayer(glm::vec3(5.0f, 5.0f, 0.0f));
    auto encounter = addEncounter({
        Gff::Field::newByte("Active", 1),
        Gff::Field::newByte("PlayerOnly", 1),
        Gff::Field::newInt("MaxCreatures", 1),
        Gff::Field::newInt("RecCreatures", 1),
        Gff::Field::newList("CreatureList", creatureList({{"g", 1.0f, false}})),
        Gff::Field::newList("SpawnPointList", spawnPoints({glm::vec3(30.0f, 5.0f, 0.0f), glm::vec3(-30.0f, 5.0f, 0.0f)}))});
    encounter->updateOccupancy(player, true);
    _game->module()->dispatchDueSavedEvents();
    encounter->update(0.0f);
    encounter->update(0.0f);
    auto spawned = spawnedBy(*encounter);
    ASSERT_EQ(1u, spawned.size());
    // K2 quirk: the quota is 1 / 2 = 0, so the first creature moves on.
    EXPECT_FLOAT_EQ(-30.0f, spawned[0]->position().x);
    (void)player;
}

// T4: retired C09Test.encounter_spot_search_stays_within_20_m_of_its_origin: our Encounter::findSpawnSpot ring search is gone; upstream places spawns with Area::computeSafeLocation / findOpenSpotInSight

TEST_F(C09Test, encounter_loads_its_unplaced_creatures) {
    auto encounter = addEncounter({
        Gff::Field::newDword("LastSpawnDay", 0),
        Gff::Field::newDword("LastSpawnTime", 500),
        Gff::Field::newList("SpawnList", {
            Gff::Builder().field(Gff::Field::newResRef("SpawnResRef", "g1")).field(Gff::Field::newFloat("SpawnCR", 2.0f)).build(),
            Gff::Builder().field(Gff::Field::newResRef("SpawnResRef", "g2")).field(Gff::Field::newFloat("SpawnCR", 3.0f)).build()})});
    EXPECT_EQ((std::vector<std::string> {"g1", "g2"}), pendingResRefs(*encounter));
}

// --- GetIsInCombat, GetLastAttacker ----------------------------------------------

// TSL's bOnlyCountReal counts only combat the creature entered directly (upstream).
TEST_F(C09TslTest, get_is_in_combat_only_count_real_needs_direct_combat) {
    auto creature = addCreature("c", glm::vec3(0.0f));
    EXPECT_EQ(0, call("GetIsInCombat", {Variable::ofObject(creature->id())}).intValue);

    creature->setCombatState(true, CombatActivation::Indirect);
    EXPECT_EQ(1, call("GetIsInCombat", {Variable::ofObject(creature->id())}).intValue);
    EXPECT_EQ(0, call("GetIsInCombat", {Variable::ofObject(creature->id()), Variable::ofInt(1)}).intValue);

    creature->setCombatState(true, CombatActivation::Direct);
    EXPECT_EQ(1, call("GetIsInCombat", {Variable::ofObject(creature->id()), Variable::ofInt(1)}).intValue);
}

// Upstream: GetLastAttacker reads the attackee's saved LastAttacker, which an
// arriving attack sets.
TEST_F(C09Test, get_last_attacker_reads_the_attackee) {
    auto victim = addCreature("victim", glm::vec3(0.0f));
    auto attacker = addCreature("attacker", glm::vec3(1.0f, 0.0f, 0.0f), Faction::Player);
    auto bystander = addCreature("bystander", glm::vec3(2.0f, 0.0f, 0.0f));
    victim->receiveAttackEvent(std::nullopt, attacker->id());

    // From another object's script, oAttackee names whose attacker to read.
    EXPECT_EQ(attacker->id(), call("GetLastAttacker", {Variable::ofObject(victim->id())}, bystander).objectId);
    EXPECT_EQ(kObjectInvalid, call("GetLastAttacker", {Variable::ofObject(kObjectSelf)}, bystander).objectId);
    EXPECT_EQ(attacker->id(), call("GetLastAttacker", {Variable::ofObject(kObjectSelf)}, victim).objectId);
}

TEST_F(C09Test, get_last_attacker_is_the_latest_attack) {
    auto victim = addCreature("victim", glm::vec3(0.0f));
    auto older = addCreature("older", glm::vec3(1.0f, 0.0f, 0.0f), Faction::Player);
    auto latest = addCreature("event", glm::vec3(2.0f, 0.0f, 0.0f), Faction::Player);
    victim->receiveAttackEvent(std::nullopt, older->id());
    victim->receiveAttackEvent(std::nullopt, latest->id());

    EXPECT_EQ(latest->id(), call("GetLastAttacker", {Variable::ofObject(kObjectSelf)}, victim).objectId);
}

// --- Talent actions -----------------------------------------------------------------

TEST_F(C09Test, clearing_a_talent_cancels_the_action_it_dispatched) {
    auto jedi = addCreature("jedi", glm::vec3(0.0f));
    auto target = addCreature("target", glm::vec3(1.0f, 0.0f, 0.0f), Faction::Player);
    auto talent = std::make_shared<Talent>(TalentType::Feat, 91);
    auto action = _game->newAction<UseTalentOnObjectAction>(talent, target, *jedi);
    ASSERT_TRUE(action->subAction());
    jedi->addAction(action);

    jedi->clearAllActions();

    EXPECT_TRUE(action->subAction()->isCancelled());
    EXPECT_TRUE(jedi->actions().empty());
}

} // namespace
