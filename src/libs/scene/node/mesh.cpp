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

#include "reone/scene/node/mesh.h"

#include <cmath>

#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/lumautil.h"
#include "reone/graphics/material.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/uniforms.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/model.h"
#include "reone/scene/render/pipeline.h"
#include "reone/system/logutil.h"
#include "reone/system/randomutil.h"

using namespace reone::graphics;

namespace reone {

namespace scene {

// A scrolling texture moves by its direction once per step, 60 steps a
// second (the frame rate of a 60 Hz display), whatever reone's own frame rate.
static constexpr float kUvAnimationStepsPerSecond = 60.0f;
static constexpr float kSaberTrailLife = 0.012f;
static constexpr float kSaberMinFrameTime = 0.001f;

// A dangly mesh swings in steps of a sixtieth of a second; a long frame is
// taken as at most eight of them.
static constexpr float kDanglyStep = 1.0f / 60.0f;
static constexpr int kDanglyMaxSteps = 8;

void MeshSceneNode::init() {
    _point = false;
    _modelNode.floatValueAtTime(ControllerTypes::alpha, 0.0f, _alpha);
    _modelNode.vectorValueAtTime(ControllerTypes::selfIllumColor, 0.0f, _selfIllumColor);

    initTextures();
    initDanglyMesh();
}

void MeshSceneNode::initTextures() {
    std::shared_ptr<ModelNode::TriangleMesh> mesh(_modelNode.mesh());
    if (!mesh) {
        return;
    }
    if (!mesh->diffuseMap.empty()) {
        _nodeTextures.diffuse = _resourceSvc.textures.get(mesh->diffuseMap, TextureUsage::MainTex);
    }
    if (!mesh->lightmap.empty()) {
        _nodeTextures.lightmap = _resourceSvc.textures.get(mesh->lightmap, TextureUsage::Lightmap);
    }
    if (!mesh->bumpmap.empty()) {
        _nodeTextures.bumpmap = _resourceSvc.textures.get(mesh->bumpmap, TextureUsage::BumpMap);
    }
    refreshAdditionalTextures();
}

void MeshSceneNode::refreshAdditionalTextures() {
    _nodeTextures.bumpmap = nullptr;
    if (!_nodeTextures.diffuse) {
        return;
    }
    const Texture::Features &features = _nodeTextures.diffuse->features();
    if (!features.envmapTexture.empty()) {
        _nodeTextures.envmap = _resourceSvc.textures.get(features.envmapTexture, TextureUsage::EnvironmentMap);
    } else if (!features.bumpyShinyTexture.empty()) {
        _nodeTextures.envmap = _resourceSvc.textures.get(features.bumpyShinyTexture, TextureUsage::EnvironmentMap);
    }
    if (!features.bumpmapTexture.empty()) {
        _nodeTextures.bumpmap = _resourceSvc.textures.get(features.bumpmapTexture, TextureUsage::BumpMap);
    }
}

void MeshSceneNode::update(float dt) {
    updateWithPose(dt, true);
}

void MeshSceneNode::updateWithPose(float dt, bool applyPose) {
    SceneNode::updateWithPose(dt, applyPose);

    std::shared_ptr<ModelNode::TriangleMesh> mesh(_modelNode.mesh());
    if (mesh) {
        updateUVAnimation(dt, *mesh);
        if (mesh->uvAnimation.jitterSpeed > 0.0f) {
            _uvJitterTime = glm::mod(_uvJitterTime + dt, 3600.0f);
        }
        if (mesh->danglymesh) {
            updateDanglyAnimation(dt, *mesh->danglymesh);
        }
        if (mesh->saber) {
            updateSaberAnimation(dt);
        }
    }
}

void MeshSceneNode::updateUVAnimation(float dt, const ModelNode::TriangleMesh &mesh) {
    if (mesh.uvAnimation.dir.x != 0.0f || mesh.uvAnimation.dir.y != 0.0f) {
        _uvOffset += kUvAnimationStepsPerSecond * mesh.uvAnimation.dir * dt;
        _uvOffset -= glm::floor(_uvOffset);
    }
}

static std::string vectorToString(const glm::vec3 &vec) {
    return str(boost::format("[%.04f, %.04f, %.04f]") % vec.x % vec.y % vec.z);
}

// The swing, wind included, is stepped over the time that has passed in
// steps of one length, so it runs the same at any frame rate. Time short of a
// step is carried to the next update, and the mesh's move since the last step
// goes into the first. The mesh is drawn between its last two steps by the
// time carried, so it moves on every frame.
void MeshSceneNode::updateDanglyAnimation(float dt, const ModelNode::Danglymesh &mesh) {
    _dangly.pendingTime = glm::min(_dangly.pendingTime + glm::max(0.0f, dt), kDanglyMaxSteps * kDanglyStep);
    const int steps = static_cast<int>(_dangly.pendingTime / kDanglyStep);
    if (steps > 0) {
        _dangly.pendingTime = glm::max(0.0f, _dangly.pendingTime - steps * kDanglyStep);
        stepDanglyAnimation(steps, mesh);
    }
    _dangly.stepFraction = glm::clamp(_dangly.pendingTime / kDanglyStep, 0.0f, 1.0f);
}

void MeshSceneNode::stepDanglyAnimation(int steps, const ModelNode::Danglymesh &mesh) {
    glm::vec3 worldPos = _absTransform[3];
    // The first step starts from where the mesh is.
    if (!_dangly.started) {
        _dangly.prevWorldPos = worldPos;
        _dangly.started = true;
    }
    glm::vec3 deltaPos {worldPos - _dangly.prevWorldPos};
    glm::vec3 objSpaceDeltaPos = _absTransformInv * glm::vec4 {deltaPos, 0.0f};
    // A mesh that jumped starts again at rest.
    if (glm::length(deltaPos) <= 5.0f) {
        for (int i = 0; i < steps; ++i) {
            swingDanglyMesh(kDanglyStep, i == 0 ? objSpaceDeltaPos : glm::vec3 {0.0f}, mesh);
        }
    } else {
        _windTime = glm::mod(_windTime + steps * kDanglyStep, glm::two_pi<float>());
        for (auto &vertex : _dangly.vertices) {
            vertex.displacement = glm::vec3 {0.0f};
            vertex.prevDisplacement = glm::vec3 {0.0f};
            vertex.velocity = glm::vec3 {0.0f};
        }
    }
    _dangly.prevWorldPos = std::move(worldPos);
}

void MeshSceneNode::swingDanglyMesh(float step, const glm::vec3 &objSpaceDeltaPos, const ModelNode::Danglymesh &mesh) {
    _windTime = glm::mod(_windTime + step, glm::two_pi<float>());
    auto wind = 0.01f * glm::vec3 {glm::abs(glm::sin(_windTime)), 0.0f, 0.0f};
    glm::vec3 objSpaceWind = _absTransformInv * glm::vec4 {wind, 0.0f};

    for (size_t i = 0; i < _dangly.vertices.size(); ++i) {
        if (mesh.constraints[i] == 0.0f) {
            continue;
        }
        auto &vertex = _dangly.vertices[i];
        vertex.prevDisplacement = vertex.displacement;
        auto displacement = vertex.displacement - objSpaceDeltaPos;

        glm::vec3 acceleration {0.0f};
        acceleration += -displacement * (0.5f * mesh.tightness * mesh.constraints[i]); // spring force
        acceleration += -vertex.velocity * (1.5f * mesh.period);                       // damp force
        vertex.velocity += acceleration * step;
        displacement += vertex.velocity * step;

        auto windScaled = 20.0f * mesh.displacement * (1.0f - mesh.constraints[i] / 255.0f) * objSpaceWind;
        displacement += windScaled;

        float dispmag = glm::length(displacement);
        if (dispmag > 0.0f) {
            float maxdisp = mesh.displacement * (1.0f - mesh.constraints[i] / 255.0f);
            vertex.displacement = glm::min(dispmag, maxdisp) * displacement / dispmag;
        } else {
            vertex.displacement = glm::vec3 {0.0f};
        }
    }
}

// A frame's trail starts where the blade was last drawn. Its pose for the frame
// is final only once it is drawn: by now the body has moved, but the arm has
// not yet swung.
void MeshSceneNode::updateSaberAnimation(float dt) {
    _saber.prevTransform = _saber.drawnTransform;
    _saber.trailSpan = kSaberTrailLife / glm::max(dt, kSaberMinFrameTime);
}

// The blur sweeps the blade over its last 12 ms of movement, behind it and as
// far ahead, at any frame rate. A frame counts as at least 1 ms, as the first
// after a load takes none. A jump of more than a unit leaves no trail.
glm::mat4 MeshSceneNode::saberTrailEnd() const {
    glm::vec3 jump = _absTransform[3] - _saber.prevTransform[3];
    if (glm::length(jump) > 1.0f) {
        return _absTransform;
    }
    return _absTransform + _saber.trailSpan * (_saber.prevTransform - _absTransform);
}

bool MeshSceneNode::shouldRender() const {
    auto mesh = _modelNode.mesh();
    if (_projectedBeam) {
        return mesh && mesh->beaming && _projectedBeam->target;
    }
    if (!mesh || !mesh->render || effectiveAlpha() == 0.0f) {
        return false;
    }
    // Renderability depends on the diffuse texture effectively bound to this node,
    // not on whether the model itself authored one. Creature bodies routinely defer
    // their skin to a runtime override applied through setMainTexture.
    return !_modelNode.isAABBMesh() && _nodeTextures.diffuse != nullptr;
}

bool MeshSceneNode::shouldCastShadows() const {
    if (_projectedBeam) {
        return false;
    }
    std::shared_ptr<ModelNode::TriangleMesh> mesh(_modelNode.mesh());
    if (!mesh) {
        return false;
    }
    // A model faded out completely casts no shadow.
    if (_model.lightingRoot().fadeAlpha() == 0.0f) {
        return false;
    }
    if (_model.usage() == ModelUsage::Creature) {
        return mesh->shadow && !_modelNode.isSkinMesh();
    } else if (_model.usage() == ModelUsage::Placeable) {
        // Models classified as effects, such as the mines and their translucent
        // blast domes, cast no shadow onto the floor.
        if ((_model.model().classification() & MdlClassification::effect) != 0) {
            return false;
        }
        return mesh->render;
    } else {
        return false;
    }
}

bool MeshSceneNode::isGlowMesh() const {
    return _nodeTextures.diffuse &&
           _nodeTextures.diffuse->features().blending == Texture::Blending::Additive &&
           _model.model().classification() == MdlClassification::lightsaber;
}

bool MeshSceneNode::isTransparent() const {
    if (_projectedBeam) {
        return true;
    }
    // Under Force Sight, glowing and see-through models are blended over the
    // scene.
    if (_sceneGraph.isForceSightEnabled() && _model.lightingRoot().forceSightStyle() != ModelSceneNode::ForceSightStyle::Grey) {
        return true;
    }
    if (!_nodeTextures.diffuse) {
        return false;
    }
    auto blending = _nodeTextures.diffuse->features().blending;
    switch (blending) {
    case Texture::Blending::Additive:
        return true;
    case Texture::Blending::PunchThrough:
        return false;
    default:
        break;
    }
    if (effectiveAlpha() < 1.0f) {
        return true;
    }
    if (_nodeTextures.envmap || _nodeTextures.bumpmap) {
        return false;
    }
    if ((1.0f - rgbToLuma(_selfIllumColor)) < 0.01f) {
        return false;
    }
    return hasAlphaChannel(_nodeTextures.diffuse->pixelFormat());
}

const Texture *MeshSceneNode::blendedRoomTexture() const {
    if (_model.usage() != ModelUsage::Room || !shouldRender() || !writesBlendedDepth()) {
        return nullptr;
    }
    return _nodeTextures.diffuse.get();
}

bool MeshSceneNode::writesBlendedDepth() const {
    if (_projectedBeam) {
        return false;
    }
    if (_sceneGraph.isForceSightEnabled() && _model.forceSightStyle() != ModelSceneNode::ForceSightStyle::Grey) {
        return false;
    }
    return isTransparent() && _nodeTextures.diffuse->features().blending != Texture::Blending::Additive;
}

static bool isLightingEnabledByUsage(ModelUsage usage) {
    return usage != ModelUsage::Projectile;
}

static bool isReceivingShadows(const ModelSceneNode &model, const MeshSceneNode &modelNode) {
    return model.usage() == ModelUsage::Room;
}

// A creature and what it wears or holds take each light at its colour and
// fade alone, without its multiplier: a light model that scales a light far
// up would otherwise draw every surface facing it fully lit.
static bool isLitUnscaled(ModelUsage usage) {
    return usage == ModelUsage::Creature || usage == ModelUsage::Equipment;
}

void MeshSceneNode::render(IRenderPass &pass) {
    if (_projectedBeam) {
        renderProjectedBeam(pass);
        return;
    }
    auto mesh = _modelNode.mesh();
    if (!mesh || !_nodeTextures.diffuse) {
        return;
    }
    Material material;
    material.type = isTransparent()
                        ? MaterialType::TransparentModel
                        : MaterialType::OpaqueModel;
    addMainTexture(material, *_nodeTextures.diffuse);
    if (_nodeTextures.lightmap) {
        material.textures.insert({TextureUnits::lightmap, *_nodeTextures.lightmap});
    }
    if (_nodeTextures.envmap) {
        if (_nodeTextures.envmap->isCubeMap()) {
            // A cube map that cycles through frames shows the one the scene's
            // texture clock is at (upstream).
            auto &envmap = _nodeTextures.envmap->cubeFrame(getCycleFrame(*_nodeTextures.envmap, _sceneGraph.textureTime()));
            material.textures.insert({TextureUnits::envMapCube, envmap});
        } else {
            material.textures.insert({TextureUnits::envMap, *_nodeTextures.envmap});
        }
    }
    if (_nodeTextures.bumpmap) {
        if (_nodeTextures.bumpmap->isGrayscale()) {
            material.textures.insert({TextureUnits::bumpMapArray, *_nodeTextures.bumpmap});
            // A cycling bump map runs on the scene's texture clock, which a
            // pause doesn't stop (upstream).
            material.bumpMapFrame = getCycleFrame(*_nodeTextures.bumpmap, _sceneGraph.textureTime());
        } else {
            material.textures.insert({TextureUnits::normalMap, *_nodeTextures.bumpmap});
        }
    }
    if (material.type == MaterialType::OpaqueModel && !_modelNode.isSaberMesh()) {
        applySurfaceDetail(*mesh->mesh, material);
    }
    material.uv = glm::mat3x4(
        glm::vec4(1.0f, 0.0f, 0.0f, 0.0f),
        glm::vec4(0.0f, 1.0f, 0.0f, 0.0f),
        glm::vec4(_uvOffset.x, _uvOffset.y, 0.0f, 0.0f));
    material.color = glm::vec4(glm::vec3(_renderColorScale), effectiveAlpha());
    material.ambientColor = mesh->ambient;
    material.diffuseColor = mesh->diffuse;
    // Decal textures are fully self-illuminated (upstream #422).
    material.selfIllumColor = _nodeTextures.diffuse->features().decal ? glm::vec3(1.0f) : _selfIllumColor;
    if (const auto &hilite = _model.lightingRoot().hiliteColor()) {
        material.diffuseColor *= *hilite;
        material.selfIllumColor += *hilite;
    }
    // The model's own illumination colour (upstream: a placeable's or door's
    // tint); attachments keep theirs.
    if (const auto &illumination = _model.illumination()) {
        material.illumination = glm::vec4(*illumination, 1.0f);
    }
    material.staticObject = _static;
    const auto &lightingRoot = _model.lightingRoot();
    if (!_static && lightingRoot.usesObjectLighting() && lightingRoot.hasObjectLights()) {
        const auto &lights = lightingRoot.objectLights();
        material.objectLighting = true;
        material.numObjectLights = std::min(static_cast<int>(lights.size()), kMaxObjectLights);
        for (int i = 0; i < material.numObjectLights; ++i) {
            material.objectLights[i] = lights[i];
        }
    }
    if (mesh->uvAnimation.jitter > 0.0f && mesh->uvAnimation.jitterSpeed > 0.0f) {
        material.uvJitterAmplitude = 0.5f * mesh->uvAnimation.jitter;
        material.uvJitterSpeed = mesh->uvAnimation.jitterSpeed;
        material.uvJitterTime = _uvJitterTime;
    }
    if (_sceneGraph.hasShadowLight() && isReceivingShadows(_model, *this)) {
        material.affectedByShadows = true;
    }
    if (_sceneGraph.isFogEnabled() && _model.model().isAffectedByFog()) {
        material.affectedByFog = true;
    }
    material.unscaledLights = isLitUnscaled(_model.usage());
    material.faceCulling = _nodeTextures.diffuse->features().decal ? FaceCullMode::None : FaceCullMode::Back;
    applyForceSight(material);
    drawMesh(pass, material);
}

// Force Sight (upstream #356): a glowing model shows its glow colour, its
// alpha pulsing; a see-through model is drawn grey at three quarters.
static constexpr float kForceSightTranslucentAlpha = 0.75f;

void MeshSceneNode::applyForceSight(Material &material) const {
    if (!_sceneGraph.isForceSightEnabled()) {
        return;
    }
    const auto &root = _model.lightingRoot();
    switch (root.forceSightStyle()) {
    case ModelSceneNode::ForceSightStyle::Glow: {
        const glm::vec4 &glow = root.forceGlowColor();
        material.forceGlow = true;
        material.forceSightColor = glm::vec4(glm::vec3(glow), glow.a * _sceneGraph.forceSightPulse());
        break;
    }
    case ModelSceneNode::ForceSightStyle::Translucent:
        material.forceSightColor = glm::vec4(0.0f, 0.0f, 0.0f, kForceSightTranslucentAlpha);
        break;
    default:
        break;
    }
}

float MeshSceneNode::effectiveAlpha() const {
    return _alpha * _model.lightingRoot().fadeAlpha();
}

bool MeshSceneNode::hasOverlays() const {
    return _model.lightingRoot().hasBumpedOutShell() && !_modelNode.isSaberMesh() && !_projectedBeam;
}

// The bumped-out shell (upstream #356): the mesh pushed out along its normals
// in the shell texture, over itself. Drawn through the programmed-overlay
// shell pass; the texture's TXI says additive or blended.
void MeshSceneNode::renderBumpedOutShell(IRenderPass &pass) {
    const auto &root = _model.lightingRoot();
    auto &shellTexture = root.bumpedOutShellTexture();
    if (!shellTexture) {
        return;
    }
    Texture &texture = *shellTexture;
    if (!texture.is2D()) {
        return;
    }
    Material material;
    material.type = MaterialType::TransparentModel;
    material.textures.insert({TextureUnits::mainTex, texture});
    material.color = glm::vec4(1.0f);
    bool additive = texture.features().blending == Texture::Blending::Additive;
    material.shell = glm::vec3(root.bumpedOutShellOffset(), 0.0f, additive ? 1.0f : 0.0f);
    material.faceCulling = texture.features().decal ? FaceCullMode::None : FaceCullMode::Back;
    applyForceSight(material);
    drawMesh(pass, material);
}

static constexpr float kProjectedBeamDepth = 20.0f;
static constexpr glm::vec4 kProjectedBeamColor {0.0f, 0.0f, 0.0f, 0.2f};
static constexpr uint16_t kNoAdjacentFace = 0xffff;

void MeshSceneNode::setProjectedBeamTarget(const SceneNode &target) {
    if (!_projectedBeam) {
        _projectedBeam = std::make_unique<ProjectedBeam>();
    }
    _projectedBeam->target = &target;
}

void MeshSceneNode::clearProjectedBeamTarget() {
    if (_projectedBeam) {
        _projectedBeam->target = nullptr;
    }
}

// The beam is the shadow volume of the mesh's silhouette as seen from the
// target: each silhouette edge is extruded away from the target, closed by a
// fan from the node's origin at the near end and a point beyond the target at
// the far end (upstream #356).
void MeshSceneNode::renderProjectedBeam(IRenderPass &pass) {
    auto &beam = *_projectedBeam;
    auto nodeMesh = _modelNode.mesh();
    if (!beam.target || !nodeMesh || !nodeMesh->mesh) {
        return;
    }
    const auto &sourceMesh = *nodeMesh->mesh;
    const auto &sourceFaces = sourceMesh.faces();
    bool deformed = _modelNode.isSkinMesh() && nodeMesh->skin;
    glm::vec3 targetLocal {_absTransformInv * glm::vec4 {beam.target->origin(), 1.0f}};

    beam.sourceVertices.clear();
    if (deformed) {
        auto bones = buildSkinBoneTransforms();
        for (const auto &vertex : sourceMesh.vertices()) {
            glm::vec3 position {0.0f};
            if (!vertex.boneIndices || !vertex.boneWeights) {
                beam.sourceVertices.push_back(vertex.position);
                continue;
            }
            for (int i = 0; i < 4; ++i) {
                int boneIndex = std::clamp(static_cast<int>((*vertex.boneIndices)[i]), 0, static_cast<int>(bones.size()) - 1);
                position += glm::vec3 {bones[boneIndex] * glm::vec4 {vertex.position, 1.0f}} * (*vertex.boneWeights)[i];
            }
            beam.sourceVertices.push_back(position);
        }
    } else {
        for (const auto &vertex : sourceMesh.vertices()) {
            beam.sourceVertices.push_back(vertex.position);
        }
    }
    const auto &sourceVertices = beam.sourceVertices;

    beam.faceSides.clear();
    for (const auto &face : sourceFaces) {
        glm::vec3 normal = face.normal;
        glm::vec3 centroid = face.centroid;
        if (deformed) {
            const glm::vec3 &a = sourceVertices[face.vertices[0]];
            const glm::vec3 &b = sourceVertices[face.vertices[1]];
            const glm::vec3 &c = sourceVertices[face.vertices[2]];
            glm::vec3 n = glm::cross(b - a, c - a);
            normal = glm::length(n) > 0.0f ? glm::normalize(n) : n;
            centroid = (a + b + c) / 3.0f;
        }
        beam.faceSides.push_back(glm::dot(normal, targetLocal - centroid));
    }

    beam.edges.clear();
    beam.usedVertices.assign(sourceVertices.size(), false);
    for (size_t faceIndex = 0; faceIndex < sourceFaces.size(); ++faceIndex) {
        if (beam.faceSides[faceIndex] < 0.0f) {
            continue;
        }
        const auto &face = sourceFaces[faceIndex];
        for (size_t edgeIndex = 0; edgeIndex < face.vertices.size(); ++edgeIndex) {
            uint16_t adjacent = face.adjacentFaces[edgeIndex];
            if (adjacent != kNoAdjacentFace && adjacent < beam.faceSides.size() && beam.faceSides[faceIndex] * beam.faceSides[adjacent] > 0.0f) {
                continue;
            }
            uint16_t from = face.vertices[edgeIndex];
            uint16_t to = face.vertices[(edgeIndex + 1) % face.vertices.size()];
            beam.edges.emplace_back(from, to);
            beam.usedVertices[from] = true;
            beam.usedVertices[to] = true;
        }
    }

    beam.vertices.clear();
    beam.nearBySource.assign(sourceVertices.size(), 0);
    for (size_t i = 0; i < sourceVertices.size(); ++i) {
        if (!beam.usedVertices[i]) {
            continue;
        }
        glm::vec3 away = sourceVertices[i] - targetLocal;
        glm::vec3 direction = glm::length(away) > 0.0f ? glm::normalize(away) : glm::vec3(0.0f, 0.0f, 1.0f);
        beam.nearBySource[i] = static_cast<uint16_t>(beam.vertices.size());
        beam.vertices.push_back(Mesh::VertexBuilder().position(sourceVertices[i]).build());
        beam.vertices.push_back(Mesh::VertexBuilder().position(targetLocal + kProjectedBeamDepth * direction).build());
    }
    auto cap = static_cast<uint16_t>(beam.vertices.size());
    beam.vertices.push_back(Mesh::VertexBuilder().position(glm::vec3 {0.0f}).build());
    auto sink = static_cast<uint16_t>(beam.vertices.size());
    glm::vec3 beyond = glm::length(targetLocal) > 0.0f ? glm::normalize(targetLocal) : glm::vec3(0.0f, 0.0f, 1.0f);
    beam.vertices.push_back(Mesh::VertexBuilder().position(targetLocal - kProjectedBeamDepth * beyond).build());

    // Each edge is a strip of four triangles, consecutive edges wound in turn.
    beam.faces.clear();
    for (size_t edgeIndex = 0; edgeIndex < beam.edges.size(); ++edgeIndex) {
        const auto &[from, to] = beam.edges[edgeIndex];
        uint16_t nearFrom = beam.nearBySource[from];
        uint16_t nearTo = beam.nearBySource[to];
        auto farFrom = static_cast<uint16_t>(nearFrom + 1);
        auto farTo = static_cast<uint16_t>(nearTo + 1);
        std::array<uint16_t, 6> strip;
        if (edgeIndex % 2 == 0) {
            strip = {cap, nearFrom, nearTo, farFrom, farTo, sink};
        } else {
            strip = {sink, farTo, farFrom, nearTo, nearFrom, cap};
        }
        for (size_t i = 0; i < 4; ++i) {
            if (i % 2 == 0) {
                beam.faces.emplace_back(std::array<uint16_t, 3> {strip[i], strip[i + 1], strip[i + 2]});
            } else {
                beam.faces.emplace_back(std::array<uint16_t, 3> {strip[i + 1], strip[i], strip[i + 2]});
            }
        }
    }

    if (!beam.mesh) {
        Mesh::VertexLayout layout;
        layout.stride = 3 * sizeof(float);
        layout.offPosition = 0;
        beam.mesh = std::make_unique<Mesh>(beam.vertices, std::move(layout), beam.faces);
        beam.mesh->init();
    } else {
        beam.mesh->update(beam.vertices, beam.faces);
    }

    pass.drawProjectedBeam(*beam.mesh, _absTransform, _absTransformInv, kProjectedBeamColor);
}

// A main texture of frames is drawn one frame at a time, on the scene's
// texture clock (upstream).
void MeshSceneNode::addMainTexture(Material &material, Texture &texture) const {
    if (texture.is2DArray()) {
        material.textures.insert({TextureUnits::mainTexArray, texture});
        material.mainTexFrame = getCycleFrame(texture, _sceneGraph.textureTime());
    } else {
        material.textures.insert({TextureUnits::mainTex, texture});
    }
}

std::vector<glm::mat4> MeshSceneNode::buildSkinBoneTransforms() const {
    const auto &skin = *_modelNode.mesh()->skin;
    auto bones = std::vector<glm::mat4>(kMaxBones, glm::mat4(1.0f));
    for (size_t i = 0; i < kMaxBones; ++i) {
        if (i >= skin.boneNodeNumber.size()) {
            break;
        }
        uint16_t nodeNumber = skin.boneNodeNumber[i];
        if (nodeNumber == 0xffff) {
            continue;
        }
        auto bone = const_cast<ModelSceneNode &>(_model).getNodeByNumber(nodeNumber);
        if (!bone) {
            continue;
        }
        bones[i] = _modelNode.absoluteTransformInverse(); // convert bone transform in model space to bone transform in this model node space
        bones[i] *= _model.absoluteTransformInverse();    // convert bone transform in world space to bone transform in model space
        bones[i] *= bone->absoluteTransform();
        bones[i] *= skin.boneMatrices[skin.boneSerial[i]]; // extract changes to the bone transform in this model node space
    }
    return bones;
}

void MeshSceneNode::renderOverlays(IRenderPass &pass) {
    auto mesh = _modelNode.mesh();
    if (!mesh || _modelNode.isSaberMesh() || _projectedBeam) {
        return;
    }
    if (_model.lightingRoot().hasBumpedOutShell()) {
        renderBumpedOutShell(pass);
    }
}

void MeshSceneNode::drawMesh(IRenderPass &pass, Material &material) {
    const glm::mat4 &transform = _absTransform;
    const glm::mat4 &transformInv = _absTransformInv;
    auto mesh = _modelNode.mesh();
    if (_modelNode.isSkinMesh()) {
        auto bones = buildSkinBoneTransforms();
        pass.drawSkinned(*mesh->mesh, material, transform, transformInv, std::move(bones));
    } else if (_modelNode.isDanglymesh()) {
        std::vector<glm::vec4> positions;
        positions.reserve(_dangly.vertices.size());
        for (const auto &vertex : _dangly.vertices) {
            positions.emplace_back(vertex.position + glm::mix(vertex.prevDisplacement, vertex.displacement, _dangly.stepFraction), 1.0f);
        }
        pass.drawDangly(*mesh->mesh,
                        material,
                        transform,
                        transformInv,
                        positions);
    } else if (_modelNode.isSaberMesh()) {
        // Upstream #423: the blade sweeps over its last movement. The glow
        // pass's copies (renderAt) draw where they are put, unswept.
        glm::mat4 trailEnd = transform;
        if (!_renderingAt) {
            _saber.drawnTransform = _absTransform;
            trailEnd = saberTrailEnd();
        }
        pass.drawSaber(*mesh->mesh,
                       material,
                       transform,
                       transformInv,
                       trailEnd);
    } else {
        pass.draw(*mesh->mesh, material, transform, transformInv);
    }
}

void MeshSceneNode::applySurfaceDetail(Mesh &mesh, Material &material) {
    auto state = _resourceSvc.textures.surfaceDetail();
    if (!state.enabled || state.strength <= 0.0f) {
        return;
    }
    if (_surfaceMaps.generation != state.generation || _surfaceMaps.diffuse != _nodeTextures.diffuse.get()) {
        _surfaceMaps.generation = state.generation;
        _surfaceMaps.diffuse = _nodeTextures.diffuse.get();
        const auto &name = _nodeTextures.diffuse->name();
        _surfaceMaps.normal = _resourceSvc.textures.getSurfaceMap(name, surfacedetail::MapKind::Normal);
        _surfaceMaps.material = _resourceSvc.textures.getSurfaceMap(name, surfacedetail::MapKind::Material);
    }
    // The game's own bump map wins: such a surface keeps its retail look.
    auto source = surfacedetail::chooseNormalSource(true, _nodeTextures.bumpmap != nullptr, _surfaceMaps.normal != nullptr);
    if (source == surfacedetail::NormalSource::Game) {
        return;
    }
    bool normalMap = source == surfacedetail::NormalSource::Generated && mesh.ensureTangentSpace();
    if (!normalMap && !_surfaceMaps.material) {
        return;
    }
    if (normalMap) {
        material.textures.insert({TextureUnits::normalMap, *_surfaceMaps.normal});
    }
    if (_surfaceMaps.material) {
        material.textures.insert({TextureUnits::materialMap, *_surfaceMaps.material});
    }
    material.surfaceDetail = true;
    material.surfaceStrength = state.strength;
}

// Lightsaber trails: four presentation frames of history.
static constexpr size_t kSaberTrailLength = 4;

void MeshSceneNode::recordTrail(float dt) {
    if (dt <= 0.0f) {
        return; // a frozen frame keeps the trail it had
    }
    if (!_trail.empty() && glm::distance(glm::vec3(_trail.front()[3]), glm::vec3(_absTransform[3])) > 1.0f) {
        _trail.clear(); // a jump, not a swing
    }
    _trail.push_front(_absTransform);
    while (_trail.size() > kSaberTrailLength + 1) {
        _trail.pop_back();
    }
}

void MeshSceneNode::renderAt(IRenderPass &pass, const glm::mat4 &transform, float colorScale, float alpha) {
    glm::mat4 absTransform = _absTransform;
    glm::mat4 absTransformInv = _absTransformInv;
    float previousAlpha = _alpha;
    _absTransform = transform;
    _absTransformInv = glm::inverse(transform);
    _alpha = previousAlpha * alpha;
    _renderColorScale = colorScale;
    _renderingAt = true;
    render(pass);
    _renderingAt = false;
    _absTransform = absTransform;
    _absTransformInv = absTransformInv;
    _alpha = previousAlpha;
    _renderColorScale = 1.0f;
}

void MeshSceneNode::renderBlendedDepth(IRenderPass &pass) {
    Material material;
    material.type = MaterialType::BlendedModelDepth;
    addMainTexture(material, *_nodeTextures.diffuse);
    material.uv = glm::mat3x4(
        glm::vec4(1.0f, 0.0f, 0.0f, 0.0f),
        glm::vec4(0.0f, 1.0f, 0.0f, 0.0f),
        glm::vec4(_uvOffset.x, _uvOffset.y, 0.0f, 0.0f));
    material.color = glm::vec4(1.0f, 1.0f, 1.0f, _alpha * _model.fadeAlpha());
    material.faceCulling = _nodeTextures.diffuse->features().decal ? FaceCullMode::None : FaceCullMode::Back;
    drawMesh(pass, material);
}

void MeshSceneNode::renderShadow(IRenderPass &pass) {
    std::shared_ptr<ModelNode::TriangleMesh> mesh(_modelNode.mesh());
    if (!mesh) {
        return;
    }
    Material material;
    material.type = _sceneGraph.isShadowLightDirectional()
                        ? MaterialType::DirLightShadow
                        : MaterialType::PointLightShadow;
    material.color = glm::vec4(1.0f, 1.0f, 1.0f, _alpha * _model.lightingRoot().fadeAlpha());
    pass.draw(*mesh->mesh, material, _absTransform, _absTransformInv);
}

bool MeshSceneNode::isLightingEnabled() const {
    if (!isLightingEnabledByUsage(_model.usage())) {
        return false;
    }
    // Lighting is disabled when diffuse texture is additive
    if (_nodeTextures.diffuse && _nodeTextures.diffuse->features().blending == Texture::Blending::Additive) {
        return false;
    }
    return true;
}

void MeshSceneNode::setMainTexture(std::shared_ptr<Texture> texture) {
    ModelNodeSceneNode::setMainTexture(texture);
    _nodeTextures.diffuse = std::move(texture);
    refreshAdditionalTextures();
}

void MeshSceneNode::setEnvironmentMap(std::shared_ptr<Texture> texture) {
    ModelNodeSceneNode::setEnvironmentMap(texture);
    _nodeTextures.envmap = std::move(texture);
    // The texture's own TXI envmap keeps precedence over the object's, as it
    // does on a body whose texture is set after its envmap.
    refreshAdditionalTextures();
}

void MeshSceneNode::initDanglyMesh() {
    auto mesh = _modelNode.mesh();
    if (!mesh || !mesh->danglymesh) {
        return;
    }
    _dangly.vertices.reserve(mesh->danglymesh->positions.size());
    for (const auto &position : mesh->danglymesh->positions) {
        DanglyVertex vertex;
        vertex.position = position;
        _dangly.vertices.push_back(std::move(vertex));
    }
}

} // namespace scene

} // namespace reone
