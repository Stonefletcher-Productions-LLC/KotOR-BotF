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

// The map screen's layout: where the area's canvas, and so its image, fog and
// markers, lies in the map control (v0.2.17 playtest, Taris Upper City North
// through a widescreen mod's map.gui).

#include <gtest/gtest.h>

#include "reone/game/areamapstate.h"
#include "reone/game/gui/map.h"
#include "reone/resource/gff.h"

using namespace reone;
using namespace reone::game;

namespace {

// KotOR's map canvas and its map images.
constexpr int kCanvasWidth = 440;
constexpr int kCanvasHeight = 256;
constexpr int kImageWidth = 512;
constexpr int kImageHeight = 256;

// The playtest's map control: the mod's LBL_Map, 1320 x 576 at (285, 266) in
// a 1920 x 1080 layout, drawn at 2560 x 1440.
const glm::vec4 kWidescreenBounds {380.0f, 354.6667f, 1760.0f, 768.0f};

// The map settings of tar_m02ab's ARE (Taris - Upper City North).
std::shared_ptr<resource::Gff> upperCityNorthAre() {
    using resource::Gff;
    auto map = Gff::Builder()
                   .field(Gff::Field::newInt("MapResX", 32))
                   .field(Gff::Field::newInt("NorthAxis", 0))
                   .field(Gff::Field::newFloat("MapPt1X", 0.1841f))
                   .field(Gff::Field::newFloat("MapPt1Y", 0.2222f))
                   .field(Gff::Field::newFloat("MapPt2X", 0.7159f))
                   .field(Gff::Field::newFloat("MapPt2Y", 0.6519f))
                   .field(Gff::Field::newFloat("WorldPt1X", 51.0f))
                   .field(Gff::Field::newFloat("WorldPt1Y", 187.4f))
                   .field(Gff::Field::newFloat("WorldPt2X", 225.0f))
                   .field(Gff::Field::newFloat("WorldPt2Y", 97.5f))
                   .build();
    return Gff::Builder().field(Gff::Field::newStruct("Map", map)).build();
}

} // namespace

TEST(MapScreen, KotorsOwnLayoutLaysTheCanvasOverTheWholeControl) {
    for (float scale : {1.0f, 2.25f}) {
        const glm::vec4 bounds {95.0f * scale, 118.0f * scale, 440.0f * scale, 256.0f * scale};
        const glm::vec4 rect = Map::screenCanvasRect(bounds, kCanvasWidth, kCanvasHeight);
        for (int i = 0; i < 4; ++i) {
            EXPECT_NEAR(bounds[i], rect[i], 0.01f) << "scale " << scale << ", component " << i;
        }
    }
}

TEST(MapScreen, AWiderControlKeepsTheCanvasShapeCentredInIt) {
    const glm::vec4 rect = Map::screenCanvasRect(kWidescreenBounds, kCanvasWidth, kCanvasHeight);
    EXPECT_NEAR(768.0f, rect[3], 0.01f);
    EXPECT_NEAR(768.0f * kCanvasWidth / kCanvasHeight, rect[2], 0.01f);
    EXPECT_NEAR(380.0f + 0.5f * (1760.0f - 1320.0f), rect[0], 0.01f);
    EXPECT_NEAR(kWidescreenBounds[1], rect[1], 0.01f);

    // A taller control than the canvas centres it the other way.
    const glm::vec4 tall = Map::screenCanvasRect({0.0f, 0.0f, 440.0f, 400.0f}, kCanvasWidth, kCanvasHeight);
    EXPECT_NEAR(0.0f, tall[0], 0.01f);
    EXPECT_NEAR(72.0f, tall[1], 0.01f);
    EXPECT_NEAR(440.0f, tall[2], 0.01f);
    EXPECT_NEAR(256.0f, tall[3], 0.01f);
}

// The guest stood at (227.4, 92.9) in the east corridor of Upper City North
// with the map open. Its arrow must land on that corridor's pixels in the
// image: the image is drawn at its own proportions from the canvas's height,
// as Map::renderArea draws it. Laid over the whole 1760-wide control instead,
// the arrow fell on image column 424, past the map's edge, over black.
TEST(MapScreen, TheArrowLandsOnTheImagePixelsOfWhereThePartyStands) {
    AreaMapState state;
    state.load(resource::GameID::KotOR, "m02ab", *upperCityNorthAre());
    ASSERT_TRUE(state.isLoaded());

    const glm::vec2 guest {227.4f, 92.9f};
    auto canvasPixel = state.toMapPoint(guest);
    auto fraction = state.toMapPosition(guest);
    ASSERT_TRUE(canvasPixel && fraction);
    EXPECT_EQ(318, canvasPixel->x);
    EXPECT_EQ(173, canvasPixel->y);

    const glm::vec4 rect = Map::screenCanvasRect(kWidescreenBounds, state.canvasWidth(), state.canvasHeight());
    const float arrowX = rect[0] + fraction->x * rect[2];
    const float arrowY = rect[1] + fraction->y * rect[3];

    const float imageWidth = rect[3] * kImageWidth / kImageHeight;
    const float imageColumn = (arrowX - rect[0]) / imageWidth * kImageWidth;
    const float imageRow = (arrowY - rect[1]) / rect[3] * kImageHeight;
    EXPECT_NEAR(318.0f, imageColumn, 0.5f);
    EXPECT_NEAR(173.0f, imageRow, 0.5f);

    // The fog's cells share the canvas with the arrow: the cell the guest
    // revealed is drawn under it.
    auto cell = state.cellOf(guest);
    ASSERT_TRUE(cell);
    const float cellX = rect[0] + cell->x * rect[2] / state.gridWidth();
    EXPECT_NEAR(arrowX, cellX, 0.5f * rect[2] / state.gridWidth());
}
