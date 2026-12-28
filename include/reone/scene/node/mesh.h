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

#pragma once

#include <deque>

#include "reone/graphics/mesh.h"

#include "modelnode.h"

namespace reone {

namespace graphics {

class Mesh;
struct Material;

} // namespace graphics

namespace scene {

class ModelSceneNode;

class MeshSceneNode : public ModelNodeSceneNode {
public:
    MeshSceneNode(
        ModelSceneNode &model,
        graphics::ModelNode &modelNode,
        ISceneGraph &sceneGraph,
        graphics::GraphicsServices &graphicsSvc,
        audio::AudioServices &audioSvc,
        resource::ResourceServices &resourceSvc) :
        ModelNodeSceneNode(
            modelNode,
            SceneNodeType::Mesh,
            sceneGraph,
            graphicsSvc,
            audioSvc,
            resourceSvc),
        _model(model) {
    }

    void init();

    void update(float dt) override;
    void updateWithPose(float dt, bool applyPose) override;

    void render(IRenderPass &pass);

    /**
     * Lightsaber trails (rendering only): remember where the blade was
     * drawn, and draw it again at a past placement with a colour scale and
     * alpha. clearTrail forgets the history.
     */
    void recordTrail(float dt);
    void clearTrail() { _trail.clear(); }
    const std::deque<glm::mat4> &trail() const { return _trail; }
    void renderAt(IRenderPass &pass, const glm::mat4 &transform, float colorScale, float alpha);
    void renderShadow(IRenderPass &pass);
    /** Writes the mesh's depth where it shows. */
    void renderBlendedDepth(IRenderPass &pass);

    /**
     * The bumped-out shell of the model this mesh belongs to, or of the model
     * it is attached to, drawn with the transparent geometry.
     */
    void renderOverlays(IRenderPass &pass);
    bool hasOverlays() const;

    /** How far the scrolling texture has moved, from 0 to 1 on each axis. */
    const glm::vec2 &uvOffset() const { return _uvOffset; }

    bool shouldRender() const;
    bool shouldCastShadows() const;

    bool isTransparent() const;
    /** The mesh's own alpha times its model's fade. */
    float effectiveAlpha() const;
    /** Actual surface texture for room transparency diagnostics, excluding glow and beams. */
    const graphics::Texture *blendedRoomTexture() const;
    /** A lightsaber blade plane: additive, and part of the frame-buffer glow. */
    bool isGlowMesh() const;
    /**
     * A blended mesh writes its depth where it shows, as an opaque one does,
     * so what it covers stays hidden; an additive one does not, and neither
     * does a model drawn see-through or glowing under Force Sight.
     */
    bool writesBlendedDepth() const;

    ModelSceneNode &model() { return _model; }
    const ModelSceneNode &model() const { return _model; }

    void setMainTexture(std::shared_ptr<graphics::Texture> texture) override;
    void setEnvironmentMap(std::shared_ptr<graphics::Texture> texture) override;
    void setAlpha(float alpha) { _alpha = alpha; }
    void setSelfIllumColor(glm::vec3 color) { _selfIllumColor = std::move(color); }
    /**
     * Draws this mesh as a beam: a translucent shadow its silhouette casts
     * away from \p target, in place of the mesh itself (upstream #356; a
     * mesh flagged "beaming" in its MDL).
     */
    void setProjectedBeamTarget(const SceneNode &target);
    /** Leaves the beam without a target; it is not drawn until it has one. */
    void clearProjectedBeamTarget();
    bool isProjectedBeam() const { return static_cast<bool>(_projectedBeam); }

private:
    /** A beam's target and the geometry it is rebuilt in each frame. */
    struct ProjectedBeam {
        const SceneNode *target {nullptr};
        std::unique_ptr<graphics::Mesh> mesh;
        std::vector<glm::vec3> sourceVertices;
        std::vector<float> faceSides;
        std::vector<std::pair<uint16_t, uint16_t>> edges;
        std::vector<bool> usedVertices;
        std::vector<uint16_t> nearBySource;
        std::vector<graphics::Mesh::Vertex> vertices;
        std::vector<graphics::Mesh::Face> faces;
    };
    std::unique_ptr<ProjectedBeam> _projectedBeam;

    /** The skinning transforms of the bones, in this node's space. */
    std::vector<glm::mat4> buildSkinBoneTransforms() const;
    /** Sets the Force Sight look of the model on \p material. */
    void applyForceSight(graphics::Material &material) const;
    /** Rebuilds the beam geometry for where the target is now and draws it. */
    void renderProjectedBeam(IRenderPass &pass);
    /** The bumped-out shell of the model (stealth, cloak), over this mesh. */
    void renderBumpedOutShell(IRenderPass &pass);

    std::deque<glm::mat4> _trail; /**< newest first; presentation frames */
    float _renderColorScale {1.0f};


    struct NodeTextures {
        std::shared_ptr<graphics::Texture> diffuse;
        std::shared_ptr<graphics::Texture> lightmap;
        std::shared_ptr<graphics::Texture> envmap;
        std::shared_ptr<graphics::Texture> bumpmap;
    } _nodeTextures;

    // Surface detail (Tier 4): the generated maps this node's diffuse
    // texture resolved to, re-resolved when the textures' generation or the
    // diffuse texture changes.
    struct SurfaceMaps {
        int generation {-1};
        graphics::Texture *diffuse {nullptr};
        std::shared_ptr<graphics::Texture> normal;
        std::shared_ptr<graphics::Texture> material;
    } _surfaceMaps;

    void applySurfaceDetail(graphics::Mesh &mesh, graphics::Material &material);

    struct DanglyVertex {
        glm::vec3 position {0.0f};
        glm::vec3 displacement {0.0f};
        /** The displacement before the last step. */
        glm::vec3 prevDisplacement {0.0f};
        glm::vec3 velocity {0.0f};
    };

    struct DanglyMesh {
        std::vector<DanglyVertex> vertices;
        glm::vec3 prevWorldPos {0.0f};
        /** Whether the swing has stepped from a world position yet. */
        bool started {false};
        /** Seconds passed that the swing has not yet been stepped over. */
        float pendingTime {0.0f};
        /** How far into the next step the swing is drawn, from 0 to 1. */
        float stepFraction {0.0f};
    } _dangly;

    struct SaberVertex {
        glm::vec3 position {0.0f};
        glm::vec3 displacement {0.0f};
    };

    struct SaberMesh {
        glm::mat4 drawnTransform {1.0f};
        glm::mat4 prevTransform {1.0f};
        float trailSpan {0.0f};
    } _saber;

    ModelSceneNode &_model;

    glm::vec2 _uvOffset {0.0f};
    float _uvJitterTime {0.0f};
    float _alpha {1.0f};
    glm::vec3 _selfIllumColor {0.0f};

    float _windTime {0.0f};

    void drawMesh(IRenderPass &pass, graphics::Material &material);

    void initTextures();
    void initDanglyMesh();

    void refreshAdditionalTextures();

    bool isLightingEnabled() const;
    /** Adds \p texture to \p material as its main texture, at its current frame if it has frames. */
    void addMainTexture(graphics::Material &material, graphics::Texture &texture) const;
    /** Where the saber blade's trail ends, in world space. */
    glm::mat4 saberTrailEnd() const;
    /** renderAt is drawing a glow-pass copy: a saber copy is not swept and does not move the sweep. */
    bool _renderingAt {false};

    // Animation

    void updateUVAnimation(float dt, const graphics::ModelNode::TriangleMesh &mesh);
    void updateDanglyAnimation(float dt, const graphics::ModelNode::Danglymesh &mesh);
    /** Steps the swing \p steps times, the mesh's move since the last step going into the first. */
    void stepDanglyAnimation(int steps, const graphics::ModelNode::Danglymesh &mesh);
    /** One step of the swing, \p step seconds long. */
    void swingDanglyMesh(float step, const glm::vec3 &objSpaceDeltaPos, const graphics::ModelNode::Danglymesh &mesh);
    void updateSaberAnimation(float dt);

    // END Animation
};

} // namespace scene

} // namespace reone
