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

// The workbench (item upgrade screen) under the K2 HUD in a K1 game: K2's
// layouts, K1's rules. The layouts are fakes holding exactly the control tags
// K2's upgradesel_p, upgradeitems_p and upgrade_p author (no game data here).

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "reone/game/game.h"
#include "reone/game/gui/crafting.h"
#include "reone/game/gui/upgrade.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/party.h"
#include "reone/gui/gui.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"

#include <map>
#include <set>

using namespace reone;
using namespace reone::game;
using namespace reone::gui;
using namespace reone::resource;
using namespace testing;

namespace {

constexpr int kPistol = 12;
constexpr int kSaber = 8;
constexpr int kUpgradeItem = 13;

struct Tag {
    std::string tag;
    ControlType type;
};

ControlType typeOf(const std::string &tag) {
    if (tag.rfind("BTN_", 0) == 0) {
        return ControlType::Button;
    }
    if (tag.rfind("LB_", 0) == 0) {
        return ControlType::ListBox;
    }
    return ControlType::Label;
}

std::vector<Tag> tagsOf(const std::vector<std::string> &names) {
    std::vector<Tag> tags;
    for (const auto &name : names) {
        tags.push_back({name, typeOf(name)});
    }
    return tags;
}

// The controls of K2's upgradesel_p, upgradeitems_p and upgrade_p.
const std::vector<std::string> kK2Select {
    "BTN_RANGED", "BTN_LIGHTSABER", "BTN_MELEE", "BTN_ARMOR", "LBL_TITLE", "BTN_UPGRADEITEMS", "BTN_BACK",
    "BTN_CREATEITEMS", "LB_DESCRIPTION", "LB_UPGRADELIST", "BTN_ALL", "LBL_TITLE2"};
const std::vector<std::string> kK2Items {"LB_ITEMS", "LB_DESCRIPTION", "LBL_TITLE", "BTN_UPGRADEITEM", "BTN_BACK"};
const std::vector<std::string> kK2Upgrade {
    "LB_ITEMS", "3D_MODEL", "3D_MODEL_LS", "LBL_UPGRADE33", "LBL_UPGRADE31", "LBL_UPGRADE32", "BTN_UPGRADE33",
    "BTN_UPGRADE31", "BTN_UPGRADE32", "LBL_PROPERTY", "LBL_SLOTNAME", "BTN_ASSEMBLE", "LBL_TITLE", "BTN_BACK",
    "LBL_UPGRADE31_LS", "LBL_UPGRADE32_LS", "LBL_UPGRADE33_LS", "BTN_UPGRADE31_LS", "BTN_UPGRADE32_LS",
    "BTN_UPGRADE33_LS", "LBL_UPGRADE34_LS", "LBL_UPGRADE35_LS", "LBL_UPGRADE36_LS", "BTN_UPGRADE34_LS",
    "BTN_UPGRADE35_LS", "BTN_UPGRADE36_LS", "LB_DESC", "BTN_OK", "LBL_TITLE2"};

// K1's own layouts of the same screens.
const std::vector<std::string> kK1Select {
    "BTN_LIGHTSABER", "BTN_RANGED", "BTN_MELEE", "BTN_ARMOR", "LBL_LSABER", "LBL_RANGED", "LBL_MELEE", "LBL_ARMOR",
    "LBL_TITLE", "BTN_UPGRADEITEMS", "BTN_BACK"};
const std::vector<std::string> kK1Items {"LB_ITEMS", "LB_DESCRIPTION", "BTN_UPGRADEITEM", "BTN_BACK"};
const std::vector<std::string> kK1Upgrade {
    "LB_ITEMS", "3D_MODEL", "3D_MODEL_LS", "LBL_PROPERTY", "LBL_SLOTNAME", "BTN_ASSEMBLE", "LBL_TITLE", "BTN_BACK",
    "LBL_DESCBG", "LBL_DESCBG_LS", "LBL_LSSLOTNAME", "LBL_UPGRADES", "LBL_UPGRADE_COUNT", "LB_DESC", "LB_DESC_LS",
    "BTN_UPGRADE31", "BTN_UPGRADE32", "BTN_UPGRADE33", "BTN_UPGRADE41", "BTN_UPGRADE42", "BTN_UPGRADE43",
    "BTN_UPGRADE44", "LBL_UPGRADE31", "LBL_UPGRADE32", "LBL_UPGRADE33", "LBL_UPGRADE41", "LBL_UPGRADE42",
    "LBL_UPGRADE43", "LBL_UPGRADE44"};

/** Serves the named layouts, counting what was asked of it. */
class LayoutGUIs : public IGUIs {
public:
    LayoutGUIs(TestEngine &engine, std::map<std::string, std::vector<Tag>> layouts) :
        _engine(engine), _layouts(std::move(layouts)) {}

    void clear() override {}
    void updateClock(float dt) override { _pulsingAlpha.update(dt); }
    void setFillRules(FillRules) override {}
    void setSmallFonts(bool) override {}
    std::string fontName(const std::string &baseFont) const override { return Control::fontName(baseFont, false); }
    Tooltip &tooltip() override { return _tooltipState; }

    std::shared_ptr<IGUI> get(const std::string &name, std::function<void(IGUI &)> preload) override {
        requested.push_back(name);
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
        int id = 0;
        for (const auto &entry : layout->second) {
            generated::GUI_CONTROLS definition;
            definition.CONTROLTYPE = static_cast<int>(entry.type);
            definition.TAG = entry.tag;
            definition.ID = id++;
            definition.EXTENT = generated::GUI_EXTENT {20, 50, 10 * id, 100};
            definition.HILIGHT.emplace();
            if (entry.type == ControlType::ListBox) {
                // A list the layout authors a proto item for.
                generated::GUI_CONTROLS_PROTOITEM proto;
                proto.CONTROLTYPE = static_cast<int>(ControlType::Label);
                proto.TAG = "PROTOITEM";
                proto.EXTENT = generated::GUI_EXTENT {20, 0, 0, 100};
                definition.PROTOITEM = std::move(proto);
            }
            auto control = std::shared_ptr<Control>(gui->newControl(entry.type, entry.tag));
            control->load(definition);
            gui->addControlToBack(control, IGUI::ControlCoordinates::Authored);
        }
        return gui;
    }

    std::vector<std::string> requested;

private:
    TestEngine &_engine;
    GUIClock _pulsingAlpha;
    std::map<std::string, std::vector<Tag>> _layouts;
    graphics::GraphicsOptions _tooltipOptions;
    Tooltip _tooltipState{_tooltipOptions};
};

std::shared_ptr<TwoDA> baseItems() {
    TwoDA::Builder builder;
    builder.columns({"equipableslots", "itemclass", "weapontype", "stacking"});
    for (int i = 0; i <= kUpgradeItem; ++i) {
        if (i == kPistol) {
            builder.row({"0x00030", "w_blstrpstl", "4", "1"});
        } else if (i == kSaber) {
            builder.row({"0x00030", "w_lghtsbr", "1", "1"});
        } else {
            builder.row({"", "", "", ""});
        }
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> upgradeRows() {
    TwoDA::Builder builder;
    builder.columns({"label", "template", "upgradetype"});
    builder.row({"Rubat_crystal", "G_W_SBRCRSTL01", "0"});
    builder.row({"Damind_crystal", "G_W_SBRCRSTL02", "0"});
    builder.row({"Scope", "G_I_UPGRADE001", "4"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> crystalRows() {
    TwoDA::Builder builder;
    builder.columns({"template", "doublemdlvar", "shortmdlvar", "longmdlvar"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> appearanceRows() {
    std::vector<std::string> columns;
    for (char look = 'a'; look <= 'n'; ++look) {
        columns.push_back(std::string("model") + look);
        columns.push_back(std::string("tex") + look);
    }
    TwoDA::Builder builder;
    builder.columns(columns);
    for (int row = 0; row <= 140; ++row) {
        builder.row(std::vector<std::string>(columns.size(), ""));
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

struct Workbench {
    LayoutGUIs mainGuis;
    LayoutGUIs k2Guis;
    GUIServices guiServices;
    ServicesView services;
    GameOptions gameOptions;
    OptionsView options;
    StubConsole console;
    Game game;
    std::shared_ptr<Area> area;
    std::shared_ptr<Creature> player;

    Workbench(TestEngine &engine, HudProfile hud, bool withK2Set) :
        mainGuis(engine, hud == HudProfile::K2 ? std::map<std::string, std::vector<Tag>> {}
                                                : std::map<std::string, std::vector<Tag>> {{"upgradesel", tagsOf(kK1Select)}, {"upgradeitems", tagsOf(kK1Items)}, {"upgrade", tagsOf(kK1Upgrade)}}),
        k2Guis(engine, {{"upgradesel_p", tagsOf(kK2Select)}, {"upgradeitems_p", tagsOf(kK2Items)}, {"upgrade_p", tagsOf(kK2Upgrade)}}),
        guiServices(mainGuis, withK2Set ? &k2Guis : nullptr, withK2Set ? &engine.services().resource : nullptr),
        services(engine.services().game, engine.services().movie, engine.services().audio,
                 engine.services().graphics, engine.services().scene, guiServices,
                 engine.services().script, engine.services().resource, engine.services().system),
        options(gameOptions, engine.options().graphics, engine.options().audio),
        game(GameID::KotOR, "", options, services, console) {
        gameOptions.hud = hud;
        game.initLocalServices();
        area = game.newArea();
        TestGameModule::setActiveModuleArea(game, area);
        player = game.newCreature();
        player->setTag("player");
        area->add(player);
        game.party().addMember(kNpcPlayer, player);
        game.party().setPlayer(player);
    }

    // An item as a template gives it: a property for the upgrade.2da row, or none.
    std::shared_ptr<Item> makeItem(const std::string &tag, int baseItem, std::optional<int> upgradeRow) {
        std::vector<std::shared_ptr<Gff>> properties;
        if (upgradeRow) {
            Gff::Builder property;
            property.type(0)
                .field(Gff::Field::newWord("PropertyName", 0))
                .field(Gff::Field::newWord("CostValue", 0))
                .field(Gff::Field::newByte("UpgradeType", static_cast<uint8_t>(*upgradeRow)));
            properties.push_back(property.build());
        }
        auto gff = Gff::Builder()
                       .field(Gff::Field::newCExoString("Tag", tag))
                       .field(Gff::Field::newResRef("TemplateResRef", tag))
                       .field(Gff::Field::newInt("BaseItem", baseItem))
                       .field(Gff::Field::newDword("AddCost", 100))
                       .field(Gff::Field::newDword("Cost", 100))
                       .field(Gff::Field::newByte("Plot", 0))
                       .field(Gff::Field::newWord("StackSize", 1))
                       .field(Gff::Field::newList("PropertiesList", std::move(properties)))
                       .build();
        auto item = game.newItem();
        item->deserialize(*gff, SerializedIdentityContext::templateResource(tag));
        return item;
    }

    // A blaster whose first property is a scope upgrade slot, a K1 ranged item.
    std::shared_ptr<Item> blaster() {
        return makeItem("g_w_blstrpstl005", kPistol, 2);
    }
};

class K2Workbench : public Test {
protected:
    TestEngine &engine {testEngine()};

    void SetUp() override {
        EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
        EXPECT_CALL(static_cast<MockFonts &>(engine.services().resource.fonts), get(_)).Times(AnyNumber());
        EXPECT_CALL(engine.resourceModule().strings(), getText(_)).Times(AnyNumber());
        EXPECT_CALL(engine.resourceModule().audioClips(), get(_)).Times(AnyNumber());
        ON_CALL(engine.resourceModule().twoDas(), get("baseitems")).WillByDefault(Return(baseItems()));
        ON_CALL(engine.resourceModule().twoDas(), get("upgrade")).WillByDefault(Return(upgradeRows()));
        ON_CALL(engine.resourceModule().twoDas(), get("upcrystals")).WillByDefault(Return(crystalRows()));
        ON_CALL(engine.resourceModule().twoDas(), get("appearance")).WillByDefault(Return(appearanceRows()));
    }

    static bool visible(ItemUpgradePanel &panel, const std::string &tag) {
        auto control = panel.controlByTag(tag);
        return control && control->isVisible();
    }

    static std::set<std::string> shownSlotButtons(ItemUpgradePanel &panel) {
        std::set<std::string> shown;
        for (const char *tag : {"BTN_UPGRADE31", "BTN_UPGRADE32", "BTN_UPGRADE33", "BTN_UPGRADE31_LS", "BTN_UPGRADE32_LS",
                                "BTN_UPGRADE33_LS", "BTN_UPGRADE34_LS", "BTN_UPGRADE35_LS", "BTN_UPGRADE36_LS"}) {
            if (visible(panel, tag)) {
                shown.insert(tag);
            }
        }
        return shown;
    }
};

} // namespace

TEST_F(K2Workbench, the_k2_hud_in_a_k1_game_loads_k2s_workbench_layouts_and_binds_them) {
    Workbench bench(engine, HudProfile::K2, true);
    // The game's own set has no layout of these names; the screen must come
    // from the K2 set, or it fails to load.
    UpgradeSelectionGUI screen(bench.game, bench.services);
    ASSERT_NO_THROW(screen.init());
    EXPECT_THAT(bench.k2Guis.requested, UnorderedElementsAre("upgradesel_p", "upgradeitems_p", "upgrade_p"));
    EXPECT_TRUE(bench.mainGuis.requested.empty());

    // K2's filter page is the K1 workbench's page now: its filter buttons and
    // list are bound; K1's kind labels do not exist on it.
    for (const char *tag : {"BTN_ALL", "BTN_LIGHTSABER", "BTN_RANGED", "BTN_MELEE", "BTN_ARMOR", "LB_UPGRADELIST", "LB_DESCRIPTION", "BTN_UPGRADEITEMS"}) {
        EXPECT_TRUE(screen.controlByTag(tag)) << tag;
    }
    EXPECT_FALSE(screen.controlByTag("LBL_LSABER"));

    // K1 has no item creation at its workbench: K2's Create Items stays hidden.
    screen.open(UpgradeScreenRequest {});
    EXPECT_FALSE(screen.controlByTag("BTN_CREATEITEMS")->isVisible());
    EXPECT_TRUE(screen.controlByTag("BTN_CREATEITEMS")->isDisabled());
}

TEST_F(K2Workbench, an_upgradable_item_is_listed_on_k2s_filter_page_by_k1s_rules) {
    Workbench bench(engine, HudProfile::K2, true);
    UpgradeSelectionGUI screen(bench.game, bench.services);
    screen.init();
    // Nothing to upgrade yet: the upgrade button is greyed.
    screen.open(UpgradeScreenRequest {});
    EXPECT_TRUE(screen.controlByTag("BTN_UPGRADEITEMS")->isDisabled());

    // A K1 blaster with a scope slot (K1's upgrade property) is listed.
    bench.player->addItem(bench.blaster());
    screen.open(UpgradeScreenRequest {});
    EXPECT_FALSE(screen.controlByTag("BTN_UPGRADEITEMS")->isDisabled());
}

TEST_F(K2Workbench, k1_slots_fill_k2s_slot_buttons_by_kind) {
    Workbench bench(engine, HudProfile::K2, true);
    ItemUpgradePanel panel(bench.game, bench.services);
    ASSERT_NO_THROW(panel.init());
    const auto item = bench.blaster();
    const auto open = [&](UpgradableType type) {
        panel.open(bench.game.newItemClone(*item), type, nullptr, [](std::shared_ptr<Item>) {});
        return shownSlotButtons(panel);
    };
    using Buttons = std::set<std::string>;
    // A lightsaber has three slots, which K2 draws in its lightsaber set.
    EXPECT_EQ((Buttons {"BTN_UPGRADE31_LS", "BTN_UPGRADE32_LS", "BTN_UPGRADE33_LS"}), open(UpgradableType::Lightsaber));
    // A ranged weapon has four: K2's plain row has three, so it takes the first four of the set of six.
    EXPECT_EQ((Buttons {"BTN_UPGRADE31_LS", "BTN_UPGRADE32_LS", "BTN_UPGRADE33_LS", "BTN_UPGRADE34_LS"}), open(UpgradableType::Ranged));
    EXPECT_EQ((Buttons {"BTN_UPGRADE31", "BTN_UPGRADE32", "BTN_UPGRADE33"}), open(UpgradableType::Melee));
    EXPECT_EQ((Buttons {"BTN_UPGRADE31", "BTN_UPGRADE32"}), open(UpgradableType::Armor));

    // K2's layout has one description and K2's OK button, shown only with a list.
    EXPECT_TRUE(visible(panel, "LB_DESC"));
    EXPECT_FALSE(visible(panel, "BTN_OK"));
    EXPECT_FALSE(visible(panel, "LB_ITEMS"));
}

TEST_F(K2Workbench, a_lightsaber_crystal_slot_opens_k2s_list_with_ok) {
    Workbench bench(engine, HudProfile::K2, true);
    ItemUpgradePanel panel(bench.game, bench.services);
    panel.init();
    panel.open(bench.game.newItemClone(*bench.blaster()), UpgradableType::Lightsaber, nullptr, [](std::shared_ptr<Item>) {});
    // A power crystal slot lists the party's crystals (here: none, and the empty entry).
    panel.controlByTag("BTN_UPGRADE31_LS")->handleClick(0, 0);
    EXPECT_TRUE(visible(panel, "LB_ITEMS"));
    EXPECT_TRUE(visible(panel, "BTN_OK"));
    EXPECT_FALSE(visible(panel, "BTN_UPGRADE31_LS"));
    EXPECT_FALSE(visible(panel, "BTN_ASSEMBLE"));
}

TEST_F(K2Workbench, the_guest_bench_takes_the_same_k2_layouts_and_hides_create_items_without_crafting) {
    Workbench bench(engine, HudProfile::K2, true);
    GuestBenchGUI screen(bench.game, bench.services);
    ASSERT_NO_THROW(screen.init());
    EXPECT_TRUE(bench.mainGuis.requested.empty());
    EXPECT_FALSE(bench.k2Guis.requested.empty());
    EXPECT_FALSE(screen.controlByTag("BTN_CREATEITEMS")->isVisible());
}

TEST_F(K2Workbench, the_k1_hud_keeps_k1s_workbench_layouts) {
    Workbench bench(engine, HudProfile::K1, false);
    UpgradeSelectionGUI screen(bench.game, bench.services);
    ASSERT_NO_THROW(screen.init());
    EXPECT_THAT(bench.mainGuis.requested, UnorderedElementsAre("upgradesel", "upgradeitems", "upgrade"));
    EXPECT_TRUE(screen.controlByTag("LBL_LSABER"));

    ItemUpgradePanel panel(bench.game, bench.services);
    ASSERT_NO_THROW(panel.init());
    panel.open(bench.game.newItemClone(*bench.blaster()), UpgradableType::Ranged, nullptr, [](std::shared_ptr<Item>) {});
    using Buttons = std::set<std::string>;
    Buttons shown;
    for (const char *tag : {"BTN_UPGRADE41", "BTN_UPGRADE42", "BTN_UPGRADE43", "BTN_UPGRADE44"}) {
        if (visible(panel, tag)) {
            shown.insert(tag);
        }
    }
    EXPECT_EQ((Buttons {"BTN_UPGRADE41", "BTN_UPGRADE42", "BTN_UPGRADE43", "BTN_UPGRADE44"}), shown);
}

// --- The harness `upgrade` command ----------------------------------------------
// install, remove and list take an item through the same panel the workbench
// shows, so these go through the console as a route does.

namespace {

std::shared_ptr<Gff> upgradeTemplate(const std::string &tag) {
    return Gff::Builder()
        .field(Gff::Field::newCExoString("Tag", tag))
        .field(Gff::Field::newResRef("TemplateResRef", tag))
        .field(Gff::Field::newInt("BaseItem", kUpgradeItem))
        .field(Gff::Field::newWord("StackSize", 1))
        .field(Gff::Field::newList("PropertiesList", {}))
        .build();
}

} // namespace

class UpgradeCommand : public K2Workbench {
protected:
    void SetUp() override {
        K2Workbench::SetUp();
        // An installed upgrade's property is listed in the item's description: a property the table names no text for.
        TwoDA::Builder propertyDefinitions;
        propertyDefinitions.columns({"name", "subtyperesref", "costtableresref", "param1resref"}).row({"", "", "", ""});
        ON_CALL(engine.resourceModule().twoDas(), get("itempropdef")).WillByDefault(Return(std::shared_ptr<TwoDA>(propertyDefinitions.build())));
        // The slots show the upgrades an item holds made afresh from their templates.
        for (const char *tag : {"g_w_sbrcrstl01", "g_w_sbrcrstl02", "g_i_upgrade001"}) {
            ON_CALL(engine.resourceModule().gffs(), get(tag, ResType::Uti)).WillByDefault(Return(upgradeTemplate(tag)));
        }
    }

    // The refusal of one command, or blank when it was done.
    static std::string refusalOf(Workbench &bench, std::vector<std::string> args) {
        try {
            bench.console.execute("upgrade", std::move(args));
        } catch (const std::runtime_error &error) {
            return error.what();
        }
        return "";
    }

    static bool said(const Workbench &bench, const std::string &text) {
        return std::any_of(bench.console.lines.begin(), bench.console.lines.end(), [&text](const std::string &line) {
            return line.find(text) != std::string::npos;
        });
    }
};

TEST_F(UpgradeCommand, a_crystal_is_fitted_into_a_lightsaber_power_slot_as_the_workbench_does) {
    Workbench bench(engine, HudProfile::K1, false);
    TestGameModule::initConsole(bench.game);
    bench.player->addItem(bench.makeItem("saber", kSaber, 0));
    bench.player->addItem(bench.makeItem("g_w_sbrcrstl01", kUpgradeItem, std::nullopt));
    ASSERT_TRUE(bench.player->getItemByTag("saber"));

    ASSERT_EQ("", refusalOf(bench, {"install", "saber", "0", "g_w_sbrcrstl01"}));
    EXPECT_TRUE(said(bench, "upgrade install OK saber slot 0 <- g_w_sbrcrstl01"));
    EXPECT_TRUE(said(bench, "slot 0 (type 0, i_powerc): g_w_sbrcrstl01"));
    // The crystal is the item's now, in the item's record of its rows.
    EXPECT_TRUE(bench.player->getItemByTag("saber")->isUpgradeInstalled(0));
    EXPECT_FALSE(bench.player->getItemByTag("g_w_sbrcrstl01"));

    // Listing shows the crystal in the slot, and changes nothing.
    bench.console.lines.clear();
    ASSERT_EQ("", refusalOf(bench, {"list", "saber"}));
    EXPECT_TRUE(said(bench, "slot 0 (type 0, i_powerc): g_w_sbrcrstl01"));
    EXPECT_TRUE(said(bench, "slot 2 (type 0, i_powerc): empty"));
    EXPECT_TRUE(bench.player->getItemByTag("saber")->isUpgradeInstalled(0));
}

TEST_F(UpgradeCommand, a_wrong_slot_or_kind_is_refused_and_nothing_moves) {
    Workbench bench(engine, HudProfile::K1, false);
    TestGameModule::initConsole(bench.game);
    bench.player->addItem(bench.makeItem("saber", kSaber, 0));
    bench.player->addItem(bench.makeItem("g_w_sbrcrstl01", kUpgradeItem, std::nullopt));
    bench.player->addItem(bench.makeItem("g_i_upgrade001", kUpgradeItem, std::nullopt));

    // A scope is no lightsaber crystal.
    EXPECT_THAT(refusalOf(bench, {"install", "saber", "0", "g_i_upgrade001"}), HasSubstr("does not fit slot 0"));
    // The colour slot holds no colour crystal here to change; a slot past the last is no slot.
    EXPECT_THAT(refusalOf(bench, {"install", "saber", "1", "g_w_sbrcrstl01"}), HasSubstr("slot 1"));
    EXPECT_THAT(refusalOf(bench, {"install", "saber", "7", "g_w_sbrcrstl01"}), HasSubstr("no slot 7"));
    // An upgrade the party does not carry, and an item it does not have.
    EXPECT_THAT(refusalOf(bench, {"install", "saber", "2", "g_w_sbrcrstl02"}), HasSubstr("carries no g_w_sbrcrstl02"));
    EXPECT_THAT(refusalOf(bench, {"install", "no_such_item", "0", "g_w_sbrcrstl01"}), HasSubstr("no no_such_item"));
    EXPECT_THAT(refusalOf(bench, {"remove", "saber", "0"}), HasSubstr("is empty"));

    auto saber = bench.player->getItemByTag("saber");
    ASSERT_TRUE(saber);
    EXPECT_FALSE(saber->isUpgradeInstalled(0));
    EXPECT_TRUE(bench.player->getItemByTag("g_w_sbrcrstl01"));
    EXPECT_TRUE(bench.player->getItemByTag("g_i_upgrade001"));
}

TEST_F(UpgradeCommand, an_installed_crystal_comes_back_to_the_party_on_remove) {
    Workbench bench(engine, HudProfile::K1, false);
    TestGameModule::initConsole(bench.game);
    bench.player->addItem(bench.makeItem("saber", kSaber, 0));
    bench.player->addItem(bench.makeItem("g_w_sbrcrstl01", kUpgradeItem, std::nullopt));
    ASSERT_EQ("", refusalOf(bench, {"install", "saber", "0", "g_w_sbrcrstl01"}));
    ASSERT_EQ("", refusalOf(bench, {"remove", "saber", "0"}));
    EXPECT_FALSE(bench.player->getItemByTag("saber")->isUpgradeInstalled(0));
    EXPECT_TRUE(bench.player->getItemByTag("g_w_sbrcrstl01"));
}

TEST_F(UpgradeCommand, a_weapons_slot_takes_the_one_upgrade_of_its_row) {
    Workbench bench(engine, HudProfile::K1, false);
    TestGameModule::initConsole(bench.game);
    bench.player->addItem(bench.blaster());
    bench.player->addItem(bench.makeItem("g_i_upgrade001", kUpgradeItem, std::nullopt));
    bench.player->addItem(bench.makeItem("g_w_sbrcrstl01", kUpgradeItem, std::nullopt));

    // A crystal does not fit the scope's slot.
    EXPECT_THAT(refusalOf(bench, {"install", "g_w_blstrpstl005", "0", "g_w_sbrcrstl01"}), HasSubstr("does not fit slot 0"));
    ASSERT_EQ("", refusalOf(bench, {"install", "g_w_blstrpstl005", "0", "g_i_upgrade001"}));
    EXPECT_TRUE(bench.player->getItemByTag("g_w_blstrpstl005")->isUpgradeInstalled(2));
    EXPECT_FALSE(bench.player->getItemByTag("g_i_upgrade001"));
    EXPECT_THAT(refusalOf(bench, {"install", "g_w_blstrpstl005", "0", "g_i_upgrade001"}), HasSubstr("holds"));
}
