/* Copyright (c) 2026 The reone project contributors */

// The easter eggs' neon signs (easteregg.h): a glowing, flickering line of
// text over a stage prop, in the HUD font on a dark plate with a tube-coloured
// frame. Each screen draws it from its own prop (a guest's replica too), so
// nothing goes on the wire. Tacky on purpose.

#include "reone/game/gui/hud.h"

#include "reone/game/easteregg.h"
#include "reone/game/game.h"
#include "reone/game/object/camera.h"
#include "reone/graphics/camera.h"
#include "reone/graphics/context.h"
#include "reone/graphics/font.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/uniforms.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/fonts.h"
#include "reone/scene/node/camera.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

using namespace reone::graphics;

namespace reone {

namespace game {

namespace {

constexpr float kSignRange = 30.0f; // metres from the camera

void signRect(ServicesView &services, glm::vec2 position, glm::vec2 size, glm::vec4 color) {
    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(position.x, position.y, 0.0f));
    transform = glm::scale(transform, glm::vec3(size.x, size.y, 1.0f));
    services.graphics.uniforms.setLocals([transform, color](auto &locals) {
        locals.reset();
        locals.model = transform;
        locals.color = color;
    });
    services.graphics.context.useProgram(services.graphics.shaderRegistry.get(ShaderProgramId::mvpColor));
    services.graphics.meshRegistry.get(MeshName::quad).draw(services.graphics.statistic);
}

// One neon line: a soft halo of the tube colour around a pale core.
void neonLine(Font &font, const std::string &text, glm::vec2 at, glm::vec3 colour, float glow, float scale) {
    if (glow <= 0.0f) {
        // Tubes off: just the dull glass.
        font.render(text, glm::vec3(at, 0.0f), glm::vec4(colour * 0.25f, 0.6f), TextGravity::CenterCenter, scale);
        return;
    }
    for (float radius : {3.0f, 1.5f}) {
        for (int i = 0; i < 8; ++i) {
            float angle = static_cast<float>(i) * 0.785398f;
            glm::vec2 offset(std::cos(angle) * radius * scale, std::sin(angle) * radius * scale);
            font.render(text, glm::vec3(at + offset, 0.0f), glm::vec4(colour, 0.16f * glow), TextGravity::CenterCenter, scale);
        }
    }
    glm::vec3 core = glm::mix(colour, glm::vec3(1.0f), 0.55f);
    font.render(text, glm::vec3(at, 0.0f), glm::vec4(core, glow), TextGravity::CenterCenter, scale);
}

} // namespace

void HUD::renderStagePropSigns() {
    if (_game.currentScreen() != Game::Screen::InGame || _game.isMoviePlaying() || _game.miniGame()) {
        return;
    }
    auto cameraType = _game.cameraType();
    if (cameraType != CameraType::ThirdPerson && cameraType != CameraType::FirstPerson) {
        return; // not in conversations or cutscenes
    }
    auto signs = stagePropSigns(_game);
    if (signs.empty()) {
        return;
    }
    std::shared_ptr<graphics::Camera> graphicsCamera;
    if (auto camera = _game.getActiveCamera()) {
        if (auto node = camera->cameraSceneNode()) {
            graphicsCamera = node->camera();
        }
    }
    if (!graphicsCamera) {
        return;
    }
    const auto &options = _game.options().graphics;
    std::string fontResRef(options.width > 1279 ? "fnt_d16x16b" : "fnt_d16x16a");
    if (!_signFont) {
        _signFont = _services.resource.fonts.get(fontResRef);
    }
    if (!_signFont) {
        return;
    }
    auto &font = *_signFont;
    static const auto start = std::chrono::steady_clock::now();
    const float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
    const auto frame = stagePropSignFrame(seconds);
    const float layout = std::min(options.width / 800.0f, options.height / 600.0f) * options.guiScale * options.guiTextScale;
    const float bigScale = layout * 1.15f;
    const float smallScale = layout * 0.8f;

    _services.graphics.uniforms.setGlobals([&options](auto &globals) {
        globals.reset();
        globals.projection = glm::ortho(0.0f, static_cast<float>(options.width), static_cast<float>(options.height), 0.0f, 0.0f, 100.0f);
        globals.projectionInv = glm::inverse(globals.projection);
    });
    _services.graphics.context.withBlendMode(BlendMode::Normal, [&]() {
        const glm::vec4 viewport(0.0f, 0.0f, 1.0f, 1.0f);
        for (const auto &view : signs) {
            const auto &sign = *view.sign;
            if (glm::dot(graphicsCamera->forward(), view.anchor - graphicsCamera->position()) <= 0.0f ||
                glm::distance(graphicsCamera->position(), view.anchor) > kSignRange) {
                continue;
            }
            glm::vec3 p = glm::project(view.anchor, graphicsCamera->view(), graphicsCamera->projection(), viewport);
            glm::vec2 at(p.x * options.width, (1.0f - p.y) * options.height);
            const std::string big(sign.text);
            const std::string subtext(sign.subtext ? sign.subtext : "");
            const float bigHeight = font.height() * bigScale;
            const float smallHeight = subtext.empty() ? 0.0f : font.height() * smallScale;
            const float width = std::max(font.measure(big, bigScale), subtext.empty() ? 0.0f : font.measure(subtext, smallScale));
            const float pad = 8.0f * layout;
            const float frameWidth = 2.0f * layout;
            const glm::vec2 size(width + 2.0f * pad, bigHeight + smallHeight + 1.5f * pad);
            const glm::vec2 corner(at.x - size.x * 0.5f, at.y - size.y);
            // The frame is a tube of the big line's colour round a dark plate.
            const float frameGlow = frame.lit ? frame.glow : 0.25f;
            signRect(_services, corner - glm::vec2(frameWidth), size + glm::vec2(2.0f * frameWidth), glm::vec4(sign.colour * frameGlow, 0.9f));
            signRect(_services, corner, size, glm::vec4(0.03f, 0.0f, 0.05f, 0.8f));
            const float bigY = corner.y + pad * 0.75f + bigHeight * 0.5f;
            neonLine(font, big, {at.x, bigY}, sign.colour, frame.lit ? frame.glow : 0.0f, bigScale);
            if (!subtext.empty()) {
                neonLine(font, subtext, {at.x, bigY + bigHeight * 0.5f + smallHeight * 0.5f + pad * 0.25f}, sign.subtextColour, frame.smallLit ? 1.0f : 0.0f, smallScale);
            }
        }
    });
}

} // namespace game

} // namespace reone
