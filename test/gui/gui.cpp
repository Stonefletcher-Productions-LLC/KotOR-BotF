/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/gui.h"
#include "reone/gui/tooltip.h"
#include "reone/resource/gff.h"

using namespace reone;
using namespace reone::gui;
using namespace reone::resource;

namespace {

std::shared_ptr<Gff> extent(int left, int top, int width, int height) {
    return Gff::Builder()
        .field(Gff::Field::newInt("LEFT", left))
        .field(Gff::Field::newInt("TOP", top))
        .field(Gff::Field::newInt("WIDTH", width))
        .field(Gff::Field::newInt("HEIGHT", height))
        .build();
}

std::shared_ptr<Gff> button(std::string tag, std::string parent, int left, int top, int width, int height, int id) {
    return Gff::Builder()
        .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Button)))
        .field(Gff::Field::newCExoString("TAG", std::move(tag)))
        .field(Gff::Field::newCExoString("Obj_Parent", std::move(parent)))
        .field(Gff::Field::newInt("ID", id))
        .field(Gff::Field::newStruct("EXTENT", extent(left, top, width, height)))
        .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
        .build();
}

class ClickListener : public IGUIEventListener {
public:
    void onClick(const std::string &control) override { clicked = control; }
    void onSelectionChanged(const std::string &, bool) override {}
    void onEntered(const std::string &) override {}

    std::string clicked;
};

TEST(GUI, a_child_drawn_over_its_parent_takes_the_pointer) {
    TestEngine engine;
    engine.init();
    graphics::GraphicsOptions options;
    options.width = 200;
    options.height = 200;
    GUIClock clock;
    Tooltip tooltip(options);
    GUI gui(options, engine.sceneModule().graphs(), engine.graphicsModule().services(), engine.resourceModule().services(), clock, tooltip);
    gui.setResolution(200, 200);
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "root"))
                    .field(Gff::Field::newStruct("EXTENT", extent(0, 0, 200, 200)))
                    .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
                    .field(Gff::Field::newList("CONTROLS", {
                                                               button("row", "root", 0, 0, 100, 100, 1),
                                                               button("arrow", "row", 10, 10, 20, 20, 2),
                                                           }))
                    .build();
    gui.load(*root);
    ClickListener listener;
    gui.setEventListener(listener);

    gui.handle(input::Event::newMouseButtonDown({input::MouseButton::Left, true, 1, 15, 15}));
    gui.handle(input::Event::newMouseButtonUp({input::MouseButton::Left, false, 1, 15, 15}));

    EXPECT_EQ("arrow", listener.clicked);
}

TEST(GUI, replacement_menu_uses_its_authored_canvas_for_rendering_and_input) {
    TestEngine engine;
    engine.init();
    graphics::GraphicsOptions options;
    options.width = 1280;
    options.height = 720;
    GUIClock clock;
    Tooltip tooltip(options);
    GUI gui(options, engine.sceneModule().graphs(), engine.graphicsModule().services(), engine.resourceModule().services(), clock, tooltip);
    gui.setScaling(IGUI::ScalingMode::Scaled);
    gui.enableAuthoredMenuCanvas();
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "root"))
                    .field(Gff::Field::newStruct("EXTENT", extent(0, 0, 1920, 1080)))
                    .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
                    .field(Gff::Field::newList("CONTROLS", {button("back", "root", 1200, 900, 360, 90, 1)}))
                    .build();
    gui.load(*root);
    EXPECT_EQ(glm::ivec2(1920, 1080), gui.authoredMenuCanvas());
    ClickListener listener;
    gui.setEventListener(listener);
    gui.handle(input::Event::newMouseButtonDown({input::MouseButton::Left, true, 1, 920, 630}));
    gui.handle(input::Event::newMouseButtonUp({input::MouseButton::Left, false, 1, 920, 630}));
    EXPECT_EQ("back", listener.clicked);
}

// The bark bubble and the pause panel are anchored GUIs: they place their
// panel from its authored extents at the GUI's scale. K1 HR Menus' bubble is
// authored on its 1920x1080 canvas (its Options screen names it); laid out on
// the stock 640x480 one it ran three times its size off the right of a
// 2560x1440 screen (#173).
TEST(GUI, an_anchored_popup_from_a_high_resolution_pack_takes_the_packs_canvas) {
    TestEngine engine;
    engine.init();
    auto optionsMain = Gff::Builder()
                           .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Panel)))
                           .field(Gff::Field::newCExoString("TAG", "TGuiPanel"))
                           .field(Gff::Field::newStruct("EXTENT", extent(0, 0, 1920, 1080)))
                           .build();
    ON_CALL(engine.resourceModule().gffs(), get("optionsmain", ResType::Gui)).WillByDefault(testing::Return(optionsMain));
    graphics::GraphicsOptions options;
    options.width = 2560;
    options.height = 1440;
    GUIClock clock;
    Tooltip tooltip(options);
    GUI gui(options, engine.sceneModule().graphs(), engine.graphicsModule().services(), engine.resourceModule().services(), clock, tooltip);
    gui.setScaling(IGUI::ScalingMode::PositionRelativeToCenter);
    gui.enableAuthoredMenuCanvas();
    const float textScale = gui.textScale();
    // k1hrm 16-by-9/gui.1920x1080/barkbubble.gui.
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "TGuiPanel"))
                    .field(Gff::Field::newStruct("EXTENT", extent(144, 315, 1386, 266)))
                    .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
                    .field(Gff::Field::newList("CONTROLS", {button("LBL_BARKTEXT", "TGuiPanel", 15, 11, 1356, 243, 1)}))
                    .build();
    gui.load(*root);

    EXPECT_EQ(glm::ivec2(1920, 1080), gui.authoredMenuCanvas());
    EXPECT_NEAR(2560.0f / 1920.0f, gui.scale(), 1e-4f);
    // One stock unit is 2.25 of the pack's, so the text keeps its stock size.
    EXPECT_NEAR(2.25f, gui.authoredUnitScale(), 1e-4f);
    EXPECT_NEAR(textScale * 2.25f, gui.textScale(), 1e-4f);
    // Placed as the bubble places itself, the panel stays on the screen.
    const auto &panel = gui.rootControl().authoredExtent();
    EXPECT_LE((panel.left + panel.width) * gui.scale(), static_cast<float>(options.width));
    EXPECT_LE((panel.top + panel.height) * gui.scale(), static_cast<float>(options.height));
}

// A stock-size anchored panel keeps the stock canvas.
TEST(GUI, an_anchored_popup_of_stock_size_keeps_the_stock_canvas) {
    TestEngine engine;
    engine.init();
    graphics::GraphicsOptions options;
    options.width = 2560;
    options.height = 1440;
    GUIClock clock;
    Tooltip tooltip(options);
    GUI gui(options, engine.sceneModule().graphs(), engine.graphicsModule().services(), engine.resourceModule().services(), clock, tooltip);
    gui.setScaling(IGUI::ScalingMode::PositionRelativeToCenter);
    gui.enableAuthoredMenuCanvas();
    // K1's own barkbubble.gui.
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "TGuiPanel"))
                    .field(Gff::Field::newStruct("EXTENT", extent(48, 140, 462, 118)))
                    .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
                    .field(Gff::Field::newList("CONTROLS", {button("LBL_BARKTEXT", "TGuiPanel", 5, 5, 452, 108, 1)}))
                    .build();
    gui.load(*root);

    EXPECT_EQ(glm::ivec2(0, 0), gui.authoredMenuCanvas());
    EXPECT_FLOAT_EQ(3.0f, gui.scale());
    EXPECT_FLOAT_EQ(1.0f, gui.authoredUnitScale());
}

TEST(GUIClock, the_hilight_pulse_falls_to_its_low_and_rises_back) {
    GUIClock clock;
    EXPECT_FLOAT_EQ(1.0f, clock.value());
    clock.update(0.375f);
    EXPECT_NEAR(0.7f, clock.value(), 1e-4f);
    clock.update(0.375f);
    EXPECT_NEAR(0.4f, clock.value(), 1e-4f);
    clock.update(0.75f);
    EXPECT_NEAR(1.0f, clock.value(), 1e-4f);
}

TEST(GUIClock, one_long_frame_lands_where_many_short_ones_do) {
    GUIClock longFrame;
    longFrame.update(2.0f);
    GUIClock shortFrames;
    for (int i = 0; i < 200; ++i) {
        shortFrames.update(0.01f);
    }
    EXPECT_NEAR(longFrame.value(), shortFrames.value(), 1e-3f);
    EXPECT_NEAR(longFrame.textureTime(), shortFrames.textureTime(), 1e-4);
}

TEST(GUI, the_arrow_keys_pass_over_a_disabled_control_but_stop_on_a_hidden_one) {
    TestEngine engine;
    engine.init();
    graphics::GraphicsOptions options;
    options.width = 200;
    options.height = 200;
    GUIClock clock;
    Tooltip tooltip(options);
    GUI gui(options, engine.sceneModule().graphs(), engine.graphicsModule().services(), engine.resourceModule().services(), clock, tooltip);
    gui.setResolution(200, 200);
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "root"))
                    .field(Gff::Field::newStruct("EXTENT", extent(0, 0, 200, 200)))
                    .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
                    .field(Gff::Field::newList("CONTROLS", {
                                                               button("a", "root", 0, 0, 100, 20, 1),
                                                               button("b", "root", 0, 30, 100, 20, 2),
                                                               button("c", "root", 0, 60, 100, 20, 3),
                                                           }))
                    .build();
    gui.load(*root);
    auto a = gui.findControl("a");
    auto b = gui.findControl("b");
    auto c = gui.findControl("c");
    ASSERT_TRUE(a && b && c);
    a->setMoveTo(Control::MoveDirection::Down, 2);
    b->setMoveTo(Control::MoveDirection::Down, 3);

    b->setDisabled(true);
    auto target = gui.moveTarget(*a, Control::MoveDirection::Down);
    ASSERT_TRUE(target);
    EXPECT_EQ("c", target->get().tag());

    b->setDisabled(false);
    b->setVisible(false);
    target = gui.moveTarget(*a, Control::MoveDirection::Down);
    ASSERT_TRUE(target);
    EXPECT_EQ("b", target->get().tag());
}

} // namespace

namespace {

// A list as a 1920x1080 pack authors it, its prototype row at \p proto.
std::shared_ptr<Gff> packList(std::string tag, int protoLeft, int protoTop, int protoWidth, int protoHeight, int id) {
    auto proto = Gff::Builder()
                     .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Button)))
                     .field(Gff::Field::newCExoString("TAG", tag + "_PROTO"))
                     .field(Gff::Field::newStruct("EXTENT", extent(protoLeft, protoTop, protoWidth, protoHeight)))
                     .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
                     .build();
    return Gff::Builder()
        .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::ListBox)))
        .field(Gff::Field::newCExoString("TAG", std::move(tag)))
        .field(Gff::Field::newCExoString("Obj_Parent", "TGuiPanel"))
        .field(Gff::Field::newInt("ID", id))
        .field(Gff::Field::newStruct("EXTENT", extent(30, 124, 855, 416)))
        .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
        .field(Gff::Field::newStruct("PROTOITEM", proto))
        .build();
}

} // namespace

// K1 HR Menus' container.gui enlarges LB_ITEMS to its 1920x1080 canvas but
// leaves the prototype row at the stock canvas's place and size, above and
// outside the list. Its rows and their icons drew at under half the size of
// the pack's text, which ran over them ("35 Credits"). The prototype takes
// the pack's canvas; one the pack placed inside its list keeps its size.
TEST(GUI, a_packs_list_prototype_left_at_stock_coordinates_takes_the_packs_canvas) {
    TestEngine engine;
    engine.init();
    graphics::GraphicsOptions options;
    options.width = 1920;
    options.height = 1080;
    GUIClock clock;
    Tooltip tooltip(options);
    GUI gui(options, engine.sceneModule().graphs(), engine.graphicsModule().services(), engine.resourceModule().services(), clock, tooltip);
    gui.setScaling(IGUI::ScalingMode::Scaled);
    gui.enableAuthoredMenuCanvas();
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "TGuiPanel"))
                    .field(Gff::Field::newStruct("EXTENT", extent(0, 0, 1920, 1080)))
                    .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
                    .field(Gff::Field::newList("CONTROLS", {
                                                               packList("LB_STOCK", 32, 61, 257, 39, 1),
                                                               packList("LB_PACK", 40, 130, 800, 88, 2),
                                                           }))
                    .build();
    gui.load(*root);
    ASSERT_NEAR(2.25f, gui.authoredUnitScale(), 1e-4f);

    auto stock = std::static_pointer_cast<ListBox>(gui.findControl("LB_STOCK"));
    ASSERT_NE(nullptr, stock);
    const auto &scaled = stock->protoItem().authoredExtent();
    EXPECT_EQ(88, scaled.height) << "39 stock units are 88 of the pack's";
    EXPECT_EQ(578, scaled.width);

    auto pack = std::static_pointer_cast<ListBox>(gui.findControl("LB_PACK"));
    ASSERT_NE(nullptr, pack);
    EXPECT_EQ(88, pack->protoItem().authoredExtent().height) << "a prototype inside its list is already the pack's";
    EXPECT_EQ(800, pack->protoItem().authoredExtent().width);
}
