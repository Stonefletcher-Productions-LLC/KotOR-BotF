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

#include "reone/graphics/context.h"
#include "reone/graphics/font.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/options.h"
#include "reone/graphics/shaderprogram.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/statistic.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/gui.h"
#include "reone/gui/tooltip.h"
#include "reone/resource/parser/gff/gui.h"
#include "reone/scene/render/pass.h"

#include "../../fixtures/engine.h"

using namespace reone;
using namespace reone::gui;
using namespace testing;

namespace {

// An extent of \p width by \p height at the origin. Its fields are named,
// as GUI_EXTENT holds them in the order HEIGHT, LEFT, TOP, WIDTH.
resource::generated::GUI_EXTENT extent(int width, int height) {
    resource::generated::GUI_EXTENT result;
    result.WIDTH = width;
    result.HEIGHT = height;
    return result;
}

// Graphics mocks of a test's own, so that what it expects of them ends with it.
struct LocalGraphics {
    graphics::TestGraphicsModule module;

    LocalGraphics() { module.init(); }
};

// A list box whose prototype item has no text font, as when the GUI names a
// font that does not load.
struct FontlessListBox {
    TestEngine &engine = testEngine();
    LocalGraphics localGraphics;
    graphics::GraphicsOptions options;
    GUIClock clock;
    Tooltip tooltip {options};
    GUI gui {options, engine.services().scene.graphs, localGraphics.module.services(), engine.services().resource, clock, tooltip};
    ListBox listBox {gui, engine.services().scene.graphs, localGraphics.module.services(), engine.services().resource};

    FontlessListBox() {
        resource::generated::GUI_CONTROLS definition;
        definition.CONTROLTYPE = static_cast<int>(ControlType::ListBox);
        definition.EXTENT = extent(100, 100);
        resource::generated::GUI_CONTROLS_PROTOITEM proto;
        proto.CONTROLTYPE = static_cast<int>(ControlType::Button);
        proto.EXTENT = extent(100, 20);
        definition.PROTOITEM = std::move(proto);
        listBox.load(definition, false);
    }
};

// A list 100 wide and 30 high, inside a border that leaves it all as room,
// whose label rows are as high as their text, in a font of 12-pixel lines and
// 6-pixel glyphs: a 100-wide row holds sixteen glyphs, and the room two lines.
// The terminal's message and reply lists are such lists.
struct ContentRowsListBox {
    TestEngine &engine = testEngine();
    LocalGraphics localGraphics;
    graphics::GraphicsOptions options;
    graphics::Context fontContext {options};
    graphics::Statistic statistic;
    graphics::MeshRegistry meshes {statistic};
    graphics::ShaderRegistry shaders;
    graphics::Uniforms uniforms {fontContext};
    std::shared_ptr<graphics::Font> font;
    GUIClock clock;
    Tooltip tooltip {options};
    GUI gui {options, engine.services().scene.graphs, localGraphics.module.services(), engine.services().resource, clock, tooltip};
    ListBox listBox {gui, engine.services().scene.graphs, localGraphics.module.services(), engine.services().resource};

    ContentRowsListBox() {
        auto texture = std::make_shared<graphics::Texture>("font", graphics::TextureType::TwoDim, graphics::Texture::Properties {});
        texture->setPixels(1, 1, graphics::PixelFormat::RGBA8, graphics::Texture::Layer {std::make_shared<ByteBuffer>(4, 0)});
        graphics::Texture::Features features;
        features.fontHeight = 0.12f;
        features.numChars = 256;
        features.upperLeftCoords.assign(256, glm::vec3(0, 1, 0));
        features.lowerRightCoords.assign(256, glm::vec3(0.5f, 0, 0));
        texture->setFeatures(std::move(features));
        font = std::make_shared<graphics::Font>(fontContext, meshes, shaders, statistic, uniforms);
        font->load(texture);

        resource::generated::GUI_CONTROLS definition;
        definition.CONTROLTYPE = static_cast<int>(ControlType::ListBox);
        definition.EXTENT = extent(100, 30);
        resource::generated::GUI_CONTROLS_PROTOITEM proto;
        proto.CONTROLTYPE = static_cast<int>(ControlType::Label);
        proto.EXTENT = extent(100, 12);
        definition.PROTOITEM = std::move(proto);
        listBox.load(definition, false);
        Control::Text text;
        text.font = font;
        listBox.protoItem().setText(std::move(text));
        listBox.setProtoMatchContent(true);
    }

    // Text of \p lines lines of the list's width.
    static std::string linesOfText(int lines) {
        std::string text;
        for (int i = 0; i < lines; ++i) {
            text += (i == 0 ? "" : " ") + std::string("abcdefghijklmn");
        }
        return text;
    }
};

class NullRenderPass : public scene::IRenderPass {
public:
    void draw(graphics::Mesh &, graphics::Material &, const glm::mat4 &, const glm::mat4 &) override {}
    void drawSkinned(graphics::Mesh &, graphics::Material &, const glm::mat4 &, const glm::mat4 &,
                     const std::vector<glm::mat4> &) override {}
    void drawDangly(graphics::Mesh &, graphics::Material &, const glm::mat4 &, const glm::mat4 &,
                    const std::vector<glm::vec4> &) override {}
    void drawSaber(graphics::Mesh &, graphics::Material &, const glm::mat4 &, const glm::mat4 &,
                   const glm::mat4 &) override {}
    void drawBillboard(graphics::Texture &, const glm::vec4 &, const glm::mat4 &, const glm::mat4 &,
                       std::optional<float>) override {}
    void drawParticles(graphics::Texture &, graphics::FaceCullMode, bool, float, const glm::ivec2 &,
                       const std::vector<scene::ParticleInstance> &) override {}
    void drawProjectedBeam(graphics::Mesh &, const glm::mat4 &, const glm::mat4 &, const glm::vec4 &) override {}
    void drawGrass(float, float, graphics::Texture &, std::optional<std::reference_wrapper<graphics::Texture>> &,
                   const std::vector<scene::GrassInstance> &) override {}
    void drawAABB(const std::vector<glm::vec4> &) override {}
    void drawImage(graphics::Texture &, const glm::ivec2 &, const glm::ivec2 &, glm::vec4, glm::mat3x4,
                   scene::ImageAlphaMode, int) override {}
    void drawQuad(const glm::ivec2 &, const glm::ivec2 &, glm::vec4) override {}
    void drawImages(graphics::Texture *, const std::vector<graphics::ImageQuad> &, glm::vec4, scene::ImageAlphaMode,
                    int) override {}
};

} // namespace

TEST(ListBox, adds_an_item_with_text_when_the_prototype_has_no_font) {
    FontlessListBox fixture;
    ListBox::Item item;
    item.text = "Unbreakable";

    fixture.listBox.addItem(std::move(item));

    ASSERT_EQ(1, fixture.listBox.getItemCount());
    EXPECT_EQ("Unbreakable", fixture.listBox.getItemAt(0).text);
}

TEST(ListBox, adds_each_line_of_text_as_an_item_when_the_prototype_has_no_font) {
    FontlessListBox fixture;

    fixture.listBox.addTextLinesAsItems("first\nsecond");

    ASSERT_EQ(2, fixture.listBox.getItemCount());
    EXPECT_EQ("first", fixture.listBox.getItemAt(0).text);
    EXPECT_EQ("second", fixture.listBox.getItemAt(1).text);
}

TEST(ListBox, keeps_its_items_through_a_stretch_when_the_prototype_has_no_font) {
    FontlessListBox fixture;
    ListBox::Item item;
    item.text = "Unbreakable";
    fixture.listBox.addItem(std::move(item));

    fixture.listBox.stretch(2.0f, 2.0f, Control::kStretchAll);

    EXPECT_EQ(1, fixture.listBox.getItemCount());
}

TEST(ListBox, sizes_content_rows_when_the_prototype_has_no_font) {
    FontlessListBox fixture;
    fixture.listBox.setProtoMatchContent(true);
    ListBox::Item item;
    item.text = "Unbreakable";

    fixture.listBox.addItem(std::move(item));

    EXPECT_EQ(1, fixture.listBox.getItemCount());
}

TEST(ListBox, lays_out_a_block_of_text_when_the_prototype_has_no_font) {
    FontlessListBox fixture;

    fixture.listBox.addTextLinesAsItems("first\nsecond");

    EXPECT_EQ(2, fixture.listBox.getItemCount());
}

TEST(ListBox, renders_a_block_of_text_when_the_prototype_has_no_font) {
    graphics::ShaderProgram shader {std::vector<std::shared_ptr<graphics::Shader>> {}};
    FontlessListBox fixture;
    fixture.listBox.addTextLinesAsItems("first\nsecond");
    EXPECT_CALL(fixture.localGraphics.module.shaderRegistry(), get(graphics::ShaderProgramId::mvpTexture))
        .Times(AnyNumber())
        .WillRepeatedly(ReturnRef(shader));
    NullRenderPass pass;

    fixture.listBox.render({640, 480}, {0, 0}, pass);
}

// A computer's message, or a reply, taller than its list is still shown, cut
// off at the list's edge: it showed no row at all, and the terminal showed no
// text, while its replies could still be picked by their numbers.
TEST(ListBox, shows_a_content_row_taller_than_the_room) {
    ContentRowsListBox fixture;
    ListBox::Item item;
    item.text = ContentRowsListBox::linesOfText(5);

    fixture.listBox.addItem(std::move(item));

    ASSERT_EQ(5u, fixture.listBox.getItemAt(0)._textLines.size());
    EXPECT_EQ(1, fixture.listBox.visibleItemCount());
    EXPECT_FALSE(fixture.listBox.isOverflowing());
}

TEST(ListBox, shows_content_rows_that_fit_and_not_one_that_does_not) {
    ContentRowsListBox fixture;
    for (int lines : {1, 3}) {
        ListBox::Item item;
        item.text = ContentRowsListBox::linesOfText(lines);
        fixture.listBox.addItem(std::move(item));
    }

    EXPECT_EQ(1, fixture.listBox.visibleItemCount());
    EXPECT_TRUE(fixture.listBox.isOverflowing());
}

TEST(ListBox, shows_the_lines_of_a_message_taller_than_the_room) {
    ContentRowsListBox fixture;

    fixture.listBox.addTextLinesAsItems(ContentRowsListBox::linesOfText(5));

    EXPECT_EQ(5, fixture.listBox.getItemCount());
    EXPECT_GT(fixture.listBox.visibleItemCount(), 0);
    EXPECT_TRUE(fixture.listBox.isOverflowing());
}
