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

#include <cstring>

#include "reone/graphics/animation.h"
#include "reone/graphics/format/mdlmdxreader.h"
#include "reone/graphics/model.h"
#include "reone/system/exception/validation.h"
#include "reone/system/binarywriter.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stream/memoryoutput.h"
#include "reone/system/stringbuilder.h"

#include "../../fixtures/graphics.h"

using namespace reone;
using namespace reone::graphics;

// A one-node model; nameIndex is the root node's index into the name table.
static std::string minimalMdl(const char *nameIndex, const char *childOffset = "\x00\x00\x00\x00", const char *childCount = "\x00\x00\x00\x00") {

    return StringBuilder()
                        // File Header (0)
                        .append("\x00\x00\x00\x00", 4) // unknown
                        .append("\x2e\x01\x00\x00", 4) // MDL size
                        .append("\x00\x00\x00\x00", 4) // MDX size
                        // Geometry Header (12)
                        .append("\x00\x00\x00\x00", 4)                                                                                    // model function pointer 1
                        .append("\x00\x00\x00\x00", 4)                                                                                    // model function pointer 2
                        .append("some_model\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 32) // model name
                        .append("\xd2\x00\x00\x00", 4)                                                                                    // offset to root node
                        .append("\x01\x00\x00\x00", 4)                                                                                    // number of nodes
                        .append('\x00', 6 * 4)                                                                                            // unknown
                        .append("\x00\x00\x00\x00", 4)                                                                                    // reference counter
                        .append("\x00\x00\x00\x00", 4)                                                                                    // model type
                        // Model Header (92)
                        .append("\x00", 1)                                                                                                                  // classification
                        .append("\x00", 1)                                                                                                                  // subclassification
                        .append("\x00", 1)                                                                                                                  // unknown
                        .append("\x00", 1)                                                                                                                  // affected by fog
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // number of child models
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // offset to animations
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // number of animations
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // number of animations
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // supermodel reference
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (X min)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (Y min)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (Z min)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (X max)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (Y max)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // bounding box (Z max)
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // radius
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // animation scale
                        .append("NULL\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 32) // supermodel name
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // offset to animation root node
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // unknown
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // MDX size
                        .append("\x00\x00\x00\x00", 4)                                                                                                      // offset to MDX
                        .append("\xc4\x00\x00\x00", 4)                                                                                                      // offset to names
                        .append("\x01\x00\x00\x00", 4)                                                                                                      // number of names
                        .append("\x01\x00\x00\x00", 4)                                                                                                      // number of names
                        // Name Offsets (208)
                        .append("\xc8\x00\x00\x00", 4)
                        // Names (212)
                        .append("root_node\x00", 10)
                        // Root Node (222)
                        .append("\x00\x00", 2)         // flags
                        .append("\x00\x00", 2)         // node number
                        .append(nameIndex, 2)          // name index
                        .append("\x00\x00", 2)         // padding
                        .append("\x00\x00\x00\x00", 4) // offset to root node
                        .append("\x00\x00\x00\x00", 4) // offset to parent node
                        .append("\x00\x00\x00\x00", 4) // position (X)
                        .append("\x00\x00\x00\x00", 4) // position (Y)
                        .append("\x00\x00\x00\x00", 4) // position (Z)
                        .append("\x00\x00\x00\x00", 4) // orientation (W)
                        .append("\x00\x00\x00\x00", 4) // orientation (X)
                        .append("\x00\x00\x00\x00", 4) // orientation (Y)
                        .append("\x00\x00\x00\x00", 4) // orientation (Z)
                        .append(childOffset, 4)        // offset to children
                        .append(childCount, 4)         // number of children
                        .append(childCount, 4)         // number of children
                        .append("\x00\x00\x00\x00", 4) // offset to controller keys
                        .append("\x00\x00\x00\x00", 4) // number of controller keys
                        .append("\x00\x00\x00\x00", 4) // number of controller keys
                        .append("\x00\x00\x00\x00", 4) // offset to controller values
                        .append("\x00\x00\x00\x00", 4) // number of controller values
                        .append("\x00\x00\x00\x00", 4) // number of controller values
                        .string();
}

TEST(MdlReader, should_load_mdl) {
    // given
    auto mdlBytes = minimalMdl("\x00\x00");
    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = StringBuilder().string();
    auto mdx = MemoryInputStream(mdxBytes);
    Statistic statistic;
    auto reader = MdlMdxReader(mdl, mdx, statistic);

    // when
    reader.load();

    // then
    auto model = reader.model();
    EXPECT_TRUE(static_cast<bool>(model));
    EXPECT_EQ(std::string("some_model"), model->name());
    auto rootNode = model->rootNode();
    EXPECT_EQ(std::string("root_node"), rootNode->name());
}

TEST(MdlReader, preserves_bezier_vector_and_float_rows) {
    // Synthetic one-node MDL. All offsets below are file offsets; stored MDL
    // offsets exclude its 12-byte file header. No shipped asset bytes.
    std::string bytes(306 + 32 + 28 * 4, '\0');
    auto word = [&](size_t offset, uint32_t value, int width = 4) {
        for (int i = 0; i < width; ++i) bytes[offset + i] = (value >> (8 * i)) & 0xff;
    };
    auto number = [&](size_t offset, float value) {
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        word(offset, bits);
    };
    word(4, bytes.size() - 12);
    bytes.replace(20, 10, "bezier_cam");
    word(52, 210); // root
    word(56, 1);
    number(144, 1); // animation scale
    word(196, 196); // name array
    word(200, 1);
    word(204, 1);
    word(208, 200);
    bytes.replace(212, 9, "root_node");
    number(250, 1); // root quaternion W
    word(278, 294); // keys
    word(282, 2);
    word(286, 2);
    word(290, 326); // data
    word(294, 28);
    word(298, 28);
    // Root node ends at 302 (four bytes of unused padding before keys).
    word(306, ControllerTypes::position);
    word(312, 2, 2); // two rows
    word(314, 0, 2); // time index
    word(316, 2, 2); // data index
    word(318, 19, 1); // vec3 + Bezier flag
    word(322, ControllerTypes::scale);
    word(328, 2, 2);
    word(330, 20, 2);
    word(332, 22, 2);
    word(334, 17, 1); // float + Bezier flag
    const float data[] {3, 7, 2, 0, 1, 100, 100, 100, 4, 0, 0,
                             4, 8, 1, 4, 0, 0, -100, -100, -100,
                           3, 7, 2, 100, 4, 4, 4, -100};
    for (size_t i = 0; i < std::size(data); ++i) number(338 + 4 * i, data[i]);
    MemoryInputStream mdl(bytes);
    std::string empty;
    MemoryInputStream mdx(empty);
    Statistic statistic;
    MdlMdxReader reader(mdl, mdx, statistic);
    reader.load();
    const auto root = reader.model()->rootNode();
    glm::vec3 position;
    ASSERT_TRUE(root->vectorTracks().at(ControllerTypes::position).valueAtTime(5, position));
    EXPECT_EQ(glm::vec3(6, 4, 1), position);
    float scale;
    ASSERT_TRUE(root->floatTracks().at(ControllerTypes::scale).valueAtTime(5, scale));
    EXPECT_FLOAT_EQ(6, scale);
}

// Found by fuzzing: a node whose name index is outside the name table indexed
// the table out of range (UBSan reference binding to null in readNodes).
TEST(MdlReader, should_reject_a_node_name_index_outside_the_name_table) {
    // given
    auto mdlBytes = minimalMdl("\x05\x00");
    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = StringBuilder().string();
    auto mdx = MemoryInputStream(mdxBytes);
    Statistic statistic;
    auto reader = MdlMdxReader(mdl, mdx, statistic);

    // then
    EXPECT_THROW(reader.load(), ValidationException);
}

// Found by fuzzing: child offsets that loop back recursed until the stack was
// exhausted (AddressSanitizer stack-overflow in readNodes).
TEST(MdlReader, should_reject_a_node_that_lists_itself_as_a_child) {
    // given
    auto base = minimalMdl("\x00\x00");
    uint32_t arrayOffset = static_cast<uint32_t>(base.size() - 12); // the child array follows the model
    char offset[4];
    std::memcpy(offset, &arrayOffset, 4);
    auto mdlBytes = minimalMdl("\x00\x00", offset, "\x01\x00\x00\x00") + std::string("\xd2\x00\x00\x00", 4);
    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = StringBuilder().string();
    auto mdx = MemoryInputStream(mdxBytes);
    Statistic statistic;
    auto reader = MdlMdxReader(mdl, mdx, statistic);

    // then
    EXPECT_THROW(reader.load(), ValidationException);
}

static void writeArrayDefinition(BinaryWriter &writer, uint32_t offset, uint32_t count) {
    writer.writeUint32(offset);
    writer.writeUint32(count);
    writer.writeUint32(count);
}

static void writeNodeHeader(BinaryWriter &writer, uint16_t flags, uint16_t number, uint32_t offChildren, uint32_t numChildren) {
    writer.writeUint16(flags);
    writer.writeUint16(number);
    writer.writeUint16(number);         // name index
    writer.write(2 + 4 + 4 + 3 * 4, 0); // padding, root and parent offsets, position
    writer.writeFloat(1.0f);            // orientation (W)
    writer.write(3 * 4, 0);             // orientation (X, Y, Z)
    writeArrayDefinition(writer, offChildren, numChildren);
    writeArrayDefinition(writer, 0, 0); // controller keys
    writeArrayDefinition(writer, 0, 0); // controller values
}

TEST(MdlReader, should_map_only_skin_bone_map_entries_that_are_bones) {
    // given
    // Offsets in the MDL are relative to the end of the 12-byte file header.
    ByteBuffer mdlBytes;
    MemoryOutputStream mdlStream(mdlBytes);
    BinaryWriter writer(mdlStream);
    // File Header
    writer.write(12, 0);
    // Geometry Header (0)
    writer.write(2 * 4, 0); // model function pointers
    writer.writeString(std::string("skinned_model").append(32 - 13, '\0'));
    writer.writeUint32(214);        // offset to root node
    writer.writeUint32(2);          // number of nodes
    writer.write(6 * 4 + 4 + 4, 0); // unknown, reference counter, model type
    // Model Header (80)
    writer.write(4 + 4, 0);             // classification, fog, number of child models
    writeArrayDefinition(writer, 0, 0); // animations
    writer.write(4 + 6 * 4 + 4 + 4, 0); // supermodel reference, bounding box, radius, animation scale
    writer.writeString(std::string("NULL").append(32 - 4, '\0'));
    writer.write(4 * 4, 0);               // animation root, unknown, MDX size, MDX offset
    writeArrayDefinition(writer, 196, 2); // names
    // Name Offsets (196)
    writer.writeUint32(204);
    writer.writeUint32(209);
    // Names (204)
    writer.writeCString("root");
    writer.writeCString("skin");
    // Root Node (214)
    writeNodeHeader(writer, 0x1, 0, 294, 1);
    // Root Node Children (294)
    writer.writeUint32(298);
    // Skin Node (298)
    writeNodeHeader(writer, 0x61, 1, 0, 0);
    // Mesh Header (378)
    writer.write(2 * 4, 0);                     // mesh function pointers
    writeArrayDefinition(writer, 0, 0);         // faces
    writer.write(6 * 4 + 4 + 3 * 3 * 4 + 4, 0); // bounding box, radius, average, diffuse, ambient, transparency
    writer.write(32 + 32 + 12 + 12, 0);         // textures
    writeArrayDefinition(writer, 0, 0);         // indices count
    writeArrayDefinition(writer, 0, 0);         // indices offset
    writeArrayDefinition(writer, 0, 0);         // inverted counter
    writer.write(3 * 4 + 8 + 5 * 4, 0);         // unknown, UV animation
    writer.writeUint32(12);                     // MDX vertex size
    writer.writeUint32(0);                      // MDX data flags
    writer.writeInt32(0);                       // MDX offset to vertices
    for (int i = 0; i < 7; ++i) {
        writer.writeInt32(-1); // MDX offsets to normals, colors, texture coordinates and tangent space
    }
    writer.write(3 * 4 + 2 + 2 + 6 + 2 + 4 + 4 + 4 + 4, 0); // unknown, vertex and texture counts, flags, area, MDX and vertex offsets
    // Skin Header (710)
    writer.write(3 * 4 + 4 + 4, 0);       // unknown, MDX offsets to bone weights and indices
    writer.writeUint32(810);              // offset to bone map
    writer.writeUint32(2);                // number of bones
    writeArrayDefinition(writer, 818, 2); // bone orientations
    writeArrayDefinition(writer, 850, 2); // bone positions
    writer.write(3 * 4 + 16 * 2 + 4, 0);  // unknown, bone node serials, padding
    // Bone Map (810): the root is not a bone, the skin node is bone 0.
    writer.writeFloat(-1.0f);
    writer.writeFloat(0.0f);
    // Bone Orientations (818)
    for (int i = 0; i < 2; ++i) {
        writer.writeFloat(1.0f);
        writer.write(3 * 4, 0);
    }
    // Bone Positions (850)
    writer.write(2 * 3 * 4, 0);

    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = ByteBuffer();
    auto mdx = MemoryInputStream(mdxBytes);
    Statistic statistic;
    auto reader = MdlMdxReader(mdl, mdx, statistic);

    // when
    reader.load();

    // then
    auto model = reader.model();
    auto skinNode = model->getNodeByName("skin");
    ASSERT_TRUE(static_cast<bool>(skinNode));
    const auto &skin = *skinNode->mesh()->skin;
    EXPECT_EQ((std::vector<uint32_t> {1}), skin.boneSerial);
    EXPECT_EQ((std::vector<uint16_t> {1}), skin.boneNodeNumber);
}

static void writeNamedNodeHeader(BinaryWriter &writer, uint16_t number, uint16_t nameIndex, uint32_t offChildren, uint32_t numChildren) {
    writer.writeUint16(0x1); // flags: header only
    writer.writeUint16(number);
    writer.writeUint16(nameIndex);
    writer.write(2 + 4 + 4 + 3 * 4, 0); // padding, root and parent offsets, position
    writer.writeFloat(1.0f);            // orientation (W)
    writer.write(3 * 4, 0);             // orientation (X, Y, Z)
    writeArrayDefinition(writer, offChildren, numChildren);
    writeArrayDefinition(writer, 0, 0); // controller keys
    writeArrayDefinition(writer, 0, 0); // controller values
}

// A root with two children of the same number, as N_TwilekF of the KOTOR
// Community Portal build gives its FM_Boots skin the number of breastbone
// (86), and one clip of the model's own that names both. The second child is
// named by secondNameIndex: 2 for "boots", 1 for a copy of "breastbone".
static ByteBuffer modelWithDuplicateNodeNumbers(uint16_t secondNameIndex) {
    // Offsets in the MDL are relative to the end of the 12-byte file header.
    ByteBuffer mdlBytes;
    MemoryOutputStream mdlStream(mdlBytes);
    BinaryWriter writer(mdlStream);
    // File Header
    writer.write(12, 0);
    // Geometry Header (0)
    writer.write(2 * 4, 0); // model function pointers
    writer.writeString(std::string("dup_model").append(32 - 9, '\0'));
    writer.writeUint32(234);        // offset to root node
    writer.writeUint32(3);          // number of nodes
    writer.write(6 * 4 + 4 + 4, 0); // unknown, reference counter, model type
    // Model Header (80)
    writer.write(4 + 4, 0);               // classification, fog, number of child models
    writeArrayDefinition(writer, 230, 1); // animations
    writer.write(4 + 6 * 4 + 4 + 4, 0);   // supermodel reference, bounding box, radius, animation scale
    writer.writeString(std::string("NULL").append(32 - 4, '\0'));
    writer.write(4 * 4, 0);               // animation root, unknown, MDX size, MDX offset
    writeArrayDefinition(writer, 196, 3); // names
    // Name Offsets (196)
    writer.writeUint32(208);
    writer.writeUint32(213);
    writer.writeUint32(224);
    // Names (208)
    writer.writeCString("root");
    writer.writeCString("breastbone");
    writer.writeCString("boots");
    // Animation Offsets (230)
    writer.writeUint32(482);
    // Root Node (234)
    writeNamedNodeHeader(writer, 0, 0, 314, 2);
    // Root Node Children (314)
    writer.writeUint32(322);
    writer.writeUint32(402);
    // Breastbone (322) and boots (402), both number 1
    writeNamedNodeHeader(writer, 1, 1, 0, 0);
    writeNamedNodeHeader(writer, 1, secondNameIndex, 0, 0);
    // Animation (482)
    writer.write(2 * 4, 0); // function pointers
    writer.writeString(std::string("dance").append(32 - 5, '\0'));
    writer.writeUint32(618);        // offset to root node
    writer.writeUint32(3);          // number of nodes
    writer.write(6 * 4 + 4 + 4, 0); // unknown, reference counter, model type
    writer.writeFloat(1.0f);        // length
    writer.writeFloat(0.25f);       // transition time
    writer.writeString(std::string("dup_model").append(32 - 9, '\0'));
    writeArrayDefinition(writer, 0, 0); // events
    writer.write(4, 0);                 // unknown
    // Animation Root Node (618)
    writeNamedNodeHeader(writer, 0, 0, 698, 2);
    // Animation Root Node Children (698)
    writer.writeUint32(706);
    writer.writeUint32(786);
    // Animation breastbone (706) and boots (786)
    writeNamedNodeHeader(writer, 1, 1, 0, 0);
    writeNamedNodeHeader(writer, 1, secondNameIndex, 0, 0);
    return mdlBytes;
}

TEST(MdlReader, should_renumber_a_node_that_repeats_an_earlier_node_number) {
    // given
    auto mdlBytes = modelWithDuplicateNodeNumbers(2);
    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = ByteBuffer();
    auto mdx = MemoryInputStream(mdxBytes);
    Statistic statistic;
    auto reader = MdlMdxReader(mdl, mdx, statistic);

    // when
    reader.load();

    // then
    // The first node keeps the number, so the supermodel's clips still move
    // breastbone; the later one gets a number no node has.
    auto model = reader.model();
    auto breastbone = model->getNodeByName("breastbone");
    auto boots = model->getNodeByName("boots");
    ASSERT_TRUE(breastbone && boots);
    EXPECT_EQ(1, breastbone->number());
    EXPECT_EQ(2, boots->number());
    EXPECT_EQ(breastbone, model->getNodeByNumber(1));
    EXPECT_EQ(boots, model->getNodeByNumber(2));

    // The model's own clip pairs with each node as before.
    auto anim = model->getAnimation("dance");
    ASSERT_TRUE(anim);
    auto animBreastbone = anim->getNodeByName("breastbone");
    auto animBoots = anim->getNodeByName("boots");
    ASSERT_TRUE(animBreastbone && animBoots);
    EXPECT_EQ(1, animBreastbone->number());
    EXPECT_EQ(2, animBoots->number());
}

TEST(MdlReader, should_keep_the_number_of_a_node_that_copies_an_earlier_node) {
    // given
    // Some bodies repeat finger bones under the same name and number.
    auto mdlBytes = modelWithDuplicateNodeNumbers(1);
    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = ByteBuffer();
    auto mdx = MemoryInputStream(mdxBytes);
    Statistic statistic;
    auto reader = MdlMdxReader(mdl, mdx, statistic);

    // when
    reader.load();

    // then
    const auto &children = reader.model()->rootNode()->children();
    ASSERT_EQ(2u, children.size());
    EXPECT_EQ("breastbone", children[0]->name());
    EXPECT_EQ("breastbone", children[1]->name());
    EXPECT_EQ(1, children[0]->number());
    EXPECT_EQ(1, children[1]->number());
    const auto &animChildren = reader.model()->getAnimation("dance")->rootNode()->children();
    ASSERT_EQ(2u, animChildren.size());
    EXPECT_EQ(1, animChildren[0]->number());
    EXPECT_EQ(1, animChildren[1]->number());
}

TEST(MdlReader, should_read_emitter_header_at_its_field_widths) {
    // given
    // Offsets in the MDL are relative to the end of the 12-byte file header.
    ByteBuffer mdlBytes;
    MemoryOutputStream mdlStream(mdlBytes);
    BinaryWriter writer(mdlStream);
    // File Header
    writer.write(12, 0);
    // Geometry Header (0)
    writer.write(2 * 4, 0); // model function pointers
    writer.writeString(std::string("emitter_model").append(32 - 13, '\0'));
    writer.writeUint32(217);        // offset to root node
    writer.writeUint32(2);          // number of nodes
    writer.write(6 * 4 + 4 + 4, 0); // unknown, reference counter, model type
    // Model Header (80)
    writer.write(4 + 4, 0);             // classification, fog, number of child models
    writeArrayDefinition(writer, 0, 0); // animations
    writer.write(4 + 6 * 4 + 4 + 4, 0); // supermodel reference, bounding box, radius, animation scale
    writer.writeString(std::string("NULL").append(32 - 4, '\0'));
    writer.write(4 * 4, 0);               // animation root, unknown, MDX size, MDX offset
    writeArrayDefinition(writer, 196, 2); // names
    // Name Offsets (196)
    writer.writeUint32(204);
    writer.writeUint32(209);
    // Names (204)
    writer.writeCString("root");
    writer.writeCString("emitter");
    // Root Node (217)
    writeNodeHeader(writer, 0x1, 0, 297, 1);
    // Root Node Children (297)
    writer.writeUint32(301);
    // Emitter Node (301)
    writeNodeHeader(writer, 0x5, 1, 0, 0);
    // Emitter Header (381)
    writer.write(3 * 4 + 4 + 4, 0); // dead space, blast radius and length, branch count, control point smoothing
    writer.writeUint32(1);          // grid X
    writer.writeUint32(1);          // grid Y
    writer.write(4, 0);             // unknown
    writer.writeString(std::string("Fountain").append(32 - 8, '\0'));
    writer.writeString(std::string("Normal").append(32 - 6, '\0'));
    writer.writeString(std::string("Normal").append(32 - 6, '\0'));
    writer.writeString(std::string("fx_smoke").append(32 - 8, '\0'));
    writer.write(16, 0);                                          // chunk name
    writer.writeUint32(0);                                        // two-sided
    writer.writeUint32(1);                                        // loop
    writer.writeUint16(3);                                        // render order
    writer.writeByte(1);                                          // frame blending
    writer.writeString(std::string("NULL").append(32 - 4, '\0')); // depth texture
    writer.write(1, 0);                                           // unknown
    writer.writeUint32(1);                                        // flags: point to point, along a straight line

    auto mdl = MemoryInputStream(mdlBytes);
    auto mdxBytes = ByteBuffer();
    auto mdx = MemoryInputStream(mdxBytes);
    Statistic statistic;
    auto reader = MdlMdxReader(mdl, mdx, statistic);

    // when
    reader.load();

    // then
    auto emitterNode = reader.model()->getNodeByName("emitter");
    ASSERT_TRUE(static_cast<bool>(emitterNode));
    const auto &emitter = *emitterNode->emitter();
    EXPECT_EQ(3, emitter.renderOrder);
    EXPECT_TRUE(emitter.loop);
    EXPECT_TRUE(emitter.p2p);
    EXPECT_FALSE(emitter.p2pSel);
}
