/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <gtest/gtest.h>

#include "reone/graphics/context.h"
#include "reone/graphics/framebuffer.h"
#include "reone/system/threadutil.h"

using namespace reone;
using namespace reone::graphics;

namespace {
// Exercise the real binding cache without a window, driver, or retail assets.
struct ReadbackGL {
    decltype(glad_glBindFramebuffer) bind {glad_glBindFramebuffer};
    decltype(glad_glReadBuffer) read {glad_glReadBuffer};
    decltype(glad_glPixelStorei) store {glad_glPixelStorei};
    decltype(glad_glReadPixels) pixels {glad_glReadPixels};
    ~ReadbackGL() {
        glad_glBindFramebuffer = bind;
        glad_glReadBuffer = read;
        glad_glPixelStorei = store;
        glad_glReadPixels = pixels;
    }
};

TEST(GraphicsContext, readback_invalidates_read_framebuffer_binding) {
    ReadbackGL restore;
    static int bindings;
    bindings = 0;
    glad_glBindFramebuffer = [](GLenum target, GLuint) {
        EXPECT_EQ(GL_READ_FRAMEBUFFER, target);
        ++bindings;
    };
    glad_glReadBuffer = [](GLenum) {};
    glad_glPixelStorei = [](GLenum, GLint) {};
    glad_glReadPixels = [](GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *) {};

    GraphicsOptions options;
    Context context(options);
    Framebuffer scene;
    context.bindReadFramebuffer(scene, 0);
    EXPECT_EQ(1, bindings);
    context.captureScreen(1, 1);
    EXPECT_EQ(2, bindings);
    // The next scene blit must rebind its source, not read the window because
    // the cache still claims that source was left bound before the screenshot.
    context.bindReadFramebuffer(scene, 0);
    EXPECT_EQ(3, bindings);
}

// The framebuffer bindings of a fake driver, and what the last blit read.
struct FramebufferGL {
    decltype(glad_glGenFramebuffers) gen {glad_glGenFramebuffers};
    decltype(glad_glDeleteFramebuffers) del {glad_glDeleteFramebuffers};
    decltype(glad_glBindFramebuffer) bind {glad_glBindFramebuffer};
    decltype(glad_glGetIntegerv) get {glad_glGetIntegerv};
    decltype(glad_glReadBuffer) read {glad_glReadBuffer};
    decltype(glad_glDrawBuffers) drawBuffers {glad_glDrawBuffers};
    decltype(glad_glBlitFramebuffer) blit {glad_glBlitFramebuffer};

    static GLuint drawBound;
    static GLuint readBound;
    static GLuint blitSource;
    static GLuint nextName;

    FramebufferGL() {
        drawBound = 0;
        readBound = 0;
        blitSource = 0;
        nextName = 10;
        glad_glGenFramebuffers = [](GLsizei n, GLuint *names) {
            for (GLsizei i = 0; i < n; ++i) {
                names[i] = nextName++;
            }
        };
        glad_glDeleteFramebuffers = [](GLsizei, const GLuint *) {};
        glad_glBindFramebuffer = [](GLenum target, GLuint name) {
            if (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER) {
                drawBound = name;
            }
            if (target == GL_FRAMEBUFFER || target == GL_READ_FRAMEBUFFER) {
                readBound = name;
            }
        };
        glad_glGetIntegerv = [](GLenum name, GLint *value) {
            *value = name == GL_DRAW_FRAMEBUFFER_BINDING   ? static_cast<GLint>(drawBound)
                     : name == GL_READ_FRAMEBUFFER_BINDING ? static_cast<GLint>(readBound)
                                                           : 0;
        };
        glad_glReadBuffer = [](GLenum) {};
        glad_glDrawBuffers = [](GLsizei, const GLenum *) {};
        glad_glBlitFramebuffer = [](GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum) {
            blitSource = readBound;
        };
    }

    ~FramebufferGL() {
        glad_glGenFramebuffers = gen;
        glad_glDeleteFramebuffers = del;
        glad_glBindFramebuffer = bind;
        glad_glGetIntegerv = get;
        glad_glReadBuffer = read;
        glad_glDrawBuffers = drawBuffers;
        glad_glBlitFramebuffer = blit;
    }
};

GLuint FramebufferGL::drawBound = 0;
GLuint FramebufferGL::readBound = 0;
GLuint FramebufferGL::blitSource = 0;
GLuint FramebufferGL::nextName = 10;

// Issue #164: making a render target bound it and then bound 0, behind the
// context's back. The context still took the last blit's source for bound,
// so the next blit from it read the window instead, for a frame: a flash
// whenever a screen or effect made a new target.
TEST(GraphicsContext, making_a_framebuffer_keeps_the_bindings_the_context_remembers) {
    FramebufferGL gl;
    markMainThread(); // GL objects are made on the main thread
    GraphicsOptions options;
    Context context(options);
    Framebuffer source;
    Framebuffer destination;
    source.init();
    destination.init();
    const glm::ivec4 rect {0, 0, 4, 4};
    context.blitFramebuffer(source, destination, rect, rect);
    ASSERT_EQ(source.nameGL(), FramebufferGL::blitSource);

    Framebuffer made;
    made.init();
    EXPECT_EQ(source.nameGL(), FramebufferGL::readBound);
    EXPECT_EQ(destination.nameGL(), FramebufferGL::drawBound);

    context.blitFramebuffer(source, destination, rect, rect);
    EXPECT_EQ(source.nameGL(), FramebufferGL::blitSource) << "the blit reads its source, not the window";
}

// The fake driver, with what a frame drawn off the window needs: where each
// clear, blit and pixel read went.
struct FrameGL : FramebufferGL {
    decltype(glad_glGenRenderbuffers) genRenderbuffers {glad_glGenRenderbuffers};
    decltype(glad_glDeleteRenderbuffers) deleteRenderbuffers {glad_glDeleteRenderbuffers};
    decltype(glad_glBindRenderbuffer) bindRenderbuffer {glad_glBindRenderbuffer};
    decltype(glad_glRenderbufferStorage) storage {glad_glRenderbufferStorage};
    decltype(glad_glFramebufferRenderbuffer) attach {glad_glFramebufferRenderbuffer};
    decltype(glad_glCheckFramebufferStatus) status {glad_glCheckFramebufferStatus};
    decltype(glad_glClearColor) clearColor {glad_glClearColor};
    decltype(glad_glClear) clear {glad_glClear};
    decltype(glad_glIsEnabled) isEnabled {glad_glIsEnabled};
    decltype(glad_glEnable) enable {glad_glEnable};
    decltype(glad_glDisable) disable {glad_glDisable};
    decltype(glad_glViewport) viewport {glad_glViewport};
    decltype(glad_glPixelStorei) store {glad_glPixelStorei};
    decltype(glad_glReadPixels) pixels {glad_glReadPixels};

    static int blits;
    static GLuint blitDestination;
    static glm::ivec2 blitSize;
    static glm::ivec2 storageSize;
    static GLuint pixelsReadFrom;
    static GLenum completeness;
    static bool scissor;
    static bool scissorAtBlit;

    FrameGL() {
        blits = 0;
        blitDestination = 0;
        blitSize = glm::ivec2(0);
        storageSize = glm::ivec2(0);
        pixelsReadFrom = 0;
        completeness = GL_FRAMEBUFFER_COMPLETE;
        scissor = false;
        scissorAtBlit = false;
        glad_glGenRenderbuffers = [](GLsizei n, GLuint *names) {
            for (GLsizei i = 0; i < n; ++i) {
                names[i] = nextName++;
            }
        };
        glad_glDeleteRenderbuffers = [](GLsizei, const GLuint *) {};
        glad_glBindRenderbuffer = [](GLenum, GLuint) {};
        glad_glRenderbufferStorage = [](GLenum, GLenum, GLsizei width, GLsizei height) {
            storageSize = {width, height};
        };
        glad_glFramebufferRenderbuffer = [](GLenum, GLenum, GLenum, GLuint) {};
        glad_glCheckFramebufferStatus = [](GLenum) { return completeness; };
        glad_glClearColor = [](GLfloat, GLfloat, GLfloat, GLfloat) {};
        glad_glClear = [](GLbitfield) {};
        glad_glIsEnabled = [](GLenum) { return static_cast<GLboolean>(scissor ? GL_TRUE : GL_FALSE); };
        glad_glEnable = [](GLenum capability) {
            if (capability == GL_SCISSOR_TEST) {
                scissor = true;
            }
        };
        glad_glDisable = [](GLenum capability) {
            if (capability == GL_SCISSOR_TEST) {
                scissor = false;
            }
        };
        glad_glViewport = [](GLint, GLint, GLsizei, GLsizei) {};
        glad_glPixelStorei = [](GLenum, GLint) {};
        glad_glReadPixels = [](GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *) {
            pixelsReadFrom = readBound;
        };
        glad_glBlitFramebuffer = [](GLint, GLint, GLint srcX1, GLint srcY1, GLint, GLint, GLint, GLint, GLbitfield, GLenum) {
            ++blits;
            blitSource = readBound;
            blitDestination = drawBound;
            blitSize = {srcX1, srcY1};
            scissorAtBlit = scissor;
        };
    }

    ~FrameGL() {
        glad_glGenRenderbuffers = genRenderbuffers;
        glad_glDeleteRenderbuffers = deleteRenderbuffers;
        glad_glBindRenderbuffer = bindRenderbuffer;
        glad_glRenderbufferStorage = storage;
        glad_glFramebufferRenderbuffer = attach;
        glad_glCheckFramebufferStatus = status;
        glad_glClearColor = clearColor;
        glad_glClear = clear;
        glad_glIsEnabled = isEnabled;
        glad_glEnable = enable;
        glad_glDisable = disable;
        glad_glViewport = viewport;
        glad_glPixelStorei = store;
        glad_glReadPixels = pixels;
    }
};

int FrameGL::blits = 0;
GLuint FrameGL::blitDestination = 0;
glm::ivec2 FrameGL::blitSize {0};
glm::ivec2 FrameGL::storageSize {0};
GLuint FrameGL::pixelsReadFrom = 0;
GLenum FrameGL::completeness = GL_FRAMEBUFFER_COMPLETE;
bool FrameGL::scissor = false;
bool FrameGL::scissorAtBlit = false;

// v0.2.11: with v-sync, a fullscreen window showed the back buffer while the
// next frame was being drawn into it, whenever that frame waited on the GPU
// part-way: the screen flashed black (the frame only cleared) or lost its
// dialog bars and GUI (the world drawn, the GUI not yet). The frame is drawn
// off the window and reaches it finished, in one copy.
TEST(GraphicsContext, the_frame_is_drawn_off_the_window_and_copied_to_it_finished) {
    FrameGL gl;
    markMainThread();
    GraphicsOptions options;
    Context context(options);
    context.setScreenPixelSize({8, 6});

    context.beginFrame();
    const GLuint screen = context.screenFramebuffer();
    ASSERT_NE(0u, screen);
    EXPECT_EQ(glm::ivec2(8, 6), FrameGL::storageSize);
    EXPECT_EQ(screen, FramebufferGL::drawBound) << "the frame's clear goes to the frame, not the window";

    // A scene pass draws to its own target, then "to the window" again.
    Framebuffer target;
    target.init();
    context.bindDrawFramebuffer(target, {0});
    context.bindReadFramebuffer(target, 0);
    context.resetDrawFramebuffer();
    context.resetReadFramebuffer();
    EXPECT_EQ(screen, FramebufferGL::drawBound);
    EXPECT_EQ(screen, FramebufferGL::readBound);
    EXPECT_EQ(0, FrameGL::blits) << "nothing reaches the window while the frame is drawn";

    context.presentFrame();
    EXPECT_EQ(1, FrameGL::blits);
    EXPECT_EQ(screen, FramebufferGL::blitSource);
    EXPECT_EQ(0u, FrameGL::blitDestination);
    EXPECT_EQ(glm::ivec2(8, 6), FrameGL::blitSize);
    EXPECT_EQ(screen, FramebufferGL::drawBound) << "what draws between frames draws to the frame too";

    // The next frame keeps the same target.
    context.beginFrame();
    EXPECT_EQ(screen, context.screenFramebuffer());
}

TEST(GraphicsContext, a_screenshot_reads_the_frame_drawn_off_the_window) {
    FrameGL gl;
    markMainThread();
    GraphicsOptions options;
    Context context(options);
    context.setScreenPixelSize({8, 6});
    context.beginFrame();

    Framebuffer target;
    target.init();
    context.bindReadFramebuffer(target, 0);
    context.captureScreen(1, 1);
    EXPECT_EQ(context.screenFramebuffer(), FrameGL::pixelsReadFrom);
}

TEST(GraphicsContext, the_copy_to_the_window_ignores_a_scissor_box_and_puts_it_back) {
    FrameGL gl;
    markMainThread();
    GraphicsOptions options;
    Context context(options);
    context.setScreenPixelSize({8, 6});
    context.beginFrame();
    FrameGL::scissor = true;

    context.presentFrame();
    EXPECT_FALSE(FrameGL::scissorAtBlit);
    EXPECT_TRUE(FrameGL::scissor);
}

TEST(GraphicsContext, a_resized_window_takes_a_frame_of_its_new_size) {
    FrameGL gl;
    markMainThread();
    GraphicsOptions options;
    Context context(options);
    context.setScreenPixelSize({8, 6});
    context.beginFrame();
    ASSERT_NE(0u, context.screenFramebuffer());

    context.setScreenPixelSize({16, 9});
    context.beginFrame();
    EXPECT_EQ(glm::ivec2(16, 9), FrameGL::storageSize);
    EXPECT_EQ(context.screenFramebuffer(), FramebufferGL::drawBound);
    context.presentFrame();
    EXPECT_EQ(glm::ivec2(16, 9), FrameGL::blitSize);
}

TEST(GraphicsContext, the_frame_is_drawn_straight_to_the_window_when_asked_or_for_reshade) {
    for (int mode = 0; mode < 2; ++mode) {
        FrameGL gl;
        markMainThread();
        GraphicsOptions options;
        options.offscreenFrame = mode != 0;
        options.reshade = mode == 1;
        Context context(options);
        context.setScreenPixelSize({8, 6});
        context.beginFrame();
        EXPECT_EQ(0u, context.screenFramebuffer());

        Framebuffer target;
        target.init();
        context.bindDrawFramebuffer(target, {0});
        context.resetDrawFramebuffer();
        EXPECT_EQ(0u, FramebufferGL::drawBound);
        context.presentFrame();
        EXPECT_EQ(0, FrameGL::blits);
    }
}

TEST(GraphicsContext, a_frame_that_cannot_be_made_is_drawn_straight_to_the_window) {
    FrameGL gl;
    markMainThread();
    FrameGL::completeness = GL_FRAMEBUFFER_UNSUPPORTED;
    GraphicsOptions options;
    Context context(options);
    context.setScreenPixelSize({8, 6});

    context.beginFrame();
    EXPECT_EQ(0u, context.screenFramebuffer());
    EXPECT_EQ(0u, FramebufferGL::drawBound);
    context.presentFrame();
    EXPECT_EQ(0, FrameGL::blits);
    // It is not tried again every frame.
    FrameGL::completeness = GL_FRAMEBUFFER_COMPLETE;
    context.beginFrame();
    EXPECT_EQ(0u, context.screenFramebuffer());
}
} // namespace
