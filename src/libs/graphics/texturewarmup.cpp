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

#include "reone/graphics/texturewarmup.h"

#include "glad/gl.h"

#include "reone/system/logutil.h"
#include "reone/system/threadutil.h"

#include <array>
#include <string>
#include <unordered_map>
#include <vector>

namespace reone {

namespace graphics {

namespace texturewarmup {

namespace {

// One program per sampler type. Each draws a single point at the centre of a
// 1x1 viewport, so exactly one fragment samples the texture once.
constexpr int kNumTargets = 4;

constexpr GLenum kTargets[kNumTargets] = {
    GL_TEXTURE_2D,
    GL_TEXTURE_2D_ARRAY,
    GL_TEXTURE_CUBE_MAP,
    GL_TEXTURE_CUBE_MAP_ARRAY};

constexpr GLenum kTargetBindings[kNumTargets] = {
    GL_TEXTURE_BINDING_2D,
    GL_TEXTURE_BINDING_2D_ARRAY,
    GL_TEXTURE_BINDING_CUBE_MAP,
    GL_TEXTURE_BINDING_CUBE_MAP_ARRAY};

constexpr const char *kSamplers[kNumTargets] = {
    "uniform sampler2D sTex;\nvec4 sampleTex() { return textureLod(sTex, vec2(0.5), 0.0); }\n",
    "uniform sampler2DArray sTex;\nvec4 sampleTex() { return textureLod(sTex, vec3(0.5, 0.5, 0.0), 0.0); }\n",
    "uniform samplerCube sTex;\nvec4 sampleTex() { return textureLod(sTex, vec3(1.0, 0.0, 0.0), 0.0); }\n",
    "uniform samplerCubeArray sTex;\nvec4 sampleTex() { return textureLod(sTex, vec4(1.0, 0.0, 0.0, 0.0), 0.0); }\n"};

constexpr char kVertexSource[] = R"(#version 400 core
void main() {
    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);
}
)";

constexpr char kFragmentHeader[] = "#version 400 core\n";

constexpr char kFragmentMain[] = R"(
out vec4 fragColor;
void main() {
    fragColor = sampleTex();
}
)";

// The texture unit the warm-up binds to. Its bindings are put back after.
constexpr int kUnit = 0;

struct State {
    bool enabled {true};
    // Pending textures by GL name: a name deleted and generated again is
    // listed once, under its latest target.
    std::unordered_map<GLuint, GLenum> pending;

    bool objectsMade {false};
    bool objectsFailed {false};
    std::array<GLuint, kNumTargets> programs {};
    GLuint vertexArray {0};
    GLuint colorTexture {0};
    GLuint framebuffer {0};
};

// Never destroyed: textures held by other statics are deleted (noteDeleted)
// during static destruction, in an order nothing here controls.
State &state() {
    static State *state = new State();
    return *state;
}

int targetIndex(GLenum target) {
    for (int i = 0; i < kNumTargets; ++i) {
        if (kTargets[i] == target) {
            return i;
        }
    }
    return -1;
}

GLuint compile(GLenum type, const std::vector<const char *> &sources) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, static_cast<GLsizei>(sources.size()), sources.data(), nullptr);
    glCompileShader(shader);
    GLint success = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success) {
        char log[1024];
        GLsizei length = 0;
        glGetShaderInfoLog(shader, sizeof(log), &length, log);
        warn("Texture warm-up shader failed to compile: " + std::string(log, length), LogChannel::Graphics);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint link(GLuint vertex, GLuint fragment) {
    GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    glDetachShader(program, vertex);
    glDetachShader(program, fragment);
    GLint success = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &success);
    if (!success) {
        char log[1024];
        GLsizei length = 0;
        glGetProgramInfoLog(program, sizeof(log), &length, log);
        warn("Texture warm-up program failed to link: " + std::string(log, length), LogChannel::Graphics);
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

void freeObjects(State &s) {
    for (auto &program : s.programs) {
        if (program) {
            glDeleteProgram(program);
            program = 0;
        }
    }
    if (s.vertexArray) {
        glDeleteVertexArrays(1, &s.vertexArray);
        s.vertexArray = 0;
    }
    if (s.framebuffer) {
        glDeleteFramebuffers(1, &s.framebuffer);
        s.framebuffer = 0;
    }
    if (s.colorTexture) {
        glDeleteTextures(1, &s.colorTexture);
        s.colorTexture = 0;
    }
    s.objectsMade = false;
}

// The programs, an empty vertex array (a core profile draws with one bound)
// and a 1x1 colour target. Called with the caller's bindings saved.
bool makeObjects(State &s) {
    if (s.objectsMade) {
        return true;
    }
    if (s.objectsFailed) {
        return false;
    }
    GLuint vertex = compile(GL_VERTEX_SHADER, {kVertexSource});
    bool ok = vertex != 0;
    for (int i = 0; ok && i < kNumTargets; ++i) {
        GLuint fragment = compile(GL_FRAGMENT_SHADER, {kFragmentHeader, kSamplers[i], kFragmentMain});
        if (!fragment) {
            ok = false;
            break;
        }
        s.programs[i] = link(vertex, fragment);
        glDeleteShader(fragment);
        ok = s.programs[i] != 0;
    }
    if (vertex) {
        glDeleteShader(vertex);
    }
    if (ok) {
        glGenVertexArrays(1, &s.vertexArray);

        glActiveTexture(GL_TEXTURE0 + kUnit);
        glGenTextures(1, &s.colorTexture);
        glBindTexture(GL_TEXTURE_2D, s.colorTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

        glGenFramebuffers(1, &s.framebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s.framebuffer);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s.colorTexture, 0);
        GLenum drawBuffer = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &drawBuffer);
        ok = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (!ok) {
            warn("Texture warm-up framebuffer is incomplete", LogChannel::Graphics);
        }
    }
    if (!ok) {
        freeObjects(s);
        s.objectsFailed = true;
        return false;
    }
    s.objectsMade = true;
    return true;
}

// The GL state warm() changes, as it was before.
struct SavedState {
    GLint program {0};
    GLint drawFramebuffer {0};
    GLint vertexArray {0};
    GLint activeTexture {0};
    std::array<GLint, kNumTargets> bindings {};
    std::array<GLint, 4> viewport {};
    GLboolean depthTest {GL_FALSE};
    GLboolean blend {GL_FALSE};
    GLboolean cullFace {GL_FALSE};
    GLboolean scissorTest {GL_FALSE};
    GLboolean rasterizerDiscard {GL_FALSE};
    std::array<GLboolean, 4> colorMask {};

    void save() {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
        glActiveTexture(GL_TEXTURE0 + kUnit);
        for (int i = 0; i < kNumTargets; ++i) {
            glGetIntegerv(kTargetBindings[i], &bindings[i]);
        }
        glGetIntegerv(GL_VIEWPORT, viewport.data());
        depthTest = glIsEnabled(GL_DEPTH_TEST);
        blend = glIsEnabled(GL_BLEND);
        cullFace = glIsEnabled(GL_CULL_FACE);
        scissorTest = glIsEnabled(GL_SCISSOR_TEST);
        rasterizerDiscard = glIsEnabled(GL_RASTERIZER_DISCARD);
        glGetBooleanv(GL_COLOR_WRITEMASK, colorMask.data());
    }

    void restore() const {
        glUseProgram(static_cast<GLuint>(program));
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(drawFramebuffer));
        glBindVertexArray(static_cast<GLuint>(vertexArray));
        glActiveTexture(GL_TEXTURE0 + kUnit);
        for (int i = 0; i < kNumTargets; ++i) {
            glBindTexture(kTargets[i], static_cast<GLuint>(bindings[i]));
        }
        glActiveTexture(static_cast<GLenum>(activeTexture));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        toggle(GL_DEPTH_TEST, depthTest);
        toggle(GL_BLEND, blend);
        toggle(GL_CULL_FACE, cullFace);
        toggle(GL_SCISSOR_TEST, scissorTest);
        toggle(GL_RASTERIZER_DISCARD, rasterizerDiscard);
        glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
    }

    static void toggle(GLenum capability, GLboolean enabled) {
        if (enabled) {
            glEnable(capability);
        } else {
            glDisable(capability);
        }
    }
};

} // namespace

void setEnabled(bool enabled) {
    state().enabled = enabled;
    if (!enabled) {
        state().pending.clear();
    }
}

bool enabled() {
    return state().enabled;
}

void noteUploaded(uint32_t target, uint32_t name) {
    if (!state().enabled || name == 0 || targetIndex(target) < 0) {
        return;
    }
    state().pending[name] = target;
}

void noteDeleted(uint32_t name) {
    state().pending.erase(name);
}

size_t pendingCount() {
    return state().pending.size();
}

size_t warm() {
    auto &s = state();
    if (!s.enabled || s.pending.empty()) {
        return 0;
    }
    checkMainThread();

    SavedState saved;
    saved.save();
    size_t drawn = 0;
    if (makeObjects(s)) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s.framebuffer);
        glBindVertexArray(s.vertexArray);
        glViewport(0, 0, 1, 1);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_RASTERIZER_DISCARD);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glActiveTexture(GL_TEXTURE0 + kUnit);
        for (int i = 0; i < kNumTargets; ++i) {
            glUseProgram(s.programs[i]);
            glUniform1i(glGetUniformLocation(s.programs[i], "sTex"), kUnit);
            for (const auto &[name, target] : s.pending) {
                if (target != kTargets[i] || !glIsTexture(name)) {
                    continue;
                }
                glBindTexture(target, name);
                glDrawArrays(GL_POINTS, 0, 1);
                ++drawn;
            }
        }
        // Unbind before the restore, so the warm-up's own texture is never
        // left bound where the caller's was not.
        for (int i = 0; i < kNumTargets; ++i) {
            glBindTexture(kTargets[i], 0);
        }
    }
    saved.restore();
    s.pending.clear();
    glFinish();
    return drawn;
}

void reset() {
    auto &s = state();
    s.pending.clear();
    freeObjects(s);
    s.objectsFailed = false;
}

} // namespace texturewarmup

} // namespace graphics

} // namespace reone
