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

#include <limits>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include "../fixtures/actionbar.h"

#include <limits>

#include "../fixtures/engine.h"

#include "reone/game/action/closedoor.h"
#include "reone/game/coopreplication.h"
#include "reone/game/coopsession.h"
#include "reone/game/action/attackobject.h"
#include "reone/game/action/useskill.h"
#include "reone/game/combat.h"
#include "reone/game/displayname.h"
#include "reone/system/randomutil.h"
#include "reone/game/action/movetolocation.h"
#include "reone/game/action/movetoobject.h"
#include "reone/game/action/docommand.h"
#include "reone/game/action/movetoobject.h"
#include "reone/game/action/movetopoint.h"
#include "reone/game/action/opencontainer.h"
#include "reone/game/action/opendoor.h"
#include "reone/game/action/startconversation.h"
#include "reone/game/action/unlockobject.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/effect/abilityincrease.h"
#include "reone/game/effect/bonusfeat.h"
#include "reone/game/effect/invisibility.h"
#include "reone/game/effect/trueseeing.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/location.h"
#include "reone/game/gui/actionbar.h"
#include "reone/game/gui/areatransition.h"
#include "reone/game/gui/chargen/iconselection.h"
#include "reone/game/gui/conversation.h"
#include "reone/game/gui/dialog.h"
#include "reone/game/gui/selectoverlay.h"
#include "reone/resource/k2merge.h"
#include "reone/resource/strings.h"
#include "reone/game/gui/hud.h"
#include "reone/game/gui/ingame.h"
#include "reone/game/gui/loadscreen.h"
#include "reone/game/gui/mainmenu.h"
#include "reone/game/gui/statussummary.h"
#include "reone/game/object/area.h"
#include "reone/game/object/camera/animated.h"
#include "reone/game/object/camera/dialog.h"
#include "reone/game/object/camera/firstperson.h"
#include "reone/game/object/camera/static.h"
#include "reone/game/object/camera/thirdperson.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/encounter.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/sound.h"
#include "reone/game/object/trigger.h"
#include "reone/game/object/waypoint.h"
#include "reone/game/pathfinder.h"
#include "reone/game/player.h"
#include "reone/game/reputes.h"
#include "reone/game/room.h"
#include "reone/game/script/routines.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/camera/perspective.h"
#include "reone/graphics/font.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/walkmesh.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/gui.h"
#include "reone/gui/tooltip.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/scene/collision.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/dummy.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/sound.h"
#include "reone/scene/node/trigger.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/script/executioncontext.h"
#include "reone/script/program.h"
#include "reone/system/exception/validation.h"

#include "../fixtures/engine.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

static SerializedIdentityContext testModuleIdentity() {
    return SerializedIdentityContext::moduleGraph("test-module");
}

static SerializedIdentityContext testDetachedIdentity() {
    return SerializedIdentityContext::detachedRecord("test-record");
}

namespace reone::game {

class TestStatusSummary : public StatusSummary {
public:
    using StatusSummary::StatusSummary;

    const std::string &resRef() const { return _resRef; }
    void injectGUI(std::shared_ptr<gui::IGUI> gui) { _gui = std::move(gui); }
    void setVisible(bool visible) { _visible = visible; }
    std::string formatDescription(
        StatusSummaryCategory category,
        const StatusSummaryEntry &entry,
        const std::string &authoredText) const {
        return descriptionText(category, entry, authoredText);
    }

    void captureDescription(
        StatusSummaryCategory category,
        std::shared_ptr<gui::Label> description) {
        auto &row = _rows[static_cast<size_t>(category)];
        row.description = std::move(description);
        row.descriptionExtent = row.description->extent();
        row.authoredText = row.description->text().text;
    }

    std::string formatCapturedDescription(
        StatusSummaryCategory category,
        const StatusSummaryEntry &entry) const {
        return descriptionText(
            category,
            entry,
            _rows[static_cast<size_t>(category)].authoredText);
    }
};

class TestConversation : public Conversation {
public:
    using Conversation::Conversation;

    void applyStatusSummaryEntriesForTest(const resource::Dialog::EntryReply &node) {
        applyStatusSummaryEntries(node);
    }

private:
    void setReplyLines(std::vector<std::string>) override {}
    void setMessage(std::string) override {}
};

class TestScaledControl : public gui::Control {
public:
    TestScaledControl(gui::IGUI &gui, TestEngine &engine) :
        Control(
            gui,
            gui::ControlType::Panel,
            engine.services().scene.graphs,
            engine.services().graphics,
            engine.services().resource) {
    }

    void setAuthoredGeometry(Extent extent, int borderDimension, int hilightDimension) {
        _authoredExtent = extent;
        _extent = extent;
        _authoredBorderDimension = borderDimension;
        _authoredHilightDimension = hilightDimension;
        _border = std::make_shared<Border>();
        _border->dimension = borderDimension;
        _hilight = std::make_shared<Border>();
        _hilight->dimension = hilightDimension;
    }
};

class MixedStuntTestAccess {
public:
    static void loadParticipants(DialogGUI &gui, const std::shared_ptr<resource::Dialog> &dialog) {
        gui._dialog = dialog;
        gui.loadStuntParticipants();
    }

    static size_t participantCount(const DialogGUI &gui) {
        return gui._participantByTag.size();
    }

    static std::shared_ptr<Creature> participantCreature(DialogGUI &gui, const std::string &tag) {
        return gui._participantByTag.at(tag).creature.resolve();
    }

    static std::shared_ptr<graphics::Model> participantModel(DialogGUI &gui, const std::string &tag) {
        return gui._participantByTag.at(tag).model;
    }

    static bool applyAnimation(DialogGUI &gui, const std::string &tag, int ordinal) {
        auto cut = DialogGUI::decodeCutAnimation(ordinal);
        return cut && gui.applyCutAnimation(tag, *cut);
    }

    static std::optional<DialogGUI::CutAnimation> decodeCut(int ordinal) {
        return DialogGUI::decodeCutAnimation(ordinal);
    }

    static void setOwner(DialogGUI &gui, std::shared_ptr<Object> owner) {
        gui._owner = std::move(owner);
    }

    static void updateAnimationsForEntry(DialogGUI &gui, const resource::Dialog::EntryReply &entry) {
        gui._currentEntry = &entry;
        gui.updateParticipantAnimations(entry);
    }

    static void finish(DialogGUI &gui) {
        gui.onFinish();
    }
};

} // namespace reone::game

namespace reone::game {


class HUDTestAccess {
public:
    static void setHealthControl(HUD &hud,
                                 std::shared_ptr<gui::IGUI> gui,
                                 std::shared_ptr<gui::Label> control) {
        hud._gui = std::move(gui);
        hud._controls.LBL_BACK1 = std::move(control);
    }

    static void setCapturePresentation(HUD &hud, bool presentation, bool combat, bool transition) {
        hud._capturePresentation = presentation;
        hud._captureCombatPresentation = combat;
        hud._captureTransitionPresentation = transition;
    }

    static std::tuple<bool, bool, bool> capturePresentation(const HUD &hud) {
        return {hud._capturePresentation, hud._captureCombatPresentation, hud._captureTransitionPresentation};
    }

};

} // namespace reone::game

std::pair<std::string, std::string> reone::game::TestGameModule::scheduledTransition(const Game &game) {
    return {game._nextModule, game._nextEntry};
}

void reone::game::TestGameModule::setActiveModuleArea(Game &game, std::shared_ptr<Area> area) {
    game._module = game.newModule();
    game._module->_area = std::move(area);
}

void reone::game::TestGameModule::setActiveModuleName(Game &game, const std::string &name) {
    game._module->_name = name;
}

void reone::game::TestGameModule::setCreatureMovementSpeeds(Creature &creature, float walk, float run) {
    creature._walkSpeed = walk;
    creature._runSpeed = run;
}

void reone::game::TestGameModule::replaceActiveModule(Game &game, std::shared_ptr<Area> area) {
    game._module.reset();
    game._module = game.newModule();
    game._module->_area = std::move(area);
}

void reone::game::TestGameModule::setRooms(Area &area, const std::vector<std::shared_ptr<Room>> &rooms, resource::Visibility visibility) {
    area._rooms.clear();
    for (const auto &room : rooms) {
        area._rooms[room->name()] = room;
    }
    area._visibility = std::move(visibility);
    area._visibilityGraph = true;
}

const void *reone::game::TestGameModule::activeModuleAddress(const Game &game) {
    return game._module.get();
}

void reone::game::TestGameModule::configurePointerSelection(
    Game &game,
    Area &area,
    StaticCamera &camera,
    const std::vector<std::shared_ptr<Object>> &objects) {

    game._cameraType = CameraType::Static;
    area._staticCamera = &camera;
    game._nearestObjects.clear();
    for (const auto &object : objects) {
        game._nearestObjects.push_back({RuntimeObjectRef<Object>(object), true, false, true});
    }
}

void reone::game::TestGameModule::setSceneNode(Object &object, std::shared_ptr<scene::SceneNode> node) {
    object._sceneNode = std::move(node);
}

size_t reone::game::TestGameModule::releasedBodyCount(const Area &area) {
    return area._fadingBodies.size() + area._corpses.size() + area._corpseBagBodies.size();
}

void reone::game::TestGameModule::setPerceptionRanges(
    Creature &creature,
    float sight,
    float hearing) {

    creature._perception.sightRange = sight;
    creature._perception.hearingRange = hearing;
}

void reone::game::TestGameModule::setOnNotice(
    Creature &creature,
    std::string script) {

    creature._onNotice = std::move(script);
}

void reone::game::TestGameModule::updatePerception(Area &area) {
    area.updatePerceptionPasses(0.0f, true);
}

void reone::game::TestGameModule::prepareFadeArrival(Game &game) {
    game._fadeArrival = game._globalFade.beginArrival();
    game._fadeArrivalModule = game._module;
    game._globalFade.finishLoading(game._fadeArrival);
}

void reone::game::TestGameModule::setDialogGUI(Game &game, std::unique_ptr<DialogGUI> dialog) {
    game._dialog = std::move(dialog);
}

std::pair<glm::vec3, float> reone::game::TestGameModule::resolveModuleEntry(
    Module &module,
    std::string entry,
    const glm::vec3 &defaultPosition,
    float defaultFacing) {

    module._info.entryPosition = defaultPosition;
    module._info.entryFacing = defaultFacing;
    glm::vec3 position;
    float facing = 0.0f;
    module.getEntryPoint(entry, position, facing);
    return {position, facing};
}

void reone::game::TestGameModule::deserializeInventory(Game &game, Gff &gff) {
    game.deserializeInventory(gff);
}

namespace {

class TestAreaTransition : public AreaTransition {
public:
    using AreaTransition::AreaTransition;
    using AreaTransition::preload;
};

class TestInGameMenu : public InGameMenu {
public:
    using InGameMenu::InGameMenu;
    using InGameMenu::preload;
};

class TestLoadingScreen : public LoadingScreen {
public:
    using LoadingScreen::LoadingScreen;
    using LoadingScreen::preload;
};

class TestMainMenu : public MainMenu {
public:
    using MainMenu::MainMenu;
    using MainMenu::preload;
};

class PresentationLifecycleConversation : public Conversation {
public:
    using Conversation::Conversation;

    int startCount {0};
    int finishCount {0};
    int entryCount {0};

private:
    void loadEntry(int, bool) override { ++entryCount; }
    void setReplyLines(std::vector<std::string>) override {}
    void setMessage(std::string) override {}
    void onStart() override { ++startCount; }
    void onFinish() override { ++finishCount; }
};

class RoutingConversation : public Conversation {
public:
    using Conversation::Conversation;

    int presentedEntryCount {0};
    std::vector<std::string> messages;

private:
    void setReplyLines(std::vector<std::string>) override {}
    void setMessage(std::string message) override { messages.push_back(std::move(message)); }
    void onLoadEntry() override { ++presentedEntryCount; }
};

class TestCreature : public Creature {
public:
    using Creature::Creature;

    void setSceneNode(std::shared_ptr<scene::SceneNode> node) {
        _sceneNode = std::move(node);
    }

    void setHitPointsForTest(int hitPoints) {
        _hitPoints = hitPoints;
        _maxHitPoints = hitPoints;
        _currentHitPoints = hitPoints;
    }
};

std::pair<std::string, std::string> scheduledTransition(TestEngine &engine, const Game &game) {
    return engine.gameModule().scheduledTransition(game);
}

std::shared_ptr<TwoDA> makeBaseItemsTable() {
    TwoDA::Builder builder;
    builder.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll",
                     "equipableslots", "itemclass", "numdice", "weapontype", "weaponwield",
                     "ammunitiontype", "bodyvar", "itemtype"});
    builder.row({"", "", "", "", "", "", "I_Credits", "", "", "", "", "", "23"});
    builder.row({"", "", "", "", "", "", "I_Datapad", "", "", "", "", "", ""});
    builder.row({"", "", "", "", "", "2", "I_Disguise", "", "", "", "-1", "", ""});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> makeLightsaberBaseItemsTable() {
    TwoDA::Builder builder;
    builder.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll",
                     "equipableslots", "itemclass", "numdice", "weapontype", "weaponwield",
                     "ammunitiontype", "bodyvar", "rangedweapon"});
    for (int i = 0; i <= 12; ++i) {
        if (i == 1) {
            builder.row({"1.5", "2", "2", "2", "4", "48", "w_stunbaton", "1", "1", "1", "-1", "", ""});
        } else if (i == 3) {
            builder.row({"1.5", "2", "2", "2", "6", "48", "w_vbroswrd", "1", "1", "2", "-1", "", ""});
        } else if (i == 8) {
            builder.row({"1.5", "2", "2", "2", "8", "48", "w_lghtsbr", "1", "1", "2", "-1", "", ""});
        } else if (i == 12) {
            builder.row({"23", "2", "2", "2", "6", "48", "w_blstrpstl", "1", "4", "4", "-1", "", "1"});
        } else {
            builder.row({"", "", "", "", "", "", "", "", "", "", "", "", ""});
        }
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> makeAppearanceTable() {
    TwoDA::Builder builder;
    builder.columns({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex", "creperspace"});
    builder.row({"S", "1", "1", "-1", "", "", "", "0.6"});
    builder.row({"S", "1", "1", "-1", "", "", "", "0.6"});
    builder.row({"S", "1", "1", "-1", "", "", "", "0.6"});
    // Row 3 is a body model rather than a creature model, so tests can cover
    // the humanoid side of the animation naming split.
    builder.row({"B", "1", "1", "-1", "", "", "", "0.6"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> makeReputeTable() {
    TwoDA::Builder builder;
    builder.columns({"label", "hostile_1", "friendly_1", "hostile_2", "friendly_2", "neutral"});
    builder.row({"Player", "0", "100", "0", "100", "50"});
    builder.row({"Hostile_1", "100", "0", "0", "0", "50"});
    builder.row({"Friendly_1", "0", "100", "0", "0", "50"});
    builder.row({"Hostile_2", "0", "0", "100", "0", "50"});
    builder.row({"Friendly_2", "0", "0", "0", "100", "50"});
    builder.row({"Neutral", "50", "50", "50", "50", "100"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> makeGenericDoorsTable() {
    TwoDA::Builder builder;
    builder.columns({"modelname"});
    builder.row({""});
    builder.row({"testdoor"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> makePlotTable() {
    TwoDA::Builder builder;
    builder.columns({"label", "xp"});
    builder.row({"journal_plot", "1000"});
    builder.row({"dialog_plot", "1000"});
    builder.row({"explicit_plot", "500"});
    return std::shared_ptr<TwoDA>(builder.build());
}

struct VitalityTestClass {
    NiceMock<MockStrings> strings;
    NiceMock<MockTwoDAs> twoDas;
    Classes classes {strings, twoDas};
    std::shared_ptr<CreatureClass> clazz;

    explicit VitalityTestClass(int hitDie, ClassType type = ClassType::Soldier) {
        TwoDA::Builder skills;
        auto skillsTable = std::shared_ptr<TwoDA>(skills.build());
        TwoDA::Builder saves;
        saves.columns({"level", "fortsave", "refsave", "willsave"})
            .row({"1", "0", "0", "0"});
        auto savesTable = std::shared_ptr<TwoDA>(saves.build());
        TwoDA::Builder attacks;
        attacks.columns({"bab"}).row({"0"});
        auto attacksTable = std::shared_ptr<TwoDA>(attacks.build());
        TwoDA::Builder defenses;
        defenses.columns({"def"}).row({"2"}).row({"2"});
        auto defensesTable = std::shared_ptr<TwoDA>(defenses.build());

        ON_CALL(twoDas, get("skills")).WillByDefault(Return(skillsTable));
        ON_CALL(twoDas, get("save")).WillByDefault(Return(savesTable));
        ON_CALL(twoDas, get("attack")).WillByDefault(Return(attacksTable));
        ON_CALL(twoDas, get("acbonus")).WillByDefault(Return(defensesTable));

        TwoDA::Builder classesTable;
        classesTable.columns({
            "name", "description", "hitdie", "skillpointbase",
            "str", "dex", "con", "int", "wis", "cha",
            "skillstable", "savingthrowtable", "attackbonustable",
            "armorclasscolumn", "featstable", "featgain", "spellgaintable"})
            .row({
                "0", "0", std::to_string(hitDie), "0",
                "10", "10", "10", "10", "10", "10",
                "unused", "save", "attack", "def", "", "", ""});

        clazz = std::make_shared<CreatureClass>(
            type, classes, strings, twoDas);
        clazz->load(*classesTable.build(), 0);
    }
};

std::shared_ptr<Gff> vitalityCreatureRecord(
    int baseHitPoints,
    int serializedCurrentHitPoints,
    int cachedMaxHitPoints,
    int constitution,
    int level,
    std::vector<FeatType> feats = {},
    bool isPC = false,
    std::vector<int> levelHitDice = {}) {
    auto classRecord = Gff::Builder()
                           .field(Gff::Field::newInt(
                               "Class", static_cast<int>(ClassType::Soldier)))
                           .field(Gff::Field::newShort("ClassLevel", level))
                           .build();
    std::vector<std::shared_ptr<Gff>> featRecords;
    for (auto feat : feats) {
        featRecords.push_back(
            Gff::Builder()
                .field(Gff::Field::newWord(
                    "Feat", static_cast<uint16_t>(feat)))
                .build());
    }
    Gff::Builder record;
    record.field(Gff::Field::newDword("ObjectId", 82))
        .field(Gff::Field::newShort("HitPoints", baseHitPoints))
        .field(Gff::Field::newShort(
            "CurrentHitPoints", serializedCurrentHitPoints))
        .field(Gff::Field::newShort("MaxHitPoints", cachedMaxHitPoints))
        .field(Gff::Field::newByte("IsPC", isPC))
        .field(Gff::Field::newByte("Con", constitution))
        .field(Gff::Field::newList("ClassList", {classRecord}))
        .field(Gff::Field::newList("FeatList", std::move(featRecords)))
        .field(Gff::Field::newDword("Appearance_Type", 0))
        .field(Gff::Field::newWord("SoundSetFile", 0xffff))
        .field(Gff::Field::newByte("BodyBag", 0xff))
        .field(Gff::Field::newByte("PerceptionRange", 0xff));
    // The player character's per-level hit dice.
    if (!levelHitDice.empty()) {
        std::vector<std::shared_ptr<Gff>> levels;
        for (int hitDie : levelHitDice) {
            levels.push_back(
                Gff::Builder()
                    .field(Gff::Field::newByte("LvlStatHitDie", hitDie))
                    .build());
        }
        record.field(Gff::Field::newList("LvlStatList", std::move(levels)));
    }
    return record.build();
}

std::shared_ptr<Gff> makeJournalWithPlotXP() {
    auto entry = std::make_shared<Gff>(
        0,
        std::vector<Gff::Field> {
            Gff::Field::newDword("ID", 70),
            Gff::Field::newFloat("XP_Percentage", 0.2f)});
    auto category = std::make_shared<Gff>(
        0,
        std::vector<Gff::Field> {
            Gff::Field::newCExoString("Tag", "journal_plot"),
            Gff::Field::newInt("PlotIndex", 0),
            Gff::Field::newList("EntryList", {entry})});
    return std::make_shared<Gff>(
        0xffffffff,
        std::vector<Gff::Field> {
            Gff::Field::newList("Categories", {category})});
}

// Obstruction reported by the shared testWalk stub. Null by default, so walking
// is unobstructed unless a test opts in through ScopedWalkObstruction.
scene::IUser *&walkObstruction() {
    static scene::IUser *obstruction = nullptr;
    return obstruction;
}

class ScopedWalkObstruction {
public:
    explicit ScopedWalkObstruction(scene::IUser &obstruction) {
        walkObstruction() = &obstruction;
    }

    ~ScopedWalkObstruction() {
        walkObstruction() = nullptr;
    }
};

scene::MockSceneGraph &testSceneGraph(TestEngine &engine) {
    static NiceMock<scene::MockSceneGraph> graph;
    // A real SceneGraph keeps every node it hands out alive in its own set, and
    // node trees rely on that: ModelSceneNode::buildNodeTree only keeps raw
    // pointers to the child nodes it asks the graph for. The factories below
    // have to retain them the same way.
    static std::vector<std::shared_ptr<scene::SceneNode>> createdNodes;
    static bool initialized = false;
    // The shared engine gets fresh mocks after every test, so the lookup that
    // hands this graph out is installed once per engine generation.
    static unsigned installedFor = 0;
    if (installedFor != engine.generation()) {
        // Expectations and default actions the previous test left on the
        // graph go with the engine's mocks; the nodes it made go too.
        Mock::VerifyAndClear(&graph);
        createdNodes.clear();
        initialized = false;
        EXPECT_CALL(engine.sceneModule().graphs(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(ReturnRef(graph));
        installedFor = engine.generation();
    }
    if (!initialized) {
        ON_CALL(graph, newCamera())
            .WillByDefault(Invoke([&engine]() {
                auto node = std::make_shared<scene::CameraSceneNode>(
                    graph,
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
                createdNodes.push_back(node);
                return node;
            }));
        ON_CALL(graph, newTrigger(_))
            .WillByDefault(Invoke([&engine](std::vector<glm::vec3> geometry) {
                return std::make_shared<scene::TriggerSceneNode>(
                    std::move(geometry),
                    graph,
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
            }));
        ON_CALL(graph, newModel(_, _))
            .WillByDefault(Invoke([&engine](std::shared_ptr<graphics::Model> model, scene::ModelUsage usage) {
                auto node = std::make_shared<scene::ModelSceneNode>(
                    model,
                    usage,
                    graph,
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
                createdNodes.push_back(node);
                node->init();
                return node;
            }));
        ON_CALL(graph, newWalkmesh(_))
            .WillByDefault(Invoke([&engine](std::shared_ptr<graphics::Walkmesh> walkmesh) {
                // init() is skipped on purpose: it uploads a debug-render mesh,
                // which needs the render thread. Collision only consults the
                // node's enabled flag and transform.
                auto node = std::make_shared<scene::WalkmeshSceneNode>(
                    walkmesh,
                    graph,
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
                createdNodes.push_back(node);
                return node;
            }));
        ON_CALL(graph, newDummy(_))
            .WillByDefault(Invoke([&engine](graphics::ModelNode &modelNode) {
                auto node = std::make_shared<scene::DummySceneNode>(
                    modelNode,
                    graph,
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
                createdNodes.push_back(node);
                return node;
            }));
        ON_CALL(graph, testWalk(_, _, _, _))
            .WillByDefault(Invoke([](const glm::vec3 &origin,
                                     const glm::vec3 &dest,
                                     const scene::IUser *excludeUser,
                                     scene::Collision &collision) {
                auto *obstruction = walkObstruction();
                if (!obstruction || obstruction == excludeUser) {
                    return false;
                }
                collision.user = obstruction;
                collision.intersection = dest;
                collision.normal = glm::vec3(0.0f, -1.0f, 0.0f);
                collision.material = 0;
                return true;
            }));
        // The ground is one room's walkable surface, material 0, at height 0.
        static std::shared_ptr<graphics::Walkmesh> roomWalkmesh {std::make_shared<graphics::Walkmesh>()};
        static auto room = std::make_shared<scene::WalkmeshSceneNode>(
            roomWalkmesh,
            graph,
            engine.services().graphics,
            engine.services().audio,
            engine.services().resource);
        ON_CALL(graph, findRoomWalkmesh(_))
            .WillByDefault(Return(room));
        ON_CALL(graph, findRoomFace(_, _, _))
            .WillByDefault(Return(std::optional<scene::RoomFace>(scene::RoomFace {0, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)})));
        initialized = true;
    }
    ON_CALL(static_cast<MockSurfaces &>(engine.services().game.surfaces), isWalkable(0))
        .WillByDefault(Return(true));
    return graph;
}

std::shared_ptr<graphics::Walkmesh> makeDoorWalkmesh() {
    auto walkmesh = std::make_shared<graphics::Walkmesh>();
    walkmesh->vertices = {
        glm::vec3(-2.0f, -0.5f, 0.0f),
        glm::vec3(2.0f, -0.5f, 3.0f),
        glm::vec3(2.0f, 0.5f, 0.0f)};
    walkmesh->normals = {
        glm::vec3(0.0f, 0.0f, 1.0f),
    };
    walkmesh->faces = {{0, 1, 2}};
    walkmesh->materials = {0};
    return walkmesh;
}

std::shared_ptr<Door> makeTransitionDoor(
    Game &game,
    TestEngine &engine,
    uint8_t linkedToFlags = 1,
    std::string linkedToModule = "destination_module",
    std::string linkedTo = "destination_waypoint",
    glm::vec3 position = glm::vec3(0.0f),
    float bearing = 0.0f) {

    testSceneGraph(engine);
    auto walkmesh = makeDoorWalkmesh();
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get("testdoor0", ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(walkmesh));

    auto gff = Gff::Builder()
                   .field(Gff::Field::newByte("GenericType", 1))
                   .field(Gff::Field::newByte("Static", 0))
                   .field(Gff::Field::newFloat("X", position.x))
                   .field(Gff::Field::newFloat("Y", position.y))
                   .field(Gff::Field::newFloat("Z", position.z))
                   .field(Gff::Field::newFloat("Bearing", bearing))
                   .field(Gff::Field::newByte("LinkedToFlags", linkedToFlags))
                   .field(Gff::Field::newResRef("LinkedToModule", std::move(linkedToModule)))
                   .field(Gff::Field::newCExoString("LinkedTo", std::move(linkedTo)))
                   .field(Gff::Field::newCExoLocString("TransitionDestin", -1, "Destination Area"))
                   .build();
    auto door = game.newDoor();
    door->deserialize(*gff, SerializedIdentityContext::templateResource());
    return door;
}

std::shared_ptr<Waypoint> addEntryWaypoint(
    Game &game,
    const std::shared_ptr<Area> &area,
    std::string tag,
    const glm::vec3 &position,
    float facing = 0.0f) {

    auto gff = Gff::Builder()
                   .field(Gff::Field::newCExoString("Tag", std::move(tag)))
                   .field(Gff::Field::newFloat("XPosition", position.x))
                   .field(Gff::Field::newFloat("YPosition", position.y))
                   .field(Gff::Field::newFloat("ZPosition", position.z))
                   .field(Gff::Field::newFloat("XOrientation", -glm::sin(facing)))
                   .field(Gff::Field::newFloat("YOrientation", glm::cos(facing)))
                   .build();
    auto waypoint = game.newWaypoint();
    waypoint->deserialize(*gff, SerializedIdentityContext::templateResource());
    area->add(waypoint);
    return waypoint;
}

// Door without linked-module metadata, so it blocks and opens without also
// generating a transition trigger.
std::shared_ptr<Door> makePlainDoor(
    Game &game,
    TestEngine &engine,
    bool locked = false,
    std::string onOpen = "",
    glm::vec3 position = glm::vec3(0.0f),
    bool notBlastable = false) {

    testSceneGraph(engine);
    auto walkmesh = makeDoorWalkmesh();
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get("testdoor0", ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(walkmesh));
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get("testdoor1", ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeDoorWalkmesh()));

    auto gff = Gff::Builder()
                   .field(Gff::Field::newByte("GenericType", 1))
                   .field(Gff::Field::newByte("Static", 0))
                   .field(Gff::Field::newByte("Locked", locked ? 1 : 0))
                   .field(Gff::Field::newShort("HP", 20))
                   .field(Gff::Field::newResRef("OnOpen", std::move(onOpen)))
                   .field(Gff::Field::newFloat("X", position.x))
                   .field(Gff::Field::newFloat("Y", position.y))
                   .field(Gff::Field::newFloat("Z", position.z))
                   .field(Gff::Field::newByte("NotBlastable", notBlastable ? 1 : 0))
                   .build();
    auto door = game.newDoor();
    door->deserialize(*gff, SerializedIdentityContext::templateResource());
    return door;
}

std::shared_ptr<Creature> makeMovingCreature(
    Game &game,
    TestEngine &engine,
    std::string onBlocked = "") {

    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    // Perception ranges come from the test; battle excitement is outside it.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("ranges"))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("excitedduration"))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get(_))
        .Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto gff = Gff::Builder()
                   .field(Gff::Field::newDword("Appearance_Type", 0))
                   .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                   .field(Gff::Field::newByte("BodyBag", 0xff))
                   .field(Gff::Field::newByte("PerceptionRange", 0xff))
                   .field(Gff::Field::newResRef("ScriptOnBlocked", std::move(onBlocked)))
                   .build();
    auto creature = game.newCreature();
    creature->deserialize(*gff, SerializedIdentityContext::templateResource());
    // Moving takes a creature that is standing: a party member at 0 hit points
    // is down and anyone else at 0 is dead. An ordinary creature's maximum is
    // its base hit points, which regeneration then keeps.
    creature->setPC(false);
    creature->setMaxHitPoints(10);
    creature->setCurrentHitPoints(10);
    return creature;
}

// One frame of a walk toward dest, as move actions take it: the step is
// tested for walls and creatures before the creature moves. A walk that has
// ended sets out afresh, straight at dest. True when the walk ended.
bool walkerStep(Area &area, Creature &creature, const glm::vec3 &dest, float dt = 1.0f) {
    if (!TestGameModule::hasAreaRuntimePath(creature)) {
        TestGameModule::setAreaRuntimeStraightPath(creature, area.pathfinder(), dest);
    }
    return creature.navigateTo(dest, false, 0.1f, dt);
}

// A trigger's two-metre square outline about its position.
std::vector<std::shared_ptr<Gff>> makeSquareTriggerGeometry() {
    std::vector<std::shared_ptr<Gff>> geometry;
    for (const auto &point : std::vector<glm::vec2> {
             {-1.0f, -1.0f},
             {-1.0f, 1.0f},
             {1.0f, 1.0f},
             {1.0f, -1.0f}}) {
        geometry.push_back(
            Gff::Builder()
                .field(Gff::Field::newFloat("PointX", point.x))
                .field(Gff::Field::newFloat("PointY", point.y))
                .field(Gff::Field::newFloat("PointZ", 0.0f))
                .build());
    }
    return geometry;
}

std::shared_ptr<Gff> makeTransitionTriggerGff(
    std::string linkedToModule,
    std::string linkedTo,
    std::string onEnter = "",
    std::optional<std::string> transitionDestin = std::nullopt) {

    Gff::Builder builder;
    builder.field(Gff::Field::newInt("Type", 1))
        .field(Gff::Field::newByte("LinkedToFlags", 2))
        .field(Gff::Field::newResRef("LinkedToModule", std::move(linkedToModule)))
        .field(Gff::Field::newCExoString("LinkedTo", std::move(linkedTo)))
        .field(Gff::Field::newList("Geometry", makeSquareTriggerGeometry()));
    if (!onEnter.empty()) {
        builder.field(Gff::Field::newResRef("ScriptOnEnter", std::move(onEnter)));
    }
    if (transitionDestin) {
        builder.field(Gff::Field::newCExoLocString("TransitionDestin", -1, std::move(*transitionDestin)));
    }
    return builder.build();
}

// A generic trigger, which runs its enter script; an area transition does not.
std::shared_ptr<Gff> makeEnterTriggerGff(std::string onEnter) {
    return Gff::Builder()
        .field(Gff::Field::newInt("Type", 0))
        .field(Gff::Field::newList("Geometry", makeSquareTriggerGeometry()))
        .field(Gff::Field::newResRef("ScriptOnEnter", std::move(onEnter)))
        .build();
}

std::shared_ptr<script::ScriptProgram> makeStartNewModuleScript(
    std::string module,
    std::string waypoint) {

    auto program = std::make_shared<script::ScriptProgram>("override_transition");
    for (int i = 0; i < 6; ++i) {
        program->add(script::Instruction::newCONSTS(""));
    }
    program->add(script::Instruction::newCONSTS(std::move(waypoint)));
    program->add(script::Instruction::newCONSTS(std::move(module)));
    program->add(script::Instruction::newACTION(509, 8)); // StartNewModule
    program->add(script::Instruction(script::InstructionType::RETN));
    return program;
}

std::shared_ptr<Gff> makeDisguiseItemGff(int appearance) {
    auto property = Gff::Builder()
                        .field(Gff::Field::newWord("PropertyName", static_cast<int>(ItemProperty::Disguise)))
                        .field(Gff::Field::newWord("Subtype", appearance))
                        .build();
    // An equipped entry names its slot by its struct type.
    return Gff::Builder()
        .type(1u << InventorySlots::body)
        .field(Gff::Field::newInt("BaseItem", 2))
        .field(Gff::Field::newList("PropertiesList", {std::move(property)}))
        .build();
}

std::shared_ptr<Item> makeItem(Game &game, std::string tag, int baseItem, int stackSize) {
    auto gff = Gff::Builder()
                   .field(Gff::Field::newCExoString("Tag", std::move(tag)))
                   .field(Gff::Field::newInt("BaseItem", baseItem))
                   .field(Gff::Field::newWord("StackSize", stackSize))
                   .build();
    auto item = game.newItem();
    item->deserialize(*gff, SerializedIdentityContext::templateResource());
    item->setDropable(true);
    return item;
}

std::shared_ptr<graphics::Animation> makeAnimation(
    std::string name,
    std::vector<graphics::Animation::Event> events = {}) {
    auto root = std::make_shared<graphics::ModelNode>(
        0,
        "root_node",
        glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        false,
        nullptr);
    root->vectorTracks()[graphics::ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    root->vectorTracks()[graphics::ControllerTypes::position].add(1.0f, glm::vec3(1.0f));
    return std::make_shared<graphics::Animation>(
        std::move(name),
        1.0f,
        0.0f,
        "root_node",
        std::move(root),
        std::move(events));
}

std::shared_ptr<graphics::Model> makeModel(
    std::string name,
    std::vector<std::shared_ptr<graphics::Animation>> animations,
    int classification = graphics::MdlClassification::other) {
    auto root = std::make_shared<graphics::ModelNode>(
        0,
        "root_node",
        glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        true,
        nullptr);
    return std::make_shared<graphics::Model>(
        std::move(name),
        classification,
        std::move(root),
        std::move(animations),
        "",
        1.0f);
}

std::shared_ptr<Dialog> makeRoutingDialog() {
    auto dialog = std::make_shared<Dialog>();
    dialog->startEntries.push_back(Dialog::EntryReplyLink {0});

    Dialog::EntryReply routing;
    routing.delay = -1;
    routing.cameraId = 0;
    routing.replies.push_back(Dialog::EntryReplyLink {0});
    dialog->entries.push_back(std::move(routing));

    Dialog::EntryReply visible;
    visible.text = "visible";
    visible.delay = 30;
    dialog->entries.push_back(std::move(visible));

    Dialog::EntryReply continuation;
    continuation.entries.push_back(Dialog::EntryReplyLink {1});
    dialog->replies.push_back(std::move(continuation));
    return dialog;
}

} // namespace

TEST(Creature, restores_the_creation_script_flag_only_from_a_saved_record) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits),
                getTextureByAppearance(_))
        .Times(AnyNumber());

    auto record = [](std::optional<uint8_t> creationScriptFired) {
        Gff::Builder builder;
        builder.field(Gff::Field::newDword("Appearance_Type", 0))
            .field(Gff::Field::newWord("SoundSetFile", 0xffff))
            .field(Gff::Field::newByte("BodyBag", 0xff))
            .field(Gff::Field::newByte("PerceptionRange", 0xff));
        if (creationScriptFired) {
            builder.field(Gff::Field::newByte(
                "CreatnScrptFird", *creationScriptFired));
        }
        return builder.build();
    };

    // A blueprint says nothing about creation, so the creature still owes its
    // OnSpawn. A save record is authoritative either way.
    auto blueprint = game.newCreature();
    blueprint->deserialize(
        *record(std::nullopt), SerializedIdentityContext::templateResource());
    EXPECT_FALSE(blueprint->spawnScriptFired());

    auto restoredSpawned = game.newCreature();
    restoredSpawned->deserialize(*record(1), testModuleIdentity());
    EXPECT_TRUE(restoredSpawned->spawnScriptFired());

    auto restoredUnspawned = game.newCreature();
    restoredUnspawned->deserialize(*record(0), testModuleIdentity());
    EXPECT_FALSE(restoredUnspawned->spawnScriptFired());
}

TEST(Creature, takes_the_record_portrait_resref_when_its_portrait_id_names_no_row) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto record = Gff::Builder()
                      .field(Gff::Field::newDword("Appearance_Type", 0))
                      .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                      .field(Gff::Field::newByte("BodyBag", 0xff))
                      .field(Gff::Field::newByte("PerceptionRange", 0xff))
                      .field(Gff::Field::newWord("PortraitId", static_cast<uint16_t>(Creature::kNoPortraitId)))
                      .field(Gff::Field::newResRef("Portrait", "po_custom"))
                      .build();
    auto creature = game.newCreature();
    creature->deserialize(*record, SerializedIdentityContext::templateResource());

    EXPECT_FALSE(creature->portraitId());
    EXPECT_EQ("po_custom", creature->portraitResRef());
    EXPECT_EQ("po_custom", creature->portraitResRefForGoodEvil());
}

TEST(Creature, shows_the_portrait_row_its_portrait_id_names_and_not_the_record_resref) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    std::vector<Portrait> rows(2);
    rows[1].resRef = "po_row";
    auto &portraits = static_cast<MockPortraits &>(engine.services().game.portraits);
    EXPECT_CALL(portraits, portraits()).WillRepeatedly(ReturnRef(rows));

    auto record = Gff::Builder()
                      .field(Gff::Field::newDword("Appearance_Type", 0))
                      .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                      .field(Gff::Field::newByte("BodyBag", 0xff))
                      .field(Gff::Field::newByte("PerceptionRange", 0xff))
                      .field(Gff::Field::newWord("PortraitId", 1))
                      .field(Gff::Field::newResRef("Portrait", "po_custom"))
                      .build();
    auto creature = game.newCreature();
    creature->deserialize(*record, SerializedIdentityContext::templateResource());

    EXPECT_EQ(std::optional<int>(1), creature->portraitId());
    EXPECT_TRUE(creature->portraitResRef().empty());
    EXPECT_EQ("po_row", creature->portraitResRefForGoodEvil());
    Mock::VerifyAndClearExpectations(&portraits);
}

// A script that activates a sound object starts its first sound at once. The
// node was found inaudible while the object was inactive, so it has to wait
// for the scene to tell again rather than skip that sound.
TEST(SoundObject, activating_forgets_the_audibility_found_while_inactive) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // The mock keeps the graph past the test, and the graph keeps its options.
    static graphics::GraphicsOptions graphicsOptions;
    auto graph = std::make_shared<scene::SceneGraph>(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    // A scene of its own, so other tests' expectations on the graphs still hold.
    const std::string sceneName {"sound_activation"};
    EXPECT_CALL(engine.sceneModule().graphs(), get(sceneName))
        .Times(AnyNumber())
        .WillRepeatedly([graph](const std::string &) -> scene::ISceneGraph & {
            return *graph;
        });
    auto record = Gff::Builder()
                      .field(Gff::Field::newByte("Active", 0))
                      .field(Gff::Field::newByte("Positional", 0))
                      .build();
    auto sound = game.newSound(sceneName);
    sound->deserialize(*record, SerializedIdentityContext::templateResource());
    auto node = std::static_pointer_cast<scene::SoundSceneNode>(sound->sceneNode());
    ASSERT_TRUE(node);
    node->setAudible(false);

    sound->setActive(true);

    EXPECT_TRUE(node->isEnabled());
    EXPECT_FALSE(node->isAudibilityKnown());
}

TEST(Conversation, should_finish_active_presentation_before_starting_replacement) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestGameModule::letConversationsSpeak(game);
    PresentationLifecycleConversation conversation(game, engine.services());
    auto first = std::make_shared<Dialog>();
    auto second = std::make_shared<Dialog>();
    auto firstOwner = game.newCreature();
    auto secondOwner = game.newCreature();
    first->startEntries.push_back(Dialog::EntryReplyLink {});
    second->startEntries.push_back(Dialog::EntryReplyLink {});

    conversation.start(first, firstOwner);
    EXPECT_TRUE(firstOwner->isInConversation());
    conversation.start(second, secondOwner);

    EXPECT_EQ(conversation.startCount, 2);
    EXPECT_EQ(conversation.entryCount, 2);
    EXPECT_EQ(conversation.finishCount, 1);
    EXPECT_FALSE(firstOwner->isInConversation());
    EXPECT_TRUE(secondOwner->isInConversation());

    conversation.cleanupForModuleTransition();
    EXPECT_FALSE(secondOwner->isInConversation());
}

TEST(EquipmentStack, reequips_a_restored_offhand_lightsaber_after_inventory_merge) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeLightsaberBaseItemsTable()));

    auto actor = game.newCreature();
    auto mainHand = makeItem(game, "g_w_lghtsbr01", 8, 1);
    auto offHand = makeItem(game, "g_w_lghtsbr01", 8, 1);
    auto inventorySaber = makeItem(game, "g_w_lghtsbr01", 8, 1);
    ASSERT_TRUE(mainHand->blueprintResRef().empty());
    ASSERT_TRUE(offHand->blueprintResRef().empty());
    ASSERT_TRUE(inventorySaber->blueprintResRef().empty());

    ASSERT_TRUE(actor->equip(InventorySlots::rightWeapon, mainHand));
    ASSERT_TRUE(actor->equip(InventorySlots::leftWeapon, offHand));
    actor->addItem(inventorySaber);

    ASSERT_TRUE(actor->moveEquippedItemTo(offHand, *actor));

    ASSERT_EQ(1u, actor->items().size());
    ASSERT_EQ(inventorySaber, actor->items().front());
    ASSERT_EQ(2, inventorySaber->stackSize());
    ASSERT_EQ(actor->id(), inventorySaber->owner());
    ASSERT_EQ(mainHand, actor->getEquippedItem(InventorySlots::rightWeapon));
    ASSERT_FALSE(actor->getEquippedItem(InventorySlots::leftWeapon));

    auto decision = evaluateEquipmentCandidate(
        *actor, InventorySlots::leftWeapon, inventorySaber.get());
    ASSERT_TRUE(decision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Equip, decision.action);

    auto candidate = takeEquipmentCandidate(game, *actor, inventorySaber);
    ASSERT_TRUE(candidate);
    EXPECT_NE(inventorySaber, candidate);
    EXPECT_EQ(1, inventorySaber->stackSize());
    EXPECT_EQ(8, candidate->baseItemType());
    EXPECT_EQ(1, candidate->stackSize());

    ASSERT_TRUE(actor->equip(InventorySlots::leftWeapon, candidate));
    EXPECT_EQ(mainHand, actor->getEquippedItem(InventorySlots::rightWeapon));
    EXPECT_EQ(candidate, actor->getEquippedItem(InventorySlots::leftWeapon));
    EXPECT_EQ(actor->id(), candidate->owner());
    EXPECT_EQ(1u, actor->items().size());
    EXPECT_EQ(1, actor->items().front()->stackSize());
}

TEST(EquipmentCompatibility, accepts_lightsaber_and_vibroblade_in_either_hand_order) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeLightsaberBaseItemsTable()));

    auto saberMainActor = game.newCreature();
    auto mainSaber = makeItem(game, "g_w_lghtsbr01", 8, 1);
    auto offVibroblade = makeItem(game, "g_w_vbroswrd01", 3, 1);
    ASSERT_TRUE(saberMainActor->equip(InventorySlots::rightWeapon, mainSaber));
    auto vibrobladeDecision = evaluateEquipmentCandidate(
        *saberMainActor, InventorySlots::leftWeapon, offVibroblade.get());
    ASSERT_TRUE(vibrobladeDecision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Equip, vibrobladeDecision.action);
    ASSERT_TRUE(saberMainActor->equip(InventorySlots::leftWeapon, offVibroblade));

    auto vibrobladeMainActor = game.newCreature();
    auto mainVibroblade = makeItem(game, "g_w_vbroswrd01", 3, 1);
    auto offSaber = makeItem(game, "g_w_lghtsbr01", 8, 1);
    ASSERT_TRUE(vibrobladeMainActor->equip(InventorySlots::rightWeapon, mainVibroblade));
    auto saberDecision = evaluateEquipmentCandidate(
        *vibrobladeMainActor, InventorySlots::leftWeapon, offSaber.get());
    ASSERT_TRUE(saberDecision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Equip, saberDecision.action);
    ASSERT_TRUE(vibrobladeMainActor->equip(InventorySlots::leftWeapon, offSaber));
}

TEST(EquipmentCompatibility, ranged_kind_change_replaces_the_main_hand) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeLightsaberBaseItemsTable()));

    auto saberMainActor = game.newCreature();
    auto mainSaber = makeItem(game, "g_w_lghtsbr01", 8, 1);
    auto offBlaster = makeItem(game, "g_w_blstrpstl001", 12, 1);
    ASSERT_TRUE(saberMainActor->equip(InventorySlots::rightWeapon, mainSaber));
    auto blasterDecision = evaluateEquipmentCandidate(
        *saberMainActor, InventorySlots::leftWeapon, offBlaster.get());
    ASSERT_TRUE(blasterDecision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Replace, blasterDecision.action);
    ASSERT_EQ(InventorySlots::rightWeapon, blasterDecision.actualSlot);

    auto blasterMainActor = game.newCreature();
    auto mainBlaster = makeItem(game, "g_w_blstrpstl001", 12, 1);
    auto offSaber = makeItem(game, "g_w_lghtsbr01", 8, 1);
    ASSERT_TRUE(blasterMainActor->equip(InventorySlots::rightWeapon, mainBlaster));
    auto saberDecision = evaluateEquipmentCandidate(
        *blasterMainActor, InventorySlots::leftWeapon, offSaber.get());
    ASSERT_TRUE(saberDecision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Replace, saberDecision.action);
    ASSERT_EQ(InventorySlots::rightWeapon, saberDecision.actualSlot);
}

TEST(EquipmentStack, equips_a_restored_stun_baton_stack_on_an_empty_party_member) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeLightsaberBaseItemsTable()));

    auto sharedInventory = game.newCreature();
    auto bastila = game.newCreature();
    auto batonStack = makeItem(game, "ptar_shockstick", 1, 3);
    ASSERT_TRUE(batonStack->blueprintResRef().empty());
    sharedInventory->addItem(batonStack);

    auto decision = evaluateEquipmentCandidate(
        *bastila, InventorySlots::rightWeapon, batonStack.get());
    ASSERT_TRUE(decision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Equip, decision.action);
    ASSERT_FALSE(bastila->getEquippedItem(InventorySlots::leftWeapon));

    auto candidate = takeEquipmentCandidate(game, *sharedInventory, batonStack);
    ASSERT_TRUE(candidate);
    EXPECT_EQ(1, candidate->baseItemType());
    EXPECT_EQ(2, batonStack->stackSize());
    ASSERT_TRUE(bastila->equip(InventorySlots::rightWeapon, candidate));
    EXPECT_EQ(candidate, bastila->getEquippedItem(InventorySlots::rightWeapon));
    EXPECT_FALSE(bastila->getEquippedItem(InventorySlots::leftWeapon));
    EXPECT_EQ(bastila->id(), candidate->owner());
    EXPECT_EQ(sharedInventory->id(), batonStack->owner());
}

TEST(Creature, should_activate_and_deactivate_lightsabers_in_both_hands_with_combat) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Creatures update in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());

    auto bodyRoot = std::make_shared<graphics::ModelNode>(
        0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    bodyRoot->addChild(std::make_shared<graphics::ModelNode>(
        1, "rhand", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, bodyRoot.get()));
    bodyRoot->addChild(std::make_shared<graphics::ModelNode>(
        2, "lhand", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, bodyRoot.get()));
    auto body = std::make_shared<graphics::Model>(
        "body",
        graphics::MdlClassification::character,
        bodyRoot,
        std::vector<std::shared_ptr<graphics::Animation>> {makeAnimation("pause1", {{0.5f, "draw_weapon"}})},
        "",
        1.0f);

    auto saberAnimations = std::vector<std::shared_ptr<graphics::Animation>> {
        makeAnimation("off"),
        makeAnimation("powerup"),
        makeAnimation("powered"),
        makeAnimation("powerdown")};
    auto rightSaber = makeModel("right_saber", saberAnimations, graphics::MdlClassification::lightsaber);
    auto leftSaber = makeModel("left_saber", saberAnimations, graphics::MdlClassification::lightsaber);

    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    auto bodyNode = graph.newModel(body, scene::ModelUsage::Creature);
    auto rightSaberNode = graph.newModel(rightSaber, scene::ModelUsage::Equipment);
    auto leftSaberNode = graph.newModel(leftSaber, scene::ModelUsage::Equipment);
    bodyNode->attach("rhand", *rightSaberNode);
    bodyNode->attach("lhand", *leftSaberNode);
    ASSERT_EQ(bodyNode->getAttachment("rhand"), rightSaberNode.get());
    ASSERT_EQ(bodyNode->getAttachment("lhand"), leftSaberNode.get());

    rightSaberNode->playAnimation("off");
    leftSaberNode->playAnimation("off");
    bodyNode->playAnimation(
        "pause1",
        nullptr,
        scene::AnimationProperties::fromFlags(scene::AnimationFlags::propagate));

    EXPECT_EQ(rightSaberNode->activeAnimationName(), "off");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "off");

    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(bodyNode);
    bodyNode->setAnimationEventListener(creature);
    bodyNode->update(0.6f);

    EXPECT_EQ(rightSaberNode->activeAnimationName(), "powerup");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "powerup");

    creature.update(7.9f);
    EXPECT_EQ(rightSaberNode->activeAnimationName(), "powerup");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "powerup");

    creature.update(0.2f);
    EXPECT_EQ(rightSaberNode->activeAnimationName(), "powerdown");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "powerdown");

    rightSaberNode->playAnimation("off");
    leftSaberNode->playAnimation("off");
    creature.setCombatState(true);

    EXPECT_EQ(rightSaberNode->activeAnimationName(), "powerup");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "powerup");

    creature.update(8.1f);
    creature.update(0.0f);

    EXPECT_EQ(rightSaberNode->activeAnimationName(), "powerdown");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "powerdown");

    creature.setCombatState(true);
    creature.setCombatState(false);

    EXPECT_FALSE(creature.isInCombat());
    EXPECT_EQ(rightSaberNode->activeAnimationName(), "powerdown");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "powerdown");
}

TEST(Conversation, should_show_script_only_auto_routing_entry_and_advance_at_the_next_update) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestGameModule::letConversationsSpeak(game);
    RoutingConversation conversation(game, engine.services());

    conversation.start(makeRoutingDialog(), nullptr);
    conversation.update(0.0f);

    // The entry's message, the taken reply's own empty text, then the next entry's.
    ASSERT_EQ(conversation.messages.size(), 3);
    EXPECT_EQ(conversation.messages[0], "");
    EXPECT_EQ(conversation.messages[1], "");
    EXPECT_EQ(conversation.messages[2], "visible");
    EXPECT_EQ(conversation.presentedEntryCount, 2);
}

TEST(Conversation, should_present_auto_routing_entry_with_authored_presentation_data) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestGameModule::letConversationsSpeak(game);

    std::vector<std::function<void(Dialog::EntryReply &)>> addPresentation {
        [](auto &entry) { entry.text = "text"; },
        [](auto &entry) { entry.sound = "sound"; },
        [](auto &entry) { entry.voResRef = "voice"; },
        [](auto &entry) { entry.cameraAnimation = 1200; },
        [](auto &entry) { entry.cameraId = 1; },
        [](auto &entry) { entry.cameraAngle = 1; },
        [](auto &entry) { entry.animations.push_back({"participant", 1200}); },
        [](auto &entry) { entry.delay = 0; },
    };

    for (auto &mutate : addPresentation) {
        auto dialog = makeRoutingDialog();
        mutate(dialog->entries[0]);
        RoutingConversation conversation(game, engine.services());

        conversation.start(dialog, nullptr);

        EXPECT_EQ(conversation.presentedEntryCount, 1);
        ASSERT_EQ(conversation.messages.size(), 1);
    }
}

TEST(Creature, should_return_a_finished_external_animation_to_the_pause) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto modelRoot = std::make_shared<graphics::ModelNode>(
        0,
        "root_node",
        glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        true,
        nullptr);
    auto idle = makeAnimation("cpause1");
    auto first = makeAnimation("first");
    auto second = makeAnimation("second");
    std::vector<std::shared_ptr<graphics::Animation>> animations {idle, first, second};
    auto model = std::make_shared<graphics::Model>("creature", 0, modelRoot, std::move(animations), "", 1.0f);
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    auto modelNode = graph.newModel(model, scene::ModelUsage::Creature);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(modelNode);
    creature.resumeStateDrivenAnimation();

    scene::AnimationProperties properties;
    properties.flags = scene::AnimationFlags::propagate;
    properties.scale = 1.0f;

    ASSERT_TRUE(creature.playExternalAnimation(first, properties));
    modelNode->update(0.4f);
    ASSERT_EQ(modelNode->animationChannels().size(), 1);
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.4f);

    // Playing the one-shot again makes the pause the loop and restarts the
    // clip.
    ASSERT_TRUE(creature.playExternalAnimation(first, properties));
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    modelNode->update(0.7f);
    creature.update(0.0f);
    EXPECT_EQ(modelNode->activeAnimationName(), "first");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    ASSERT_EQ(modelNode->animationChannels().size(), 1);
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.7f);

    auto rootSceneNode = modelNode->getNodeByName("root_node");
    ASSERT_TRUE(rootSceneNode);
    EXPECT_NEAR(rootSceneNode->localTransform()[3].x, 0.7f, 1e-5);

    // A finished one-shot returns to the pause.
    modelNode->update(0.5f);
    creature.update(0.0f);
    EXPECT_EQ(modelNode->activeAnimationName(), "cpause1");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);
    EXPECT_NEAR(rootSceneNode->localTransform()[3].x, 1.0f, 1e-5);

    ASSERT_TRUE(creature.playExternalAnimation(first, properties));
    EXPECT_EQ(modelNode->activeAnimationName(), "first");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    ASSERT_TRUE(creature.playExternalAnimation(second, properties));
    EXPECT_EQ(modelNode->activeAnimationName(), "second");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);
    EXPECT_FALSE(modelNode->isAnimationFinished());

    creature.update(0.0f);
    modelNode->update(0.0f);
    EXPECT_EQ(modelNode->activeAnimationName(), "second");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    creature.resumeStateDrivenAnimation();
    EXPECT_EQ(modelNode->activeAnimationName(), "cpause1");
}

TEST(Creature, should_publish_external_animation_before_pending_state_refresh) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto modelRoot = std::make_shared<graphics::ModelNode>(
        0,
        "root_node",
        glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        true,
        nullptr);
    auto idle = makeAnimation("cpause1");
    auto cut = makeAnimation("cut003w");
    auto model = std::make_shared<graphics::Model>(
        "creature", 0, modelRoot,
        std::vector<std::shared_ptr<graphics::Animation>> {idle}, "", 1.0f);
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    auto modelNode = graph.newModel(model, scene::ModelUsage::Creature);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(modelNode);

    // New/reconstructed models still owe their ordinary state refresh here.
    // The real Game 5 path assigns the external stunt clip before that refresh
    // receives a creature update on current upstream.
    scene::AnimationProperties properties;
    properties.flags = scene::AnimationFlags::propagate;
    properties.scale = 1.0f;
    ASSERT_TRUE(creature.playExternalAnimation(cut, properties));

    creature.update(0.0f);
    modelNode->update(0.25f);

    ASSERT_EQ(modelNode->animationChannels().size(), 1);
    EXPECT_EQ(modelNode->activeAnimationName(), "cut003w");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.25f);
}

TEST(DialogGUI, should_prepare_the_real_player_from_a_stunt_model_without_creating_a_duplicate) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    auto originalSceneNode = player->sceneNode();
    auto stuntModel = makeModel("player_stunt", {});
    EXPECT_CALL(engine.resourceModule().models(), get("player_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = false;
    dialog->cameraModel.clear();
    dialog->stunts.push_back({"PLAYER", "player_stunt"});
    DialogGUI gui(game, engine.services());

    MixedStuntTestAccess::loadParticipants(gui, dialog);

    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);
    EXPECT_EQ(MixedStuntTestAccess::participantCreature(gui, "PLAYER"), player);
    EXPECT_EQ(MixedStuntTestAccess::participantModel(gui, "PLAYER"), stuntModel);
    EXPECT_EQ(player->sceneNode(), originalSceneNode);
    EXPECT_FALSE(player->isStuntMode());
}

TEST(DialogGUI, should_place_a_stunt_clip_by_its_id_and_put_the_participant_back_after_it) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto idle = makeAnimation("cpause1");
    auto first = makeAnimation("cut001w");
    auto second = makeAnimation("cut002w");
    auto stuntModel = makeModel("player_stunt", {idle, first, second});
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    auto modelNode = graph.newModel(stuntModel, scene::ModelUsage::Creature);
    auto player = game.newObject<TestCreature>(
        "player", game, engine.services());
    player->setSceneNode(modelNode);
    player->setPosition(glm::vec3(1.0f, 2.0f, 3.0f));
    player->setFacing(0.75f);
    modelNode->setCullingEnabled(false);
    player->resumeStateDrivenAnimation();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    EXPECT_CALL(engine.resourceModule().models(), get("player_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->stunts.push_back({"PLAYER", "player_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);

    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    EXPECT_TRUE(player->isStuntMode());
    EXPECT_TRUE(modelNode->isEnabled());
    EXPECT_FALSE(modelNode->isCulled());
    EXPECT_FALSE(modelNode->isCullingEnabled());
    EXPECT_NEAR(modelNode->localTransform()[3].x, 0.0f, 1e-5);
    EXPECT_NEAR(modelNode->localTransform()[3].y, 0.0f, 1e-5);
    EXPECT_NEAR(modelNode->localTransform()[3].z, 0.0f, 1e-5);

    modelNode->update(0.4f);
    ASSERT_EQ(modelNode->animationChannels().size(), 1);
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.4f);

    // A one-shot cut clip played again restarts over the pause.
    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    modelNode->update(0.7f);
    player->update(0.0f);
    EXPECT_TRUE(player->isStuntMode());
    EXPECT_TRUE(modelNode->isEnabled());
    EXPECT_FALSE(modelNode->isCulled());
    EXPECT_FALSE(modelNode->isCullingEnabled());
    EXPECT_EQ(modelNode->activeAnimationName(), "cut001w");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.7f);

    auto rootSceneNode = modelNode->getNodeByName("root_node");
    ASSERT_TRUE(rootSceneNode);
    EXPECT_NEAR(rootSceneNode->localTransform()[3].x, 0.7f, 1e-5);

    // A finished one-shot returns to the pause.
    modelNode->update(0.5f);
    player->update(0.0f);
    EXPECT_EQ(modelNode->activeAnimationName(), "cpause1");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);
    EXPECT_NEAR(rootSceneNode->localTransform()[3].x, 1.0f, 1e-5);

    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    EXPECT_EQ(modelNode->activeAnimationName(), "cut001w");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1201));
    EXPECT_EQ(modelNode->activeAnimationName(), "cut002w");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);
    EXPECT_FALSE(modelNode->isAnimationFinished());

    modelNode->update(0.25f);
    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1201));
    EXPECT_EQ(modelNode->activeAnimationName(), "cut002w");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    // The pause it returns to puts the participant back where it stands.
    modelNode->update(1.2f);
    player->update(0.0f);
    EXPECT_EQ(modelNode->activeAnimationName(), "cpause1");
    EXPECT_FALSE(player->isStuntMode());
    EXPECT_EQ(player->position(), glm::vec3(1.0f, 2.0f, 3.0f));
    EXPECT_FLOAT_EQ(player->getFacing(), 0.75f);
    EXPECT_NEAR(modelNode->localTransform()[3].x, 1.0f, 1e-5);
    EXPECT_NEAR(modelNode->localTransform()[3].y, 2.0f, 1e-5);
    EXPECT_NEAR(modelNode->localTransform()[3].z, 3.0f, 1e-5);

    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    MixedStuntTestAccess::finish(gui);
    EXPECT_EQ(MixedStuntTestAccess::participantCount(gui), 0);
}

TEST(DialogGUI, should_leave_no_partial_mixed_stunt_state_when_inputs_are_missing) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto dialog = std::make_shared<Dialog>();
    dialog->stunts.push_back({"PLAYER", "missing_stunt"});
    DialogGUI gui(game, engine.services());

    MixedStuntTestAccess::loadParticipants(gui, dialog);
    EXPECT_EQ(MixedStuntTestAccess::participantCount(gui), 0);

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    EXPECT_CALL(engine.resourceModule().models(), get("missing_stunt"))
        .WillOnce(Return(nullptr));
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    EXPECT_EQ(MixedStuntTestAccess::participantCount(gui), 0);

    auto sourceModel = makeModel("player_stunt", {makeAnimation("cut001w")});
    dialog->stunts.front().stuntModel = "player_stunt";
    EXPECT_CALL(engine.resourceModule().models(), get("player_stunt"))
        .WillOnce(Return(sourceModel));
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);

    EXPECT_FALSE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1201));
    EXPECT_FALSE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    EXPECT_FALSE(player->isStuntMode());
}

// Owns the graphics options the scene graph keeps a reference to.
struct DialogAnimScene {
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph;

    explicit DialogAnimScene(TestEngine &engine) :
        graph(
            "test",
            engine.sceneModule().renderPipelineFactory(),
            graphicsOptions,
            engine.services().graphics,
            engine.services().audio,
            engine.services().resource) {
    }

    std::shared_ptr<TestCreature> newCreature(
        Game &game,
        TestEngine &engine,
        uint32_t id,
        std::string tag,
        const std::shared_ptr<graphics::Model> &model) {
        (void)id;
        auto creature = game.newObject<TestCreature>(
            std::move(tag), game, engine.services());
        creature->setSceneNode(graph.newModel(model, scene::ModelUsage::Creature));
        return creature;
    }
};

std::shared_ptr<scene::ModelSceneNode> modelNodeOf(const std::shared_ptr<Creature> &creature) {
    return std::static_pointer_cast<scene::ModelSceneNode>(creature->sceneNode());
}

// The dialoganimations.2da rows as the animations owner gives them: 227 rows,
// none a dialog animation.
std::function<std::optional<std::reference_wrapper<const DialogAnimation>>(int)> makeDialogAnimations() {
    auto rows = std::make_shared<std::vector<DialogAnimation>>(227);
    (*rows)[30].looping = true;
    return [rows](int row) -> std::optional<std::reference_wrapper<const DialogAnimation>> {
        if (row < 0 || row >= static_cast<int>(rows->size())) {
            return std::nullopt;
        }
        return (*rows)[row];
    };
}

TEST(DialogGUI, should_decode_participant_animation_ordinals_by_cut_band) {
    struct Expectation {
        int ordinal;
        const char *name;
        bool looping;
    };
    const Expectation expectations[] {
        {1000, "cut001", false},
        {1011, "cut012", false},
        {1013, "cut014", false},
        // Bands are 128 wide: an ordinal in a played range that names no clip
        // decodes with an empty name (the pause).
        {1199, "", false},
        {1200, "cut001w", false},
        {1201, "cut002w", false},
        {1400, "cut001l", true},
        {1409, "cut010l", true},
        {1412, "cut013l", true},
        {1599, "", true},
        {1600, "cut001wl", true},
        {1601, "cut002wl", true}};

    for (auto &expected : expectations) {
        auto cut = MixedStuntTestAccess::decodeCut(expected.ordinal);
        ASSERT_TRUE(cut.has_value()) << "ordinal " << expected.ordinal;
        EXPECT_EQ(cut->name, expected.name) << "ordinal " << expected.ordinal;
        EXPECT_EQ(cut->looping, expected.looping) << "ordinal " << expected.ordinal;
    }

    // Ordinals outside the known cut bands keep their own meaning and must not
    // be reinterpreted as clip names.
    for (int ordinal : {0, 35, 40, 70, 999, 1399, 1799, 1800, 2000, 9999, 10000, 10038, 10511}) {
        EXPECT_FALSE(MixedStuntTestAccess::decodeCut(ordinal).has_value()) << "ordinal " << ordinal;
    }
}

TEST(DialogGUI, should_preserve_cut_band_precedence_for_k1_direct_rows) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogGUI gui(game, engine.services());
    Dialog::EntryReply entry;
    entry.animations.push_back({"OWNER", 1000});

    EXPECT_CALL(static_cast<MockAnimations &>(engine.services().game.animations), findDialogAnimation(_)).Times(0);

    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);
}

// alpha-0.4.5: Trask talks (end_trask01 E54) as he runs in, then stops. The
// run he stopped went on looping, footsteps and all, under the talk clips, and
// a co-op client was sent the head's talk clip alone and showed his bind pose.
// On upstream's rule the host stands a talker in his pause under the head's talk layer;
// a client gets the body clip alone, so capture sends the talk loop that pause stands for.
TEST(Creature, a_talking_creature_that_stops_running_drops_the_run_and_replicates_its_body_clip) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto model = makeModel("trask_body", {makeAnimation("crun", {{0.25f, "snd_footstep"}}), makeAnimation("cpause1"),
                                          makeAnimation("tlknorm"), makeAnimation("talk")});
    auto trask = scene.newCreature(game, engine, 1, "end_trask", model);
    auto node = modelNodeOf(trask);
    auto names = [&node]() {
        std::vector<std::string> result;
        for (const auto &channel : node->animationChannels()) {
            result.push_back(channel.anim->name());
        }
        return result;
    };
    auto has = [&](const std::string &name) {
        auto all = names();
        return std::find(all.begin(), all.end(), name) != all.end();
    };

    trask->startTalking(nullptr);
    trask->updateModelAnimation();
    trask->setMovementType(Creature::MovementType::Run);
    for (int i = 0; i < 5; ++i) {
        trask->updateModelAnimation();
        node->update(0.1f);
    }
    ASSERT_TRUE(has("crun"));
    EXPECT_EQ("crun", CoopReplication::capture(*trask, "k").anim) << "the client gets the body clip, not the head's";

    trask->setMovementType(Creature::MovementType::None);
    for (int i = 0; i < 5; ++i) {
        trask->resumeStateDrivenAnimation(); // a new line, a combat or state change
        node->update(0.1f);
    }
    EXPECT_FALSE(has("crun")) << "the run he stopped does not go on underneath";
    EXPECT_LE(node->animationChannelCount(), 3u) << "body, head talk and the talk layer at most";
    EXPECT_EQ("tlknorm", CoopReplication::capture(*trask, "k").anim);

    trask->stopTalking();
    trask->updateModelAnimation();
    EXPECT_EQ("cpause1", CoopReplication::capture(*trask, "k").anim);
}

// Playtest 2026-12-06 (v0.2.13, tar_m02aa): the Quarren on its walkway slid
// along on the guest's screen. A walker that sets off again starts its walk at
// the pace its last stop braked to, a tenth, and the host speeds the clip up
// without restarting it. The guest took the clip's speed only when it started
// the clip, so it kept the walk at a tenth of its pace: all but still.
TEST(Creature, a_replica_takes_the_hosts_new_speed_for_the_clip_it_already_plays) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto hostModel = makeModel("l_alien02_host", {makeAnimation("walk"), makeAnimation("pause1")});
    auto guestModel = makeModel("l_alien02_guest", {makeAnimation("walk"), makeAnimation("pause1")});
    auto host = scene.newCreature(game, engine, 1, "quarren", hostModel);
    auto replica = scene.newCreature(game, engine, 2, "quarren", guestModel);
    auto hostNode = modelNodeOf(host);
    auto replicaNode = modelNodeOf(replica);

    // The walk sets off at the braked pace.
    auto properties = scene::AnimationProperties::fromFlags(scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate);
    properties.speed = 0.1f;
    hostNode->playAnimation("walk", nullptr, properties);
    hostNode->update(0.05f);
    const net::EntityState setOff = CoopReplication::capture(*host, "k");
    ASSERT_EQ("walk", setOff.anim);
    CoopReplication::apply(game, *replica, setOff, net::kFieldAnim);
    ASSERT_TRUE(replicaNode->baseAnimationChannel());
    EXPECT_FLOAT_EQ(0.1f, replicaNode->baseAnimationChannel()->get().properties.speed);

    // The host picks up the pace on the clip it plays.
    hostNode->setAnimationSpeed("walk", 1.2f);
    hostNode->update(0.05f);
    const net::EntityState pickedUp = CoopReplication::capture(*host, "k");
    ASSERT_EQ("walk", pickedUp.anim);
    ASSERT_TRUE(net::diffEntity(setOff, pickedUp) & net::kFieldAnim) << "the host sends a change of speed";
    CoopReplication::apply(game, *replica, pickedUp, net::kFieldAnim);

    const auto &walk = replicaNode->baseAnimationChannel()->get();
    ASSERT_TRUE(walk.anim);
    EXPECT_EQ("walk", walk.anim->name());
    EXPECT_FLOAT_EQ(1.2f, walk.properties.speed) << "the replica walks at the host's pace";
    EXPECT_EQ(1u, replicaNode->animationChannelCount()) << "the walk goes on: no restart blending in a second walk";
    EXPECT_NEAR(pickedUp.animTime, walk.time, 1e-4f);

    // And it keeps that pace between the host's states.
    replicaNode->update(0.25f);
    EXPECT_NEAR(pickedUp.animTime + 0.3f, replicaNode->baseAnimationChannel()->get().time, 1e-3f);
}

// Playtest v0.2.17 (2026-12-07, Taris): on the guest, corpse after corpse
// stood hunched over in the corridors, those it had watched die too. Once the
// host's dead creature became a kept corpse (its destruction, three seconds
// on), its state carried the body's clip at time 0 with no flags: the guest
// played the dead clip's first frame, not the last one the host's body holds,
// and the host's resend of a time that never moved put it back there.
TEST(Creature, a_kept_corpse_s_state_holds_the_last_frame_of_the_host_s_body_clip) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto hostModel = makeModel("n_thug_host", {makeAnimation("dead"), makeAnimation("pause1")});
    auto guestModel = makeModel("n_thug_guest", {makeAnimation("dead"), makeAnimation("pause1")});
    auto host = scene.newCreature(game, engine, 1, "thug", hostModel);
    auto replica = scene.newCreature(game, engine, 2, "thug", guestModel);
    auto body = modelNodeOf(host);
    auto replicaNode = modelNodeOf(replica);

    // The host's corpse: the dead clip played once, its last frame held.
    const auto held = scene::AnimationProperties::fromFlags(scene::AnimationFlags::propagate);
    body->playAnimation("dead", nullptr, held);
    body->update(2.0f);
    ASSERT_FLOAT_EQ(1.0f, body->baseAnimationChannel()->get().time);

    const net::EntityState corpse = CoopReplication::captureCorpse(*host, "k", body.get());
    EXPECT_EQ("dead", corpse.anim);
    EXPECT_FLOAT_EQ(1.0f, corpse.animTime) << "the frame the host's body shows, the last";
    EXPECT_EQ(static_cast<uint16_t>(held.flags), corpse.animFlags) << "played once and held, as on the host";

    // A guest that watched it die holds the same frame.
    replicaNode->playAnimation("dead", nullptr, held);
    replicaNode->update(2.0f);
    CoopReplication::apply(game, *replica, corpse, net::kFieldAnim | net::kFieldVitals);
    ASSERT_TRUE(replicaNode->baseAnimationChannel());
    EXPECT_EQ("dead", replicaNode->baseAnimationChannel()->get().anim->name());
    EXPECT_FLOAT_EQ(1.0f, replicaNode->baseAnimationChannel()->get().time) << "lying, not the clip's first frame";
    replicaNode->update(0.5f);
    EXPECT_FLOAT_EQ(1.0f, replicaNode->baseAnimationChannel()->get().time);
}

namespace {

net::EntityState hostClip(const std::string &anim, float speed, float time) {
    net::EntityState state;
    state.anim = anim;
    state.animFlags = static_cast<uint16_t>(scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate);
    state.animSpeed = speed;
    state.animTime = time;
    return state;
}

std::vector<std::string> channelNames(const scene::ModelSceneNode &node) {
    std::vector<std::string> names;
    for (const auto &channel : node.animationChannels()) {
        names.push_back(channel.anim->name());
    }
    return names;
}

bool showsClip(const scene::ModelSceneNode &node, const std::string &name) {
    const auto names = channelNames(node);
    return std::find(names.begin(), names.end(), name) != names.end();
}

std::string baseClip(const scene::ModelSceneNode &node) {
    const auto base = node.baseAnimationChannel();
    return base && base->get().anim ? base->get().anim->name() : std::string();
}

} // namespace

// v0.2.17 playtest, Alex as the guest: "guest threw a grenade, didnt see it
// queed or thrown, it blew up". The host plays a grenade throw (throwgren,
// animations.2da 10129; throwgren1 10130 near by) as a fire-and-forget layer
// over the body's pause (playsAsOverlay, Creature::playTopFireForgetAnimation),
// and capture() sent the body's clip alone: the guest saw its character
// stand in its pause while the grenade went off.
TEST(Creature, a_grenade_throw_the_host_plays_as_a_layer_reaches_the_replica) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto hostModel = makeModel("p_guest_host", {makeAnimation("pause1"), makeAnimation("throwgren"), makeAnimation("talk")});
    auto guestModel = makeModel("p_guest_guest", {makeAnimation("pause1"), makeAnimation("throwgren"), makeAnimation("talk")});
    auto host = scene.newCreature(game, engine, 1, "coop_guest_4", hostModel);
    auto replica = scene.newCreature(game, engine, 2, "coop_guest_4", guestModel);
    auto hostNode = modelNodeOf(host);
    auto replicaNode = modelNodeOf(replica);

    hostNode->playAnimation("pause1", nullptr,
                            scene::AnimationProperties::fromFlags(scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate));
    hostNode->update(0.05f);
    const net::EntityState standing = CoopReplication::capture(*host, "k");
    ASSERT_EQ("pause1", standing.anim);
    CoopReplication::apply(game, *replica, standing, net::kFieldAnim);
    ASSERT_EQ("pause1", baseClip(*replicaNode));

    // The throw, with the flags Creature::playTopFireForgetAnimation gives a layered one-shot.
    const int throwFlags = scene::AnimationFlags::overlay | scene::AnimationFlags::layer | scene::AnimationFlags::fireForget |
                           scene::AnimationFlags::propagate;
    hostNode->playAnimation("throwgren", nullptr, scene::AnimationProperties::fromFlags(throwFlags));
    hostNode->update(0.2f);
    ASSERT_EQ("pause1", baseClip(*hostNode)) << "the body's pause goes on under the throw";
    const net::EntityState throwing = CoopReplication::capture(*host, "k");
    EXPECT_EQ("throwgren", throwing.anim) << "the guest is sent the throw, not the pause under it";
    EXPECT_TRUE(throwing.animFlags & scene::AnimationFlags::layer);
    EXPECT_GT(throwing.animTime, 0.0f);
    ASSERT_TRUE(net::diffEntity(standing, throwing) & net::kFieldAnim) << "the host sends the throw";

    CoopReplication::apply(game, *replica, throwing, net::kFieldAnim);
    EXPECT_TRUE(showsClip(*replicaNode, "throwgren")) << "the guest sees its character throw";
    EXPECT_EQ("pause1", baseClip(*replicaNode)) << "over its pause, as on the host";
    // Sent again (a resync, a catch-up), it is not started over.
    CoopReplication::apply(game, *replica, throwing, net::kFieldAnim);
    const auto names = channelNames(*replicaNode);
    EXPECT_EQ(1, std::count(names.begin(), names.end(), "throwgren"));

    // Once it is over, the host's pause again.
    hostNode->update(1.0f);
    EXPECT_EQ("pause1", CoopReplication::capture(*host, "k").anim);

    // Any other layer stays the host's own: the body's clip goes (the talking head).
    hostNode->playAnimation("talk", nullptr,
                            scene::AnimationProperties::fromFlags(scene::AnimationFlags::layer | scene::AnimationFlags::propagate));
    hostNode->update(0.05f);
    EXPECT_EQ("pause1", CoopReplication::capture(*host, "k").anim);
}

// v0.2.17 playtest, Alex as the guest: no telling when the guest's character
// or its companion took damage. The host plays the damage flinch
// (animations.2da 10302: g<wield>d1, cdamages on a creature model) as a
// fire-and-forget layer over the ready stance, as it does a grenade throw,
// and capture() sent the stance alone.
TEST(Creature, a_damage_flinch_the_host_plays_as_a_layer_reaches_the_replica) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    const auto clips = [] {
        return std::vector<std::shared_ptr<graphics::Animation>> {makeAnimation("g8r1"), makeAnimation("g8d1"), makeAnimation("g8a1")};
    };
    auto host = scene.newCreature(game, engine, 1, "coop_guest_4", makeModel("p_flinch_host", clips()));
    auto replica = scene.newCreature(game, engine, 2, "coop_guest_4", makeModel("p_flinch_guest", clips()));
    auto hostNode = modelNodeOf(host);
    auto replicaNode = modelNodeOf(replica);
    const int loopFlags = scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate;
    // The flags Creature::playTopFireForgetAnimation and playOverlayAnimation give a layered one-shot.
    const int layerFlags = scene::AnimationFlags::overlay | scene::AnimationFlags::layer | scene::AnimationFlags::fireForget |
                           scene::AnimationFlags::propagate;

    hostNode->playAnimation("g8r1", nullptr, scene::AnimationProperties::fromFlags(loopFlags));
    hostNode->update(0.05f);
    const net::EntityState ready = CoopReplication::capture(*host, "k");
    ASSERT_EQ("g8r1", ready.anim);
    CoopReplication::apply(game, *replica, ready, net::kFieldAnim);
    ASSERT_EQ("g8r1", baseClip(*replicaNode));

    hostNode->playAnimation("g8d1", nullptr, scene::AnimationProperties::fromFlags(layerFlags));
    hostNode->update(0.2f);
    ASSERT_EQ("g8r1", baseClip(*hostNode)) << "the ready stance goes on under the flinch";
    const net::EntityState flinching = CoopReplication::capture(*host, "k");
    EXPECT_EQ("g8d1", flinching.anim) << "the guest is sent the flinch, not the stance under it";
    EXPECT_TRUE(flinching.animFlags & scene::AnimationFlags::layer);
    EXPECT_GT(flinching.animTime, 0.0f);
    ASSERT_TRUE(net::diffEntity(ready, flinching) & net::kFieldAnim) << "the host sends the flinch";

    CoopReplication::apply(game, *replica, flinching, net::kFieldAnim);
    EXPECT_TRUE(showsClip(*replicaNode, "g8d1")) << "the guest sees the hit";
    EXPECT_EQ("g8r1", baseClip(*replicaNode)) << "over its ready stance, as on the host";
    // Sent again every tick it runs (a resync, a catch-up), it is not started over.
    for (int i = 0; i < 3; ++i) {
        hostNode->update(0.05f);
        replicaNode->update(0.05f);
        CoopReplication::apply(game, *replica, CoopReplication::capture(*host, "k"), net::kFieldAnim);
    }
    const auto names = channelNames(*replicaNode);
    EXPECT_EQ(1, std::count(names.begin(), names.end(), "g8d1"));

    // An attack that starts under the flinch is the clip a guest is sent, at once.
    hostNode->playAnimation("g8a1", nullptr,
                            scene::AnimationProperties::fromFlags(scene::AnimationFlags::blend | scene::AnimationFlags::propagate));
    hostNode->update(0.05f);
    ASSERT_TRUE(showsClip(*hostNode, "g8d1")) << "the flinch still runs on the host";
    const net::EntityState attacking = CoopReplication::capture(*host, "k");
    EXPECT_EQ("g8a1", attacking.anim) << "the attack, not the flinch over it";
    CoopReplication::apply(game, *replica, attacking, net::kFieldAnim);
    EXPECT_EQ("g8a1", baseClip(*replicaNode));

    // Back in the stance once both are over.
    hostNode->playAnimation("g8r1", nullptr, scene::AnimationProperties::fromFlags(loopFlags));
    hostNode->update(2.0f);
    EXPECT_EQ("g8r1", CoopReplication::capture(*host, "k").anim);
}

// The flinch goes in place of a clip the creature only stands in. Over an
// attack, a death or a walk the body's clip is the one a guest needs: sent the
// flinch for it, a guest would miss the swing or the fall, and a copy the
// host walks would lose its walk (and the hold #295 puts on its idle fidgets
// while the host shows it walking: Creature::isReplicaWalking).
TEST(Creature, a_layered_one_shot_never_goes_in_place_of_an_attack_a_death_or_a_walk) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    const auto clips = [] {
        return std::vector<std::shared_ptr<graphics::Animation>> {makeAnimation("pause1"), makeAnimation("g8d1"), makeAnimation("g8a1"),
                                                                  makeAnimation("die"), makeAnimation("walk")};
    };
    auto host = scene.newCreature(game, engine, 1, "coop_guest_4", makeModel("p_prio_host", clips()));
    auto replica = scene.newCreature(game, engine, 2, "coop_guest_4", makeModel("p_prio_guest", clips()));
    auto hostNode = modelNodeOf(host);
    auto replicaNode = modelNodeOf(replica);
    const int loopFlags = scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate;
    const int oneShotFlags = scene::AnimationFlags::blend | scene::AnimationFlags::propagate;
    const int layerFlags = scene::AnimationFlags::overlay | scene::AnimationFlags::layer | scene::AnimationFlags::fireForget |
                           scene::AnimationFlags::propagate;

    for (const char *body : {"g8a1", "die"}) {
        hostNode->playAnimation(body, nullptr, scene::AnimationProperties::fromFlags(oneShotFlags));
        hostNode->update(0.05f);
        hostNode->playAnimation("g8d1", nullptr, scene::AnimationProperties::fromFlags(layerFlags));
        hostNode->update(0.05f);
        ASSERT_TRUE(showsClip(*hostNode, "g8d1"));
        EXPECT_EQ(body, CoopReplication::capture(*host, "k").anim) << "the flinch does not go in place of " << body;
        hostNode->update(2.0f); // the flinch is over
    }

    // A copy the host walks keeps its walk through a flinch.
    hostNode->playAnimation("walk", nullptr, scene::AnimationProperties::fromFlags(loopFlags));
    hostNode->update(0.05f);
    CoopReplication::apply(game, *replica, CoopReplication::capture(*host, "k"), net::kFieldAnim);
    ASSERT_EQ("walk", baseClip(*replicaNode));
    ASSERT_TRUE(replica->isReplicaWalking());
    hostNode->playAnimation("g8d1", nullptr, scene::AnimationProperties::fromFlags(layerFlags));
    hostNode->update(0.05f);
    ASSERT_TRUE(showsClip(*hostNode, "g8d1"));
    const net::EntityState walking = CoopReplication::capture(*host, "k");
    EXPECT_EQ("walk", walking.anim) << "the walk, not the flinch over it";
    CoopReplication::apply(game, *replica, walking, net::kFieldAnim);
    EXPECT_EQ("walk", baseClip(*replicaNode));
    EXPECT_TRUE(replica->isReplicaWalking()) << "the host still shows it walking";
    hostNode->update(2.0f);

    // A flinch that reaches a walking copy (the host stood it still and it was
    // hit in the same tick) plays over the walk and leaves it be.
    hostNode->playAnimation("pause1", nullptr, scene::AnimationProperties::fromFlags(loopFlags));
    hostNode->update(0.05f);
    hostNode->playAnimation("g8d1", nullptr, scene::AnimationProperties::fromFlags(layerFlags));
    hostNode->update(0.05f);
    const net::EntityState flinching = CoopReplication::capture(*host, "k");
    ASSERT_EQ("g8d1", flinching.anim);
    CoopReplication::apply(game, *replica, flinching, net::kFieldAnim);
    EXPECT_TRUE(showsClip(*replicaNode, "g8d1"));
    EXPECT_EQ("walk", baseClip(*replicaNode));
    EXPECT_TRUE(replica->isReplicaWalking()) << "the flinch says nothing of the walk";
}

// The medpac's inject (10070) and the greeting and salute of a script or a
// dialog (10029, 10034) play as layers over the pause too, and went unseen.
TEST(Creature, an_inject_a_greeting_and_a_salute_the_host_plays_as_layers_reach_the_replica) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    const auto clips = [] {
        return std::vector<std::shared_ptr<graphics::Animation>> {makeAnimation("pause1"), makeAnimation("inject"), makeAnimation("greeting"),
                                                                  makeAnimation("salute")};
    };
    auto host = scene.newCreature(game, engine, 1, "coop_guest_4", makeModel("p_gesture_host", clips()));
    auto replica = scene.newCreature(game, engine, 2, "coop_guest_4", makeModel("p_gesture_guest", clips()));
    auto hostNode = modelNodeOf(host);
    auto replicaNode = modelNodeOf(replica);
    const int layerFlags = scene::AnimationFlags::overlay | scene::AnimationFlags::layer | scene::AnimationFlags::fireForget |
                           scene::AnimationFlags::propagate;

    hostNode->playAnimation("pause1", nullptr,
                            scene::AnimationProperties::fromFlags(scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate));
    hostNode->update(0.05f);
    CoopReplication::apply(game, *replica, CoopReplication::capture(*host, "k"), net::kFieldAnim);
    ASSERT_EQ("pause1", baseClip(*replicaNode));

    for (const char *clip : {"inject", "greeting", "salute"}) {
        hostNode->playAnimation(clip, nullptr, scene::AnimationProperties::fromFlags(layerFlags));
        hostNode->update(0.2f);
        const net::EntityState gesture = CoopReplication::capture(*host, "k");
        EXPECT_EQ(clip, gesture.anim);
        EXPECT_TRUE(gesture.animFlags & scene::AnimationFlags::layer);
        CoopReplication::apply(game, *replica, gesture, net::kFieldAnim);
        EXPECT_TRUE(showsClip(*replicaNode, clip)) << "the guest sees the " << clip;
        EXPECT_EQ("pause1", baseClip(*replicaNode)) << "over its pause, as on the host";
        hostNode->update(2.0f);
        replicaNode->update(2.0f);
        EXPECT_EQ("pause1", CoopReplication::capture(*host, "k").anim) << "the pause again once the " << clip << " is over";
    }

    // The flinch by what the hands hold, and the clips that are no flinch.
    for (const char *clip : {"g1d1", "g8d1", "g10d1", "G3D1", "cdamages"}) {
        EXPECT_TRUE(CoopReplication::isReplicatedLayerClip(clip)) << clip;
    }
    for (const char *clip : {"g8r1", "g8a1", "g8g1", "gd1", "g8d", "g8d12", "dead", "die", "pause1", "talk", "listen", "tlknorm"}) {
        EXPECT_FALSE(CoopReplication::isReplicatedLayerClip(clip)) << clip;
    }
}

// TSL wield type 10 uses 5-char ready stance ("g10r1") and flinch ("g10d1").
TEST(Creature, a_tsl_multi_digit_wield_flinch_reaches_the_replica_over_its_ready_stance) {
    for (const char *clip : {"g1r1", "g8r1", "g10r1", "G10R1", "creadyr"}) {
        EXPECT_TRUE(CoopReplication::isReadyStance(clip)) << clip;
    }
    for (const char *clip : {"gr1", "g8r", "g8r12", "g10r12", "g1xr1", "g10d1", "pause1", "walk"}) {
        EXPECT_FALSE(CoopReplication::isReadyStance(clip)) << clip;
    }

    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    const auto clips = [] {
        return std::vector<std::shared_ptr<graphics::Animation>> {makeAnimation("g10r1"), makeAnimation("g10d1")};
    };
    auto host = scene.newCreature(game, engine, 1, "coop_guest_4", makeModel("p_tsl_flinch_host", clips()));
    auto replica = scene.newCreature(game, engine, 2, "coop_guest_4", makeModel("p_tsl_flinch_guest", clips()));
    auto hostNode = modelNodeOf(host);
    auto replicaNode = modelNodeOf(replica);
    const int loopFlags = scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate;
    const int layerFlags = scene::AnimationFlags::overlay | scene::AnimationFlags::layer | scene::AnimationFlags::fireForget |
                           scene::AnimationFlags::propagate;

    hostNode->playAnimation("g10r1", nullptr, scene::AnimationProperties::fromFlags(loopFlags));
    hostNode->update(0.05f);
    const net::EntityState ready = CoopReplication::capture(*host, "k");
    ASSERT_EQ("g10r1", ready.anim);
    CoopReplication::apply(game, *replica, ready, net::kFieldAnim);
    ASSERT_EQ("g10r1", baseClip(*replicaNode));

    hostNode->playAnimation("g10d1", nullptr, scene::AnimationProperties::fromFlags(layerFlags));
    hostNode->update(0.2f);
    ASSERT_EQ("g10r1", baseClip(*hostNode));
    const net::EntityState flinching = CoopReplication::capture(*host, "k");
    EXPECT_EQ("g10d1", flinching.anim) << "capture() sends g10d1 over the 5-char g10r1 ready stance";
    EXPECT_TRUE(flinching.animFlags & scene::AnimationFlags::layer);

    CoopReplication::apply(game, *replica, flinching, net::kFieldAnim);
    EXPECT_TRUE(showsClip(*replicaNode, "g10d1"));
    EXPECT_EQ("g10r1", baseClip(*replicaNode));
}

// Playtest 2026-12-06 (v0.2.14): on the guest's screen NPCs slid around in
// conversations, standing still or in their talk pose. The guest's own
// conversation screen poses the participants: a listen or talk loop as a
// layer over the body, and the talking head as a layer. The host takes the
// loop away when the creature walks off; the replica kept it over the host's
// walk, and every node it animates stayed in that pose. And the replica took
// the layer on top for the host's clip: each change of the walk's pace
// started the walk over (all but still), and the host's time went to the layer.
TEST(Creature, a_replica_the_host_walks_in_a_conversation_walks_and_then_returns_to_its_talk_loop) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto model = makeModel("n_commm_guest", {makeAnimation("walk"), makeAnimation("pause1"), makeAnimation("tlknorm"),
                                             makeAnimation("listen"), makeAnimation("talk")});
    auto replica = scene.newCreature(game, engine, 2, "tar02_janice", model);
    auto node = modelNodeOf(replica);

    // It stands in its pause, and the guest's conversation screen poses it:
    // listening, its head talking.
    CoopReplication::apply(game, *replica, hostClip("pause1", 1.0f, 0.2f), net::kFieldAnim);
    replica->playDialogAnimation("listen", true, AnimationSource {10030, true});
    node->playAnimation("talk", nullptr,
                        scene::AnimationProperties::fromFlags(scene::AnimationFlags::layer | scene::AnimationFlags::propagate));
    node->update(0.05f);
    ASSERT_TRUE(showsClip(*node, "listen"));
    ASSERT_EQ("pause1", baseClip(*node));

    // The host's script walks it into place: the walk sets off at a tenth of its pace.
    CoopReplication::apply(game, *replica, hostClip("walk", 0.1f, 0.05f), net::kFieldAnim);
    EXPECT_EQ("walk", baseClip(*node));
    EXPECT_TRUE(replica->isReplicaWalking());
    node->update(0.05f);
    EXPECT_FALSE(showsClip(*node, "listen")) << "the listen loop goes as the walk starts, as on the host";

    // The host picks up the pace without starting the walk over.
    CoopReplication::apply(game, *replica, hostClip("walk", 1.2f, 0.4f), net::kFieldAnim);
    ASSERT_EQ("walk", baseClip(*node));
    const auto &walk = node->baseAnimationChannel()->get();
    EXPECT_FLOAT_EQ(1.2f, walk.properties.speed) << "the walk takes the host's pace";
    EXPECT_NEAR(0.4f, walk.time, 1e-4f) << "the host's time goes to the walk, not to the layer over it";
    const auto names = channelNames(*node);
    EXPECT_EQ(1, std::count(names.begin(), names.end(), "walk")) << "no second walk starting over";
    node->update(0.25f);
    EXPECT_NEAR(0.4f + 0.3f, node->baseAnimationChannel()->get().time, 1e-3f) << "and it walks on at that pace";

    // While it walks the conversation screen poses it no more.
    replica->playDialogAnimation("listen", true, AnimationSource {10030, true});
    replica->showPauseReadyAnimation(false);
    node->update(0.05f);
    EXPECT_FALSE(showsClip(*node, "listen"));
    EXPECT_EQ("walk", baseClip(*node));

    // It stops in place and talks: the host's talk loop, and the screen's poses again.
    CoopReplication::apply(game, *replica, hostClip("tlknorm", 1.0f, 0.1f), net::kFieldAnim);
    EXPECT_EQ("tlknorm", baseClip(*node));
    EXPECT_FALSE(replica->isReplicaWalking());
    replica->playDialogAnimation("listen", true, AnimationSource {10030, true});
    node->update(0.05f);
    EXPECT_TRUE(showsClip(*node, "listen"));
}

// The host moves a creature that stands in a loop (no walk of its own on the
// host): the replica walks or runs by its speed, at a pace to match, and
// shows the host's loop again once it stops.
TEST(Creature, a_replica_moved_in_its_standing_loop_shows_a_gait_by_its_speed) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    // A creature model (the test creature has no appearance): cwalk and crun.
    auto model = makeModel("n_commf_guest", {makeAnimation("cwalk"), makeAnimation("crun"), makeAnimation("cpause1"),
                                             makeAnimation("tlknorm")});
    auto replica = scene.newCreature(game, engine, 2, "tar02_woman", model);
    auto node = modelNodeOf(replica);
    const auto talking = hostClip("tlknorm", 1.0f, 0.3f);
    CoopReplication::apply(game, *replica, talking, net::kFieldAnim);

    EXPECT_FALSE(CoopReplication::presentGait(game, *replica, talking, 0.2f, false)) << "a shuffle is no walk";
    EXPECT_EQ("tlknorm", baseClip(*node));

    ASSERT_TRUE(CoopReplication::presentGait(game, *replica, talking, 1.4f, false));
    EXPECT_EQ("cwalk", baseClip(*node));
    EXPECT_GT(node->baseAnimationChannel()->get().properties.speed, 0.5f);
    EXPECT_LT(node->baseAnimationChannel()->get().properties.speed, 1.0f) << "a slow walk plays slower";
    EXPECT_TRUE(replica->isReplicaWalking());

    ASSERT_TRUE(CoopReplication::presentGait(game, *replica, talking, 5.0f, true));
    EXPECT_EQ("crun", baseClip(*node));

    EXPECT_TRUE(CoopReplication::presentGait(game, *replica, talking, 0.4f, true)) << "it slows down, still walking";
    EXPECT_EQ("cwalk", baseClip(*node));

    EXPECT_FALSE(CoopReplication::presentGait(game, *replica, talking, 0.0f, true));
    EXPECT_EQ("tlknorm", baseClip(*node)) << "stopped, it talks again";
    EXPECT_NEAR(0.3f, node->baseAnimationChannel()->get().time, 1e-4f);
    EXPECT_FALSE(replica->isReplicaWalking());
}

TEST(Creature, a_moving_remote_companion_walks_out_of_ready_stance_and_recovers_after_a_missing_clip) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto model = makeModel("paired_companion", {makeAnimation("g1r1"), makeAnimation("pause1"),
                                                 makeAnimation("walk"), makeAnimation("run")});
    auto replica = scene.newCreature(game, engine, 2, "carth", model);
    auto node = modelNodeOf(replica);
    auto ready = hostClip("g1r1", 1.0f, 0.15f);
    CoopReplication::apply(game, *replica, ready, net::kFieldAnim);
    ASSERT_TRUE(CoopReplication::presentGait(game, *replica, ready, 5.4f, false));
    EXPECT_EQ("run", baseClip(*node));
    node->update(0.1f);
    ASSERT_TRUE(CoopReplication::presentGait(game, *replica, ready, 5.4f, true));
    EXPECT_GT(node->baseAnimationChannel()->get().time, 0.0f);
    EXPECT_FALSE(CoopReplication::presentGait(game, *replica, ready, 0.0f, true));
    EXPECT_EQ("g1r1", baseClip(*node));

    auto missing = hostClip("runrf", 1.0f, 0.4f);
    ASSERT_TRUE(CoopReplication::presentGait(game, *replica, missing, 5.4f, false));
    EXPECT_EQ("run", baseClip(*node));
    EXPECT_FALSE(CoopReplication::presentGait(game, *replica, missing, 0.0f, true));
    EXPECT_EQ("pause1", baseClip(*node));
    EXPECT_FALSE(replica->isReplicaWalking());
}

TEST(Creature, the_guest_recovers_a_replaced_or_stopped_run_without_overriding_an_attack) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto model = makeModel("paired_guest", {makeAnimation("pause1"), makeAnimation("run"), makeAnimation("g1a1")});
    auto replica = scene.newCreature(game, engine, 2, "coop_guest_1", model);
    auto node = modelNodeOf(replica);
    const auto run = hostClip("run", 1.0f, 0.25f);
    CoopReplication::apply(game, *replica, hostClip("pause1", 1.0f, 0.0f), net::kFieldAnim);
    EXPECT_FALSE(CoopReplication::presentOwnGait(game, *replica, run, true, true, false));
    EXPECT_EQ("run", baseClip(*node)) << "the local pose must actually match the host's run";
    CoopReplication::paceClip(*replica, "run", 0.0f);
    EXPECT_FALSE(CoopReplication::presentOwnGait(game, *replica, run, true, true, false));
    EXPECT_FLOAT_EQ(1.0f, node->baseAnimationChannel()->get().properties.speed);

    EXPECT_TRUE(CoopReplication::presentOwnGait(game, *replica, net::EntityState{}, true, true, false));
    EXPECT_EQ("run", baseClip(*node));
    EXPECT_FALSE(CoopReplication::presentOwnGait(game, *replica, net::EntityState{}, false, true, true));
    EXPECT_EQ("pause1", baseClip(*node));
    const auto attack = hostClip("g1a1", 1.0f, 0.2f);
    CoopReplication::apply(game, *replica, attack, net::kFieldAnim);
    EXPECT_FALSE(CoopReplication::presentOwnGait(game, *replica, attack, true, true, false));
    EXPECT_EQ("g1a1", baseClip(*node));
}

// A clip the host plays on purpose (a scripted gesture, a knockdown) is the
// pose, moving or not.
TEST(Creature, a_replica_keeps_a_clip_the_host_plays_on_it_while_it_moves) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto model = makeModel("n_commm_guest", {makeAnimation("walk"), makeAnimation("pause1"), makeAnimation("kdbck")});
    auto replica = scene.newCreature(game, engine, 2, "tar02_thug", model);
    auto node = modelNodeOf(replica);
    const auto knocked = hostClip("kdbck", 1.0f, 0.1f);
    CoopReplication::apply(game, *replica, knocked, net::kFieldAnim);

    EXPECT_FALSE(CoopReplication::presentGait(game, *replica, knocked, 3.0f, false));
    EXPECT_EQ("kdbck", baseClip(*node));
    EXPECT_FALSE(replica->isReplicaWalking());

    EXPECT_FALSE(CoopReplication::isStandingLoop("kdbck"));
    EXPECT_TRUE(CoopReplication::isStandingLoop("pause1"));
    EXPECT_TRUE(CoopReplication::isStandingLoop("tlknorm"));
    EXPECT_TRUE(CoopReplication::isLocomotionClip("walkrf"));
    EXPECT_TRUE(CoopReplication::isLocomotionClip("CRUN"));
    EXPECT_TRUE(CoopReplication::isRunClip("runss"));
    EXPECT_TRUE(CoopReplication::isRunClip("crun"));
    EXPECT_FALSE(CoopReplication::isRunClip("walkss"));
    EXPECT_FALSE(CoopReplication::isRunClip("stealth"));
    EXPECT_FALSE(CoopReplication::isRunClip("runway")) << "not a locomotion clip";
    EXPECT_TRUE(CoopReplication::isReadyStance("g1r1"));
    EXPECT_TRUE(CoopReplication::isReadyStance("G8R1"));
    EXPECT_TRUE(CoopReplication::isReadyStance("creadyr"));
    EXPECT_FALSE(CoopReplication::isReadyStance("g1a1")) << "an attack";
    EXPECT_FALSE(CoopReplication::isReadyStance("g1d1")) << "a hit";
    EXPECT_FALSE(CoopReplication::isReadyStance("pause1"));
    EXPECT_FALSE(CoopReplication::isLocomotionClip("pause1"));
}

TEST(DialogGUI, should_animate_the_real_player_when_an_animated_cut_authors_no_stunt_participants) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto held = makeAnimation("cut010l");
    auto oneShot = makeAnimation("cut012");
    auto superModel = makeModel("supermodel", {held, oneShot});
    auto bodyModel = makeModel("player_body", {makeAnimation("cpause1")});
    bodyModel->setSuperModel(superModel);
    auto player = scene.newCreature(game, engine, 1, "player", bodyModel);
    // A party member at 0 hit points plays no dialog animation.
    player->setMaxHitPoints(1);
    player->setCurrentHitPoints(1);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    auto node = modelNodeOf(player);

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 0);

    // A held clip resolves through the supermodel and stays on the creature.
    Dialog::EntryReply inTank;
    inTank.animations.push_back({"PLAYER", 1409});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, inTank);

    ASSERT_EQ(node->animationChannels().size(), 1);
    EXPECT_EQ(node->activeAnimationName(), "cut010l");
    EXPECT_EQ(node->animationChannels().front().anim, held.get());
    EXPECT_TRUE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);
    node->update(0.6f);
    node->update(0.6f);
    EXPECT_FALSE(node->isAnimationFinished());

    // A one-shot clip from the same band group plays once.
    Dialog::EntryReply draining;
    draining.animations.push_back({"PLAYER", 1011});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, draining);

    EXPECT_EQ(node->activeAnimationName(), "cut012");
    EXPECT_EQ(node->animationChannels().front().anim, oneShot.get());
    EXPECT_FALSE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);
    node->update(0.6f);
    node->update(0.6f);
    EXPECT_TRUE(node->isAnimationFinished());
}

TEST(DialogGUI, should_animate_an_ordinary_participant_from_a_cut_band_ordinal) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto prone = makeAnimation("cut013l");
    auto rise = makeAnimation("cut014");
    auto ownerModel = makeModel("owner_body", {prone, rise});
    auto owner = scene.newCreature(game, engine, 2, "owner", ownerModel);
    auto node = modelNodeOf(owner);

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = false;
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    MixedStuntTestAccess::setOwner(gui, owner);

    Dialog::EntryReply lying;
    lying.animations.push_back({"OWNER", 1412});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, lying);
    EXPECT_EQ(node->activeAnimationName(), "cut013l");
    EXPECT_EQ(node->animationChannels().front().anim, prone.get());
    EXPECT_TRUE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);

    Dialog::EntryReply standing;
    standing.animations.push_back({"OWNER", 1013});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, standing);
    EXPECT_EQ(node->activeAnimationName(), "cut014");
    EXPECT_EQ(node->animationChannels().front().anim, rise.get());
    EXPECT_FALSE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);
}

TEST(DialogGUI, should_return_a_finished_cut_clip_to_the_pause_until_the_next_authored_animation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto idle = makeAnimation("cpause1");
    auto drain = makeAnimation("cut012");
    auto prone = makeAnimation("cut013l");
    auto ownerModel = makeModel("owner_body", {idle, drain, prone}, graphics::MdlClassification::character);
    auto owner = scene.newCreature(game, engine, 7, "owner", ownerModel);
    owner->resumeStateDrivenAnimation();
    auto node = modelNodeOf(owner);
    ASSERT_EQ(node->activeAnimationName(), "cpause1");

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    MixedStuntTestAccess::setOwner(gui, owner);

    // A one-shot cut clip runs to its end.
    Dialog::EntryReply draining;
    draining.animations.push_back({"OWNER", 1011});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, draining);
    EXPECT_EQ(node->activeAnimationName(), "cut012");

    node->update(0.6f);
    owner->update(0.0f);
    node->update(0.6f);
    owner->update(0.0f);

    // Having finished, it returns to the state-driven pause, which blends in.
    ASSERT_EQ(node->animationChannels().size(), 2);
    EXPECT_FALSE(node->isAnimationFinished());
    EXPECT_EQ(node->activeAnimationName(), "cpause1");
    EXPECT_EQ(node->animationChannels().front().anim, idle.get());

    // The authored sequence puts a script-only entry between the two clips. It
    // leaves the pause in place.
    Dialog::EntryReply scriptOnly;
    MixedStuntTestAccess::updateAnimationsForEntry(gui, scriptOnly);
    owner->update(0.0f);
    EXPECT_EQ(node->activeAnimationName(), "cpause1");
    EXPECT_EQ(node->animationChannels().front().anim, idle.get());

    // The next authored animation replaces it.
    Dialog::EntryReply lying;
    lying.animations.push_back({"OWNER", 1412});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, lying);
    owner->update(0.0f);
    EXPECT_EQ(node->activeAnimationName(), "cut013l");
    EXPECT_TRUE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);

    // A looping clip is not dropped when it passes its end either.
    node->update(0.6f);
    owner->update(0.0f);
    node->update(0.6f);
    owner->update(0.0f);
    EXPECT_FALSE(node->isAnimationFinished());
    EXPECT_EQ(node->activeAnimationName(), "cut013l");

    // Finishing the dialogue leaves the last list's participants as they are.
    MixedStuntTestAccess::finish(gui);
    EXPECT_EQ(node->activeAnimationName(), "cut013l");
}

TEST(DialogGUI, should_drive_stunt_and_ordinary_participants_from_one_animated_cut_entry) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    // Both models carry a clip of the same name, so the assertions below
    // distinguish the model each participant was driven from.
    auto stuntClip = makeAnimation("cut001w");
    auto stuntModel = makeModel("principal_stunt", {stuntClip});
    auto principalModel = makeModel("principal_body", {makeAnimation("cut001w")});
    auto principal = scene.newCreature(game, engine, 3, "owner", principalModel);
    auto extraClip = makeAnimation("cut001w");
    auto extraModel = makeModel("extra_body", {extraClip});
    auto extra = scene.newCreature(game, engine, 4, "player", extraModel);
    // A party member at 0 hit points plays no dialog animation.
    extra->setMaxHitPoints(1);
    extra->setCurrentHitPoints(1);
    game.party().addMember(kNpcPlayer, extra);
    game.party().setPlayer(extra);

    EXPECT_CALL(engine.resourceModule().models(), get("principal_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    dialog->stunts.push_back({"OWNER", "principal_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::setOwner(gui, principal);
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);

    Dialog::EntryReply entry;
    entry.animations.push_back({"OWNER", 1200});
    entry.animations.push_back({"PLAYER", 1200});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);

    // The stunt-bound principal is driven from the stunt model.
    auto principalNode = modelNodeOf(principal);
    ASSERT_EQ(principalNode->animationChannels().size(), 1);
    EXPECT_EQ(principalNode->animationChannels().front().anim, stuntClip.get());

    // The ordinary extra is driven from its own model in the same entry.
    auto extraNode = modelNodeOf(extra);
    ASSERT_EQ(extraNode->animationChannels().size(), 1);
    EXPECT_EQ(extraNode->animationChannels().front().anim, extraClip.get());
}

TEST(DialogGUI, should_keep_driving_fully_stunted_animated_cuts_from_the_stunt_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto first = makeAnimation("cut001w");
    auto second = makeAnimation("cut002w");
    auto stuntModel = makeModel("player_stunt", {first, second});
    auto bodyModel = makeModel("player_body", {makeAnimation("cut001w"), makeAnimation("cpause1")});
    auto player = scene.newCreature(game, engine, 5, "player", bodyModel);
    // A party member at 0 hit points plays no dialog animation.
    player->setMaxHitPoints(1);
    player->setCurrentHitPoints(1);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    auto node = modelNodeOf(player);

    EXPECT_CALL(engine.resourceModule().models(), get("player_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    dialog->stunts.push_back({"PLAYER", "player_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);

    Dialog::EntryReply entry;
    entry.animations.push_back({"PLAYER", 1201});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);

    ASSERT_EQ(node->animationChannels().size(), 1);
    EXPECT_EQ(node->activeAnimationName(), "cut002w");
    EXPECT_EQ(node->animationChannels().front().anim, second.get());
    EXPECT_FALSE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);
    EXPECT_TRUE(node->animationChannels().front().properties.flags & scene::AnimationFlags::propagate);
}

TEST(DialogGUI, should_not_animate_a_stunt_participant_from_its_own_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    // The stunt model is the authored source, and it lacks the requested clip.
    // The creature's own model carries a clip of that name, which must not be
    // substituted for it.
    auto stuntModel = makeModel("owner_stunt", {makeAnimation("cut001w")});
    auto ownModel = makeModel("owner_body", {makeAnimation("cpause1"), makeAnimation("cut002w")},
                              graphics::MdlClassification::character);
    auto owner = scene.newCreature(game, engine, 8, "owner", ownModel);
    owner->resumeStateDrivenAnimation();
    auto node = modelNodeOf(owner);
    ASSERT_EQ(node->activeAnimationName(), "cpause1");

    EXPECT_CALL(engine.resourceModule().models(), get("owner_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    dialog->stunts.push_back({"OWNER", "owner_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::setOwner(gui, owner);
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);

    Dialog::EntryReply entry;
    entry.animations.push_back({"OWNER", 1201});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);

    EXPECT_EQ(node->activeAnimationName(), "cpause1");
}

TEST(DialogGUI, should_not_resolve_dialoganimations_ordinals_against_a_stunt_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    // Shape of 650DAN/650kreia: a stunt-bound participant that also receives a
    // dialoganimations ordinal.
    auto stuntClip = makeAnimation("cut001w");
    auto stuntModel = makeModel("owner_stunt", {stuntClip});
    auto talk = makeAnimation("tlknorm");
    auto ownerModel = makeModel("owner_body", {talk, makeAnimation("cpause1")});
    auto owner = scene.newCreature(game, engine, 6, "owner", ownerModel);
    auto node = modelNodeOf(owner);

    EXPECT_CALL(engine.resourceModule().models(), get("owner_stunt"))
        .WillOnce(Return(stuntModel));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    // The ordinal is resolved once.
    EXPECT_CALL(static_cast<MockAnimations &>(engine.services().game.animations), findDialogAnimation(_))
        .Times(1)
        .WillRepeatedly(makeDialogAnimations());
    // The pause the pose goes over asks about its own ID.
    EXPECT_CALL(static_cast<MockAnimations &>(engine.services().game.animations), isDialogAnimation(_))
        .Times(AnyNumber());
    // Only a dialog animation is played.
    EXPECT_CALL(static_cast<MockAnimations &>(engine.services().game.animations), isDialogAnimation(10030))
        .WillRepeatedly(Return(true));
    // The ID names its animations.2da row for the creature's model.
    ON_CALL(static_cast<MockAnimations &>(engine.services().game.animations), getNameById(18))
        .WillByDefault(Return("tlknorm"));
    engine.initCombatTables();

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = false;
    dialog->stunts.push_back({"OWNER", "owner_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::setOwner(gui, owner);
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);

    Dialog::EntryReply entry;
    entry.animations.push_back({"OWNER", 10030});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);

    // Resolved through dialoganimations.2da on the creature's own model, and
    // the stunt model was never asked for a semantic animation name. The talk
    // loop goes on as a layer.
    ASSERT_EQ(node->animationChannels().size(), 1);
    EXPECT_EQ(node->animationChannels().front().anim, talk.get());
    EXPECT_TRUE(node->animationChannels().front().properties.flags & scene::AnimationFlags::layer);
    EXPECT_NE(node->animationChannels().front().anim, stuntClip.get());
    EXPECT_FALSE(owner->isStuntMode());
}

TEST(Object, should_convert_credits_to_party_gold_when_looted_by_party_member) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeBaseItemsTable()));
    // Item deserialization incidentally looks up inventory icons; no texture
    // is needed.
    EXPECT_CALL(engine.resourceModule().textures(), get(AnyOf("ii_credits_001", "ii_datapad_001"), _))
        .Times(AnyNumber());

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    auto footlocker = game.newPlaceable();
    footlocker->addItem(makeItem(game, "g_i_credits001", 0, 5));
    footlocker->addItem(makeItem(game, "g_i_credits002", 0, 10));
    footlocker->addItem(makeItem(game, "g_i_datapad001", 1, 1));

    footlocker->moveAllItemsTo(*player);

    EXPECT_EQ(game.party().gold(), 15);
    ASSERT_EQ(player->items().size(), 1);
    EXPECT_EQ(player->items().front()->tag(), "g_i_datapad001");
    EXPECT_EQ(player->items().front()->stackSize(), 1);
    EXPECT_TRUE(footlocker->items().empty());
}

TEST(Object, should_turn_a_credit_item_given_to_a_party_member_into_gold) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(AnyOf("ii_credits_001", "ii_datapad_001"), _))
        .Times(AnyNumber());

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    player->addItem(makeItem(game, "g_i_credits015", 0, 15));
    player->addItem(makeItem(game, "g_i_datapad001", 1, 1));

    EXPECT_EQ(game.party().gold(), 15);
    ASSERT_EQ(player->items().size(), 1);
    EXPECT_EQ(player->items().front()->tag(), "g_i_datapad001");
}

TEST(Object, should_convert_credits_to_gold_for_any_creature) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeBaseItemsTable()));
    // Item deserialization incidentally looks up inventory icons; no texture
    // is needed.
    EXPECT_CALL(engine.resourceModule().textures(), get("ii_credits_001", _))
        .Times(AnyNumber());

    auto thug = game.newCreature();

    auto footlocker = game.newPlaceable();
    footlocker->addItem(makeItem(game, "g_i_credits001", 0, 5));

    footlocker->moveAllItemsTo(*thug);

    EXPECT_EQ(game.party().gold(), 0);
    ASSERT_EQ(thug->items().size(), 0);
    EXPECT_EQ(thug->gold(), 5);
    EXPECT_TRUE(footlocker->items().empty());
}

// A door record holding more current hit points than its maximum, as the
// Peragus door templates do.
static std::shared_ptr<Gff> makeOverfullDoorRecord() {
    return Gff::Builder()
        .field(Gff::Field::newByte("GenericType", 1))
        .field(Gff::Field::newShort("HP", 15))
        .field(Gff::Field::newShort("CurrentHP", 45))
        .build();
}

static void expectDoorResources(TestEngine &engine) {
    testSceneGraph(engine);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get(_, ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeDoorWalkmesh()));
}

TEST(DoorHitPoints, should_cap_current_hit_points_at_the_maximum_for_a_door_made_from_its_template) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    expectDoorResources(engine);
    EXPECT_CALL(engine.resourceModule().gffs(), get("overfull", ResType::Utd))
        .WillRepeatedly(Return(makeOverfullDoorRecord()));
    auto entry = Gff::Builder()
                     .field(Gff::Field::newResRef("TemplateResRef", "overfull"))
                     .build();

    auto door = game.newDoor();
    door->deserialize(*entry, SerializedIdentityContext::templateResource());

    EXPECT_EQ(door->hitPoints(), 15);
    EXPECT_EQ(door->currentHitPoints(), 15);
}

TEST(DoorHitPoints, should_keep_the_current_hit_points_a_saved_door_records) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    expectDoorResources(engine);

    auto door = game.newDoor();
    door->deserialize(*makeOverfullDoorRecord(), SerializedIdentityContext::moduleGraph("save"));

    EXPECT_EQ(door->hitPoints(), 15);
    EXPECT_EQ(door->currentHitPoints(), 45);
}

TEST(UnlockObjectAction, should_unlock_and_open_plot_nonlockable_door_unlocking_itself) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = game.newDoor();
    door->setLocked(true);
    door->setPlotFlag(true);
    auto action = game.newAction<UnlockObjectAction>(door);

    action->execute(action, *door, 0.0f);

    EXPECT_FALSE(door->isLocked());
    EXPECT_TRUE(door->isOpen());
    EXPECT_TRUE(action->isCompleted());
}

TEST(UnlockObjectAction, should_unlock_plot_nonlockable_placeable_without_opening_it) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto placeable = game.newPlaceable();
    placeable->setLocked(true);
    placeable->setPlotFlag(true);
    auto action = game.newAction<UnlockObjectAction>(placeable);

    action->execute(action, *placeable, 0.0f);

    EXPECT_FALSE(placeable->isLocked());
    EXPECT_FALSE(placeable->isOpen());
    EXPECT_TRUE(action->isCompleted());
}

TEST(UnlockObjectAction, should_be_idempotent_for_unlocked_supported_targets) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = game.newDoor();
    auto placeable = game.newPlaceable();
    auto doorAction = game.newAction<UnlockObjectAction>(door);
    auto placeableAction = game.newAction<UnlockObjectAction>(placeable);

    doorAction->execute(doorAction, *door, 0.0f);
    placeableAction->execute(placeableAction, *placeable, 0.0f);

    EXPECT_FALSE(door->isLocked());
    EXPECT_FALSE(door->isOpen());
    EXPECT_TRUE(doorAction->isCompleted());
    EXPECT_FALSE(placeable->isLocked());
    EXPECT_FALSE(placeable->isOpen());
    EXPECT_TRUE(placeableAction->isCompleted());
}

TEST(UnlockObjectAction, should_complete_safely_for_missing_destroyed_or_unsupported_target) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto actor = game.newCreature();
    auto destroyed = game.newPlaceable();
    destroyed->damage(std::numeric_limits<int>::max(), actor);
    destroyed->setLocked(true);

    auto missingAction = game.newAction<UnlockObjectAction>(std::shared_ptr<Object>());
    auto destroyedAction = game.newAction<UnlockObjectAction>(destroyed);
    auto unsupportedTarget = game.newCreature();
    auto unsupportedAction = game.newAction<UnlockObjectAction>(unsupportedTarget);
    // A placeable works at a lock at once, so the destroyed and unsupported
    // targets are reached on the first tick.
    auto worker = game.newPlaceable();

    EXPECT_NO_THROW(missingAction->execute(missingAction, *actor, 0.0f));
    EXPECT_NO_THROW(destroyedAction->execute(destroyedAction, *worker, 0.0f));
    EXPECT_NO_THROW(unsupportedAction->execute(unsupportedAction, *worker, 0.0f));

    EXPECT_TRUE(missingAction->isCompleted());
    EXPECT_TRUE(destroyedAction->isCompleted());
    EXPECT_TRUE(destroyed->isLocked());
    EXPECT_TRUE(unsupportedAction->isCompleted());
}

TEST(TransitionPresentationLifecycle, should_construct_and_destroy_hud_before_gameplay_module_exists) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    ASSERT_EQ(game.module(), nullptr);
    EXPECT_NO_THROW({
        auto hud = std::make_unique<HUD>(game, engine.services());
    });
}

TEST(TransitionPresentationLifecycle, should_hide_empty_destination_before_gui_controls_are_loaded) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    AreaTransition transition(game, engine.services());

    EXPECT_NO_THROW(transition.show("Destination Area", true));
    ASSERT_TRUE(transition.isVisible());

    EXPECT_NO_THROW(transition.show("", true));
    EXPECT_FALSE(transition.isVisible());
}

TEST(StatusSummaryPresentation, should_tolerate_controls_not_yet_loaded_and_defer_snapshot) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    StatusSummaryAccumulator accumulator;
    accumulator.submit(StatusSummaryCategory::Journal);
    TestStatusSummary summary(game, engine.services(), accumulator);

    EXPECT_FALSE(summary.presentPending());
    EXPECT_FALSE(summary.isVisible());
    EXPECT_TRUE(accumulator.pending().entry(StatusSummaryCategory::Journal).active);
    EXPECT_FALSE(accumulator.displayed());
}

TEST(StatusSummaryPresentation, should_select_authored_resource_for_each_game) {
    TestEngine &engine = testEngine();
    StubConsole console;
    StatusSummaryAccumulator k1Accumulator;
    StatusSummaryAccumulator k2Accumulator;
    Game k1(GameID::KotOR, "", engine.options(), engine.services(), console);
    Game k2(GameID::TSL, "", engine.options(), engine.services(), console);

    TestStatusSummary k1Summary(k1, engine.services(), k1Accumulator);
    TestStatusSummary k2Summary(k2, engine.services(), k2Accumulator);

    EXPECT_EQ(k1Summary.resRef(), "statussummary");
    EXPECT_EQ(k2Summary.resRef(), "statussummary_p");
}

TEST(JournalStatusSummary, should_submit_journal_through_game_accumulator) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    game.submitStatusSummary(StatusSummaryCategory::Journal);
    game.submitStatusSummary(StatusSummaryCategory::Journal);

    auto active = game.statusSummary().pending().activeCategories();
    ASSERT_EQ(active.size(), 1u);
    EXPECT_EQ(active.front(), StatusSummaryCategory::Journal);
}

TEST(StatusSummaryInput, visible_summary_consumes_mouse_down_and_mouse_up) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    StatusSummaryAccumulator accumulator;
    TestStatusSummary summary(game, engine.services(), accumulator);
    auto gui = std::make_shared<NiceMock<gui::MockGUI>>();
    summary.injectGUI(gui);
    summary.setVisible(true);

    auto down = input::Event::newMouseButtonDown(
        {input::MouseButton::Left, true, 1, 10, 10});
    auto up = input::Event::newMouseButtonUp(
        {input::MouseButton::Left, false, 1, 10, 10});
    EXPECT_CALL(*gui, handle(_)).Times(2).WillRepeatedly(Return(false));

    EXPECT_TRUE(summary.handle(down));
    EXPECT_TRUE(summary.handle(up));
}

TEST(StatusSummaryInput, hidden_summary_does_not_consume_world_input) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    StatusSummaryAccumulator accumulator;
    TestStatusSummary summary(game, engine.services(), accumulator);
    auto gui = std::make_shared<NiceMock<gui::MockGUI>>();
    summary.injectGUI(gui);
    summary.setVisible(false);

    EXPECT_CALL(*gui, handle(_)).Times(0);
    EXPECT_FALSE(summary.handle(input::Event::newMouseButtonDown(
        {input::MouseButton::Left, true, 1, 10, 10})));
}

TEST(TransitionPresentationLayout, should_top_anchor_and_horizontally_center_authored_gui) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestAreaTransition presentation(game, engine.services());
    NiceMock<gui::MockGUI> gui;

    // The game-GUI base applies the scaled-mode default first; the
    // transition presentation then overrides it with its own anchoring.
    EXPECT_CALL(gui, setScaling(gui::GUI::ScalingMode::Scaled));
    EXPECT_CALL(gui, setResolution(640, 480));
    EXPECT_CALL(gui, setScaling(gui::GUI::ScalingMode::ScaledTopCenter));

    presentation.preload(gui);
}

TEST(TransitionPresentationLayout, should_uniformly_scale_and_top_anchor_the_authored_canvas) {
    TestEngine &engine = testEngine();
    graphics::GraphicsOptions options;
    options.width = 3440;
    options.height = 1440;
    gui::GUIClock clock;
    gui::Tooltip tooltip {options};
    gui::GUI guiInstance(options, engine.services().scene.graphs, engine.services().graphics, engine.services().resource, clock, tooltip);
    guiInstance.setResolution(640, 480);
    guiInstance.setScaling(gui::GUI::ScalingMode::ScaledTopCenter);

    auto rootExtent = Gff::Builder()
                          .field(Gff::Field::newInt("LEFT", 0))
                          .field(Gff::Field::newInt("TOP", 0))
                          .field(Gff::Field::newInt("WIDTH", 640))
                          .field(Gff::Field::newInt("HEIGHT", 480))
                          .build();
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(gui::ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "ROOT"))
                    .field(Gff::Field::newStruct("EXTENT", std::move(rootExtent)))
                    .field(Gff::Field::newList("CONTROLS", {}))
                    .build();

    guiInstance.load(*root);

    EXPECT_FLOAT_EQ(guiInstance.scale(), 3.0f);
    EXPECT_EQ(guiInstance.rootOffset(), glm::ivec2(760, 0));
    EXPECT_EQ(guiInstance.rootControl().extent().width, 1920);
    EXPECT_EQ(guiInstance.rootControl().extent().height, 1440);
}

// Every game GUI must receive the scaling default from the base preload. The
// in-game menu forgot to chain it, which left its top navigation icon strip
// unscaled and floating over the correctly scaled subscreens - the regression
// these lock out. They assert the chaining, not which mode the default is.

TEST(GameGUIScalingDefault, should_apply_default_scaling_to_in_game_menu) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestInGameMenu menu(game, engine.services());
    NiceMock<gui::MockGUI> gui;

    EXPECT_CALL(gui, setScaling(gui::GUI::ScalingMode::Scaled));

    menu.preload(gui);
}

// K1's in-game menu has no Party tab (only K2's menu bar has one): asked to
// open it, the menu does nothing. It dereferenced the missing screen before
// (p1k2menus_probe `openmenu party` on the K1 HUD).
TEST(InGameMenuParty, a_k1_menu_without_a_party_tab_ignores_opening_it) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestInGameMenu menu(game, engine.services());
    EXPECT_FALSE(menu.hasPartySelection());
    menu.openPartySelection();
}

TEST(GameGUIScalingDefault, should_apply_default_scaling_to_loading_screen) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestLoadingScreen screen(game, engine.services());
    NiceMock<gui::MockGUI> gui;

    EXPECT_CALL(gui, setScaling(gui::GUI::ScalingMode::Scaled));

    screen.preload(gui);
}

TEST(GameGUIScalingDefault, should_apply_default_scaling_to_main_menu) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestMainMenu menu(game, engine.services());
    NiceMock<gui::MockGUI> gui;

    EXPECT_CALL(gui, setScaling(gui::GUI::ScalingMode::Scaled));
    EXPECT_CALL(gui, setResolution(800, 600));

    menu.preload(gui);
}

TEST(GUIControlLayout, should_scale_text_uniformly_when_geometry_uses_different_axis_factors) {
    TestEngine &engine = testEngine();
    graphics::GraphicsOptions options;
    options.width = 1920;
    options.height = 1080;
    options.guiTextScale = 1.25f;
    gui::GUIClock clock;
    gui::Tooltip tooltip {options};
    gui::GUI guiInstance(options, engine.services().scene.graphs, engine.services().graphics, engine.services().resource, clock, tooltip);
    guiInstance.setResolution(640, 480);
    TestScaledControl control(guiInstance, engine);
    control.setAuthoredGeometry({20, 30, 200, 80}, 8, 8);

    control.stretch(3.0f, 2.25f);

    EXPECT_EQ(control.extent().left, 60);
    EXPECT_EQ(control.extent().top, 67);
    EXPECT_EQ(control.extent().width, 600);
    EXPECT_EQ(control.extent().height, 180);
    EXPECT_FLOAT_EQ(control.scale(), 2.8125f);
}

TEST(GalleryHUDPresentation, should_clear_capture_flags_without_a_loaded_gui) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    HUD hud(game, engine.services());
    HUDTestAccess::setCapturePresentation(hud, true, true, true);

    hud.clearCapturePresentation();

    EXPECT_EQ(HUDTestAccess::capturePresentation(hud), std::make_tuple(false, false, false));
}

TEST(GUIInputCoordinates, should_hit_screen_positioned_controls_without_authored_root_offset) {
    TestEngine &engine = testEngine();
    graphics::GraphicsOptions options;
    options.width = 1920;
    options.height = 1080;
    gui::GUIClock clock;
    gui::Tooltip tooltip {options};
    gui::GUI guiInstance(options, engine.services().scene.graphs, engine.services().graphics, engine.services().resource, clock, tooltip);
    guiInstance.setResolution(640, 480);
    guiInstance.setScaling(gui::GUI::ScalingMode::PositionRelativeToCenter);

    auto rootExtent = Gff::Builder()
                          .field(Gff::Field::newInt("LEFT", -320))
                          .field(Gff::Field::newInt("TOP", -240))
                          .field(Gff::Field::newInt("WIDTH", 640))
                          .field(Gff::Field::newInt("HEIGHT", 480))
                          .build();
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(gui::ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "ROOT"))
                    .field(Gff::Field::newStruct("EXTENT", std::move(rootExtent)))
                    .field(Gff::Field::newList("CONTROLS", {}))
                    .build();
    guiInstance.load(*root);

    bool clicked = false;
    auto button = std::make_shared<gui::Button>(
        guiInstance,
        engine.services().scene.graphs,
        engine.services().graphics,
        engine.services().resource);
    button->setTag("REPLY");
    button->setExtent({400, 800, 400, 100});
    button->setOnClick([&clicked]() { clicked = true; });
    guiInstance.addControlToFront(button, gui::IGUI::ControlCoordinates::Screen);

    guiInstance.handle(input::Event::newMouseMotion({500, 850, 0.0f, 0.0f}));
    EXPECT_TRUE(button->isSelected());
    guiInstance.handle(input::Event::newMouseButtonDown(
        {input::MouseButton::Left, true, 1, 500, 850}));
    EXPECT_TRUE(guiInstance.handle(input::Event::newMouseButtonUp(
        {input::MouseButton::Left, false, 1, 500, 850})));
    EXPECT_TRUE(clicked);
}

TEST(CharGenDescriptionLayout, should_preserve_k1_authored_description_width) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    NiceMock<gui::MockGUI> gui;
    gui::Label remaining(gui, engine.services().scene.graphs, engine.services().graphics, engine.services().resource);
    gui::ListBox description(gui, engine.services().scene.graphs, engine.services().graphics, engine.services().resource);
    remaining.setExtent({20, 20, 200, 40});
    description.setExtent({300, 80, 260, 300});

    styleChargenTitles(game.isTSL(), remaining, description);

    EXPECT_EQ(description.extent().left, 300);
    EXPECT_EQ(description.extent().width, 260);
}

TEST(CharGenDescriptionLayout, should_align_tsl_description_with_remaining_panel) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    NiceMock<gui::MockGUI> gui;
    gui::Label remaining(gui, engine.services().scene.graphs, engine.services().graphics, engine.services().resource);
    gui::ListBox description(gui, engine.services().scene.graphs, engine.services().graphics, engine.services().resource);
    remaining.setExtent({300, 20, 320, 40});
    description.setExtent({340, 80, 240, 300});

    styleChargenTitles(game.isTSL(), remaining, description);

    EXPECT_EQ(description.extent().left, 340);
    EXPECT_EQ(description.extent().width, 280);
}

TEST(GUIScaledBorders, should_scale_border_and_hilight_dimensions_equally) {
    TestEngine &engine = testEngine();
    graphics::GraphicsOptions options;
    options.width = 1920;
    options.height = 1080;
    options.guiBorderScale = 1.25f;
    gui::GUIClock clock;
    gui::Tooltip tooltip {options};
    gui::GUI guiInstance(options, engine.services().scene.graphs, engine.services().graphics, engine.services().resource, clock, tooltip);
    guiInstance.setResolution(800, 600);
    guiInstance.setScaling(gui::GUI::ScalingMode::Scaled);
    TestScaledControl protoRow(guiInstance, engine);
    protoRow.setAuthoredGeometry({100, 100, 200, 40}, 8, 8);

    protoRow.stretch(guiInstance.scale(), guiInstance.scale());

    EXPECT_EQ(protoRow.extent().width, 360);
    EXPECT_EQ(protoRow.extent().height, 72);
    EXPECT_EQ(protoRow.border().dimension, 18);
    EXPECT_EQ(protoRow.hilight().dimension, 18);
}

TEST(GUIListScale, should_change_row_density_without_changing_the_list_viewport) {
    TestEngine &engine = testEngine();
    graphics::GraphicsOptions options;
    options.guiListScale = 0.5f;
    options.guiTextScale = 0.75f;
    gui::GUIClock clock;
    gui::Tooltip tooltip {options};
    gui::GUI guiInstance(options, engine.services().scene.graphs, engine.services().graphics, engine.services().resource, clock, tooltip);

    resource::generated::GUI_CONTROLS definition;
    definition.CONTROLTYPE = static_cast<int>(gui::ControlType::ListBox);
    definition.EXTENT = {120, 20, 30, 100};
    definition.PADDING = 4;
    resource::generated::GUI_CONTROLS_PROTOITEM proto;
    proto.CONTROLTYPE = static_cast<int>(gui::ControlType::Button);
    proto.EXTENT = {20, 0, 0, 80};
    proto.BORDER.DIMENSION = 2;
    proto.HILIGHT = resource::generated::GUI_BORDER {};
    proto.HILIGHT->DIMENSION = 2;
    definition.PROTOITEM = std::move(proto);

    gui::ListBox listBox(guiInstance, engine.services().scene.graphs, engine.services().graphics, engine.services().resource);
    listBox.load(definition, false);
    for (int i = 0; i < 10; ++i) {
        gui::ListBox::Item item;
        item.tag = std::to_string(i);
        listBox.addItem(std::move(item));
    }

    listBox.stretch(2.0f, 2.0f, gui::Control::kStretchAll);

    EXPECT_EQ(listBox.extent().width, 200);
    EXPECT_EQ(listBox.extent().height, 240);
    // The rows are laid out inside the list, the padding in from its left
    // and top, whatever place the prototype is authored at.
    EXPECT_EQ(listBox.protoItem().extent().left, 44);
    EXPECT_EQ(listBox.protoItem().extent().top, 64);
    EXPECT_EQ(listBox.protoItem().extent().width, 192);
    EXPECT_EQ(listBox.protoItem().extent().height, 20);
    // The 50% row density changes row art and pitch, but text follows the
    // regular GUI layout scale and its own text setting.
    EXPECT_FLOAT_EQ(listBox.protoItem().scale(), 1.5f);
    EXPECT_EQ(listBox.protoItem().border().dimension, 2);
    listBox.handleMouseMotion(listBox.protoItem().extent().left, 170);
    EXPECT_EQ(listBox.selectedItemIndex(), 4);
}

TEST(GUIExternalRendererGeometry, should_fit_action_icons_to_their_icon_control) {
    // The throwing uniform callback captures this test's stack. Do not leave it
    // on the shared engine for later loading/fade presentation to invoke.
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto gui = std::make_shared<NiceMock<gui::MockGUI>>();
    auto button = std::make_shared<gui::Button>(
        *gui,
        engine.services().scene.graphs,
        engine.services().graphics,
        engine.services().resource);
    button->setExtent({900, 360, 72, 120});
    auto iconControl = std::make_shared<gui::Button>(
        *gui,
        engine.services().scene.graphs,
        engine.services().graphics,
        engine.services().resource);
    iconControl->setExtent({906, 390, 60, 60});
    ActionBar actionBar(game, engine.services());
    ActionBarTestAccess::addAttackAction(actionBar, button, iconControl);
    auto icon = std::make_shared<graphics::Texture>("action", graphics::TextureType::TwoDim, graphics::Texture::Properties {});
    ON_CALL(engine.resourceModule().textures(), get(_, _)).WillByDefault(Return(icon));

    glm::mat4 model;
    ON_CALL(engine.graphicsModule().uniforms(), setLocals(_))
        .WillByDefault(Invoke([&](const std::function<void(graphics::LocalUniforms &)> &setter) {
            graphics::LocalUniforms locals;
            setter(locals);
            model = locals.model;
            throw std::runtime_error("captured action icon geometry");
        }));

    EXPECT_THROW(actionBar.render(), std::runtime_error);
    EXPECT_FLOAT_EQ(model[0][0], 60.0f);
    EXPECT_FLOAT_EQ(model[1][1], 60.0f);
    EXPECT_FLOAT_EQ(model[3][0], 906.0f);
    EXPECT_FLOAT_EQ(model[3][1], 390.0f);
}

TEST(CameraProjection, dialog_close_ups_center_the_speaker_on_both_sides_of_the_conversation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto &graph = testSceneGraph(engine);
    auto actor = [&](const std::string &tag, glm::vec3 where) {
        auto creature = game.newObject<TestCreature>(tag, game, engine.services());
        creature->setSceneNode(graph.newModel(makeModel(tag, {}), scene::ModelUsage::Creature));
        creature->setPosition(where);
        return creature;
    };
    auto first = actor("speaker", {1.0f, 2.0f, 0.0f});
    auto second = actor("listener", {3.0f, 3.0f, 0.0f});
    auto dialog = game.newDialogCamera();
    dialog->load();
    for (bool modelPoints : {false, true}) {
        dialog->startConversation(modelPoints);
        for (auto speaker : {first, second}) {
            auto listener = speaker == first ? second : first;
            for (float pullBack : {0.0f, 0.4f}) {
                dialog->setShot(speaker, listener, {DialogCamera::kFaceAngle, 0.05f, 0.0f, pullBack});
                auto camera = dialog->cameraSceneNode()->camera();
                ASSERT_TRUE(camera);
                auto point = speaker->position();
                point.z += speaker->cameraHookHeight() + (modelPoints ? 0.0f : 0.1f);
                const auto clip = camera->projection() * camera->view() * glm::vec4(point, 1.0f);
                ASSERT_GT(clip.w, 0.0f);
                EXPECT_NEAR(0.0f, clip.x / clip.w, 1e-4f);
                EXPECT_LT(std::abs(clip.y / clip.w), 1.0f);
            }
        }
    }
}

TEST(CameraProjection, should_follow_a_resolution_change_after_all_camera_types_load) {
    TestEngine &engine = testEngine();
    auto originalGraphicsOptions = engine.options().graphics;
    engine.options().graphics.width = 800;
    engine.options().graphics.height = 600;
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto &graph = testSceneGraph(engine);
    ON_CALL(graph, newCamera())
        .WillByDefault(Invoke([&]() {
            return std::make_shared<scene::CameraSceneNode>(
                graph,
                engine.services().graphics,
                engine.services().audio,
                engine.services().resource);
        }));

    auto firstPerson = game.newFirstPersonCamera(glm::radians(75.0f));
    auto thirdPerson = game.newThirdPersonCamera({"", 3.2f, 83.0f, 0.45f, 55.0f});
    auto dialog = game.newDialogCamera();
    auto animated = game.newAnimatedCamera();
    auto stationary = game.newStaticCamera();

    firstPerson->load();
    thirdPerson->load();
    dialog->load();
    animated->load();
    auto staticCameraGff = Gff::Builder()
                               .field(Gff::Field::newInt("CameraID", 1))
                               .field(Gff::Field::newFloat("FieldOfView", 55.0f))
                               .field(Gff::Field::newFloat("Height", 0.0f))
                               .field(Gff::Field::newVector("Position", glm::vec3(0.0f)))
                               .field(Gff::Field::newOrientation("Orientation", glm::quat(1.0f, 0.0f, 0.0f, 0.0f)))
                               .field(Gff::Field::newFloat("Pitch", 0.0f))
                               .build();
    stationary->deserialize(*staticCameraGff);

    engine.options().graphics.width = 1920;
    engine.options().graphics.height = 1080;

    std::array<Camera *, 5> cameras {firstPerson.get(), thirdPerson.get(), dialog.get(), animated.get(), stationary.get()};
    for (Camera *camera : cameras) {
        camera->update(0.0f);
        auto projection = std::dynamic_pointer_cast<graphics::PerspectiveCamera>(camera->cameraSceneNode()->camera());
        ASSERT_TRUE(projection);
        EXPECT_FLOAT_EQ(projection->aspect(), 16.0f / 9.0f);
    }

    engine.options().graphics = originalGraphicsOptions;
}

TEST(PointerSelection, should_ignore_an_object_behind_the_camera) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);

    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto camera = game.newStaticCamera();
    auto cameraGff = Gff::Builder()
                         .field(Gff::Field::newInt("CameraID", 1))
                         .field(Gff::Field::newFloat("FieldOfView", 55.0f))
                         .field(Gff::Field::newFloat("Height", 0.0f))
                         .field(Gff::Field::newVector("Position", glm::vec3(0.0f)))
                         .field(Gff::Field::newOrientation("Orientation", glm::quat(1.0f, 0.0f, 0.0f, 0.0f)))
                         .field(Gff::Field::newFloat("Pitch", 0.0f))
                         .build();
    camera->deserialize(*cameraGff);

    auto leader = game.newCreature();
    leader->setPosition({0.0f, 0.0f, -2.0f});
    auto behind = game.newPlaceable();
    behind->setPosition({0.0f, 0.0f, 10.0f});
    auto inFront = game.newPlaceable();
    inFront->setPosition({0.0f, 0.0f, -10.0f});
    TestGameModule::configurePointerSelection(game, *area, *camera, {behind, inFront});

    EXPECT_EQ(
        inFront,
        game.nearestObjectToPointer(
            *leader,
            engine.options().graphics.width / 2,
            engine.options().graphics.height / 2));
}

// Playtest v0.2.17: on a co-op guest "selecting enemies is hard unless you
// have a perfect LOS", and so was looting. The objects a pointer can be near
// are listed by the simulation's target pass, which a guest never runs, so
// its pointer found nothing near it: only a click right on a model, with
// nothing in front, picked anything.
TEST(PointerSelection, should_find_the_object_near_a_co_op_guest_s_pointer_from_what_the_host_shows) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    game.initLocalServices(); // a session's script runner
    testSceneGraph(engine);

    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto camera = game.newStaticCamera();
    auto cameraGff = Gff::Builder()
                         .field(Gff::Field::newInt("CameraID", 1))
                         .field(Gff::Field::newFloat("FieldOfView", 55.0f))
                         .field(Gff::Field::newFloat("Height", 0.0f))
                         .field(Gff::Field::newVector("Position", glm::vec3(0.0f)))
                         .field(Gff::Field::newOrientation("Orientation", glm::quat(1.0f, 0.0f, 0.0f, 0.0f)))
                         .field(Gff::Field::newFloat("Pitch", 0.0f))
                         .build();
    camera->deserialize(*cameraGff);

    auto leader = game.newCreature();
    leader->setPosition({0.0f, 0.0f, -2.0f});
    auto container = game.newPlaceable();
    container->setPosition({0.0f, 0.0f, -10.0f});
    container->setUsable(true);
    area->add(container);
    auto scenery = game.newPlaceable(); // not usable: nothing to pick
    scenery->setPosition({0.0f, 0.0f, -6.0f});
    area->add(scenery);
    // The target pass has listed nothing, as on a guest.
    TestGameModule::configurePointerSelection(game, *area, *camera, {});
    const int x = engine.options().graphics.width / 2;
    const int y = engine.options().graphics.height / 2;
    ASSERT_EQ(nullptr, game.nearestObjectToPointer(*leader, x, y));

    CoopConfig config;
    config.role = CoopRole::Client;
    auto session = std::make_shared<CoopSession>(game, config, nullptr);
    game.setCoopSession(session);
    EXPECT_EQ(container, game.nearestObjectToPointer(*leader, x, y));
    game.setCoopSession(nullptr);
}

// Playtest 2026-12-06: a co-op guest watched end_trask01's line from Carth,
// shot through camera 1 on the Endar Spire's bridge, with the rooms around
// its own character far away: neither the bridge nor Carth was drawn. The
// guest has the conversation screen up but runs no conversation action, so
// no conversation is under way there.
TEST(RoomView, should_look_from_the_conversation_camera_while_a_guest_watches_the_hosts_conversation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);

    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto camera = game.newStaticCamera();
    auto cameraGff = Gff::Builder()
                         .field(Gff::Field::newInt("CameraID", 1))
                         .field(Gff::Field::newFloat("FieldOfView", 55.0f))
                         .field(Gff::Field::newFloat("Height", 0.0f))
                         .field(Gff::Field::newVector("Position", glm::vec3(34.9f, 160.1f, 0.0f)))
                         .field(Gff::Field::newOrientation("Orientation", glm::quat(1.0f, 0.0f, 0.0f, 0.0f)))
                         .field(Gff::Field::newFloat("Pitch", 0.0f))
                         .build();
    camera->deserialize(*cameraGff);

    auto leader = game.newCreature();
    leader->setPosition({45.0f, 16.0f, -1.3f});
    game.party().addMember(kNpcPlayer, leader);
    game.party().setPlayer(leader);
    TestGameModule::configurePointerSelection(game, *area, *camera, {});
    ASSERT_EQ(CameraType::Static, game.cameraType());
    ASSERT_FALSE(game.isDialogUnderWay());

    // In play, the rooms around the leader are shown.
    TestGameModule::setCurrentScreen(game, static_cast<int>(Game::Screen::InGame));
    EXPECT_FALSE(game.conversationCameraFrames());
    auto position = area->roomViewPosition();
    ASSERT_TRUE(position);
    EXPECT_NEAR(45.0f, position->x, 1e-4f);
    EXPECT_NEAR(16.0f, position->y, 1e-4f);

    // The host's conversation on the guest's screen: those around the shot.
    TestGameModule::setCurrentScreen(game, static_cast<int>(Game::Screen::Conversation));
    EXPECT_TRUE(game.conversationCameraFrames());
    position = area->roomViewPosition();
    ASSERT_TRUE(position);
    EXPECT_NEAR(34.9f, position->x, 1e-4f);
    EXPECT_NEAR(160.1f, position->y, 1e-4f);

    // A conversation under way here frames it the same, screen up or not yet.
    TestGameModule::setCurrentScreen(game, static_cast<int>(Game::Screen::InGame));
    game.setDialogUnderWay(true);
    EXPECT_TRUE(game.conversationCameraFrames());
    position = area->roomViewPosition();
    ASSERT_TRUE(position);
    EXPECT_NEAR(160.1f, position->y, 1e-4f);
    game.setDialogUnderWay(false);
}

TEST(TransitionPresentationPortals, should_expose_authored_transitions_without_touching_state) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    // Triggers load their trap data where present; the leader regenerates.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("regeneration"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                    .columns({"label", "healthregen", "forceregen"})
                                                                    .row({"InCombat", "0.0", "0.0"})
                                                                    .row({"OutOfCombat", "0.0", "1.0"})
                                                                    .build())));
    engine.initCombatTables();
    auto area = game.newArea();
    auto leader = makeMovingCreature(game, engine);
    game.party().addMember(kNpcPlayer, leader);
    game.party().setPlayer(leader);

    auto trigger = game.newTrigger();
    trigger->deserialize(*makeTransitionTriggerGff(
        "authored_module",
        "authored_waypoint",
        "",
        "Authored Destination"),
        SerializedIdentityContext::templateResource());
    trigger->setPosition(glm::vec3(4.0f, 0.0f, 0.0f));
    area->add(trigger);
    area->add(leader);

    auto portals = area->transitionPresentationPortals();

    ASSERT_EQ(portals.size(), 1u);
    EXPECT_EQ(portals[0].objectId, trigger->id());
    EXPECT_EQ(portals[0].destination, "Authored Destination");
    ASSERT_EQ(portals[0].points.size(), 4u);
    EXPECT_NEAR(portals[0].points[0].x, 3.0f, 1e-4f);
    EXPECT_NEAR(portals[0].points[0].y, -1.0f, 1e-4f);

    // The presentation query is read-only.
    EXPECT_FALSE(trigger->isTenant(leader));
    EXPECT_EQ(scheduledTransition(engine, game), std::make_pair(std::string(), std::string()));

    area->destroyObject(*trigger);
    area->update(0.0f);
    EXPECT_TRUE(area->transitionPresentationPortals().empty());
}

TEST(TransitionPresentationPortals, should_follow_linked_door_state_without_teleporting) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto area = game.newArea();
    auto door = makeTransitionDoor(game, engine);
    auto leader = makeMovingCreature(game, engine);
    game.party().addMember(kNpcPlayer, leader);
    game.party().setPlayer(leader);
    area->add(door);
    area->add(leader);

    EXPECT_TRUE(area->transitionPresentationPortals().empty()) << "closed door must not present";

    door->open();
    auto portals = area->transitionPresentationPortals();

    ASSERT_EQ(portals.size(), 1u);
    EXPECT_EQ(portals[0].destination, "Destination Area");
    EXPECT_EQ(scheduledTransition(engine, game), std::make_pair(std::string(), std::string()))
        << "opening the door alone must not schedule travel";

    door->close();
    EXPECT_TRUE(area->transitionPresentationPortals().empty());
}

TEST(TransitionPresentationPortals, should_ignore_non_transitions_and_expose_empty_destinations) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);
    // Triggers load their trap data where present.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
    auto area = game.newArea();

    auto nonTransition = game.newTrigger();
    nonTransition->deserialize(
        *makeTransitionTriggerGff("", "", "", "Not a transition"),
        SerializedIdentityContext::templateResource());
    auto emptyDestination = game.newTrigger();
    emptyDestination->deserialize(
        *makeTransitionTriggerGff("empty_module", "empty_waypoint", "", ""),
        SerializedIdentityContext::templateResource());
    auto missingDestination = game.newTrigger();
    missingDestination->deserialize(
        *makeTransitionTriggerGff("missing_module", "missing_waypoint"),
        SerializedIdentityContext::templateResource());
    area->add(nonTransition);
    area->add(emptyDestination);
    area->add(missingDestination);

    auto portals = area->transitionPresentationPortals();

    ASSERT_EQ(portals.size(), 2u);
    EXPECT_TRUE(portals[0].destination.empty());
    EXPECT_TRUE(portals[1].destination.empty());
    EXPECT_EQ(scheduledTransition(engine, game), std::make_pair(std::string(), std::string()));
}

TEST(LinkedDoorTransition, should_derive_outline_from_closed_dwk) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto area = game.newArea();
    auto door = makeTransitionDoor(
        game,
        engine,
        1,
        "destination_module",
        "destination_waypoint",
        glm::vec3(10.0f, 20.0f, 0.0f),
        -glm::half_pi<float>());

    area->add(door);

    EXPECT_TRUE(area->getObjectsByType(ObjectType::Trigger).empty());
    EXPECT_EQ(scheduledTransition(engine, game), std::make_pair(std::string(), std::string()));
    EXPECT_TRUE(door->isSelectable());
    ASSERT_EQ(door->outline().size(), 4);
    EXPECT_EQ(door->outline()[0], glm::vec3(-2.0f, -0.5f, 0.0f));
    EXPECT_EQ(door->outline()[2], glm::vec3(2.0f, 0.5f, 0.0f));
    EXPECT_TRUE(door->isInOutline(door->position()));

    door->open();

    // An open area exit stays clickable (SWEEP_FINDINGS F4; door.cpp keeps it).
    EXPECT_TRUE(door->isSelectable());
    EXPECT_TRUE(door->isInOutline(door->position()));
    EXPECT_EQ(scheduledTransition(engine, game), std::make_pair(std::string(), std::string()));
}

// Only the player or controlled party leader can activate a LinkedToModule
// transition. A follower crossing a reciprocal trigger on arrival must not
// immediately send the party back.
struct ModuleTransitionActivatorFixture : TestWithParam<GameID> {
    ModuleTransitionActivatorFixture() :
        game(GetParam(), "", engine.options(), engine.services(), console) {
    }

    void SetUp() override {
        testSceneGraph(engine);
        // Triggers load their trap data where present.
        EXPECT_CALL(engine.resourceModule().twoDas(), get("traps"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
        area = game.newArea();
        trigger = game.newTrigger();
        trigger->deserialize(
            *makeTransitionTriggerGff("ebo_m12aa", "K_EBN_RAMP_ENTRANCE"),
            SerializedIdentityContext::templateResource());
        trigger->setPosition(glm::vec3(0.0f, 0.0f, 0.0f));
        area->add(trigger);
        // Setting off a transition halts the player, so the module has one.
        area->initCameras(glm::vec3(0.0f), 0.0f);
        TestGameModule::setActiveModuleArea(game, area);
        TestGameModule::loadModulePlayer(*game.module());
    }

    /** A creature standing just short of the trigger's southern edge. */
    std::shared_ptr<Creature> creatureBelowTrigger() {
        auto creature = makeMovingCreature(game, engine);
        creature->setPosition(glm::vec3(0.0f, -1.5f, 0.0f));
        area->add(creature);
        return creature;
    }

    /** Walk north, crossing into the trigger polygon. */
    bool stepIn(const std::shared_ptr<Creature> &creature) {
        return area->moveCreature(creature, glm::vec2(0.0f, 1.0f), false, 0.75f);
    }

    TestEngine &engine {testEngine()};
    StubConsole console;
    Game game;
    std::shared_ptr<Area> area;
    std::shared_ptr<Trigger> trigger;
};

TEST_P(ModuleTransitionActivatorFixture, player_character_may_transition) {
    auto player = creatureBelowTrigger();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setActualPlayer(player);

    ASSERT_TRUE(stepIn(player));

    EXPECT_TRUE(area->transitionPending());
}

// Controlling a companion makes it the leader. It must keep the ability to
// transition, and nothing here may narrow that to the canonical PC.
TEST_P(ModuleTransitionActivatorFixture, controlled_companion_may_transition) {
    auto player = makeMovingCreature(game, engine);
    player->setPosition(glm::vec3(5.0f, -5.0f, 0.0f));
    area->add(player);
    auto companion = creatureBelowTrigger();
    game.party().addMember(kNpcPlayer, player);
    game.party().setActualPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().setControlledMember(0, companion);

    ASSERT_EQ(game.party().getLeader(), companion);
    ASSERT_TRUE(stepIn(companion));

    EXPECT_TRUE(area->transitionPending());
}

// The canonical PC keeps its own right to transition even while a companion
// is the one being controlled.
TEST_P(ModuleTransitionActivatorFixture, player_character_may_transition_while_a_companion_leads) {
    auto player = creatureBelowTrigger();
    auto companion = makeMovingCreature(game, engine);
    companion->setPosition(glm::vec3(5.0f, -5.0f, 0.0f));
    area->add(companion);
    game.party().addMember(kNpcPlayer, player);
    game.party().setActualPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().setControlledMember(0, companion);

    ASSERT_NE(game.party().getLeader(), player);
    ASSERT_TRUE(stepIn(player));

    EXPECT_TRUE(area->transitionPending());
}

TEST_P(ModuleTransitionActivatorFixture, following_companion_may_not_transition) {
    auto player = makeMovingCreature(game, engine);
    player->setPosition(glm::vec3(5.0f, -5.0f, 0.0f));
    area->add(player);
    auto follower = creatureBelowTrigger();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setActualPlayer(player);
    game.party().addAvailableMember(0, follower);
    game.party().addMember(0, follower);

    ASSERT_TRUE(stepIn(follower));

    EXPECT_FALSE(area->transitionPending())
        << "a following companion must not move the whole party between modules";
}

TEST_P(ModuleTransitionActivatorFixture, non_party_creature_may_not_transition) {
    auto player = makeMovingCreature(game, engine);
    player->setPosition(glm::vec3(5.0f, -5.0f, 0.0f));
    area->add(player);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setActualPlayer(player);
    auto ambient = creatureBelowTrigger();

    ASSERT_TRUE(stepIn(ambient));

    EXPECT_FALSE(area->transitionPending());
}

// The reproduction shape: arriving on Dantooine, a follower crosses the
// reciprocal Hawk transition while the player stands clear.
TEST_P(ModuleTransitionActivatorFixture, follower_does_not_bounce_the_party_back_on_arrival) {
    auto player = makeMovingCreature(game, engine);
    player->setPosition(glm::vec3(-4.0f, -4.0f, 0.0f));
    area->add(player);
    auto follower = makeMovingCreature(game, engine);
    follower->setPosition(glm::vec3(0.5f, -1.5f, 0.0f));
    area->add(follower);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setActualPlayer(player);
    game.party().addAvailableMember(0, follower);
    game.party().addMember(0, follower);

    ASSERT_TRUE(stepIn(follower));
    EXPECT_FALSE(area->transitionPending());

    // Deliberately walking the player in later still works normally: the
    // restriction is on who may activate, not on the trigger itself.
    player->setPosition(glm::vec3(-0.5f, -1.5f, 0.0f));
    ASSERT_TRUE(stepIn(player));
    EXPECT_TRUE(area->transitionPending());
}

INSTANTIATE_TEST_SUITE_P(
    BothGames,
    ModuleTransitionActivatorFixture,
    ::testing::Values(GameID::KotOR, GameID::TSL),
    [](const ::testing::TestParamInfo<GameID> &info) {
        return info.param == GameID::TSL ? "TSL" : "KotOR";
    });

TEST(TransitionEntryResolution, matches_odyssey_entry_tags_case_insensitively) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto module = game.module();
    ASSERT_TRUE(module);

    const glm::vec3 defaultPosition(101.0f, 102.0f, 103.0f);
    const float defaultFacing = 1.25f;
    addEntryWaypoint(game, area, "from_106per2", {-20.45f, 62.86f, 11.89f}, 0.25f);
    addEntryWaypoint(game, area, "from_103per2", {-33.20f, 73.82f, 0.85f}, 0.5f);
    addEntryWaypoint(game, area, "same_case", {4.0f, 5.0f, 6.0f}, 0.75f);
    addEntryWaypoint(game, area, "My_Entry", {7.0f, 8.0f, 9.0f}, 1.0f);
    addEntryWaypoint(game, area, "FROM15", {10.0f, 11.0f, 12.0f}, 1.125f);

    auto into103 = TestGameModule::resolveModuleEntry(
        *module, "From_106PER2", defaultPosition, defaultFacing);
    EXPECT_EQ(into103.first, glm::vec3(-20.45f, 62.86f, 11.89f));
    EXPECT_FLOAT_EQ(into103.second, 0.25f);

    auto into106 = TestGameModule::resolveModuleEntry(
        *module, "FROM_103PER2", defaultPosition, defaultFacing);
    EXPECT_EQ(into106.first, glm::vec3(-33.20f, 73.82f, 0.85f));
    EXPECT_FLOAT_EQ(into106.second, 0.5f);

    auto sameCase = TestGameModule::resolveModuleEntry(
        *module, "same_case", defaultPosition, defaultFacing);
    EXPECT_EQ(sameCase.first, glm::vec3(4.0f, 5.0f, 6.0f));

    auto modCase = TestGameModule::resolveModuleEntry(
        *module, "my_entry", defaultPosition, defaultFacing);
    EXPECT_EQ(modCase.first, glm::vec3(7.0f, 8.0f, 9.0f));

    auto k1Case = TestGameModule::resolveModuleEntry(
        *module, "from15", defaultPosition, defaultFacing);
    EXPECT_EQ(k1Case.first, glm::vec3(10.0f, 11.0f, 12.0f));

    auto absent = TestGameModule::resolveModuleEntry(
        *module, "genuinely_absent", defaultPosition, defaultFacing);
    EXPECT_EQ(absent.first, defaultPosition);
    EXPECT_FLOAT_EQ(absent.second, defaultFacing);

    addEntryWaypoint(game, area, "EntryFoo", {1.0f, 2.0f, 3.0f});
    addEntryWaypoint(game, area, "entryfoo", {4.0f, 5.0f, 6.0f});

    auto resolved = TestGameModule::resolveModuleEntry(
        *module, "ENTRYFOO", defaultPosition, defaultFacing);
    EXPECT_EQ(resolved.first, glm::vec3(1.0f, 2.0f, 3.0f));
}

TEST(LinkedDoorTransition, should_reject_unlinked_unsupported_or_incomplete_metadata) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto area = game.newArea();
    auto unlinkedDoor = makeTransitionDoor(game, engine, 0);
    auto unsupportedDoor = makeTransitionDoor(game, engine, 3);
    auto missingModuleDoor = makeTransitionDoor(game, engine, 1, "", "destination_waypoint");
    auto missingTargetDoor = makeTransitionDoor(game, engine, 2, "destination_module", "");

    area->add(unlinkedDoor);
    area->add(unsupportedDoor);
    area->add(missingModuleDoor);
    area->add(missingTargetDoor);
    unlinkedDoor->open();

    EXPECT_TRUE(area->getObjectsByType(ObjectType::Trigger).empty());
}

TEST(LinkedDoorTransition, should_preserve_reusable_authored_type1_trigger_lifecycle) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    game.initLocalServices();
    testSceneGraph(engine);
    // Triggers load their trap data where present.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
    auto onEnter = makeStartNewModuleScript("script_module", "script_waypoint");
    EXPECT_CALL(engine.resourceModule().scripts(), get("override_transition"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(onEnter));
    auto gff = makeTransitionTriggerGff(
        "authored_module",
        "authored_waypoint",
        "override_transition");
    auto trigger = game.newTrigger();
    trigger->deserialize(*gff, SerializedIdentityContext::templateResource());
    auto area = game.newArea();
    // Setting off a transition halts the player, so the module has one.
    area->initCameras(glm::vec3(0.0f), 0.0f);
    // The subject here is the trigger's own enter/exit/re-enter lifecycle, so
    // the mover is the party leader, who may activate a module transition.
    auto leader = makeMovingCreature(game, engine);
    leader->setPosition(glm::vec3(0.0f, -2.0f, 0.0f));
    game.party().addMember(kNpcPlayer, leader);
    game.party().setPlayer(leader);
    game.party().setActualPlayer(leader);
    area->add(trigger);
    area->add(leader);
    TestGameModule::setActiveModuleArea(game, area);
    TestGameModule::loadModulePlayer(*game.module());

    ASSERT_TRUE(area->moveCreature(leader, glm::vec2(0.0f, 1.0f), false, 1.25f));
    EXPECT_TRUE(trigger->isTenant(leader));
    TestGameModule::advanceWorldTime(game, 0.5f);
    game.module()->dispatchDueSavedEvents();
    EXPECT_EQ(
        scheduledTransition(engine, game),
        std::make_pair(std::string("authored_module"), std::string("authored_waypoint")));

    ASSERT_TRUE(area->moveCreature(leader, glm::vec2(0.0f, 1.0f), false, 2.0f));
    trigger->update(0.0f);
    EXPECT_FALSE(trigger->isTenant(leader));

    ASSERT_TRUE(area->moveCreature(leader, glm::vec2(0.0f, -1.0f), false, 0.5f));
    EXPECT_TRUE(trigger->isTenant(leader));
}

namespace {

// A door model has the three resting poses and an opening and a closing for
// each side. The resting poses are zero length in the shipped models;
// makeAnimation gives each a length of one second, which is what lets the
// transitions be stepped.
struct DoorAnimations {
    bool opening {true};
    bool closing {true};
};

std::shared_ptr<graphics::Model> makeDoorModel(DoorAnimations present) {
    std::vector<std::shared_ptr<graphics::Animation>> animations {
        makeAnimation("closed"),
        makeAnimation("opened1"),
        makeAnimation("opened2")};
    if (present.opening) {
        animations.push_back(makeAnimation("opening1"));
        animations.push_back(makeAnimation("opening2"));
    }
    if (present.closing) {
        animations.push_back(makeAnimation("closing1"));
        animations.push_back(makeAnimation("closing2"));
    }
    return makeModel("testdoor", std::move(animations));
}

// A door with a live model and all three walkmeshes, authored into the given
// resting state.
std::shared_ptr<Door> makeLifecycleDoor(
    Game &game,
    TestEngine &engine,
    int openState,
    DoorAnimations present = DoorAnimations()) {

    testSceneGraph(engine);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get("testdoor"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeDoorModel(present)));
    for (auto suffix : {"testdoor0", "testdoor1", "testdoor2"}) {
        EXPECT_CALL(engine.resourceModule().walkmeshes(), get(suffix, ResType::Dwk))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeDoorWalkmesh()));
    }

    // The swings are animations.2da rows 334-337.
    auto &animations = static_cast<MockAnimations &>(engine.services().game.animations);
    ON_CALL(animations, getNameById(334)).WillByDefault(Return("opening1"));
    ON_CALL(animations, getNameById(335)).WillByDefault(Return("opening2"));
    ON_CALL(animations, getNameById(336)).WillByDefault(Return("closing1"));
    ON_CALL(animations, getNameById(337)).WillByDefault(Return("closing2"));

    auto gff = Gff::Builder()
                   .field(Gff::Field::newByte("GenericType", 1))
                   .field(Gff::Field::newByte("Static", 0))
                   .field(Gff::Field::newByte("OpenState", static_cast<uint8_t>(openState)))
                   .build();
    auto door = game.newDoor();
    door->deserialize(*gff, SerializedIdentityContext::templateResource());
    return door;
}

std::string doorPose(const Door &door) {
    auto model = std::static_pointer_cast<scene::ModelSceneNode>(door.sceneNode());
    return model ? model->activeAnimationName() : std::string();
}

// One frame, in the order Game::update runs them: objects first, then the scene
// graph advances model animations. A door therefore notices that a transition
// animation finished on the frame after it actually did.
void stepDoor(Door &door, float dt) {
    door.update(dt);
    auto model = std::static_pointer_cast<scene::ModelSceneNode>(door.sceneNode());
    if (model) {
        model->update(dt);
    }
}

// The doorway is obstructed exactly when the closed walkmesh is live.
bool doorwayBlocks(const Door &door) {
    return door.walkmeshClosed() && door.walkmeshClosed()->isEnabled();
}

} // namespace

// A. A door authored closed keeps loading closed and blocking.
TEST(DoorLifecycle, should_load_an_authored_closed_door_closed_and_blocking) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);

    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_FALSE(door->isOpen());
    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_TRUE(doorwayBlocks(*door));
    EXPECT_FALSE(door->walkmeshOpen1()->isEnabled());
    EXPECT_FALSE(door->walkmeshOpen2()->isEnabled());
    EXPECT_EQ("closed", doorPose(*door));
}

// B. A door authored open loads open, non-blocking, and already in its opened
// pose - not sitting shut, and not replaying an opening it finished offscreen.
TEST(DoorLifecycle, should_load_an_authored_open1_door_open_and_passable) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = makeLifecycleDoor(game, engine, /*openState=*/1);

    EXPECT_EQ(DoorState::Opened1, door->state());
    EXPECT_TRUE(door->isOpen());
    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_TRUE(door->walkmeshOpen1()->isEnabled());
    EXPECT_FALSE(door->walkmeshOpen2()->isEnabled());
    EXPECT_EQ("opened1", doorPose(*door));
}

// The second open side is a distinct pose and a distinct walkmesh, so it must
// not be folded into the first. K2 101PER PERDoor105 is authored this way.
TEST(DoorLifecycle, should_load_an_authored_open2_door_on_its_second_side) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = makeLifecycleDoor(game, engine, /*openState=*/2);

    EXPECT_EQ(DoorState::Opened2, door->state());
    EXPECT_TRUE(door->isOpen());
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_FALSE(door->walkmeshOpen1()->isEnabled());
    EXPECT_TRUE(door->walkmeshOpen2()->isEnabled());
    EXPECT_EQ("opened2", doorPose(*door));
}

TEST(DoorLifecycle, should_treat_an_unsupported_authored_open_state_as_closed) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = makeLifecycleDoor(game, engine, /*openState=*/7);

    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_TRUE(doorwayBlocks(*door));
}

// B. Keep the closed walkmesh active until the opening animation completes.
TEST(DoorLifecycle, should_keep_blocking_the_doorway_until_the_open_completes) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);
    ASSERT_TRUE(doorwayBlocks(*door));

    door->open();

    // The opening has begun. The door is on its way, but it has not arrived,
    // so it is still standing where it was and still obstructs the doorway.
    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_FALSE(door->isOpen());
    EXPECT_TRUE(door->isOpening());
    EXPECT_EQ("opening2", doorPose(*door));
    EXPECT_TRUE(doorwayBlocks(*door));
    EXPECT_FALSE(door->walkmeshOpen1()->isEnabled());
    EXPECT_FALSE(door->walkmeshOpen2()->isEnabled());

    // Part way through the opening animation: still blocking. The animation is
    // one second long, so these steps stay well inside it.
    stepDoor(*door, 0.4f);
    EXPECT_TRUE(door->isOpening());
    EXPECT_FALSE(door->isOpen());
    EXPECT_TRUE(doorwayBlocks(*door));

    stepDoor(*door, 0.4f);
    EXPECT_TRUE(door->isOpening());
    EXPECT_TRUE(doorwayBlocks(*door));

    // The step that carries the animation to its end. The door is still
    // blocking on this frame, because it polls before the model advances.
    stepDoor(*door, 0.4f);
    EXPECT_TRUE(doorwayBlocks(*door));

    // Now the door observes the finished animation and the doorway opens up.
    stepDoor(*door, 0.4f);
    EXPECT_FALSE(door->isOpening());
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_FALSE(door->walkmeshOpen1()->isEnabled());
    EXPECT_TRUE(door->walkmeshOpen2()->isEnabled());
    EXPECT_TRUE(door->isOpen());
    EXPECT_EQ(DoorState::Opened2, door->state());
    EXPECT_EQ("opened2", doorPose(*door));
}

// C. The mirror image. A door that is swinging shut has not sealed the doorway
// yet, which is what lets K2 103PER close TO102PER behind a walking player.
TEST(DoorLifecycle, should_not_block_the_doorway_until_the_close_completes) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/1);

    door->close();

    // The close has begun, but somebody in the doorway is not sealed in: the
    // door is still standing open until the animation says otherwise.
    EXPECT_EQ(DoorState::Opened1, door->state());
    EXPECT_TRUE(door->isOpen());
    EXPECT_TRUE(door->isClosing());
    EXPECT_EQ("closing1", doorPose(*door));
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_TRUE(door->walkmeshOpen1()->isEnabled());

    // Part way through the closing animation: still passable.
    stepDoor(*door, 0.4f);
    EXPECT_TRUE(door->isClosing());
    EXPECT_FALSE(doorwayBlocks(*door));

    stepDoor(*door, 0.4f);
    EXPECT_TRUE(door->isClosing());
    EXPECT_FALSE(doorwayBlocks(*door));

    // The step that carries the animation to its end.
    stepDoor(*door, 0.4f);
    EXPECT_FALSE(doorwayBlocks(*door));

    // Now the door observes the finished animation and the doorway goes solid.
    stepDoor(*door, 0.4f);
    EXPECT_FALSE(door->isClosing());
    EXPECT_TRUE(doorwayBlocks(*door));
    EXPECT_FALSE(door->walkmeshOpen1()->isEnabled());
    EXPECT_FALSE(door->isOpen());
    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_EQ("closed", doorPose(*door));
}

// D. Closing part way through an opening. The close waits for the opening to
// play out and then swings shut with closing2; the superseded opening never
// hands the doorway over.
TEST(DoorLifecycle, should_discard_a_pending_open_when_the_door_closes_again) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);

    door->open();
    stepDoor(*door, 0.4f);
    ASSERT_TRUE(door->isOpening());

    door->close();
    EXPECT_FALSE(door->isOpening());
    EXPECT_TRUE(door->isClosing());
    EXPECT_EQ("opening2", doorPose(*door));
    EXPECT_TRUE(doorwayBlocks(*door));

    // Through the end of the opening and the whole close. The doorway is
    // never handed over at any point.
    for (int i = 0; i < 6; ++i) {
        stepDoor(*door, 0.4f);
        EXPECT_TRUE(doorwayBlocks(*door)) << "step " << i;
        EXPECT_FALSE(door->isOpen()) << "step " << i;
        if (i == 2) {
            EXPECT_EQ("closing2", doorPose(*door));
        }
    }

    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_EQ("closed", doorPose(*door));
}

// E. Reopening part way through a close. The opening waits for the close to
// play out, and the door then stands open to the new side; the superseded
// close never seals the doorway.
TEST(DoorLifecycle, should_discard_a_pending_close_when_the_door_reopens) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/1);

    door->close();
    stepDoor(*door, 0.4f);
    ASSERT_TRUE(door->isClosing());

    door->open();
    EXPECT_FALSE(door->isClosing());
    EXPECT_TRUE(door->isOpening());
    EXPECT_EQ("closing1", doorPose(*door));
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_TRUE(door->isOpen());

    // Through the end of the close and the whole opening. The doorway is
    // never sealed at any point.
    for (int i = 0; i < 6; ++i) {
        stepDoor(*door, 0.4f);
        EXPECT_FALSE(doorwayBlocks(*door)) << "step " << i;
        EXPECT_TRUE(door->isOpen()) << "step " << i;
        if (i == 2) {
            EXPECT_EQ("opening2", doorPose(*door));
            EXPECT_EQ(DoorState::Opened2, door->state());
        }
    }

    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_EQ(DoorState::Opened2, door->state());
    EXPECT_TRUE(door->walkmeshOpen2()->isEnabled());
    EXPECT_EQ("opened2", doorPose(*door));
}

// F. A door with nothing to animate has to arrive anyway, in both directions.
TEST(DoorLifecycle, should_open_immediately_when_there_is_no_opening_animation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0, DoorAnimations {false, true});
    ASSERT_TRUE(doorwayBlocks(*door));

    door->open();

    EXPECT_FALSE(door->isOpening());
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_TRUE(door->isOpen());
    EXPECT_EQ(DoorState::Opened2, door->state());
    EXPECT_EQ("opened2", doorPose(*door));
}

TEST(DoorLifecycle, should_block_immediately_when_there_is_no_closing_animation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/1, DoorAnimations {true, false});
    ASSERT_FALSE(doorwayBlocks(*door));

    door->close();

    EXPECT_FALSE(door->isClosing());
    EXPECT_TRUE(doorwayBlocks(*door));
    EXPECT_FALSE(door->isOpen());
    EXPECT_EQ("closed", doorPose(*door));
}

// G. Repeated commands are stable, and in particular never invert collision for
// a frame on their way to the state the door is already in.
TEST(DoorLifecycle, should_keep_a_closed_door_blocking_when_closed_again) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/1);
    door->close();
    stepDoor(*door, 1.5f);
    stepDoor(*door, 0.1f);
    ASSERT_TRUE(doorwayBlocks(*door));

    door->close();
    EXPECT_TRUE(doorwayBlocks(*door));
    stepDoor(*door, 0.1f);

    EXPECT_TRUE(doorwayBlocks(*door));
    EXPECT_FALSE(door->isOpen());
    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_EQ("closed", doorPose(*door));
}

TEST(DoorLifecycle, should_keep_an_open_door_passable_when_opened_again) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/2);
    ASSERT_FALSE(doorwayBlocks(*door));

    // With no opener the door opens to its second side, where it already is.
    door->open();
    EXPECT_FALSE(doorwayBlocks(*door));
    stepDoor(*door, 0.1f);

    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_TRUE(door->isOpen());
    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_EQ(DoorState::Opened2, door->state());
    EXPECT_TRUE(door->walkmeshOpen2()->isEnabled());
    EXPECT_EQ("opened2", doorPose(*door));
}

// Opening an already opening door must not rewind the leaf, which would push
// the moment the doorway frees up further and further out under a click spam.
TEST(DoorLifecycle, should_not_restart_an_opening_that_is_already_running) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);

    door->open();
    stepDoor(*door, 0.4f);
    door->open();
    ASSERT_TRUE(door->isOpening());

    // Three more steps carry the original animation past its one second and let
    // the door observe it. A restart would need a fourth.
    stepDoor(*door, 0.4f);
    stepDoor(*door, 0.4f);
    stepDoor(*door, 0.4f);

    EXPECT_FALSE(door->isOpening());
    EXPECT_TRUE(door->isOpen());
    EXPECT_FALSE(doorwayBlocks(*door));
}

// A door that is opening is on its way out of reach, so it must not be offered
// for interaction again while it swings.
TEST(DoorLifecycle, should_not_offer_an_opening_door_for_interaction) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);
    ASSERT_TRUE(door->isSelectable());

    door->open();
    EXPECT_FALSE(door->isSelectable());

    stepDoor(*door, 0.4f);
    EXPECT_FALSE(door->isSelectable());

    stepDoor(*door, 0.4f);
    stepDoor(*door, 0.4f);
    stepDoor(*door, 0.4f);
    ASSERT_TRUE(door->isOpen());
    EXPECT_FALSE(door->isSelectable());
}

TEST(Party, should_award_xp_to_pool_and_sync_current_members) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();

    auto player = game.newCreature();
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);

    game.party().awardXP(100, XPSource::Plot);

    EXPECT_EQ(game.party().xp(), 100);
    EXPECT_EQ(player->xp(), 100);
    EXPECT_EQ(companion->xp(), 100);
    EXPECT_EQ(
        game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP).amount,
        100);
}
TEST(Party, should_set_xp_pool_and_sync_current_members) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto player = game.newCreature();
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);

    game.party().setXP(250);

    EXPECT_EQ(game.party().xp(), 250);
    EXPECT_EQ(player->xp(), 250);
    EXPECT_EQ(companion->xp(), 250);
}
TEST(Party, should_reset_xp_pool_to_fresh_game_baseline) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto previousPlayer = game.newCreature();
    game.party().addMember(kNpcPlayer, previousPlayer);
    game.party().setPlayer(previousPlayer);
    game.party().setXP(5000);

    game.party().reset();

    EXPECT_EQ(game.party().xp(), 0);
    EXPECT_TRUE(game.party().isEmpty());

    auto newPlayer = game.newCreature();
    game.party().addMember(kNpcPlayer, newPlayer);
    game.party().setPlayer(newPlayer);

    EXPECT_EQ(newPlayer->xp(), 0);
}
TEST(Party, should_restore_saved_pool_after_reset_and_sync_late_member) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    game.party().setXP(5000);
    game.party().reset();

    // deserializeParty adds the player before applying PT_XP_POOL through setXP.
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setXP(750);

    auto lateCompanion = game.newCreature();
    game.party().addAvailableMember(0, lateCompanion);
    game.party().addMember(0, lateCompanion);

    EXPECT_EQ(game.party().xp(), 750);
    EXPECT_EQ(player->xp(), 750);
    EXPECT_EQ(lateCompanion->xp(), 750);
}
TEST(Party, should_sync_member_added_after_xp_gain) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    game.party().awardXP(100, XPSource::Combat);

    auto latecomer = game.newCreature();
    game.party().addAvailableMember(0, latecomer);
    game.party().addMember(0, latecomer);

    EXPECT_EQ(latecomer->xp(), 100);
    EXPECT_EQ(game.party().xp(), 100);
    EXPECT_TRUE(game.statusSummary().pending().empty());
}
TEST(Party, should_keep_non_party_creature_xp_local) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    auto thug = game.newCreature();
    thug->giveXP(50);
    game.party().awardXP(100, XPSource::Combat);

    EXPECT_EQ(thug->xp(), 50);
    EXPECT_EQ(player->xp(), 100);
    EXPECT_EQ(game.party().xp(), 100);
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(XPStatusSummary, should_accumulate_each_positive_party_award_once) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    auto player = game.newCreature();
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);

    game.party().awardXP(100, XPSource::Plot);
    game.party().awardXP(250, XPSource::Plot);

    EXPECT_EQ(game.party().xp(), 350);
    EXPECT_EQ(player->xp(), 350);
    EXPECT_EQ(companion->xp(), 350);
    const auto &plotXP = game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP);
    EXPECT_TRUE(plotXP.active);
    EXPECT_EQ(plotXP.amount, 350);
    EXPECT_EQ(game.statusSummary().pending().activeCategories().size(), 1u);
}

TEST(XPStatusSummary, should_preserve_zero_award_synchronization_without_notifying) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setXP(100);

    game.party().awardXP(0, XPSource::Plot);

    EXPECT_EQ(game.party().xp(), 100);
    EXPECT_EQ(player->xp(), 100);
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(XPStatusSummary, should_ignore_negative_awards_without_notification) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);
    game.party().setXP(100);

    game.party().awardXP(-25, XPSource::Plot);

    // Awards of 0 or less are ignored.
    EXPECT_EQ(game.party().xp(), 100);
    EXPECT_EQ(player->xp(), 100);
    EXPECT_EQ(companion->xp(), 100);
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(XPStatusSummary, should_not_notify_when_party_pool_is_set_directly) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    game.party().setXP(350);

    EXPECT_EQ(game.party().xp(), 350);
    EXPECT_EQ(player->xp(), 350);
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(XPStatusSummary, combat_source_updates_pool_without_plot_notification) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    game.party().awardXP(200, XPSource::Combat);

    EXPECT_EQ(200, game.party().xp());
    EXPECT_EQ(200, player->xp());
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(XPStatusSummary, console_source_intentionally_uses_plot_presentation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    game.party().awardXP(100, XPSource::Console);

    EXPECT_EQ(100, game.party().xp());
    const auto &plotXP = game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP);
    EXPECT_TRUE(plotXP.active);
    EXPECT_EQ(100, plotXP.amount);
}

TEST(ScriptedPlotXP, give_plot_xp_is_registered_for_k1_and_k2) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    Routines k1Routines(GameID::KotOR, &game, &engine.services());
    Routines k2Routines(GameID::TSL, &game, &engine.services());

    k1Routines.init();
    k2Routines.init();

    EXPECT_EQ(714, k1Routines.getIndexByName("GivePlotXP"));
    EXPECT_EQ(714, k2Routines.getIndexByName("GivePlotXP"));
    EXPECT_EQ("GivePlotXP", k1Routines.get(714).name());
    EXPECT_EQ("GivePlotXP", k2Routines.get(714).name());
}

TEST(ScriptedPlotXP, give_plot_xp_resolves_label_case_insensitively_and_awards_percentage) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("plot"))
        .WillOnce(Return(makePlotTable()));
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    game.journal().init();
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    Routines routines(GameID::KotOR, &game, &engine.services());
    routines.init();
    script::ExecutionContext execution;

    routines.get(714).invoke(
        {script::Variable::ofString("EXPLICIT_PLOT"), script::Variable::ofInt(20)},
        execution);

    EXPECT_EQ(100, game.party().xp());
    EXPECT_EQ(100, player->xp());
    const auto &plotXP = game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP);
    EXPECT_TRUE(plotXP.active);
    EXPECT_EQ(100, plotXP.amount);
}

TEST(ScriptedPlotXP, give_xp_to_active_party_creature_is_a_plot_award) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    Routines routines(GameID::KotOR, &game, &engine.services());
    routines.init();
    script::ExecutionContext execution;

    routines.get(393).invoke(
        {script::Variable::ofObject(player->id()), script::Variable::ofInt(75)},
        execution);

    EXPECT_EQ(75, game.party().xp());
    EXPECT_EQ(
        75,
        game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP).amount);
}

TEST(ScriptedPlotXP, missing_plot_and_zero_percentage_do_not_notify) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("plot"))
        .WillOnce(Return(makePlotTable()));
    game.journal().init();
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    game.awardPlotXP("missing_plot", 100);
    game.awardPlotXP("explicit_plot", 0);
    game.awardPlotXPByIndex(-1, 0.5f);

    EXPECT_EQ(0, game.party().xp());
    EXPECT_EQ(0, player->xp());
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(ScriptedPlotXP, journal_dialogue_and_explicit_contributions_accumulate_in_one_pending_row) {
    TestEngine &engine = testEngine();
    StubConsole console;
    EXPECT_CALL(engine.resourceModule().gffs(), get("global", ResType::Jrl))
        .WillOnce(Return(makeJournalWithPlotXP()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("plot"))
        .WillOnce(Return(makePlotTable()));
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    game.journal().init();
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    TestConversation conversation(game, engine.services());
    Dialog::EntryReply node;
    node.quest = "journal_plot";
    node.questEntry = 70;
    node.plotIndex = 1;
    node.plotXPPercentage = 0.15f;

    conversation.applyStatusSummaryEntriesForTest(node);
    game.awardPlotXP("explicit_plot", 20);

    EXPECT_EQ(450, game.party().xp());
    EXPECT_EQ(450, player->xp());
    const auto active = game.statusSummary().pending().activeCategories();
    EXPECT_EQ(
        active,
        (std::vector<StatusSummaryCategory> {
            StatusSummaryCategory::Journal,
            StatusSummaryCategory::PlotXP}));
    EXPECT_EQ(
        450,
        game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP).amount);
}

TEST(ScriptedPlotXP, rejected_duplicate_journal_entry_does_not_award_again) {
    TestEngine &engine = testEngine();
    StubConsole console;
    EXPECT_CALL(engine.resourceModule().gffs(), get("global", ResType::Jrl))
        .WillOnce(Return(makeJournalWithPlotXP()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("plot"))
        .WillOnce(Return(makePlotTable()));
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    game.journal().init();
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    EXPECT_TRUE(game.journal().addEntry("journal_plot", 70));
    EXPECT_FALSE(game.journal().addEntry("journal_plot", 70));

    EXPECT_EQ(200, game.party().xp());
    EXPECT_EQ(
        200,
        game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP).amount);
}

TEST(AddMultiClass, k1_class_starts_at_level_zero_and_the_party_shares_the_experience_to_the_next_level) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    VitalityTestClass soldier(10);
    VitalityTestClass guardian(10, ClassType::JediGuardian);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::JediGuardian))
        .WillOnce(Return(guardian.clazz));
    auto player = game.newCreature();
    // Neutral creatures: no Pure Good or Evil powers are applied.
    player->setGoodEvil(50);
    player->attributes().addClassLevels(soldier.clazz.get(), 3);
    // Level 3 with enough experience for level 4: the next level counted is 5.
    player->setXP(7000);
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);
    Routines routines(GameID::KotOR, &game, &engine.services());
    routines.init();
    script::ExecutionContext execution;

    routines.get(389).invoke(
        {script::Variable::ofInt(static_cast<int>(ClassType::JediGuardian)),
         script::Variable::ofObject(player->id())},
        execution);

    const auto &classes = player->attributes().classLevels();
    ASSERT_EQ(2u, classes.size());
    EXPECT_EQ(ClassType::Soldier, classes[0].first->type());
    EXPECT_EQ(3, classes[0].second);
    EXPECT_EQ(ClassType::JediGuardian, classes[1].first->type());
    EXPECT_EQ(0, classes[1].second);
    EXPECT_EQ(3000, game.party().xp());
    EXPECT_EQ(10000, player->xp());
    EXPECT_EQ(3000, companion->xp());
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(AddMultiClass, tsl_companion_takes_the_experience_alone_and_the_player_counts_from_its_levels) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    VitalityTestClass scoundrel(6, ClassType::Scoundrel);
    VitalityTestClass sentinel(8, ClassType::JediSentinel);
    VitalityTestClass guardian(10, ClassType::JediGuardian);
    VitalityTestClass weaponMaster(10, ClassType::JediWeaponMaster);
    VitalityTestClass master(8, ClassType::JediMaster);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::JediSentinel))
        .WillOnce(Return(sentinel.clazz));
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::JediWeaponMaster))
        .WillOnce(Return(weaponMaster.clazz));
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::JediMaster))
        .WillOnce(Return(master.clazz));
    auto player = game.newCreature();
    // Neutral creatures: no Pure Good or Evil powers are applied.
    player->setGoodEvil(50);
    player->setPlayerCreated(true);
    player->attributes().addClassLevels(guardian.clazz.get(), 3);
    // Past the experience level 4 needs: nothing is awarded.
    player->setXP(7000);
    auto companion = game.newCreature();
    companion->setGoodEvil(50);
    companion->attributes().addClassLevels(scoundrel.clazz.get(), 2);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(1, companion);
    game.party().addMember(1, companion);
    companion->setXP(1500);
    companion->setJoiningXP(200);
    Routines routines(GameID::TSL, &game, &engine.services());
    routines.init();
    script::ExecutionContext execution;

    routines.get(389).invoke(
        {script::Variable::ofInt(static_cast<int>(ClassType::JediSentinel)),
         script::Variable::ofObject(companion->id())},
        execution);
    routines.get(389).invoke(
        {script::Variable::ofInt(static_cast<int>(ClassType::JediWeaponMaster)),
         script::Variable::ofObject(player->id())},
        execution);
    // A third class is added after the other two.
    routines.get(389).invoke(
        {script::Variable::ofInt(static_cast<int>(ClassType::JediMaster)),
         script::Variable::ofObject(player->id())},
        execution);

    ASSERT_EQ(2u, companion->attributes().classLevels().size());
    EXPECT_EQ(ClassType::JediSentinel, companion->attributes().classLevels()[1].first->type());
    EXPECT_EQ(0, companion->attributes().classLevels()[1].second);
    EXPECT_EQ(3000, companion->xp());
    EXPECT_EQ(1700, companion->joiningXP());
    const auto &playerClasses = player->attributes().classLevels();
    ASSERT_EQ(3u, playerClasses.size());
    EXPECT_EQ(ClassType::JediGuardian, playerClasses[0].first->type());
    EXPECT_EQ(3, playerClasses[0].second);
    EXPECT_EQ(ClassType::JediWeaponMaster, playerClasses[1].first->type());
    EXPECT_EQ(0, playerClasses[1].second);
    EXPECT_EQ(ClassType::JediMaster, playerClasses[2].first->type());
    EXPECT_EQ(0, playerClasses[2].second);
    EXPECT_EQ(7000, player->xp());
    EXPECT_EQ(0, game.party().xp());
}

TEST(AddMultiClass, classes_without_levels_add_no_bonus_but_k1_defense) {
    VitalityTestClass soldier(10);
    VitalityTestClass scout(8, ClassType::Scout);
    VitalityTestClass guardian(10, ClassType::JediGuardian);
    CreatureAttributes attributes;

    attributes.addClassLevels(soldier.clazz.get(), 0);
    attributes.addClassLevels(scout.clazz.get(), 0);
    attributes.addClassLevels(guardian.clazz.get(), 0);

    EXPECT_EQ(3u, attributes.classLevels().size());
    EXPECT_EQ(0, attributes.getAggregateLevel());
    EXPECT_EQ(0, attributes.getAggregateAttackBonus());
    // KotOR adds each class's level 0 defense bonus; TSL adds none.
    EXPECT_EQ(6, attributes.getAggregateDefenseBonus(false));
    EXPECT_EQ(0, attributes.getAggregateDefenseBonus(true));
    const SavingThrows saves = attributes.getAggregateSavingThrows();
    EXPECT_EQ(0, saves.fortitude);
    EXPECT_EQ(0, saves.reflex);
    EXPECT_EQ(0, saves.will);
}

TEST(AddMultiClass, a_third_class_casts_a_power_for_a_script) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    VitalityTestClass scout(8, ClassType::Scout);
    VitalityTestClass guardian(10, ClassType::JediGuardian);
    auto creature = game.newCreature();
    creature->attributes().addClassLevels(soldier.clazz.get(), 1);
    creature->attributes().addClassLevels(scout.clazz.get(), 1);
    creature->attributes().addClassLevels(guardian.clazz.get(), 1);
    Spell spell;
    spell.type = static_cast<SpellType>(9);
    spell.classLevelRequirements[ClassType::JediGuardian] = 1;

    const auto selection = scriptCastingSource(*creature, spell);

    ASSERT_TRUE(selection.has_value());
    EXPECT_EQ(2, selection->classIndex);
}

TEST(XPStatusSummary, should_format_plot_xp_text_and_leave_token_zero_set) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    StatusSummaryAccumulator accumulator;
    TestStatusSummary summary(game, engine.services(), accumulator);
    StatusSummaryEntry entry;
    entry.active = true;
    entry.amount = 350;
    game.setCustomToken(0, "existing");
    EXPECT_CALL(engine.resourceModule().strings(), getText(42438))
        .Times(AnyNumber())
        .WillRepeatedly(Return("Experience: <CUSTOM0>"));

    EXPECT_EQ(
        summary.formatDescription(
            StatusSummaryCategory::PlotXP,
            entry,
            "Experience: <CUSTOM0>"),
        "Experience: 350");
    EXPECT_EQ(game.substituteCustomTokens("<CUSTOM0>"), "350");
}

TEST(XPStatusSummary, cached_gui_preserves_text_across_retirement_and_load_publication) {
    TestEngine engine;
    engine.init();
    EXPECT_CALL(engine.resourceModule().strings(), getText(42438))
        .Times(AnyNumber())
        .WillRepeatedly(Return("Experience: <CUSTOM0>"));
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    NiceMock<gui::MockGUI> gui;
    auto description = std::make_shared<gui::Label>(
        gui,
        engine.services().scene.graphs,
        engine.services().graphics,
        engine.services().resource);
    description->setTextMessage("Experience: <CUSTOM0>");

    game.submitStatusSummary(StatusSummaryCategory::PlotXP, 350);
    TestStatusSummary newGameSummary(game, engine.services(), game.statusSummary());
    newGameSummary.captureDescription(StatusSummaryCategory::PlotXP, description);
    EXPECT_EQ(
        "Experience: 350",
        newGameSummary.formatCapturedDescription(
            StatusSummaryCategory::PlotXP,
            game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP)));

    newGameSummary.reset();
    EXPECT_EQ("Experience: <CUSTOM0>", description->text().text);

    game.statusSummary().reset();
    game.submitStatusSummary(StatusSummaryCategory::PlotXP, 350);
    TestStatusSummary loadedGameSummary(game, engine.services(), game.statusSummary());
    loadedGameSummary.captureDescription(StatusSummaryCategory::PlotXP, description);
    EXPECT_EQ(
        "Experience: 350",
        loadedGameSummary.formatCapturedDescription(
            StatusSummaryCategory::PlotXP,
            game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP)));
}

TEST(XPStatusSummary, should_leave_authored_journal_text_unchanged) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    StatusSummaryAccumulator accumulator;
    TestStatusSummary summary(game, engine.services(), accumulator);

    EXPECT_EQ(
        summary.formatDescription(
            StatusSummaryCategory::Journal,
            StatusSummaryEntry(),
            "Authored Journal Text"),
        "Authored Journal Text");
}

TEST(Party, should_route_item_acquired_by_companion_to_shared_player_inventory) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());

    auto player = game.newCreature();
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);

    auto receiver = game.party().sharedInventoryReceiver(companion);
    ASSERT_EQ(receiver.get(), player.get());
    receiver->addItem(makeItem(game, "g_i_datapad001", 1, 1));

    ASSERT_EQ(player->items().size(), 1);
    EXPECT_EQ(player->items().front()->tag(), "g_i_datapad001");
    EXPECT_TRUE(companion->items().empty());
}

TEST(Party, should_keep_item_acquired_by_player_in_shared_inventory) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    EXPECT_EQ(game.party().sharedInventoryReceiver(player).get(), player.get());
}

TEST(Party, should_keep_item_acquired_by_non_party_creature_local) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    auto thug = game.newCreature();
    auto receiver = game.party().sharedInventoryReceiver(thug);
    ASSERT_EQ(receiver.get(), thug.get());
    receiver->addItem(makeItem(game, "g_i_datapad001", 1, 1));

    ASSERT_EQ(thug->items().size(), 1);
    EXPECT_TRUE(player->items().empty());
}

TEST(Party, should_not_share_inventory_of_non_party_placeable) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    auto footlocker = game.newPlaceable();
    EXPECT_EQ(game.party().sharedInventoryReceiver(footlocker).get(), footlocker.get());
}

TEST(Object, should_restore_saved_appearance_after_unequipping_loaded_disguise) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get(_))
        .Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto creatureGff = Gff::Builder()
                           .field(Gff::Field::newWord("Appearance_Type", 2))
                           .field(Gff::Field::newByte("IsPC", 0))
                           .field(Gff::Field::newShort("HitPoints", 10))
                           .field(Gff::Field::newShort("CurrentHitPoints", 10))
                           .field(Gff::Field::newByte("PM_IsDisguised", 1))
                           .field(Gff::Field::newWord("PM_Appearance", 1))
                           .field(Gff::Field::newList("Equip_ItemList", {makeDisguiseItemGff(2)}))
                           .build();
    auto creature = game.newCreature();
    creature->deserialize(
        *creatureGff, SerializedIdentityContext::templateResource());

    ASSERT_EQ(creature->appearance(), 2);
    auto disguise = creature->getEquippedItem(InventorySlots::body);
    ASSERT_TRUE(disguise);

    ASSERT_TRUE(creature->takeEquippedItem(disguise));

    EXPECT_EQ(creature->appearance(), 1);
}

TEST(Reputes, should_use_authored_creature_faction_dispositions) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    NiceMock<MockTwoDAs> twoDas;
    ON_CALL(twoDas, get("repute")).WillByDefault(Return(makeReputeTable()));

    Reputes reputes(twoDas);
    reputes.init();
    // The creature overloads read the service's reputation table; let the
    // service answer from the authored one.
    auto &servicesReputes = static_cast<MockReputes &>(engine.services().game.reputes);
    ON_CALL(servicesReputes, getReputation(_, _))
        .WillByDefault([&reputes](Faction source, Faction target) {
            return reputes.getReputation(source, target);
        });
    ON_CALL(servicesReputes, state()).WillByDefault(Return(reputes.state()));

    auto friendly1 = game.newCreature();
    friendly1->setFaction(Faction::Friendly1);
    auto friendly2 = game.newCreature();
    friendly2->setFaction(Faction::Friendly2);
    auto hostile1 = game.newCreature();
    hostile1->setFaction(Faction::Hostile1);
    auto neutral = game.newCreature();
    neutral->setFaction(Faction::Neutral);

    EXPECT_TRUE(reputes.getIsEnemy(*friendly1, *friendly2));
    EXPECT_TRUE(reputes.getIsEnemy(*friendly2, *friendly1));
    EXPECT_TRUE(reputes.getIsEnemy(*friendly1, *hostile1));
    EXPECT_TRUE(reputes.getIsEnemy(*hostile1, *friendly1));
    EXPECT_FALSE(reputes.getIsEnemy(*friendly1, *neutral));
    EXPECT_FALSE(reputes.getIsEnemy(*neutral, *friendly1));
    EXPECT_TRUE(reputes.getIsNeutral(*friendly1, *neutral));
    EXPECT_TRUE(reputes.getIsNeutral(*neutral, *friendly1));
    // testEngine() is process-global and the default actions above capture
    // this test's table: put the service's default answers back.
    ON_CALL(servicesReputes, getReputation(_, _)).WillByDefault(Return(0));
    ON_CALL(servicesReputes, state()).WillByDefault(Return(IReputes::State()));
}

TEST(AreaReputationSearch, judges_hostility_by_how_the_candidate_regards_the_creature_searched_around) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);
    auto area = game.newArea();
    auto searching = game.newCreature();
    searching->setFaction(Faction::Hostile1);
    auto candidate = game.newCreature();
    candidate->setFaction(Faction::Friendly1);
    Area::SearchCriteriaList criterias {
        {CreatureType::Reputation, static_cast<int>(ReputationType::Enemy)}};

    // A search centred on a creature that is not in the area finds nothing.
    area->add(candidate);
    EXPECT_EQ(nullptr, area->getNearestCreature(searching, criterias));

    // The two factions regard each other differently: the candidate's is
    // hostile to the searcher's, the searcher's friendly to the candidate's.
    area->add(searching);
    auto &reputes = static_cast<MockReputes &>(engine.services().game.reputes);
    ON_CALL(reputes, getReputation(Faction::Friendly1, Faction::Hostile1)).WillByDefault(Return(0));
    ON_CALL(reputes, getReputation(Faction::Hostile1, Faction::Friendly1)).WillByDefault(Return(100));
    EXPECT_EQ(candidate, area->getNearestCreature(searching, criterias));

    // With the views swapped, the candidate is no enemy.
    ON_CALL(reputes, getReputation(Faction::Friendly1, Faction::Hostile1)).WillByDefault(Return(100));
    ON_CALL(reputes, getReputation(Faction::Hostile1, Faction::Friendly1)).WillByDefault(Return(0));
    EXPECT_EQ(nullptr, area->getNearestCreature(searching, criterias));

    // testEngine() is process-global: put the service's default answer back.
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(0));
}

namespace {

struct NearestAliveFixture {
    TestEngine &engine;
    StubConsole console;
    Game game;
    std::shared_ptr<Area> area;
    std::shared_ptr<Creature> searching, deadNear, liveFar;

    NearestAliveFixture() :
        engine(testEngine()),
        game(GameID::KotOR, "", engine.options(), engine.services(), console) {
        testSceneGraph(engine);
        area = game.newArea();
        searching = game.newCreature();
        searching->setPosition(glm::vec3(0.0f));
        deadNear = game.newCreature();
        deadNear->setPosition(glm::vec3(1.0f, 0.0f, 0.0f));
        deadNear->setCurrentHitPoints(0);
        // Upstream's creatures are dead by their dead flag, not by hit points.
        TestGameModule::setDead(*deadNear, true);
        liveFar = game.newCreature();
        liveFar->setPosition(glm::vec3(5.0f, 0.0f, 0.0f));
        liveFar->setMaxHitPoints(10);
        liveFar->setCurrentHitPoints(10);
        // Upstream finds nothing around a creature that is not in the area.
        area->add(searching);
        area->add(deadNear);
        area->add(liveFar);
        auto &reputes = static_cast<MockReputes &>(engine.services().game.reputes);
        ON_CALL(reputes, getIsNeutral(_, _)).WillByDefault(Return(true));
        // Upstream reads neutrality as a standing between 10 and 90.
        ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(50));
    }

    ~NearestAliveFixture() {
        // testEngine() is process-global: put the service's default answers back.
        auto &reputes = static_cast<MockReputes &>(engine.services().game.reputes);
        ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(0));
        ON_CALL(reputes, getIsNeutral(_, _)).WillByDefault(Return(false));
    }
};

} // namespace

TEST(AreaNearestCreature, skips_dead_creatures_for_neutral_reputation_search) {
    NearestAliveFixture f;
    ASSERT_TRUE(f.deadNear->isDead());
    Area::SearchCriteriaList criterias {
        {CreatureType::Reputation, static_cast<int>(ReputationType::Neutral)}};
    EXPECT_EQ(f.liveFar, f.area->getNearestCreature(f.searching, criterias));
}

TEST(AreaNearestCreature, skips_dead_creatures_for_non_reputation_search) {
    NearestAliveFixture f;
    // T4: racial type "all" matches every creature (upstream's matchesRace).
    Area::SearchCriteriaList criterias {{CreatureType::RacialType, static_cast<int>(RacialType::All)}};
    EXPECT_EQ(f.liveFar, f.area->getNearestCreature(f.searching, criterias));
}

// T4: upstream never finds the dead, and an alive criterion tests nothing:
// first in the list it leaves the running result false (Area::matchesCriterias).
TEST(AreaNearestCreature, an_alive_criterion_first_finds_nobody_and_never_the_dead) {
    NearestAliveFixture f;
    Area::SearchCriteriaList criterias {{CreatureType::IsAlive, 0}};
    EXPECT_EQ(nullptr, f.area->getNearestCreature(f.searching, criterias));
    Area::SearchCriteriaList afterAnother {{CreatureType::RacialType, static_cast<int>(RacialType::All)}, {CreatureType::IsAlive, 0}};
    EXPECT_EQ(f.liveFar, f.area->getNearestCreature(f.searching, afterAnother));
}

namespace {

// Script execution counts, keyed by resref. Static so the stub registered on the
// shared scripts mock stays valid past the test that installed it.
std::map<std::string, int> &scriptRunCounts() {
    static std::map<std::string, int> counts;
    return counts;
}

struct BlockedDoorFixtureBase {
    TestEngine &engine;
    StubConsole console;
    Game game;
    std::shared_ptr<Area> area;

    BlockedDoorFixtureBase() :
        engine(testEngine()),
        game(GameID::KotOR, "", engine.options(), engine.services(), console) {

        game.initLocalServices();
        area = game.newArea();
        TestGameModule::setActiveModuleArea(game, area);
    }

    std::shared_ptr<Creature> addCreature(std::string onBlocked) {
        auto creature = makeMovingCreature(game, engine, std::move(onBlocked));
        creature->setPosition(glm::vec3(0.0f));
        area->add(creature);
        return creature;
    }

    // Start counting executions of a script. The script itself resolves to
    // nothing, which is enough to observe dispatch.
    void countScriptRuns(const std::string &resRef) {
        scriptRunCounts()[resRef] = 0;
        EXPECT_CALL(engine.resourceModule().scripts(), get(resRef))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([](const std::string &key) {
                ++scriptRunCounts()[key];
                return std::shared_ptr<script::ScriptProgram>();
            }));
    }

    int scriptRuns(const std::string &resRef) const {
        return scriptRunCounts()[resRef];
    }
};

struct VisibilityFixture {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game {GameID::KotOR, "", engine.options(), engine.services(), console};
    std::shared_ptr<Area> area;
    std::shared_ptr<Creature> observer;
    std::shared_ptr<Creature> target;

    VisibilityFixture() {
        game.initLocalServices();
        testSceneGraph(engine);
        area = game.newArea();
        TestGameModule::setActiveModuleArea(game, area);
        observer = makeMovingCreature(game, engine);
        target = makeMovingCreature(game, engine);
        observer->setMaxHitPoints(10);
        observer->setCurrentHitPoints(10);
        target->setMaxHitPoints(10);
        target->setCurrentHitPoints(10);
        observer->setPosition(glm::vec3(0.0f));
        target->setPosition(glm::vec3(1.0f, 0.0f, 0.0f));
        TestGameModule::setPerceptionRanges(*observer, 10.0f, 10.0f);
        TestGameModule::setPerceptionRanges(*target, 10.0f, 10.0f);
        TestGameModule::setOnNotice(*observer, "c5_notice");
        area->add(observer);
        area->add(target);

        scriptRunCounts()["c5_notice"] = 0;
        EXPECT_CALL(engine.resourceModule().scripts(), get("c5_notice"))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([](const std::string &key) {
                ++scriptRunCounts()[key];
                return std::shared_ptr<script::ScriptProgram>();
            }));
    }

    int noticeRuns() const {
        return scriptRunCounts()["c5_notice"];
    }
};

// A door that swaps its collision the instant it is told to open: makePlainDoor
// gives it no model, so there is no opening animation to wait on.
struct BlockedDoorFixture : BlockedDoorFixtureBase {
    std::shared_ptr<Door> door;

    explicit BlockedDoorFixture(bool locked = false, std::string onOpen = "") {
        door = makePlainDoor(game, engine, locked, std::move(onOpen));
        area->add(door);
    }
};

// A door that actually swings. makeLifecycleDoor gives it a real opening1
// animation, so it spends several frames in the doorway on its way open, which
// is the case the blocked event has to sit through without repeating.
struct SwingingDoorFixture : BlockedDoorFixtureBase {
    std::shared_ptr<Door> door;

    SwingingDoorFixture() {
        door = makeLifecycleDoor(game, engine, /*openState=*/0);
        area->add(door);
    }

    // Keep the walk obstruction in step with what the door's own collision is
    // doing, so navigation meets exactly the doorway the door presents.
    void syncObstruction() {
        if (doorwayBlocks(*door)) {
            if (!_obstruction) {
                _obstruction.emplace(*door);
            }
        } else {
            _obstruction.reset();
        }
    }

private:
    std::optional<ScopedWalkObstruction> _obstruction;
};

const glm::vec3 kFarDestination {0.0f, 10.0f, 0.0f};

} // namespace

TEST(CombatVisibility, invisibility_refreshes_sight_and_notices_only_transitions) {
    VisibilityFixture fixture;
    TestGameModule::updatePerception(*fixture.area);
    ASSERT_TRUE(fixture.observer->perception().sees(fixture.target->id()));
    // A first perception notices hearing and sight separately.
    EXPECT_EQ(2, fixture.noticeRuns());

    auto first = std::make_shared<InvisibilityEffect>(InvisibilityType::Normal);
    fixture.target->applyEffect(first, DurationType::Permanent);
    EXPECT_FALSE(fixture.observer->perception().sees(fixture.target->id()));
    EXPECT_TRUE(fixture.observer->perception().hears(fixture.target->id()));
    EXPECT_EQ(3, fixture.noticeRuns());

    auto second = std::make_shared<InvisibilityEffect>(InvisibilityType::Normal);
    fixture.target->applyEffect(second, DurationType::Permanent);
    EXPECT_EQ(3, fixture.noticeRuns());
    fixture.target->removeEffectApplication(fixture.target->findEffectInstance(*first)->applicationOrder);
    EXPECT_EQ(3, fixture.noticeRuns());

    fixture.target->removeEffectApplication(fixture.target->findEffectInstance(*second)->applicationOrder);
    EXPECT_TRUE(fixture.observer->perception().sees(fixture.target->id()));
    EXPECT_EQ(4, fixture.noticeRuns());
}

TEST(CombatVisibility, true_seeing_gain_and_loss_refresh_effective_sight) {
    VisibilityFixture fixture;
    auto invisibility = std::make_shared<InvisibilityEffect>(
        InvisibilityType::Improved);
    fixture.target->applyEffect(invisibility, DurationType::Permanent);
    TestGameModule::updatePerception(*fixture.area);
    ASSERT_FALSE(fixture.observer->perception().sees(fixture.target->id()));
    int before = fixture.noticeRuns();

    auto trueSeeing = std::make_shared<TrueSeeingEffect>();
    fixture.observer->applyEffect(trueSeeing, DurationType::Permanent);
    EXPECT_TRUE(fixture.observer->perception().sees(fixture.target->id()));
    EXPECT_EQ(before + 1, fixture.noticeRuns());

    fixture.observer->removeEffectApplication(fixture.observer->findEffectInstance(*trueSeeing)->applicationOrder);
    EXPECT_FALSE(fixture.observer->perception().sees(fixture.target->id()));
    EXPECT_EQ(before + 2, fixture.noticeRuns());
}

// The invisibility edge drops a queued physical attack on the target.
TEST(CombatVisibility, becoming_invisible_drops_queued_physical_attacks) {
    VisibilityFixture fixture;
    TestGameModule::updatePerception(*fixture.area);
    auto action = fixture.game.newAction<AttackObjectAction>(fixture.target);
    fixture.observer->addAction(action);
    ASSERT_EQ(1u, fixture.observer->actions().size());

    fixture.target->applyEffect(
        std::make_shared<InvisibilityEffect>(InvisibilityType::Normal),
        DurationType::Permanent);

    EXPECT_TRUE(action->isCancelled());
    EXPECT_EQ(0u, fixture.observer->actions().size());
}

TEST(CombatVisibility, retired_subject_does_not_remain_perceived) {
    VisibilityFixture fixture;
    TestGameModule::updatePerception(*fixture.area);
    ASSERT_TRUE(fixture.observer->perception().sees(fixture.target->id()));
    auto strongStorage = fixture.target;

    fixture.game.destroyRuntimeObjectGraph(fixture.target);

    ASSERT_TRUE(strongStorage);
    EXPECT_FALSE(strongStorage->isRuntimeLive());
    EXPECT_FALSE(fixture.observer->perception().sees(strongStorage->id()));
}

// (sync-1108: swingingAttack went with the retired test below.)


// Endar Spire duel (end_cut04 entry 2 waits for the dark Jedi to be hurt): the
// Jedi's reply swing was still in its attack pause when the dark Jedi's round
// ran out and its next attack mastered the exchange. That ends the Jedi's round
// and gives it a fresh, held side in the master's round. The swing whose round
// was ended must end too; it used to take over the fresh side and wait there
// for a round end that each new exchange replaced, so the Jedi never swung again.
// sync-1108: retired CombatVisibility.swing_whose_round_a_master_ends_does_not_take_over_the_new_side:
// it builds a swing in our old schedule's damage-wait phase, which upstream's AttackSchedule (#383:
// WaitAttack, Attack, Finish) no longer has; the Endar Spire duel is covered by gate_s1/duel_stall.

// Stealth Mode (eval/spec/stealth.md): the game side of the rules in
// test/game/stealth.cpp.
namespace {

std::shared_ptr<TwoDA> makeStealthBaseItemsTable() {
    TwoDA::Builder builder;
    builder.columns({"label", "itemtype", "maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll",
                     "equipableslots", "itemclass", "numdice", "weapontype", "weaponwield",
                     "ammunitiontype", "bodyvar"});
    // Row 0: the stealth unit (K1 row 88, belt or creature armour); row 1: a plain belt (K1 row 47).
    builder.row({"Stealth_Unit", "44", "", "", "", "", "", "0x20400", "I_Belt", "", "", "", "", ""});
    builder.row({"Belt", "21", "", "", "", "", "", "0x00400", "I_Belt", "", "", "", "", ""});
    return std::shared_ptr<TwoDA>(builder.build());
}

struct StealthFixture : VisibilityFixture {
    MockReputes &reputes = static_cast<MockReputes &>(engine.services().game.reputes);
    std::shared_ptr<Item> unit;

    StealthFixture() {
        EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeStealthBaseItemsTable()));
        EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
        ON_CALL(reputes, getIsEnemy(A<const Creature &>(), A<const Creature &>())).WillByDefault(Return(true));
        EXPECT_CALL(reputes, getIsEnemy(A<const Creature &>(), A<const Creature &>())).Times(AnyNumber());
        game.party().addMember(kNpcPlayer, target);
        game.party().setPlayer(target);
        unit = makeItem(game, "g_i_belt010", 0, 1); // equipped straight from the template, as equip() wants
        target->attributes().setSkillRank(SkillType::Stealth, 4);
        // Upstream's skill rank and detection read the skills table: Stealth
        // (trained only) and Awareness, keyed on abilities left at 10.
        auto &skills = static_cast<MockSkills &>(engine.services().game.skills);
        auto skill = [](Ability keyAbility, bool untrained) {
            auto result = std::make_shared<Skill>();
            result->untrained = untrained;
            result->keyAbility = keyAbility;
            return result;
        };
        ON_CALL(skills, get(SkillType::Stealth)).WillByDefault(Return(skill(Ability::Dexterity, false)));
        ON_CALL(skills, get(SkillType::Awareness)).WillByDefault(Return(skill(Ability::Wisdom, true)));
        EXPECT_CALL(skills, get(_)).Times(AnyNumber());
        for (const auto &creature : {observer, target}) {
            creature->attributes().setAbilityScore(Ability::Dexterity, 10);
            creature->attributes().setAbilityScore(Ability::Wisdom, 10);
        }
    }

    void equipUnit() {
        ASSERT_TRUE(target->equip(InventorySlots::belt, unit));
    }
    bool enter() {
        return game.requestStealth(*target, true, Game::StealthAsk::NoPrompt);
    }
};

} // namespace

TEST(StealthMode, needs_an_equipped_stealth_unit_and_paid_points) {
    StealthFixture fixture;
    EXPECT_EQ(stealth::Refusal::Requirements, fixture.game.stealthRefusal(*fixture.target));
    EXPECT_FALSE(fixture.enter());
    EXPECT_FALSE(fixture.target->isStealthed());

    fixture.equipUnit();
    // With the unit on, only the points stand between the creature and the field.
    fixture.target->attributes().setSkillRank(SkillType::Stealth, 0);
    EXPECT_EQ(stealth::Refusal::Requirements, fixture.game.stealthRefusal(*fixture.target));

    fixture.target->attributes().setSkillRank(SkillType::Stealth, 1);
    EXPECT_EQ(stealth::Refusal::None, fixture.game.stealthRefusal(*fixture.target));
    EXPECT_TRUE(fixture.enter());
    EXPECT_TRUE(fixture.target->isStealthed());
    EXPECT_TRUE(fixture.game.requestStealth(*fixture.target, false, Game::StealthAsk::NoPrompt));
    EXPECT_FALSE(fixture.target->isStealthed());
}

TEST(StealthMode, a_plain_belt_is_not_a_stealth_unit) {
    StealthFixture fixture;
    auto belt = makeItem(fixture.game, "g_i_belt001", 1, 1);
    ASSERT_TRUE(fixture.target->equip(InventorySlots::belt, belt));
    EXPECT_EQ(stealth::Refusal::Requirements, fixture.game.stealthRefusal(*fixture.target));
}

TEST(StealthMode, combat_refuses_entry_and_cancels_the_mode) {
    StealthFixture fixture;
    fixture.equipUnit();
    fixture.target->setCombatState(true); // upstream's combat state (was activateCombat)
    EXPECT_EQ(stealth::Refusal::InCombat, fixture.game.stealthRefusal(*fixture.target));
    EXPECT_FALSE(fixture.enter());

    StealthFixture second;
    second.equipUnit();
    ASSERT_TRUE(second.enter());
    // The stealthed creature attacks: combat cancels the field.
    auto attack = second.game.newAction<AttackObjectAction>(second.observer);
    second.target->addAction(attack);
    second.game.combat().addAction(attack, *second.target);
    // Upstream: a directly engaged combatant cannot stay hidden; running its
    // round ends the field.
    for (int i = 0; i < 120 && second.target->isStealthed(); ++i) {
        TestGameModule::advanceWorldTime(second.game, 1.0f / 30.0f);
        second.game.combat().update(1.0f / 30.0f);
        second.target->update(1.0f / 30.0f);
        second.observer->update(1.0f / 30.0f);
    }
    EXPECT_FALSE(second.target->isStealthed());
}

// MERGE-NOTE(testaudit): still off. As combat_refuses_entry_and_cancels_the_mode: the attacked creature is not put
// into direct combat by Combat::addAction in this fixture, so upstream never ends its stealth here. Needs a fixture
// that runs a real round.
#if 0
TEST(StealthMode, being_attacked_by_an_enemy_cancels_the_mode) {
    StealthFixture fixture;
    fixture.equipUnit();
    ASSERT_TRUE(fixture.enter());
    auto attack = fixture.game.newAction<AttackObjectAction>(fixture.target);
    fixture.observer->addAction(attack);
    fixture.game.combat().addAction(attack, *fixture.observer);
    // Upstream: a directly engaged combatant cannot stay hidden; its next update ends the field.
    fixture.target->update(0.0f);
    EXPECT_FALSE(fixture.target->isStealthed());
}
#endif

TEST(StealthMode, running_is_disabled_while_stealthed) {
    StealthFixture fixture;
    fixture.equipUnit();
    ASSERT_TRUE(fixture.enter());
    // Upstream keeps the Run order and limits it (isRunLimited: the stealth
    // walk plays), where ours turned the order into a walk.
    EXPECT_TRUE(fixture.target->movesStealthily());
    EXPECT_TRUE(fixture.target->isRunLimited());
    fixture.game.requestStealth(*fixture.target, false, Game::StealthAsk::NoPrompt);
    EXPECT_FALSE(fixture.target->movesStealthily());
    EXPECT_FALSE(fixture.target->isRunLimited());
}

// As in retail (vrifftech's vanilla testing, modawan/reone#658), a witness
// keeps sight of a creature that enters stealth in plain view, however far its
// Stealth outranks the witness's Awareness.
TEST(StealthMode, a_watching_observer_keeps_sight_of_a_creature_entering_stealth) {
    StealthFixture fixture;
    fixture.equipUnit();
    TestGameModule::updatePerception(*fixture.area);
    ASSERT_TRUE(fixture.observer->perception().sees(fixture.target->id()));

    // Stealth far above any awareness roll.
    fixture.target->attributes().setSkillRank(SkillType::Stealth, 40);
    ASSERT_TRUE(fixture.enter());
    TestGameModule::updatePerception(*fixture.area);
    TestGameModule::updatePerception(*fixture.area);
    EXPECT_TRUE(fixture.observer->perception().sees(fixture.target->id()));
}

// MERGE-NOTE(testaudit): FINDING (stealth), still off, rewritten on upstream detection. The sharp hostile sees
// (passes); a friendly observer does NOT see a stealthed friend (ours: a friend always sees). Upstream applies the
// stealth contest to friends too; check against retail before deciding.
#if 0
TEST(StealthMode, a_sharp_observer_detects_at_once_and_a_friend_always_sees) {
    StealthFixture fixture;
    fixture.equipUnit();
    fixture.observer->attributes().setSkillRank(SkillType::Awareness, 60);
    ASSERT_TRUE(fixture.enter());
    TestGameModule::updatePerception(*fixture.area);
    EXPECT_TRUE(fixture.observer->perception().sees(fixture.target->id()));

    StealthFixture friendly;
    ON_CALL(friendly.reputes, getIsEnemy(A<const Creature &>(), A<const Creature &>())).WillByDefault(Return(false));
    friendly.equipUnit();
    friendly.target->attributes().setSkillRank(SkillType::Stealth, 40);
    ASSERT_TRUE(friendly.enter());
    TestGameModule::updatePerception(*friendly.area);
    EXPECT_TRUE(friendly.observer->perception().sees(friendly.target->id()));
}
#endif

// Retired (testaudit): StealthMode.the_checks_follow_the_seeded_gameplay_stream drove our per-observer stealth
// checks (Area::hasDetectedStealthed / forgetStealthChecks), which perception no longer calls: detection is
// upstream's Creature::detectsBySight / detectsBySound.

TEST(StealthMode, losing_the_unit_ends_the_mode) {
    StealthFixture fixture;
    fixture.equipUnit();
    ASSERT_TRUE(fixture.enter());
    ASSERT_TRUE(fixture.target->takeEquippedItem(fixture.unit));
    fixture.target->update(0.0f);
    EXPECT_FALSE(fixture.target->isStealthed());
}

TEST(StealthMode, the_leader_with_followers_needs_solo_mode) {
    StealthFixture fixture;
    fixture.equipUnit();
    auto follower = makeMovingCreature(fixture.game, fixture.engine);
    follower->setMaxHitPoints(10);
    follower->setCurrentHitPoints(10);
    fixture.area->add(follower);
    fixture.game.party().addAvailableMember(0, follower);
    ASSERT_TRUE(fixture.game.party().addMember(0, follower));
    ASSERT_FALSE(follower->isDead());
    ASSERT_EQ(fixture.target.get(), fixture.game.party().getLeader().get());
    EXPECT_EQ(stealth::Refusal::NeedSolo, fixture.game.stealthRefusal(*fixture.target));
    // The harness answers yes: solo mode comes on with the field.
    EXPECT_TRUE(fixture.game.requestStealth(*fixture.target, true, Game::StealthAsk::AssumeYes));
    EXPECT_TRUE(fixture.game.party().isSoloMode());
    EXPECT_TRUE(fixture.target->isStealthed());
}

TEST(StealthMode, each_hostile_noticing_the_party_lowers_the_stealth_xp_pool_once) {
    StealthFixture fixture;
    fixture.area->setStealthXPEnabled(true);
    fixture.area->setMaxStealthXP(500);
    fixture.area->setCurrentStealthXP(500);
    fixture.area->setStealthXPDecrement(125);
    TestGameModule::updatePerception(*fixture.area);
    EXPECT_EQ(375, fixture.area->currentStealthXP());
    TestGameModule::updatePerception(*fixture.area);
    EXPECT_EQ(375, fixture.area->currentStealthXP());
    auto second = makeMovingCreature(fixture.game, fixture.engine);
    second->setMaxHitPoints(10);
    second->setCurrentHitPoints(10);
    TestGameModule::setPerceptionRanges(*second, 10.0f, 10.0f);
    second->setPosition(glm::vec3(2.0f, 0.0f, 0.0f));
    fixture.area->add(second);
    TestGameModule::updatePerception(*fixture.area);
    EXPECT_EQ(250, fixture.area->currentStealthXP());
}

TEST(StealthMode, an_undetected_party_keeps_the_pool) {
    StealthFixture fixture;
    fixture.area->setStealthXPEnabled(true);
    fixture.area->setMaxStealthXP(300);
    fixture.area->setCurrentStealthXP(300);
    fixture.area->setStealthXPDecrement(300);
    fixture.equipUnit();
    fixture.target->attributes().setSkillRank(SkillType::Stealth, 40);
    ASSERT_TRUE(fixture.enter());
    for (int i = 0; i < 30; ++i) {
        fixture.area->updatePerception(1.0f);
    }
    EXPECT_EQ(300, fixture.area->currentStealthXP());
}

TEST(StealthMode, the_mode_loads_from_the_creature_record) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game {GameID::KotOR, "", engine.options(), engine.services(), console};
    game.initLocalServices();
    auto creature = makeMovingCreature(game, engine);
    EXPECT_FALSE(creature->isStealthed());
    auto gff = Gff::Builder().field(Gff::Field::newByte("StealthMode", 1)).build();
    creature->deserialize(*gff, SerializedIdentityContext::templateResource());
    EXPECT_TRUE(creature->isStealthed());
}

TEST(StealthMode, is_stealthed_reports_the_mode) {
    StealthFixture fixture;
    fixture.equipUnit();
    Routines routines(GameID::TSL, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    auto isStealthed = [&]() {
        return routines.get(810).invoke({script::Variable::ofObject(fixture.target->id())}, execution).intValue;
    };
    EXPECT_EQ(0, isStealthed());
    ASSERT_TRUE(fixture.enter());
    EXPECT_EQ(1, isStealthed());
}

TEST(StealthMode, use_skill_stealth_toggles_the_mode) {
    StealthFixture fixture;
    fixture.equipUnit();
    // Upstream's ActionUseSkill uses Stealth at once in the routine (useStealthSkill);
    // no UseSkillAction is queued, and UseSkillAction itself no longer knows Stealth.
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(fixture.target->id()));
    routines.get(routines.getIndexByName("ActionUseSkill"))
        .invoke({script::Variable::ofInt(static_cast<int>(SkillType::Stealth)),
                 script::Variable::ofObject(fixture.target->id()),
                 script::Variable::ofInt(0),
                 script::Variable::ofObject(script::kObjectInvalid)},
                execution);
    EXPECT_TRUE(fixture.target->isStealthed());
    EXPECT_TRUE(fixture.target->actions().empty());
}

TEST(StealthMode, conversations_end_it_unless_the_script_keeps_it) {
    StealthFixture fixture;
    fixture.equipUnit();
    ASSERT_TRUE(fixture.enter());
    fixture.game.endStealthForConversation();
    EXPECT_FALSE(fixture.target->isStealthed());
}

// A scripted move to a spot another creature stands on, checking its range as
// ActionMoveToObject does, ends against that creature. Setting out again would
// meet the same creature every frame and never let the rest of the queue run.
// Tatooine's Dune Sea gate: Tanis's wife's exit walk to tat_exit, with the
// player standing on it, held ActionResumeConversation behind it for good.
TEST(CreatureBlockedByCreature, a_checked_move_to_an_occupied_spot_ends_against_the_creature) {
    BlockedDoorFixtureBase fixture;
    testSceneGraph(fixture.engine);
    auto walker = fixture.addCreature("");
    auto blocker = fixture.addCreature("");
    blocker->setPosition(glm::vec3(4.0f, 0.0f, 0.0f));
    auto spot = fixture.game.newWaypoint();
    spot->setPosition(glm::vec3(4.5f, 0.0f, 0.0f));
    fixture.area->add(spot);

    auto move = fixture.game.newAction<MoveToObjectAction>(spot, false, 1.0f, false, -1.0f, false, 1.0f);
    for (int frame = 0; frame < 40 && !move->isCompleted(); ++frame) {
        // Each walk sets out on a straight path, as a planned one would here.
        if (!TestGameModule::hasAreaRuntimePath(*walker)) {
            TestGameModule::setAreaRuntimeStraightPath(*walker, fixture.area->pathfinder(), spot->position());
        }
        move->execute(move, *walker, 0.5f);
    }

    EXPECT_TRUE(move->isCompleted());
    EXPECT_TRUE(walker->walkEndedAtCreature());
    EXPECT_LT(walker->position().x, 4.0f);
}

// A forced move (ActionForceMoveToObject) that a creature ends short of its
// target does not end there: it carries on to its deadline and then jumps to
// the target, as it does when no path reaches it.
TEST(CreatureBlockedByCreature, a_forced_move_to_an_occupied_spot_runs_to_its_deadline_and_jumps) {
    BlockedDoorFixtureBase fixture;
    testSceneGraph(fixture.engine);
    auto walker = fixture.addCreature("");
    auto blocker = fixture.addCreature("");
    blocker->setPosition(glm::vec3(4.0f, 0.0f, 0.0f));
    auto spot = fixture.game.newWaypoint();
    spot->setPosition(glm::vec3(4.5f, 0.0f, 0.0f));
    fixture.area->add(spot);

    auto move = fixture.game.newAction<MoveToObjectAction>(spot, false, 1.0f, true, 30.0f, false, 1.0f);
    auto frame = [&]() {
        if (!TestGameModule::hasAreaRuntimePath(*walker)) {
            TestGameModule::setAreaRuntimeStraightPath(*walker, fixture.area->pathfinder(), spot->position());
        }
        move->execute(move, *walker, 0.5f);
        TestGameModule::advanceWorldTime(fixture.game, 0.5f);
    };
    // 20 seconds against the blocker, well inside the 30 second deadline.
    for (int i = 0; i < 40; ++i) {
        frame();
    }
    ASSERT_TRUE(walker->walkEndedAtCreature());
    EXPECT_FALSE(move->isCompleted());
    EXPECT_LT(walker->position().x, 4.0f);

    for (int i = 0; i < 30 && !move->isCompleted(); ++i) {
        frame();
    }
    EXPECT_TRUE(move->isCompleted());
    EXPECT_GT(walker->position().x, 4.0f);
}

// A checked move that is merely short of its target, with nothing in the way,
// still sets out again rather than ending.
TEST(CreatureBlockedByCreature, a_checked_move_short_of_its_target_without_a_blocker_carries_on) {
    BlockedDoorFixtureBase fixture;
    testSceneGraph(fixture.engine);
    auto walker = fixture.addCreature("");
    auto spot = fixture.game.newWaypoint();
    spot->setPosition(glm::vec3(4.5f, 0.0f, 0.0f));
    fixture.area->add(spot);

    auto move = fixture.game.newAction<MoveToObjectAction>(spot, false, 1.0f, false, -1.0f, false, 1.0f);
    TestGameModule::setAreaRuntimeStraightPath(*walker, fixture.area->pathfinder(), spot->position());
    move->execute(move, *walker, 0.5f);

    EXPECT_FALSE(move->isCompleted());
    EXPECT_FALSE(walker->walkEndedAtCreature());
}

TEST(CreatureBlockedByDoor, should_run_the_blocked_script_when_a_closed_door_stops_a_walk) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");

    ScopedWalkObstruction obstruction(*fixture.door);
    EXPECT_TRUE(walkerStep(*fixture.area, *npc, kFarDestination));

    // The walk ends where the creature stands.
    EXPECT_EQ(glm::vec3(0.0f), npc->position());
    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));
}

TEST(CreatureBlockedByDoor, should_run_the_blocked_script_on_every_step_a_closed_door_stops) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");

    fixture.countScriptRuns("k_def_blocked01");

    ScopedWalkObstruction obstruction(*fixture.door);
    for (int i = 0; i < 10; ++i) {
        walkerStep(*fixture.area, *npc, kFarDestination);
    }

    // Each step ends the walk, and the next walk meets the door again.
    EXPECT_EQ(10, fixture.scriptRuns("k_def_blocked01"));
}

TEST(CreatureBlockedByDoor, should_walk_on_once_the_door_no_longer_stops_it) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    EXPECT_EQ(2, fixture.scriptRuns("k_def_blocked01"));

    EXPECT_FALSE(walkerStep(*fixture.area, *npc, kFarDestination));
    EXPECT_GT(npc->position().y, 0.0f);
    EXPECT_EQ(2, fixture.scriptRuns("k_def_blocked01"));

    ScopedWalkObstruction obstruction(*fixture.door);
    walkerStep(*fixture.area, *npc, kFarDestination);
    EXPECT_EQ(3, fixture.scriptRuns("k_def_blocked01"));
}

// A door keeps filling the doorway for the whole of its opening animation. It
// still stops a walk then, but only a closed door runs the blocked script.
TEST(CreatureBlockedByDoor, should_not_run_the_blocked_script_while_the_door_is_opening) {
    SwingingDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");

    fixture.syncObstruction();
    ASSERT_TRUE(doorwayBlocks(*fixture.door));

    walkerStep(*fixture.area, *npc, kFarDestination);
    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));

    // What the authored AI does in response to that one report.
    fixture.door->open();
    ASSERT_TRUE(fixture.door->isOpening());
    ASSERT_TRUE(doorwayBlocks(*fixture.door));

    // Frames inside the one-second opening animation. The door is on its way
    // but has not arrived, so it is still standing in the doorway.
    for (int frame = 0; frame < 3; ++frame) {
        stepDoor(*fixture.door, 0.4f);
        fixture.syncObstruction();
        ASSERT_TRUE(doorwayBlocks(*fixture.door)) << "frame " << frame;
        EXPECT_TRUE(walkerStep(*fixture.area, *npc, kFarDestination)) << "frame " << frame;
        EXPECT_TRUE(fixture.door->isOpening()) << "frame " << frame;
    }
    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));

    // The transition arrives and the doorway opens up.
    stepDoor(*fixture.door, 0.4f);
    fixture.syncObstruction();
    ASSERT_FALSE(fixture.door->isOpening());
    ASSERT_FALSE(doorwayBlocks(*fixture.door));
    ASSERT_TRUE(fixture.door->isOpen());

    // The walk that was stopped all along now makes progress.
    float before = npc->position().y;
    walkerStep(*fixture.area, *npc, kFarDestination);
    EXPECT_GT(npc->position().y, before);
    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));
}

// A different door taking over the doorway is a new obstruction, and reports in
// its own right even though the creature never got an unobstructed step.
TEST(CreatureBlockedByDoor, should_report_another_door_that_takes_over_the_obstruction) {
    BlockedDoorFixture fixture;
    auto other = makePlainDoor(fixture.game, fixture.engine, false, "", glm::vec3(0.0f, 2.0f, 0.0f));
    fixture.area->add(other);
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));

    {
        ScopedWalkObstruction obstruction(*other);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    EXPECT_EQ(2, fixture.scriptRuns("k_def_blocked01"));
}

TEST(CreatureBlockedByDoor, should_run_the_script_authored_on_each_creature) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    auto leader = fixture.addCreature("");
    fixture.game.party().addMember(kNpcPlayer, leader);
    auto companion = fixture.addCreature("k_hen_blocked01");
    fixture.game.party().addAvailableMember(0, companion);
    fixture.game.party().addMember(0, companion);

    // Each creature runs what its own template names. The engine picks neither
    // the script nor the 1009/2009 event number those scripts pass on.
    fixture.countScriptRuns("k_def_blocked01");
    fixture.countScriptRuns("k_hen_blocked01");

    ScopedWalkObstruction obstruction(*fixture.door);
    walkerStep(*fixture.area, *npc, kFarDestination);
    walkerStep(*fixture.area, *companion, kFarDestination);

    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));
    EXPECT_EQ(1, fixture.scriptRuns("k_hen_blocked01"));
}

TEST(CreatureBlockedByDoor, should_not_dispatch_for_directly_controlled_player_locomotion) {
    BlockedDoorFixture fixture;
    auto leader = fixture.addCreature("k_hen_blocked01");
    fixture.game.party().addMember(kNpcPlayer, leader);
    fixture.game.party().setPlayer(leader);
    ASSERT_EQ(leader, fixture.game.party().getLeader());

    // The leader is the creature the player controls. A walk of its own still
    // stops at the closed door, but raises no blocked event.
    fixture.countScriptRuns("k_hen_blocked01");

    ScopedWalkObstruction obstruction(*fixture.door);
    EXPECT_TRUE(walkerStep(*fixture.area, *leader, kFarDestination));

    EXPECT_EQ(glm::vec3(0.0f), leader->position());
    EXPECT_EQ(0, fixture.scriptRuns("k_hen_blocked01"));
}

TEST(CreatureBlockedByDoor, should_ignore_obstructions_that_are_not_doors) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");

    // A wall that is not a door ends the walk all the same, with no report.
    Room room("testroom", glm::vec3(0.0f), nullptr, nullptr);
    ScopedWalkObstruction obstruction(room);
    EXPECT_TRUE(walkerStep(*fixture.area, *npc, kFarDestination));

    EXPECT_EQ(glm::vec3(0.0f), npc->position());
    EXPECT_EQ(0, fixture.scriptRuns("k_def_blocked01"));
}

// An area with no walkmesh has no path to anywhere. Walks toward objects give
// up on it, rather than planning again every frame and holding the creature's
// queue for good.
TEST(CreatureNavigationFailure, a_move_to_an_object_no_path_reaches_gives_up) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    auto target = fixture.addCreature("k_def_blocked01");
    target->setPosition(kFarDestination);

    auto action = fixture.game.newAction<MoveToObjectAction>(target, true, 1.0f);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_TRUE(npc->navigationFailed());
    EXPECT_TRUE(action->isCompleted());
}

TEST(CreatureNavigationFailure, an_open_door_order_no_path_reaches_gives_up) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.door->setPosition(kFarDestination);

    auto action = fixture.game.newAction<OpenDoorAction>(fixture.door);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_TRUE(npc->navigationFailed());
    EXPECT_TRUE(action->isCompleted());
}

// Give the area a walkmesh of two rooms, each a square of two faces: one
// around the origin, and one apart from it that no path reaches.
void loadTwoRoomWalkmesh(Area &area) {
    std::set<uint32_t> walkable {0};
    for (float x : {0.0f, 20.0f}) {
        graphics::Walkmesh walkmesh;
        walkmesh.vertices = {
            {x - 5.0f, -5.0f, 0.0f},
            {x - 5.0f, 5.0f, 0.0f},
            {x + 5.0f, 5.0f, 0.0f},
            {x + 5.0f, -5.0f, 0.0f}};
        walkmesh.faces = {{{0, 1, 2}}, {{0, 2, 3}}};
        walkmesh.materials = {0, 0};
        uniwalkLoadRoom(area.pathfinder().uni, walkmesh, walkable);
    }
    uniwalkFinalize(area.pathfinder().uni);
    area.pathfinder().paths.resize(64);
}

// Every path slot taken is no reason to give up a walk the walkmesh allows:
// it plans again once a slot is free.
TEST(CreatureNavigationFailure, a_move_to_an_object_waits_for_a_free_path_slot) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("k_def_blocked01");
    auto target = fixture.addCreature("k_def_blocked01");
    target->setPosition(glm::vec3(0.0f, 4.0f, 0.0f));
    for (auto &path : fixture.area->pathfinder().paths) {
        path.active = true;
    }

    auto action = fixture.game.newAction<MoveToObjectAction>(target, true, 1.0f);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_FALSE(npc->navigationFailed());
    EXPECT_FALSE(action->isCompleted());

    fixture.area->pathfinder().paths.back().active = false;
    action->execute(action, *npc, 0.1f);

    EXPECT_FALSE(npc->navigationFailed());
    EXPECT_FALSE(action->isCompleted());
    EXPECT_TRUE(TestGameModule::hasAreaRuntimePath(*npc));
    EXPECT_GT(npc->position().y, 0.0f);
}

TEST(CreatureNavigationFailure, a_move_to_an_object_in_another_room_no_path_reaches_gives_up) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("k_def_blocked01");
    auto target = fixture.addCreature("k_def_blocked01");
    target->setPosition(glm::vec3(20.0f, 0.0f, 0.0f));

    auto action = fixture.game.newAction<MoveToObjectAction>(target, true, 1.0f);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_TRUE(npc->navigationFailed());
    EXPECT_TRUE(action->isCompleted());
}

// end_m01aa (2026-12-06 co-op playtest, also solo): Trask runs in from the
// corridor to the player and meets end_door01, shut; its OnFailToOpen opens
// it for him and starts his first line. The door fills the doorway for its
// whole swing, and the walk's range check gave up after standing short for
// 0.3 s ("movetoobject: end_trask (7) gives up its walk to 2: short of its
// range check at (21.63, 20.54)"): he stood behind the door, out of the
// room, until he joined the party. A walk held by a door on its way open
// waits for the door, then goes on.
TEST(CreatureBlockedByDoor, a_scripted_walk_waits_for_a_door_swinging_open_and_goes_on) {
    SwingingDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto trask = fixture.addCreature("");
    auto player = fixture.addCreature("");
    player->setPosition(glm::vec3(0.0f, 4.0f, 0.0f));
    // As ActionMoveToObject queues it: the range is checked again where the
    // walk ends.
    auto walk = fixture.game.newAction<MoveToObjectAction>(player, true, 1.0f, false, -1.0f, false, 1.0f);
    trask->addAction(walk);
    constexpr float kFrame = 1.0f / 30.0f;

    fixture.syncObstruction();
    ASSERT_TRUE(doorwayBlocks(*fixture.door));
    walk->execute(walk, *trask, kFrame);
    ASSERT_EQ(fixture.door->id(), trask->walkEndedAtDoor());
    ASSERT_FALSE(walk->isCompleted());

    // The door's script opens it for him.
    fixture.door->open();
    ASSERT_TRUE(fixture.door->isOpening());
    int frame = 0;
    for (; frame < 30 * 3 && fixture.door->isOpening(); ++frame) {
        stepDoor(*fixture.door, kFrame);
        fixture.syncObstruction();
        walk->execute(walk, *trask, kFrame);
        ASSERT_FALSE(walk->isCompleted()) << "the walk gave up at frame " << frame << " of the door's swing";
    }
    ASSERT_TRUE(fixture.door->isOpen());
    ASSERT_FALSE(doorwayBlocks(*fixture.door));
    EXPECT_GT(frame, 10) << "the swing outlasts the 0.3 s a walk may stand short";

    for (frame = 0; frame < 30 * 5 && !walk->isCompleted(); ++frame) {
        stepDoor(*fixture.door, kFrame);
        walk->execute(walk, *trask, kFrame);
    }
    EXPECT_TRUE(walk->isCompleted());
    EXPECT_LT(glm::distance(glm::vec2(trask->position()), glm::vec2(player->position())), 2.0f)
        << "he walks through the doorway to the player";
}

// A door that stays shut still ends the walk's wait: the range check gives
// up where the walk stands short, as before.
TEST(CreatureBlockedByDoor, a_scripted_walk_at_a_door_that_stays_shut_still_gives_up) {
    SwingingDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("");
    auto player = fixture.addCreature("");
    player->setPosition(glm::vec3(0.0f, 4.0f, 0.0f));
    auto walk = fixture.game.newAction<MoveToObjectAction>(player, true, 1.0f, false, -1.0f, false, 1.0f);
    npc->addAction(walk);
    constexpr float kFrame = 1.0f / 30.0f;

    fixture.syncObstruction();
    int frame = 0;
    for (; frame < 30 * 3 && !walk->isCompleted(); ++frame) {
        walk->execute(walk, *npc, kFrame);
    }
    EXPECT_TRUE(walk->isCompleted());
    EXPECT_LT(frame, 30) << "it gives up within a second";
    EXPECT_FALSE(fixture.door->isOpening() || fixture.door->isOpen());
}

namespace {

// A door whose two action points stand a metre either side of it, south
// (first) and north (second), at position.
std::shared_ptr<Door> makeUsePointDoor(Game &game, TestEngine &engine, const glm::vec3 &position) {
    testSceneGraph(engine);
    auto walkmesh = makeDoorWalkmesh();
    walkmesh->relativeUsePositions = {glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)};
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get("testdoor"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeDoorModel(DoorAnimations())));
    // The newest expectation is matched first: the closed walkmesh last.
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get(_, ResType::Dwk))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get("testdoor0", ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(walkmesh));
    auto gff = Gff::Builder()
                   .field(Gff::Field::newByte("GenericType", 1))
                   .field(Gff::Field::newByte("Static", 0))
                   .field(Gff::Field::newFloat("X", position.x))
                   .field(Gff::Field::newFloat("Y", position.y))
                   .field(Gff::Field::newFloat("Z", position.z))
                   .build();
    auto door = game.newDoor();
    door->deserialize(*gff, SerializedIdentityContext::templateResource());
    return door;
}

// While this lives, the ground north of y = 0 is not walkable (material 1);
// the shared test scene graph gets its walkable ground back after.
class ScopedUnwalkableNorth {
public:
    explicit ScopedUnwalkableNorth(TestEngine &engine) :
        _graph(testSceneGraph(engine)) {
        ON_CALL(_graph, findRoomFace(_, _, _))
            .WillByDefault(Invoke([](const scene::WalkmeshSceneNode &, const glm::vec3 &position, scene::RoomFaceProbe) {
                return std::optional<scene::RoomFace>(
                    scene::RoomFace {position.y > 0.0f ? 1u : 0u, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)});
            }));
    }

    ~ScopedUnwalkableNorth() {
        ON_CALL(_graph, findRoomFace(_, _, _))
            .WillByDefault(Return(std::optional<scene::RoomFace>(scene::RoomFace {0, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)})));
    }

private:
    scene::MockSceneGraph &_graph;
};

} // namespace

// A closed door uses the authored approach position on the actor's side.
TEST(DoorUsePoint, a_closed_door_uses_the_nearest_walkable_point_on_each_side) {
    BlockedDoorFixtureBase fixture;
    auto door = makeUsePointDoor(fixture.game, fixture.engine, glm::vec3(20.0f, 0.0f, 0.0f));
    fixture.area->add(door);
    auto npc = fixture.addCreature("");

    npc->setPosition(glm::vec3(20.0f, -3.0f, 0.0f));
    EXPECT_EQ(glm::vec3(20.0f, -1.0f, 0.0f), npc->useRange(*door).point);

    npc->setPosition(glm::vec3(20.0f, 3.0f, 0.0f));
    EXPECT_EQ(glm::vec3(20.0f, 1.0f, 0.0f), npc->useRange(*door).point);
}

// A creature nearer a door's second action point, which is off the
// walkmesh, uses the door from its first point. The other point was tried
// only when the first was the nearer, so the use point was the world origin
// (Kashyyyk's Holder of the Laws door, kas_m23aa, clicked from the walkway).
TEST(DoorUsePoint, the_farther_point_stands_in_for_a_nearer_one_off_the_walkmesh_either_way) {
    BlockedDoorFixtureBase fixture;
    auto door = makeUsePointDoor(fixture.game, fixture.engine, glm::vec3(20.0f, 0.0f, 0.0f));
    fixture.area->add(door);
    ScopedUnwalkableNorth north(fixture.engine);

    // From the north the second point (y = 1) is nearer, off the walkmesh.
    const glm::vec3 fromNorth = door->nearestActionPoint(glm::vec3(20.0f, 3.0f, 0.0f), false);
    EXPECT_NEAR(20.0f, fromNorth.x, 1e-4f);
    EXPECT_NEAR(-1.0f, fromNorth.y, 1e-4f);
    // From the south the first point is nearer and walkable, as before.
    const glm::vec3 fromSouth = door->nearestActionPoint(glm::vec3(20.0f, -3.0f, 0.0f), false);
    EXPECT_NEAR(20.0f, fromSouth.x, 1e-4f);
    EXPECT_NEAR(-1.0f, fromSouth.y, 1e-4f);
}

// The open walks to that point instead of giving up at once: no path reached
// the world origin, in another room.
TEST(DoorUsePoint, an_open_door_order_from_the_side_off_the_walkmesh_walks_to_the_other_point) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto door = makeUsePointDoor(fixture.game, fixture.engine, glm::vec3(20.0f, 0.0f, 0.0f));
    fixture.area->add(door);
    ScopedUnwalkableNorth north(fixture.engine);
    auto npc = fixture.addCreature("k_def_blocked01");
    npc->setPosition(glm::vec3(23.0f, 3.0f, 0.0f));

    const glm::vec3 use = npc->useRange(*door).point;
    EXPECT_NEAR(20.0f, use.x, 1e-4f);
    EXPECT_NEAR(-1.0f, use.y, 1e-4f);

    auto action = fixture.game.newAction<OpenDoorAction>(door);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_FALSE(npc->navigationFailed());
    EXPECT_FALSE(action->isCompleted());
    EXPECT_TRUE(TestGameModule::hasAreaRuntimePath(*npc));
}

// Give the area a walkmesh of two rooms that a ramp joins: an upper floor at
// height 0 from x = -12 to 2, and a lower one at height -1 from x = 4 to 12.
void loadTwoLevelWalkmesh(Area &area) {
    std::set<uint32_t> walkable {0};
    graphics::Walkmesh upper;
    upper.vertices = {
        {-12.0f, -5.0f, 0.0f},
        {-12.0f, 5.0f, 0.0f},
        {2.0f, 5.0f, 0.0f},
        {2.0f, -5.0f, 0.0f}};
    upper.faces = {{{0, 1, 2}}, {{0, 2, 3}}};
    upper.materials = {0, 0};
    uniwalkLoadRoom(area.pathfinder().uni, upper, walkable);
    graphics::Walkmesh lower;
    lower.vertices = {
        {2.0f, -5.0f, 0.0f},
        {2.0f, 5.0f, 0.0f},
        {4.0f, 5.0f, -1.0f},
        {4.0f, -5.0f, -1.0f},
        {12.0f, 5.0f, -1.0f},
        {12.0f, -5.0f, -1.0f}};
    lower.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{3, 2, 4}}, {{3, 4, 5}}};
    lower.materials = {0, 0, 0, 0};
    uniwalkLoadRoom(area.pathfinder().uni, lower, walkable);
    uniwalkFinalize(area.pathfinder().uni);
    area.pathfinder().paths.resize(64);
}

// A speaker on the upper floor and its partner on the lower one, more than ten
// metres apart. The point halfway between them, at the height halfway between
// theirs, lies half a metre under the upper floor, where the pathfinder finds
// no face. The speaker walks to the ground there and sets out.
TEST(CreatureNavigationFailure, a_conversation_approach_between_two_heights_sets_out_on_the_ground) {
    BlockedDoorFixture fixture;
    loadTwoLevelWalkmesh(*fixture.area);
    auto speaker = fixture.addCreature("k_def_blocked01");
    speaker->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    auto partner = fixture.addCreature("k_def_blocked01");
    partner->setPosition(glm::vec3(10.0f, 0.0f, -1.0f));

    auto action = fixture.game.newAction<StartConversationAction>(partner, "two_heights");
    speaker->addAction(action);
    for (int i = 0; i < 30; ++i) {
        action->execute(action, *speaker, 0.1f);
    }

    EXPECT_FALSE(action->isCompleted());
    EXPECT_FALSE(speaker->navigationFailed());
    EXPECT_GT(speaker->position().x, -9.0f);
}

// Give the area a walkmesh of one room at height 0 in the shape of an arch:
// two legs, x from -12 to -8 and from 8 to 12, that a bar from y = 8 to 12
// joins over a hole between them.
void loadArchWalkmesh(Area &area) {
    std::set<uint32_t> walkable {0};
    const float xs[] {-12.0f, -8.0f, 8.0f, 12.0f};
    const float ys[] {-2.0f, 8.0f, 12.0f};
    graphics::Walkmesh walkmesh;
    for (float x : xs) {
        for (float y : ys) {
            walkmesh.vertices.push_back({x, y, 0.0f});
        }
    }
    // Each cell, by its lower-left corner, joins its four corners in two faces.
    auto vertex = [](uint32_t xi, uint32_t yi) { return xi * 3 + yi; };
    const std::pair<uint32_t, uint32_t> cells[] {{0, 0}, {0, 1}, {1, 1}, {2, 1}, {2, 0}};
    for (auto [xi, yi] : cells) {
        walkmesh.faces.push_back({{vertex(xi, yi), vertex(xi, yi + 1), vertex(xi + 1, yi + 1)}});
        walkmesh.faces.push_back({{vertex(xi, yi), vertex(xi + 1, yi + 1), vertex(xi + 1, yi)}});
        walkmesh.materials.push_back(0);
        walkmesh.materials.push_back(0);
    }
    uniwalkLoadRoom(area.pathfinder().uni, walkmesh, walkable);
    uniwalkFinalize(area.pathfinder().uni);
    area.pathfinder().paths.resize(64);
}

// A speaker and its partner at the feet of an arch, more than ten metres
// apart: the point halfway between them lies in the hole under the arch, off
// the walkmesh. The speaker heads for the partner instead, up the arch.
TEST(CreatureNavigationFailure, a_conversation_approach_with_no_way_halfway_heads_for_the_partner) {
    BlockedDoorFixture fixture;
    loadArchWalkmesh(*fixture.area);
    auto speaker = fixture.addCreature("k_def_blocked01");
    speaker->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    auto partner = fixture.addCreature("k_def_blocked01");
    partner->setPosition(glm::vec3(10.0f, 0.0f, 0.0f));

    auto action = fixture.game.newAction<StartConversationAction>(partner, "arch");
    speaker->addAction(action);
    for (int i = 0; i < 30; ++i) {
        action->execute(action, *speaker, 0.1f);
    }

    EXPECT_FALSE(action->isCompleted());
    EXPECT_FALSE(speaker->navigationFailed());
    EXPECT_GT(speaker->position().y, 0.5f);
}

// A partner in a room no path reaches, more than ten metres away: no way leads
// halfway, nor to the partner, and the request ends.
TEST(CreatureNavigationFailure, a_conversation_approach_to_a_partner_no_path_reaches_gives_up) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto speaker = fixture.addCreature("k_def_blocked01");
    auto partner = fixture.addCreature("k_def_blocked01");
    partner->setPosition(glm::vec3(20.0f, 0.0f, 0.0f));

    auto action = fixture.game.newAction<StartConversationAction>(partner, "unreachable");
    speaker->addAction(action);
    for (int i = 0; i < 5 && !action->isCompleted(); ++i) {
        action->execute(action, *speaker, 0.1f);
    }

    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(glm::vec3(0.0f), speaker->position());
}

// Co-op fork: a partner on ground no way reaches (Mika behind the bar in
// korr_m33aa), within the start distance of ground the speaker can reach: the
// speaker walks to the edge of its own ground on the line to the partner,
// rather than giving the conversation up from where it stands.
TEST(CreatureNavigationFailure, a_conversation_approach_to_a_partner_behind_a_counter_walks_to_the_nearest_ground) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto speaker = fixture.addCreature("k_def_blocked01");
    auto partner = fixture.addCreature("k_def_blocked01");
    // off every face, 9 m beyond the speaker's room's edge at x = 5
    partner->setPosition(glm::vec3(14.0f, 0.0f, 0.0f));

    auto action = fixture.game.newAction<StartConversationAction>(partner, "counter");
    speaker->addAction(action);
    for (int i = 0; i < 300 && !action->isCompleted(); ++i) {
        action->execute(action, *speaker, 0.1f);
    }

    // then: the speaker walked onto its ground's edge, within ten metres of
    // the partner, and the request went on to its conversation
    EXPECT_TRUE(action->isCompleted());
    EXPECT_GT(speaker->position().x, 4.0f);
}

// Steers a creature toward a point far along +x for the given time, moving it
// at the given speed each frame. Counts the frames its steering turned away
// from that point, which is what a creature judged stuck does.
int framesSteeredAway(Area &area, Creature &creature, float speed, float dt, float duration) {
    const glm::vec3 start {-4.0f, 0.0f, 0.0f};
    const glm::vec3 next {4.5f, 0.0f, 0.0f};
    const glm::vec3 towardNext {1.0f, 0.0f, 0.0f};
    creature.setPosition(start);
    int steeredAway = 0;
    const int frames = static_cast<int>(duration / dt);
    for (int frame = 0; frame < frames; ++frame) {
        const glm::vec3 force = creature.computeSteeringForce(area.pathfinder().uni, next, dt);
        // Arbitrary, but wider than the nudge away from the walkmesh's edges
        // and narrower than losing the direction altogether.
        if (glm::distance(force, towardNext) > 0.5f) {
            ++steeredAway;
        }
        creature.setPosition(start + towardNext * (speed * dt * static_cast<float>(frame + 1)));
    }
    return steeredAway;
}

// One-millisecond and two-millisecond frames are what a fast machine with
// v-sync off reaches; the rest bracket ordinary play.
const std::vector<float> kFrameLengths {0.001f, 0.002f, 0.008f, 1.0f / 60.0f, 1.0f / 30.0f};

TEST(CreatureSteering, a_creature_making_way_is_not_stuck_at_any_frame_rate) {
    for (float dt : kFrameLengths) {
        SCOPED_TRACE(dt);
        BlockedDoorFixture fixture;
        loadTwoRoomWalkmesh(*fixture.area);
        auto npc = fixture.addCreature("k_def_blocked01");

        // Two metres a second is a walking creature, and two seconds of it
        // stays within the room.
        EXPECT_EQ(0, framesSteeredAway(*fixture.area, *npc, 2.0f, dt, 2.0f));
    }
}

TEST(CreatureSteering, a_creature_that_cannot_move_is_stuck_at_any_frame_rate) {
    for (float dt : kFrameLengths) {
        SCOPED_TRACE(dt);
        BlockedDoorFixture fixture;
        loadTwoRoomWalkmesh(*fixture.area);
        auto npc = fixture.addCreature("k_def_blocked01");

        EXPECT_GT(framesSteeredAway(*fixture.area, *npc, 0.0f, dt, 3.0f), 0);
    }
}

// A placeable with no use point on the ground is used from its own origin,
// which lies inside its footprint, off the walkmesh. The use walks to the
// ground beside it rather than giving up where the creature stands.
TEST(CreatureNavigationFailure, using_a_placeable_off_the_walkmesh_walks_to_the_ground_beside_it) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("k_def_blocked01");
    auto desk = fixture.game.newPlaceable();
    desk->setPosition(glm::vec3(6.5f, 0.0f, 0.0f));
    fixture.area->add(desk);

    auto action = fixture.game.newAction<OpenContainerAction>(desk);
    npc->addAction(action);
    for (int i = 0; i < 200 && !action->isCompleted(); ++i) {
        action->execute(action, *npc, 0.1f);
    }

    EXPECT_TRUE(action->isCompleted());
    EXPECT_FALSE(npc->navigationFailed());
    EXPECT_GT(npc->position().x, 4.0f);
    EXPECT_LE(glm::distance(glm::vec2(npc->position()), glm::vec2(desk->position())), 2.5f);
}

// A placeable in a room no path reaches has no ground beside it within reach,
// and its use still gives up.
TEST(CreatureNavigationFailure, using_a_placeable_in_another_room_no_path_reaches_gives_up) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("k_def_blocked01");
    auto desk = fixture.game.newPlaceable();
    desk->setPosition(glm::vec3(20.0f, 0.0f, 0.0f));
    fixture.area->add(desk);

    auto action = fixture.game.newAction<OpenContainerAction>(desk);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_TRUE(npc->navigationFailed());
    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(glm::vec3(0.0f), npc->position());
}

// Invoke GetBlockingDoor as the given caller.
uint32_t callGetBlockingDoor(Routines &routines, const script::ExecutionContext &execution) {
    script::ExecutionContext copy(execution);
    return routines.get(336).invoke({}, copy).objectId;
}

script::ExecutionContext blockedEventContext(uint32_t callerId) {
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(callerId));
    return execution;
}

TEST(BlockingDoorRoutines, get_blocking_door_reports_the_door_captured_by_the_event) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    auto execution = blockedEventContext(npc->id());

    EXPECT_EQ(fixture.door->id(), callGetBlockingDoor(routines, execution));
}

TEST(BlockingDoorRoutines, get_blocking_door_reports_invalid_without_a_captured_door) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();

    // A run that is not a blocked event carries no such argument, whoever the
    // caller is.
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(npc->id()));

    EXPECT_EQ(script::kObjectInvalid, callGetBlockingDoor(routines, execution));
}

TEST(BlockingDoorRoutines, get_blocking_door_follows_the_latest_blocked_event) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    auto other = makePlainDoor(fixture.game, fixture.engine);
    fixture.area->add(other);
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();

    // An OnBlocked script that queues a continuation of itself on the creature:
    // the compiled shape of ActionDoCommand(<empty body>).
    auto program = std::make_shared<script::ScriptProgram>("k_def_blocked01");
    program->add(script::Instruction::newSTORE_STATE(0, 0));
    program->add(script::Instruction::newJMP(8));
    program->add(script::Instruction(script::InstructionType::RETN));
    program->add(script::Instruction::newACTION(routines.getIndexByName("ActionDoCommand"), 1));
    program->add(script::Instruction(script::InstructionType::RETN));
    EXPECT_CALL(fixture.engine.resourceModule().scripts(), get("k_def_blocked01"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(program));

    // Blocked by the first door, and a continuation of that run is queued.
    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    ASSERT_EQ(1u, npc->actions().size());
    auto first = dyn_cast<DoCommandAction>(npc->actions().front().get());
    ASSERT_NE(nullptr, first);
    auto firstContinuation = first->actionToDo();

    // The creature then runs into a different door entirely.
    {
        ScopedWalkObstruction obstruction(*other);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    ASSERT_EQ(2u, npc->actions().size());
    auto second = dyn_cast<DoCommandAction>(npc->actions().back().get());
    ASSERT_NE(nullptr, second);

    // Every continuation sees the door of the latest blocked event.
    EXPECT_EQ(other->id(), callGetBlockingDoor(routines, *second->actionToDo()));
    EXPECT_EQ(other->id(), callGetBlockingDoor(routines, *firstContinuation));
}

TEST(BlockingDoorRoutines, a_captured_door_that_is_destroyed_is_reported_but_not_valid) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    auto execution = blockedEventContext(npc->id());
    TestGameModule::removeObject(fixture.game, fixture.door->id());

    // GetBlockingDoor keeps no validity policy of its own: the captured id comes
    // back, and it is GetIsObjectValid that reports the object has gone.
    EXPECT_EQ(fixture.door->id(), callGetBlockingDoor(routines, execution));

    script::ExecutionContext validityCtx(execution);
    std::vector<script::Variable> validityArgs {script::Variable::ofObject(fixture.door->id())};
    EXPECT_EQ(0, routines.get(42).invoke(validityArgs, validityCtx).intValue);
}

TEST(BlockingDoorRoutines, the_authored_blocked_script_can_act_on_the_door_that_blocked_it) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    ASSERT_FALSE(fixture.door->isLocked());

    // An OnBlocked script that locks whatever door GetBlockingDoor hands it.
    // SetLocked takes the object on top of the flag, matching how the shipped
    // scripts push it.
    auto program = std::make_shared<script::ScriptProgram>("k_def_blocked01");
    program->add(script::Instruction::newCONSTI(1));
    program->add(script::Instruction::newACTION(336, 0));
    program->add(script::Instruction::newACTION(324, 2));
    program->add(script::Instruction(script::InstructionType::RETN));
    EXPECT_CALL(fixture.engine.resourceModule().scripts(), get("k_def_blocked01"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(program));

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }

    // The door reached the script, so the argument survived dispatch.
    EXPECT_TRUE(fixture.door->isLocked());
}

TEST(BlockingDoorRoutines, unlocked_door_is_openable_and_door_action_open_opens_it) {
    BlockedDoorFixture fixture(false, "door_on_open");
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("door_on_open");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(npc->id()));

    auto possible = routines.get(337).invoke(
        {script::Variable::ofObject(fixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Open))},
        execution);
    EXPECT_EQ(1, possible.intValue);

    ASSERT_FALSE(fixture.door->isOpen());

    routines.get(338).invoke(
        {script::Variable::ofObject(fixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Open))},
        execution);
    ASSERT_EQ(ActionType::OpenDoor, npc->actions().front()->type());
    npc->setPosition(fixture.door->position());
    auto open = npc->actions().front();
    open->execute(open, *npc, 0.0f);

    // Opened, and the OnOpen event fired, exactly as for any other open.
    EXPECT_TRUE(fixture.door->isOpen());
    EXPECT_EQ(1, fixture.scriptRuns("door_on_open"));
}

TEST(BlockingDoorRoutines, door_action_open_leaves_the_same_state_as_open_door_action) {
    BlockedDoorFixture routineFixture;
    auto routineNpc = routineFixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &routineFixture.game, &routineFixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(routineNpc->id()));

    routines.get(338).invoke(
        {script::Variable::ofObject(routineFixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Open))},
        execution);
    routineNpc->setPosition(routineFixture.door->position());
    auto routineOpen = routineNpc->actions().front();
    routineOpen->execute(routineOpen, *routineNpc, 0.0f);

    BlockedDoorFixture actionFixture;
    auto actionNpc = actionFixture.addCreature("k_def_blocked01");
    actionNpc->setPosition(actionFixture.door->position());
    auto action = actionFixture.game.newAction<OpenDoorAction>(actionFixture.door);
    action->execute(action, *actionNpc, 0.0f);

    // The routine and the action leave a door in the same state, because both
    // go through Door::open.
    EXPECT_EQ(actionFixture.door->isOpen(), routineFixture.door->isOpen());
    EXPECT_EQ(actionFixture.door->isLocked(), routineFixture.door->isLocked());
    EXPECT_EQ(actionFixture.door->isSelectable(), routineFixture.door->isSelectable());
    EXPECT_TRUE(routineFixture.door->isOpen());
}

TEST(BlockingDoorRoutines, locked_door_is_not_openable_and_door_action_open_leaves_it_shut) {
    BlockedDoorFixture fixture(true);
    auto npc = fixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(npc->id()));

    auto possible = routines.get(337).invoke(
        {script::Variable::ofObject(fixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Open))},
        execution);
    EXPECT_EQ(0, possible.intValue);

    routines.get(338).invoke(
        {script::Variable::ofObject(fixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Open))},
        execution);

    EXPECT_FALSE(fixture.door->isOpen());
    EXPECT_TRUE(fixture.door->isLocked());
}

TEST(BlockingDoorRoutines, bash_follows_shared_eligibility_and_keeps_the_blocked_action) {
    BlockedDoorFixture fixture(true);
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.door->setCurrentHitPoints(20);
    auto &reputes = static_cast<MockReputes &>(fixture.engine.services().game.reputes);
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(npc->id()));

    auto bashPossible = [&]() {
        return routines.get(337)
            .invoke(
                {script::Variable::ofObject(fixture.door->id()),
                 script::Variable::ofInt(static_cast<int>(DoorAction::Bash))},
                execution)
            .intValue;
    };

    // Bash eligibility does not use reputation.
    EXPECT_EQ(1, bashPossible());

    Mock::VerifyAndClearExpectations(&reputes);
    EXPECT_EQ(1, bashPossible());

    // A plot door is never bashable, so the AI cannot get through it at all.
    fixture.door->setPlotFlag(true);
    EXPECT_EQ(0, bashPossible());
    fixture.door->setPlotFlag(false);

    // The bash is an attack on the creature's round; in KotOR its dispatcher
    // goes behind the movement the creature was blocked on, which stays.
    auto movement = fixture.game.newAction<MoveToPointAction>(kFarDestination);
    npc->addAction(movement);

    routines.get(338).invoke(
        {script::Variable::ofObject(fixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Bash))},
        execution);

    EXPECT_TRUE(fixture.game.combat().hasScheduled(*npc));
    ASSERT_EQ(2, npc->actions().size());
    EXPECT_EQ(movement, npc->actions().front());
    EXPECT_EQ(ActionType::CombatDispatch, npc->actions().back()->type());
}

// A NotBlastable door can still be bashed and still takes damage.
TEST(DoorNotBlastable, a_not_blastable_door_is_bashed_and_damaged) {
    BlockedDoorFixtureBase fixture;
    auto door = makePlainDoor(fixture.game, fixture.engine, /*locked=*/true, "", glm::vec3(0.0f), /*notBlastable=*/true);
    fixture.area->add(door);
    door->setCurrentHitPoints(20);
    ASSERT_TRUE(door->isNotBlastable());

    EXPECT_TRUE(canBashDoor(*door));
    door->damage(3, nullptr);
    EXPECT_EQ(17, door->currentHitPoints());
}

TEST(BlockingDoorRoutines, door_actions_without_their_requirements_report_impossible) {
    BlockedDoorFixture fixture(true);
    auto npc = fixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(npc->id()));

    for (auto action : {DoorAction::Unlock, DoorAction::Ignore, DoorAction::Knock}) {
        auto possible = routines.get(337).invoke(
            {script::Variable::ofObject(fixture.door->id()),
             script::Variable::ofInt(static_cast<int>(action))},
            execution);
        EXPECT_EQ(action == DoorAction::Ignore ? 1 : 0, possible.intValue);

        routines.get(338).invoke(
            {script::Variable::ofObject(fixture.door->id()),
             script::Variable::ofInt(static_cast<int>(action))},
            execution);
    }

    EXPECT_FALSE(fixture.door->isOpen());
    EXPECT_TRUE(fixture.door->isLocked());
    ASSERT_EQ(2u, npc->actions().size());
    EXPECT_EQ(ActionType::OpenLock, npc->actions().front()->type());
}

TEST(BlockingDoorRoutines, are_registered_for_both_kotor_and_tsl) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    Routines k1Routines(GameID::KotOR, &game, &engine.services());
    Routines k2Routines(GameID::TSL, &game, &engine.services());
    k1Routines.init();
    k2Routines.init();

    for (auto *routines : {&k1Routines, &k2Routines}) {
        EXPECT_EQ("GetBlockingDoor", routines->get(336).name());
        EXPECT_EQ("GetIsDoorActionPossible", routines->get(337).name());
        EXPECT_EQ("DoDoorAction", routines->get(338).name());
        EXPECT_EQ(336, routines->getIndexByName("GetBlockingDoor"));
        EXPECT_EQ(337, routines->getIndexByName("GetIsDoorActionPossible"));
        EXPECT_EQ(338, routines->getIndexByName("DoDoorAction"));
    }
}

TEST(OpenDoorAction, still_opens_an_unlocked_door_and_fires_on_open) {
    BlockedDoorFixture fixture(false, "door_on_open");
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("door_on_open");
    npc->setPosition(fixture.door->position());

    auto action = fixture.game.newAction<OpenDoorAction>(fixture.door);
    action->execute(action, *npc, 0.0f);

    EXPECT_TRUE(action->isCompleted());
    EXPECT_TRUE(fixture.door->isOpen());
    EXPECT_EQ(1, fixture.scriptRuns("door_on_open"));
}

TEST(OpenDoorAction, still_refuses_a_locked_door_and_fires_on_fail_to_open) {
    BlockedDoorFixture fixture(true);
    auto npc = fixture.addCreature("k_def_blocked01");
    auto gff = Gff::Builder()
                   .field(Gff::Field::newResRef("OnFailToOpen", "door_on_fail"))
                   .build();
    fixture.door->deserialize(
        *gff, SerializedIdentityContext::templateResource());
    fixture.countScriptRuns("door_on_fail");
    npc->setPosition(fixture.door->position());

    auto action = fixture.game.newAction<OpenDoorAction>(fixture.door);
    action->execute(action, *npc, 0.0f);

    EXPECT_TRUE(action->isCompleted());
    EXPECT_FALSE(fixture.door->isOpen());
    EXPECT_TRUE(fixture.door->isLocked());
    // The failure reaches the door as an event, which runs its script when
    // the module delivers it.
    EXPECT_EQ(0, fixture.scriptRuns("door_on_fail"));
    TestGameModule::dispatchSnapshotEvents(*fixture.game.module());
    EXPECT_EQ(1, fixture.scriptRuns("door_on_fail"));
}

namespace {

// Locomotion is what an overlay has to survive, and Creature drives it with
// loopBlend, so the base channel below the overlay is a blended looping one.
constexpr int kLocomotionFlags = scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate;

struct OverlayFixture {
    graphics::GraphicsOptions graphicsOptions;
    std::shared_ptr<graphics::Model> model;
    std::unique_ptr<scene::SceneGraph> graph;
    std::shared_ptr<scene::ModelSceneNode> node;

    std::vector<std::string> channelNames() const {
        std::vector<std::string> names;
        for (auto &channel : node->animationChannels()) {
            names.push_back(channel.anim->name());
        }
        return names;
    }
};

// A creature with a live model carrying both spellings of the dive roll plus a
// run clip to act as locomotion underneath it.
void setUpOverlay(OverlayFixture &fixture, TestEngine &engine) {
    fixture.model = makeModel(
        "body",
        {makeAnimation("run"),
         makeAnimation("pause1"),
         makeAnimation("diveroll"),
         makeAnimation("cdiveroll")});
    fixture.graph = std::make_unique<scene::SceneGraph>(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        fixture.graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    fixture.node = fixture.graph->newModel(fixture.model, scene::ModelUsage::Creature);
}

// A creature whose appearance row makes it a body model, i.e. the humanoid
// naming branch the player character takes.
void makeHumanoid(TestCreature &creature, TestEngine &engine) {
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto gff = Gff::Builder()
                   .field(Gff::Field::newDword("Appearance_Type", 3))
                   .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                   .field(Gff::Field::newByte("BodyBag", 0xff))
                   .field(Gff::Field::newByte("PerceptionRange", 0xff))
                   .build();
    creature.deserialize(*gff, SerializedIdentityContext::templateResource());
    ASSERT_EQ(Creature::ModelType::Character, creature.modelType());
}

} // namespace

// A. The dive roll resolves through the ordinary animation naming path, on both
// sides of the creature/body model split.
TEST(OverlayAnimation, should_resolve_the_dive_roll_for_a_body_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    makeHumanoid(creature, engine);
    creature.setSceneNode(fixture.node);

    creature.playOverlayAnimation(AnimationType::FireForgetDiveRoll);

    EXPECT_EQ("diveroll", fixture.node->activeAnimationName());
}

TEST(OverlayAnimation, should_resolve_the_dive_roll_for_a_creature_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    ASSERT_EQ(Creature::ModelType::Creature, creature.modelType());
    creature.setSceneNode(fixture.node);

    creature.playOverlayAnimation(AnimationType::FireForgetDiveRoll);

    EXPECT_EQ("cdiveroll", fixture.node->activeAnimationName());
}

// C and D. The overlay plays while the creature is running, and the locomotion
// channel underneath survives it. The other playAnimation overloads refuse
// outright while a creature is moving, which is exactly what an overlay must
// not do.
TEST(OverlayAnimation, should_layer_over_locomotion_without_displacing_it) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(fixture.node);
    creature.setMovementType(Creature::MovementType::Run);
    fixture.node->playAnimation(
        "run", nullptr, scene::AnimationProperties::fromFlags(kLocomotionFlags));
    ASSERT_EQ("run", fixture.node->activeAnimationName());

    creature.playOverlayAnimation(AnimationType::FireForgetDiveRoll);

    // The overlay is on top, and the run it was layered over is still there.
    EXPECT_EQ("cdiveroll", fixture.node->activeAnimationName());
    EXPECT_THAT(fixture.channelNames(), ElementsAre("cdiveroll", "run"));
}

// A normal animation request is still refused while moving, so the overlay path
// is doing something the ordinary one cannot.
TEST(OverlayAnimation, should_still_refuse_a_plain_animation_while_moving) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(fixture.node);
    creature.setMovementType(Creature::MovementType::Run);
    fixture.node->playAnimation(
        "run", nullptr, scene::AnimationProperties::fromFlags(kLocomotionFlags));

    creature.playAnimation("cdiveroll");

    EXPECT_EQ("run", fixture.node->activeAnimationName());
}

// C. Queued actions are untouched: the routine places nothing on the queue and
// completes nothing already on it.
TEST(OverlayAnimation, should_leave_the_action_queue_alone) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    auto creature = game.newObject<TestCreature>(
        "test", game, engine.services());
    creature->setSceneNode(fixture.node);
    creature->setMovementType(Creature::MovementType::Run);
    auto pending = game.newAction<PlayAnimationAction>(10000, 1.0f, 0.0f);
    creature->addAction(pending);
    ASSERT_EQ(1u, creature->actions().size());

    creature->playOverlayAnimation(AnimationType::FireForgetDiveRoll);

    EXPECT_EQ(1u, creature->actions().size());
    EXPECT_EQ(pending, creature->getCurrentAction());
    EXPECT_FALSE(pending->isCompleted());
}

// F. Fire and forget: the layer expires on its own and the locomotion beneath
// it becomes current again.
TEST(OverlayAnimation, should_expire_and_hand_back_to_locomotion) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(fixture.node);
    creature.setMovementType(Creature::MovementType::Run);
    fixture.node->playAnimation(
        "run", nullptr, scene::AnimationProperties::fromFlags(kLocomotionFlags));
    creature.playOverlayAnimation(AnimationType::FireForgetDiveRoll);
    ASSERT_EQ("cdiveroll", fixture.node->activeAnimationName());

    // Part way through, the layer is still on top.
    fixture.node->update(0.5f);
    EXPECT_EQ("cdiveroll", fixture.node->activeAnimationName());

    // The clip is one second long; once past it the layer is dropped.
    fixture.node->update(0.6f);
    fixture.node->update(0.1f);

    EXPECT_EQ("run", fixture.node->activeAnimationName());
    EXPECT_THAT(fixture.channelNames(), ElementsAre("run"));
}

// E. An animation with no mapping is a no-op rather than a corruption.
TEST(OverlayAnimation, should_ignore_an_animation_it_cannot_name) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(fixture.node);
    fixture.node->playAnimation(
        "run", nullptr, scene::AnimationProperties::fromFlags(kLocomotionFlags));

    creature.playOverlayAnimation(AnimationType::FireForgetScream);

    EXPECT_EQ("run", fixture.node->activeAnimationName());
    EXPECT_THAT(fixture.channelNames(), ElementsAre("run"));
}

TEST(OverlayAnimation, should_ignore_an_overlay_on_a_creature_with_no_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    TestCreature creature(1, "test", game, engine.services());
    ASSERT_FALSE(creature.sceneNode());

    // Nothing to animate, so this must simply do nothing.
    creature.playOverlayAnimation(AnimationType::FireForgetDiveRoll);

    EXPECT_FALSE(creature.sceneNode());
}

// B and E. Routine 854 resolves its target and drives the overlay, and a
// non-creature target is reported rather than crashing.
TEST(OverlayAnimation, routine_854_plays_the_overlay_on_its_target) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    Routines routines(GameID::TSL, &game, &engine.services());
    routines.init();
    auto &routine = routines.get(854);
    ASSERT_EQ("PlayOverlayAnimation", routine.name());

    // Registered with the game so the routine can resolve it by id, and given a
    // model so the overlay it plays is observable.
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    auto creature = game.newObject<TestCreature>("test", game, engine.services());
    creature->setSceneNode(fixture.node);
    fixture.node->playAnimation(
        "run", nullptr, scene::AnimationProperties::fromFlags(kLocomotionFlags));
    auto placeable = game.newPlaceable();
    script::ExecutionContext ctx;

    routine.invoke(
        {script::Variable::ofObject(creature->id()), script::Variable::ofInt(123)}, ctx);

    // The requested animation reached the creature and was layered on.
    EXPECT_EQ("cdiveroll", fixture.node->activeAnimationName());
    EXPECT_THAT(fixture.channelNames(), ElementsAre("cdiveroll", "run"));

    // A non-creature target is rejected by argument checking, which the routine
    // framework turns into a logged failure and a default return value, leaving
    // the animation state alone.
    auto result = routine.invoke(
        {script::Variable::ofObject(placeable->id()), script::Variable::ofInt(123)}, ctx);
    EXPECT_EQ(script::VariableType::Void, result.type);
    EXPECT_EQ("cdiveroll", fixture.node->activeAnimationName());
}

TEST(SavedRuntimeState, restores_explicit_object_identity_and_allocator_cursors) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));

    auto ifo = Gff::Builder()
                   .field(Gff::Field::newDword("Mod_NextObjId0", 700))
                   .field(Gff::Field::newDword64("Mod_Effect_NxtId", 900))
                   .build();
    game.prepareSavedRuntimeNamespace(*ifo, testModuleIdentity());

    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 650))
                     .build();
    auto item = game.newItem(*saved, testModuleIdentity());
    item->deserializeRuntimeState(
        *saved,
        SerializedIdentityContext::moduleGraph("test-module"));

    EXPECT_EQ(700u, item->id());
    EXPECT_EQ(item, game.getObjectBySavedId(650));
    EXPECT_FALSE(game.getObjectById(650));
    EXPECT_EQ(701u, game.newItem()->id());
    EXPECT_EQ(900u, game.nextEffectId());
}

TEST(SavedRuntimeState, accepts_retail_zero_object_cursor_but_rejects_reserved_nonzero_cursor) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto unavailableCursor = Gff::Builder()
                                 .field(Gff::Field::newDword("Mod_NextObjId0", 0))
                                 .build();
    EXPECT_NO_THROW(game.prepareSavedRuntimeNamespace(*unavailableCursor, testModuleIdentity()));
    EXPECT_EQ(2u, game.newItem()->id());

    auto reservedCursor = Gff::Builder()
                              .field(Gff::Field::newDword("Mod_NextObjId0", 1))
                              .build();
    EXPECT_THROW(game.prepareSavedRuntimeNamespace(*reservedCursor, testModuleIdentity()), ValidationException);
}

TEST(SavedRuntimeState, accepts_retail_low_ids_but_rejects_invalid_and_duplicate_object_ids) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));

    auto reserved = Gff::Builder()
                        .field(Gff::Field::newDword("ObjectId", 1))
                        .build();
    auto invalid = Gff::Builder()
                       .field(Gff::Field::newDword("ObjectId", std::numeric_limits<uint32_t>::max()))
                       .build();
    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 42))
                     .build();

    EXPECT_NO_THROW(game.newItem(*reserved, testModuleIdentity()));
    EXPECT_THROW(game.newItem(*reserved, testModuleIdentity()), ValidationException);
    EXPECT_THROW(game.newItem(*invalid, testModuleIdentity()), ValidationException);
    EXPECT_NO_THROW(game.newItem(*saved, testModuleIdentity()));
    EXPECT_THROW(game.newItem(*saved, testModuleIdentity()), ValidationException);
}

TEST(SavedRuntimeState, maps_structural_module_through_contextual_retail_slot_zero) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto module = game.newSavedModule();
    TestGameModule::registerSavedModuleReferenceTarget(
        game, module, testModuleIdentity());

    EXPECT_EQ(2u, module->id());
    EXPECT_EQ(module, game.getObjectBySavedId(kSavedRuntimeModuleObjectId));
    EXPECT_EQ(module, game.getObjectById(module->id()));
    EXPECT_FALSE(module->serializedObjectIdentity());
    EXPECT_EQ(1u, engine.gameModule().objectRegistrySize(game));

    const size_t registrySize = engine.gameModule().objectRegistrySize(game);
    const uint32_t nextObjectId = TestGameModule::nextObjectId(game);

    EXPECT_THROW(
        game.newSavedArea(kSavedRuntimeModuleObjectId, testModuleIdentity()),
        ValidationException);
    EXPECT_EQ(registrySize, engine.gameModule().objectRegistrySize(game));
    EXPECT_EQ(nextObjectId, TestGameModule::nextObjectId(game));
    EXPECT_EQ(module, game.getObjectBySavedId(kSavedRuntimeModuleObjectId));
}

TEST(SavedRuntimeState, rejects_an_owned_record_in_the_structural_module_slot) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto area = Gff::Builder()
                    .field(Gff::Field::newDword(
                        "ObjectId", kSavedRuntimeModuleObjectId))
                    .build();
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newList("Mod_Area_list", {area}))
                   .build();
    game.prepareSavedRuntimeNamespace(*ifo, testModuleIdentity());
    auto module = game.newSavedModule();

    EXPECT_THROW(
        TestGameModule::registerSavedModuleReferenceTarget(
            game, module, testModuleIdentity()),
        ValidationException);
    EXPECT_FALSE(game.getObjectBySavedId(kSavedRuntimeModuleObjectId));
}

TEST(SavedRuntimeState, stages_structural_module_identity_with_runtime_publication) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto occupied = game.newSavedModule();
    TestGameModule::registerSavedModuleReferenceTarget(
        game, occupied, testModuleIdentity());
    const size_t registrySize = engine.gameModule().objectRegistrySize(game);
    const uint32_t nextObjectId = TestGameModule::nextObjectId(game);
    std::shared_ptr<Module> candidate;
    std::vector<std::shared_ptr<Object>> noObsolete;

    EXPECT_THROW(
        game.replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                candidate = game.newSavedModule();
                TestGameModule::registerSavedModuleReferenceTarget(
                    game, candidate, testModuleIdentity());
            },
            []() noexcept {}),
        ValidationException);

    ASSERT_TRUE(candidate);
    EXPECT_FALSE(candidate->isRuntimeLive());
    EXPECT_EQ(registrySize, engine.gameModule().objectRegistrySize(game));
    EXPECT_EQ(nextObjectId, TestGameModule::nextObjectId(game));
    EXPECT_EQ(occupied, game.getObjectBySavedId(kSavedRuntimeModuleObjectId));
}

TEST(SavedRuntimeState, reserves_the_actual_retail_graph_before_owner_local_allocations) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    NiceMock<scene::MockSceneGraph> sceneGraph;
    ON_CALL(engine.sceneModule().graphs(), get(_))
        .WillByDefault(ReturnRef(sceneGraph));
    TwoDA::Builder placeables;
    placeables.columns({"modelname"});
    placeables.row({""});
    EXPECT_CALL(engine.resourceModule().twoDas(), get("placeables"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(placeables.build())));
    // Triggers load their trap data where present.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("traps")).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto area = Gff::Builder()
                    .field(Gff::Field::newDword("ObjectId", 1))
                    .build();
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newDword("Mod_NextObjId0", 0))
                   .field(Gff::Field::newList("Mod_Area_list", {area}))
                   .build();
    auto trigger = Gff::Builder()
                       .field(Gff::Field::newDword("ObjectId", 2))
                       .build();
    auto placeable = Gff::Builder()
                         .field(Gff::Field::newDword("ObjectId", 50))
                         .build();
    auto git = Gff::Builder()
                   .field(Gff::Field::newList("Trigger List", {trigger}))
                   .field(Gff::Field::newList("Placeable List", {placeable}))
                   .build();

    game.prepareSavedRuntimeNamespace(*ifo, testModuleIdentity());
    game.reserveSavedObjectIds(*git, testModuleIdentity(), SerializedGraphRoot::AreaGit);

    for (uint32_t expected = 3; expected < 50; ++expected) {
        EXPECT_EQ(expected, game.newItem()->id());
    }
    EXPECT_EQ(51u, game.newItem()->id());

    auto module = game.newSavedModule();
    auto savedArea = game.newSavedArea(1, testModuleIdentity());
    auto savedTrigger = game.newTrigger(*trigger, testModuleIdentity());
    auto savedPlaceable = game.newPlaceable(*placeable, testModuleIdentity());

    EXPECT_EQ(52u, module->id());
    EXPECT_EQ(53u, savedArea->id());
    EXPECT_EQ(54u, savedTrigger->id());
    EXPECT_EQ(55u, savedPlaceable->id());
    EXPECT_EQ(savedArea, game.getObjectBySavedId(1));
    EXPECT_EQ(savedTrigger, game.getObjectBySavedId(2));
    EXPECT_EQ(savedPlaceable, game.getObjectBySavedId(50));
    EXPECT_EQ(module, game.getObjectById(module->id()));
    EXPECT_EQ(52u, engine.gameModule().objectRegistrySize(game));
    EXPECT_THROW(game.newPlaceable(*placeable, testModuleIdentity()), ValidationException);
}

TEST(SavedRuntimeState, restores_swvar_boolean_and_numeric_locals) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto bit0 = Gff::Builder()
                    .field(Gff::Field::newDword("Variable", 1u << 31))
                    .build();
    auto bit1 = Gff::Builder()
                    .field(Gff::Field::newDword("Variable", 1u << 2))
                    .build();
    auto byte0 = Gff::Builder()
                     .field(Gff::Field::newByte("Variable", 0))
                     .build();
    auto byte1 = Gff::Builder()
                     .field(Gff::Field::newByte("Variable", 173))
                     .build();
    auto variables = Gff::Builder()
                         .field(Gff::Field::newList("BitArray", {bit0, bit1}))
                         .field(Gff::Field::newList("ByteArray", {byte0, byte1}))
                         .build();
    auto saved = Gff::Builder()
                     .field(Gff::Field::newStruct("SWVarTable", variables))
                     .build();

    auto item = game.newItem();
    item->deserializeRuntimeState(
        *saved,
        SerializedIdentityContext::moduleGraph("test-module"));

    EXPECT_TRUE(item->getLocalBoolean(31));
    EXPECT_TRUE(item->getLocalBoolean(34));
    EXPECT_FALSE(item->getLocalBoolean(30));
    EXPECT_EQ(173, item->getLocalNumber(1));
    EXPECT_EQ(0, item->getLocalNumber(0));
}

TEST(SavedRuntimeState, resolves_references_only_after_saved_graph_construction) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));

    auto sourceGff = Gff::Builder()
                         .field(Gff::Field::newDword("ObjectId", 80))
                         .field(Gff::Field::newDword("CreatorId", 81))
                         .field(Gff::Field::newDword("TargetId", 999))
                         .build();
    auto targetGff = Gff::Builder()
                         .field(Gff::Field::newDword("ObjectId", 81))
                         .build();
    auto source = game.newItem(*sourceGff, testModuleIdentity());
    source->deserializeRuntimeState(
        *sourceGff,
        SerializedIdentityContext::moduleGraph("test-module"));
    EXPECT_FALSE(source->savedReference("CreatorId"));

    auto target = game.newItem(*targetGff, testModuleIdentity());
    target->deserializeRuntimeState(
        *targetGff,
        SerializedIdentityContext::moduleGraph("test-module"));
    game.resolveSavedObjectReferences();

    EXPECT_EQ(target, source->savedReference("CreatorId"));
    EXPECT_FALSE(source->savedReference("TargetId"));
}

TEST(SavedRuntimeState, preserves_and_binds_saved_encounter_runtime_state) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    // The encounter difficulty is read from encdifficulty on load.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("encdifficulty"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));

    auto areaObject = Gff::Builder()
                          .field(Gff::Field::newDword("AreaObject", 90))
                          .build();
    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 89))
                     .field(Gff::Field::newInt("AreaListMaxSize", 8))
                     .field(Gff::Field::newInt("AreaListSize", 1))
                     .field(Gff::Field::newList("AreaList", {areaObject}))
                     .field(Gff::Field::newFloat("AreaPoints", 3.5f))
                     .field(Gff::Field::newInt("CurrentSpawns", 2))
                     .field(Gff::Field::newInt("CustomScriptId", 17))
                     .field(Gff::Field::newByte("Exhausted", 1))
                     .field(Gff::Field::newDword("HeartbeatDay", 4))
                     .field(Gff::Field::newDword("HeartbeatTime", 5))
                     .field(Gff::Field::newDword("LastEntered", 6))
                     .field(Gff::Field::newDword("LastLeft", 7))
                     .field(Gff::Field::newDword("LastSpawnDay", 8))
                     .field(Gff::Field::newDword("LastSpawnTime", 9))
                     .field(Gff::Field::newInt("NumberSpawned", 10))
                     .field(Gff::Field::newFloat("SpawnPoolActive", 11.5f))
                     .field(Gff::Field::newByte("Started", 1))
                     .build();

    auto encounter = game.newEncounter(*saved, testModuleIdentity());
    auto targetGff = Gff::Builder()
                         .field(Gff::Field::newDword("ObjectId", 90))
                         .build();
    auto target = game.newItem(*targetGff, testModuleIdentity());
    game.resolveSavedObjectReferences();

    const auto &state = encounter->savedRuntimeState();
    EXPECT_EQ(8, state.areaListMaxSize);
    EXPECT_EQ(1, state.areaListSize);
    EXPECT_EQ(std::vector<uint32_t>({90}), state.areaObjectIds);
    EXPECT_FLOAT_EQ(3.5f, state.areaPoints);
    EXPECT_EQ(2, state.currentSpawns);
    EXPECT_EQ(17, state.customScriptId);
    EXPECT_TRUE(state.exhausted);
    EXPECT_EQ(4u, state.heartbeatDay);
    EXPECT_EQ(5u, state.heartbeatTime);
    EXPECT_EQ(6u, state.lastEntered);
    EXPECT_EQ(7u, state.lastLeft);
    EXPECT_EQ(8u, state.lastSpawnDay);
    EXPECT_EQ(9u, state.lastSpawnTime);
    EXPECT_EQ(10, state.numberSpawned);
    EXPECT_FLOAT_EQ(11.5f, state.spawnPoolActive);
    EXPECT_TRUE(state.started);
    EXPECT_EQ(target, encounter->savedAreaObject(0));
}

TEST(CreatureVitality, restores_full_health_from_base_axis_with_permanent_bonuses) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(
        static_cast<MockPortraits &>(engine.services().game.portraits),
        getTextureByAppearance(_))
        .Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    auto record = vitalityCreatureRecord(
        30, 30, 36, 12, 3, {FeatType::Toughness});
    auto creature = game.newCreature(
        *record, SerializedIdentityContext::templateResource("end_trask"));

    EXPECT_EQ(30, creature->hitPoints());
    EXPECT_EQ(36, creature->maxHitPoints());
    EXPECT_EQ(36, creature->currentHitPoints());
    EXPECT_EQ(30, creature->serializedCurrentHitPoints());
}

TEST(CreatureVitality, restores_and_serializes_genuine_damage_on_base_axis) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(
        static_cast<MockPortraits &>(engine.services().game.portraits),
        getTextureByAppearance(_))
        .Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    auto record = vitalityCreatureRecord(
        30, 26, 36, 12, 3, {FeatType::Toughness});
    auto creature = game.newCreature(*record, testModuleIdentity());

    EXPECT_EQ(36, creature->maxHitPoints());
    EXPECT_EQ(32, creature->currentHitPoints());
    EXPECT_EQ(26, creature->serializedCurrentHitPoints());
}

// Gate G2 gave way to upstream: Creature::deserializeClass keeps every
// KnownList0 power its class can learn that the spell table defines
// (canLearnPower); SpellFlags is not read.
TEST(CreatureKnownPowers, known_powers_keep_only_powers_the_spell_table_defines) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(
        static_cast<MockPortraits &>(engine.services().game.portraits),
        getTextureByAppearance(_))
        .Times(AnyNumber());

    auto power = [](int spell, std::optional<int> flags) {
        Gff::Builder builder;
        builder.field(Gff::Field::newWord("Spell", static_cast<uint16_t>(spell)));
        if (flags) {
            builder.field(Gff::Field::newByte("SpellFlags", static_cast<uint8_t>(*flags)));
        }
        return builder.build();
    };
    auto classRecord = Gff::Builder()
                           .field(Gff::Field::newInt("Class", static_cast<int>(ClassType::Soldier)))
                           .field(Gff::Field::newShort("ClassLevel", 1))
                           .field(Gff::Field::newList("KnownList0", {power(5, 1), power(6, 0), power(7, std::nullopt)}))
                           .build();
    auto record = Gff::Builder()
                      .field(Gff::Field::newDword("ObjectId", 83))
                      .field(Gff::Field::newByte("IsPC", 0))
                      .field(Gff::Field::newShort("HitPoints", 10))
                      .field(Gff::Field::newShort("CurrentHitPoints", 10))
                      .field(Gff::Field::newShort("MaxHitPoints", 10))
                      .field(Gff::Field::newList("ClassList", {classRecord}))
                      .field(Gff::Field::newDword("Appearance_Type", 0))
                      .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                      .field(Gff::Field::newByte("BodyBag", 0xff))
                      .field(Gff::Field::newByte("PerceptionRange", 0xff))
                      .build();
    auto &spells = static_cast<MockSpells &>(engine.services().game.spells);
    ON_CALL(spells, get(_)).WillByDefault(Return(nullptr));
    ON_CALL(spells, get(static_cast<SpellType>(5))).WillByDefault(Return(std::make_shared<Spell>()));
    ON_CALL(spells, get(static_cast<SpellType>(6))).WillByDefault(Return(std::make_shared<Spell>()));
    auto creature = game.newCreature(*record, testModuleIdentity());

    ASSERT_EQ(1u, creature->attributes().classLevels().size());
    EXPECT_FALSE(creature->isPC());
    EXPECT_TRUE(creature->attributes().hasSpell(static_cast<SpellType>(5)));
    // SpellFlags 0 does not drop a defined power.
    EXPECT_TRUE(creature->attributes().hasSpell(static_cast<SpellType>(6)));
    // Power 7 is not in the spell table.
    EXPECT_FALSE(creature->attributes().hasSpell(static_cast<SpellType>(7)));
}

TEST(CreatureVitality, restores_k1_and_k2_companion_witnesses_at_full_health) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game k1(GameID::KotOR, "", engine.options(), engine.services(), console);
    Game k2(GameID::TSL, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(
        static_cast<MockPortraits &>(engine.services().game.portraits),
        getTextureByAppearance(_))
        .Times(AnyNumber());

    auto carth = k1.newCreature(
        *vitalityCreatureRecord(40, 40, 44, 12, 4),
        SerializedIdentityContext::templateResource("p_carth"));
    auto mission = k1.newCreature(
        *vitalityCreatureRecord(18, 18, 21, 12, 3),
        SerializedIdentityContext::templateResource("p_mission"));
    auto atton = k2.newCreature(
        *vitalityCreatureRecord(18, 18, 24, 14, 3),
        SerializedIdentityContext::templateResource("p_atton"));

    EXPECT_EQ(44, carth->currentHitPoints());
    EXPECT_EQ(44, carth->maxHitPoints());
    EXPECT_EQ(21, mission->currentHitPoints());
    EXPECT_EQ(21, mission->maxHitPoints());
    EXPECT_EQ(24, atton->currentHitPoints());
    EXPECT_EQ(24, atton->maxHitPoints());
}

TEST(CreatureVitality, temporary_combat_stats_do_not_change_permanent_vitality) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game k1(GameID::KotOR, "", engine.options(), engine.services(), console);
    Game k2(GameID::TSL, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(
        static_cast<MockPortraits &>(engine.services().game.portraits),
        getTextureByAppearance(_))
        .Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    auto trask = k1.newCreature(
        *vitalityCreatureRecord(
            30, 30, 36, 12, 3, {FeatType::Toughness}),
        SerializedIdentityContext::templateResource("end_trask"));
    auto carth = k1.newCreature(
        *vitalityCreatureRecord(40, 40, 44, 12, 4),
        SerializedIdentityContext::templateResource("p_carth"));
    auto atton = k2.newCreature(
        *vitalityCreatureRecord(18, 18, 24, 14, 3),
        SerializedIdentityContext::templateResource("p_atton"));

    auto traskCon = std::make_shared<AbilityIncreaseEffect>(
        Ability::Constitution, 4);
    auto carthToughness = std::make_shared<BonusFeatEffect>(
        FeatType::MasterToughness);
    auto attonCon = std::make_shared<AbilityIncreaseEffect>(
        Ability::Constitution, 4);
    trask->applyEffect(traskCon, DurationType::Temporary, 30.0f);
    carth->applyEffect(carthToughness, DurationType::Temporary, 30.0f);
    atton->applyEffect(attonCon, DurationType::Temporary, 30.0f);

    EXPECT_EQ(12, trask->attributes().getAbilityScore(Ability::Constitution));
    EXPECT_EQ(16, trask->getEffectiveAbilityScore(Ability::Constitution));
    EXPECT_EQ(42, trask->maxHitPoints());
    EXPECT_EQ(30, trask->serializedCurrentHitPoints());
    EXPECT_FALSE(carth->attributes().hasFeat(FeatType::MasterToughness));
    EXPECT_TRUE(carth->hasEffectiveFeat(FeatType::MasterToughness));
    EXPECT_EQ(52, carth->maxHitPoints());
    EXPECT_EQ(32, carth->serializedCurrentHitPoints());
    EXPECT_EQ(14, atton->attributes().getAbilityScore(Ability::Constitution));
    EXPECT_EQ(18, atton->getEffectiveAbilityScore(Ability::Constitution));
    EXPECT_EQ(30, atton->maxHitPoints());
    EXPECT_EQ(18, atton->serializedCurrentHitPoints());

    trask->removeEffectApplication(trask->findEffectInstance(*traskCon)->applicationOrder);
    carth->removeEffectApplication(carth->findEffectInstance(*carthToughness)->applicationOrder);
    atton->removeEffectApplication(atton->findEffectInstance(*attonCon)->applicationOrder);
    EXPECT_EQ(12, trask->getEffectiveAbilityScore(Ability::Constitution));
    EXPECT_FALSE(carth->hasEffectiveFeat(FeatType::MasterToughness));
    EXPECT_EQ(14, atton->getEffectiveAbilityScore(Ability::Constitution));
    EXPECT_EQ(36, trask->maxHitPoints());
    EXPECT_EQ(44, carth->maxHitPoints());
    EXPECT_EQ(24, atton->maxHitPoints());
}

TEST(CreatureVitality, permanent_bonus_changes_preserve_damage) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(
        static_cast<MockPortraits &>(engine.services().game.portraits),
        getTextureByAppearance(_))
        .Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    auto record = vitalityCreatureRecord(
        30, 26, 36, 12, 3, {FeatType::Toughness});
    auto creature = game.newCreature(*record, testModuleIdentity());
    ASSERT_EQ(32, creature->currentHitPoints());

    creature->attributes().setAbilityScore(Ability::Constitution, 14);
    creature->recalculatePermanentVitality();
    EXPECT_EQ(39, creature->maxHitPoints());
    EXPECT_EQ(35, creature->currentHitPoints());
    EXPECT_EQ(26, creature->serializedCurrentHitPoints());

    creature->attributes().addFeat(FeatType::MasterToughness);
    creature->recalculatePermanentVitality();
    EXPECT_EQ(42, creature->maxHitPoints());
    EXPECT_EQ(35, creature->currentHitPoints());
    EXPECT_EQ(23, creature->serializedCurrentHitPoints());
}

TEST(CreatureVitality, generated_character_starts_at_full_derived_vitality) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    auto creature = game.newCreature();
    creature->attributes().addClassLevels(soldier.clazz.get(), 1);
    creature->attributes().setAbilityScore(Ability::Constitution, 12);

    creature->initializeGeneratedVitality();

    EXPECT_EQ(10, creature->hitPoints());
    EXPECT_EQ(11, creature->maxHitPoints());
    EXPECT_EQ(11, creature->currentHitPoints());
    EXPECT_EQ(10, creature->serializedCurrentHitPoints());
}

TEST(CreatureVitality, creature_saved_at_zero_hit_points_loads_alive_with_the_rebuilt_pool) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(
        static_cast<MockPortraits &>(engine.services().game.portraits),
        getTextureByAppearance(_))
        .Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    auto record = vitalityCreatureRecord(
        30, 0, 36, 12, 3, {FeatType::Toughness});
    auto creature = game.newCreature(*record, testModuleIdentity());

    EXPECT_EQ(36, creature->maxHitPoints());
    EXPECT_EQ(6, creature->currentHitPoints());
    EXPECT_EQ(0, creature->serializedCurrentHitPoints());
    EXPECT_FALSE(creature->isDead());
}

TEST(SavedRuntimeState, restores_saved_creature_death_from_current_hit_points) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 82))
                     .field(Gff::Field::newByte("IsPC", 0))
                     .field(Gff::Field::newShort("CurrentHitPoints", 0))
                     .field(Gff::Field::newDword("Appearance_Type", 0))
                     .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                     .field(Gff::Field::newByte("BodyBag", 0xff))
                     .field(Gff::Field::newByte("PerceptionRange", 0xff))
                     .build();
    auto creature = game.newCreature(*saved, testModuleIdentity());

    EXPECT_EQ(0, creature->currentHitPoints());
    EXPECT_TRUE(creature->isDead());
}

TEST(SavedRuntimeState, restores_retail_player_death_threshold_without_clamping_saved_hp) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto makeSavedPlayer = [](int16_t hitPoints, uint32_t objectId) {
        return Gff::Builder()
            .field(Gff::Field::newDword("ObjectId", objectId))
            .field(Gff::Field::newByte("IsPC", 1))
            .field(Gff::Field::newShort("CurrentHitPoints", hitPoints))
            .field(Gff::Field::newDword("Appearance_Type", 0))
            .field(Gff::Field::newWord("SoundSetFile", 0xffff))
            .field(Gff::Field::newByte("BodyBag", 0xff))
            .field(Gff::Field::newByte("PerceptionRange", 0xff))
            .build();
    };

    auto incapacitatedState = makeSavedPlayer(0, 0x7fffffff);
    auto incapacitated = game.newCreature(*incapacitatedState, testModuleIdentity());
    EXPECT_EQ(0, incapacitated->currentHitPoints());
    EXPECT_TRUE(incapacitated->isPC());
    EXPECT_FALSE(incapacitated->isDead());

    auto deadState = makeSavedPlayer(-10, 0x7ffffffe);
    auto dead = game.newCreature(*deadState, testModuleIdentity());
    EXPECT_EQ(-10, dead->currentHitPoints());
    EXPECT_TRUE(dead->isDead());
}


TEST(SavedRuntimeState, k1_zero_hp_pc_remains_dead_during_primary_player_publication) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 0x7ffffffe))
                     .field(Gff::Field::newByte("IsPC", 1))
                     .field(Gff::Field::newShort("MaxHitPoints", 12))
                     .field(Gff::Field::newShort("CurrentHitPoints", 0))
                     .field(Gff::Field::newDword("Appearance_Type", 0))
                     .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                     .field(Gff::Field::newByte("BodyBag", 0xff))
                     .field(Gff::Field::newByte("PerceptionRange", 0xff))
                     .build();
    auto player = game.newCreature(*saved, testModuleIdentity());

    // A player character dies at -10 in K1 as in K2. Publication must
    // preserve the saved state rather than healing the primary player.
    EXPECT_EQ(0, player->currentHitPoints());
    EXPECT_FALSE(player->isDead());
}
TEST(SavedRuntimeState, keeps_min_one_hp_creature_alive_when_saved_at_zero) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 83))
                     .field(Gff::Field::newShort("CurrentHitPoints", 0))
                     .field(Gff::Field::newByte("Min1HP", 1))
                     .field(Gff::Field::newDword("Appearance_Type", 0))
                     .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                     .field(Gff::Field::newByte("BodyBag", 0xff))
                     .field(Gff::Field::newByte("PerceptionRange", 0xff))
                     .build();
    auto creature = game.newCreature(*saved, testModuleIdentity());

    EXPECT_EQ(1, creature->currentHitPoints());
    EXPECT_FALSE(creature->isDead());
}

TEST(SavedRuntimeState, detached_creatures_keep_nested_item_ids_owner_scoped) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto savedItem = Gff::Builder()
                         .type(1u << InventorySlots::body)
                         .field(Gff::Field::newDword("ObjectId", 218))
                         .field(Gff::Field::newInt("BaseItem", 2))
                         .field(Gff::Field::newList("PropertiesList", {}))
                         .build();
    auto detachedCreature = Gff::Builder()
                                .field(Gff::Field::newDword("Appearance_Type", 0))
                                .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                                .field(Gff::Field::newByte("BodyBag", 0xff))
                                .field(Gff::Field::newByte("PerceptionRange", 0xff))
                                .field(Gff::Field::newList("Equip_ItemList", {savedItem}))
                                .build();

    auto first = game.newCreature();
    first->deserialize(*detachedCreature, testDetachedIdentity());
    auto second = game.newCreature();
    EXPECT_NO_THROW(second->deserialize(*detachedCreature, testDetachedIdentity()));

    auto firstItem = first->getEquippedItem(InventorySlots::body);
    auto secondItem = second->getEquippedItem(InventorySlots::body);
    ASSERT_TRUE(firstItem);
    ASSERT_TRUE(secondItem);
    EXPECT_NE(218u, firstItem->id());
    EXPECT_NE(218u, secondItem->id());
    EXPECT_NE(firstItem->id(), secondItem->id());
    EXPECT_FALSE(game.getObjectById(218));
}


TEST(SavedRuntimeState, primary_health_publication_does_not_recover_unrelated_pc) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto makePlayer = [](uint32_t id, int16_t maxHitPoints, bool primary) {
        return Gff::Builder()
            .field(Gff::Field::newDword("ObjectId", id))
            .field(Gff::Field::newByte("IsPC", 1))
            .field(Gff::Field::newByte("Mod_IsPrimaryPlr", primary))
            .field(Gff::Field::newShort("MaxHitPoints", maxHitPoints))
            .field(Gff::Field::newShort("CurrentHitPoints", 0))
            .field(Gff::Field::newDword("Appearance_Type", 0))
            .field(Gff::Field::newWord("SoundSetFile", 0xffff))
            .field(Gff::Field::newByte("BodyBag", 0xff))
            .field(Gff::Field::newByte("PerceptionRange", 0xff))
            .build();
    };

    auto modulePlayer = makePlayer(0x7ffffffe, 20, false);
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newList("Mod_PlayerList", {modulePlayer}))
                   .build();
    auto pc = makePlayer(0x7fffffff, 36, true);
    auto availableNpc = Gff::Builder()
                            .field(Gff::Field::newByte("PT_NPC_AVAIL", 1))
                            .field(Gff::Field::newByte("PT_NPC_SELECT", 1))
                            .build();
    auto partyTable = Gff::Builder()
                          .field(Gff::Field::newInt("PT_CONTROLLED_NP", 0))
                          .field(Gff::Field::newByte("PT_NUM_MEMBERS", 0))
                          .field(Gff::Field::newList("PT_MEMBERS", {}))
                          .field(Gff::Field::newList(
                              "PT_AVAIL_NPCS", {availableNpc}))
                          .build();

    TestGameModule::publishPartyRuntimeState(game, *ifo, partyTable, pc);

    auto moduleRuntime = game.party().player();
    auto actual = game.party().actualPlayer();
    ASSERT_TRUE(moduleRuntime);
    ASSERT_TRUE(actual);
    EXPECT_NE(moduleRuntime, actual);
    EXPECT_EQ(0, moduleRuntime->currentHitPoints());
    EXPECT_EQ(0, actual->currentHitPoints());
    EXPECT_FALSE(actual->isDead());
}

TEST(CreatureVitality, primary_player_publication_preserves_saved_damage) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(
        static_cast<MockPortraits &>(engine.services().game.portraits),
        getTextureByAppearance(_))
        .Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    // The player character's maximum comes from its per-level hit dice.
    auto savedPlayer = vitalityCreatureRecord(
        30, 26, 36, 12, 3, {FeatType::Toughness}, true, {10, 10, 10});
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newList(
                       "Mod_PlayerList", {savedPlayer}))
                   .build();

    TestGameModule::publishPartyRuntimeState(
        game, *ifo, nullptr, nullptr);

    auto player = game.party().actualPlayer();
    ASSERT_TRUE(player);
    EXPECT_EQ(36, player->maxHitPoints());
    EXPECT_EQ(32, player->currentHitPoints());
    EXPECT_EQ(26, player->serializedCurrentHitPoints());
}
TEST(SavedRuntimeState, keeps_module_owned_items_authoritative_and_detached_inventory_local) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto savedLongsword = Gff::Builder()
                              .type(1u << InventorySlots::body)
                              .field(Gff::Field::newDword("ObjectId", 15))
                              .field(Gff::Field::newCExoString("Tag", "g_w_lngswrd01"))
                              .field(Gff::Field::newInt("BaseItem", 2))
                              .field(Gff::Field::newWord("StackSize", 2))
                              .field(Gff::Field::newList("PropertiesList", {}))
                              .build();
    auto savedPlayer = Gff::Builder()
                           .field(Gff::Field::newDword("ObjectId", 2147483646u))
                           .field(Gff::Field::newDword("Appearance_Type", 0))
                           .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                           .field(Gff::Field::newByte("BodyBag", 0xff))
                           .field(Gff::Field::newByte("PerceptionRange", 0xff))
                           .field(Gff::Field::newList("Equip_ItemList", {savedLongsword}))
                           .build();
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newList("Mod_PlayerList", {savedPlayer}))
                   .build();

    TestGameModule::publishPartyRuntimeState(game, *ifo, nullptr, nullptr);

    auto player = game.party().actualPlayer();
    ASSERT_TRUE(player);
    auto equipped = player->getEquippedItem(InventorySlots::body);
    ASSERT_TRUE(equipped);
    EXPECT_NE(15u, equipped->id());
    EXPECT_FALSE(game.getObjectById(15));
    EXPECT_EQ(equipped, game.getObjectBySavedId(15));

    auto inventory = Gff::Builder()
                         .field(Gff::Field::newList("ItemList", {savedLongsword}))
                         .build();
    TestGameModule::deserializeInventory(game, *inventory);

    ASSERT_EQ(1, player->items().size());
    auto carried = player->items().front();
    EXPECT_NE(15u, carried->id());
    EXPECT_NE(equipped->id(), carried->id());
    EXPECT_FALSE(game.getObjectById(15));
    EXPECT_EQ(equipped, game.getObjectBySavedId(15));

    auto savedWorldItem = Gff::Builder()
                              .field(Gff::Field::newDword("ObjectId", 15))
                              .build();
    EXPECT_THROW(game.newItem(*savedWorldItem, testModuleIdentity()), ValidationException);
}

namespace {

// KotOR II routine numbers, as the shipped scripts encode them.
constexpr int kRemoveHeartbeatRoutine = 866;
constexpr int kSetLocalBooleanRoutine = 680;

// An arbitrary local slot the heartbeat script writes to so the test can see
// how far the script got.
constexpr int kReachedEndFlag = 7;

std::map<std::string, int> &heartbeatDispatches() {
    static std::map<std::string, int> counts;
    return counts;
}

std::shared_ptr<TwoDA> makePlaceablesTable() {
    TwoDA::Builder builder;
    builder.columns({"modelname"});
    // No model is resolvable for this row, so appearance loading stops before
    // it needs a scene node.
    builder.row({"plc_footlker"});
    return std::shared_ptr<TwoDA>(builder.build());
}

// A placeable in the shape the game loads one: a UTP names its heartbeat in
// OnHeartbeat, not in the base object's ScriptHeartbeat field.
std::shared_ptr<Gff> makeHeartbeatPlaceableGff(
    std::string tag,
    std::string onHeartbeat,
    std::string onUsed = "") {

    auto builder = Gff::Builder();
    builder.field(Gff::Field::newCExoString("Tag", std::move(tag)));
    builder.field(Gff::Field::newDword("Appearance", 0));
    // A placeable with no hit points left is dead and runs no heartbeat.
    builder.field(Gff::Field::newShort("CurrentHP", 1));
    if (!onHeartbeat.empty()) {
        builder.field(Gff::Field::newResRef("OnHeartbeat", std::move(onHeartbeat)));
    }
    if (!onUsed.empty()) {
        builder.field(Gff::Field::newResRef("OnUsed", std::move(onUsed)));
    }
    return builder.build();
}

// The shape the shipped k_plc_tres* heartbeats use: do the one-off work, then
// hand OBJECT_SELF to RemoveHeartbeat. Arguments are pushed so that argument 0
// ends up on top of the stack.
std::shared_ptr<script::ScriptProgram> makeSelfRemovingHeartbeat(const std::string &resRef) {
    auto program = std::make_shared<script::ScriptProgram>(resRef);
    program->add(script::Instruction::newCONSTO(script::kObjectSelf));
    program->add(script::Instruction::newACTION(kRemoveHeartbeatRoutine, 1));
    // Executed after the removal, so a heartbeat that removes itself is still
    // seen through to the end.
    program->add(script::Instruction::newCONSTI(1));
    program->add(script::Instruction::newCONSTI(kReachedEndFlag));
    program->add(script::Instruction::newCONSTO(script::kObjectSelf));
    program->add(script::Instruction::newACTION(kSetLocalBooleanRoutine, 3));
    program->add(script::Instruction(script::InstructionType::RETN));
    return program;
}

// A heartbeat that does nothing, for the objects a test only needs to keep
// ticking.
std::shared_ptr<script::ScriptProgram> makeInertScript(const std::string &resRef) {
    auto program = std::make_shared<script::ScriptProgram>(resRef);
    program->add(script::Instruction(script::InstructionType::RETN));
    return program;
}

// Serve a program for resRef and count how many times it is dispatched. Area
// heartbeat dispatch fetches the program once per run, which is what makes the
// fetch count the dispatch count.
void serveScript(
    TestEngine &engine,
    const std::string &resRef,
    std::shared_ptr<script::ScriptProgram> program) {

    heartbeatDispatches()[resRef] = 0;
    EXPECT_CALL(engine.resourceModule().scripts(), get(resRef))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([program](const std::string &key) {
            ++heartbeatDispatches()[key];
            return program;
        }));
}

int dispatchesOf(const std::string &resRef) {
    return heartbeatDispatches()[resRef];
}

struct HeartbeatFixture {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game {GameID::TSL, "", engine.options(), engine.services(), console};
    std::shared_ptr<Area> area;

    HeartbeatFixture() {
        testSceneGraph(engine);
        EXPECT_CALL(engine.resourceModule().twoDas(), get("placeables"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makePlaceablesTable()));
        // Appearance loading looks the model up and stops when there is none;
        // these tests never need a scene node.
        EXPECT_CALL(engine.resourceModule().models(), get("plc_footlker"))
            .Times(AnyNumber());
        // Heartbeat dispatch runs scripts through the game's own script runner.
        game.initLocalServices();
        area = game.newArea();
        TestGameModule::setActiveModuleArea(game, area);
    }

    std::shared_ptr<Placeable> addPlaceable(
        std::string tag,
        std::string onHeartbeat,
        std::string onUsed = "") {

        auto placeable = game.newPlaceable();
        placeable->deserialize(*makeHeartbeatPlaceableGff(
            std::move(tag), std::move(onHeartbeat), std::move(onUsed)),
            SerializedIdentityContext::templateResource());
        area->add(placeable);
        return placeable;
    }

    // Advance the area far enough to cross one heartbeat interval.
    void tickHeartbeat(int times = 1) {
        for (int i = 0; i < times; ++i) {
            area->update(kHeartbeatInterval);
        }
    }
};

} // namespace

// A container broken open: in K1 it becomes plot and unlocked and opens for the
// party leader a second later, however far away the leader stands.
namespace {

std::shared_ptr<Gff> makeLockedContainerGff() {
    return Gff::Builder()
        .field(Gff::Field::newCExoString("Tag", "crate"))
        .field(Gff::Field::newDword("Appearance", 0))
        .field(Gff::Field::newByte("HasInventory", 1))
        .field(Gff::Field::newByte("Locked", 1))
        .field(Gff::Field::newShort("HP", 5))
        .field(Gff::Field::newShort("CurrentHP", 5))
        .build();
}

void addLeader(Game &game, Area &area, const glm::vec3 &position) {
    auto leader = game.newCreature();
    leader->setPosition(position);
    leader->setCurrentHitPoints(10);
    area.add(leader);
    game.party().addMember(kNpcPlayer, leader);
    game.party().setPlayer(leader);
}

struct BrokenContainerFixture {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game;
    std::shared_ptr<Area> area;

    explicit BrokenContainerFixture(GameID id) :
        game(id, "", engine.options(), engine.services(), console) {
        testSceneGraph(engine);
        EXPECT_CALL(engine.resourceModule().twoDas(), get("placeables"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makePlaceablesTable()));
        EXPECT_CALL(engine.resourceModule().models(), get("plc_footlker"))
            .Times(AnyNumber());
        game.initLocalServices();
        area = game.newArea();
        TestGameModule::setActiveModuleArea(game, area);
    }

    std::shared_ptr<Placeable> addContainer() {
        auto placeable = game.newPlaceable();
        placeable->deserialize(*makeLockedContainerGff(), SerializedIdentityContext::templateResource());
        area->add(placeable);
        return placeable;
    }
};

} // namespace

// T4: rewritten on upstream's Placeable::applyDamageEffect: the container stays
// broken (plot, unlocked) rather than destroyed, and opening is a queued
// OpenObject event for the leader a second later; TSL queues it only for a
// leader within reach.
TEST(BrokenContainer, k1_opens_for_a_distant_leader_after_a_second) {
    BrokenContainerFixture fixture(GameID::KotOR);
    addLeader(fixture.game, *fixture.area, glm::vec3(100.0f, 0.0f, 0.0f));
    auto crate = fixture.addContainer();
    ASSERT_TRUE(crate->isLocked());

    crate->damage(std::numeric_limits<int>::max(), nullptr);

    EXPECT_TRUE(crate->plotFlag());
    EXPECT_FALSE(crate->isLocked());
    const auto events = fixture.game.module()->saveEventSnapshot();
    const auto open = std::find_if(events.begin(), events.end(), [&](const SavedEventRecord &event) {
        return event.eventId == static_cast<uint32_t>(SavedEventType::OpenObject);
    });
    ASSERT_NE(events.end(), open);
    EXPECT_EQ(crate->id(), open->object.id);
    EXPECT_EQ(fixture.game.party().getLeader()->id(), open->caller.id);
}

TEST(BrokenContainer, tsl_container_breaks_open_but_waits_for_a_leader_within_reach) {
    BrokenContainerFixture fixture(GameID::TSL);
    addLeader(fixture.game, *fixture.area, glm::vec3(100.0f, 0.0f, 0.0f));
    auto crate = fixture.addContainer();

    crate->damage(std::numeric_limits<int>::max(), nullptr);

    EXPECT_TRUE(crate->plotFlag());
    EXPECT_FALSE(crate->isLocked());
    const auto events = fixture.game.module()->saveEventSnapshot();
    EXPECT_TRUE(std::none_of(events.begin(), events.end(), [](const SavedEventRecord &event) {
        return event.eventId == static_cast<uint32_t>(SavedEventType::OpenObject);
    }));
}

// A. The shipped pattern: a placeable's heartbeat removes its own heartbeat
// script. It runs once, and the area's heartbeat cadence never runs it again,
// however long the object stays around.
TEST(RemoveHeartbeat, should_stop_further_heartbeats_on_the_object_that_removed_its_own) {
    HeartbeatFixture fixture;
    serveScript(fixture.engine, "k_plc_treasure", makeSelfRemovingHeartbeat("k_plc_treasure"));
    auto placeable = fixture.addPlaceable("treasure", "k_plc_treasure");
    ASSERT_EQ("k_plc_treasure", placeable->getOnHeartbeat());

    fixture.tickHeartbeat();

    // It ran, and it ran all the way through: the routine after RemoveHeartbeat
    // still took effect, so removal does not abort the heartbeat in progress.
    EXPECT_EQ(1, dispatchesOf("k_plc_treasure"));
    EXPECT_TRUE(placeable->getLocalBoolean(kReachedEndFlag));

    // The slot is empty, which is what takes the object out of dispatch.
    EXPECT_TRUE(placeable->getOnHeartbeat().empty());

    // Removal holds for the rest of the object's life, not just one interval.
    fixture.tickHeartbeat(5);

    EXPECT_EQ(1, dispatchesOf("k_plc_treasure"));
}

// B. Only the heartbeat slot is cleared. The same object's other event scripts
// are untouched and still dispatch - shipped treasure placeables carry OnUsed,
// OnOpen and OnMeleeAttacked scripts alongside the heartbeat they remove.
TEST(RemoveHeartbeat, should_leave_the_other_event_scripts_on_the_object_alone) {
    HeartbeatFixture fixture;
    serveScript(fixture.engine, "k_plc_hb", makeSelfRemovingHeartbeat("k_plc_hb"));
    serveScript(fixture.engine, "k_plc_used", makeInertScript("k_plc_used"));
    auto placeable = fixture.addPlaceable("treasure", "k_plc_hb", "k_plc_used");

    fixture.tickHeartbeat();
    ASSERT_TRUE(placeable->getOnHeartbeat().empty());

    placeable->runOnUsed(nullptr);

    EXPECT_EQ(1, dispatchesOf("k_plc_used"));
}

// C. Removal is per object. A second placeable running the very same heartbeat
// script keeps being dispatched after the first one removes its own.
TEST(RemoveHeartbeat, should_not_disturb_the_heartbeat_of_another_object) {
    HeartbeatFixture fixture;
    serveScript(fixture.engine, "k_plc_selfrem", makeSelfRemovingHeartbeat("k_plc_selfrem"));
    serveScript(fixture.engine, "k_plc_keeps", makeInertScript("k_plc_keeps"));
    auto remover = fixture.addPlaceable("remover", "k_plc_selfrem");
    auto bystander = fixture.addPlaceable("bystander", "k_plc_keeps");

    fixture.tickHeartbeat(3);

    EXPECT_EQ(1, dispatchesOf("k_plc_selfrem"));
    EXPECT_TRUE(remover->getOnHeartbeat().empty());

    // The bystander ran its heartbeat and still has its script. World time
    // stands still here, so only the first, unstamped run happens.
    EXPECT_EQ(1, dispatchesOf("k_plc_keeps"));
    EXPECT_EQ("k_plc_keeps", bystander->getOnHeartbeat());
}

// D. Routine 866 is registered for KotOR II and tolerates an object that has no
// heartbeat script to begin with.
TEST(RemoveHeartbeat, routine_866_is_a_no_op_on_an_object_without_a_heartbeat) {
    HeartbeatFixture fixture;
    Routines routines(GameID::TSL, &fixture.game, &fixture.engine.services());
    routines.init();
    script::Routine &routine = routines.get(kRemoveHeartbeatRoutine);
    ASSERT_EQ("RemoveHeartbeat", routine.name());

    auto placeable = fixture.addPlaceable("plain", "");
    ASSERT_TRUE(placeable->getOnHeartbeat().empty());

    script::ExecutionContext ctx;
    auto result = routine.invoke({script::Variable::ofObject(placeable->id())}, ctx);

    EXPECT_EQ(script::VariableType::Void, result.type);
    EXPECT_TRUE(placeable->getOnHeartbeat().empty());
}

// E. The routine belongs to KotOR II only - it is absent from the KotOR I
// nwscript, and its table stops short of 866 entirely.
TEST(RemoveHeartbeat, is_not_registered_for_kotor_one) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    Routines k1(GameID::KotOR, &game, &engine.services());
    k1.init();
    EXPECT_THROW(k1.get(kRemoveHeartbeatRoutine), std::out_of_range);

    Routines k2(GameID::TSL, &game, &engine.services());
    k2.init();
    EXPECT_EQ("RemoveHeartbeat", k2.get(kRemoveHeartbeatRoutine).name());
}


namespace {

// Door action routine numbers, registered for both games.
constexpr int kActionOpenDoor = 43;
constexpr int kActionCloseDoor = 44;

// Invoke a door action routine the way a script does: by number, with the
// caller the engine would have supplied.
script::Variable invokeDoorRoutine(
    Routines &routines,
    int routine,
    const std::shared_ptr<Object> &caller,
    const std::shared_ptr<Object> &target) {

    script::ExecutionContext ctx;
    ctx.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(caller->id()));
    return routines.get(routine).invoke({script::Variable::ofObject(target->id())}, ctx);
}

struct DoorTargetFixture {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game {GameID::KotOR, "", engine.options(), engine.services(), console};
    Routines routines {GameID::KotOR, &game, &engine.services()};

    DoorTargetFixture() {
        testSceneGraph(engine);
        routines.init();
    }
};

} // namespace

// A non-door target is rejected by argument validation, so nothing is queued on
// the caller. ActionCloseDoor takes a generic object in nwscript, so a script
// can name anything at all here.
TEST(CloseDoorTarget, should_reject_a_non_door_target) {
    DoorTargetFixture fixture;
    auto caller = makeMovingCreature(fixture.game, fixture.engine);
    auto notADoor = fixture.game.newPlaceable();

    auto result = invokeDoorRoutine(fixture.routines, kActionCloseDoor, caller, notADoor);

    EXPECT_EQ(script::VariableType::Void, result.type);
    EXPECT_TRUE(caller->actions().empty());
}

// The same rejection for a caller that is not a creature. Without validation
// this is the path that skipped the approach and went straight to closing the
// target, so it has to be covered separately from the creature case.
TEST(CloseDoorTarget, should_reject_a_non_door_target_for_a_non_creature_caller) {
    DoorTargetFixture fixture;
    auto caller = fixture.game.newPlaceable();
    auto notADoor = fixture.game.newPlaceable();

    invokeDoorRoutine(fixture.routines, kActionCloseDoor, caller, notADoor);

    EXPECT_TRUE(caller->actions().empty());
}

// A real door is queued and closed as before.
TEST(CloseDoorTarget, should_close_a_door_the_actor_has_reached) {
    DoorTargetFixture fixture;
    auto door = makePlainDoor(fixture.game, fixture.engine);
    auto caller = makeMovingCreature(fixture.game, fixture.engine);
    // Use range is measured only between objects in the same area.
    auto area = fixture.game.newArea();
    area->add(door);
    area->add(caller);
    door->open();
    ASSERT_TRUE(door->isOpen());

    invokeDoorRoutine(fixture.routines, kActionCloseDoor, caller, door);
    ASSERT_EQ(1u, caller->actions().size());
    auto action = caller->actions().front();

    action->execute(action, *caller, 1.0f);

    EXPECT_TRUE(action->isCompleted());
    EXPECT_FALSE(door->isOpen());
    EXPECT_EQ(DoorState::Closed, door->state());
}

// Out of range the action stays in progress and the door is left alone, which
// is what separates an honored action from a dropped one.
TEST(CloseDoorTarget, should_keep_approaching_a_door_that_is_out_of_reach) {
    DoorTargetFixture fixture;
    auto door = makePlainDoor(fixture.game, fixture.engine, /*locked=*/false, /*onOpen=*/"",
                              glm::vec3(50.0f, 0.0f, 0.0f));
    auto caller = makeMovingCreature(fixture.game, fixture.engine);
    // Use range is measured only between objects in the same area.
    auto area = fixture.game.newArea();
    area->add(door);
    area->add(caller);
    caller->setMovementRestricted(true);
    door->open();

    invokeDoorRoutine(fixture.routines, kActionCloseDoor, caller, door);
    ASSERT_EQ(1u, caller->actions().size());
    auto action = caller->actions().front();

    action->execute(action, *caller, 1.0f);

    EXPECT_FALSE(action->isCompleted());
    EXPECT_TRUE(door->isOpen());
}

// Both door routines apply the same validation to the same bad target.
TEST(CloseDoorTarget, opens_and_closes_reject_a_non_door_target_alike) {
    DoorTargetFixture fixture;
    auto caller = makeMovingCreature(fixture.game, fixture.engine);
    auto notADoor = fixture.game.newPlaceable();

    invokeDoorRoutine(fixture.routines, kActionOpenDoor, caller, notADoor);
    EXPECT_TRUE(caller->actions().empty());

    invokeDoorRoutine(fixture.routines, kActionCloseDoor, caller, notADoor);
    EXPECT_TRUE(caller->actions().empty());
}


void reone::game::TestGameModule::stopMovement(Game &game) {
    game.stopMovement();
}

void reone::game::TestGameModule::loadModulePlayer(Module &module) {
    module.loadPlayer();
}

namespace {

// A module with the area, cameras and player a loaded one has, which is what
// the movement stop actually reaches.
struct StopMovementFixture {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game;

    explicit StopMovementFixture(GameID gameId = GameID::KotOR) :
        game(gameId, "", engine.options(), engine.services(), console) {
        testSceneGraph(engine);
        // The tables are read at start-up; the others are missing.
        EXPECT_CALL(engine.resourceModule().twoDas(),
                    get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                              "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                              "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                              "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                              "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                              "aiscripts", "dialoganimations", "animations", "encdifficulty")))
            .Times(AnyNumber());
        // Every creature update searches for mines with its Awareness rank and
        // regenerates; trigger trap data is read where present.
        ON_CALL(static_cast<MockSkills &>(engine.services().game.skills), get(_))
            .WillByDefault(Return(nullptr));
        EXPECT_CALL(engine.resourceModule().twoDas(), get("regeneration"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
        engine.initCombatTables();
        EXPECT_CALL(engine.resourceModule().twoDas(), get("traps")).Times(AnyNumber());
        // Finishing a conversation runs each area creature's end-dialogue
        // script, which these creatures leave empty.
        EXPECT_CALL(engine.resourceModule().scripts(), get("")).Times(AnyNumber());
    }

    std::shared_ptr<Creature> bringUpModule() {
        auto area = game.newArea();
        area->initCameras(glm::vec3(0.0f), 0.0f);
        TestGameModule::setActiveModuleArea(game, area);
        TestGameModule::loadModulePlayer(*game.module());

        auto leader = makeMovingCreature(game, engine);
        // This navigation-only template omits vitality. Keep this fixture alive
        // when exercising the real Object::update/action path.
        leader->setMaxHitPoints(10);
        leader->setCurrentHitPoints(10);
        game.party().addMember(kNpcPlayer, leader);
        game.party().setPlayer(leader);
        area->add(leader);
        return leader;
    }
};

} // namespace

TEST(GlobalFadeArrival, module_update_settles_readiness_once_after_initial_occupancy) {
    StopMovementFixture fixture;
    fixture.bringUpModule();
    auto &game = fixture.game;
    TestGameModule::prepareFadeArrival(game);
    game.globalFade().request(GlobalFade::Direction::In, 3, 1.5f, {}, GlobalFade::Source::Script);
    game.openInGame();
    game.update(.1f);
    EXPECT_FALSE(game.globalFade().arrivalPending());
    game.update(.9f);
    EXPECT_NEAR(.5f, game.globalFade().opacity(), 1e-6f);
    game.globalFade().request(GlobalFade::Direction::Out);
    game.update(1);
    EXPECT_FLOAT_EQ(1, game.globalFade().opacity());
}

TEST(GlobalFadeArrival, first_occupancy_admits_dialogue_before_default_reveal) {
    StopMovementFixture fixture;
    auto leader = fixture.bringUpModule();
    auto &game = fixture.game;
    game.initLocalServices();
    auto trigger = game.newTrigger();
    trigger->deserialize(*makeEnterTriggerGff("fade_occupancy"), SerializedIdentityContext::templateResource());
    game.module()->area()->add(trigger);
    auto action = game.newAction<StartConversationAction>(nullptr, "missing");
    EXPECT_CALL(fixture.engine.resourceModule().scripts(), get("fade_occupancy"))
        .WillOnce(Invoke([&](const std::string &) {
            leader->addAction(action);
            return makeInertScript("fade_occupancy");
        }));
    TestGameModule::prepareFadeArrival(game);
    game.openInGame();
    game.update(.1f);
    EXPECT_TRUE(trigger->isTenant(leader));
    EXPECT_FALSE(game.globalFade().arrivalPending());
    EXPECT_TRUE(game.globalFade().dialogPending());
    EXPECT_TRUE(game.globalFade().heldForDialog());
    EXPECT_FLOAT_EQ(1, game.globalFade().opacity());
    game.update(.1f); // current failed action consumes H on the next object tick
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_FLOAT_EQ(.9f, game.globalFade().opacity());
    game.update(1);
    EXPECT_FLOAT_EQ(0, game.globalFade().opacity());
}

TEST(GlobalFadeArrival, replacement_during_occupancy_cannot_settle_the_new_module) {
    StopMovementFixture fixture;
    fixture.bringUpModule();
    auto &game = fixture.game;
    game.initLocalServices();
    auto trigger = game.newTrigger();
    trigger->deserialize(*makeEnterTriggerGff("fade_replace"), SerializedIdentityContext::templateResource());
    game.module()->area()->add(trigger);
    EXPECT_CALL(fixture.engine.resourceModule().scripts(), get("fade_replace"))
        .WillOnce(Invoke([&](const std::string &) {
            fixture.bringUpModule();
            TestGameModule::prepareFadeArrival(game);
            return makeInertScript("fade_replace");
        }));
    TestGameModule::prepareFadeArrival(game);
    game.openInGame();
    game.update(.1f);
    EXPECT_TRUE(game.globalFade().arrivalPending());
    EXPECT_FLOAT_EQ(1, game.globalFade().opacity());
    game.update(.1f);
    EXPECT_FALSE(game.globalFade().arrivalPending());
    game.update(1.5f);
    EXPECT_FLOAT_EQ(0, game.globalFade().opacity());
}

namespace {

// Keep the real Game -> action -> Conversation entry/reply path. Only GUI
// controls and camera presentation are replaced, as in the conversation tests.
class AdmissionDialogGUI : public DialogGUI {
public:
    AdmissionDialogGUI(Game &game, ServicesView &services) : DialogGUI(game, services) {
        _gui = std::make_shared<NiceMock<gui::MockGUI>>();
    }

    void update(float dt) override { Conversation::update(dt); }
    // The replies are listed when the entry ends.
    void chooseReply() {
        endCurrentEntry();
        pickReply(0);
    }
    int entries {0};

private:
    void onStart() override {}
    void onFinish() override {}
    void onLoadEntry() override { ++entries; }
    void onEntryEnded() override {}
    void setMessage(std::string) override {}
    void setReplyLines(std::vector<std::string>) override {}
};

class GlobalFadeAdmission : public TestWithParam<GameID> {
protected:
    void SetUp() override {
        fixture = std::make_unique<StopMovementFixture>(GetParam());
        leader = fixture->bringUpModule();
        auto &game = fixture->game;
        game.initLocalServices();
        TestGameModule::letConversationsSpeak(game);
        auto gui = std::make_unique<AdmissionDialogGUI>(game, fixture->engine.services());
        conversation = gui.get();
        TestGameModule::setDialogGUI(game, std::move(gui));
        dialog = std::make_shared<resource::Dialog>();
        dialog->resRef = "fade_admission";
        Dialog::EntryReplyLink link;
        link.index = 0;
        dialog->startEntries.push_back(link);
        dialog->entries.resize(1);
        dialog->entries[0].text = "A valid conversation";
        dialog->entries[0].delay = 100;
        // Two replies, so the conversation opens instead of barking a one-liner.
        dialog->entries[0].replies.push_back(link);
        dialog->entries[0].replies.push_back(link);
        dialog->replies.resize(1);
        dialog->replies[0].text = "Finish";
        // A conversation of another type is never a one-liner, so the reply is picked.
        dialog->conversationType = static_cast<ConversationType>(2);
        EXPECT_CALL(fixture->engine.resourceModule().gffs(), get("fade_admission", ResType::Dlg))
            .Times(AnyNumber()).WillRepeatedly(Return(Gff::Builder().build()));
        EXPECT_CALL(static_cast<resource::MockDialogs &>(fixture->engine.services().resource.dialogs), get("fade_admission"))
            .Times(AnyNumber()).WillRepeatedly(Return(dialog));
        // The one asked to talk answers through its conversation script,
        // which begins the conversation: BeginConversation("", OBJECT_INVALID).
        auto answer = std::make_shared<script::ScriptProgram>("k_hen_dialogue01");
        answer->add(script::Instruction::newCONSTO(script::kObjectInvalid));
        answer->add(script::Instruction::newCONSTS(""));
        answer->add(script::Instruction::newACTION(255, 2));
        answer->add(script::Instruction(script::InstructionType::RETN));
        EXPECT_CALL(fixture->engine.resourceModule().scripts(), get("k_hen_dialogue01"))
            .Times(AnyNumber()).WillRepeatedly(Return(answer));
        // Each of the two shows its pause as the conversation begins.
        EXPECT_CALL(static_cast<MockAnimations &>(fixture->engine.services().game.animations), isDialogAnimation(_))
            .Times(AnyNumber());
        game.openInGame();
        game.globalFade().request(GlobalFade::Direction::Out);
        game.globalFade().holdForDialog();
        if (game.isTSL()) {
            game.globalFade().lockUntilScript();
        }
    }

    std::shared_ptr<StartConversationAction> queue(const std::shared_ptr<Creature> &actor) {
        auto action = fixture->game.newAction<StartConversationAction>(
            leader, "fade_admission", false, ConversationType::Cinematic, true);
        actor->addAction(action);
        return action;
    }

    std::unique_ptr<StopMovementFixture> fixture;
    std::shared_ptr<Creature> leader;
    std::shared_ptr<resource::Dialog> dialog;
    AdmissionDialogGUI *conversation {nullptr};
};

INSTANTIATE_TEST_SUITE_P(BothGames, GlobalFadeAdmission,
                        Values(GameID::KotOR, GameID::TSL));

} // namespace

TEST_P(GlobalFadeAdmission, destruction_retires_admission_while_storage_is_retained) {
    auto &game = fixture->game;
    auto area = game.module()->area();
    auto actor = makeMovingCreature(game, fixture->engine);
    area->add(actor);
    auto action = queue(actor);
    ASSERT_TRUE(game.globalFade().dialogPending());
    ASSERT_TRUE(game.globalFade().heldForDialog());
    ASSERT_FLOAT_EQ(1, game.globalFade().opacity());

    area->destroyObject(*actor);
    game.update(.1f); // destruction drains before any actor action executes
    ASSERT_FALSE(game.getObjectById(actor->id()));
    EXPECT_FALSE(actor->isRuntimeLive());
    EXPECT_EQ(area->objects().end(), std::find(area->objects().begin(), area->objects().end(), actor));
    EXPECT_TRUE(action->isCancelled());
    // Storage can still retain the cancelled action; lifetime is logical.
    EXPECT_EQ(action, actor->getCurrentAction());
    EXPECT_EQ(0, conversation->entries);
    EXPECT_FALSE(game.globalFade().dialogPending());
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_EQ(game.isTSL(), game.globalFade().locked());
    EXPECT_FLOAT_EQ(game.isTSL() ? 1 : .9f, game.globalFade().opacity());
    game.update(1);
    EXPECT_FLOAT_EQ(game.isTSL() ? 1 : 0, game.globalFade().opacity());

    auto replacement = queue(leader);
    game.update(.1f);
    EXPECT_FALSE(replacement->isCancelled());
    ASSERT_EQ(1, conversation->entries);
    EXPECT_TRUE(game.isConversationActive());
    EXPECT_TRUE(leader->isInConversation());
    // A rejected locked reveal is not replayed by the subsequent conversation.
    EXPECT_FLOAT_EQ(game.isTSL() ? 1 : 0, game.globalFade().opacity());
    game.globalFade().request(GlobalFade::Direction::In, 0, 1, {}, GlobalFade::Source::Script);
    game.update(1);
    EXPECT_FALSE(game.globalFade().locked());
    EXPECT_FLOAT_EQ(0, game.globalFade().opacity());
    conversation->chooseReply();
    EXPECT_FALSE(game.isConversationActive());
    EXPECT_FALSE(game.globalFade().dialogPending());
}

TEST_P(GlobalFadeAdmission, stale_destruction_and_cancellation_preserve_replacement_hold) {
    auto &game = fixture->game;
    auto area = game.module()->area();
    auto actor = makeMovingCreature(game, fixture->engine);
    area->add(actor);
    auto stale = queue(actor);
    dialog->entries[0].script = "fade_new_hold";
    EXPECT_CALL(fixture->engine.resourceModule().scripts(), get("fade_new_hold"))
        .WillOnce(Invoke([&](const std::string &) {
            game.globalFade().holdForDialog();
            game.globalFade().request(GlobalFade::Direction::Out);
            return makeInertScript("fade_new_hold");
        }));
    // Same DLG resource, new accepted session; its entry establishes a new H.
    game.startDialog(leader, "fade_admission");
    ASSERT_EQ(1, conversation->entries);
    area->destroyObject(*actor);
    game.update(.1f);
    EXPECT_TRUE(stale->isCancelled());
    stale->cancel(stale, *actor); // a late duplicate callback also cannot consume H
    EXPECT_TRUE(game.globalFade().heldForDialog());
    EXPECT_TRUE(game.globalFade().dialogPending());
    EXPECT_FLOAT_EQ(1, game.globalFade().opacity());
    EXPECT_EQ(game.isTSL(), game.globalFade().locked());
    conversation->chooseReply();
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_FALSE(game.globalFade().dialogPending());
    EXPECT_FLOAT_EQ(game.isTSL() ? 1 : .9f, game.globalFade().opacity());
}

TEST_P(GlobalFadeAdmission, same_area_party_reposition_preserves_queued_conversation) {
    auto &game = fixture->game;
    auto area = game.module()->area();
    auto action = queue(leader);
    area->repositionParty(leader->position(), leader->getFacing());
    ASSERT_EQ(leader, game.getObjectById(leader->id()));
    ASSERT_EQ(action, leader->getCurrentAction());
    EXPECT_FALSE(action->isCancelled());
    EXPECT_TRUE(game.globalFade().heldForDialog());
    EXPECT_TRUE(game.globalFade().dialogPending());
    EXPECT_FLOAT_EQ(1, game.globalFade().opacity());
    EXPECT_EQ(0, conversation->entries);

    game.update(.1f);
    EXPECT_FALSE(action->isCancelled());
    EXPECT_TRUE(action->isCompleted());
    ASSERT_EQ(1, conversation->entries);
    EXPECT_TRUE(game.isConversationActive());
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_EQ(game.isTSL(), game.globalFade().locked());
    EXPECT_FLOAT_EQ(game.isTSL() ? 1 : .9f, game.globalFade().opacity());
    conversation->chooseReply();
    EXPECT_FALSE(game.globalFade().dialogPending());
}

TEST_P(GlobalFadeAdmission, direct_runtime_retirement_releases_only_the_old_admission) {
    auto &game = fixture->game;
    auto actor = makeMovingCreature(game, fixture->engine);
    auto action = queue(actor);
    game.destroyRuntimeObjectGraph(actor);
    ASSERT_FALSE(actor->isRuntimeLive());
    EXPECT_TRUE(action->isCancelled());
    EXPECT_FALSE(game.globalFade().dialogPending());
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_EQ(game.isTSL(), game.globalFade().locked());

    game.globalFade().holdForDialog();
    auto replacement = queue(leader);
    game.destroyRuntimeObjectGraph(actor); // repeated stale retirement
    action->cancel(action, *actor);
    EXPECT_TRUE(game.globalFade().heldForDialog());
    EXPECT_TRUE(game.globalFade().dialogPending());
    EXPECT_FALSE(replacement->isCancelled());
    game.update(.1f);
    EXPECT_EQ(1, conversation->entries);
    EXPECT_FALSE(game.globalFade().heldForDialog());
}

TEST_P(GlobalFadeAdmission, area_retirement_discards_admission_without_waiting_for_storage) {
    auto &game = fixture->game;
    auto action = queue(leader);
    game.module()->area()->retirePartyMemberAreaRuntime(leader);
    EXPECT_TRUE(leader->isRuntimeLive());
    EXPECT_TRUE(action->isCancelled());
    EXPECT_TRUE(leader->actions().empty());
    EXPECT_FALSE(game.globalFade().dialogPending());
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_EQ(game.isTSL(), game.globalFade().locked());
}

// An NPC's ActionStartConversation stops the listener (retail ClearAllActions,
// K2's bDontClearAllActions defaulting to FALSE): a walk the PC had queued
// does not carry it on through the conversation. tar_m04aa: the PC walked on
// into tar04_killsith, which destroyed the paused tar04_sithpatrol speaker.
// sync-1108: retired GlobalFadeAdmission.npc_conversation_start_clears_the_listeners_queued_walk: upstream (#383) clears the party leader's actions when
// ActionStartConversation is called (the tar_m04aa walk), and the action hands the start to the partner's script.

// K2 lets a script opt out with bDontClearAllActions: the listener keeps its walk.
// sync-1108: retired GlobalFadeAdmission.dont_clear_all_actions_keeps_the_listeners_queued_walk: upstream (#383) clears the party leader's actions when
// ActionStartConversation is called (the tar_m04aa walk), and the action hands the start to the partner's script.

// Between resetting the game and the destination module coming up there is no
// module to stop anything on. Nothing is halted because nothing is moving, and
// no state is conjured to stand in for the absent module.
TEST(StopMovement, should_do_nothing_without_a_module) {
    StopMovementFixture fixture;
    ASSERT_FALSE(fixture.game.module());

    TestGameModule::stopMovement(fixture.game);

    EXPECT_FALSE(fixture.game.module());
    EXPECT_TRUE(fixture.game.party().isEmpty());
}

// With a module the player is still halted, which is the whole point of the
// call: a player holding a movement key is left standing.
TEST(StopMovement, should_halt_the_player_with_a_module) {
    StopMovementFixture fixture;
    fixture.bringUpModule();
    Player &player = fixture.game.module()->player();

    ASSERT_TRUE(player.handle(input::Event::newKeyDown(
        input::KeyEvent(true, input::KeyCode::W, 0, false))));
    ASSERT_TRUE(player.isMovementRequested());

    TestGameModule::stopMovement(fixture.game);

    EXPECT_FALSE(player.isMovementRequested());
}

namespace {

// A flat 20 m square the pathfinder can route across. The shared test scene
// graph reports flat ground at z = 0 and no obstructions, so a creature
// following a path here really walks.
void addFlatPathfinderFloor(Area &area) {
    Pathfinder &pf = area.pathfinder();
    pf.uni.vertices = {
        {-10.0f, -10.0f, 0.0f},
        {-10.0f, 10.0f, 0.0f},
        {10.0f, 10.0f, 0.0f},
        {10.0f, -10.0f, 0.0f},
    };
    Uniface first {};
    first.vertices[0] = 0;
    first.vertices[1] = 1;
    first.vertices[2] = 2;
    Uniface second {};
    second.vertices[0] = 0;
    second.vertices[1] = 2;
    second.vertices[2] = 3;
    for (Uniface *face : {&first, &second}) {
        for (uint32_t i = 0; i < 3; ++i) {
            face->adjecent[i] = UINT32_MAX;
        }
        face->centroid = (pf.uni.vertices[face->vertices[0]] +
                          pf.uni.vertices[face->vertices[1]] +
                          pf.uni.vertices[face->vertices[2]]) /
                         3.0f;
    }
    pf.uni.faces = {first, second};
    pf.uni.rooms = {{0, 2, {-10.1f, -10.1f, -0.1f}, {10.1f, 10.1f, 0.1f}}};
    uniwalkFinalize(pf.uni);
    pf.paths.resize(4);
}

struct HarnessCommandFixture {
    TestEngine &engine;
    StubConsole console;
    Game game;
    std::shared_ptr<Area> area;
    std::shared_ptr<Creature> leader;

    HarnessCommandFixture() :
        engine(testEngine()),
        game(GameID::KotOR, "", engine.options(), engine.services(), console) {

        game.initLocalServices();
        testSceneGraph(engine);
        area = game.newArea();
        TestGameModule::setActiveModuleArea(game, area);
        addFlatPathfinderFloor(*area);

        leader = makeMovingCreature(game, engine);
        leader->setTag("harness_leader");
        leader->setPosition(glm::vec3(0.0f));
        area->add(leader);
        game.party().addMember(kNpcPlayer, leader);
        game.party().setPlayer(leader);

        TestGameModule::initConsole(game);
    }

    // One engine frame as far as the action queue and the scripted-command
    // runner are concerned: run the front action, then poll the blocker.
    bool frame(float dt = 0.1f) {
        if (auto action = leader->getCurrentAction(); action && !action->isCompleted()) {
            action->execute(action, *leader, dt);
        }
        return game.pollCommandBlocker();
    }
};

} // namespace

void reone::game::TestGameModule::addFlatPathfinderFloor(Area &area) {
    ::addFlatPathfinderFloor(area);
}

TEST(HarnessMoveTo, queues_pathfinder_movement_on_the_leader_and_walks_there) {
    HarnessCommandFixture fixture;

    fixture.console.execute("moveto", {"4", "3"});

    ASSERT_EQ(1u, fixture.leader->actions().size());
    auto move = dyn_cast<MoveToLocationAction>(fixture.leader->actions().front());
    ASSERT_TRUE(move);
    EXPECT_TRUE(move->isRun());
    EXPECT_FALSE(move->isForced());
    // z was omitted, so it comes from the walkmesh under (4, 3).
    EXPECT_NEAR(4.0f, move->destination()->position().x, 1e-4f);
    EXPECT_NEAR(3.0f, move->destination()->position().y, 1e-4f);
    EXPECT_NEAR(0.0f, move->destination()->position().z, 1e-4f);
    ASSERT_EQ(1u, fixture.console.lines.size());
    EXPECT_THAT(fixture.console.lines[0], HasSubstr("moveto queued id="));
    EXPECT_THAT(fixture.console.lines[0], HasSubstr("to=[4.00, 3.00, 0.00]"));
    EXPECT_THAT(fixture.console.lines[0], HasSubstr("z=uniwalk")); // upstream's walkmesh is the uniwalk

    // It walks, a frame at a time, rather than teleporting.
    fixture.frame();
    float firstStep = glm::length(glm::vec2(fixture.leader->position()));
    EXPECT_GT(firstStep, 0.0f);
    EXPECT_LT(firstStep, 1.0f);

    fixture.console.execute("waitidle", {"maxframes=200"});
    ASSERT_TRUE(fixture.game.hasCommandBlocker());
    int frames = 0;
    while (fixture.frame() && frames < 500) {
        ++frames;
    }
    EXPECT_FALSE(fixture.game.hasCommandBlocker());
    // waitidle itself prints nothing; idlestatus reports the outcome.
    ASSERT_EQ(1u, fixture.console.lines.size());
    fixture.console.execute("idlestatus");
    ASSERT_EQ(2u, fixture.console.lines.size());
    EXPECT_EQ("idle frames_waited=" + std::to_string(frames + 1), fixture.console.lines[1]);
    EXPECT_LE(glm::distance(glm::vec2(4.0f, 3.0f), glm::vec2(fixture.leader->position())), 1.0f);
    EXPECT_TRUE(fixture.leader->actions().front()->isCompleted());
}

// A diagnostic order is not player steering: the co-op gate scripts walk the
// party while a bark or a held conversation is up, so moveto still queues then.
TEST(HarnessMoveTo, a_harness_move_order_still_queues_while_dialogue_is_under_way) {
    HarnessCommandFixture fixture;
    fixture.console.execute("moveto", {"4", "3"});
    ASSERT_EQ(1u, fixture.leader->actions().size());
    const auto original = fixture.leader->actions().front();

    fixture.game.setDialogUnderWay(true);
    EXPECT_NO_THROW(fixture.console.execute("moveto", {"1", "2", "0"}));
    ASSERT_EQ(1u, fixture.leader->actions().size());
    EXPECT_NE(original, fixture.leader->actions().front());
    EXPECT_FALSE(fixture.leader->actions().front()->isUserAction());

    const auto queued = fixture.leader->actions().front();
    EXPECT_NO_THROW(fixture.console.execute("movetoobject", {"harness_leader"}));
    ASSERT_EQ(1u, fixture.leader->actions().size());
    EXPECT_NE(queued, fixture.leader->actions().front());
    EXPECT_FALSE(fixture.leader->actions().front()->isUserAction());
}

TEST(HarnessMoveTo, a_queued_player_walk_stops_when_full_screen_dialogue_opens) {
    HarnessCommandFixture fixture;
    TestGameModule::setCurrentScreen(fixture.game, static_cast<int>(Game::Screen::InGame));
    auto move = fixture.game.newAction<MoveToLocationAction>(
        std::make_shared<Location>(glm::vec3(4.0f, 3.0f, 0.0f), 0.0f), true);
    move->setUserAction(true);
    fixture.leader->addAction(move);
    ASSERT_TRUE(move->isUserAction());

    fixture.frame();
    const auto before = fixture.leader->position();
    ASSERT_GT(glm::length(before), 0.0f);

    TestGameModule::setCurrentScreen(fixture.game, static_cast<int>(Game::Screen::Conversation));
    fixture.frame();
    EXPECT_TRUE(move->isCompleted());
    EXPECT_EQ(before, fixture.leader->position());
    EXPECT_EQ(Creature::MovementType::None, fixture.leader->movementType());
}

TEST(HarnessMoveTo, an_authored_walk_continues_during_full_screen_dialogue) {
    HarnessCommandFixture fixture;
    auto move = fixture.game.newAction<MoveToLocationAction>(
        std::make_shared<Location>(glm::vec3(4.0f, 3.0f, 0.0f), 0.0f), true);
    fixture.leader->addAction(move);
    TestGameModule::setCurrentScreen(fixture.game, static_cast<int>(Game::Screen::Conversation));
    fixture.frame();

    EXPECT_FALSE(move->isCompleted());
    EXPECT_GT(glm::length(fixture.leader->position()), 0.0f);
}

TEST(HarnessMoveTo, honours_explicit_z_walk_flag_and_party_member_selector) {
    HarnessCommandFixture fixture;
    auto companion = makeMovingCreature(fixture.game, fixture.engine);
    companion->setTag("end_trask");
    companion->setPosition(glm::vec3(1.0f, 0.0f, 0.0f));
    fixture.area->add(companion);

    fixture.console.execute("moveto", {"12.5", "-3", "0.5", "0", "@end_trask"});

    EXPECT_TRUE(fixture.leader->actions().empty());
    ASSERT_EQ(1u, companion->actions().size());
    auto move = dyn_cast<MoveToLocationAction>(companion->actions().front());
    ASSERT_TRUE(move);
    EXPECT_FALSE(move->isRun());
    EXPECT_EQ(glm::vec3(12.5f, -3.0f, 0.5f), move->destination()->position());

    fixture.console.execute("moveto", {"2", "2", "run=0"});
    auto leaderMove = dyn_cast<MoveToLocationAction>(fixture.leader->actions().front());
    ASSERT_TRUE(leaderMove);
    EXPECT_FALSE(leaderMove->isRun());

    EXPECT_THROW(fixture.console.execute("moveto", {"2"}), std::runtime_error);
    EXPECT_THROW(fixture.console.execute("moveto", {"2", "2", "@nobody"}), std::runtime_error);
    EXPECT_THROW(fixture.console.execute("moveto", {"2junk", "2"}), std::runtime_error);
    EXPECT_THROW(fixture.console.execute("moveto", {"nan", "2"}), std::runtime_error);
    EXPECT_THROW(fixture.console.execute("moveto", {"1e100", "2"}), std::runtime_error);
}

TEST(HarnessMoveTo, waitidle_times_out_naming_the_front_action) {
    HarnessCommandFixture fixture;
    // The far corner of the floor, too far to reach in the wait. (A walk off
    // the floor now ends at once: a move with no path gives up.)
    fixture.console.execute("moveto", {"9", "9", "0"});
    fixture.console.execute("waitidle", {"5"});

    int frames = 0;
    while (fixture.frame() && frames < 50) {
        ++frames;
    }
    EXPECT_EQ(4, frames);
    fixture.console.execute("idlestatus");
    EXPECT_EQ("busy front=MoveToLocationAction queue=1 frames_waited=5", fixture.console.lines.back());
}

TEST(HarnessClearActions, clears_the_queue_as_a_click_does) {
    HarnessCommandFixture fixture;
    fixture.console.execute("moveto", {"4", "3"});
    fixture.leader->addAction(fixture.game.newAction<MoveToPointAction>(glm::vec3(1.0f, 1.0f, 0.0f)));
    ASSERT_EQ(2u, fixture.leader->actions().size());

    fixture.console.execute("clearactions");

    EXPECT_TRUE(fixture.leader->actions().empty());
    EXPECT_THAT(fixture.console.lines.back(), HasSubstr("cleared=2 remaining=0"));

    fixture.console.execute("waitidle");
    EXPECT_FALSE(fixture.game.hasCommandBlocker());
    fixture.console.execute("idlestatus");
    EXPECT_EQ("idle frames_waited=0", fixture.console.lines.back());
}

TEST(HarnessMoveToObject, queues_move_to_object_with_run_and_distance) {
    HarnessCommandFixture fixture;
    auto target = makeMovingCreature(fixture.game, fixture.engine);
    target->setTag("end_target");
    target->setPosition(glm::vec3(5.0f, 0.0f, 0.0f));
    fixture.area->add(target);

    fixture.console.execute("movetoobject", {"end_target", "0", "2.5"});

    ASSERT_EQ(1u, fixture.leader->actions().size());
    auto move = dyn_cast<MoveToObjectAction>(fixture.leader->actions().front());
    ASSERT_TRUE(move);
    EXPECT_EQ(target, move->target());
    EXPECT_FALSE(move->isRun());
    EXPECT_FLOAT_EQ(2.5f, move->range());

    fixture.console.execute("movetoobject", {std::to_string(target->id())});
    move = dyn_cast<MoveToObjectAction>(fixture.leader->actions().front());
    ASSERT_TRUE(move);
    EXPECT_TRUE(move->isRun());
    EXPECT_FLOAT_EQ(1.0f, move->range());
}

void reone::game::TestGameModule::setDead(Object &object, bool dead) {
    object._dead = dead;
}

TEST(ContainerLabel, empty_container_placeable_and_looted_body_carry_the_mark) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());

    auto footlocker = game.newPlaceable();
    footlocker->setName("Footlocker");
    footlocker->setHasInventory(true);
    footlocker->addItem(makeItem(game, "g_i_medeqpmnt01", 0, 1));
    EXPECT_EQ("Footlocker", containerlabel::title(*footlocker, "Empty"));

    // Live: the mark shows as soon as the last item is taken.
    auto thug = game.newCreature();
    footlocker->moveDropableItemsTo(*thug);
    EXPECT_TRUE(containerlabel::isEmptyContainer(*footlocker));
    EXPECT_EQ("Footlocker (Empty)", containerlabel::title(*footlocker, "Empty"));

    // A placeable with no inventory is not a container.
    auto console2 = game.newPlaceable();
    console2->setName("Computer Panel");
    EXPECT_EQ("Computer Panel", containerlabel::title(*console2, "Empty"));

    // Bodies: only the dead, and only once nothing dropable is left.
    auto body = game.newCreature();
    body->setName("Sith Soldier");
    // Base item 1: base item 0 is credits, which upstream counts into the party.
    body->addItem(makeItem(game, "g_w_blstrpstl001", 1, 1));
    EXPECT_EQ("Sith Soldier", containerlabel::title(*body, "Empty"));
    TestGameModule::setDead(*body, true);
    EXPECT_EQ("Sith Soldier", containerlabel::title(*body, "Empty"));
    body->moveDropableItemsTo(*thug);
    EXPECT_EQ("Sith Soldier (Empty)", containerlabel::title(*body, "Empty"));
}

namespace {

class TableStrings : public IStrings {
public:
    std::map<int, std::string> texts;
    std::string getText(int strRef) override {
        auto it = texts.find(strRef);
        return it != texts.end() ? it->second : std::string();
    }
    std::string getSound(int strRef) override { return ""; }
    float getSoundDuration(int strRef) override { return 0.0f; }
    resource::Language language() const override { return resource::Language::English; }
    std::string getCustomText(int id) override { return ""; }
};

} // namespace

TEST(ContainerLabel, empty_word_prefers_k2s_string_then_our_own) {
    TableStrings strings;
    // No K2 talk table: our own word.
    EXPECT_EQ("Empty", containerlabel::emptyWord(strings, false));
    // K2 is the game: its own strref.
    strings.texts[containerlabel::kK2EmptyStrRef] = "Leer";
    EXPECT_EQ("Leer", containerlabel::emptyWord(strings, true));
    // K1 with the K2 install next to it: the K2 talk table's string, never
    // K1's row of the same number.
    EXPECT_EQ("Empty", containerlabel::emptyWord(strings, false));
    strings.texts[toK2StrRef(containerlabel::kK2EmptyStrRef)] = "Vide";
    EXPECT_EQ("Vide", containerlabel::emptyWord(strings, false));
}

// TSL's object and item names carry talk-table notes, which a shown name
// drops; "{{" is the escape for a brace and stays as written.
TEST(DisplayName, a_shown_name_drops_its_notes_and_keeps_the_brace_escape) {
    EXPECT_EQ("Kreia", displayName("Kreia{Temp}"));
    EXPECT_EQ("Kreia", displayName("{Temp} Kreia "));
    EXPECT_EQ("Vibroblade Mk II", displayName("Vibroblade{cut} Mk II"));
    EXPECT_EQ("Footlocker", displayName("Footlocker"));
    EXPECT_EQ(" Spaced ", displayName(" Spaced ")) << "a name without a note is left alone";
    EXPECT_EQ("a {{b}} c", displayName("a {{b}} c"));
    EXPECT_EQ("Datapad", displayName("Datapad{unclosed"));
    EXPECT_EQ("", displayName("{only a note}"));
}

TEST(DisplayName, the_target_title_shows_the_name_without_its_notes) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    auto kreia = game.newCreature();
    kreia->setName("Kreia{Temp}");
    EXPECT_EQ("Kreia", containerlabel::title(*kreia, "Empty"));
}

// GetGoingToBeAttackedBy with nobody coming is OBJECT_INVALID, not the saved
// invalid id the empty reference holds.
TEST(GoingToBeAttackedBy, nobody_coming_is_object_invalid) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto creature = game.newCreature();
    EXPECT_EQ(script::kObjectInvalid, creature->getGoingToBeAttackedBy());
}

// T4: retired Placeable.opening_a_container_keeps_the_lid_open_after_its_screen_closes: upstream shuts the lid as the screen closes (Placeable::signalClosed/closeInventory) and has no 0-5 AnimationState counter; signalClosed is covered by C02EventsTest.placeable_closed_runs_on_the_next_update_with_the_closer

TEST(Object, placeable_click_uses_onused_before_its_own_conversation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    // tar05_ffcontrol: conversation tar05_ff_dlg and OnUsed k_ptar_startconv,
    // which starts Mission's tar05_ff_dlg2 when she is in the party.
    auto terminal = game.newPlaceable();
    terminal->setConversation("tar05_ff_dlg");
    terminal->setOnUsed("k_ptar_startconv");
    EXPECT_EQ(terminal->clickAction(), Placeable::ClickAction::Use);

    auto talker = game.newPlaceable();
    talker->setConversation("k_transabort");
    EXPECT_EQ(talker->clickAction(), Placeable::ClickAction::Converse);

    auto chest = game.newPlaceable();
    chest->setHasInventory(true);
    chest->setOnUsed("k_something");
    EXPECT_EQ(chest->clickAction(), Placeable::ClickAction::OpenContainer);
    chest->setLocked(true);
    // A locked container is still used when it has OnUsed (tar03_box).
    EXPECT_EQ(chest->clickAction(), Placeable::ClickAction::Use);
    auto lockedChest = game.newPlaceable();
    lockedChest->setHasInventory(true);
    lockedChest->setLocked(true);
    EXPECT_EQ(lockedChest->clickAction(), Placeable::ClickAction::None);

    EXPECT_EQ(game.newPlaceable()->clickAction(), Placeable::ClickAction::None);
}


TEST(CreatureScriptAnimation, dead_prone_request_resolves_and_survives_the_first_state_refresh) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto model = makeModel("creature", {makeAnimation("cpause1"), makeAnimation("cdead")});
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    auto modelNode = graph.newModel(model, scene::ModelUsage::Creature);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(modelNode);
    creature.resumeStateDrivenAnimation();

    // T4: upstream's AnimationType resolver has no dead-prone loop; scripts
    // reach it as animation ID 10006 (getScriptAnimation/playScriptAnimation).
    // The looping request installs the clip, and the first creature update
    // must not hand the channel back to the idle refresh.
    Creature::ScriptAnimation deadProne;
    deadProne.clip = "cdead";
    deadProne.loop = true;
    deadProne.source = AnimationSource {10006, false};
    creature.playScriptAnimation(deadProne, 1.0f);
    EXPECT_EQ("cdead", modelNode->activeAnimationName());
    creature.update(0.0f);
    modelNode->update(0.25f);
    ASSERT_EQ(1u, modelNode->animationChannelCount());
    EXPECT_EQ("cdead", modelNode->activeAnimationName());
    EXPECT_FLOAT_EQ(0.25f, modelNode->animationChannels().front().time);
    EXPECT_TRUE(modelNode->animationChannels().front().properties.flags & scene::AnimationFlags::loop);
}

TEST(CreatureScriptAnimation, a_missing_clip_leaves_the_pending_state_refresh_intact) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto model = makeModel("creature", {makeAnimation("cpause1")});
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    auto modelNode = graph.newModel(model, scene::ModelUsage::Creature);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(modelNode);

    scene::AnimationProperties properties;
    properties.flags = scene::AnimationFlags::loop;
    creature.playAnimation(std::string("missing"), properties);
    creature.update(0.0f);
    modelNode->update(0.25f);
    EXPECT_EQ("cpause1", modelNode->activeAnimationName());
}

// --- Ported from vrifftech 64f5cb984 (doors, entering objects) ---------------

namespace {

std::shared_ptr<Door> makeLinkableDoor(Game &game, TestEngine &engine, const std::string &tag, const std::string &linkedTo,
                                       uint8_t linkedToFlags, bool locked, glm::vec3 position) {
    testSceneGraph(engine);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get(_, ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeDoorWalkmesh()));
    auto gff = Gff::Builder()
                   .field(Gff::Field::newCExoString("Tag", tag))
                   .field(Gff::Field::newByte("GenericType", 1))
                   .field(Gff::Field::newByte("Static", 0))
                   .field(Gff::Field::newByte("Locked", locked ? 1 : 0))
                   .field(Gff::Field::newShort("HP", 20))
                   .field(Gff::Field::newCExoString("LinkedTo", linkedTo))
                   .field(Gff::Field::newByte("LinkedToFlags", linkedToFlags))
                   .field(Gff::Field::newFloat("X", position.x))
                   .field(Gff::Field::newFloat("Y", position.y))
                   .field(Gff::Field::newFloat("Z", position.z))
                   .build();
    auto door = game.newDoor();
    door->deserialize(*gff, SerializedIdentityContext::templateResource());
    return door;
}

} // namespace

TEST(PortedDoors, a_door_swings_away_from_whoever_opens_it) {
    BlockedDoorFixtureBase fixture;
    auto door = makeLinkableDoor(fixture.game, fixture.engine, "door_a", "", 0, false, glm::vec3(0.0f));
    fixture.area->add(door);
    auto front = fixture.addCreature("");
    front->setPosition(glm::vec3(0.0f, 2.0f, 0.0f)); // the door's local +Y side
    door->open(std::cref<Object>(*front));
    EXPECT_EQ(1, door->openSide());
    EXPECT_EQ(DoorState::Opened1, door->state());

    door->close();
    auto behind = fixture.addCreature("");
    behind->setPosition(glm::vec3(0.0f, -2.0f, 0.0f));
    door->open(std::cref<Object>(*behind));
    EXPECT_EQ(2, door->openSide());
    EXPECT_EQ(DoorState::Opened2, door->state());
}

// T4: upstream links a door to the door its LinkedTo names with either flag
// (Door::linkedDoor), so the waypoint-flag case is dropped.
TEST(PortedDoors, a_door_linked_to_a_door_moves_it_too_but_not_on_a_coop_client) {
    BlockedDoorFixtureBase fixture;
    auto left = makeLinkableDoor(fixture.game, fixture.engine, "dbl_left", "dbl_right", 1, false, glm::vec3(0.0f));
    auto right = makeLinkableDoor(fixture.game, fixture.engine, "dbl_right", "dbl_left", 1, false, glm::vec3(2.0f, 0.0f, 0.0f));
    fixture.area->add(left);
    fixture.area->add(right);
    left->open();
    EXPECT_TRUE(left->isOpen());
    EXPECT_TRUE(right->isOpen());
    right->close();
    EXPECT_FALSE(left->isOpen());
    EXPECT_FALSE(right->isOpen());
    // A co-op client moves each door on its own.
    left->open(nullptr, false);
    EXPECT_FALSE(right->isOpen());
}

TEST(PortedDoors, anything_but_a_creature_opens_a_locked_door_outright) {
    BlockedDoorFixtureBase fixture;
    auto door = makeLinkableDoor(fixture.game, fixture.engine, "locked", "", 0, true, glm::vec3(0.0f));
    fixture.area->add(door);
    auto console = fixture.game.newPlaceable();
    fixture.area->add(console);
    auto action = fixture.game.newAction<OpenDoorAction>(door);
    action->execute(action, *console, 0.0f);
    EXPECT_TRUE(door->isOpen());
    EXPECT_TRUE(action->isCompleted());
}

TEST(PortedEnteringObject, a_trigger_keeps_who_entered_and_left_for_later_scripts) {
    BlockedDoorFixtureBase fixture;
    auto trigger = fixture.game.newTrigger();
    fixture.area->add(trigger);
    auto walker = fixture.addCreature("");
    trigger->addTenant(walker);
    EXPECT_EQ(walker->id(), trigger->lastEnteredId());

    // A script the trigger runs later (no event arguments) still reads it.
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(trigger->id()));
    auto entering = routines.get(routines.getIndexByName("GetEnteringObject")).invoke({}, execution);
    EXPECT_EQ(walker->id(), entering.objectId);
    auto exiting = routines.get(routines.getIndexByName("GetExitingObject")).invoke({}, execution);
    EXPECT_EQ(script::kObjectInvalid, exiting.objectId);

    // A placeable answers with the creature that last came at it (a trap's
    // victim). Upstream has no entering-object event argument any more.
    auto placeable = fixture.game.newPlaceable();
    fixture.area->add(placeable);
    placeable->setLastEnteredId(walker->id());
    script::ExecutionContext event;
    event.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(placeable->id()));
    EXPECT_EQ(walker->id(), routines.get(routines.getIndexByName("GetEnteringObject")).invoke({}, event).objectId);
}

// Tags are looked up without regard to case (tag() is kept in lower case), but a script that asks GetTag gets the
// data's spelling: K1's Sand People territory counts HK-47 as disguised on GetTag(oMember) == "HK47". A copy keeps
// it, and the spelling survives the save record.
TEST(Object, keeps_the_data_spelling_of_its_tag_for_scripts) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto gff = Gff::Builder()
                   .field(Gff::Field::newCExoString("Tag", "HK47"))
                   .build();
    auto waypoint = game.newWaypoint(*gff, SerializedIdentityContext::templateResource());

    EXPECT_EQ("hk47", waypoint->tag());
    EXPECT_EQ("HK47", waypoint->scriptTag());

    waypoint->setTag("player");
    EXPECT_EQ("player", waypoint->tag());
    EXPECT_EQ("player", waypoint->scriptTag());
}

// A queued one-shot starts while the pause or ready pose shows, by the pose's
// row of the animations table, even for a model that has no clip for the pose.
namespace {

struct QueuedOneShotFixture {
    TestEngine engine;
    bool initialised {(engine.init(), true)};
    StubConsole console;
    Game game;
    graphics::GraphicsOptions graphicsOptions;
    std::unique_ptr<scene::SceneGraph> graph;
    std::shared_ptr<scene::ModelSceneNode> node;
    TestCreature creature;

    static std::shared_ptr<graphics::Model> makeModelWithClips(const std::vector<std::string> &names) {
        auto modelRoot = std::make_shared<graphics::ModelNode>(
            0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        std::vector<std::shared_ptr<graphics::Animation>> animations;
        for (const auto &name : names) {
            animations.push_back(makeAnimation(name));
        }
        return std::make_shared<graphics::Model>("creature", 0, modelRoot, std::move(animations), "", 1.0f);
    }

    explicit QueuedOneShotFixture(const std::vector<std::string> &clips) :
        game(GameID::KotOR, "", engine.options(), engine.services(), console),
        creature(1, "test", game, engine.services()) {
        auto &animations = static_cast<MockAnimations &>(engine.services().game.animations);
        ON_CALL(animations, isLoopingByName(_)).WillByDefault(Return(false));
        ON_CALL(animations, isLoopingByName("cpause1")).WillByDefault(Return(true));
        ON_CALL(animations, isLoopingByName("creadyr")).WillByDefault(Return(true));
        graph = std::make_unique<scene::SceneGraph>(
            "test",
            engine.sceneModule().renderPipelineFactory(),
            graphicsOptions,
            engine.services().graphics,
            engine.services().audio,
            engine.services().resource);
        node = graph->newModel(makeModelWithClips(clips), scene::ModelUsage::Creature);
        creature.setSceneNode(node);
        creature.resumeStateDrivenAnimation();
    }

    // Runs frames of 100 ms and notes each clip the creature starts.
    std::vector<std::string> run(int frames) {
        std::vector<std::string> started;
        for (int i = 0; i < frames; ++i) {
            creature.animateFireAndForget(0.1f);
            node->update(0.1f);
            const std::string active = node->activeAnimationName();
            if (!active.empty() && (started.empty() || started.back() != active) &&
                (active.rfind("swing", 0) == 0 || active == "missing")) {
                started.push_back(active);
            }
        }
        return started;
    }
};

} // namespace

TEST(Creature, should_start_every_queued_swing_of_a_model_without_a_ready_clip) {
    QueuedOneShotFixture fixture({"swing1", "swing2", "swing3"});
    ASSERT_FALSE(fixture.node->baseAnimationChannel());
    for (const char *clip : {"swing1", "swing2", "swing3"}) {
        fixture.creature.addFireForgetAnimation(clip, 1500, 1.0f, false);
    }

    // 1500 ms apiece, so three starts within 5 seconds.
    EXPECT_THAT(fixture.run(50), ElementsAre("swing1", "swing2", "swing3"));
}

TEST(Creature, should_loop_by_the_pause_row_whatever_clip_the_model_has) {
    QueuedOneShotFixture fixture({"swing1"});
    ASSERT_FALSE(fixture.node->baseAnimationChannel());

    EXPECT_TRUE(fixture.creature.currentClipLoops());

    fixture.creature.setMovementType(Creature::MovementType::Run);
    EXPECT_FALSE(fixture.creature.currentClipLoops());
    fixture.creature.setMovementType(Creature::MovementType::None);

    fixture.creature.addFireForgetAnimation("swing1", 1500, 1.0f, false);
    fixture.creature.animateFireAndForget(0.1f);
    ASSERT_TRUE(fixture.creature.isPlayingOneShotAnimation());
    EXPECT_FALSE(fixture.creature.currentClipLoops());
}

TEST(Creature, should_not_loop_when_the_pause_row_does_not_loop) {
    QueuedOneShotFixture fixture({"swing1"});
    auto &animations = static_cast<MockAnimations &>(fixture.engine.services().game.animations);
    ON_CALL(animations, isLoopingByName("cpause1")).WillByDefault(Return(false));

    EXPECT_FALSE(fixture.creature.currentClipLoops());
}

// Playtest 2026-12-07 (v0.2.17, tar_m02ad, tar_m02ab, tar_m02ac): on the
// guest's screen the Taris ambient walkers slid along their paths. A copy
// never moves by itself, so its own state is the pause it was given, and its
// idle fidget came due while the host walked it: the fidget took the body
// from the host's walk until the host's next clip. The host's walker holds
// its queue until it stands; so does the copy the host shows walking.
TEST(Creature, a_replica_the_host_walks_starts_no_queued_one_shot_over_the_walk) {
    QueuedOneShotFixture fixture({"cwalk", "cpause1", "cpause2"});
    ASSERT_TRUE(fixture.creature.currentClipLoops()) << "the copy's own state: standing in its pause";

    CoopReplication::apply(fixture.game, fixture.creature, hostClip("cwalk", 1.0f, 0.1f), net::kFieldAnim);
    ASSERT_TRUE(fixture.creature.isReplicaWalking());
    ASSERT_EQ("cwalk", baseClip(*fixture.node));

    // Its idle fidget comes due (Creature::updateFidget queues it so).
    fixture.creature.addFireForgetAnimation("cpause2", 1500, 1.0f, false);
    for (int i = 0; i < 10; ++i) {
        fixture.creature.animateFireAndForget(0.1f);
        fixture.node->update(0.1f);
    }
    EXPECT_FALSE(fixture.creature.isPlayingOneShotAnimation());
    EXPECT_FALSE(showsClip(*fixture.node, "cpause2")) << "no fidget over the host's walk";
    EXPECT_EQ("cwalk", baseClip(*fixture.node)) << "the copy walks on";

    // The host stops it: the fidget waited, as it does for a walker there.
    CoopReplication::apply(fixture.game, fixture.creature, hostClip("cpause1", 1.0f, 0.0f), net::kFieldAnim);
    ASSERT_FALSE(fixture.creature.isReplicaWalking());
    fixture.creature.animateFireAndForget(0.1f);
    EXPECT_TRUE(fixture.creature.isPlayingOneShotAnimation());
}

TEST(Creature, should_run_a_queued_clip_the_model_lacks_for_the_shortest_time) {
    QueuedOneShotFixture fixture({"swing1"});
    fixture.creature.addFireForgetAnimation("missing", 0, 1.0f, false);
    fixture.creature.addFireForgetAnimation("swing1", 1500, 1.0f, false);

    fixture.creature.animateFireAndForget(0.0f);
    ASSERT_TRUE(fixture.creature.isPlayingOneShotAnimation());
    EXPECT_FALSE(fixture.creature.currentClipLoops());

    // 50 ms later, plus a frame, the clip is over and the next swing starts.
    fixture.creature.animateFireAndForget(0.06f);
    fixture.node->update(0.0f);
    EXPECT_EQ("swing1", fixture.node->activeAnimationName());
}

// The room view of a co-op guest that loaded the module again (playtest
// 2026-12-06: the cantina entrance's floor gone around the leader after
// three quick reconnects into tar_m02ae).
struct RoomViewFixture {
    TestEngine &engine {testEngine()};
    scene::MockSceneGraph &graph {testSceneGraph(engine)};
    StubConsole console;
    Game game {GameID::KotOR, "", engine.options(), engine.services(), console};
    std::shared_ptr<Area> area {game.newArea()};
    std::shared_ptr<Room> entrance {std::make_shared<Room>("M02ae_03a", glm::vec3(110.0f, 70.0f, 0.0f), nullptr, nullptr)};
    std::shared_ptr<Room> bar {std::make_shared<Room>("M02ae_09a", glm::vec3(110.0f, 110.0f, 0.0f), nullptr, nullptr)};
    std::shared_ptr<Room> ring {std::make_shared<Room>("M02ae_07a", glm::vec3(200.0f, 70.0f, 0.0f), nullptr, nullptr)};

    RoomViewFixture() {
        TestGameModule::setActiveModuleArea(game, area);
        auto leader = game.newCreature();
        leader->setPosition(glm::vec3(110.1f, 93.5f, 0.0f));
        game.party().addMember(kNpcPlayer, leader);
        game.party().setPartyLeader(kNpcPlayer);
        TestGameModule::setRooms(*area, {entrance, bar, ring}, {{"M02ae_03a", "M02ae_09a"}, {"M02ae_09a", "M02ae_03a"}});
    }

    std::shared_ptr<scene::WalkmeshSceneNode> walkmeshOf(Room &room) {
        auto node = std::make_shared<scene::WalkmeshSceneNode>(
            std::make_shared<graphics::Walkmesh>(), graph, engine.services().graphics, engine.services().audio, engine.services().resource);
        node->setUser(room);
        return node;
    }
};

TEST(RoomView, shows_the_room_under_the_leader_with_the_rooms_it_sees) {
    RoomViewFixture fixture;
    auto underfoot = fixture.walkmeshOf(*fixture.entrance);
    ON_CALL(fixture.graph, findRoomWalkmesh(_)).WillByDefault(Return(underfoot));

    fixture.area->updateRoomVisibility();

    EXPECT_EQ(fixture.area->shownRoom(), fixture.entrance.get());
    EXPECT_TRUE(fixture.area->cullsRooms());
    EXPECT_TRUE(fixture.entrance->isVisible());
    EXPECT_TRUE(fixture.bar->isVisible());
    EXPECT_FALSE(fixture.ring->isVisible());
}

TEST(RoomView, shows_its_own_room_when_the_walkmesh_underfoot_names_a_room_of_an_earlier_load) {
    RoomViewFixture fixture;
    // The walkmesh under the leader belongs to a room an earlier load of the
    // module made: its name says which of this area's rooms it is.
    Room earlier("M02ae_03a", glm::vec3(110.0f, 70.0f, 0.0f), nullptr, nullptr);
    auto underfoot = fixture.walkmeshOf(earlier);
    ON_CALL(fixture.graph, findRoomWalkmesh(_)).WillByDefault(Return(underfoot));

    fixture.area->updateRoomVisibility();

    EXPECT_EQ(fixture.area->shownRoom(), fixture.entrance.get());
    EXPECT_TRUE(fixture.entrance->isVisible());
    EXPECT_TRUE(fixture.bar->isVisible());
    EXPECT_FALSE(fixture.ring->isVisible());
}

TEST(RoomView, keeps_the_last_room_where_none_is_under_the_leader) {
    RoomViewFixture fixture;
    auto ringFloor = fixture.walkmeshOf(*fixture.ring);
    EXPECT_CALL(fixture.graph, findRoomWalkmesh(_))
        .WillOnce(Return(ringFloor))
        .WillRepeatedly(Return(nullptr));

    fixture.area->updateRoomVisibility();
    fixture.area->updateRoomVisibility();

    EXPECT_EQ(fixture.area->shownRoom(), fixture.ring.get());
    EXPECT_TRUE(fixture.ring->isVisible());
    EXPECT_FALSE(fixture.entrance->isVisible());
}

TEST(Room, a_room_without_a_model_shows_no_part) {
    Room room("M02ae_03a", glm::vec3(0.0f), nullptr, nullptr);
    EXPECT_FALSE(room.hasAnimationRoot());
    EXPECT_FALSE(room.staticPartShown());
}

// Playtest v0.2.17 (2026-12-07, Taris): after a change of armour the guest saw
// the old body stand where it had been while the name tags ("User", "alex")
// and the selection ring moved on over empty floor. A new appearance row from
// the host built the replica a new scene node (loadAppearance), which nothing
// added to the area's scene graph: the graph drew the old one, stranded, and
// the tags, ring, clips and moves followed the new one, drawn nowhere.
TEST(Creature, a_replica_takes_the_host_s_new_appearance_on_the_scene_node_the_area_draws) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto &graph = testSceneGraph(engine);
    TwoDA::Builder appearances;
    appearances.columns({"modeltype", "race"});
    appearances.row({"S", "body_before"});
    appearances.row({"S", "body_after"});
    std::shared_ptr<TwoDA> table(appearances.build());
    EXPECT_CALL(engine.resourceModule().twoDas(), get(_)).Times(AnyNumber());
    ON_CALL(engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(table));
    auto before = makeModel("body_before", {makeAnimation("cpause1")});
    auto after = makeModel("body_after", {makeAnimation("cpause1")});
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    ON_CALL(engine.resourceModule().models(), get("body_before")).WillByDefault(Return(before));
    ON_CALL(engine.resourceModule().models(), get("body_after")).WillByDefault(Return(after));
    EXPECT_CALL(static_cast<MockPortraits &>(engine.services().game.portraits), getTextureByAppearance(_))
        .Times(AnyNumber());

    auto replica = game.newObject<TestCreature>("host_player", game, engine.services());
    replica->setAppearance(0);
    replica->setSceneNode(graph.newModel(before, scene::ModelUsage::Creature));
    const auto drawn = replica->sceneNode();
    ASSERT_TRUE(drawn);

    net::EntityState state;
    state.type = static_cast<uint8_t>(ObjectType::Creature);
    state.appearance = 1;
    CoopReplication::apply(game, *replica, state, net::kFieldIdentity);

    EXPECT_EQ(1, replica->appearance());
    EXPECT_EQ(drawn, replica->sceneNode()) << "the node the area's scene graph holds, not a new one it never draws";
    EXPECT_EQ("body_after", modelNodeOf(replica)->model().name()) << "rebuilt in place, with the new appearance's body";
}
