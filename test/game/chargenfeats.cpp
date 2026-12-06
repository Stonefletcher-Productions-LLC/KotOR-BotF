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

// Clicks down the left of the chart until a cell takes it: the first
// visible row's first cell, which the click picks out.
glm::ivec2 clickFirstRow(FeatChart &chart) {
    const auto &extent = chart.chain->extent();
    for (int y = extent.top; y < extent.top + extent.height; ++y) {
        for (int x = extent.left; x < extent.left + extent.width / 4; ++x) {
            if (chart.chain->handleClick(x, y, 1)) {
                return {x, y};
            }
        }
    }
    return {-1, -1};
}

} // namespace

TEST(CharGenFeats, every_second_click_of_a_quick_run_is_a_double_click) {
    EXPECT_FALSE(IconChain::isDoubleClick(0));
    EXPECT_FALSE(IconChain::isDoubleClick(1));
    EXPECT_TRUE(IconChain::isDoubleClick(2));
    EXPECT_FALSE(IconChain::isDoubleClick(3)) << "a third quick click takes back nothing";
    EXPECT_TRUE(IconChain::isDoubleClick(4));
}

TEST(CharGenFeats, a_third_quick_click_does_not_take_back_the_feat_a_double_click_chose) {
    FeatChart chart(3);
    const auto point = clickFirstRow(chart);
    ASSERT_NE(-1, point.x) << "a cell of the first row takes a click";
    ASSERT_EQ(1u, chart.focused.size());
    EXPECT_TRUE(chart.chosen.empty()) << "one click picks the feat out";

    chart.chain->handleClick(point.x, point.y, 2);
    ASSERT_EQ(1u, chart.chosen.size());
    EXPECT_EQ("0", chart.chosen[0]);

    chart.chain->handleClick(point.x, point.y, 3);
    EXPECT_EQ(1u, chart.chosen.size()) << "a third click leaves the feat chosen";

    chart.chain->handleClick(point.x, point.y, 4);
    EXPECT_EQ(2u, chart.chosen.size()) << "a second double click takes it back";
}

TEST(CharGenFeats, a_feat_picked_out_stays_picked_out_while_the_chart_scrolls) {
    // More rows than show, so the wheel scrolls the chart.
    FeatChart chart(12);
    const auto point = clickFirstRow(chart);
    ASSERT_NE(-1, point.x);
    ASSERT_NE(nullptr, chart.chain->focusedItem());

    ASSERT_TRUE(chart.chain->handleMouseWheel(0, -1));

    // Select chooses the focused feat: it is still the one clicked.
    const IconChain::Item *item = chart.chain->focusedItem();
    ASSERT_NE(nullptr, item);
    EXPECT_EQ("0", item->tag);
    EXPECT_EQ(0, chart.focusCleared);

    // The chart scrolled a row: the same place now shows the second feat.
    chart.chain->handleClick(point.x, point.y, 1);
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
