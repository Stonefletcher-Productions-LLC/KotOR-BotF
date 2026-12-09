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

#include "reone/game/padinput.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "reone/game/usersettings.h"
#include "reone/resource/2da.h"

namespace reone {

namespace game {

using input::GamepadAxis;
using input::GamepadButton;
using input::GamepadFamily;
using input::KeyCode;
using input::NavigateAction;

namespace {

struct NamedButton {
    const char *name;
    GamepadButton button;
};

// The first name for a button is the canonical one stored in settings.
// Aliases cover common Xbox and PlayStation names for hand-edited settings.
const NamedButton kButtons[] {
    {"A", GamepadButton::A},
    {"Cross", GamepadButton::A},
    {"B", GamepadButton::B},
    {"Circle", GamepadButton::B},
    {"X", GamepadButton::X},
    {"Square", GamepadButton::X},
    {"Y", GamepadButton::Y},
    {"Triangle", GamepadButton::Y},
    {"Back", GamepadButton::Back},
    {"Select", GamepadButton::Back},
    {"View", GamepadButton::Back},
    {"Share", GamepadButton::Back},
    {"Create", GamepadButton::Back},
    {"Guide", GamepadButton::Guide},
    {"PS", GamepadButton::Guide},
    {"Xbox", GamepadButton::Guide},
    {"Start", GamepadButton::Start},
    {"Menu", GamepadButton::Start},
    {"Options", GamepadButton::Start},
    {"LeftStick", GamepadButton::LeftStick},
    {"L3", GamepadButton::LeftStick},
    {"LS", GamepadButton::LeftStick},
    {"RightStick", GamepadButton::RightStick},
    {"R3", GamepadButton::RightStick},
    {"RS", GamepadButton::RightStick},
    {"LeftBumper", GamepadButton::LeftShoulder},
    {"LB", GamepadButton::LeftShoulder},
    {"L1", GamepadButton::LeftShoulder},
    {"RightBumper", GamepadButton::RightShoulder},
    {"RB", GamepadButton::RightShoulder},
    {"R1", GamepadButton::RightShoulder},
    {"DPadUp", GamepadButton::DPadUp},
    {"DPadDown", GamepadButton::DPadDown},
    {"DPadLeft", GamepadButton::DPadLeft},
    {"DPadRight", GamepadButton::DPadRight},
    {"LeftTrigger", GamepadButton::LeftTrigger},
    {"LT", GamepadButton::LeftTrigger},
    {"L2", GamepadButton::LeftTrigger},
    {"RightTrigger", GamepadButton::RightTrigger},
    {"RT", GamepadButton::RightTrigger},
    {"R2", GamepadButton::RightTrigger},
    {"Touchpad", GamepadButton::Touchpad},
};

std::string lowered(const std::string &s) {
    std::string out;
    for (char c : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

struct DefaultPadBinding {
    GamepadButton button;
    KeyAction action;
};

// The shipped layout: A acts, B cancels, X pauses, Y opens the map; the bumpers cycle
// targets, the triggers switch the party leader and solo mode; the D-pad is the quick slots.
const DefaultPadBinding kDefaultPad[] {
    {GamepadButton::A, KeyAction::DefaultAction},
    {GamepadButton::B, KeyAction::CancelCombat},
    {GamepadButton::X, KeyAction::Pause},
    {GamepadButton::Y, KeyAction::Map},
    {GamepadButton::LeftShoulder, KeyAction::SelectPrev},
    {GamepadButton::RightShoulder, KeyAction::SelectNext},
    {GamepadButton::LeftTrigger, KeyAction::ChangeChar},
    {GamepadButton::RightTrigger, KeyAction::PartyActive},
    {GamepadButton::DPadLeft, KeyAction::TargetLeftAct},
    {GamepadButton::DPadUp, KeyAction::TargetMiddleAct},
    {GamepadButton::DPadRight, KeyAction::TargetRightAct},
    {GamepadButton::DPadDown, KeyAction::PersonalPowerAct},
    {GamepadButton::Back, KeyAction::Quests},
    {GamepadButton::LeftStick, KeyAction::Stealth},
    {GamepadButton::RightStick, KeyAction::Flourish},
};

constexpr float kPressTravel = 0.5f;   // a stick or trigger counts as pressed past this
constexpr float kTriggerRelease = 0.3f;

int releaseToken(GamepadButton button) {
    return 100 + static_cast<int>(button);
}

int stickIndex(GamepadAxis axis) {
    switch (axis) {
    case GamepadAxis::LeftX:
        return 0;
    case GamepadAxis::LeftY:
        return 1;
    case GamepadAxis::RightX:
        return 2;
    case GamepadAxis::RightY:
        return 3;
    default:
        return -1;
    }
}

std::optional<NavigateAction> dpadNavigate(GamepadButton button) {
    switch (button) {
    case GamepadButton::DPadUp:
        return NavigateAction::Up;
    case GamepadButton::DPadDown:
        return NavigateAction::Down;
    case GamepadButton::DPadLeft:
        return NavigateAction::Left;
    case GamepadButton::DPadRight:
        return NavigateAction::Right;
    default:
        return std::nullopt;
    }
}

KeyCode arrowKey(NavigateAction action) {
    switch (action) {
    case NavigateAction::Up:
        return KeyCode::Up;
    case NavigateAction::Down:
        return KeyCode::Down;
    case NavigateAction::Left:
        return KeyCode::Left;
    default:
        return KeyCode::Right;
    }
}

} // namespace

std::string gamepadButtonName(GamepadButton button) {
    for (const auto &named : kButtons) {
        if (named.button == button) {
            return named.name;
        }
    }
    return "None";
}

std::string gamepadButtonLabel(GamepadButton button, GamepadFamily family) {
    const bool ps = family == GamepadFamily::PlayStation;
    switch (button) {
    case GamepadButton::A:
        return ps ? "Cross" : "A";
    case GamepadButton::B:
        return ps ? "Circle" : "B";
    case GamepadButton::X:
        return ps ? "Square" : "X";
    case GamepadButton::Y:
        return ps ? "Triangle" : "Y";
    case GamepadButton::Back:
        return ps ? "Share" : "View";
    case GamepadButton::Guide:
        return ps ? "PS" : "Xbox";
    case GamepadButton::Start:
        return ps ? "Options" : "Menu";
    case GamepadButton::LeftStick:
        return ps ? "L3" : "LS";
    case GamepadButton::RightStick:
        return ps ? "R3" : "RS";
    case GamepadButton::LeftShoulder:
        return ps ? "L1" : "LB";
    case GamepadButton::RightShoulder:
        return ps ? "R1" : "RB";
    case GamepadButton::DPadUp:
        return "D-Pad Up";
    case GamepadButton::DPadDown:
        return "D-Pad Down";
    case GamepadButton::DPadLeft:
        return "D-Pad Left";
    case GamepadButton::DPadRight:
        return "D-Pad Right";
    case GamepadButton::LeftTrigger:
        return ps ? "L2" : "LT";
    case GamepadButton::RightTrigger:
        return ps ? "R2" : "RT";
    case GamepadButton::Touchpad:
        return "Touchpad";
    default:
        return "None";
    }
}

std::optional<GamepadButton> parseGamepadButton(const std::string &name) {
    auto wanted = lowered(name);
    for (const auto &named : kButtons) {
        if (lowered(named.name) == wanted) {
            return named.button;
        }
    }
    return std::nullopt;
}

std::string gamepadFamilyName(GamepadFamily family) {
    switch (family) {
    case GamepadFamily::PlayStation:
        return "PlayStation";
    case GamepadFamily::Xbox:
        return "Xbox";
    case GamepadFamily::Nintendo:
        return "Nintendo";
    default:
        return "Controller";
    }
}

std::string gamepadPromptStyleName(GamepadPromptStyle style) {
    switch (style) {
    case GamepadPromptStyle::Xbox:
        return "Xbox";
    case GamepadPromptStyle::PlayStation:
        return "PlayStation";
    default:
        return "Auto";
    }
}

GamepadPromptStyle parseGamepadPromptStyle(const std::string &name) {
    auto low = lowered(name);
    if (low == "xbox") {
        return GamepadPromptStyle::Xbox;
    }
    if (low == "playstation" || low == "ps" || low == "ps4" || low == "ps5") {
        return GamepadPromptStyle::PlayStation;
    }
    return GamepadPromptStyle::Auto;
}

glm::vec2 filterAnalogStick(float rawX, float rawY, float deadZone) {
    if (!std::isfinite(rawX)) {
        rawX = 0.0f;
    }
    if (!std::isfinite(rawY)) {
        rawY = 0.0f;
    }
    rawX = std::clamp(rawX, -1.0f, 1.0f);
    rawY = std::clamp(rawY, -1.0f, 1.0f);
    deadZone = std::clamp(deadZone, 0.0f, 0.9f);
    float mag = std::sqrt(rawX * rawX + rawY * rawY);
    if (mag <= deadZone || mag <= 1e-6f) {
        return glm::vec2(0.0f);
    }
    float remapped = std::clamp((mag - deadZone) / std::max(0.01f, 1.0f - deadZone), 0.0f, 1.0f);
    return glm::vec2(rawX / mag, rawY / mag) * remapped;
}

PadBindings::PadBindings() {
    _defaults.assign(static_cast<size_t>(KeyAction::Count), std::nullopt);
    for (const auto &binding : kDefaultPad) {
        _defaults[static_cast<size_t>(binding.action)] = binding.button;
    }
    _buttons = _defaults;
}

void PadBindings::resetToDefaults() {
    _buttons = _defaults;
}

bool PadBindings::reserved(GamepadButton button) {
    return button == GamepadButton::Start || button == GamepadButton::Guide;
}

bool PadBindings::bindable(KeyAction action) {
    return keyActionInfo(action).remappable;
}

std::optional<KeyAction> PadBindings::actionFor(GamepadButton button) const {
    for (size_t i = 0; i < _buttons.size(); ++i) {
        if (_buttons[i] && *_buttons[i] == button) {
            return static_cast<KeyAction>(i);
        }
    }
    return std::nullopt;
}

std::optional<KeyAction> PadBindings::conflict(KeyAction action, GamepadButton button) const {
    auto holder = actionFor(button);
    if (holder && *holder != action) {
        return holder;
    }
    return std::nullopt;
}

bool PadBindings::bind(KeyAction action, GamepadButton button) {
    if (reserved(button) || !bindable(action)) {
        return false;
    }
    size_t index = static_cast<size_t>(action);
    auto old = _buttons[index];
    if (auto holder = conflict(action, button)) {
        _buttons[static_cast<size_t>(*holder)] = old;
    }
    _buttons[index] = button;
    return true;
}

void PadBindings::unbind(KeyAction action) {
    if (bindable(action)) {
        _buttons[static_cast<size_t>(action)].reset();
    }
}

void PadBindings::applySettings(const UserSettings &settings) {
    for (const auto &info : keyActionInfos()) {
        if (!info.remappable) {
            continue;
        }
        auto value = settings.get(std::string("pad.") + info.name);
        if (!value) {
            continue;
        }
        if (lowered(*value) == "none") {
            unbind(info.action);
        } else if (auto button = parseGamepadButton(*value)) {
            bind(info.action, *button);
        }
    }
}

void PadBindings::storeSettings(UserSettings &settings) const {
    for (const auto &info : keyActionInfos()) {
        std::string key = std::string("pad.") + info.name;
        size_t index = static_cast<size_t>(info.action);
        if (!info.remappable || _buttons[index] == _defaults[index]) {
            settings.erase(key);
        } else {
            settings.set(key, _buttons[index] ? gamepadButtonName(*_buttons[index]) : "None");
        }
    }
}

void PadInput::setDeadZone(float deadZone) {
    _deadZone = std::clamp(deadZone, 0.0f, 0.9f);
    updateAnalogSticks();
}

void PadInput::setSensitivity(float sensitivity) {
    if (!std::isfinite(sensitivity)) {
        return;
    }
    _sensitivity = std::clamp(sensitivity, 0.25f, 3.0f);
}

GamepadFamily PadInput::activeFamily() const {
    if (!_active) {
        return GamepadFamily::Unknown;
    }
    auto it = _padFamilies.find(*_active);
    return it != _padFamilies.end() ? it->second : GamepadFamily::Unknown;
}

GamepadFamily PadInput::effectiveFamily(GamepadPromptStyle style) const {
    switch (style) {
    case GamepadPromptStyle::PlayStation:
        return GamepadFamily::PlayStation;
    case GamepadPromptStyle::Xbox:
        return GamepadFamily::Xbox;
    case GamepadPromptStyle::Auto:
    default: {
        GamepadFamily detected = activeFamily();
        return detected == GamepadFamily::PlayStation ? GamepadFamily::PlayStation : GamepadFamily::Xbox;
    }
    }
}

void PadInput::updateAnalogSticks() {
    auto axisValue = [this](GamepadAxis a) {
        auto it = _axes.find(a);
        return it != _axes.end() ? it->second : 0.0f;
    };
    _leftStick = filterAnalogStick(axisValue(GamepadAxis::LeftX), axisValue(GamepadAxis::LeftY), _deadZone);
    _rightStick = filterAnalogStick(axisValue(GamepadAxis::RightX), axisValue(GamepadAxis::RightY), _deadZone);
}

std::vector<PadOutput> PadInput::releaseAll() {
    std::vector<PadOutput> out;
    for (auto &[token, release] : _releases) {
        out.push_back(release);
    }
    _releases.clear();
    _held.clear();
    _axes.clear();
    _leftStick = glm::vec2(0.0f);
    _rightStick = glm::vec2(0.0f);
    _stickDirections.clear();
    _repeating.reset();
    return out;
}

void PadInput::switchMode(PadMode mode, std::vector<PadOutput> &out) {
    if (_mode && *_mode != mode) {
        auto released = releaseAll();
        out.insert(out.end(), released.begin(), released.end());
    }
    _mode = mode;
}

void PadInput::startRepeat(NavigateAction action) {
    _repeating = action;
    _repeatTimer = kRepeatDelay;
}

void PadInput::press(GamepadButton button, PadMode mode, std::vector<PadOutput> &out) {
    int token = releaseToken(button);
    auto key = [&](KeyCode code) {
        out.push_back(PadOutput::forKey(code, true));
        _releases[token] = PadOutput::forKey(code, false);
    };
    if (button == GamepadButton::Start || (button == GamepadButton::B && mode != PadMode::World)) {
        key(KeyCode::Escape);
        return;
    }
    switch (mode) {
    case PadMode::None:
        return;
    case PadMode::FirstPerson:
        if (button == GamepadButton::RightStick) {
            key(KeyCode::Escape);
        }
        return;
    case PadMode::World:
        if (auto action = _bindings.actionFor(button)) {
            out.push_back(PadOutput::forAction(*action, true));
            _releases[token] = PadOutput::forAction(*action, false);
        } else if (button == GamepadButton::Touchpad) {
            // PlayStation touchpad click defaults to Map unless rebound elsewhere.
            out.push_back(PadOutput::forAction(KeyAction::Map, true));
            _releases[token] = PadOutput::forAction(KeyAction::Map, false);
        }
        return;
    case PadMode::Minigame:
        if (button == GamepadButton::A || button == GamepadButton::RightTrigger) {
            key(KeyCode::Space);
        } else if (button == GamepadButton::LeftTrigger) {
            key(KeyCode::Down);
        } else if (auto direction = dpadNavigate(button)) {
            key(arrowKey(*direction));
        }
        return;
    case PadMode::Menu:
        if (button == GamepadButton::A) {
            out.push_back(PadOutput::forNavigate(NavigateAction::Accept));
        } else if (button == GamepadButton::LeftShoulder) {
            out.push_back(PadOutput::forNavigate(NavigateAction::PrevTab));
        } else if (button == GamepadButton::RightShoulder) {
            out.push_back(PadOutput::forNavigate(NavigateAction::NextTab));
        } else if (button == GamepadButton::LeftTrigger) {
            out.push_back(PadOutput::forNavigate(NavigateAction::PrevCharacter));
        } else if (button == GamepadButton::RightTrigger) {
            out.push_back(PadOutput::forNavigate(NavigateAction::NextCharacter));
        } else if (button == GamepadButton::X) {
            out.push_back(PadOutput::forNavigate(NavigateAction::Secondary));
        } else if (button == GamepadButton::Y) {
            out.push_back(PadOutput::forNavigate(NavigateAction::Tertiary));
        } else if (auto direction = dpadNavigate(button)) {
            out.push_back(PadOutput::forNavigate(*direction));
            startRepeat(*direction);
        }
        return;
    }
}

void PadInput::release(GamepadButton button, PadMode mode, std::vector<PadOutput> &out) {
    auto it = _releases.find(releaseToken(button));
    if (it != _releases.end()) {
        out.push_back(it->second);
        _releases.erase(it);
    }
    if (mode == PadMode::Menu) {
        if (auto direction = dpadNavigate(button); direction && _repeating == direction) {
            _repeating.reset();
        }
    }
}

void PadInput::stickDirection(int direction, bool pressed, PadMode mode, std::vector<PadOutput> &out) {
    int stick = direction / 2;
    bool positive = direction % 2 == 1;
    if (!pressed) {
        auto it = _releases.find(direction);
        if (it != _releases.end()) {
            out.push_back(it->second);
            _releases.erase(it);
        }
        // A menu direction stops repeating when its stick lets go.
        if (mode == PadMode::Menu && stick == 1 && _repeating) {
            NavigateAction was = positive ? NavigateAction::Down : NavigateAction::Up;
            if (_repeating == was) {
                _repeating.reset();
            }
        }
        if (mode == PadMode::Menu && stick == 0 && _repeating) {
            NavigateAction was = positive ? NavigateAction::Right : NavigateAction::Left;
            if (_repeating == was) {
                _repeating.reset();
            }
        }
        return;
    }
    std::optional<NavigateAction> nav;
    if (stick == 0) {
        nav = positive ? NavigateAction::Right : NavigateAction::Left;
    } else if (stick == 1) {
        nav = positive ? NavigateAction::Down : NavigateAction::Up;
    }
    if (mode == PadMode::Menu && nav) {
        out.push_back(PadOutput::forNavigate(*nav));
        startRepeat(*nav);
    }
}

void PadInput::axis(GamepadAxis which, float value, PadMode mode, std::vector<PadOutput> &out) {
    if (which == GamepadAxis::LeftTrigger || which == GamepadAxis::RightTrigger) {
        auto button = which == GamepadAxis::LeftTrigger ? GamepadButton::LeftTrigger : GamepadButton::RightTrigger;
        bool held = _held.count(button) > 0;
        if (!held && value >= kPressTravel) {
            _held.insert(button);
            press(button, mode, out);
        } else if (held && value <= kTriggerRelease) {
            _held.erase(button);
            release(button, mode, out);
        }
        return;
    }
    int stick = stickIndex(which);
    if (stick < 0) {
        return;
    }
    _axes[which] = value;
    updateAnalogSticks();

    // Menu mode uses digital left-stick directions with hysteresis and hold repeat.
    if (mode == PadMode::Menu && stick <= 1) {
        float pressThreshold = std::max(kPressTravel, _deadZone + 0.05f);
        for (int sign = 0; sign < 2; ++sign) {
            int direction = stick * 2 + sign;
            float signed_ = sign == 1 ? value : -value;
            bool held = _stickDirections.count(direction) > 0;
            if (!held && signed_ >= pressThreshold) {
                _stickDirections.insert(direction);
                stickDirection(direction, true, mode, out);
            } else if (held && signed_ < _deadZone) {
                _stickDirections.erase(direction);
                stickDirection(direction, false, mode, out);
            }
        }
    }
}

std::vector<PadOutput> PadInput::handle(const input::Event &event, PadMode mode) {
    std::vector<PadOutput> out;
    if (!event.isGamepad()) {
        return out;
    }
    if (event.type == input::EventType::GamepadDevice) {
        uint32_t pad = event.padDevice.pad;
        auto known = std::find(_pads.begin(), _pads.end(), pad);
        if (event.padDevice.connected) {
            if (known == _pads.end()) {
                _pads.push_back(pad);
            }
            _padFamilies[pad] = event.padDevice.family;
            if (!_active) {
                _active = pad;
            }
        } else if (known != _pads.end()) {
            _pads.erase(known);
            _padFamilies.erase(pad);
            if (_active == pad) {
                out = releaseAll(); // the pad that was held is gone: nothing stays pressed
                _active = _pads.empty() ? std::nullopt : std::optional<uint32_t>(_pads.front());
            }
        }
        return out;
    }
    uint32_t pad = event.type == input::EventType::GamepadAxisMotion ? event.padAxis.pad : event.padButton.pad;
    if (!_active) {
        // A pad that never announced itself: take it.
        _active = pad;
        _pads.push_back(pad);
    }
    if (pad != *_active) {
        return out; // the first pad drives the local player
    }
    switchMode(mode, out);
    switch (event.type) {
    case input::EventType::GamepadButtonDown:
        if (_held.insert(event.padButton.button).second) {
            press(event.padButton.button, mode, out);
        }
        break;
    case input::EventType::GamepadButtonUp:
        if (_held.erase(event.padButton.button)) {
            release(event.padButton.button, mode, out);
        }
        break;
    case input::EventType::GamepadAxisMotion: {
        float value = std::isfinite(event.padAxis.value) ? std::clamp(event.padAxis.value, -1.0f, 1.0f) : 0.0f;
        axis(event.padAxis.axis, value, mode, out);
        break;
    }
    default:
        break;
    }
    return out;
}

std::vector<PadOutput> PadInput::update(float dt, PadMode mode) {
    std::vector<PadOutput> out;
    switchMode(mode, out);
    if (_repeating && mode == PadMode::Menu && dt > 0.0f) {
        _repeatTimer -= dt;
        while (_repeatTimer <= 0.0f) {
            out.push_back(PadOutput::forNavigate(*_repeating));
            _repeatTimer += kRepeatInterval;
        }
    }
    return out;
}

// Rumble

void PadRumble::setEnabled(bool enabled) {
    if (_enabled == enabled) {
        return;
    }
    _enabled = enabled;
    if (!_enabled) {
        stopAll();
    }
}

void PadRumble::loadTable(const resource::TwoDA &table) {
    _table.clear();
    for (int row = 0; row < table.getRowCount(); ++row) {
        // KotOR's rumble.2da stores per-motor steps (rmb_1_strength / rmb_1_duration ...)
        // and a type column (1 = looping, 0 = one-shot). Read the peak strengths and total duration.
        float low = 0.0f;
        float high = 0.0f;
        float duration = 0.0f;
        bool foundColumns = false;
        for (int step = 1; step <= 4; ++step) {
            std::string strengthCol = "rmb_" + std::to_string(step) + "_strength";
            std::string durationCol = "rmb_" + std::to_string(step) + "_duration";
            float s = table.getFloat(row, strengthCol, -1.0f);
            float d = table.getFloat(row, durationCol, -1.0f);
            if (s >= 0.0f || d >= 0.0f) {
                foundColumns = true;
                float clamped = std::clamp(s < 0.0f ? 0.0f : s, 0.0f, 1.0f);
                if (step % 2 == 1) {
                    low = std::max(low, clamped);
                } else {
                    high = std::max(high, clamped);
                }
                if (d > 0.0f) {
                    duration += d;
                }
            }
        }
        if (!foundColumns) {
            continue;
        }
        if (high <= 0.0f && low > 0.0f) {
            high = low * 0.6f;
        }
        Pattern pat;
        pat.lowFreq = std::clamp(low, 0.0f, 1.0f);
        pat.highFreq = std::clamp(high, 0.0f, 1.0f);
        pat.duration = std::clamp(duration > 0.0f ? duration : 0.35f, 0.05f, 10.0f);
        pat.looping = table.getInt(row, "type", 0) != 0;
        if (pat.lowFreq > 0.0f || pat.highFreq > 0.0f) {
            _table[row] = pat;
        }
    }
}

PadRumble::Pattern PadRumble::resolvePattern(int patternId) const {
    if (auto it = _table.find(patternId); it != _table.end()) {
        return it->second;
    }
    // Tuned fallback profiles for KotOR's numbered rumble patterns (1..16+).
    switch (patternId) {
    case 1:
        return {0.25f, 0.35f, 0.15f, false}; // light tap / impact
    case 2:
        return {0.45f, 0.40f, 0.25f, false}; // medium hit
    case 3:
        return {0.75f, 0.55f, 0.40f, false}; // heavy hit / blast
    case 4:
        return {0.90f, 0.70f, 0.65f, false}; // explosion
    case 5:
        return {0.55f, 0.25f, 0.80f, false}; // tremor / engine surge
    case 14:
        return {0.65f, 0.45f, 0.45f, false}; // VFX blast / Force impact
    case 15:
        return {0.85f, 0.60f, 0.75f, false}; // heavy cutscene shake
    case 16:
        return {0.50f, 0.30f, 1.20f, true};  // sustained ship / earthquake rumble
    default:
        return {0.50f, 0.40f, 0.30f, false};
    }
}

void PadRumble::playPattern(int patternId, float scale) {
    if (!_enabled || patternId <= 0) {
        return;
    }
    scale = std::clamp(scale, 0.0f, 1.0f);
    if (scale <= 0.01f) {
        return;
    }
    Pattern pat = resolvePattern(patternId);
    // Replace any existing instance of the same pattern so repeated triggers refresh cleanly.
    _active.erase(
        std::remove_if(_active.begin(), _active.end(), [patternId](const ActiveEffect &e) {
            return e.patternId == patternId;
        }),
        _active.end());
    ActiveEffect effect;
    effect.patternId = patternId;
    effect.lowFreq = std::clamp(pat.lowFreq * scale, 0.0f, 1.0f);
    effect.highFreq = std::clamp(pat.highFreq * scale, 0.0f, 1.0f);
    effect.remaining = pat.duration;
    effect.looping = pat.looping;
    _active.push_back(effect);
    applyMotors();
}

void PadRumble::stopPattern(int patternId) {
    if (patternId <= 0) {
        stopAll();
        return;
    }
    auto before = _active.size();
    _active.erase(
        std::remove_if(_active.begin(), _active.end(), [patternId](const ActiveEffect &e) {
            return e.patternId == patternId;
        }),
        _active.end());
    if (_active.size() != before) {
        applyMotors();
    }
}

void PadRumble::pulse(float lowFreq, float highFreq, float durationSec) {
    if (!_enabled || durationSec <= 0.0f) {
        return;
    }
    ActiveEffect effect;
    effect.patternId = 0;
    effect.lowFreq = std::clamp(lowFreq, 0.0f, 1.0f);
    effect.highFreq = std::clamp(highFreq, 0.0f, 1.0f);
    effect.remaining = std::clamp(durationSec, 0.02f, 5.0f);
    effect.looping = false;
    if (effect.lowFreq <= 0.0f && effect.highFreq <= 0.0f) {
        return;
    }
    _active.push_back(effect);
    applyMotors();
}

void PadRumble::stopAll() {
    _active.clear();
    _refreshTimer = 0.0f;
    if (_lastLow != 0.0f || _lastHigh != 0.0f) {
        _lastLow = 0.0f;
        _lastHigh = 0.0f;
        if (_sink) {
            _sink(0.0f, 0.0f, 0);
        }
    }
}

void PadRumble::update(float dt) {
    if (!_enabled) {
        stopAll();
        return;
    }
    if (_active.empty()) {
        return;
    }
    if (dt > 0.0f) {
        for (auto &effect : _active) {
            if (!effect.looping) {
                effect.remaining -= dt;
            }
        }
        _active.erase(
            std::remove_if(_active.begin(), _active.end(), [](const ActiveEffect &e) {
                return !e.looping && e.remaining <= 0.0f;
            }),
            _active.end());
        _refreshTimer -= dt;
    }
    applyMotors();
}

void PadRumble::applyMotors() {
    float low = 0.0f;
    float high = 0.0f;
    float maxRemaining = 0.0f;
    bool anyLooping = false;
    for (const auto &effect : _active) {
        low = std::max(low, effect.lowFreq);
        high = std::max(high, effect.highFreq);
        if (effect.looping) {
            anyLooping = true;
        } else {
            maxRemaining = std::max(maxRemaining, effect.remaining);
        }
    }
    const bool changed = std::abs(low - _lastLow) > 0.01f || std::abs(high - _lastHigh) > 0.01f;
    const bool needsRefresh = (low > 0.0f || high > 0.0f) && _refreshTimer <= 0.0f;
    if (!changed && !needsRefresh) {
        return;
    }
    _lastLow = low;
    _lastHigh = high;
    if (low <= 0.0f && high <= 0.0f) {
        _refreshTimer = 0.0f;
        if (_sink) {
            _sink(0.0f, 0.0f, 0);
        }
        return;
    }
    // Keep hardware rumble topped up with short slices so an unexpected hang never vibrates forever.
    float sliceSec = anyLooping ? 0.5f : std::min(0.5f, std::max(0.05f, maxRemaining));
    _refreshTimer = sliceSec * 0.5f;
    if (_sink) {
        _sink(low, high, static_cast<uint32_t>(std::lround(sliceSec * 1000.0f)));
    }
}

} // namespace game

} // namespace reone
