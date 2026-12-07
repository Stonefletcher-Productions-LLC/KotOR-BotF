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

// The icon chart of the feats and powers steps (#169): a feat picked out
// stays picked out while the chart scrolls, so Select chooses it, and a
// third quick click does not take back the feat a double click chose.

#include <gtest/gtest.h>

#include "reone/game/gui/chargen.h"
#include "reone/game/gui/chargen/feats.h"
#include "reone/game/gui/chargen/iconselection.h"
#include "reone/gui/control/iconchain.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/gui.h"
#include "reone/gui/tooltip.h"
#include "reone/resource/parser/gff/gui.h"

#include "../fixtures/engine.h"
#include "../fixtures/gui.h"

using namespace reone;
using namespace reone::game;
using namespace reone::gui;
using namespace testing;

namespace {

struct LocalGraphics {
    graphics::TestGraphicsModule module;

    LocalGraphics() { module.init(); }
};

// The feats step's chart, built by the chargen helper over a list as KotOR
// lays out LB_FEATS: five rows show, the chart holds more.
struct FeatChart {
    TestEngine &engine = testEngine();
    LocalGraphics localGraphics;
    graphics::GraphicsOptions options;
    GUIClock clock;
    Tooltip tooltip {options};
    GUI gui {options, engine.services().scene.graphs, localGraphics.module.services(), engine.services().resource, clock, tooltip};
    ListBox list {gui, engine.services().scene.graphs, localGraphics.module.services(), engine.services().resource};
    // The panel the helper adds the chart to: an unloaded GUI has no root.
    NiceMock<MockGUI> panel;
    std::shared_ptr<IconChain> chain;
    std::vector<std::string> focused;
    int focusCleared {0};
    std::vector<std::string> chosen;

    explicit FeatChart(int rows) :
        FeatChart(rows, stockList(), 1.0f) {}

    // A list as \p definition lays it out, on a canvas of \p authoredUnits
    // authored units to the stock unit.
    FeatChart(int rows, const resource::generated::GUI_CONTROLS &definition, float authoredUnits) {
        list.load(definition, false);

        panel.authoredUnits = authoredUnits;
        ON_CALL(panel, scale()).WillByDefault(Return(1.0f));
        ON_CALL(panel, newControl(ControlType::IconChain, _)).WillByDefault(Invoke([this](ControlType, std::string tag) {
            auto made = std::make_unique<IconChain>(gui, engine.services().scene.graphs, localGraphics.module.services(),
                                                    engine.services().resource);
            made->setTag(std::move(tag));
            return std::unique_ptr<Control>(std::move(made));
        }));

        IconSelectionCallbacks callbacks;
        callbacks.onItemFocus = [this](const std::string &tag) { focused.push_back(tag); };
        callbacks.onItemFocusCleared = [this]() { ++focusCleared; };
        callbacks.onItemDoubleClick = [this](const std::string &tag) { chosen.push_back(tag); };
        chain = addIconSelectionChain(panel, false, engine.services().resource.textures, "ICONCHAIN_FEATS", list, glm::vec3(1.0f),
                                      std::move(callbacks));
        chain->setColumnCount(kIconSelectionColumnCount);
        for (int row = 0; row < rows; ++row) {
            IconChain::Item item;
            item.tag = std::to_string(row);
            item.row = row;
            item.column = 0;
            item.state = IconChain::State::Selectable;
            chain->addItem(std::move(item));
        }
    }

    static resource::generated::GUI_CONTROLS stockList() {
        resource::generated::GUI_CONTROLS definition;
        definition.CONTROLTYPE = static_cast<int>(ControlType::ListBox);
        definition.EXTENT.WIDTH = 400;
        definition.EXTENT.HEIGHT = 300;
        resource::generated::GUI_CONTROLS_PROTOITEM proto;
        proto.CONTROLTYPE = static_cast<int>(ControlType::Button);
        proto.EXTENT.WIDTH = 400;
        proto.EXTENT.HEIGHT = 20;
        definition.PROTOITEM = std::move(proto);
        return definition;
    }
};

// LB_FEATS as a 1920x1080 layout pack draws it: the list enlarged to the
// pack's canvas, its prototype row left at stock coordinates, outside it.
resource::generated::GUI_CONTROLS packList() {
    resource::generated::GUI_CONTROLS definition;
    definition.CONTROLTYPE = static_cast<int>(ControlType::ListBox);
    definition.EXTENT.LEFT = 141;
    definition.EXTENT.TOP = 304;
    definition.EXTENT.WIDTH = 816;
    definition.EXTENT.HEIGHT = 610;
    definition.BORDER.DIMENSION = 2;
    definition.PADDING = 4;
    resource::generated::GUI_CONTROLS_PROTOITEM proto;
    proto.CONTROLTYPE = static_cast<int>(ControlType::Button);
    proto.EXTENT.LEFT = 68;
    proto.EXTENT.TOP = 141;
    proto.EXTENT.WIDTH = 245;
    proto.EXTENT.HEIGHT = 56;
    definition.PROTOITEM = std::move(proto);
    return definition;
}

// Presses down the left of the chart until a cell takes the press: the first
// visible row's first cell, which the press focuses.
glm::ivec2 pressFirstRow(FeatChart &chart) {
    const auto &extent = chart.chain->extent();
    for (int y = extent.top; y < extent.top + extent.height; ++y) {
        for (int x = extent.left; x < extent.left + extent.width / 4; ++x) {
            chart.chain->handleMouseDown(x, y);
            if (chart.chain->focusedItem()) {
                return {x, y};
            }
        }
    }
    return {-1, -1};
}

} // namespace

TEST(CharGenFeats, a_press_picks_out_a_feat_and_the_double_click_of_a_quick_run_chooses_it) {
    FeatChart chart(3);
    const auto point = pressFirstRow(chart);
    ASSERT_NE(-1, point.x) << "a cell of the first row takes a press";
    ASSERT_EQ(1u, chart.focused.size());
    EXPECT_TRUE(chart.chosen.empty()) << "a press only picks the feat out";
    chart.chain->handleMouseUp(point.x, point.y, true, 1);
    EXPECT_TRUE(chart.chosen.empty()) << "the release clicks nothing";

    // The second click of a quick run is a double click. The press that makes
    // it does not move the focus, so the feat it was on is chosen.
    chart.chain->handleMouseDown(point.x, point.y);
    chart.chain->handleMouseUp(point.x, point.y, true, 2);
    ASSERT_EQ(1u, chart.chosen.size());
    EXPECT_EQ("0", chart.chosen[0]);

    // A third click arrives as the first of the next pair: it takes nothing
    // back.
    chart.chain->handleMouseDown(point.x, point.y);
    chart.chain->handleMouseUp(point.x, point.y, true, 1);
    EXPECT_EQ(1u, chart.chosen.size()) << "a third quick click leaves the feat chosen";

    // The fourth closes that pair and chooses the feat again.
    chart.chain->handleMouseDown(point.x, point.y);
    chart.chain->handleMouseUp(point.x, point.y, true, 2);
    EXPECT_EQ(2u, chart.chosen.size()) << "a second double click takes it back";
}

TEST(CharGenFeats, a_feat_picked_out_stays_picked_out_while_the_chart_scrolls) {
    // More rows than show, so the wheel scrolls the chart.
    FeatChart chart(12);
    const auto point = pressFirstRow(chart);
    ASSERT_NE(-1, point.x);
    ASSERT_NE(nullptr, chart.chain->focusedItem());

    ASSERT_TRUE(chart.chain->handleMouseWheel(0, -1));

    // Select chooses the focused feat: it is still the one clicked.
    const IconChain::Item *item = chart.chain->focusedItem();
    ASSERT_NE(nullptr, item);
    EXPECT_EQ("0", item->tag);
    EXPECT_EQ(0, chart.focusCleared);

    // The chart scrolled a row: the same place now shows the second feat.
    chart.chain->handleMouseDown(point.x, point.y);
    ASSERT_NE(nullptr, chart.chain->focusedItem());
    EXPECT_EQ("1", chart.chain->focusedItem()->tag);
}

TEST(CharGenFeats, every_step_has_a_name_in_the_log) {
    EXPECT_STREQ("feats", charGenScreenName(CharGenScreen::Feats));
    EXPECT_STREQ("abilities", charGenScreenName(CharGenScreen::Abilities));
    EXPECT_STREQ("name", charGenScreenName(CharGenScreen::Name));
    for (int screen = static_cast<int>(CharGenScreen::ClassSelection); screen <= static_cast<int>(CharGenScreen::Prestige); ++screen) {
        EXPECT_STRNE("unknown", charGenScreenName(static_cast<CharGenScreen>(screen)));
    }
}

TEST(CharGenFeats, a_layout_packs_chart_keeps_its_cells_inside_the_list_at_the_packs_size) {
    // 1920x1080 over KotOR's 640x480: 2.25 authored units to the stock unit.
    FeatChart chart(12, packList(), 2.25f);
    const auto &chain = *chart.chain;

    EXPECT_EQ(90, chain.cellSize()) << "the cells grow with the pack's canvas";
    EXPECT_EQ(72, chain.cellStyle().iconSize);
    EXPECT_EQ(72, chain.cellStyle().linkSize.x);

    // The prototype lies outside the list: the cells take the list's room
    // inside its border, not the prototype's place left of the panel.
    EXPECT_GE(chain.cellOrigin().x, 0) << "the first column starts inside the list";
    EXPECT_GE(chain.cellOrigin().y, 0) << "the first row starts inside the list";
    const int rowsBottom = chain.cellOrigin().y + 4 * chain.cellStep().y + chain.cellSize();
    EXPECT_LE(rowsBottom, chain.extent().height) << "five rows fit in the list";
    const int columnsRight = chain.cellOrigin().x + 2 * chain.cellStep().x + chain.cellSize();
    EXPECT_LE(columnsRight, chain.extent().width) << "three columns fit in the list";
}

TEST(CharGenFeats, a_stock_charts_cells_keep_their_stock_size_and_place) {
    FeatChart chart(12);
    EXPECT_EQ(40, chart.chain->cellSize());
    EXPECT_EQ(32, chart.chain->cellStyle().iconSize);
    EXPECT_EQ(0, chart.chain->cellOrigin().x) << "the cells start where the prototype does";
}

// #169: a picked-out feat says what Select will do with it, or what it lacks.
TEST(CharGenFeats, a_locked_feat_names_what_it_still_needs) {
    Feat feat;
    feat.name = "Improved Toughness";
    feat.minCharLevel = 3;
    feat.minAttackBonus = 2;
    feat.minAbilityScores[Ability::Strength] = 13;
    feat.minAbilityScores[Ability::Wisdom] = 10;
    feat.preReqFeat1 = FeatType::Toughness;
    feat.alternativePrerequisites = {FeatType::Empathy, FeatType::GearHead, FeatType::Cautious};

    CreatureAttributes attributes;
    attributes.setAbilityScore(Ability::Strength, 12);
    attributes.setAbilityScore(Ability::Wisdom, 14);
    std::set<FeatType> held;
    auto isHeld = [&held](FeatType type) { return held.count(type) > 0; };
    auto nameOf = [](FeatType type) {
        switch (type) {
        case FeatType::Toughness:
            return std::string("Toughness");
        case FeatType::Empathy:
            return std::string("Empathy");
        case FeatType::GearHead:
            return std::string("Gear Head");
        default:
            return std::string("Caution");
        }
    };

    auto gaps = featRequirementGaps(feat, attributes, 1, isHeld, nameOf);
    EXPECT_EQ((std::vector<std::string> {"level 3", "base attack bonus 2", "Strength 13", "Toughness",
                                         "Empathy, Gear Head or Caution"}),
              gaps);
    EXPECT_EQ("Not available yet: needs level 3, base attack bonus 2, Strength 13, Toughness, Empathy, "
              "Gear Head or Caution.",
              featStepHint(CharGenFeats::FeatStatus::Unavailable, 4, gaps));

    // Chosen on the screen, the prerequisites count; one of the alternatives is enough.
    held = {FeatType::Toughness, FeatType::GearHead};
    attributes.setAbilityScore(Ability::Strength, 13);
    gaps = featRequirementGaps(feat, attributes, 3, isHeld, nameOf);
    EXPECT_EQ((std::vector<std::string> {"base attack bonus 2"}), gaps);
}

TEST(CharGenFeats, the_hint_says_what_select_does_with_the_feat) {
    using Status = CharGenFeats::FeatStatus;
    EXPECT_EQ("Select, a double click or Enter chooses this feat (3 left to choose).", featStepHint(Status::Available, 3, {}));
    EXPECT_EQ("No feats left to choose: take back a chosen feat (Select on it) to choose this one.",
              featStepHint(Status::Available, 0, {}));
    EXPECT_EQ("Chosen. Select, a double click or Enter takes it back.", featStepHint(Status::Chosen, 0, {}));
    EXPECT_EQ("Your class gives you this feat.", featStepHint(Status::Granted, 2, {}));
    EXPECT_EQ("Already held.", featStepHint(Status::Owned, 2, {}));
    EXPECT_EQ("Not available to choose at this level.", featStepHint(Status::Unavailable, 2, {}));
}
