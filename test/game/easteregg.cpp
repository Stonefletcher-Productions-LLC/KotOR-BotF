/* Copyright (c) 2026 The reone project contributors */

// Easter-egg stage props (easteregg.h): Jar Jar Binks in the Taris
// apartment. The table, the spawn (once, on the floor, behind the option),
// the inert rules (scripts never see him, nothing perceives or targets him,
// a click only floats a line) and the wire template. What a save keeps is in
// modulesnapshot.cpp, the co-op replica in coopnet.cpp.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <set>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/coopstandin.h"
#include "reone/game/easteregg.h"
#include "reone/game/game.h"
#include "reone/game/location.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/script/routines.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/scene/collision.h"
#include "reone/scene/node/dummy.h"
#include "reone/scene/node/model.h"
#include "reone/script/executioncontext.h"
#include "reone/script/variable.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace reone::script;
using namespace testing;

// The table

TEST(StageProp, jar_jar_stands_in_the_taris_apartment_and_nowhere_else) {
    auto wanted = stagePropsWanted("tar_m02af", true);
    ASSERT_EQ(1u, wanted.size());
    const auto &row = stagePropRows().at(wanted[0]);
    EXPECT_STREQ("Jar Jar Binks", row.name);
    EXPECT_EQ(48, row.appearance) << "appearance.2da Alien_Twilek_Male_01: the orange Twi'lek outfit";
    EXPECT_EQ(64, row.head) << "heads.2da twilek_m02, the orange Twi'lek head";
    EXPECT_EQ(wanted, stagePropsWanted("TAR_M02AF", true)) << "whatever the case";
    EXPECT_TRUE(stagePropsWanted("tar_m02af", false).empty()) << "the option off";
    EXPECT_TRUE(stagePropsWanted("tar_m02aa", true).empty());
    EXPECT_TRUE(stagePropsWanted("danm14aa", true).empty());
}

TEST(StageProp, every_row_is_well_formed) {
    std::set<std::string> keys;
    for (int i = 0; i < static_cast<int>(stagePropRows().size()); ++i) {
        const auto &row = stagePropRows()[i];
        EXPECT_TRUE(keys.insert(row.key).second) << "one key per row: " << row.key;
        EXPECT_TRUE(isCoopTemplateName(stagePropTemplate(i))) << stagePropTemplate(i) << ": the wire takes it";
        EXPECT_EQ(i, stagePropRowForTemplate(stagePropTemplate(i)));
        EXPECT_FALSE(std::string(row.name).empty());
        EXPECT_GE(row.appearance, 0);
        EXPECT_GE(row.head, -1);
        EXPECT_FALSE(row.lines.empty()) << "a click says something";
        for (const char *line : row.lines) {
            EXPECT_FALSE(std::string(line).empty());
        }
    }
}

TEST(StageProp, jar_jar_is_made_gungan_by_his_face_bones) {
    const auto &row = stagePropRows().at(stagePropsWanted("tar_m02af", true).at(0));
    std::set<std::string> nodes;
    for (const auto &shape : row.shape) {
        EXPECT_TRUE(nodes.insert(shape.node).second) << "one shape per node: " << shape.node;
        for (int i = 0; i < 3; ++i) {
            EXPECT_GT(shape.scale[i], 0.0f) << shape.node;
            EXPECT_LT(std::abs(shape.offset[i]), 0.2f) << shape.node << ": a nudge, not a teleport";
        }
    }
    // The bill: upper mouth and jaw well forward (+y) and drooping (-z).
    for (const char *bill : {"f_um_g", "f_jaw_g"}) {
        auto it = std::find_if(row.shape.begin(), row.shape.end(), [bill](const StagePropShape &s) { return std::string(s.node) == bill; });
        ASSERT_NE(row.shape.end(), it) << bill;
        EXPECT_GE(it->offset.y, 0.1f) << bill;
        EXPECT_LT(it->offset.z, 0.0f) << bill;
    }
    // Eyes up on top, bigger.
    for (const char *eye : {"eyeLA", "eyeRA"}) {
        auto it = std::find_if(row.shape.begin(), row.shape.end(), [eye](const StagePropShape &s) { return std::string(s.node) == eye; });
        ASSERT_NE(row.shape.end(), it) << eye;
        EXPECT_GT(it->offset.z, 0.0f) << eye;
        EXPECT_GT(it->scale.x, 1.0f) << eye;
    }
}

TEST(StageProp, jar_jar_has_a_tacky_neon_sign_over_his_head) {
    const auto &sign = stagePropRows().at(stagePropsWanted("tar_m02af", true).at(0)).sign;
    ASSERT_TRUE(sign.text);
    EXPECT_STREQ("JAR JAR WILL DESTROY THE UNIVERSE", sign.text);
    ASSERT_TRUE(sign.subtext);
    EXPECT_STREQ("(BY ACCIDENT)", sign.subtext);
    EXPECT_GT(sign.height, 2.1f) << "over his head and its bulges";
    EXPECT_LT(sign.height, 3.0f) << "under the apartment ceiling";
    EXPECT_GT(glm::length(sign.colour), 0.9f) << "bright neon";
    EXPECT_GT(glm::length(sign.subtextColour), 0.9f);
    EXPECT_NE(sign.colour, sign.subtextColour) << "two tube colours";
}

TEST(StageProp, the_sign_hums_stutters_off_now_and_then_and_blinks_its_small_line) {
    int samples = 0;
    int dark = 0;
    int smallDark = 0;
    for (float t = 0.0f; t < 6.0f; t += 0.01f) {
        auto frame = stagePropSignFrame(t);
        ++samples;
        if (frame.lit) {
            EXPECT_GE(frame.glow, 0.79f) << t;
            EXPECT_LE(frame.glow, 1.0f) << t;
        } else {
            EXPECT_EQ(0.0f, frame.glow) << t;
            ++dark;
        }
        smallDark += frame.smallLit ? 0 : 1;
    }
    EXPECT_GT(dark, 0) << "it stutters off in each cycle";
    EXPECT_LT(dark, samples / 10) << "but it is on most of the time";
    EXPECT_GT(smallDark, samples / 5) << "the small line blinks";
    EXPECT_LT(smallDark, samples / 2);
    // Deterministic and periodic.
    for (float t : {0.5f, 4.03f, 4.2f, 5.9f}) {
        auto a = stagePropSignFrame(t);
        auto b = stagePropSignFrame(t + 60.0f);
        EXPECT_EQ(a.lit, b.lit) << t;
        EXPECT_EQ(a.smallLit, b.smallLit) << t;
        EXPECT_NEAR(a.glow, b.glow, 1e-3f) << t;
    }
    EXPECT_FALSE(stagePropSignFrame(4.03f).lit);
    EXPECT_TRUE(stagePropSignFrame(1.0f).lit);
}

TEST(StageProp, a_template_names_a_row_only_with_the_prefix_and_a_known_key) {
    EXPECT_EQ(0, stagePropRowForTemplate("coop_egg_jarjar"));
    EXPECT_EQ(-1, stagePropRowForTemplate("coop_egg_"));
    EXPECT_EQ(-1, stagePropRowForTemplate("coop_egg_nobody"));
    EXPECT_EQ(-1, stagePropRowForTemplate("jarjar"));
    EXPECT_EQ(-1, stagePropRowForTemplate("p_carth"));
    EXPECT_EQ(-1, stagePropRowForTemplate(""));
}

// The stage prop

namespace {

std::shared_ptr<TwoDA> table(const std::vector<std::string> &columns, const std::vector<std::vector<std::string>> &rows) {
    TwoDA::Builder builder;
    builder.columns(columns);
    for (const auto &row : rows) {
        builder.row(row);
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

class StagePropTest : public Test {
protected:
    void SetUp() override {
        _engine.init();
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        _game->initLocalServices();
        _routines = std::make_unique<Routines>(GameID::KotOR, _game.get(), &_engine.services());
        _routines->init();
        ON_CALL(_engine.sceneModule().graphs(), get(_)).WillByDefault(ReturnRef(_sceneGraph));
        ON_CALL(_sceneGraph, testElevation(_, _))
            .WillByDefault(Invoke([](const glm::vec3 &position, scene::Collision &collision) {
                collision.intersection = glm::vec3(position.x, position.y, 0.25f);
                collision.user = nullptr;
                return true;
            }));
        // Upstream reads appearance.2da while it loads a look: rows up to his.
        std::vector<std::vector<std::string>> appearanceRows(500, {"S", "1", "1", "-1", "", "", ""});
        ON_CALL(_engine.resourceModule().twoDas(), get("appearance"))
            .WillByDefault(Return(table({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex"}, appearanceRows)));
        _engine.options().game.easterEggs = true;

        _area = _game->newArea();
        TestGameModule::setActiveModuleArea(*_game, _area);
        _player = _game->newCreature();
        _player->setTag("player");
        _player->setFaction(Faction::Player);
        _player->setPosition(glm::vec3(0.0f));
        _area->add(_player);
        _game->party().addMember(kNpcPlayer, _player);
        _game->party().setPlayer(_player);
        _game->stageProps().lenient = true; // the test engine has no screens
    }

    void enterModule(const std::string &name) {
        auto ifo = Gff::Builder()
                       .field(Gff::Field::newCExoLocString("Mod_Name", -1, name))
                       .field(Gff::Field::newResRef("Mod_Entry_Area", "entryarea"))
                       .build();
        TestGameModule::loadModuleInfo(*_game->module(), name, *ifo);
    }

    std::vector<std::shared_ptr<Creature>> props() {
        std::vector<std::shared_ptr<Creature>> result;
        for (const auto &object : _area->getObjectsByType(ObjectType::Creature)) {
            auto creature = std::static_pointer_cast<Creature>(object);
            if (creature->isStageProp() && !_area->isObjectPendingDestruction(*creature)) {
                result.push_back(creature);
            }
        }
        return result;
    }

    std::shared_ptr<Creature> jarJar() {
        enterModule("tar_m02af");
        _game->stageProps().update(*_game);
        auto found = props();
        return found.size() == 1 ? found[0] : nullptr;
    }

    std::shared_ptr<Creature> addCreature(const std::string &tag, glm::vec3 position, Faction faction = Faction::Hostile1) {
        auto creature = _game->newCreature();
        creature->setTag(tag);
        creature->setPosition(position);
        creature->setFaction(faction);
        // An NPC record (upstream creatures start as PCs) with hit points: alive.
        creature->setPC(false);
        creature->setMaxHitPoints(10);
        creature->setCurrentHitPoints(10);
        _area->add(creature);
        return creature;
    }

    Variable call(const std::string &name, std::vector<Variable> args, const std::shared_ptr<Object> &caller = nullptr) {
        _execution.args.erase(
            std::remove_if(_execution.args.begin(), _execution.args.end(), [](const Argument &arg) { return arg.kind == ArgKind::Caller; }),
            _execution.args.end());
        if (caller) {
            _execution.args.insert(_execution.args.begin(), Argument(ArgKind::Caller, Variable::ofObject(caller->id())));
        }
        _execution.routines = _routines.get();
        return _routines->get(_routines->getIndexByName(name)).invoke(args, _execution);
    }

    TestEngine _engine;
    StubConsole _console;
    NiceMock<scene::MockSceneGraph> _sceneGraph;
    std::unique_ptr<Game> _game;
    std::unique_ptr<Routines> _routines;
    std::shared_ptr<Area> _area;
    std::shared_ptr<Creature> _player;
    ExecutionContext _execution;
};

} // namespace

TEST_F(StagePropTest, jar_jar_is_spawned_once_at_the_apartment_spot_on_the_floor) {
    auto prop = jarJar();
    ASSERT_TRUE(prop);
    const auto &row = stagePropRows().at(stagePropsWanted("tar_m02af", true).at(0));
    EXPECT_EQ("Jar Jar Binks", prop->name());
    EXPECT_EQ(48, prop->appearance()) << "the orange Twi'lek outfit";
    EXPECT_EQ(64, prop->headRow()) << "the orange Twi'lek head, not the outfit's own (62)";
    EXPECT_FALSE(prop->getEquippedItem(InventorySlots::body)) << "the outfit is the appearance's own body";
    EXPECT_FLOAT_EQ(row.x, prop->position().x);
    EXPECT_FLOAT_EQ(row.y, prop->position().y);
    EXPECT_FLOAT_EQ(0.25f, prop->position().z) << "on the walkmesh";
    EXPECT_EQ(std::string(kStagePropTag), prop->tag()) << "a tag no script keys on";
    EXPECT_EQ(std::vector<int> {0}, _game->stageProps().active());
    EXPECT_EQ(prop, _game->stageProps().creatureFor(*_game, 0));

    // Later looks do not add a second one.
    for (int i = 0; i < 3; ++i) {
        _game->stageProps().update(*_game);
    }
    EXPECT_EQ(1u, props().size());
}

TEST_F(StagePropTest, he_is_inert_a_puppet_with_nothing_to_run_and_outside_the_party) {
    auto prop = jarJar();
    ASSERT_TRUE(prop);
    EXPECT_TRUE(prop->isPuppet());
    EXPECT_FALSE(_game->party().isMember(*prop)) << "not in the party";
    EXPECT_EQ(1, _game->party().getSize());
    EXPECT_TRUE(prop->conversation().empty()) << "not recruitable, nothing to talk about";
    EXPECT_TRUE(prop->plotFlag()) << "nothing can hurt him";
    EXPECT_EQ(Faction::Player, prop->faction()) << "no hostile's enemy";
    EXPECT_TRUE(prop->getOnHeartbeat().empty());
    EXPECT_TRUE(prop->getOnDialogue().empty());
    EXPECT_TRUE(prop->getOnDisturbed().empty());
    EXPECT_TRUE(prop->getOnEndDialogue().empty());
    EXPECT_TRUE(prop->getOnSpellAt().empty());
    EXPECT_TRUE(prop->getOnEndRound().empty());
    EXPECT_TRUE(isUnsavedObject(*prop)) << "never written into a save";
}

TEST_F(StagePropTest, the_option_removes_him_and_brings_him_back) {
    ASSERT_TRUE(jarJar());
    _engine.options().game.easterEggs = false;
    _game->stageProps().update(*_game);
    EXPECT_TRUE(props().empty());
    EXPECT_TRUE(_game->stageProps().active().empty());

    _engine.options().game.easterEggs = true;
    _game->stageProps().update(*_game);
    EXPECT_EQ(1u, props().size());
}

TEST_F(StagePropTest, his_sign_hangs_over_his_head_while_he_stands_there) {
    EXPECT_TRUE(stagePropSigns(*_game).empty()) << "no prop, no sign";
    auto prop = jarJar();
    ASSERT_TRUE(prop);
    auto signs = stagePropSigns(*_game);
    ASSERT_EQ(1u, signs.size()) << "one sign, over him only";
    EXPECT_EQ(prop->id(), signs[0].creatureId);
    ASSERT_TRUE(signs[0].sign);
    EXPECT_STREQ("JAR JAR WILL DESTROY THE UNIVERSE", signs[0].sign->text);
    EXPECT_FLOAT_EQ(prop->position().x, signs[0].anchor.x);
    EXPECT_FLOAT_EQ(prop->position().y, signs[0].anchor.y);
    EXPECT_FLOAT_EQ(prop->position().z + signs[0].sign->height, signs[0].anchor.z);

    prop->setVisible(false);
    EXPECT_TRUE(stagePropSigns(*_game).empty()) << "hidden, no sign";
    prop->setVisible(true);

    _engine.options().game.easterEggs = false;
    _game->stageProps().update(*_game);
    EXPECT_TRUE(stagePropSigns(*_game).empty()) << "the option off takes the sign with him";
}

TEST_F(StagePropTest, the_option_off_from_the_start_never_spawns_him) {
    _engine.options().game.easterEggs = false;
    EXPECT_FALSE(jarJar());
    EXPECT_TRUE(props().empty());
}

TEST_F(StagePropTest, another_module_gets_none_and_a_spot_without_floor_waits_for_it) {
    enterModule("tar_m02aa");
    _game->stageProps().update(*_game);
    EXPECT_TRUE(props().empty());

    enterModule("tar_m02af");
    ON_CALL(_sceneGraph, testElevation(_, _)).WillByDefault(Return(false));
    _game->stageProps().update(*_game);
    EXPECT_TRUE(props().empty()) << "a spot the walkmesh does not have gets no prop";

    // The room streams in later: he turns up then, once.
    ON_CALL(_sceneGraph, testElevation(_, _))
        .WillByDefault(Invoke([](const glm::vec3 &position, scene::Collision &collision) {
            collision.intersection = glm::vec3(position.x, position.y, 0.25f);
            collision.user = nullptr;
            return true;
        }));
    _game->stageProps().update(*_game);
    EXPECT_EQ(1u, props().size());
    _game->stageProps().update(*_game);
    EXPECT_EQ(1u, props().size());
}

TEST_F(StagePropTest, script_searches_never_find_him) {
    auto prop = jarJar();
    ASSERT_TRUE(prop);
    auto bystander = addCreature("bystander", prop->position() + glm::vec3(3.0f, 0.0f, 0.0f), Faction::Player);
    addCreature("hostile", prop->position() + glm::vec3(30.0f, 0.0f, 0.0f), Faction::Hostile1);

    // Nearest object of the creature type, from beside him.
    auto nearestObject = call("GetNearestObject", {Variable::ofInt(1), Variable::ofObject(prop->id()), Variable::ofInt(1)}, _player);
    EXPECT_NE(prop->id(), nearestObject.objectId);
    // Objects in the area: every creature but him.
    std::set<uint32_t> seen;
    uint32_t id = call("GetFirstObjectInArea", {Variable::ofObject(_area->id()), Variable::ofInt(1)}, _player).objectId;
    while (id != kObjectInvalid && seen.size() < 16) {
        seen.insert(id);
        id = call("GetNextObjectInArea", {Variable::ofObject(_area->id()), Variable::ofInt(1)}, _player).objectId;
    }
    EXPECT_EQ(0u, seen.count(prop->id()));
    EXPECT_EQ(1u, seen.count(bystander->id()));
    // Objects in a shape around him.
    std::vector<Variable> shape {Variable::ofInt(4), Variable::ofFloat(2.0f),
                                 Variable::ofLocation(std::make_shared<Location>(prop->position(), 0.0f)), Variable::ofInt(0),
                                 Variable::ofInt(1), Variable::ofVector(glm::vec3(0.0f))};
    EXPECT_EQ(kObjectInvalid, call("GetFirstObjectInShape", shape, _player).objectId);
    // A faction loop over the Player faction: not him.
    std::set<uint32_t> members;
    uint32_t member = call("GetFirstFactionMember", {Variable::ofObject(_player->id()), Variable::ofInt(0)}, _player).objectId;
    while (member != kObjectInvalid && members.size() < 16) {
        members.insert(member);
        member = call("GetNextFactionMember", {Variable::ofObject(_player->id()), Variable::ofInt(0)}, _player).objectId;
    }
    EXPECT_EQ(0u, members.count(prop->id()));
    for (const auto &creature : _area->getFactionMembers(Faction::Player)) {
        EXPECT_NE(prop, creature) << "no faction's member";
    }
    // The nearest creature to a spot beside him.
    auto nearest = _area->getNearestCreatureToLocation(Location(prop->position(), 0.0f), {{CreatureType::IsAlive, 1}}, 0);
    if (nearest) {
        EXPECT_NE(prop->id(), nearest->id());
    }
}

TEST_F(StagePropTest, nothing_perceives_him_and_he_perceives_nothing) {
    auto prop = jarJar();
    ASSERT_TRUE(prop);
    auto guard = addCreature("guard", prop->position() + glm::vec3(2.0f, 0.0f, 0.0f), Faction::Hostile1);
    _area->refreshPerceptionFor(*prop);
    _area->refreshPerceptionFor(*guard);
    EXPECT_FALSE(guard->perception().sees(prop->id()));
    EXPECT_FALSE(guard->perception().hears(prop->id()));
    EXPECT_FALSE(prop->perception().sees(guard->id()));
}

TEST_F(StagePropTest, a_click_floats_one_of_his_lines_and_does_nothing_else) {
    auto prop = jarJar();
    ASSERT_TRUE(prop);
    ASSERT_TRUE(_game->module());
    _engine.options().game.feedback.floatingNumbers = true;
    const auto &lines = stagePropRows().at(0).lines;
    TestGameModule::clickCreature(*_game->module(), prop);
    EXPECT_TRUE(_player->actions().empty()) << "no attack, no walk, no conversation";
    EXPECT_EQ(Game::Screen::None, _game->currentScreen()) << "no dialogue opened";
    int floating = 0;
    for (const char *line : lines) {
        floating += _game->floatingText().hasText(prop->id(), line) ? 1 : 0;
    }
    EXPECT_EQ(1, floating) << "one of his lines floats over him";

    // The lines take turns: a full round shows each once.
    std::set<std::string> said;
    for (size_t i = 0; i < lines.size(); ++i) {
        said.insert(stagePropClicked(*_game, *prop));
    }
    EXPECT_EQ(lines.size(), said.size());
}

TEST_F(StagePropTest, with_floating_text_off_the_bark_bubble_says_it) {
    auto prop = jarJar();
    ASSERT_TRUE(prop);
    _engine.options().game.feedback.floatingNumbers = false;
    auto line = stagePropClicked(*_game, *prop);
    EXPECT_FALSE(line.empty());
    EXPECT_FALSE(_game->floatingText().hasText(prop->id(), line));
}

TEST_F(StagePropTest, the_area_unloading_forgets_him_and_the_next_visit_spawns_him_again) {
    ASSERT_TRUE(jarJar());

    auto next = _game->newArea();
    TestGameModule::replaceActiveModule(*_game, next);
    _game->stageProps().update(*_game); // no leader in the new module yet: nothing, and the director forgets
    EXPECT_TRUE(_game->stageProps().active().empty());
    _area = next;
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newCExoLocString("Mod_Name", -1, "tar_m02af"))
                   .field(Gff::Field::newResRef("Mod_Entry_Area", "entryarea"))
                   .build();
    TestGameModule::loadModuleInfo(*_game->module(), "tar_m02af", *ifo);
    auto player = _game->newCreature();
    player->setTag("player");
    _area->add(player);
    _game->party().addMember(kNpcPlayer, player);
    _game->party().setPlayer(player);
    _game->stageProps().update(*_game);
    EXPECT_EQ(1u, props().size());
}

// Live playtest (v0.2.17): the host never saw him. Presence (what the player
// is aware of: drawn and pickable) follows the controlled creature's
// perception, and nothing perceives him, so the host's own prop was absent
// while the guest's replica showed.
TEST_F(StagePropTest, he_is_drawn_and_pickable_though_nothing_perceives_him) {
    auto prop = jarJar();
    ASSERT_TRUE(prop);
    _area->refreshPerceptionFor(*_player); // a perception pass, and the presence after it
    EXPECT_FALSE(_player->perception().sees(prop->id())) << "still nobody sees him";
    EXPECT_TRUE(prop->isPresent()) << "but he is there on the host's screen";
}

// Live playtest (v0.2.17): the guest's replica was a plain Twi'lek. His look
// lives on the model, and the replica's first look update rebuilt it
// (Creature::setReplicaBodyLook -> updateModel), dropping the face shapes;
// nothing on a client put them back. Every rebuild now keeps the look.
TEST_F(StagePropTest, his_look_survives_his_model_being_rebuilt) {
    // His appearance row draws a body with two of his face bones, from a
    // scene graph that makes real nodes (kept alive here, as a graph would).
    std::vector<std::vector<std::string>> appearanceRows(500, {"S", "1", "1", "-1", "", "c_jarjar", ""});
    ON_CALL(_engine.resourceModule().twoDas(), get("appearance"))
        .WillByDefault(Return(table({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex"}, appearanceRows)));
    const glm::quat identity(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::vec3 billRest(0.0f, 0.05f, 1.6f);
    const glm::vec3 eyeRest(-0.03f, 0.08f, 1.7f);
    auto root = std::make_shared<graphics::ModelNode>(0, "root_node", glm::vec3(0.0f), identity, true, nullptr);
    auto bill = std::make_shared<graphics::ModelNode>(1, "f_um_g", billRest, identity, true, root.get());
    auto eye = std::make_shared<graphics::ModelNode>(2, "eyeLA", eyeRest, identity, true, root.get());
    root->addChild(bill);
    root->addChild(eye);
    auto body = std::make_shared<graphics::Model>("c_jarjar", 0, root, std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f);
    EXPECT_CALL(_engine.resourceModule().models(), get(_)).Times(AnyNumber());
    ON_CALL(_engine.resourceModule().models(), get("c_jarjar")).WillByDefault(Return(body));
    std::vector<std::shared_ptr<scene::SceneNode>> nodes;
    ON_CALL(_sceneGraph, newModel(_, _))
        .WillByDefault(Invoke([this, &nodes](std::shared_ptr<graphics::Model> model, scene::ModelUsage usage) {
            auto node = std::make_shared<scene::ModelSceneNode>(model, usage, _sceneGraph, _engine.services().graphics,
                                                                _engine.services().audio, _engine.services().resource);
            node->init();
            nodes.push_back(node);
            return node;
        }));
    ON_CALL(_sceneGraph, newDummy(_)).WillByDefault(Invoke([this, &nodes](graphics::ModelNode &modelNode) {
        auto node = std::make_shared<scene::DummySceneNode>(modelNode, _sceneGraph, _engine.services().graphics,
                                                            _engine.services().audio, _engine.services().resource);
        nodes.push_back(node);
        return node;
    }));
    const auto &row = stagePropRows().at(0);
    auto offsetOf = [&row](const std::string &name) {
        for (const auto &shape : row.shape) {
            if (name == shape.node) {
                return shape.offset;
            }
        }
        ADD_FAILURE() << name << " is not one of his shapes";
        return glm::vec3(0.0f);
    };
    auto expectAt = [](scene::ModelSceneNode &model, const std::string &name, glm::vec3 expected, const std::string &when) {
        auto *node = model.getNodeByName(name);
        ASSERT_TRUE(node) << when << ": " << name;
        const glm::vec3 local(node->localTransform()[3]);
        EXPECT_NEAR(expected.x, local.x, 1e-4f) << when << ": " << name;
        EXPECT_NEAR(expected.y, local.y, 1e-4f) << when << ": " << name;
        EXPECT_NEAR(expected.z, local.z, 1e-4f) << when << ": " << name;
    };
    auto expectDressed = [&](Creature &prop, const std::string &when) {
        auto model = std::dynamic_pointer_cast<scene::ModelSceneNode>(prop.sceneNode());
        ASSERT_TRUE(model) << when;
        ASSERT_TRUE(model->hiliteColor().has_value()) << when << ": tinted";
        EXPECT_FLOAT_EQ(row.tint.r, model->hiliteColor()->r) << when;
        EXPECT_FLOAT_EQ(row.tint.g, model->hiliteColor()->g) << when;
        EXPECT_FLOAT_EQ(row.tint.b, model->hiliteColor()->b) << when;
        expectAt(*model, "f_um_g", billRest + offsetOf("f_um_g"), when + ", the bill");
        expectAt(*model, "eyeLA", eyeRest + offsetOf("eyeLA"), when + ", the eye");
    };

    auto prop = jarJar();
    ASSERT_TRUE(prop);
    expectDressed(*prop, "spawned");

    // A co-op replica's first look update: the same node, a new node tree.
    prop->setReplicaBodyLook(0, 0);
    expectDressed(*prop, "the body look rebuilt his model in place");

    // An appearance load: a new model node altogether.
    auto before = prop->sceneNode();
    prop->loadAppearance();
    ASSERT_NE(before, prop->sceneNode()) << "a new model node";
    expectDressed(*prop, "a new model");
}
