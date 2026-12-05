/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#include "reone/graphics/window.h"

#include <cmath>
#include <sstream>
#include <string>

#include "SDL3/SDL.h"

#include "reone/system/checkutil.h"
#include "reone/system/threadutil.h"

namespace reone {

namespace graphics {

std::vector<DisplayMode> Window::displayModes() {
    std::vector<DisplayMode> result;
    int count = 0;
    SDL_DisplayMode **modes = SDL_GetFullscreenDisplayModes(SDL_GetPrimaryDisplay(), &count);
    if (!modes) {
        return result;
    }
    for (int i = 0; i < count; ++i) {
        result.push_back({modes[i]->w, modes[i]->h, static_cast<int>(std::lround(modes[i]->refresh_rate))});
    }
    SDL_free(modes);
    return result;
}

DisplayMode Window::desktopMode() {
    const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    if (!mode) {
        return {};
    }
    return {mode->w, mode->h, static_cast<int>(std::lround(mode->refresh_rate))};
}

void Window::init() {
    checkThat(!_inited, "Must not be initialized");
    checkMainThread();

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    // A 24-bit window depth buffer (SDL asks for 16), so ReShade-friendly
    // mode can hand the scene depth over at full precision.
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    int flags = SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    // Fullscreen is entered after creation, once the mode is chosen: SDL's
    // default fullscreen mode is the desktop's (borderless), which suits
    // fullscreen windowed; exclusive fullscreen needs a display mode first.
    bool fullscreen = !_options.headless && (_options.fullscreen || _options.borderless);
    if (_options.headless) {
        flags |= SDL_WINDOW_HIDDEN;
    }
    _window = SDL_CreateWindow(
        "reone",
        _options.width * _options.winScale / 100,
        _options.height * _options.winScale / 100,
        flags);
    if (!_window) {
        throw std::runtime_error("SDL_CreateWindow failed: " + std::string(SDL_GetError()));
    }
    if (fullscreen) {
        // Exclusive fullscreen takes the display mode nearest the size and
        // the refresh rate option (upstream); without a rate, the nearest
        // mode at the size.
        SDL_DisplayMode mode;
        bool exclusive = !_options.borderless &&
                         SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(_window),
                                                             _options.width, _options.height,
                                                             static_cast<float>(std::max(0, _options.refreshRate)),
                                                             false, &mode);
        SDL_SetWindowFullscreenMode(_window, exclusive ? &mode : nullptr);
        SDL_SetWindowFullscreen(_window, true);
        SDL_SyncWindow(_window);
    }
    _windowID = SDL_GetWindowID(_window);
    _context = SDL_GL_CreateContext(_window);
    if (!_context) {
        throw std::runtime_error("SDL_GL_CreateContext failed: " + std::string(SDL_GetError()));
    }
    // Headless runs use a fixed frame time (engine.cpp, headlessFrameTime), so
    // nothing needs wall pacing: vsync would only pin scripted runs to the
    // display rate. Windowed runs keep the vsync option.
    _vsync = _options.vsync && !_options.headless;
    SDL_GL_SetSwapInterval(_vsync ? 1 : 0);

    _inited = true;
}

void Window::deinit() {
    if (!_inited) {
        return;
    }
    SDL_GL_DestroyContext(_context);
    SDL_DestroyWindow(_window);
    _inited = false;
}

void Window::setTextInputActive(bool active) {
    if (!_inited || active == isTextInputActive()) {
        return;
    }
    if (active) {
        SDL_StartTextInput(_window);
    } else {
        SDL_StopTextInput(_window);
    }
}

bool Window::isTextInputActive() const {
    return _inited && SDL_TextInputActive(_window);
}

bool Window::isAssociatedWith(const SDL_Event &event) const {
    if (event.type >= SDL_EVENT_WINDOW_FIRST && event.type <= SDL_EVENT_WINDOW_LAST) {
        return event.window.windowID == _windowID;
    }

    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        return event.key.windowID == _windowID;
    case SDL_EVENT_KEY_UP:
        return event.key.windowID == _windowID;
    case SDL_EVENT_MOUSE_MOTION:
        return event.motion.windowID == _windowID;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        return event.button.windowID == _windowID;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        return event.button.windowID == _windowID;
    case SDL_EVENT_MOUSE_WHEEL:
        return event.wheel.windowID == _windowID;
    case SDL_EVENT_TEXT_INPUT:
        return event.text.windowID == _windowID;
    default:
        return false;
    }
}

bool Window::handle(const SDL_Event &event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (handleKeyDownEvent(event.key)) {
            return true;
        }
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        _inFocus = true;
        return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        _inFocus = false;
        return true;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        _closeRequested = true;
        return true;
    default:
        break;
    }
    return false;
}

bool Window::handleKeyDownEvent(const SDL_KeyboardEvent &event) {
    switch (event.scancode) {
    case SDL_SCANCODE_C:
        if (event.mod & SDL_KMOD_CTRL) {
            _closeRequested = true;
            return true;
        }
        break;
    default:
        break;
    }
    return false;
}

// V-Sync follows the option as the options pages change it.
void Window::swap() {
    bool vsync = _options.vsync && !_options.headless;
    if (_vsync != vsync) {
        _vsync = vsync;
        SDL_GL_SetSwapInterval(_vsync ? 1 : 0);
    }
    SDL_GL_SwapWindow(_window);
}

void Window::setRelativeMouseMode(bool isRelative) {
    SDL_SetWindowRelativeMouseMode(_window, isRelative);
}

glm::ivec2 Window::size() const {
    glm::ivec2 size {0};
    SDL_GetWindowSize(_window, &size.x, &size.y);
    return size;
}

glm::ivec2 Window::pixelSize() const {
    glm::ivec2 size {0};
    SDL_GetWindowSizeInPixels(_window, &size.x, &size.y);
    return size;
}

void Window::warpMouse(float x, float y) {
    SDL_WarpMouseInWindow(_window, x, y);
}

std::string Window::describe() const {
    if (!_window) {
        return "Display: no window";
    }
    const SDL_DisplayID display = SDL_GetDisplayForWindow(_window);
    const char *name = SDL_GetDisplayName(display);
    SDL_Rect bounds {};
    SDL_GetDisplayBounds(display, &bounds);
    const bool primary = display == SDL_GetPrimaryDisplay();
    const float scale = SDL_GetDisplayContentScale(display);
    const glm::ivec2 units = size();
    const glm::ivec2 pixels = pixelSize();
    const char *mode = _options.headless   ? "headless"
                       : _options.borderless ? "borderless"
                       : _options.fullscreen ? "fullscreen"
                                             : "windowed";
    std::ostringstream line;
    line << "Display: window on \"" << (name ? name : "?") << "\"" << (primary ? " (primary)" : "")
         << " at " << bounds.x << "," << bounds.y << " " << bounds.w << "x" << bounds.h
         << " scale " << scale << "; window " << units.x << "x" << units.y
         << ", " << pixels.x << "x" << pixels.y << " pixels; " << mode
         << ", layout " << _options.width << "x" << _options.height;
    return line.str();
}

} // namespace graphics

} // namespace reone
