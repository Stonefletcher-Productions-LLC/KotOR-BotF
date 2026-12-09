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

#pragma once

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <glm/vec2.hpp>

#include "reone/input/event.h"

#include "keymap.h"

namespace reone {

namespace resource {
class TwoDA;
}

namespace game {

class UserSettings;

// Buttons & Prompts

/** Which button prompt glyphs/labels the player wants shown. */
enum class GamepadPromptStyle {
    Auto,
    Xbox,
    PlayStation
};

/** A stable, canonical button name stored in settings (layout-neutral: A, LeftBumper, ...). */
std::string gamepadButtonName(input::GamepadButton button);
/** A user-facing button label matching the active controller family (e.g. Cross/L1 vs A/LB). */
std::string gamepadButtonLabel(input::GamepadButton button, input::GamepadFamily family);
/** Parse a button name (case-insensitive; accepts canonical, Xbox and PlayStation names). */
std::optional<input::GamepadButton> parseGamepadButton(const std::string &name);
/** Readable name of a controller family ("PlayStation", "Xbox", "Nintendo", "Controller"). */
std::string gamepadFamilyName(input::GamepadFamily family);
/** Stable name / parser for prompt style settings ("Auto", "Xbox", "PlayStation"). */
std::string gamepadPromptStyleName(GamepadPromptStyle style);
GamepadPromptStyle parseGamepadPromptStyle(const std::string &name);

/**
 * Radial deadzone filter for an analog thumbstick.
 * Inside `deadZone` returns (0, 0); outside remaps magnitude smoothly from 0..1.
 */
glm::vec2 filterAnalogStick(float rawX, float rawY, float deadZone);

/**
 * Which pad button performs which in-world action (the same KeyActions the keyboard has).
 * Defaults put the common actions on the face buttons, shoulders, triggers and D-pad; they
 * are bindings like any other, loaded from and saved to the player's settings as
 * "pad.<Action>=<Button>" next to the keyboard's "key.<Action>". Start always opens the game
 * menu and the sticks always move and turn the camera, so those are not bindable.
 */
class PadBindings {
public:
    PadBindings();

    void resetToDefaults();

    std::optional<input::GamepadButton> buttonFor(KeyAction action) const { return _buttons[static_cast<size_t>(action)]; }
    std::optional<input::GamepadButton> defaultButtonFor(KeyAction action) const { return _defaults[static_cast<size_t>(action)]; }
    std::optional<KeyAction> actionFor(input::GamepadButton button) const;

    /** Buttons the player cannot rebind. */
    static bool reserved(input::GamepadButton button);
    /** Whether the action takes a pad button at all (the remappable ones). */
    static bool bindable(KeyAction action);

    /** The action that holds this button now, if it is not `action` itself. */
    std::optional<KeyAction> conflict(KeyAction action, input::GamepadButton button) const;

    /**
     * Bind a button to an action. An action that held the button takes this action's old button (a swap), as
     * for keys. False, and nothing changes, for a reserved button or an action that takes none.
     */
    bool bind(KeyAction action, input::GamepadButton button);
    void unbind(KeyAction action);

    /** Player bindings stored as "pad.<Name>=<button>"; `none` for an unbound action. */
    void applySettings(const UserSettings &settings);
    void storeSettings(UserSettings &settings) const;

private:
    std::vector<std::optional<input::GamepadButton>> _buttons;
    std::vector<std::optional<input::GamepadButton>> _defaults;
};

// Input

/** What the pad drives right now. */
enum class PadMode {
    None,        /**< a cutscene or a movie: only Back out and Start */
    World,       /**< the party in the world: left stick walks/runs analog, right stick orbits/tilts camera, buttons are actions */
    FirstPerson, /**< first-person free-look camera: right stick looks around, B/Start/R3 exits */
    Minigame,    /**< a swoop race or a turret: analog sticks & D-pad steer/aim, A/RT fire, LT brake */
    Menu         /**< any screen or modal popup: focus moves, A uses, B backs out, LB/RB tabs, LT/RT party member */
};

/** One thing the game should do because of the pad. */
struct PadOutput {
    enum class Kind {
        Action,  /**< a KeyAction pressed or released: the game does it through the keymap, as the bound key would */
        Key,     /**< a plain key pressed or released (Escape, an arrow, Space) */
        Navigate /**< a menu direction or accept */
    };
    Kind kind {Kind::Action};
    bool pressed {true};
    KeyAction action {KeyAction::ActionUp};
    input::KeyCode key {input::KeyCode::Unknown};
    input::NavigateAction navigate {input::NavigateAction::Accept};

    static PadOutput forAction(KeyAction action, bool pressed) {
        PadOutput out;
        out.kind = Kind::Action;
        out.action = action;
        out.pressed = pressed;
        return out;
    }
    static PadOutput forKey(input::KeyCode key, bool pressed) {
        PadOutput out;
        out.kind = Kind::Key;
        out.key = key;
        out.pressed = pressed;
        return out;
    }
    static PadOutput forNavigate(input::NavigateAction action) {
        PadOutput out;
        out.kind = Kind::Navigate;
        out.navigate = action;
        return out;
    }
};

/**
 * Turns gamepad events into what the game does. Pads come and go (hot-plug); the first one
 * plugged in drives the local player and the others are ignored until it goes. Everything
 * here is local: nothing about a pad ever goes on the co-op wire.
 *
 * In World, FirstPerson and Minigame modes, thumbsticks expose radial-deadzone-filtered
 * continuous analog vectors (`leftStick()`, `rightStick()`). In Menu mode the left stick also
 * drives digital directional navigation with hysteresis and hold repeat. Triggers act as
 * buttons that press at half pull and release below a third.
 */
class PadInput {
public:
    PadInput(const PadBindings &bindings) :
        _bindings(bindings) {
    }

    /** Dead zone of the sticks, 0..0.9 (default 0.25). */
    void setDeadZone(float deadZone);
    float deadZone() const { return _deadZone; }

    /** Camera stick sensitivity multiplier, 0.25..3.0 (default 1.0). */
    void setSensitivity(float sensitivity);
    float sensitivity() const { return _sensitivity; }

    /** Whether vertical camera/look stick input is inverted (default false). */
    void setInvertY(bool invert) { _invertY = invert; }
    bool invertY() const { return _invertY; }

    /** Handle one gamepad event (anything else is ignored); the outputs, in order. */
    std::vector<PadOutput> handle(const input::Event &event, PadMode mode);

    /** Time passes: held menu directions repeat. */
    std::vector<PadOutput> update(float dt, PadMode mode);

    /** The mode changed under held buttons: let them all go. */
    std::vector<PadOutput> releaseAll();

    std::optional<uint32_t> activePad() const { return _active; }
    const std::vector<uint32_t> &pads() const { return _pads; }

    /** Hardware family of the active pad (Xbox, PlayStation, Nintendo, Unknown). */
    input::GamepadFamily activeFamily() const;
    /** Effective prompt family given a user preference (Auto resolves to the active pad, defaulting to Xbox). */
    input::GamepadFamily effectiveFamily(GamepadPromptStyle style) const;

    /** Deadzone-filtered analog left stick (-1..1, right/down positive). */
    glm::vec2 leftStick() const { return _leftStick; }
    /** Deadzone-filtered analog right stick (-1..1, right/down positive). */
    glm::vec2 rightStick() const { return _rightStick; }

    // Menu repeat, in seconds.
    static constexpr float kRepeatDelay = 0.4f;
    static constexpr float kRepeatInterval = 0.12f;

private:
    const PadBindings &_bindings;
    float _deadZone {0.25f};
    float _sensitivity {1.0f};
    bool _invertY {false};
    std::vector<uint32_t> _pads;
    std::map<uint32_t, input::GamepadFamily> _padFamilies;
    std::optional<uint32_t> _active;
    std::optional<PadMode> _mode;

    std::map<input::GamepadAxis, float> _axes;
    glm::vec2 _leftStick {0.0f};
    glm::vec2 _rightStick {0.0f};
    std::set<input::GamepadButton> _held;      /**< buttons down, trigger pulls included */
    std::set<int> _stickDirections;            /**< pressed stick directions: axis * 2 + (negative ? 0 : 1) */
    std::map<int, PadOutput> _releases;        /**< by source (a button, a stick direction): what letting it go does */
    std::optional<input::NavigateAction> _repeating;
    float _repeatTimer {0.0f};

    void updateAnalogSticks();
    void switchMode(PadMode mode, std::vector<PadOutput> &out);
    void press(input::GamepadButton button, PadMode mode, std::vector<PadOutput> &out);
    void release(input::GamepadButton button, PadMode mode, std::vector<PadOutput> &out);
    void stickDirection(int direction, bool pressed, PadMode mode, std::vector<PadOutput> &out);
    void axis(input::GamepadAxis axis, float value, PadMode mode, std::vector<PadOutput> &out);
    void startRepeat(input::NavigateAction action);
};

// Rumble / Haptics

/**
 * Manages controller vibration for PlayStation and Xbox gamepads, driven by
 * KotOR's `rumble.2da` patterns (scripts & visual effects) and direct pulses.
 */
class PadRumble {
public:
    using Sink = std::function<void(float lowFreq, float highFreq, uint32_t durationMs)>;

    struct Pattern {
        float lowFreq {0.0f};
        float highFreq {0.0f};
        float duration {0.25f}; /**< seconds */
        bool looping {false};
    };

    void setSink(Sink sink) { _sink = std::move(sink); }
    void setEnabled(bool enabled);
    bool isEnabled() const { return _enabled; }

    /** Load pattern definitions from rumble.2da when available. */
    void loadTable(const resource::TwoDA &table);

    /** Start a numbered KotOR rumble pattern (1-based; scale 0..1 attenuates by distance). */
    void playPattern(int patternId, float scale = 1.0f);
    /** Stop a specific active pattern, or all patterns when patternId <= 0. */
    void stopPattern(int patternId);
    /** Play a one-shot vibration pulse (e.g. test button or camera shake). */
    void pulse(float lowFreq, float highFreq, float durationSec);
    /** Stop all active rumble immediately. */
    void stopAll();

    /** Advance active rumble timers and push updated motor values to the sink. */
    void update(float dt);

    bool isActive() const { return !_active.empty(); }
    float currentLow() const { return _lastLow; }
    float currentHigh() const { return _lastHigh; }

private:
    struct ActiveEffect {
        int patternId {0};
        float lowFreq {0.0f};
        float highFreq {0.0f};
        float remaining {0.0f};
        bool looping {false};
    };

    Pattern resolvePattern(int patternId) const;
    void applyMotors();

    Sink _sink;
    bool _enabled {true};
    std::map<int, Pattern> _table;
    std::vector<ActiveEffect> _active;
    float _lastLow {0.0f};
    float _lastHigh {0.0f};
    float _refreshTimer {0.0f};
};

} // namespace game

} // namespace reone
