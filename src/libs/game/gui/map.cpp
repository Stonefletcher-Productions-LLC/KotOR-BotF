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

#include "reone/game/gui/map.h"

#include <algorithm>

#include "reone/game/areamapstate.h"
#include "reone/game/coopchat.h"
#include "reone/game/coopsession.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/module.h"
#include "reone/game/object/waypoint.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/imagequad.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/resource/provider/textures.h"

using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kArrowSize = 32;
static constexpr int kCompanionSize = 16;
static constexpr int kMapNoteSize = 14;
static constexpr int kSelectedMapNoteSize = 20;

/**
 * The height the minimap shows an area's map at, at the layout's scale. It is
 * the height map images are drawn at, whatever an image's own resolution.
 */
static constexpr float kMinimapMapHeight = 256.0f;

/**
 * The fog blot is drawn several cells wide so that neighbouring blots overlap
 * into continuous cover rather than a grid of dots.
 */
static constexpr float kFogBlotCells = 4.0f;

/** The orange the map marks a companion in. */
static const glm::vec3 kCompanionColor {1.0f, 0.5f, 0.0f};

Map::Map(Game &game, ServicesView &services) :
    _game(game),
    _services(services) {
    if (game.isTSL()) {
        _arrowResRef = "mm_barrow_p";
    } else {
        _arrowResRef = "mm_barrow";
    }
}

void Map::load(const std::string &area) {
    loadTextures(area);
}

void Map::retireRuntimeSession() {
    _areaTexture.reset();
    _selectedNote.reset();
}

void Map::loadTextures(const std::string &area) {
    _areaTexture = _services.resource.textures.get(AreaMapState::imageResRef(area), TextureUsage::AreaMap);

    if (!_arrowTexture) {
        _arrowTexture = _services.resource.textures.get(_arrowResRef, TextureUsage::GUI);
    }
    if (!_noteTexture) {
        _noteTexture = _services.resource.textures.get("whitetarget", TextureUsage::GUI);
    }
    if (!_companionTexture) {
        _companionTexture = _services.resource.textures.get("lbl_mapcircle", TextureUsage::GUI);
    }
    if (!_fogTexture) {
        _fogTexture = _services.resource.textures.get("blackdot", TextureUsage::GUI);
    }
}

const AreaMapState *Map::mapState() const {
    const AreaMapState &state = _game.module()->area()->mapState();
    return state.isLoaded() ? &state : nullptr;
}

void Map::render(Mode mode, const glm::vec4 &bounds, float scale, float pulsingAlpha) {
    // While the party's map is disabled (TSL), nothing is drawn; the map screen
    // shows static through its own control.
    if (isDisabled() || !isLoaded()) {
        return;
    }
    // The minimap follows the party leader, so without one it shows nothing.
    if (mode == Mode::Minimap && !_game.party().getLeader()) {
        return;
    }
    const glm::vec4 rect(mapRect(mode, bounds, scale));
    // The map screen shows the canvas alone: past its right edge KotOR's
    // image carries an empty strip, and a control wider than the canvas
    // leaves room for it.
    const glm::vec4 clip(mode == Mode::Default ? rect : bounds);
    _services.graphics.context.withBlendMode(BlendMode::Normal, [&]() {
        renderScissored(clip, [&]() {
            renderArea(rect);
            renderFog(clip, rect);
            renderNotes(mode, bounds, scale);
            renderParty(mode, rect, scale, pulsingAlpha);
        });
    });
}

void Map::renderScissored(const glm::vec4 &bounds, const std::function<void()> &block) {
    const glm::ivec4 clip(bounds[0], bounds[1], bounds[2], bounds[3]);
    const auto &options = _game.options().graphics;
    graphics::withScissorRect(_services.graphics.context, {options.width, options.height}, clip, block, true);
}

glm::vec4 Map::screenCanvasRect(const glm::vec4 &bounds, int canvasWidth, int canvasHeight) {
    const float fit = std::min(bounds[2] / canvasWidth, bounds[3] / canvasHeight);
    const float width = fit * canvasWidth;
    const float height = fit * canvasHeight;
    return glm::vec4(
        bounds[0] + 0.5f * (bounds[2] - width),
        bounds[1] + 0.5f * (bounds[3] - height),
        width,
        height);
}

glm::vec4 Map::mapRect(Mode mode, const glm::vec4 &bounds, float scale) const {
    auto state = mapState();
    if (mode == Mode::Default) {
        // The map screen lays the area's canvas over its map control, at the
        // canvas's own proportions. The image is drawn at its own proportions
        // from the canvas's height, so a canvas stretched to a wider control
        // put the markers and the fog a third wider than the picture under
        // them: the v0.2.17 playtest's Taris Upper City North map, through a
        // widescreen mod's map.gui (LBL_Map 1320 x 576 where KotOR's is
        // 440 x 256), showed the party's arrow over black and uncovered the
        // picture of corridors east of the ones walked. KotOR's own layout
        // is the canvas's shape and is unchanged.
        return screenCanvasRect(bounds, state->canvasWidth(), state->canvasHeight());
    }
    // The minimap shows the map at a fixed size, at the layout's scale, and
    // keeps the party leader under the centre of its frame, on the map or off
    // it.
    const float height = kMinimapMapHeight * scale;
    const float width = height * state->canvasWidth() / state->canvasHeight();

    const glm::vec2 mapPos(state->toCanvasPosition(glm::vec2(_game.party().getLeader()->position())));
    return glm::vec4(
        bounds[0] + 0.5f * bounds[2] - mapPos.x * width,
        bounds[1] + 0.5f * bounds[3] - mapPos.y * height,
        width,
        height);
}

bool Map::isDisabled() const {
    return _game.isTSL() && _game.party().isMapDisabled();
}

void Map::renderArea(const glm::vec4 &rect) {
    // The image keeps its own proportions, scaled so its height spans the
    // map. KotOR's images are wider than the map they carry, and the empty
    // strip past the map's right edge falls outside the frame.
    const float width = rect[3] * _areaTexture->width() / _areaTexture->height();

    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(rect[0], rect[1], 0.0f));
    transform = glm::scale(transform, glm::vec3(width, rect[3], 1.0f));

    // The map is drawn in the blending its texture's TXI asks for.
    drawImageQuad(_services.graphics, *_areaTexture, transform, glm::vec4(1.0f), ShaderProgramId::mvpTexture);
}

void Map::renderFog(const glm::vec4 &bounds, const glm::vec4 &rect) {
    auto state = mapState();
    const float cellWidth = rect[2] / state->gridWidth();
    const float cellHeight = rect[3] / state->gridHeight();
    const float blotWidth = cellWidth * kFogBlotCells;
    const float blotHeight = cellHeight * kFogBlotCells;

    for (int gridY = 0; gridY <= state->gridHeight(); ++gridY) {
        for (int gridX = 0; gridX <= state->gridWidth(); ++gridX) {
            if (state->isCellExplored(gridX, gridY)) {
                continue;
            }
            const float centerX = rect[0] + gridX * cellWidth;
            const float centerY = rect[1] + gridY * cellHeight;
            if (centerX + 0.5f * blotWidth < bounds[0] ||
                centerX - 0.5f * blotWidth > bounds[0] + bounds[2] ||
                centerY + 0.5f * blotHeight < bounds[1] ||
                centerY - 0.5f * blotHeight > bounds[1] + bounds[3]) {
                continue;
            }
            // The blot carries its own colour: a dark centre crossed by the
            // grid lines that neighbouring blots join up into a lattice. It
            // is drawn untinted, and through the plain textured program, so
            // that its soft edge survives being magnified to cell size.
            renderMarker(
                glm::vec4(
                    centerX - 0.5f * blotWidth,
                    centerY - 0.5f * blotHeight,
                    blotWidth,
                    blotHeight),
                *_fogTexture,
                glm::vec4(1.0f),
                ShaderProgramId::mvpTexture);
        }
    }
}

// A disabled map shows no notes.
bool Map::isNoteVisible(const Waypoint &waypoint) const {
    if (isDisabled() || !waypoint.hasMapNote() || !waypoint.isMapNoteEnabled()) {
        return false;
    }
    auto state = mapState();
    return state && state->isExplored(glm::vec2(waypoint.position()));
}

std::vector<Map::NoteMarker> Map::noteMarkers(const glm::vec4 &bounds, float scale) const {
    std::vector<NoteMarker> result;
    auto state = mapState();
    if (!state) {
        return result;
    }
    // The notes sit on the canvas, as drawn, and answer clicks there.
    const glm::vec4 rect(mapRect(Mode::Default, bounds, scale));
    for (auto &object : _game.module()->area()->getObjectsByType(ObjectType::Waypoint)) {
        auto waypoint = std::static_pointer_cast<Waypoint>(object);
        if (!isNoteVisible(*waypoint)) {
            continue;
        }
        auto mapPos = state->toMapPosition(glm::vec2(waypoint->position()));
        if (!mapPos) {
            continue;
        }
        const float size =
            (waypoint == _selectedNote ? kSelectedMapNoteSize : kMapNoteSize) * scale;
        const float centerX = rect[0] + mapPos->x * rect[2];
        const float centerY = rect[1] + mapPos->y * rect[3];
        result.push_back(
            NoteMarker {
                waypoint,
                glm::vec4(
                    centerX - 0.5f * size,
                    centerY - 0.5f * size,
                    size,
                    size)});
    }
    return result;
}

void Map::renderNotes(Mode mode, const glm::vec4 &bounds, float scale) {
    if (mode != Mode::Default) {
        return;
    }
    const glm::vec3 selectedColor(_game.isTSL() ? kTSLGUIColorHilight : kGUIColorHilight);
    const glm::vec3 color(_game.isTSL() ? kTSLGUIColorBase : kGUIColorBase);

    for (const auto &marker : noteMarkers(bounds, scale)) {
        const bool selected = marker.waypoint == _selectedNote;
        renderMarker(
            marker.bounds,
            *_noteTexture,
            glm::vec4(selected ? selectedColor : color, 1.0f),
            ShaderProgramId::mvpIcon);
    }
}

void Map::renderParty(Mode mode, const glm::vec4 &rect, float scale, float pulsingAlpha) {
    auto state = mapState();
    auto &party = _game.party();

    // The map screen marks where the companions stand; the minimap shows the
    // leader alone. Both carry the leader's arrow.
    for (int index = 1; mode == Mode::Default && index < party.getSize(); ++index) {
        // A place in the party can name no one for a while, and has no marker.
        auto member = party.getMember(index);
        if (!member) {
            continue;
        }
        auto mapPos = state->toMapPosition(glm::vec2(member->position()));
        if (!mapPos) {
            continue;
        }
        const float size = kCompanionSize * scale;
        renderMarker(
            glm::vec4(
                rect[0] + mapPos->x * rect[2] - 0.5f * size,
                rect[1] + mapPos->y * rect[3] - 0.5f * size,
                size,
                size),
            *_companionTexture,
            glm::vec4(kCompanionColor, 1.0f),
            ShaderProgramId::mvpIcon);
    }

    // co-op fork: the other players' characters, in their chat colour, on
    // both maps (p2_ui.md, "Party markers").
    if (auto *coop = _game.coop()) {
        for (const auto &marker : coop->mapMarkers()) {
            if (!marker.player || !marker.object || marker.object->isDead() || marker.object == party.getLeader()) {
                continue;
            }
            auto markerPos = state->toMapPosition(glm::vec2(marker.object->position()));
            if (!markerPos) {
                continue;
            }
            const auto colour = chatColour(marker.colour);
            const float size = kCompanionSize * scale;
            renderMarker(
                glm::vec4(
                    rect[0] + markerPos->x * rect[2] - 0.5f * size,
                    rect[1] + markerPos->y * rect[3] - 0.5f * size,
                    size,
                    size),
                *_companionTexture,
                glm::vec4(colour.r, colour.g, colour.b, 1.0f),
                ShaderProgramId::mvpIcon);
        }
    }

    // A party with no leader has no arrow.
    auto leader = party.getLeader();
    if (!leader) {
        return;
    }
    auto mapPos = state->toMapPosition(glm::vec2(leader->position()));
    if (!mapPos) {
        return;
    }
    const float size = kArrowSize * scale;
    const glm::vec3 arrowPos(
        rect[0] + mapPos->x * rect[2],
        rect[1] + mapPos->y * rect[3],
        0.0f);

    // The map's angles run counter-clockwise, the GUI's clockwise.
    const float facing = -state->toMapFacing(leader->getFacing());

    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, arrowPos);
    transform = glm::rotate(transform, facing, glm::vec3(0.0f, 0.0f, 1.0f));
    transform = glm::translate(transform, glm::vec3(-0.5f * size, -0.5f * size, 0.0f));
    transform = glm::scale(transform, glm::vec3(size, size, 1.0f));

    // On the map screen the arrow pulses; on the minimap it is steady.
    const float alpha = mode == Mode::Default ? pulsingAlpha : 1.0f;

    drawImageQuad(_services.graphics, *_arrowTexture, transform, glm::vec4(1.0f, 1.0f, 1.0f, alpha), ShaderProgramId::mvpIcon);
}

// A marker is drawn in the blending its texture's TXI asks for.
void Map::renderMarker(
    const glm::vec4 &rect,
    graphics::Texture &texture,
    const glm::vec4 &color,
    const char *program) {
    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(rect[0], rect[1], 0.0f));
    transform = glm::scale(transform, glm::vec3(rect[2], rect[3], 1.0f));

    drawImageQuad(_services.graphics, texture, transform, color, program);
}

} // namespace game

} // namespace reone
