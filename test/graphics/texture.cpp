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

#include <cstddef>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "glad/gl.h"

#include "reone/graphics/texture.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/types.h"
#include "reone/system/threadutil.h"

using namespace reone;
using namespace reone::graphics;

namespace {

struct TextureGL {
    decltype(glad_glGenTextures) genTextures {glad_glGenTextures};
    decltype(glad_glDeleteTextures) deleteTextures {glad_glDeleteTextures};
    decltype(glad_glBindTexture) bindTexture {glad_glBindTexture};
    decltype(glad_glTexParameteri) texParameteri {glad_glTexParameteri};
    decltype(glad_glTexParameterf) texParameterf {glad_glTexParameterf};
    decltype(glad_glTexParameterfv) texParameterfv {glad_glTexParameterfv};
    decltype(glad_glTexImage2D) texImage2D {glad_glTexImage2D};
    decltype(glad_glCompressedTexImage2D) compressedTexImage2D {glad_glCompressedTexImage2D};
    decltype(glad_glTexImage3D) texImage3D {glad_glTexImage3D};
    decltype(glad_glTexSubImage3D) texSubImage3D {glad_glTexSubImage3D};
    decltype(glad_glGenerateMipmap) generateMipmap {glad_glGenerateMipmap};
    decltype(glad_glGetFloatv) getFloatv {glad_glGetFloatv};
    decltype(glad_glGetTexImage) getTexImage {glad_glGetTexImage};

    static GLuint nextName;
    static int texImage2DCalls;
    static int compressedTexImage2DCalls;
    static int texImage3DCalls;
    static int texSubImage3DCalls;
    static float lastAnisotropy;

    TextureGL() {
        nextName = 100;
        texImage2DCalls = 0;
        compressedTexImage2DCalls = 0;
        texImage3DCalls = 0;
        texSubImage3DCalls = 0;
        lastAnisotropy = 0.0f;

        glad_glGenTextures = [](GLsizei n, GLuint *textures) {
            for (GLsizei i = 0; i < n; ++i) {
                textures[i] = nextName++;
            }
        };
        glad_glDeleteTextures = [](GLsizei, const GLuint *) {};
        glad_glBindTexture = [](GLenum, GLuint) {};
        glad_glTexParameteri = [](GLenum, GLenum, GLint) {};
        glad_glTexParameterf = [](GLenum, GLenum pname, GLfloat param) {
            if (pname == GL_TEXTURE_MAX_ANISOTROPY_EXT) {
                lastAnisotropy = param;
            }
        };
        glad_glTexParameterfv = [](GLenum, GLenum, const GLfloat *) {};
        glad_glTexImage2D = [](GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *) {
            ++texImage2DCalls;
        };
        glad_glCompressedTexImage2D = [](GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *) {
            ++compressedTexImage2DCalls;
        };
        glad_glTexImage3D = [](GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *) {
            ++texImage3DCalls;
        };
        glad_glTexSubImage3D = [](GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void *) {
            ++texSubImage3DCalls;
        };
        glad_glGenerateMipmap = [](GLenum) {};
        glad_glGetFloatv = [](GLenum pname, GLfloat *data) {
            if (pname == GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT && data) {
                *data = 16.0f;
            }
        };
        glad_glGetTexImage = [](GLenum, GLint, GLenum, GLenum, void *) {};
    }

    ~TextureGL() {
        glad_glGenTextures = genTextures;
        glad_glDeleteTextures = deleteTextures;
        glad_glBindTexture = bindTexture;
        glad_glTexParameteri = texParameteri;
        glad_glTexParameterf = texParameterf;
        glad_glTexParameterfv = texParameterfv;
        glad_glTexImage2D = texImage2D;
        glad_glCompressedTexImage2D = compressedTexImage2D;
        glad_glTexImage3D = texImage3D;
        glad_glTexSubImage3D = texSubImage3D;
        glad_glGenerateMipmap = generateMipmap;
        glad_glGetFloatv = getFloatv;
        glad_glGetTexImage = getTexImage;
    }

    static int totalUploadCalls() {
        return texImage2DCalls + compressedTexImage2DCalls + texImage3DCalls + texSubImage3DCalls;
    }
};

GLuint TextureGL::nextName = 100;
int TextureGL::texImage2DCalls = 0;
int TextureGL::compressedTexImage2DCalls = 0;
int TextureGL::texImage3DCalls = 0;
int TextureGL::texSubImage3DCalls = 0;
float TextureGL::lastAnisotropy = 0.0f;

} // namespace

TEST(Texture, world_texture_usages_release_cpu_pixels_while_non_world_usages_preserve_them) {
    EXPECT_TRUE(getTextureProperties(TextureUsage::MainTex).releaseCPUPixelsAfterUpload);
    EXPECT_TRUE(getTextureProperties(TextureUsage::Lightmap).releaseCPUPixelsAfterUpload);
    EXPECT_TRUE(getTextureProperties(TextureUsage::EnvironmentMap).releaseCPUPixelsAfterUpload);
    EXPECT_TRUE(getTextureProperties(TextureUsage::BumpMap).releaseCPUPixelsAfterUpload);
    EXPECT_TRUE(getTextureProperties(TextureUsage::Sprite).releaseCPUPixelsAfterUpload);

    EXPECT_FALSE(getTextureProperties(TextureUsage::Default).releaseCPUPixelsAfterUpload);
    EXPECT_FALSE(getTextureProperties(TextureUsage::ColorBuffer).releaseCPUPixelsAfterUpload);
    EXPECT_FALSE(getTextureProperties(TextureUsage::DepthBuffer).releaseCPUPixelsAfterUpload);
    EXPECT_FALSE(getTextureProperties(TextureUsage::Movie).releaseCPUPixelsAfterUpload);
    EXPECT_FALSE(getTextureProperties(TextureUsage::GUI).releaseCPUPixelsAfterUpload);
    EXPECT_FALSE(getTextureProperties(TextureUsage::Font).releaseCPUPixelsAfterUpload);
    EXPECT_FALSE(getTextureProperties(TextureUsage::Noise).releaseCPUPixelsAfterUpload);
    EXPECT_FALSE(getTextureProperties(TextureUsage::AreaMap).releaseCPUPixelsAfterUpload);
}

TEST(Texture, init_releases_cpu_layers_and_mips_for_world_textures) {
    TextureGL gl;
    markMainThread();

    auto base = std::make_shared<ByteBuffer>(16, '\x7f');
    auto mip1 = std::make_shared<ByteBuffer>(4, '\x3f');
    std::weak_ptr<ByteBuffer> weakBase = base;
    std::weak_ptr<ByteBuffer> weakMip = mip1;

    Texture texture("world_diffuse", TextureType::TwoDim, getTextureProperties(TextureUsage::MainTex));
    Texture::Layer layer {std::move(base), {std::move(mip1)}};
    texture.setPixels(2, 2, PixelFormat::RGBA8, std::move(layer));

    ASSERT_FALSE(weakBase.expired());
    ASSERT_FALSE(weakMip.expired());
    ASSERT_FALSE(texture.cpuPixelsReleased());

    texture.init();

    EXPECT_EQ(2, TextureGL::texImage2DCalls);
    EXPECT_TRUE(texture.cpuPixelsReleased());
    EXPECT_TRUE(texture.layers().empty());
    EXPECT_EQ(1u, texture.numLayers());
    EXPECT_TRUE(weakBase.expired());
    EXPECT_TRUE(weakMip.expired());
}

TEST(Texture, init_releases_cpu_layers_for_cubemap_and_cube_frames) {
    TextureGL gl;
    markMainThread();

    auto makeFaces = [](std::vector<std::weak_ptr<ByteBuffer>> &weakOut) {
        std::vector<Texture::Layer> faces;
        faces.reserve(kNumCubeFaces);
        for (int i = 0; i < kNumCubeFaces; ++i) {
            auto buf = std::make_shared<ByteBuffer>(4, static_cast<char>(i));
            weakOut.push_back(buf);
            faces.push_back(Texture::Layer {std::move(buf), {}});
        }
        return faces;
    };

    std::vector<std::weak_ptr<ByteBuffer>> weakBuffers;
    Texture envmap("env_cube", TextureType::CubeMap, getTextureProperties(TextureUsage::EnvironmentMap));
    envmap.setPixels(1, 1, PixelFormat::RGBA8, makeFaces(weakBuffers));

    auto frame1 = std::make_shared<Texture>("env_cube", TextureType::CubeMap, getTextureProperties(TextureUsage::EnvironmentMap));
    frame1->setPixels(1, 1, PixelFormat::RGBA8, makeFaces(weakBuffers));
    envmap.setCubeFrames({frame1});

    envmap.init();

    EXPECT_EQ(12, TextureGL::texImage2DCalls);
    EXPECT_TRUE(envmap.cpuPixelsReleased());
    EXPECT_TRUE(envmap.layers().empty());
    EXPECT_EQ(static_cast<size_t>(kNumCubeFaces), envmap.numLayers());
    EXPECT_TRUE(frame1->cpuPixelsReleased());
    EXPECT_TRUE(frame1->layers().empty());
    EXPECT_EQ(2, envmap.numCubeFrames());
    for (const auto &weak : weakBuffers) {
        EXPECT_TRUE(weak.expired());
    }
}

TEST(Texture, init_preserves_cpu_layers_for_gui_and_color_buffer_textures) {
    TextureGL gl;
    markMainThread();

    auto guiPixels = std::make_shared<ByteBuffer>(16, '\x55');
    std::weak_ptr<ByteBuffer> weakGui = guiPixels;
    Texture guiTexture("gui_icon", TextureType::TwoDim, getTextureProperties(TextureUsage::GUI));
    guiTexture.setPixels(2, 2, PixelFormat::RGBA8, Texture::Layer {std::move(guiPixels), {}});
    guiTexture.init();

    EXPECT_FALSE(guiTexture.cpuPixelsReleased());
    ASSERT_EQ(1u, guiTexture.layers().size());
    EXPECT_FALSE(weakGui.expired());

    Texture colorTarget("scene_color", TextureType::TwoDim, getTextureProperties(TextureUsage::ColorBuffer));
    colorTarget.clear(4, 4, PixelFormat::RGBA8);
    colorTarget.init();

    EXPECT_FALSE(colorTarget.cpuPixelsReleased());
    EXPECT_EQ(1u, colorTarget.layers().size());

    colorTarget.flushGPUToCPU();
    ASSERT_EQ(1u, colorTarget.layers().size());
    ASSERT_TRUE(static_cast<bool>(colorTarget.layers().front().pixels));
    EXPECT_EQ(4u * 4u * 4u, colorTarget.layers().front().pixels->size());
}

TEST(Texture, refresh_does_not_upload_empty_layers_after_cpu_pixels_are_released) {
    TextureGL gl;
    markMainThread();

    Texture texture("world_bump", TextureType::TwoDim, getTextureProperties(TextureUsage::BumpMap));
    texture.setPixels(2, 2, PixelFormat::RGBA8, Texture::Layer {std::make_shared<ByteBuffer>(16, '\x11'), {}});
    texture.init();

    ASSERT_TRUE(texture.cpuPixelsReleased());
    ASSERT_TRUE(texture.layers().empty());
    const int uploadsAfterInit = TextureGL::totalUploadCalls();
    ASSERT_GT(uploadsAfterInit, 0);

    texture.refresh();

    EXPECT_EQ(uploadsAfterInit, TextureGL::totalUploadCalls());
}

TEST(Texture, apply_anisotropy_and_cycle_frame_still_work_after_cpu_pixel_release) {
    TextureGL gl;
    markMainThread();

    Texture texture("cycling_world", TextureType::TwoDimArray, getTextureProperties(TextureUsage::MainTex));
    std::vector<Texture::Layer> frames;
    frames.reserve(4);
    for (int i = 0; i < 4; ++i) {
        frames.push_back(Texture::Layer {std::make_shared<ByteBuffer>(4, static_cast<char>(i)), {}});
    }
    Texture::Features features;
    features.procedureType = Texture::ProcedureType::Cycle;
    features.numX = 4;
    features.numY = 1;
    features.fps = 0.5f;
    texture.setFeatures(features);
    texture.setPixels(1, 1, PixelFormat::RGBA8, std::move(frames));
    texture.init();

    ASSERT_TRUE(texture.cpuPixelsReleased());
    ASSERT_TRUE(texture.layers().empty());
    EXPECT_EQ(4u, texture.numLayers());

    EXPECT_EQ(0, getCycleFrame(texture, 1.99));
    EXPECT_EQ(1, getCycleFrame(texture, 2.01));
    EXPECT_EQ(3, getCycleFrame(texture, 6.01));
    EXPECT_EQ(0, getCycleFrame(texture, 8.01));

    const int uploadsBeforeAniso = TextureGL::totalUploadCalls();
    texture.applyAnisotropy(8.0f);
    EXPECT_FLOAT_EQ(8.0f, TextureGL::lastAnisotropy);
    EXPECT_EQ(uploadsBeforeAniso, TextureGL::totalUploadCalls());
}

TEST(Texture, set_pixels_with_refresh_reuploads_and_releases_world_texture_again) {
    TextureGL gl;
    markMainThread();

    Texture texture("world_sprite", TextureType::TwoDim, getTextureProperties(TextureUsage::Sprite));
    texture.setPixels(1, 1, PixelFormat::RGBA8, Texture::Layer {std::make_shared<ByteBuffer>(4, '\x10'), {}});
    texture.init();
    ASSERT_TRUE(texture.cpuPixelsReleased());
    const int uploadsAfterInit = TextureGL::totalUploadCalls();

    auto replacement = std::make_shared<ByteBuffer>(4, '\x20');
    std::weak_ptr<ByteBuffer> weakReplacement = replacement;
    texture.setPixels(1, 1, PixelFormat::RGBA8, Texture::Layer {std::move(replacement), {}}, true);

    EXPECT_GT(TextureGL::totalUploadCalls(), uploadsAfterInit);
    EXPECT_TRUE(texture.cpuPixelsReleased());
    EXPECT_TRUE(texture.layers().empty());
    EXPECT_TRUE(weakReplacement.expired());
}
