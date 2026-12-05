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

// P3 menus: K2-profile screens in a K1 session (eval/spec/p3_menus.md).

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/game/coopsession.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/net/transport.h"

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "reone/game/game.h"
#include "reone/game/gui/ingame/equip.h"
#include "reone/game/gui/optionspanels.h"
#include "reone/game/gui/partyselect.h"
#include "reone/gui/control/slider.h"
#include "reone/gui/control/togglebutton.h"
#include "reone/gui/gui.h"
#include "reone/resource/gff.h"

#include <set>

using namespace reone;
using namespace reone::game;
using namespace reone::gui;
using namespace reone::resource;
using namespace testing;

namespace {

/** Serves each requested GUI with the given tags at the given extents. */
class LayoutGUIs : public IGUIs {
public:
    struct Entry {
        std::string tag;
        ControlType type;
        Control::Extent extent;
    };

    LayoutGUIs(TestEngine &engine, std::map<std::string, std::vector<Entry>> layouts) :
        _engine(engine), _layouts(std::move(layouts)) {}

    void clear() override {}
    void updateClock(float dt) override { _pulsingAlpha.update(dt); }
    void setFillRules(FillRules) override {}
    void setSmallFonts(bool) override {}
    std::string fontName(const std::string &baseFont) const override { return Control::fontName(baseFont, false); }
    Tooltip &tooltip() override { return _tooltipState; }

    std::shared_ptr<IGUI> get(const std::string &name, std::function<void(IGUI &)> preload) override {
        auto layout = _layouts.find(name);
        if (layout == _layouts.end()) {
            return nullptr;
        }
        auto gui = std::make_shared<GUI>(_engine.options().graphics,
                                         _engine.sceneModule().graphs(),
                                         _engine.graphicsModule().services(),
                                         _engine.resourceModule().services(),
                                         _pulsingAlpha,
                                         _tooltipState);
        if (preload) {
            preload(*gui);
        }
        auto extent = Gff::Builder().field(Gff::Field::newInt("WIDTH", 800)).field(Gff::Field::newInt("HEIGHT", 600)).build();
        auto root = Gff::Builder()
                        .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Panel)))
                        .field(Gff::Field::newCExoString("TAG", name))
                        .field(Gff::Field::newStruct("EXTENT", extent))
                        .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
                        .build();
        gui->load(*root);
        for (const auto &entry : layout->second) {
            generated::GUI_CONTROLS definition;
            definition.CONTROLTYPE = static_cast<int>(entry.type);
            definition.TAG = entry.tag;
            definition.EXTENT.LEFT = entry.extent.left;
            definition.EXTENT.TOP = entry.extent.top;
            definition.EXTENT.WIDTH = entry.extent.width;
            definition.EXTENT.HEIGHT = entry.extent.height;
            definition.HILIGHT.emplace();
            if (entry.type == ControlType::ListBox) {
                definition.PROTOITEM.emplace();
                definition.PROTOITEM->CONTROLTYPE = static_cast<int>(ControlType::Button);
                definition.PROTOITEM->TAG = entry.tag + "_PROTO";
                definition.PROTOITEM->EXTENT.WIDTH = 100;
                definition.PROTOITEM->EXTENT.HEIGHT = 20;
            }
            auto control = std::shared_ptr<Control>(gui->newControl(entry.type, entry.tag));
            control->load(definition);
            gui->addControlToBack(control, IGUI::ControlCoordinates::Authored);
        }
        return gui;
    }

private:
    TestEngine &_engine;
    GUIClock _pulsingAlpha;
    std::map<std::string, std::vector<Entry>> _layouts;
    graphics::GraphicsOptions _tooltipOptions;
    Tooltip _tooltipState{_tooltipOptions};
};

/** partyselect_p's controls (positions are not under test here). */
std::vector<LayoutGUIs::Entry> partySelectLayout() {
    std::vector<LayoutGUIs::Entry> entries;
    for (int i = 0; i < 12; ++i) {
        Control::Extent seat {10 + 80 * (i % 4), 10 + 80 * (i / 4), 80, 80};
        entries.push_back({"BTN_NPC" + std::to_string(i), ControlType::ToggleButton, seat});
        entries.push_back({"LBL_CHAR" + std::to_string(i), ControlType::Label, seat});
        entries.push_back({"LBL_NA" + std::to_string(i), ControlType::Label, seat});
    }
    for (auto tag : {"BTN_ACCEPT", "BTN_DONE", "BTN_BACK"}) {
        entries.push_back({tag, ControlType::Button, {10, 500, 100, 28}});
    }
    for (auto tag : {"LBL_3D", "LBL_BAR1", "LBL_BAR2", "LBL_BAR3", "LBL_BAR4", "LBL_BAR5", "LBL_BEVEL_L",
                     "LBL_BEVEL_M", "LBL_COUNT", "LBL_NAMEBACK", "LBL_NPC_LEVEL", "LBL_NPC_NAME", "LBL_TITLE"}) {
        entries.push_back({tag, ControlType::Label, {420, 134, 280, 20}});
    }
    return entries;
}

struct Session {
    LayoutGUIs mainGuis;
    LayoutGUIs k2Guis;
    GUIServices guiServices;
    ServicesView services;
    GameOptions gameOptions;
    OptionsView options;
    StubConsole console;
    Game game;

    Session(TestEngine &engine, GameID gameId, HudProfile hud, bool withK2Set) :
        mainGuis(engine, {{"partyselect_p", partySelectLayout()}}),
        k2Guis(engine, {{"partyselect_p", partySelectLayout()}}),
        guiServices(mainGuis, withK2Set ? &k2Guis : nullptr, withK2Set ? &engine.services().resource : nullptr),
        services(engine.services().game, engine.services().movie, engine.services().audio,
                 engine.services().graphics, engine.services().scene, guiServices,
                 engine.services().script, engine.services().resource, engine.services().system),
        options(gameOptions, engine.options().graphics, engine.options().audio),
        game(gameId, "", options, services, console) {
        gameOptions.hud = hud;
    }
};

class P3Menus : public Test {
protected:
    TestEngine &engine {testEngine()};

    void SetUp() override {
        EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
        EXPECT_CALL(static_cast<MockFonts &>(engine.services().resource.fonts), get(_)).Times(AnyNumber());
        EXPECT_CALL(engine.resourceModule().strings(), getText(_)).Times(AnyNumber());
        EXPECT_CALL(engine.resourceModule().audioClips(), get(_)).Times(AnyNumber());
    }
};

} // namespace

// Item 23: a K1 options file served through the K2 loader read its K1
// strrefs from K2's TLK ("Gender Required" on the Sound button).
TEST_F(P3Menus, options_panels_follow_the_menu_profile) {
    Session k2(engine, GameID::KotOR, HudProfile::K2, true);
    OptionsPanels k2Panels(k2.game, k2.services);
    EXPECT_EQ("optionsmain_p", k2Panels.panelResRef("optionsmain"));
    EXPECT_EQ("optgameplay_p", k2Panels.panelResRef("optgameplay_p"));
    EXPECT_EQ("optkeyentry_p", k2Panels.panelResRef("optkeyentry"));

    Session k1(engine, GameID::KotOR, HudProfile::K1, false);
    OptionsPanels k1Panels(k1.game, k1.services);
    EXPECT_EQ("optionsmain", k1Panels.panelResRef("optionsmain"));
}

// Item 26: K1's nine companions sit where K2's ring seats their counterparts.
TEST_F(P3Menus, k1_companions_take_their_counterparts_seats) {
    Session session(engine, GameID::KotOR, HudProfile::K2, true);
    PartySelection screen(session.game, session.services);
    screen.init();
    screen.prepare(PartySelectionContext());

    EXPECT_EQ(2, screen.slotOf(1)); // Canderous: Mandalore's seat
    EXPECT_EQ(0, screen.slotOf(2)); // Carth: Atton's
    EXPECT_EQ(5, screen.slotOf(3)); // HK-47: HK-47's
    EXPECT_EQ(8, screen.slotOf(7)); // T3-M4: T3-M4's
    std::set<int> seats;
    for (int npc = 0; npc < kKotorNpcCount; ++npc) {
        int seat = screen.slotOf(npc);
        EXPECT_GE(seat, 0);
        EXPECT_LE(seat, 9); // the ten distinct places of K2's ring
        EXPECT_EQ(npc, screen.npcOfSlot(seat));
        seats.insert(seat);
    }
    EXPECT_EQ(9u, seats.size());
    EXPECT_EQ(-1, screen.npcOfSlot(3)); // G0-T0's seat
    EXPECT_EQ(-1, screen.npcOfSlot(10));
    EXPECT_EQ(-1, screen.npcOfSlot(11));
    EXPECT_FALSE(screen.controlByTag("BTN_NPC3")->isVisible());
    EXPECT_FALSE(screen.controlByTag("BTN_NPC10")->isVisible());
    EXPECT_FALSE(screen.controlByTag("BTN_NPC11")->isVisible());
    EXPECT_TRUE(screen.controlByTag("BTN_NPC9")->isVisible()); // Juhani: Visas's seat

    // The stand-alone screen keeps its own title; the count is a number of
    // free slots, and with nobody available nothing is selected or shown.
    EXPECT_TRUE(screen.controlByTag("LBL_TITLE")->isVisible());
    EXPECT_THAT(screen.controlByTag("LBL_COUNT")->text().text, EndsWith("2"));
    EXPECT_EQ(-1, screen.selectedNpc());
    EXPECT_FALSE(screen.controlByTag("LBL_NPC_NAME")->isVisible());
}

TEST_F(P3Menus, k2_session_keeps_its_own_seats) {
    Session session(engine, GameID::TSL, HudProfile::Default, false);
    PartySelection screen(session.game, session.services, true);
    screen.init();
    screen.prepare(PartySelectionContext());
    for (int npc = 0; npc < kTSLNpcCount; ++npc) {
        EXPECT_EQ(npc, screen.slotOf(npc));
    }
    // Inside the in-game menu the host draws the title.
    EXPECT_FALSE(screen.controlByTag("LBL_TITLE")->isVisible());
}

// TSL's ShowPartySelectionGUI can forbid cancelling: Back is disabled and
// Escape passes it over. The next ordinary opening has Back again.
TEST_F(P3Menus, party_selection_honours_the_scripts_cancel_flag) {
    Session session(engine, GameID::TSL, HudProfile::Default, false);
    PartySelection screen(session.game, session.services);
    screen.init();

    PartySelectionContext forced;
    forced.openedByScript = true;
    forced.allowCancel = false;
    screen.prepare(forced);
    EXPECT_TRUE(screen.controlByTag("BTN_BACK")->isDisabled());
    EXPECT_FALSE(screen.activateCancel());

    PartySelectionContext ordinary;
    EXPECT_TRUE(ordinary.allowCancel);
    screen.prepare(ordinary);
    EXPECT_FALSE(screen.controlByTag("BTN_BACK")->isDisabled());
}

// Item 27: the alignment bar is vertical; its marker was sized from the track
// height as if horizontal and drew as a bar across the screen.
TEST_F(P3Menus, vertical_slider_moves_along_its_height) {
    GUIClock pulsingAlpha;
    Tooltip tooltip(engine.options().graphics);
    GUI gui(engine.options().graphics, engine.sceneModule().graphs(), engine.graphicsModule().services(),
            engine.resourceModule().services(), pulsingAlpha, tooltip);
    auto control = gui.newControl(ControlType::Slider, "SLD_ALIGN");
    auto &slider = static_cast<Slider &>(*control);
    slider.setExtent({0, 0, 20, 200});
    EXPECT_TRUE(slider.isVertical());
    // Upstream's Slider (GUI library) places a vertical thumb from the top
    // down; the alignment meter turns its value round (CharacterMenu).
    slider.setExtent({0, 0, 200, 20});
    EXPECT_FALSE(slider.isVertical());
}

// Item 25: K2 menus fill a wide screen (Widescreen mode).
TEST_F(P3Menus, widescreen_stretches_frames_and_keeps_pictures) {
    auto &graphics = engine.options().graphics;
    auto saved = std::make_pair(graphics.width, graphics.height);
    GUIClock pulsingAlpha;
    Tooltip tooltip(engine.options().graphics);
    GUI gui(graphics, engine.sceneModule().graphs(), engine.graphicsModule().services(),
            engine.resourceModule().services(), pulsingAlpha, tooltip);
    gui.setResolution(800, 600);
    gui.setScaling(IGUI::ScalingMode::Widescreen);
    auto extent = Gff::Builder().field(Gff::Field::newInt("WIDTH", 800)).field(Gff::Field::newInt("HEIGHT", 600)).build();
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "ROOT"))
                    .field(Gff::Field::newStruct("EXTENT", extent))
                    .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
                    .build();
    graphics.width = 1920;
    graphics.height = 1080;
    gui.load(*root);
    auto add = [&](const char *tag, ControlType type, Control::Extent authored) {
        generated::GUI_CONTROLS definition;
        definition.CONTROLTYPE = static_cast<int>(type);
        definition.TAG = tag;
        definition.EXTENT.LEFT = authored.left;
        definition.EXTENT.TOP = authored.top;
        definition.EXTENT.WIDTH = authored.width;
        definition.EXTENT.HEIGHT = authored.height;
        auto control = std::shared_ptr<Control>(gui.newControl(type, tag));
        control->load(definition);
        gui.addControlToBack(control, IGUI::ControlCoordinates::Authored);
        return control;
    };
    auto bar = add("LBL_BAR1", ControlType::Label, {61, 105, 678, 14});
    auto portrait = add("LBL_CHAR0", ControlType::Label, {118, 135, 80, 80});
    auto alignment = add("SLD_ALIGN", ControlType::Slider, {96, 190, 64, 256});
    auto logo = add("LBL_GAMELOGO", ControlType::Label, {310, 0, 330, 330});

    // The root fills the screen; a strip stretches on each axis.
    EXPECT_NEAR(1920, gui.rootControl().extent().width, 1);
    EXPECT_NEAR(1080, gui.rootControl().extent().height, 1);
    EXPECT_NEAR(146, bar->extent().left, 1);
    EXPECT_NEAR(1627, bar->extent().width, 1);
    EXPECT_NEAR(189, bar->extent().top, 1);
    // A portrait keeps its aspect at the limiting-axis size, on its place.
    EXPECT_NEAR(144, portrait->extent().width, 1);
    EXPECT_NEAR(144, portrait->extent().height, 1);
    EXPECT_NEAR(307, portrait->extent().left, 1);
    EXPECT_NEAR(243, portrait->extent().top, 1);
    // So does a vertical track.
    EXPECT_NEAR(115, alignment->extent().width, 1);
    EXPECT_NEAR(460, alignment->extent().height, 1);
    // A large picture stretches unless its screen says otherwise.
    EXPECT_NEAR(792, logo->extent().width, 1);
    gui.setControlKeepsAspect("LBL_GAMELOGO", true);
    gui.refreshLayout();
    EXPECT_NEAR(594, logo->extent().width, 1);
    EXPECT_NEAR(594, logo->extent().height, 1);

    // At the authored aspect the layout is the uniform scaled one.
    graphics.width = 1600;
    graphics.height = 1200;
    gui.refreshLayout();
    EXPECT_NEAR(236, portrait->extent().left, 1);
    EXPECT_NEAR(160, portrait->extent().width, 1);
    EXPECT_NEAR(1356, bar->extent().width, 1);

    graphics.width = saved.first;
    graphics.height = saved.second;
}


TEST_F(P3Menus, hub_departure_rechecks_plot_selectability_at_confirmation_but_honors_forced_crew) {
    Session session(engine, GameID::KotOR, HudProfile::K2, true);
    session.game.initLocalServices();
    auto area = session.game.newArea();
    TestGameModule::setActiveModuleArea(session.game, area);
    TestGameModule::setActiveModuleName(session.game, "ebo_m12aa");
    auto player = session.game.newCreature();
    auto companion = session.game.newCreature();
    auto manualChoice = session.game.newCreature();
    player->setCurrentHitPoints(10);
    companion->setCurrentHitPoints(10);
    manualChoice->setCurrentHitPoints(10);
    area->add(player);
    area->add(companion);
    area->add(manualChoice);
    session.game.party().addMember(kNpcPlayer, player);
    session.game.party().setPlayer(player);
    ASSERT_TRUE(session.game.party().addAvailableMember(1, companion));
    ASSERT_TRUE(session.game.party().addMember(1, companion));
    ASSERT_TRUE(session.game.party().addAvailableMember(2, manualChoice));
    auto [host, peer] = net::createLoopbackPair();
    CoopConfig config;
    config.role = CoopRole::Host;
    session.game.setCoopSession(std::make_shared<CoopSession>(session.game, config, std::move(host)));
    PartySelection screen(session.game, session.services);
    screen.init();
    screen.prepare(PartySelectionContext());
    ASSERT_TRUE(screen.isNpcAdded(1));
    screen.clickNpc(2);
    screen.clickAccept();
    ASSERT_TRUE(screen.isNpcAdded(2));
    TestGameModule::setCurrentScreen(session.game, static_cast<int>(Game::Screen::PartySelection));
    ASSERT_TRUE(session.game.party().setRosterSelectable({RosterKind::Npc, 1}, false));
    screen.clickDone();
    EXPECT_EQ(Game::Screen::PartySelection, session.game.currentScreen())
        << "a plot restriction changed after the picker opened; departure must not commit";
    EXPECT_EQ(companion, session.game.party().getMemberByNPC(1));
    EXPECT_FALSE(screen.isNpcAdded(1));
    EXPECT_TRUE(screen.isNpcAdded(2)) << "the still-valid manual choice survives refresh";
    screen.clickDone();
    EXPECT_EQ(Game::Screen::InGame, session.game.currentScreen());
    EXPECT_EQ(nullptr, session.game.party().getMemberByNPC(1));
    EXPECT_EQ(manualChoice, session.game.party().getMemberByNPC(2));

    PartySelectionContext forced;
    forced.forceNpc1 = 2;
    ASSERT_TRUE(session.game.party().setRosterSelectable({RosterKind::Npc, 2}, false));
    screen.prepare(forced);
    ASSERT_TRUE(screen.isNpcAdded(2));
    TestGameModule::setCurrentScreen(session.game, static_cast<int>(Game::Screen::PartySelection));
    screen.clickDone();
    EXPECT_EQ(Game::Screen::InGame, session.game.currentScreen())
        << "the current native forced roster overrides selectability";

    screen.prepare(forced);
    TestGameModule::setCurrentScreen(session.game, static_cast<int>(Game::Screen::PartySelection));
    ASSERT_TRUE(session.game.party().setRosterAvailable({RosterKind::Npc, 2}, false));
    screen.clickDone();
    EXPECT_EQ(Game::Screen::PartySelection, session.game.currentScreen())
        << "even a forced slot cannot resurrect unavailable crew";
    ASSERT_TRUE(screen.isNpcAdded(2));
    screen.clickDone();
    EXPECT_EQ(Game::Screen::PartySelection, session.game.currentScreen());
    EXPECT_TRUE(screen.isNpcAdded(2));
    EXPECT_EQ(manualChoice, session.game.party().getMemberByNPC(2));
    session.game.setCoopSession(nullptr);
}

TEST_F(P3Menus, party_picker_honors_script_cancel_flag_and_restores_ordinary_back) {
    Session session(engine, GameID::KotOR, HudProfile::K2, true);
    PartySelection screen(session.game, session.services);
    screen.init();
    PartySelectionContext forced;
    forced.forceNpc1 = 1;
    forced.forceNpc2 = 2;
    forced.allowCancel = false;
    screen.prepare(forced);
    TestGameModule::setCurrentScreen(session.game, static_cast<int>(Game::Screen::PartySelection));
    ASSERT_TRUE(screen.controlByTag("BTN_BACK")->isDisabled());
    EXPECT_FALSE(screen.activateCancel()) << "Escape must not bypass an authored forced picker";
    screen.controlByTag("BTN_BACK")->handleClick(0, 0);
    EXPECT_EQ(Game::Screen::PartySelection, session.game.currentScreen());
    EXPECT_TRUE(screen.isNpcAdded(1));
    EXPECT_TRUE(screen.isNpcAdded(2));
    screen.clickNpc(1);
    screen.clickAccept();
    EXPECT_TRUE(screen.isNpcAdded(1)) << "the forced seat cannot be removed";
    screen.clickNpc(3);
    screen.clickAccept();
    EXPECT_FALSE(screen.isNpcAdded(3)) << "forced companions consume both seats";
    EXPECT_EQ(0, session.game.party().getSize()) << "preparing/editing the picker is not confirmation";

    screen.prepare(PartySelectionContext());
    EXPECT_FALSE(screen.controlByTag("BTN_BACK")->isDisabled());
    EXPECT_TRUE(screen.activateCancel());
    EXPECT_EQ(Game::Screen::InGame, session.game.currentScreen());
    EXPECT_EQ(0, session.game.party().getSize());
}

// #166: K1's ShowPartySelectionGUI has no cancel flag, but Escape on the Endar
// Spire picker left Trask (forced NPC 0) out of the party. A forced companion
// not yet in the party joins only through Done.
TEST_F(P3Menus, k1_forced_companion_outside_the_party_cannot_be_cancelled_away) {
    Session session(engine, GameID::KotOR, HudProfile::K2, true);
    PartySelection screen(session.game, session.services);
    screen.init();
    PartySelectionContext trask;
    trask.forceNpc1 = 0;
    ASSERT_TRUE(trask.allowCancel);
    screen.prepare(trask);
    TestGameModule::setCurrentScreen(session.game, static_cast<int>(Game::Screen::PartySelection));
    EXPECT_TRUE(screen.controlByTag("BTN_BACK")->isDisabled());
    EXPECT_FALSE(screen.activateCancel()) << "Escape must not leave the forced companion out";
    EXPECT_EQ(Game::Screen::PartySelection, session.game.currentScreen());

    // Already in the party, the forced companion stays whatever Back does.
    auto member = session.game.newCreature();
    ASSERT_TRUE(session.game.party().addAvailableMember(0, member));
    ASSERT_TRUE(session.game.party().addMember(0, member));
    screen.prepare(trask);
    EXPECT_FALSE(screen.controlByTag("BTN_BACK")->isDisabled());
    EXPECT_TRUE(screen.activateCancel());
    EXPECT_EQ(Game::Screen::InGame, session.game.currentScreen());
}

TEST_F(P3Menus, k1_equipment_menu_loads_when_modded_layout_omits_party_arrows) {
    // Modded K1 UI layouts (e.g. widescreen / K1CP Override/equip.gui) may omit
    // BTN_CHARLEFT and BTN_CHARRIGHT. Equipment::onGUILoaded and
    // PresentationGUI::turnK1PartyArrowRight must tolerate their absence.
    std::vector<LayoutGUIs::Entry> equipEntries;
    for (auto tag : {"BTN_BACK", "BTN_EQUIP", "BTN_CHANGE1", "BTN_CHANGE2",
                     "BTN_INV_IMPLANT", "BTN_INV_HEAD", "BTN_INV_HANDS", "BTN_INV_ARM_L",
                     "BTN_INV_BODY", "BTN_INV_ARM_R", "BTN_INV_WEAP_L", "BTN_INV_BELT",
                     "BTN_INV_WEAP_R"}) {
        equipEntries.push_back({tag, ControlType::Button, {10, 10, 56, 56}});
    }
    for (auto tag : {"LBL_CANTEQUIP", "LBL_SLOTNAME",
                     "LBL_INV_IMPLANT", "LBL_INV_HEAD", "LBL_INV_HANDS", "LBL_INV_ARM_L",
                     "LBL_INV_BODY", "LBL_INV_ARM_R", "LBL_INV_WEAP_L", "LBL_INV_BELT",
                     "LBL_INV_WEAP_R"}) {
        equipEntries.push_back({tag, ControlType::Label, {10, 10, 56, 56}});
    }
    equipEntries.push_back({"LB_DESC", ControlType::ListBox, {10, 200, 200, 100}});
    equipEntries.push_back({"LB_ITEMS", ControlType::ListBox, {220, 200, 200, 100}});

    LayoutGUIs guis(engine, {{"equip", equipEntries}});
    PresentationServices presentation {
        guis,
        engine.services().resource.textures,
        engine.services().audio.mixer,
        engine.services().game.guiSounds};

    Equipment screen(GameID::KotOR, engine.options().graphics, presentation,
                     engine.services().resource.strings, nullptr, {});
    EXPECT_NO_THROW(screen.init());
}
