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

#include <gtest/gtest.h>

#include <sstream>

#include <glm/geometric.hpp>
#include <SDL3/SDL_gamepad.h>

#include "reone/game/keymap.h"
#include "reone/game/padinput.h"
#include "reone/game/usersettings.h"
#include "reone/graphics/gamepadevents.h"
#include "reone/resource/2da.h"

using namespace reone;
using namespace reone::game;
using input::GamepadAxis;
using input::GamepadButton;
using input::GamepadFamily;
using input::KeyCode;
using input::NavigateAction;

namespace {

constexpr uint32_t kPad = 7;

input::Event down(GamepadButton button, uint32_t pad = kPad) {
    return input::Event::newGamepadButton({pad, button, true});
}

input::Event up(GamepadButton button, uint32_t pad = kPad) {
    return input::Event::newGamepadButton({pad, button, false});
}

input::Event axis(GamepadAxis which, float value, uint32_t pad = kPad) {
    return input::Event::newGamepadAxis({pad, which, value});
}

input::Event plug(uint32_t pad, bool connected, GamepadFamily family = GamepadFamily::Unknown) {
    return input::Event::newGamepadDevice({pad, connected, family});
}

UserSettings settingsFrom(const std::string &text) {
    UserSettings settings;
    std::istringstream stream(text);
    settings.read(stream);
    return settings;
}

std::string textOf(const UserSettings &settings) {
    std::ostringstream stream;
    settings.write(stream);
    return stream.str();
}

class PadInputTest : public ::testing::Test {
protected:
    PadBindings bindings;
    PadInput pad {bindings};

    std::vector<PadOutput> world(const input::Event &event) { return pad.handle(event, PadMode::World); }
    std::vector<PadOutput> menu(const input::Event &event) { return pad.handle(event, PadMode::Menu); }
    std::vector<PadOutput> minigame(const input::Event &event) { return pad.handle(event, PadMode::Minigame); }

    static void expectAction(const PadOutput &out, KeyAction action, bool pressed) {
        EXPECT_EQ(PadOutput::Kind::Action, out.kind);
        EXPECT_EQ(action, out.action);
        EXPECT_EQ(pressed, out.pressed);
    }
    static void expectKey(const PadOutput &out, KeyCode key, bool pressed) {
        EXPECT_EQ(PadOutput::Kind::Key, out.kind);
        EXPECT_EQ(key, out.key);
        EXPECT_EQ(pressed, out.pressed);
    }
    static void expectNavigate(const PadOutput &out, NavigateAction action) {
        EXPECT_EQ(PadOutput::Kind::Navigate, out.kind);
        EXPECT_EQ(action, out.navigate);
    }
};

} // namespace

// Bindings

TEST(PadBindings, the_defaults_put_the_common_actions_on_the_face_buttons_bumpers_triggers_and_dpad) {
    PadBindings bindings;
    EXPECT_EQ(GamepadButton::A, bindings.buttonFor(KeyAction::DefaultAction));
    EXPECT_EQ(GamepadButton::B, bindings.buttonFor(KeyAction::CancelCombat));
    EXPECT_EQ(GamepadButton::X, bindings.buttonFor(KeyAction::Pause));
    EXPECT_EQ(GamepadButton::Y, bindings.buttonFor(KeyAction::Map));
    EXPECT_EQ(GamepadButton::LeftShoulder, bindings.buttonFor(KeyAction::SelectPrev));
    EXPECT_EQ(GamepadButton::RightShoulder, bindings.buttonFor(KeyAction::SelectNext));
    EXPECT_EQ(GamepadButton::LeftTrigger, bindings.buttonFor(KeyAction::ChangeChar));
    EXPECT_EQ(GamepadButton::RightTrigger, bindings.buttonFor(KeyAction::PartyActive));
    EXPECT_EQ(GamepadButton::DPadLeft, bindings.buttonFor(KeyAction::TargetLeftAct));
    EXPECT_EQ(GamepadButton::DPadUp, bindings.buttonFor(KeyAction::TargetMiddleAct));
    EXPECT_EQ(GamepadButton::DPadRight, bindings.buttonFor(KeyAction::TargetRightAct));
    EXPECT_FALSE(bindings.buttonFor(KeyAction::Inventory));
    EXPECT_FALSE(bindings.buttonFor(KeyAction::GameMenu)) << "Start opens the menu; it is not a binding";
    EXPECT_EQ(KeyAction::Map, bindings.actionFor(GamepadButton::Y));
    EXPECT_FALSE(bindings.actionFor(GamepadButton::Start));
}

TEST(PadBindings, rebinding_swaps_with_the_action_that_held_the_button) {
    PadBindings bindings;
    EXPECT_EQ(KeyAction::Map, bindings.conflict(KeyAction::Inventory, GamepadButton::Y));
    EXPECT_FALSE(bindings.conflict(KeyAction::Map, GamepadButton::Y)) << "an action never conflicts with itself";
    EXPECT_FALSE(bindings.conflict(KeyAction::Inventory, GamepadButton::DPadUp) == std::nullopt);

    EXPECT_TRUE(bindings.bind(KeyAction::Inventory, GamepadButton::Y));
    EXPECT_EQ(GamepadButton::Y, bindings.buttonFor(KeyAction::Inventory));
    EXPECT_FALSE(bindings.buttonFor(KeyAction::Map)) << "Map had Y, Inventory had nothing, so Map goes unbound";

    EXPECT_TRUE(bindings.bind(KeyAction::Pause, GamepadButton::A));
    EXPECT_EQ(GamepadButton::A, bindings.buttonFor(KeyAction::Pause));
    EXPECT_EQ(GamepadButton::X, bindings.buttonFor(KeyAction::DefaultAction)) << "the two swapped";
}

TEST(PadBindings, start_and_guide_and_fixed_actions_refuse_a_rebinding) {
    PadBindings bindings;
    EXPECT_TRUE(PadBindings::reserved(GamepadButton::Start));
    EXPECT_TRUE(PadBindings::reserved(GamepadButton::Guide));
    EXPECT_FALSE(PadBindings::reserved(GamepadButton::A));
    EXPECT_FALSE(bindings.bind(KeyAction::Inventory, GamepadButton::Start));
    EXPECT_FALSE(bindings.bind(KeyAction::Inventory, GamepadButton::Guide));
    EXPECT_FALSE(bindings.bind(KeyAction::GameMenu, GamepadButton::A)) << "the game menu is not remappable";
    EXPECT_FALSE(PadBindings::bindable(KeyAction::GameMenu));
    EXPECT_FALSE(PadBindings::bindable(KeyAction::PauseKey));
    EXPECT_EQ(GamepadButton::A, bindings.buttonFor(KeyAction::DefaultAction)) << "a refused bind changes nothing";
    EXPECT_FALSE(bindings.buttonFor(KeyAction::Inventory));
}

TEST(PadBindings, unbinding_leaves_an_action_without_a_button) {
    PadBindings bindings;
    bindings.unbind(KeyAction::Map);
    EXPECT_FALSE(bindings.buttonFor(KeyAction::Map));
    EXPECT_FALSE(bindings.actionFor(GamepadButton::Y));
    bindings.unbind(KeyAction::GameMenu);
    bindings.resetToDefaults();
    EXPECT_EQ(GamepadButton::Y, bindings.buttonFor(KeyAction::Map));
}

TEST(PadBindings, changed_bindings_save_and_load_and_defaults_are_not_written) {
    PadBindings bindings;
    UserSettings settings;
    bindings.storeSettings(settings);
    EXPECT_TRUE(settings.values().empty()) << "nothing changed, nothing stored";

    bindings.bind(KeyAction::Inventory, GamepadButton::RightStick);
    bindings.unbind(KeyAction::Map);
    bindings.storeSettings(settings);
    EXPECT_EQ("RightStick", settings.get("pad.Inventory"));
    EXPECT_EQ("None", settings.get("pad.Map"));
    EXPECT_EQ("None", settings.get("pad.Flourish")) << "Flourish had RightStick and lost it to Inventory";

    PadBindings loaded;
    auto reread = settingsFrom(textOf(settings));
    loaded.applySettings(reread);
    for (const auto &info : keyActionInfos()) {
        EXPECT_EQ(bindings.buttonFor(info.action), loaded.buttonFor(info.action)) << info.name;
    }

    // Back to the defaults: the keys are erased again.
    loaded.resetToDefaults();
    loaded.storeSettings(reread);
    EXPECT_TRUE(reread.values().empty());
}

TEST(PadBindings, junk_in_the_settings_is_ignored) {
    auto settings = settingsFrom("pad.Map=Banana\npad.Pause=Start\npad.NoSuchAction=A\npad.Inventory=lt\npad.GUI=A\nkey.Inventory=I\n");
    PadBindings bindings;
    bindings.applySettings(settings);
    EXPECT_EQ(GamepadButton::Y, bindings.buttonFor(KeyAction::Map)) << "an unknown button name";
    EXPECT_EQ(GamepadButton::X, bindings.buttonFor(KeyAction::Pause)) << "Start is reserved";
    EXPECT_EQ(GamepadButton::LeftTrigger, bindings.buttonFor(KeyAction::Inventory)) << "short names are understood";
    EXPECT_EQ(KeyAction::Inventory, *bindings.actionFor(GamepadButton::LeftTrigger));
    EXPECT_FALSE(bindings.buttonFor(KeyAction::ChangeChar)) << "which took it from ChangeChar";
    EXPECT_FALSE(bindings.buttonFor(KeyAction::GameMenu));
}

TEST(PadBindings, button_names_round_trip) {
    for (int i = 0; i < static_cast<int>(GamepadButton::Count); ++i) {
        auto button = static_cast<GamepadButton>(i);
        auto name = gamepadButtonName(button);
        ASSERT_TRUE(parseGamepadButton(name)) << name;
        EXPECT_EQ(button, *parseGamepadButton(name)) << name;
    }
    EXPECT_EQ(GamepadButton::Back, parseGamepadButton("select"));
    EXPECT_EQ(GamepadButton::RightShoulder, parseGamepadButton("RB"));
    EXPECT_FALSE(parseGamepadButton(""));
    EXPECT_FALSE(parseGamepadButton("Banana"));
}

TEST(Keymap, conflicts_and_locks_are_reported_before_a_bind) {
    Keymap keymap;
    EXPECT_EQ(KeyAction::Inventory, keymap.conflict(KeyAction::Map, KeyCode::I));
    EXPECT_FALSE(keymap.conflict(KeyAction::Inventory, KeyCode::I)) << "its own key is no conflict";
    EXPECT_FALSE(keymap.conflict(KeyAction::Map, KeyCode::Key9)) << "a free key";
    EXPECT_FALSE(keymap.locked(KeyAction::Map, KeyCode::I));
    EXPECT_TRUE(keymap.locked(KeyAction::Map, KeyCode::Escape)) << "Escape belongs to the game menu";
    EXPECT_TRUE(keymap.locked(KeyAction::GameMenu, KeyCode::Key9)) << "and the game menu cannot move";
}

TEST(Keymap, an_action_from_elsewhere_translates_as_its_own_key_would) {
    Keymap keymap;
    auto forward = keymap.translateAction(KeyAction::ActionUp);
    EXPECT_EQ(KeyCode::W, forward.forward) << "walking is the existing handlers' key";
    EXPECT_FALSE(forward.dispatch);
    auto dispatch = keymap.translateAction(KeyAction::Inventory);
    EXPECT_TRUE(dispatch.dispatch);
    EXPECT_EQ(KeyAction::Inventory, *dispatch.dispatch);
    keymap.bind(KeyAction::Inventory, KeyCode::Key9);
    EXPECT_EQ(KeyAction::Inventory, *keymap.translateAction(KeyAction::Inventory).dispatch) << "whatever its key is now";
    keymap.bind(KeyAction::ActionUp, KeyCode::Key8);
    EXPECT_EQ(KeyCode::W, keymap.translateAction(KeyAction::ActionUp).forward) << "and the pad still walks after the key is rebound";
}

// In the world

TEST_F(PadInputTest, buttons_do_their_bound_actions_while_held) {
    pad.handle(plug(kPad, true), PadMode::World);
    auto pressed = world(down(GamepadButton::A));
    ASSERT_EQ(1u, pressed.size());
    expectAction(pressed[0], KeyAction::DefaultAction, true);
    EXPECT_TRUE(world(down(GamepadButton::A)).empty()) << "a repeat of the same press";
    auto released = world(up(GamepadButton::A));
    ASSERT_EQ(1u, released.size());
    expectAction(released[0], KeyAction::DefaultAction, false);
    EXPECT_TRUE(world(up(GamepadButton::A)).empty());

    EXPECT_TRUE(world(down(GamepadButton::Guide)).empty()) << "an unbound button does nothing";
    EXPECT_TRUE(world(up(GamepadButton::Guide)).empty());
}

TEST_F(PadInputTest, start_opens_the_menu_as_escape_does) {
    auto pressed = world(down(GamepadButton::Start));
    ASSERT_EQ(1u, pressed.size());
    expectKey(pressed[0], KeyCode::Escape, true);
    auto released = world(up(GamepadButton::Start));
    ASSERT_EQ(1u, released.size());
    expectKey(released[0], KeyCode::Escape, false);
}

TEST_F(PadInputTest, the_dpad_triggers_and_bumpers_use_their_slots) {
    auto slot = [&](GamepadButton button, KeyAction action) {
        auto outs = world(down(button));
        ASSERT_EQ(1u, outs.size()) << gamepadButtonName(button);
        expectAction(outs[0], action, true);
        world(up(button));
    };
    slot(GamepadButton::DPadLeft, KeyAction::TargetLeftAct);
    slot(GamepadButton::DPadUp, KeyAction::TargetMiddleAct);
    slot(GamepadButton::DPadRight, KeyAction::TargetRightAct);
    slot(GamepadButton::LeftShoulder, KeyAction::SelectPrev);
    slot(GamepadButton::RightShoulder, KeyAction::SelectNext);

    // A trigger is pulled past half to press and let off below a third.
    EXPECT_TRUE(world(axis(GamepadAxis::LeftTrigger, 0.4f)).empty());
    auto pulled = world(axis(GamepadAxis::LeftTrigger, 0.6f));
    ASSERT_EQ(1u, pulled.size());
    expectAction(pulled[0], KeyAction::ChangeChar, true);
    EXPECT_TRUE(world(axis(GamepadAxis::LeftTrigger, 0.35f)).empty()) << "still held between the two";
    auto let = world(axis(GamepadAxis::LeftTrigger, 0.1f));
    ASSERT_EQ(1u, let.size());
    expectAction(let[0], KeyAction::ChangeChar, false);
    auto solo = world(axis(GamepadAxis::RightTrigger, 1.0f));
    ASSERT_EQ(1u, solo.size());
    expectAction(solo[0], KeyAction::PartyActive, true);
}

TEST_F(PadInputTest, the_left_stick_and_right_stick_drive_smooth_analog_vectors_in_world) {
    // Full forward on left stick (negative Y in SDL).
    EXPECT_TRUE(world(axis(GamepadAxis::LeftY, -1.0f)).empty());
    EXPECT_NEAR(0.0f, pad.leftStick().x, 1e-4f);
    EXPECT_NEAR(-1.0f, pad.leftStick().y, 1e-4f);

    // Light tilt just outside deadzone (0.25) remaps smoothly from 0..1.
    world(axis(GamepadAxis::LeftY, -0.55f));
    EXPECT_NEAR(-0.4f, pad.leftStick().y, 0.01f);

    // Diagonal 360-degree steering preserves direction and radial magnitude.
    world(axis(GamepadAxis::LeftX, 0.7071f));
    world(axis(GamepadAxis::LeftY, -0.7071f));
    EXPECT_GT(pad.leftStick().x, 0.5f);
    EXPECT_LT(pad.leftStick().y, -0.5f);
    EXPECT_LE(glm::length(pad.leftStick()), 1.001f);

    world(axis(GamepadAxis::LeftX, 0.0f));
    world(axis(GamepadAxis::LeftY, 0.0f));
    EXPECT_FLOAT_EQ(0.0f, pad.leftStick().x);
    EXPECT_FLOAT_EQ(0.0f, pad.leftStick().y);

    // Right stick drives both horizontal orbit (X) and vertical camera tilt (Y).
    world(axis(GamepadAxis::RightX, 0.8f));
    world(axis(GamepadAxis::RightY, -0.6f));
    EXPECT_GT(pad.rightStick().x, 0.6f);
    EXPECT_LT(pad.rightStick().y, -0.4f);

    world(axis(GamepadAxis::RightX, 0.0f));
    world(axis(GamepadAxis::RightY, 0.0f));
    EXPECT_FLOAT_EQ(0.0f, pad.rightStick().x);
    EXPECT_FLOAT_EQ(0.0f, pad.rightStick().y);
}

TEST_F(PadInputTest, a_stick_has_a_radial_dead_zone_and_menu_hysteresis) {
    // Inside deadzone (default 0.25): analog output stays zero.
    world(axis(GamepadAxis::LeftY, -0.2f));
    EXPECT_FLOAT_EQ(0.0f, pad.leftStick().y);
    world(axis(GamepadAxis::LeftY, -0.625f));
    EXPECT_NEAR(-0.5f, pad.leftStick().y, 0.01f);

    // In Menu mode, stick directions keep hysteresis: press at 0.5, release below dead zone.
    EXPECT_TRUE(menu(axis(GamepadAxis::LeftY, -0.2f)).empty()) << "inside the dead zone";
    EXPECT_TRUE(menu(axis(GamepadAxis::LeftY, -0.45f)).empty()) << "out of the dead zone but not yet at half travel";
    auto pressed = menu(axis(GamepadAxis::LeftY, -0.55f));
    ASSERT_EQ(1u, pressed.size());
    expectNavigate(pressed[0], NavigateAction::Up);
    EXPECT_TRUE(menu(axis(GamepadAxis::LeftY, -0.35f)).empty()) << "still held above deadzone";
    EXPECT_TRUE(menu(axis(GamepadAxis::LeftY, -0.9f)).empty()) << "pushing further is not another press";
    EXPECT_TRUE(menu(axis(GamepadAxis::LeftY, -0.2f)).empty());

    pad.setDeadZone(0.6f);
    EXPECT_FLOAT_EQ(0.6f, pad.deadZone());
    EXPECT_TRUE(menu(axis(GamepadAxis::LeftY, -0.62f)).empty()) << "a larger dead zone raises the press point too";
    EXPECT_EQ(1u, menu(axis(GamepadAxis::LeftY, -0.7f)).size());
    pad.setDeadZone(5.0f);
    EXPECT_FLOAT_EQ(0.9f, pad.deadZone());
    pad.setDeadZone(-1.0f);
    EXPECT_FLOAT_EQ(0.0f, pad.deadZone());
}

TEST_F(PadInputTest, a_stick_swung_across_in_menu_navigates_the_opposite_way) {
    auto left = menu(axis(GamepadAxis::LeftX, -1.0f));
    ASSERT_EQ(1u, left.size());
    expectNavigate(left[0], NavigateAction::Left);
    auto right = menu(axis(GamepadAxis::LeftX, 1.0f));
    ASSERT_EQ(1u, right.size());
    expectNavigate(right[0], NavigateAction::Right);
}

TEST_F(PadInputTest, junk_axis_values_are_harmless) {
    EXPECT_TRUE(world(axis(GamepadAxis::LeftY, std::numeric_limits<float>::quiet_NaN())).empty());
    EXPECT_TRUE(world(axis(GamepadAxis::LeftY, std::numeric_limits<float>::infinity())).size() <= 1u);
    EXPECT_TRUE(menu(input::Event::newKeyDown(input::KeyEvent(true, KeyCode::W, 0, false))).empty()) << "not a pad event";
}

TEST_F(PadInputTest, rebinding_changes_what_a_button_does_and_a_held_button_lets_go_of_what_it_pressed) {
    world(down(GamepadButton::A));
    bindings.bind(KeyAction::Inventory, GamepadButton::A); // while A is held
    auto released = world(up(GamepadButton::A));
    ASSERT_EQ(1u, released.size());
    expectAction(released[0], KeyAction::DefaultAction, false);
    auto pressed = world(down(GamepadButton::A));
    ASSERT_EQ(1u, pressed.size());
    expectAction(pressed[0], KeyAction::Inventory, true);
}

// Menus

TEST_F(PadInputTest, in_a_menu_the_dpad_and_stick_move_focus_a_uses_and_b_backs_out) {
    auto right = menu(down(GamepadButton::DPadRight));
    ASSERT_EQ(1u, right.size());
    expectNavigate(right[0], NavigateAction::Right);
    menu(up(GamepadButton::DPadRight));

    auto accept = menu(down(GamepadButton::A));
    ASSERT_EQ(1u, accept.size());
    expectNavigate(accept[0], NavigateAction::Accept);
    menu(up(GamepadButton::A));

    auto back = menu(down(GamepadButton::B));
    ASSERT_EQ(1u, back.size());
    expectKey(back[0], KeyCode::Escape, true);
    auto backUp = menu(up(GamepadButton::B));
    ASSERT_EQ(1u, backUp.size());
    expectKey(backUp[0], KeyCode::Escape, false);

    auto stick = menu(axis(GamepadAxis::LeftY, 0.9f));
    ASSERT_EQ(1u, stick.size());
    expectNavigate(stick[0], NavigateAction::Down);
    menu(axis(GamepadAxis::LeftY, 0.0f));

    // Shoulders switch tabs, triggers switch party members, X/Y fire secondary/tertiary menu actions.
    auto prevTab = menu(down(GamepadButton::LeftShoulder));
    ASSERT_EQ(1u, prevTab.size());
    expectNavigate(prevTab[0], NavigateAction::PrevTab);
    menu(up(GamepadButton::LeftShoulder));

    auto nextTab = menu(down(GamepadButton::RightShoulder));
    ASSERT_EQ(1u, nextTab.size());
    expectNavigate(nextTab[0], NavigateAction::NextTab);
    menu(up(GamepadButton::RightShoulder));

    auto prevChar = menu(axis(GamepadAxis::LeftTrigger, 1.0f));
    ASSERT_EQ(1u, prevChar.size());
    expectNavigate(prevChar[0], NavigateAction::PrevCharacter);
    menu(axis(GamepadAxis::LeftTrigger, 0.0f));

    auto nextChar = menu(axis(GamepadAxis::RightTrigger, 1.0f));
    ASSERT_EQ(1u, nextChar.size());
    expectNavigate(nextChar[0], NavigateAction::NextCharacter);
    menu(axis(GamepadAxis::RightTrigger, 0.0f));

    auto secondary = menu(down(GamepadButton::X));
    ASSERT_EQ(1u, secondary.size());
    expectNavigate(secondary[0], NavigateAction::Secondary);
    menu(up(GamepadButton::X));

    auto tertiary = menu(down(GamepadButton::Y));
    ASSERT_EQ(1u, tertiary.size());
    expectNavigate(tertiary[0], NavigateAction::Tertiary);
    menu(up(GamepadButton::Y));
}

TEST_F(PadInputTest, a_held_menu_direction_repeats_after_a_delay_until_it_is_let_go) {
    menu(down(GamepadButton::DPadDown));
    EXPECT_TRUE(pad.update(0.3f, PadMode::Menu).empty()) << "inside the delay";
    auto first = pad.update(0.15f, PadMode::Menu);
    ASSERT_EQ(1u, first.size());
    expectNavigate(first[0], NavigateAction::Down);
    EXPECT_TRUE(pad.update(0.05f, PadMode::Menu).empty());
    auto more = pad.update(0.25f, PadMode::Menu);
    EXPECT_EQ(2u, more.size()) << "two intervals passed";
    menu(up(GamepadButton::DPadDown));
    EXPECT_TRUE(pad.update(1.0f, PadMode::Menu).empty());

    // The stick repeats the same way, and letting it go stops it.
    menu(axis(GamepadAxis::LeftX, -1.0f));
    EXPECT_EQ(1u, pad.update(0.5f, PadMode::Menu).size());
    menu(axis(GamepadAxis::LeftX, 0.0f));
    EXPECT_TRUE(pad.update(1.0f, PadMode::Menu).empty());
}

TEST_F(PadInputTest, changing_the_screen_lets_go_of_what_was_held) {
    world(down(GamepadButton::A));
    world(axis(GamepadAxis::LeftY, -1.0f));
    EXPECT_LT(pad.leftStick().y, -0.9f);
    auto outs = menu(down(GamepadButton::DPadLeft));
    // Held world button is released, analog stick resets to zero, then the menu press follows.
    ASSERT_EQ(2u, outs.size());
    expectAction(outs[0], KeyAction::DefaultAction, false);
    expectNavigate(outs[1], NavigateAction::Left);
    EXPECT_FLOAT_EQ(0.0f, pad.leftStick().y);
    EXPECT_TRUE(menu(up(GamepadButton::A)).empty()) << "A was let go of with the mode";
}

// A race or a turret

TEST_F(PadInputTest, in_a_minigame_the_stick_is_analog_dpad_uses_arrows_rt_fires_and_lt_brakes) {
    EXPECT_TRUE(minigame(axis(GamepadAxis::LeftX, -1.0f)).empty());
    EXPECT_FLOAT_EQ(-1.0f, pad.leftStick().x);
    EXPECT_TRUE(minigame(axis(GamepadAxis::LeftX, 0.0f)).empty());
    EXPECT_FLOAT_EQ(0.0f, pad.leftStick().x);

    auto up = minigame(down(GamepadButton::DPadUp));
    ASSERT_EQ(1u, up.size());
    expectKey(up[0], KeyCode::Up, true);
    minigame(::up(GamepadButton::DPadUp));
    auto fire = minigame(down(GamepadButton::A));
    ASSERT_EQ(1u, fire.size());
    expectKey(fire[0], KeyCode::Space, true);
    auto trigger = minigame(axis(GamepadAxis::RightTrigger, 1.0f));
    ASSERT_EQ(1u, trigger.size());
    expectKey(trigger[0], KeyCode::Space, true);
    auto brake = minigame(axis(GamepadAxis::LeftTrigger, 1.0f));
    ASSERT_EQ(1u, brake.size());
    expectKey(brake[0], KeyCode::Down, true);
    auto leave = minigame(down(GamepadButton::Start));
    ASSERT_EQ(1u, leave.size());
    expectKey(leave[0], KeyCode::Escape, true);
}

TEST_F(PadInputTest, in_first_person_mode_right_stick_looks_and_b_or_r3_exits) {
    pad.handle(axis(GamepadAxis::RightX, 0.75f), PadMode::FirstPerson);
    pad.handle(axis(GamepadAxis::RightY, -0.5f), PadMode::FirstPerson);
    EXPECT_GT(pad.rightStick().x, 0.5f);
    EXPECT_LT(pad.rightStick().y, -0.2f);
    auto r3 = pad.handle(down(GamepadButton::RightStick), PadMode::FirstPerson);
    ASSERT_EQ(1u, r3.size());
    expectKey(r3[0], KeyCode::Escape, true);
    pad.handle(up(GamepadButton::RightStick), PadMode::FirstPerson);
    auto back = pad.handle(down(GamepadButton::B), PadMode::FirstPerson);
    ASSERT_EQ(1u, back.size());
    expectKey(back[0], KeyCode::Escape, true);
}

TEST_F(PadInputTest, in_a_cutscene_only_back_and_start_do_anything) {
    EXPECT_TRUE(pad.handle(down(GamepadButton::A), PadMode::None).empty());
    EXPECT_TRUE(pad.handle(axis(GamepadAxis::LeftY, 1.0f), PadMode::None).empty());
    auto skip = pad.handle(down(GamepadButton::B), PadMode::None);
    ASSERT_EQ(1u, skip.size());
    expectKey(skip[0], KeyCode::Escape, true);
}

// Hot-plug and several pads

TEST_F(PadInputTest, the_first_pad_drives_the_player_and_the_others_wait) {
    pad.handle(plug(3, true), PadMode::World);
    pad.handle(plug(9, true), PadMode::World);
    EXPECT_EQ(3u, *pad.activePad());
    EXPECT_EQ((std::vector<uint32_t> {3, 9}), pad.pads());
    EXPECT_TRUE(world(down(GamepadButton::A, 9)).empty()) << "the second pad does nothing";
    EXPECT_TRUE(world(axis(GamepadAxis::LeftY, -1.0f, 9)).empty());
    EXPECT_EQ(1u, world(down(GamepadButton::A, 3)).size());
    world(up(GamepadButton::A, 3));
}

TEST_F(PadInputTest, unplugging_the_first_pad_lets_go_and_hands_over_to_the_next) {
    pad.handle(plug(3, true, GamepadFamily::PlayStation), PadMode::World);
    pad.handle(plug(9, true, GamepadFamily::Xbox), PadMode::World);
    EXPECT_EQ(GamepadFamily::PlayStation, pad.activeFamily());
    world(down(GamepadButton::A, 3));
    world(axis(GamepadAxis::LeftY, -1.0f, 3));
    EXPECT_LT(pad.leftStick().y, -0.9f);
    auto unplugged = pad.handle(plug(3, false), PadMode::World);
    ASSERT_EQ(1u, unplugged.size()) << "the held button is released";
    EXPECT_FALSE(unplugged[0].pressed);
    EXPECT_FLOAT_EQ(0.0f, pad.leftStick().y) << "and analog stick returns to rest";
    EXPECT_EQ(9u, *pad.activePad());
    EXPECT_EQ(GamepadFamily::Xbox, pad.activeFamily());
    EXPECT_EQ(1u, world(down(GamepadButton::A, 9)).size());
    world(up(GamepadButton::A, 9));

    pad.handle(plug(9, false), PadMode::World);
    EXPECT_FALSE(pad.activePad());
    EXPECT_TRUE(pad.pads().empty());
    EXPECT_TRUE(world(down(GamepadButton::A, 9)).size() == 1u) << "a pad that never announced itself is taken when none is active";
}

TEST_F(PadInputTest, unplugging_an_idle_or_unknown_pad_changes_nothing) {
    pad.handle(plug(3, true), PadMode::World);
    EXPECT_TRUE(pad.handle(plug(42, false), PadMode::World).empty());
    EXPECT_TRUE(pad.handle(plug(3, true), PadMode::World).empty()) << "plugged in twice";
    EXPECT_EQ(1u, pad.pads().size());
}

// SDL

TEST(GamepadEvents, sdl_gamepad_events_become_engine_events) {
    SDL_Event event {};
    event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    event.gbutton.which = 5;
    event.gbutton.button = SDL_GAMEPAD_BUTTON_SOUTH;
    event.gbutton.down = true;
    auto mapped = graphics::gamepadEventFromSDL(event);
    ASSERT_TRUE(mapped);
    EXPECT_EQ(input::EventType::GamepadButtonDown, mapped->type);
    EXPECT_EQ(5u, mapped->padButton.pad);
    EXPECT_EQ(GamepadButton::A, mapped->padButton.button);

    event.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
    event.gbutton.button = SDL_GAMEPAD_BUTTON_DPAD_LEFT;
    event.gbutton.down = false;
    mapped = graphics::gamepadEventFromSDL(event);
    ASSERT_TRUE(mapped);
    EXPECT_EQ(input::EventType::GamepadButtonUp, mapped->type);
    EXPECT_EQ(GamepadButton::DPadLeft, mapped->padButton.button);

    event.gbutton.button = SDL_GAMEPAD_BUTTON_MISC1;
    EXPECT_FALSE(graphics::gamepadEventFromSDL(event)) << "a button the engine has no use for";

    SDL_Event motion {};
    motion.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    motion.gaxis.which = 5;
    motion.gaxis.axis = SDL_GAMEPAD_AXIS_LEFTY;
    motion.gaxis.value = -32768;
    mapped = graphics::gamepadEventFromSDL(motion);
    ASSERT_TRUE(mapped);
    EXPECT_EQ(GamepadAxis::LeftY, mapped->padAxis.axis);
    EXPECT_FLOAT_EQ(-1.0f, mapped->padAxis.value);
    motion.gaxis.axis = SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    motion.gaxis.value = 16384;
    mapped = graphics::gamepadEventFromSDL(motion);
    ASSERT_TRUE(mapped);
    EXPECT_EQ(GamepadAxis::RightTrigger, mapped->padAxis.axis);
    EXPECT_NEAR(0.5f, mapped->padAxis.value, 0.001f);

    SDL_Event plugged {};
    plugged.type = SDL_EVENT_GAMEPAD_ADDED;
    plugged.gdevice.which = 11;
    mapped = graphics::gamepadEventFromSDL(plugged);
    ASSERT_TRUE(mapped);
    EXPECT_TRUE(mapped->padDevice.connected);
    EXPECT_EQ(11u, mapped->padDevice.pad);
    plugged.type = SDL_EVENT_GAMEPAD_REMOVED;
    mapped = graphics::gamepadEventFromSDL(plugged);
    ASSERT_TRUE(mapped);
    EXPECT_FALSE(mapped->padDevice.connected);

    SDL_Event key {};
    key.type = SDL_EVENT_KEY_DOWN;
    EXPECT_FALSE(graphics::gamepadEventFromSDL(key)) << "keyboard and mouse events are not this layer's";
}

TEST(GamepadEvents, a_synthetic_pad_and_a_synthetic_key_reach_the_same_action) {
    // The pad's A and the keyboard's R are the one action: the keymap translates both.
    Keymap keymap;
    PadBindings bindings;
    PadInput pad {bindings};
    auto outs = pad.handle(down(GamepadButton::A), PadMode::World);
    ASSERT_EQ(1u, outs.size());
    auto fromPad = keymap.translateAction(outs[0].action);
    auto fromKey = keymap.translate(KeyCode::R);
    EXPECT_EQ(fromKey.forward, fromPad.forward);
    ASSERT_EQ(fromKey.dispatch.has_value(), fromPad.dispatch.has_value());
    if (fromKey.dispatch) {
        EXPECT_EQ(*fromKey.dispatch, *fromPad.dispatch);
    }
}

// PlayStation & Xbox controller families, labels, touchpad & rumble

TEST(GamepadFamilies, sdl_types_classify_playstation_and_xbox_and_labels_adapt) {
    EXPECT_EQ(GamepadFamily::PlayStation, graphics::gamepadFamilyFromSDLType(SDL_GAMEPAD_TYPE_PS3));
    EXPECT_EQ(GamepadFamily::PlayStation, graphics::gamepadFamilyFromSDLType(SDL_GAMEPAD_TYPE_PS4));
    EXPECT_EQ(GamepadFamily::PlayStation, graphics::gamepadFamilyFromSDLType(SDL_GAMEPAD_TYPE_PS5));
    EXPECT_EQ(GamepadFamily::Xbox, graphics::gamepadFamilyFromSDLType(SDL_GAMEPAD_TYPE_XBOX360));
    EXPECT_EQ(GamepadFamily::Xbox, graphics::gamepadFamilyFromSDLType(SDL_GAMEPAD_TYPE_XBOXONE));
    EXPECT_EQ(GamepadFamily::Nintendo, graphics::gamepadFamilyFromSDLType(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO));

    EXPECT_EQ("Cross", gamepadButtonLabel(GamepadButton::A, GamepadFamily::PlayStation));
    EXPECT_EQ("Circle", gamepadButtonLabel(GamepadButton::B, GamepadFamily::PlayStation));
    EXPECT_EQ("Square", gamepadButtonLabel(GamepadButton::X, GamepadFamily::PlayStation));
    EXPECT_EQ("Triangle", gamepadButtonLabel(GamepadButton::Y, GamepadFamily::PlayStation));
    EXPECT_EQ("L1", gamepadButtonLabel(GamepadButton::LeftShoulder, GamepadFamily::PlayStation));
    EXPECT_EQ("R2", gamepadButtonLabel(GamepadButton::RightTrigger, GamepadFamily::PlayStation));
    EXPECT_EQ("Options", gamepadButtonLabel(GamepadButton::Start, GamepadFamily::PlayStation));
    EXPECT_EQ("Share", gamepadButtonLabel(GamepadButton::Back, GamepadFamily::PlayStation));
    EXPECT_EQ("Touchpad", gamepadButtonLabel(GamepadButton::Touchpad, GamepadFamily::PlayStation));

    EXPECT_EQ("A", gamepadButtonLabel(GamepadButton::A, GamepadFamily::Xbox));
    EXPECT_EQ("B", gamepadButtonLabel(GamepadButton::B, GamepadFamily::Xbox));
    EXPECT_EQ("X", gamepadButtonLabel(GamepadButton::X, GamepadFamily::Xbox));
    EXPECT_EQ("Y", gamepadButtonLabel(GamepadButton::Y, GamepadFamily::Xbox));
    EXPECT_EQ("LB", gamepadButtonLabel(GamepadButton::LeftShoulder, GamepadFamily::Xbox));
    EXPECT_EQ("RT", gamepadButtonLabel(GamepadButton::RightTrigger, GamepadFamily::Xbox));
    EXPECT_EQ("Menu", gamepadButtonLabel(GamepadButton::Start, GamepadFamily::Xbox));
    EXPECT_EQ("View", gamepadButtonLabel(GamepadButton::Back, GamepadFamily::Xbox));

    // PlayStation & Xbox aliases parse back to canonical buttons.
    EXPECT_EQ(GamepadButton::A, parseGamepadButton("cross"));
    EXPECT_EQ(GamepadButton::B, parseGamepadButton("circle"));
    EXPECT_EQ(GamepadButton::X, parseGamepadButton("square"));
    EXPECT_EQ(GamepadButton::Y, parseGamepadButton("triangle"));
    EXPECT_EQ(GamepadButton::LeftShoulder, parseGamepadButton("L1"));
    EXPECT_EQ(GamepadButton::RightTrigger, parseGamepadButton("R2"));
    EXPECT_EQ(GamepadButton::Touchpad, parseGamepadButton("Touchpad"));
}

TEST_F(PadInputTest, playstation_touchpad_defaults_to_map_and_prompt_style_resolves_family) {
    pad.handle(plug(1, true, GamepadFamily::PlayStation), PadMode::World);
    EXPECT_EQ(GamepadFamily::PlayStation, pad.effectiveFamily(GamepadPromptStyle::Auto));
    EXPECT_EQ(GamepadFamily::Xbox, pad.effectiveFamily(GamepadPromptStyle::Xbox));
    EXPECT_EQ(GamepadFamily::PlayStation, pad.effectiveFamily(GamepadPromptStyle::PlayStation));

    SDL_Event tp {};
    tp.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    tp.gbutton.which = 1;
    tp.gbutton.button = SDL_GAMEPAD_BUTTON_TOUCHPAD;
    auto mapped = graphics::gamepadEventFromSDL(tp);
    ASSERT_TRUE(mapped);
    EXPECT_EQ(GamepadButton::Touchpad, mapped->padButton.button);

    auto outs = pad.handle(*mapped, PadMode::World);
    ASSERT_EQ(1u, outs.size());
    expectAction(outs[0], KeyAction::Map, true);
    pad.handle(up(GamepadButton::Touchpad, 1), PadMode::World);

    // Explicit rebinding overrides the default touchpad action.
    EXPECT_TRUE(bindings.bind(KeyAction::Inventory, GamepadButton::Touchpad));
    auto rebound = pad.handle(down(GamepadButton::Touchpad, 1), PadMode::World);
    ASSERT_EQ(1u, rebound.size());
    expectAction(rebound[0], KeyAction::Inventory, true);
}

TEST(PadRumble, drives_motors_from_table_and_stops_on_expiry_or_disable) {
    struct Call {
        float low;
        float high;
        uint32_t ms;
    };
    std::vector<Call> calls;
    PadRumble rumble;
    rumble.setSink([&calls](float low, float high, uint32_t ms) {
        calls.push_back({low, high, ms});
    });

    auto table = resource::TwoDA::Builder()
                     .columns({"label", "type", "rmb_1_strength", "rmb_1_duration", "rmb_2_strength", "rmb_2_duration"})
                     .row("0", {"none", "0", "0", "0", "0", "0"})
                     .row("1", {"hit", "0", "0.8", "0.2", "0.6", "0.1"})
                     .row("2", {"quake", "1", "0.5", "0.5", "0.4", "0.5"})
                     .build();
    rumble.loadTable(*table);

    rumble.playPattern(1, 0.5f);
    ASSERT_FALSE(calls.empty());
    EXPECT_NEAR(0.4f, calls.back().low, 0.01f);
    EXPECT_NEAR(0.3f, calls.back().high, 0.01f);
    EXPECT_TRUE(rumble.isActive());

    // Advance past total duration (0.3s): motors turn off.
    rumble.update(0.35f);
    EXPECT_FALSE(rumble.isActive());
    EXPECT_FLOAT_EQ(0.0f, calls.back().low);
    EXPECT_FLOAT_EQ(0.0f, calls.back().high);

    // Looping pattern stays active until stopped or disabled.
    rumble.playPattern(2, 1.0f);
    rumble.update(1.0f);
    EXPECT_TRUE(rumble.isActive());
    rumble.setEnabled(false);
    EXPECT_FALSE(rumble.isActive());
    EXPECT_FLOAT_EQ(0.0f, calls.back().low);
}
