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

#include "reone/graphics/gamepadevents.h"

#include <algorithm>
#include <cctype>
#include <string>

#include <SDL3/SDL_gamepad.h>

namespace reone {

namespace graphics {

static std::string lowered(const char *text) {
    std::string out;
    if (!text) {
        return out;
    }
    for (const char *p = text; *p; ++p) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*p))));
    }
    return out;
}

input::GamepadFamily gamepadFamilyFromSDLType(SDL_GamepadType type) {
    switch (type) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return input::GamepadFamily::PlayStation;
    case SDL_GAMEPAD_TYPE_XBOX360:
    case SDL_GAMEPAD_TYPE_XBOXONE:
        return input::GamepadFamily::Xbox;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
    case SDL_GAMEPAD_TYPE_GAMECUBE:
        return input::GamepadFamily::Nintendo;
    default:
        return input::GamepadFamily::Unknown;
    }
}

input::GamepadFamily gamepadFamilyForSDLId(SDL_JoystickID id) {
    SDL_Gamepad *pad = SDL_GetGamepadFromID(id);
    SDL_GamepadType type = pad ? SDL_GetRealGamepadType(pad) : SDL_GetRealGamepadTypeForID(id);
    if (auto family = gamepadFamilyFromSDLType(type); family != input::GamepadFamily::Unknown) {
        return family;
    }
    type = pad ? SDL_GetGamepadType(pad) : SDL_GetGamepadTypeForID(id);
    if (auto family = gamepadFamilyFromSDLType(type); family != input::GamepadFamily::Unknown) {
        return family;
    }
    const char *rawName = pad ? SDL_GetGamepadName(pad) : SDL_GetGamepadNameForID(id);
    std::string name = lowered(rawName);
    if (name.find("dualsense") != std::string::npos ||
        name.find("dualshock") != std::string::npos ||
        name.find("playstation") != std::string::npos ||
        name.find("ps4") != std::string::npos ||
        name.find("ps5") != std::string::npos ||
        name.find("ps3") != std::string::npos ||
        name.find("sony") != std::string::npos) {
        return input::GamepadFamily::PlayStation;
    }
    if (name.find("xbox") != std::string::npos ||
        name.find("xinput") != std::string::npos ||
        name.find("microsoft") != std::string::npos) {
        return input::GamepadFamily::Xbox;
    }
    if (name.find("nintendo") != std::string::npos ||
        name.find("switch") != std::string::npos ||
        name.find("joy-con") != std::string::npos) {
        return input::GamepadFamily::Nintendo;
    }
    return input::GamepadFamily::Unknown;
}

static std::optional<input::GamepadButton> buttonFromSDL(Uint8 button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return input::GamepadButton::A;
    case SDL_GAMEPAD_BUTTON_EAST:
        return input::GamepadButton::B;
    case SDL_GAMEPAD_BUTTON_WEST:
        return input::GamepadButton::X;
    case SDL_GAMEPAD_BUTTON_NORTH:
        return input::GamepadButton::Y;
    case SDL_GAMEPAD_BUTTON_BACK:
        return input::GamepadButton::Back;
    case SDL_GAMEPAD_BUTTON_GUIDE:
        return input::GamepadButton::Guide;
    case SDL_GAMEPAD_BUTTON_START:
        return input::GamepadButton::Start;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        return input::GamepadButton::LeftStick;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
        return input::GamepadButton::RightStick;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return input::GamepadButton::LeftShoulder;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return input::GamepadButton::RightShoulder;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        return input::GamepadButton::DPadUp;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return input::GamepadButton::DPadDown;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return input::GamepadButton::DPadLeft;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return input::GamepadButton::DPadRight;
    case SDL_GAMEPAD_BUTTON_TOUCHPAD:
        return input::GamepadButton::Touchpad;
    default:
        return std::nullopt;
    }
}

static std::optional<input::GamepadAxis> axisFromSDL(Uint8 axis) {
    switch (axis) {
    case SDL_GAMEPAD_AXIS_LEFTX:
        return input::GamepadAxis::LeftX;
    case SDL_GAMEPAD_AXIS_LEFTY:
        return input::GamepadAxis::LeftY;
    case SDL_GAMEPAD_AXIS_RIGHTX:
        return input::GamepadAxis::RightX;
    case SDL_GAMEPAD_AXIS_RIGHTY:
        return input::GamepadAxis::RightY;
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
        return input::GamepadAxis::LeftTrigger;
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
        return input::GamepadAxis::RightTrigger;
    default:
        return std::nullopt;
    }
}

std::optional<input::Event> gamepadEventFromSDL(const SDL_Event &event) {
    switch (event.type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        auto button = buttonFromSDL(event.gbutton.button);
        if (!button) {
            return std::nullopt;
        }
        return input::Event::newGamepadButton(input::GamepadButtonEvent {
            static_cast<uint32_t>(event.gbutton.which), *button, event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN});
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        auto axis = axisFromSDL(event.gaxis.axis);
        if (!axis) {
            return std::nullopt;
        }
        float value = std::clamp(static_cast<float>(event.gaxis.value) / 32767.0f, -1.0f, 1.0f);
        if (*axis == input::GamepadAxis::LeftTrigger || *axis == input::GamepadAxis::RightTrigger) {
            value = std::max(0.0f, value);
        }
        return input::Event::newGamepadAxis(input::GamepadAxisEvent {static_cast<uint32_t>(event.gaxis.which), *axis, value});
    }
    case SDL_EVENT_GAMEPAD_ADDED:
        return input::Event::newGamepadDevice(input::GamepadDeviceEvent {
            static_cast<uint32_t>(event.gdevice.which),
            true,
            gamepadFamilyForSDLId(event.gdevice.which)});
    case SDL_EVENT_GAMEPAD_REMOVED:
        return input::Event::newGamepadDevice(input::GamepadDeviceEvent {static_cast<uint32_t>(event.gdevice.which), false});
    default:
        return std::nullopt;
    }
}

} // namespace graphics

} // namespace reone
