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

#include <gtest/gtest.h>

#include "reone/graphics/format/txireader.h"
#include "reone/graphics/textureutil.h"
#include "reone/system/exception/validation.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stringbuilder.h"

using namespace reone;
using namespace reone::graphics;

TEST(TxiReader, should_load_txi) {
    // given
    auto txiBytes = StringBuilder()
                        .append("blending additive\n")
                        .append("spacingr 0.015625")
                        .string();
    auto txi = MemoryInputStream(txiBytes);
    auto reader = TxiReader();

    // when
    reader.load(txi);

    // then
    auto features = reader.features();
    EXPECT_EQ(static_cast<int>(Texture::Blending::Additive), static_cast<int>(features.blending));
    EXPECT_FLOAT_EQ(features.spacingR, 0.015625f);
}

// Found by fuzzing: a value that is not a number escaped as std::invalid_argument,
// a key with no value read past the token list, and a huge coordinate count was
// handed to vector::reserve. Since upstream's TXI reader (sync 1202) such a
// line is passed over, or its missing numbers read as 0, rather than the
// whole TXI refused; none of them escapes as an exception.
TEST(TxiReader, should_pass_over_a_value_that_is_not_a_number) {
    auto txiBytes = std::string("spacingr zzz\nspacingb 2.5\n");
    auto txi = MemoryInputStream(txiBytes);
    auto reader = TxiReader();

    EXPECT_NO_THROW(reader.load(txi));
    EXPECT_FLOAT_EQ(2.5f, reader.features().spacingB);
}

TEST(TxiReader, fractional_cycle_fps_preserves_subframe_rates) {
    for (const auto &entry : {std::pair<std::string, float> {".5", 0.5f}, {"0.5", 0.5f}, {"12.5", 12.5f}, {"16", 16.0f}, {"0", 0.0f}}) {
        auto bytes = std::string("proceduretype cycle\nnumx 4\nnumy 1\nfps ") + entry.first + "\n";
        auto txi = MemoryInputStream(bytes);
        TxiReader reader;
        ASSERT_NO_THROW(reader.load(txi));
        EXPECT_FLOAT_EQ(entry.second, reader.features().fps);
        EXPECT_EQ(4, reader.features().numX);
    }
}

TEST(TxiReader, malformed_fps_is_skipped_and_reading_continues) {
    // A bad frame rate passes over like any other unreadable line: an earlier
    // fps survives and the rest of the TXI still loads.
    for (const auto &value : {"garbage", "0.5junk", "nan", "inf", "-inf", "-0.5", "1e1000"}) {
        auto bytes = std::string("fps .5\nfps ") + value + "\nnumx 4\n";
        auto txi = MemoryInputStream(bytes);
        TxiReader reader;
        EXPECT_NO_THROW(reader.load(txi)) << value;
        EXPECT_FLOAT_EQ(0.5f, reader.features().fps) << value;
        EXPECT_EQ(4, reader.features().numX) << value;
    }
    // Counts are not frame rates; no global parseInt relaxation accompanies this fix.
    for (const auto &key : {"numx", "numy", "numchars", "upperleftcoords", "lowerrightcoords"}) {
        auto bytes = std::string(key) + " .5\n";
        auto txi = MemoryInputStream(bytes);
        EXPECT_THROW(TxiReader().load(txi), ValidationException) << key;
    }
}

TEST(TxiReader, should_pass_over_a_key_without_a_value) {
    auto txiBytes = std::string("fps\ndecal 1\n");
    auto txi = MemoryInputStream(txiBytes);
    auto reader = TxiReader();

    EXPECT_NO_THROW(reader.load(txi));
    EXPECT_TRUE(reader.features().decal);
}

TEST(TxiReader, should_read_missing_coordinate_components_as_zero) {
    auto txiBytes = std::string("upperleftcoords 1\n0.5 1.0\n");
    auto txi = MemoryInputStream(txiBytes);
    auto reader = TxiReader();

    EXPECT_NO_THROW(reader.load(txi));
    ASSERT_EQ(1u, reader.features().upperLeftCoords.size());
    EXPECT_FLOAT_EQ(0.5f, reader.features().upperLeftCoords[0].x);
    EXPECT_FLOAT_EQ(0.0f, reader.features().upperLeftCoords[0].z);
}

TEST(TxiReader, should_not_size_an_allocation_from_a_coordinate_count) {
    auto upperBytes = std::string("upperleftcoords 2147483647\n");
    auto upper = MemoryInputStream(upperBytes);
    auto lowerBytes = std::string("lowerrightcoords -5\n");
    auto lower = MemoryInputStream(lowerBytes);

    EXPECT_NO_THROW(TxiReader().load(upper));
    EXPECT_NO_THROW(TxiReader().load(lower));
}

TEST(TxiReader, fractional_cycle_fps_advances_the_current_renderer_frame) {
    auto bytes = std::string("proceduretype cycle\nnumx 4\nnumy 1\nfps .5\n");
    MemoryInputStream stream(bytes);
    TxiReader reader;
    reader.load(stream);
    Texture texture("fractional-cycle", TextureType::TwoDimArray, {});
    std::vector<Texture::Layer> frames(4);
    for (auto &frame : frames) frame.pixels = std::make_shared<ByteBuffer>(4, 255);
    texture.setPixels(1, 1, PixelFormat::RGBA8, std::move(frames));
    texture.setFeatures(reader.features());
    EXPECT_EQ(0, getCycleFrame(texture, 1.99));
    EXPECT_EQ(1, getCycleFrame(texture, 2.01));
    EXPECT_EQ(3, getCycleFrame(texture, 6.01));
    EXPECT_EQ(0, getCycleFrame(texture, 8.01));
}
