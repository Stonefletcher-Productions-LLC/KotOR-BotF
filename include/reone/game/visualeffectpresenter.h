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

#pragma once

#include "reone/game/types.h"

namespace reone {

namespace audio {
class AudioSource;
class IAudioMixer;
} // namespace audio

namespace scene {
class ISceneGraph;
class ModelSceneNode;
} // namespace scene

namespace game {

struct VisualEffectDesc;

/**
 * Draws our own fire-and-forget visual effect rows (blade-contact and hit
 * sparks, hitvisuals) once per rendered frame, on the host and on co-op
 * guests alike. Visual effects applied as effects are upstream's
 * VisualEffect on both sides (a guest presents the host's application
 * itself, CoopSession VfxApply), so beams, programs, body overlays and the
 * speed trail are not drawn here.
 *
 * The simulation owns the effect object and its lifetime. When an effect
 * starts on a target it hands the presenter a request; when it ends it marks
 * the request ended. The presenter owns every model and looping sound it
 * spawns for the request, and nothing it does flows back into the simulation.
 * See eval/spec/v_vfx_emitters.md, sections 3 and 4.
 */
class VisualEffectPresenter {
public:
    struct Request {
        const VisualEffectDesc *desc {nullptr};
        uint32_t targetId {0};          /**< 0: a location */
        glm::vec3 location {0.0f};      /**< where a location effect plays */
        float facing {0.0f};            /**< radians, for a location effect */
        bool ended {false};             /**< set by the simulation */
    };

    enum class AttachPoint {
        Root,
        Impact,
        HeadConjure
    };

    struct Context {
        scene::ISceneGraph *graph {nullptr};
        audio::IAudioMixer *mixer {nullptr};
        /** The target object's model, or null when it is gone. */
        std::function<scene::ModelSceneNode *(uint32_t)> modelOf;
        std::optional<glm::vec3> cameraPosition;
        /** Optional controller rumble callback (patternId, distance scale 0..1). */
        std::function<void(int, float)> onRumble;
    };

    /** Called by the simulation: present this request from the next frame on. */
    void begin(std::shared_ptr<Request> request);

    /** Called once per rendered frame, after the ticks. */
    void update(float dt, const Context &ctx);

    /** Remove every model and sound (module or area change). */
    void clear();
    /** How many times clear() has run: a lasting request begun before the last clear is gone. */
    uint32_t clearCount() const { return _clearCount; }
    /** visualeffects.2da rows of the requests not ended on this target, pending or shown (inspection). */
    std::vector<uint32_t> rowsOn(uint32_t targetId) const;

    /** Camera offset for this frame's scene render (shake). Zero when none. */
    const glm::vec3 &cameraShake() const { return _shakeOffset; }

    size_t numActive() const { return _active.size(); }
    size_t numPending() const { return _pending.size(); }
    size_t numModels() const;

    /** Every model the presenter shows now (inspection and tests). */
    std::vector<scene::ModelSceneNode *> models() const;

    /** World transform of the attach point, for a target model and a point. */
    static glm::mat4 attachTransform(scene::ModelSceneNode &target, AttachPoint point, bool keepWorldOrientation);

    /** Requests begun but not yet presented (the next update starts them). */
    const std::vector<std::shared_ptr<Request>> &pending() const { return _pending; }

private:
    uint32_t _clearCount {0};
    enum class Phase {
        Impact,    /**< playing impact once */
        Duration,  /**< looping duration/default */
        Cessation, /**< playing cessation once, then removed */
        Once       /**< a single playthrough, then removed */
    };

    struct Part {
        std::shared_ptr<scene::ModelSceneNode> node;
        AttachPoint point {AttachPoint::Root};
        Phase phase {Phase::Once};
        float age {0.0f};
        bool unanimated {false}; /**< none of its animations was played */
    };

    struct Presented {
        std::shared_ptr<Request> request;
        std::vector<Part> parts;
        std::shared_ptr<audio::AudioSource> loopSound;
        glm::mat4 lastRoot {1.0f};
        bool endHandled {false};
        bool targetLost {false};
    };

    struct Shake {
        glm::vec3 position {0.0f};
        float amplitude {0.0f};
        float duration {0.0f};
        float age {0.0f};
    };

    std::vector<std::shared_ptr<Request>> _pending;
    std::vector<Presented> _active;
    std::vector<Shake> _shakes;
    glm::vec3 _shakeOffset {0.0f};
    scene::ISceneGraph *_graph {nullptr};

    void start(const std::shared_ptr<Request> &request, const Context &ctx);
    void place(Presented &presented, const Context &ctx);
    void advance(Presented &presented, float dt, const Context &ctx);
    void finish(Presented &presented, const Context &ctx);
    void removePart(Part &part);
    void updateShake(float dt, const Context &ctx);
};

} // namespace game

} // namespace reone
