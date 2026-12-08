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

#include "reone/game/types.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/camera/orthographic.h"
#include "reone/graphics/camera/perspective.h"
#include "reone/graphics/format/bwmreader.h"
#include "reone/graphics/lipanimation.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/options.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/scene/animeventlistener.h"
#include "reone/scene/collision.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/modelnode.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/system/stream/memoryinput.h"

#include "../fixtures/audio.h"
#include "../fixtures/graphics.h"
#include "../fixtures/resource.h"
#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

using testing::_;
using testing::ReturnRef;

class MockUser : public IUser {
public:
    ~MockUser() {}
};

TEST(SceneInitializer, defaults_to_orthographic_projection_and_default_depth) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();

    gui::SceneInitializer(*scene)
        .aspect(2.5f)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .invoke();

    auto maybeCameraNode = scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = maybeCameraNode->get().camera();
    ASSERT_TRUE(camera);
    EXPECT_EQ(CameraType::Orthographic, camera->type());
    EXPECT_FLOAT_EQ(kDefaultClipPlaneNear, camera->zNear());
    EXPECT_FLOAT_EQ(kDefaultClipPlaneFar, camera->zFar());
}

TEST(SceneInitializer, perspective_uses_requested_fov_aspect_and_depth) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    constexpr float kVerticalFov = glm::radians(35.0f);

    gui::SceneInitializer(*scene)
        .aspect(2.5f)
        .depth(0.1f, 10000.0f)
        .perspective(kVerticalFov)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .invoke();

    auto maybeCameraNode = scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = std::dynamic_pointer_cast<PerspectiveCamera>(maybeCameraNode->get().camera());
    ASSERT_TRUE(camera);
    EXPECT_FLOAT_EQ(kVerticalFov, camera->fovy());
    EXPECT_FLOAT_EQ(2.5f, camera->aspect());
    EXPECT_FLOAT_EQ(0.1f, camera->zNear());
    EXPECT_FLOAT_EQ(10000.0f, camera->zFar());
}

TEST(SceneInitializer, camera_tracks_authored_model_hook_after_initialization) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto cameraHook = std::make_shared<ModelNode>(1, "camerahook", glm::vec3(3.0f, 4.0f, 5.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(cameraHook);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    std::shared_ptr<ModelSceneNode> sceneModel;

    gui::SceneInitializer(*scene)
        .modelSupplier([&model, &sceneModel](ISceneGraph &graph) {
            sceneModel = graph.newModel(model, ModelUsage::GUI);
            return sceneModel;
        })
        .cameraFromModelNode("camerahook")
        .invoke();

    auto maybeCameraNode = scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = maybeCameraNode->get().camera();
    ASSERT_TRUE(camera);
    EXPECT_LT(glm::length(camera->position() - glm::vec3(3.0f, 4.0f, 5.0f)), 1e-5f);

    auto hookNode = sceneModel->getNodeByName("camerahook");
    ASSERT_TRUE(hookNode);
    hookNode->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(6.0f, 7.0f, 8.0f)));
    EXPECT_LT(glm::length(camera->position() - glm::vec3(6.0f, 7.0f, 8.0f)), 1e-5f);
}

TEST(SceneInitializer, static_camera_hook_preserves_local_camera_transform) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto cameraHook = std::make_shared<ModelNode>(1, "camerahook", glm::vec3(3.0f, 4.0f, 5.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(cameraHook);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();

    gui::SceneInitializer(*scene)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .cameraFromModelNode("camerahook")
        .cameraTransform(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f)))
        .invoke();

    auto maybeCameraNode = scene->camera();
    ASSERT_TRUE(maybeCameraNode);
    auto camera = maybeCameraNode->get().camera();
    ASSERT_TRUE(camera);
    EXPECT_LT(glm::length(camera->position() - glm::vec3(4.0f, 6.0f, 8.0f)), 1e-5f);
}

TEST(ModelSceneNode, should_build_from_model) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto mesh = std::make_shared<ModelNode::TriangleMesh>();
    auto meshNode = std::make_shared<ModelNode>(1, "mesh_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    meshNode->setMesh(mesh);
    rootNode->addChild(meshNode);

    auto light = std::make_shared<ModelNode::Light>();
    auto lightNode = std::make_shared<ModelNode>(2, "light_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    lightNode->setLight(light);
    rootNode->addChild(lightNode);

    auto emitter = std::make_shared<ModelNode::Emitter>();
    auto emitterNode = std::make_shared<ModelNode>(3, "emitter_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    emitterNode->setEmitter(emitter);
    rootNode->addChild(emitterNode);

    auto model = std::make_shared<Model>("some_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();

    // then
    EXPECT_EQ(1ll, modelSceneNode->children().size());

    auto rootNodeSceneNode = modelSceneNode->getNodeByName("root_node");
    EXPECT_TRUE(static_cast<bool>(rootNodeSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Dummy), static_cast<int>(rootNodeSceneNode->type()));

    EXPECT_EQ(3ll, rootNodeSceneNode->children().size());

    auto meshSceneNode = modelSceneNode->getNodeByName("mesh_node");
    EXPECT_TRUE(static_cast<bool>(meshSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Mesh), static_cast<int>(meshSceneNode->type()));

    auto lightSceneNode = modelSceneNode->getNodeByName("light_node");
    EXPECT_TRUE(static_cast<bool>(lightSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Light), static_cast<int>(lightSceneNode->type()));

    auto emitterSceneNode = modelSceneNode->getNodeByName("emitter_node");
    EXPECT_TRUE(static_cast<bool>(emitterSceneNode));
    EXPECT_EQ(static_cast<int>(SceneNodeType::Emitter), static_cast<int>(emitterSceneNode->type()));
}

namespace {

// A model carrying several zero-length animations on disjoint nodes, which is
// the shape of the shipped minigame HUD: one heading pose plus a contact loop
// per fighter, all needing to run at once.
struct OverlayModelFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelNode> rootNode;
    std::vector<std::shared_ptr<Animation>> animations;
    std::shared_ptr<Model> model;
    std::shared_ptr<ModelSceneNode> node;

    explicit OverlayModelFixture(const std::vector<std::string> &names) {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt,
                                             graphicsModule.services(),
                                             audioModule.services(),
                                             resourceModule.services());
        rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f),
                                               glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        for (const auto &name : names) {
            auto animRoot = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f),
                                                        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
            animations.push_back(std::make_shared<Animation>(
                name, 0.0f, 0.0f, "", animRoot, std::vector<Animation::Event>()));
        }
        model = std::make_shared<Model>("hud_model", 0, rootNode, animations, "", 1.0f);
        node = std::make_shared<ModelSceneNode>(model, ModelUsage::Placeable, *scene,
                                                graphicsModule.services(),
                                                audioModule.services(),
                                                resourceModule.services());
        node->init();
    }

    void overlay(const std::string &name) {
        node->playAnimation(name, nullptr,
                            AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    }
};

} // namespace

TEST(ModelSceneNode, overlay_animations_on_disjoint_nodes_run_together) {
    OverlayModelFixture fixture({"contact01", "contact02", "heading000"});

    fixture.overlay("contact01");
    fixture.overlay("contact02");
    fixture.overlay("heading000");

    EXPECT_EQ(fixture.node->animationChannelCount(), 3u);
    EXPECT_TRUE(fixture.node->isAnimationPlaying("contact01"));
    EXPECT_TRUE(fixture.node->isAnimationPlaying("heading000"));
}

TEST(ModelSceneNode, removing_one_overlay_leaves_the_others_running) {
    OverlayModelFixture fixture({"contact01", "contact02", "heading000"});
    fixture.overlay("contact01");
    fixture.overlay("contact02");
    fixture.overlay("heading000");

    EXPECT_TRUE(fixture.node->removeAnimation("contact01"));

    EXPECT_EQ(fixture.node->animationChannelCount(), 2u);
    EXPECT_FALSE(fixture.node->isAnimationPlaying("contact01"));
    EXPECT_TRUE(fixture.node->isAnimationPlaying("contact02"));
    EXPECT_TRUE(fixture.node->isAnimationPlaying("heading000"));
}

TEST(ModelSceneNode, removing_an_animation_that_is_not_playing_is_harmless) {
    OverlayModelFixture fixture({"contact01", "heading000"});
    fixture.overlay("contact01");

    EXPECT_FALSE(fixture.node->removeAnimation("heading000"));
    EXPECT_FALSE(fixture.node->removeAnimation("no_such_animation"));

    EXPECT_EQ(fixture.node->animationChannelCount(), 1u);
    EXPECT_TRUE(fixture.node->isAnimationPlaying("contact01"));
}

TEST(ModelSceneNode, repeated_removal_is_idempotent) {
    OverlayModelFixture fixture({"contact01"});
    fixture.overlay("contact01");

    EXPECT_TRUE(fixture.node->removeAnimation("contact01"));
    EXPECT_FALSE(fixture.node->removeAnimation("contact01"));
    EXPECT_FALSE(fixture.node->removeAnimation("contact01"));

    EXPECT_EQ(fixture.node->animationChannelCount(), 0u);
}

TEST(ModelSceneNode, replacing_a_pose_keeps_the_channel_count_bounded) {
    // Swapping one zero-length heading pose for the next, as the turret does
    // every time its yaw crosses a whole degree, must not accumulate channels.
    std::vector<std::string> names {"contact01"};
    for (int i = 0; i < 8; ++i) {
        names.push_back(str(boost::format("heading%03d") % i));
    }
    OverlayModelFixture fixture(names);
    fixture.overlay("contact01");

    std::string previous;
    for (int i = 0; i < 8; ++i) {
        std::string next = str(boost::format("heading%03d") % i);
        if (!previous.empty()) {
            fixture.node->removeAnimation(previous);
        }
        fixture.overlay(next);
        previous = next;
        EXPECT_EQ(fixture.node->animationChannelCount(), 2u) << "after " << next;
    }

    EXPECT_TRUE(fixture.node->isAnimationPlaying("contact01"));
    EXPECT_TRUE(fixture.node->isAnimationPlaying("heading007"));
}

TEST(ModelSceneNode, should_play_single_fire_forget_animation) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);

    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::fireForget));
    modelSceneNode->update(1.25f);

    // then
    auto &channels = modelSceneNode->animationChannels();
    EXPECT_EQ(1ll, channels.size());
    EXPECT_EQ(1.0f, channels[0].time);
    EXPECT_TRUE(channels[0].finished);
    auto rootSceneNode = modelSceneNode->getNodeByName("root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(1.0f, rootPosition.x, 1e-5);
    EXPECT_NEAR(2.0f, rootPosition.y, 1e-5);
    EXPECT_NEAR(3.0f, rootPosition.z, 1e-5);
}


TEST(ModelSceneNode, should_retarget_external_animation_root_to_live_model_root) {
    // given: retail stunt animations carry placement on a proxy model root,
    // while the live participant uses its appearance model's root name.
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto liveRoot = std::make_shared<ModelNode>(
        0, "pmbbs", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto proxyRoot = std::make_shared<ModelNode>(
        0, "m12aa_c01_char01", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    proxyRoot->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    proxyRoot->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(4.0f, 5.0f, 6.0f));

    auto external = std::make_shared<Animation>(
        "cut003w", 1.0f, 0.0f, "", proxyRoot,
        std::vector<Animation::Event>());
    auto model = std::make_shared<Model>(
        "pmbbs", 0, liveRoot,
        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when: a clip of another model carries that model's scale
    modelSceneNode->init();
    auto properties = AnimationProperties::fromFlags(AnimationFlags::external);
    properties.scale = 1.0f;
    modelSceneNode->playAnimation(*external, nullptr, properties);
    modelSceneNode->update(1.0f);

    // then
    auto rootSceneNode = modelSceneNode->getNodeByName("pmbbs");
    ASSERT_TRUE(static_cast<bool>(rootSceneNode));
    const auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(4.0f, rootPosition.x, 1e-5);
    EXPECT_NEAR(5.0f, rootPosition.y, 1e-5);
    EXPECT_NEAR(6.0f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_animate_whole_model_when_animation_root_names_a_missing_node) {
    // given: TSL's planet_04 was copied from planet_03: its animations are
    // still rooted at planet_03, a node planet_04 does not contain, and their
    // node tree, copied with them, is still named after it.
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(
        0, "planet_04", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(
        0, "planet_03", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("zoomin", 1.0f, 0.0f, "planet_03", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("planet_04", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Placeable,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("zoomin", nullptr, AnimationProperties());
    modelSceneNode->update(0.5f);

    // then
    auto rootSceneNode = modelSceneNode->getNodeByName("planet_04");
    ASSERT_TRUE(static_cast<bool>(rootSceneNode));
    const auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(0.5f, rootPosition.x, 1e-5);
    EXPECT_NEAR(1.0f, rootPosition.y, 1e-5);
    EXPECT_NEAR(1.5f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_animate_only_the_branch_an_animation_tree_holds) {
    // given: an animation rooted at "arm" holds, as a made animation does,
    // only the branch from the root down to "arm" and below it, with tracks
    // on "arm" and its child "hand"; the model also has a "leg".
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto makeNode = [](uint16_t number, const std::string &name, bool animated, ModelNode *parent) {
        auto node = std::make_shared<ModelNode>(
            number, name, glm::vec3(0.0f),
            glm::quat(1.0f, 0.0f, 0.0f, 0.0f), animated, parent);
        if (parent) {
            parent->addChild(node);
        }
        return node;
    };
    auto addPositionTrack = [](ModelNode &node, glm::vec3 end) {
        node.vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        node.vectorTracks()[ControllerTypes::position].add(1.0f, end);
    };

    auto rootNode = makeNode(0, "root_node", true, nullptr);
    auto arm = makeNode(1, "arm", true, rootNode.get());
    makeNode(2, "hand", true, arm.get());
    makeNode(3, "leg", true, rootNode.get());

    auto animRootNode = makeNode(0, "root_node", false, nullptr);
    auto animArm = makeNode(1, "arm", false, animRootNode.get());
    auto animHand = makeNode(2, "hand", false, animArm.get());
    addPositionTrack(*animArm, glm::vec3(1.0f, 2.0f, 3.0f));
    addPositionTrack(*animHand, glm::vec3(4.0f, 5.0f, 6.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("wave", 1.0f, 0.0f, "arm", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("wave", nullptr, AnimationProperties());
    modelSceneNode->update(1.0f);

    // then
    auto armSceneNode = modelSceneNode->getNodeByName("arm");
    auto handSceneNode = modelSceneNode->getNodeByName("hand");
    auto legSceneNode = modelSceneNode->getNodeByName("leg");
    ASSERT_TRUE(static_cast<bool>(armSceneNode));
    ASSERT_TRUE(static_cast<bool>(handSceneNode));
    ASSERT_TRUE(static_cast<bool>(legSceneNode));
    EXPECT_NEAR(1.0f, armSceneNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(2.0f, armSceneNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(3.0f, armSceneNode->localTransform()[3].z, 1e-5);
    EXPECT_NEAR(4.0f, handSceneNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(5.0f, handSceneNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(6.0f, handSceneNode->localTransform()[3].z, 1e-5);
    EXPECT_NEAR(0.0f, legSceneNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(0.0f, legSceneNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(0.0f, legSceneNode->localTransform()[3].z, 1e-5);
}

TEST(ModelSceneNode, should_not_animate_nodes_above_the_models_animation_root) {
    // given: a model whose animation root is its "body", below its root; the
    // animation carries tracks on both.
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto makeNode = [](uint16_t number, const std::string &name, bool animated, ModelNode *parent) {
        auto node = std::make_shared<ModelNode>(
            number, name, glm::vec3(0.0f),
            glm::quat(1.0f, 0.0f, 0.0f, 0.0f), animated, parent);
        if (parent) {
            parent->addChild(node);
        }
        return node;
    };
    auto addPositionTrack = [](ModelNode &node, glm::vec3 end) {
        node.vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        node.vectorTracks()[ControllerTypes::position].add(1.0f, end);
    };

    auto rootNode = makeNode(0, "root_node", false, nullptr);
    makeNode(1, "body", true, rootNode.get());

    auto animRootNode = makeNode(0, "root_node", false, nullptr);
    auto animBody = makeNode(1, "body", false, animRootNode.get());
    addPositionTrack(*animRootNode, glm::vec3(7.0f, 8.0f, 9.0f));
    addPositionTrack(*animBody, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("move", 1.0f, 0.0f, "", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("move", nullptr, AnimationProperties());
    modelSceneNode->update(1.0f);

    // then
    auto rootSceneNode = modelSceneNode->getNodeByName("root_node");
    auto bodySceneNode = modelSceneNode->getNodeByName("body");
    ASSERT_TRUE(static_cast<bool>(rootSceneNode));
    ASSERT_TRUE(static_cast<bool>(bodySceneNode));
    EXPECT_NEAR(0.0f, rootSceneNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(0.0f, rootSceneNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(0.0f, rootSceneNode->localTransform()[3].z, 1e-5);
    EXPECT_NEAR(1.0f, bodySceneNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(2.0f, bodySceneNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(3.0f, bodySceneNode->localTransform()[3].z, 1e-5);
}

TEST(ModelSceneNode, should_apply_external_stunt_tracks_to_an_attached_appearance_head) {
    // given: Game 5's cut003w proxy has no local clip on pmhb05, but carries
    // matching facial nodes whose tracks close the player's eyes.
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>(
        "test", pipelineFactory, graphicsOpt,
        graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto bodyRoot = std::make_shared<ModelNode>(
        0, "pmbbs", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto headHook = std::make_shared<ModelNode>(
        1, "headhook", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, bodyRoot.get());
    bodyRoot->addChild(headHook);
    auto accessoryHook = std::make_shared<ModelNode>(
        2, "accessoryhook", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, bodyRoot.get());
    bodyRoot->addChild(accessoryHook);

    // A head animates from its neck down, not at its root.
    auto headRoot = std::make_shared<ModelNode>(
        0, "pmhb05", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto eyelid = std::make_shared<ModelNode>(
        1, "eyeLid", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, headRoot.get());
    headRoot->addChild(eyelid);

    auto proxyRoot = std::make_shared<ModelNode>(
        0, "m12aa_c01_char01", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    proxyRoot->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(4.0f, 5.0f, 6.0f));
    auto proxyEyelid = std::make_shared<ModelNode>(
        1, "eyeLid", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, proxyRoot.get());
    proxyEyelid->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(0.0f, 0.0f, -0.25f));
    proxyRoot->addChild(proxyEyelid);

    auto external = std::make_shared<Animation>(
        "cut003w", 1.0f, 0.0f, "", proxyRoot,
        std::vector<Animation::Event>());
    auto bodyModel = std::make_shared<Model>(
        "pmbbs", 0, bodyRoot,
        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto headModel = std::make_shared<Model>(
        "pmhb05", 0, headRoot,
        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto accessoryRoot = std::make_shared<ModelNode>(
        0, "unrelated_root", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto accessoryAnimRoot = std::make_shared<ModelNode>(
        0, "unrelated_root", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto accessoryOverlay = std::make_shared<Animation>(
        "local_overlay", 1.0f, 0.0f, "", accessoryAnimRoot,
        std::vector<Animation::Event>());
    auto accessoryModel = std::make_shared<Model>(
        "unrelated_creature_attachment", 0, accessoryRoot,
        std::vector<std::shared_ptr<Animation>> {accessoryOverlay}, "", 1.0f);
    auto body = std::make_shared<ModelSceneNode>(
        bodyModel, ModelUsage::Creature, *scene,
        graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto head = std::make_shared<ModelSceneNode>(
        headModel, ModelUsage::Creature, *scene,
        graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto accessory = std::make_shared<ModelSceneNode>(
        accessoryModel, ModelUsage::Creature, *scene,
        graphicsModule.services(), audioModule.services(), resourceModule.services());

    // when
    body->init();
    head->init();
    accessory->init();
    body->attach("headhook", *head);
    body->attach("accessoryhook", *accessory);
    accessory->playAnimation(
        "local_overlay", nullptr,
        AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    // A clip of another model carries that model's scale.
    auto properties = AnimationProperties::fromFlags(AnimationFlags::propagate | AnimationFlags::external);
    properties.scale = 1.0f;
    body->playAnimation(*external, nullptr, properties);
    body->update(1.0f);

    // then
    auto bodyRootNode = body->getNodeByName("pmbbs");
    auto headRootNode = head->getNodeByName("pmhb05");
    auto eyelidNode = head->getNodeByName("eyeLid");
    ASSERT_TRUE(static_cast<bool>(bodyRootNode));
    ASSERT_TRUE(static_cast<bool>(headRootNode));
    ASSERT_TRUE(static_cast<bool>(eyelidNode));
    EXPECT_NEAR(4.0f, bodyRootNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(5.0f, bodyRootNode->localTransform()[3].y, 1e-5);
    EXPECT_NEAR(6.0f, bodyRootNode->localTransform()[3].z, 1e-5);
    EXPECT_NEAR(0.0f, headRootNode->localTransform()[3].x, 1e-5);
    EXPECT_NEAR(-0.25f, eyelidNode->localTransform()[3].z, 1e-5);
    EXPECT_EQ("local_overlay", accessory->activeAnimationName());
    EXPECT_EQ(1u, accessory->animationChannels().size());
}

namespace {

// A model with one second-long animation moving its root, and a second model
// of the same build to attach to it.
struct LoopingModelFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelSceneNode> body;
    std::shared_ptr<ModelSceneNode> head;

    LoopingModelFixture() {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
        body = newModel("some_body", true);
        head = newModel("some_head", false);
    }

    std::shared_ptr<ModelSceneNode> newModel(const std::string &name, bool hook) {
        auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        if (hook) {
            rootNode->addChild(std::make_shared<ModelNode>(1, "headhook", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get()));
        }
        auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
        animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));
        auto animations = std::vector<std::shared_ptr<Animation>> {
            std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};
        auto model = std::make_shared<Model>(name, 0, rootNode, animations, "", 1.0f);
        auto node = std::make_shared<ModelSceneNode>(model, ModelUsage::Creature, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
        node->init();
        return node;
    }
};

} // namespace

TEST(ModelSceneNode, an_ended_loop_plays_to_its_end_and_holds_there_on_attachments_too) {
    LoopingModelFixture fixture;
    fixture.body->attach("headhook", *fixture.head);
    fixture.body->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate));
    fixture.body->update(0.25f);

    fixture.body->endAnimationLoop("Some_Animation");
    for (auto *node : {fixture.body.get(), fixture.head.get()}) {
        auto &channels = node->animationChannels();
        ASSERT_EQ(1ll, channels.size());
        EXPECT_FALSE(channels[0].properties.flags & AnimationFlags::loop);
        EXPECT_TRUE(channels[0].properties.flags & AnimationFlags::hold);
    }

    // Past the end of the round it was in, the animation stops at its end
    // rather than starting another.
    fixture.body->update(1.0f);
    for (auto *node : {fixture.body.get(), fixture.head.get()}) {
        auto &channels = node->animationChannels();
        ASSERT_EQ(1ll, channels.size());
        EXPECT_NEAR(1.0f, channels[0].time, 1e-5);
        EXPECT_TRUE(channels[0].finished);
    }
}

TEST(ModelSceneNode, a_finished_blended_animation_that_holds_is_kept) {
    LoopingModelFixture fixture;
    fixture.body->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::blend | AnimationFlags::hold));
    fixture.body->update(2.0f);
    fixture.body->update(0.1f);

    auto &channels = fixture.body->animationChannels();
    ASSERT_EQ(1ll, channels.size());
    EXPECT_TRUE(channels[0].finished);
    EXPECT_NEAR(1.0f, channels[0].time, 1e-5);
}

TEST(ModelSceneNode, a_finished_blended_animation_that_does_not_hold_is_let_go) {
    LoopingModelFixture fixture;
    fixture.body->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::blend));
    fixture.body->update(2.0f);
    fixture.body->update(0.1f);

    // The model has no default animation to fall back on.
    EXPECT_TRUE(fixture.body->animationChannels().empty());
}

TEST(SceneInitializer, turns_the_room_half_round_about_the_up_axis) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto model = std::make_shared<Model>("gui_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    auto roomRootNode = std::make_shared<ModelNode>(0, "room_root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto roomModel = std::make_shared<Model>("gui_room", 0, roomRootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    roomModel->init();
    auto room = scene->newModel(roomModel, ModelUsage::Room);

    gui::SceneInitializer(*scene)
        .room(room)
        .modelSupplier([&model](ISceneGraph &graph) {
            return graph.newModel(model, ModelUsage::GUI);
        })
        .invoke();

    // A half turn about Z takes +X to -X and +Y to -Y and leaves Z as it is.
    const glm::mat4 &transform = room->localTransform();
    const glm::vec3 x = transform * glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    const glm::vec3 y = transform * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
    const glm::vec3 z = transform * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
    EXPECT_NEAR(-1.0f, x.x, 1e-5);
    EXPECT_NEAR(0.0f, x.y, 1e-5);
    EXPECT_NEAR(0.0f, y.x, 1e-5);
    EXPECT_NEAR(-1.0f, y.y, 1e-5);
    EXPECT_NEAR(1.0f, z.z, 1e-5);
    EXPECT_NEAR(0.0f, glm::length(glm::vec3(transform[3])), 1e-5);
}

TEST(ModelSceneNode, a_loop_started_past_its_length_starts_that_far_round_it) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));
    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};
    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());
    modelSceneNode->init();

    // A loop asked to start two and a half lengths in starts half way round.
    auto properties = AnimationProperties::fromFlags(AnimationFlags::loop);
    properties.startTime = 2.5f;
    modelSceneNode->playAnimation("some_animation", nullptr, properties);

    auto &channels = modelSceneNode->animationChannels();
    ASSERT_EQ(1ll, channels.size());
    EXPECT_NEAR(0.5f, channels[0].time, 1e-5);
    EXPECT_FALSE(channels[0].finished);
}

TEST(ModelSceneNode, should_play_single_looping_animation) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    modelSceneNode->update(1.25f);

    // then: the loop carries the time it ran over into its next round
    auto &channels = modelSceneNode->animationChannels();
    EXPECT_EQ(1ll, channels.size());
    EXPECT_NEAR(0.25f, channels[0].time, 1e-5);
    EXPECT_TRUE(!channels[0].finished);
    auto rootSceneNode = modelSceneNode->getNodeByName("root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(0.25f, rootPosition.x, 1e-5);
    EXPECT_NEAR(0.5f, rootPosition.y, 1e-5);
    EXPECT_NEAR(0.75f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_compose_world_transforms_of_animated_chain_and_attachment) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>(
        "test", pipelineFactory, graphicsOpt,
        graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto root = std::make_shared<ModelNode>(
        0, "root", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto spine = std::make_shared<ModelNode>(
        1, "spine", glm::vec3(0.0f, 0.0f, 1.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
    root->addChild(spine);
    auto hook = std::make_shared<ModelNode>(
        2, "hook", glm::vec3(0.0f, 1.0f, 0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, spine.get());
    spine->addChild(hook);

    // Both the root and a node beneath it move, so the hook's world position
    // depends on two animated ancestors.
    auto animRoot = std::make_shared<ModelNode>(
        0, "root", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRoot->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(2.0f, 0.0f, 0.0f));
    auto animSpine = std::make_shared<ModelNode>(
        1, "spine", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, animRoot.get());
    animSpine->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f, 0.0f, 3.0f));
    animSpine->quaternionTracks()[ControllerTypes::orientation].add(
        0.0f, glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)));
    animRoot->addChild(animSpine);
    auto animation = std::make_shared<Animation>(
        "pose", 1.0f, 0.0f, "root", animRoot, std::vector<Animation::Event>());

    auto bodyModel = std::make_shared<Model>(
        "body", 0, root,
        std::vector<std::shared_ptr<Animation>> {animation}, "", 1.0f);
    auto propRoot = std::make_shared<ModelNode>(
        0, "prop", glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto propModel = std::make_shared<Model>(
        "prop", 0, propRoot,
        std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto body = std::make_shared<ModelSceneNode>(
        bodyModel, ModelUsage::Creature, *scene,
        graphicsModule.services(), audioModule.services(), resourceModule.services());
    auto prop = std::make_shared<ModelSceneNode>(
        propModel, ModelUsage::Creature, *scene,
        graphicsModule.services(), audioModule.services(), resourceModule.services());

    // when
    body->init();
    prop->init();
    body->attach("hook", *prop);
    body->setLocalTransform(glm::translate(glm::vec3(10.0f, 0.0f, 0.0f)));
    body->playAnimation("pose", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    body->update(0.5f);

    // then
    auto rootNode = body->getNodeByName("root");
    auto spineNode = body->getNodeByName("spine");
    auto hookNode = body->getNodeByName("hook");
    ASSERT_TRUE(static_cast<bool>(rootNode));
    ASSERT_TRUE(static_cast<bool>(spineNode));
    ASSERT_TRUE(static_cast<bool>(hookNode));
    for (const SceneNode *node : std::initializer_list<const SceneNode *> {rootNode, spineNode, hookNode, prop.get()}) {
        const glm::mat4 expected = node->parent()->absoluteTransform() * node->localTransform();
        for (int column = 0; column < 4; ++column) {
            for (int row = 0; row < 4; ++row) {
                EXPECT_NEAR(expected[column][row], node->absoluteTransform()[column][row], 1e-5);
            }
        }
    }
    // Animated positions add to the rest position, so the spine sits at
    // z = 1 + 3. It turns a quarter about Z, so the hook's offset along +Y
    // lands along -X: (10 + 2 - 1, 0, 4).
    const glm::vec3 propOrigin {prop->absoluteTransform()[3]};
    EXPECT_NEAR(11.0f, propOrigin.x, 1e-5);
    EXPECT_NEAR(0.0f, propOrigin.y, 1e-5);
    EXPECT_NEAR(4.0f, propOrigin.z, 1e-5);
}

TEST(ModelSceneNode, should_restart_a_completed_queued_animation_explicitly) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(4.0f, 0.0f, 0.0f));
    auto animation = std::make_shared<Animation>("presentation", 1.0f, 0.0f, "root_node", animRootNode, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("animated_model", 0, rootNode, std::vector<std::shared_ptr<Animation>> {animation}, "", 1.0f);
    model->init();

    auto modelSceneNode = scene->newModel(model, ModelUsage::GUI);
    modelSceneNode->init();
    modelSceneNode->playAnimation("presentation");
    modelSceneNode->update(1.0f);
    ASSERT_TRUE(modelSceneNode->isAnimationFinished());

    modelSceneNode->playAnimation("presentation");
    ASSERT_TRUE(modelSceneNode->isAnimationFinished());
    ASSERT_FLOAT_EQ(1.0f, modelSceneNode->animationChannels().front().time);

    ASSERT_TRUE(modelSceneNode->restartAnimation("presentation"));
    ASSERT_FALSE(modelSceneNode->isAnimationFinished());
    ASSERT_FLOAT_EQ(0.0f, modelSceneNode->animationChannels().front().time);
    ASSERT_TRUE(modelSceneNode->animationChannels().front().stateByNodeNumber.empty());

    modelSceneNode->update(0.25f);
    EXPECT_FALSE(modelSceneNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(0.25f, modelSceneNode->animationChannels().front().time);
    EXPECT_NEAR(1.0f, modelSceneNode->getNodeByName("root_node")->localTransform()[3].x, 1e-5);
}

TEST(ModelSceneNode, should_not_restart_an_animation_that_is_not_queued) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto queued = std::make_shared<Animation>("queued", 1.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto notQueued = std::make_shared<Animation>("not_queued", 1.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("animated_model", 0, rootNode, std::vector<std::shared_ptr<Animation>> {queued, notQueued}, "", 1.0f);
    model->init();

    auto modelSceneNode = scene->newModel(model, ModelUsage::GUI);
    modelSceneNode->init();
    modelSceneNode->playAnimation("queued");
    modelSceneNode->update(0.25f);

    ASSERT_FALSE(modelSceneNode->restartAnimation("not_queued"));
    ASSERT_EQ(1, modelSceneNode->animationChannels().size());
    EXPECT_EQ(queued.get(), modelSceneNode->animationChannels().front().anim);
    EXPECT_FLOAT_EQ(0.25f, modelSceneNode->animationChannels().front().time);
}

TEST(ModelSceneNode, should_restart_only_the_requested_overlay_channel) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto first = std::make_shared<Animation>("first", 2.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto second = std::make_shared<Animation>("second", 2.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("animated_model", 0, rootNode, std::vector<std::shared_ptr<Animation>> {first, second}, "", 1.0f);
    model->init();

    auto modelSceneNode = scene->newModel(model, ModelUsage::GUI);
    modelSceneNode->init();
    auto overlay = AnimationProperties::fromFlags(AnimationFlags::loopOverlay);
    modelSceneNode->playAnimation("first", nullptr, overlay);
    modelSceneNode->playAnimation("second", nullptr, overlay);
    modelSceneNode->update(0.5f);

    ASSERT_TRUE(modelSceneNode->restartAnimation("first"));
    ASSERT_EQ(2, modelSceneNode->animationChannels().size());
    EXPECT_EQ(second.get(), modelSceneNode->animationChannels()[0].anim);
    EXPECT_FLOAT_EQ(0.5f, modelSceneNode->animationChannels()[0].time);
    EXPECT_EQ(first.get(), modelSceneNode->animationChannels()[1].anim);
    EXPECT_FLOAT_EQ(0.0f, modelSceneNode->animationChannels()[1].time);
}

TEST(ModelSceneNode, should_play_two_overlayed_animations) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto dummyNode = std::make_shared<ModelNode>(1, "dummy_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(dummyNode);

    auto anim1RootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    anim1RootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    anim1RootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto anim2RootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto anim2DummyNode = std::make_shared<ModelNode>(1, "dummy_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, anim2RootNode.get());
    anim2DummyNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    anim2DummyNode->vectorTracks()[ControllerTypes::position].add(2.0f, glm::vec3(4.0f, 5.0f, 6.0f));
    anim2RootNode->addChild(anim2DummyNode);

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("animation1", 1.0f, 0.5f, "root_node", anim1RootNode, std::vector<Animation::Event>()),
        std::make_shared<Animation>("animation2", 2.0f, 0.5f, "root_node", anim2RootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("animation1", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    modelSceneNode->playAnimation("animation2", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    modelSceneNode->update(1.25f);

    // then: the one-second loop carries the time it ran over into its next round
    auto &channels = modelSceneNode->animationChannels();
    EXPECT_EQ(2ll, channels.size());
    EXPECT_NEAR(1.25f, channels[0].time, 1e-5);
    EXPECT_NEAR(0.25f, channels[1].time, 1e-5);
    EXPECT_TRUE(!channels[0].finished);
    EXPECT_TRUE(!channels[1].finished);
    auto rootSceneNode = modelSceneNode->getNodeByName("root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(0.25f, rootPosition.x, 1e-5);
    EXPECT_NEAR(0.5f, rootPosition.y, 1e-5);
    EXPECT_NEAR(0.75f, rootPosition.z, 1e-5);
    auto dummySceneNode = modelSceneNode->getNodeByName("dummy_node");
    EXPECT_TRUE(static_cast<bool>(dummySceneNode));
    auto &dummyPosition = dummySceneNode->localTransform()[3];
    EXPECT_NEAR(2.5f, dummyPosition.x, 1e-5);
    EXPECT_NEAR(3.125f, dummyPosition.y, 1e-5);
    EXPECT_NEAR(3.75f, dummyPosition.z, 1e-5);
}

TEST(ModelSceneNode, hould_transition_between_two_animations) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto anim1RootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    anim1RootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    anim1RootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto anim2RootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    anim2RootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    anim2RootNode->vectorTracks()[ControllerTypes::position].add(2.0f, glm::vec3(4.0f, 5.0f, 6.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("animation1", 1.0f, 0.5f, "root_node", anim1RootNode, std::vector<Animation::Event>()),
        std::make_shared<Animation>("animation2", 2.0f, 0.5f, "root_node", anim2RootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("animation1", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    modelSceneNode->playAnimation("animation2", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    modelSceneNode->update(1.25f);

    // then
    auto &channels = modelSceneNode->animationChannels();
    EXPECT_EQ(2ll, channels.size());
    EXPECT_NEAR(1.25f, channels[0].time, 1e-5);
    EXPECT_NEAR(0.0f, channels[1].time, 1e-5);
    EXPECT_TRUE(!channels[0].finished);
    EXPECT_TRUE(!channels[1].finished);
    auto rootSceneNode = modelSceneNode->getNodeByName("root_node");
    EXPECT_TRUE(static_cast<bool>(rootSceneNode));
    auto &rootPosition = rootSceneNode->localTransform()[3];
    EXPECT_NEAR(2.5f, rootPosition.x, 1e-5);
    EXPECT_NEAR(3.125f, rootPosition.y, 1e-5);
    EXPECT_NEAR(3.75f, rootPosition.z, 1e-5);
}

TEST(ModelSceneNode, pick_model_at) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto dummyNode = std::make_shared<ModelNode>(1, "dummy", glm::vec3(0.0f, 1.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    rootNode->addChild(dummyNode);

    std::vector<std::shared_ptr<Animation>> animations;
    auto dummyModel = std::make_shared<Model>("dummy1", 0, rootNode, animations, "", 1.0f);

    auto dummy1 = std::make_shared<ModelSceneNode>(
        dummyModel,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    auto dummy2 = std::make_shared<ModelSceneNode>(
        dummyModel,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    scene->addRoot(dummy1);
    scene->addRoot(dummy2);

    dummy1->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f)));
    dummy2->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f)));

    dummy1->setPickable(true);
    dummy2->setPickable(true);

    MockUser user1;
    MockUser user2;

    dummy1->setUser(user1);
    dummy2->setUser(user2);

    std::shared_ptr<CameraSceneNode> camera = scene->newCamera();

    glm::mat4 view(
        glm::lookAt(glm::vec3(0.0f, 0.0f, 0.0f),
                    glm::vec3(1.0f, 0.0f, 0.0f),
                    glm::vec3(0.0f, 1.0f, 0.0f)));
    camera->setLocalTransform(view);
    camera->setOrthographicProjection(-1.0f, 1.0f, -1.0f, 1.0f, 0.0f, -3.0f);
    scene->setActiveCamera(camera.get());

    ModelSceneNode *picked2 =
        scene->pickModelAt(graphicsOpt.width / 2, graphicsOpt.height / 2, dummy1->user());
    EXPECT_EQ(dummy2.get(), picked2);

    ModelSceneNode *picked1 =
        scene->pickModelAt(graphicsOpt.width / 2, graphicsOpt.height / 2, nullptr);
    EXPECT_EQ(dummy1.get(), picked1);
}

namespace {

// A walkmesh holding one Nonwalk wall across the plane x = 1, |y| and |z|
// up to 5: as a room walkmesh (WOK), or as a door or placeable one.
std::shared_ptr<Walkmesh> loadWallWalkmesh(bool room) {
    std::string bytes;
    auto u32 = [&bytes](uint32_t value) { bytes.append(reinterpret_cast<const char *>(&value), 4); };
    auto f32 = [&bytes](float value) { bytes.append(reinterpret_cast<const char *>(&value), 4); };
    const uint32_t kData = 136;
    bytes.append("BWM V1.0");
    u32(room ? 1 : 0);
    for (int i = 0; i < 15; ++i) {
        f32(0.0f); // use positions and position
    }
    u32(3);          // vertices
    u32(kData);      // offset to vertices
    u32(1);          // faces
    u32(kData + 36); // offset to faces
    u32(kData + 48); // offset to materials
    u32(kData + 52); // offset to normals
    u32(0);          // offset to planar distances
    u32(1);          // AABB nodes
    u32(kData + 64); // offset to AABB nodes
    u32(0);          // unknown
    for (int i = 0; i < 6; ++i) {
        u32(0); // adjacencies, edges and perimeters: none
    }
    for (float v : {1.0f, -5.0f, -5.0f, 1.0f, 5.0f, -5.0f, 1.0f, 0.0f, 5.0f}) {
        f32(v);
    }
    u32(0);
    u32(1);
    u32(2);
    u32(7); // Nonwalk, which blocks line of sight
    f32(-1.0f);
    f32(0.0f);
    f32(0.0f);
    for (float v : {-10.0f, -10.0f, -10.0f, 10.0f, 10.0f, 10.0f}) {
        f32(v);
    }
    u32(0);          // the leaf's face
    u32(0);          // unknown
    u32(0);          // most significant plane
    u32(0xFFFFFFFF); // no children
    u32(0xFFFFFFFF);
    auto stream = MemoryInputStream(bytes);
    auto reader = BwmReader(stream);
    reader.load();
    return reader.walkmesh();
}

enum class Wall {
    // A room walkmesh wall with nothing drawn there: an invisible barrier.
    RoomBarrier,
    // A room walkmesh wall with the room's own geometry drawn over it.
    DrawnRoomWall,
    // A room walkmesh wall over room geometry that is not drawn.
    UndrawnRoomWall,
    // A door or placeable walkmesh wall.
    ObjectWalkmesh
};

// Whether a model straight ahead at x = 2 is picked with a wall at x = 1
// between it and the camera.
bool pickModelBehindWall(Wall kind) {
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
    scene->setLineOfSightSurfaces({7});

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    std::vector<std::shared_ptr<Animation>> animations;
    auto model = std::make_shared<Model>("target", 0, rootNode, animations, "", 1.0f);
    auto target = std::make_shared<ModelSceneNode>(
        model, ModelUsage::Placeable, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
    scene->addRoot(target);
    target->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f)));
    target->setPickable(true);
    MockUser targetUser;
    target->setUser(targetUser);

    const bool roomWall = kind != Wall::ObjectWalkmesh;
    auto walkmesh = loadWallWalkmesh(roomWall);
    EXPECT_EQ(roomWall, walkmesh->isAreaWalkmesh());
    // Built without init(), which would upload a GPU mesh the test does not need.
    auto wall = std::make_shared<WalkmeshSceneNode>(
        walkmesh, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
    MockUser wallUser;
    wall->setUser(wallUser);
    scene->addRoot(wall);

    // The room's geometry over the wall: a square across x = 1, |y| and |z|
    // up to 5, kept on the CPU only.
    auto roomRootNode = std::make_shared<ModelNode>(0, "room_root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto roomMesh = std::make_shared<ModelNode::TriangleMesh>();
    roomMesh->render = kind != Wall::UndrawnRoomWall;
    Mesh::VertexLayout layout;
    layout.stride = 3 * sizeof(float);
    layout.offPosition = 0;
    std::vector<Mesh::Vertex> vertices(4);
    vertices[0].position = glm::vec3(1.0f, -5.0f, -5.0f);
    vertices[1].position = glm::vec3(1.0f, 5.0f, -5.0f);
    vertices[2].position = glm::vec3(1.0f, 5.0f, 5.0f);
    vertices[3].position = glm::vec3(1.0f, -5.0f, 5.0f);
    std::vector<Mesh::Face> faces {Mesh::Face({0, 1, 2}), Mesh::Face({0, 2, 3})};
    roomMesh->mesh = std::make_shared<Mesh>(std::move(vertices), layout, std::move(faces));
    auto roomMeshNode = std::make_shared<ModelNode>(1, "room_wall", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, roomRootNode.get());
    roomMeshNode->setMesh(roomMesh);
    roomRootNode->addChild(roomMeshNode);
    auto roomModel = std::make_shared<Model>("room", 0, roomRootNode, animations, "", 1.0f);
    std::shared_ptr<ModelSceneNode> room;
    if (kind == Wall::DrawnRoomWall || kind == Wall::UndrawnRoomWall) {
        room = std::make_shared<ModelSceneNode>(
            roomModel, ModelUsage::Room, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
        room->init();
        scene->addRoot(room);
    }

    std::shared_ptr<CameraSceneNode> camera = scene->newCamera();
    camera->setLocalTransform(glm::lookAt(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
    camera->setOrthographicProjection(-1.0f, 1.0f, -1.0f, 1.0f, 0.0f, -3.0f);
    scene->setActiveCamera(camera.get());

    Collision collision;
    EXPECT_TRUE(scene->testLineOfSight(glm::vec3(0.0f), glm::vec3(2.0f, 0.0f, 0.0f), collision))
        << "the wall must block line of sight for the test to mean anything";

    return scene->pickModelAt(graphicsOpt.width / 2, graphicsOpt.height / 2, nullptr) == target.get();
}

} // namespace

TEST(ModelSceneNode, pick_model_at_reaches_an_object_behind_a_room_walkmesh_barrier) {
    EXPECT_TRUE(pickModelBehindWall(Wall::RoomBarrier));
}

TEST(ModelSceneNode, pick_model_at_does_not_reach_an_object_behind_a_drawn_room_wall) {
    EXPECT_FALSE(pickModelBehindWall(Wall::DrawnRoomWall));
}

TEST(ModelSceneNode, pick_model_at_reaches_an_object_behind_room_geometry_that_is_not_drawn) {
    EXPECT_TRUE(pickModelBehindWall(Wall::UndrawnRoomWall));
}

TEST(ModelSceneNode, pick_model_at_does_not_reach_an_object_behind_a_door_or_placeable_walkmesh) {
    EXPECT_FALSE(pickModelBehindWall(Wall::ObjectWalkmesh));
}

TEST(ModelSceneNode, should_propagate_animation_object_to_creature_attachment) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    // body model, with a head hook and no node of its own to animate
    auto bodyRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto headHookNode = std::make_shared<ModelNode>(1, "headhook", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, bodyRootNode.get());
    bodyRootNode->addChild(headHookNode);

    // body animation, targeting a node that only exists in the head model
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto animEyelidNode = std::make_shared<ModelNode>(1, "eyelid_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, animRootNode.get());
    animEyelidNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animEyelidNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));
    animRootNode->addChild(animEyelidNode);

    auto bodyAnimations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto bodyModel = std::make_shared<Model>("some_body", 0, bodyRootNode, bodyAnimations, "", 1.0f);

    // head model, without any animation of its own
    auto headRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto eyelidNode = std::make_shared<ModelNode>(1, "eyelid_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, headRootNode.get());
    headRootNode->addChild(eyelidNode);

    auto headModel = std::make_shared<Model>("some_head", 0, headRootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);

    auto bodySceneNode = std::make_shared<ModelSceneNode>(
        bodyModel,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    auto headSceneNode = std::make_shared<ModelSceneNode>(
        headModel,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    bodySceneNode->init();
    headSceneNode->init();
    bodySceneNode->attach("headhook", *headSceneNode);
    bodySceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate));
    bodySceneNode->update(1.0f);

    // then: the head plays the body animation object, not a lookup by name
    auto &headChannels = headSceneNode->animationChannels();
    ASSERT_EQ(1ll, headChannels.size());
    EXPECT_EQ(bodyModel->getAnimation("some_animation").get(), headChannels[0].anim);

    // then: the body controller reaches the node that only the head owns
    auto eyelidSceneNode = headSceneNode->getNodeByName("eyelid_node");
    ASSERT_TRUE(static_cast<bool>(eyelidSceneNode));
    auto &eyelidPosition = eyelidSceneNode->localTransform()[3];
    EXPECT_NEAR(1.0f, eyelidPosition.x, 1e-5);
    EXPECT_NEAR(2.0f, eyelidPosition.y, 1e-5);
    EXPECT_NEAR(3.0f, eyelidPosition.z, 1e-5);
}

TEST(ModelSceneNode, should_keep_equipment_attachment_animation_local) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    // body model, with a right hand hook
    auto bodyRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto handHookNode = std::make_shared<ModelNode>(1, "rhand", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, bodyRootNode.get());
    bodyRootNode->addChild(handHookNode);

    // body animation, targeting the blade node of the weapon model
    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto animBladeNode = std::make_shared<ModelNode>(1, "blade_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, animRootNode.get());
    animBladeNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animBladeNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));
    animRootNode->addChild(animBladeNode);

    auto bodyAnimations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("some_animation", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto bodyModel = std::make_shared<Model>("some_body", 0, bodyRootNode, bodyAnimations, "", 1.0f);

    // weapon model, with a local retracted blade animation
    auto weaponRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto bladeNode = std::make_shared<ModelNode>(1, "blade_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, weaponRootNode.get());
    weaponRootNode->addChild(bladeNode);

    auto offAnimRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto offAnimBladeNode = std::make_shared<ModelNode>(1, "blade_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, offAnimRootNode.get());
    offAnimBladeNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(-1.0f, -2.0f, -3.0f));
    offAnimRootNode->addChild(offAnimBladeNode);

    auto weaponAnimations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("off", 1.0f, 0.5f, "root_node", offAnimRootNode, std::vector<Animation::Event>())};

    auto weaponModel = std::make_shared<Model>("some_weapon", 0, weaponRootNode, weaponAnimations, "", 1.0f);

    auto bodySceneNode = std::make_shared<ModelSceneNode>(
        bodyModel,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    auto weaponSceneNode = std::make_shared<ModelSceneNode>(
        weaponModel,
        ModelUsage::Equipment,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    // when
    bodySceneNode->init();
    weaponSceneNode->init();
    bodySceneNode->attach("rhand", *weaponSceneNode);
    weaponSceneNode->playAnimation("off", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    bodySceneNode->playAnimation("some_animation", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate));
    bodySceneNode->update(1.0f);

    // then: the weapon has no animation of that name and keeps its local state
    EXPECT_EQ("off", weaponSceneNode->activeAnimationName());
    auto &weaponChannels = weaponSceneNode->animationChannels();
    ASSERT_EQ(1ll, weaponChannels.size());
    EXPECT_EQ(weaponModel->getAnimation("off").get(), weaponChannels[0].anim);

    // then: the body controller does not reach the weapon blade
    auto bladeSceneNode = weaponSceneNode->getNodeByName("blade_node");
    ASSERT_TRUE(static_cast<bool>(bladeSceneNode));
    auto &bladePosition = bladeSceneNode->localTransform()[3];
    EXPECT_NEAR(-1.0f, bladePosition.x, 1e-5);
    EXPECT_NEAR(-2.0f, bladePosition.y, 1e-5);
    EXPECT_NEAR(-3.0f, bladePosition.z, 1e-5);
}

TEST(ModelSceneNode, should_keep_lip_animation_alive_for_channel_lifetime) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);

    auto animRootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    animRootNode->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    animRootNode->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(1.0f, 2.0f, 3.0f));

    auto animations = std::vector<std::shared_ptr<Animation>> {
        std::make_shared<Animation>("talk", 1.0f, 0.5f, "root_node", animRootNode, std::vector<Animation::Event>())};

    auto model = std::make_shared<Model>("some_model", 0, rootNode, animations, "", 1.0f);
    auto modelSceneNode = std::make_shared<ModelSceneNode>(
        model,
        ModelUsage::Creature,
        *scene,
        graphicsModule.services(),
        audioModule.services(),
        resourceModule.services());

    auto lipAnim = std::make_shared<LipAnimation>(
        "talk", 1.0f, std::vector<LipAnimation::Keyframe> {{0.0f, 0}, {1.0f, 1}});

    // when
    modelSceneNode->init();
    modelSceneNode->playAnimation("talk", lipAnim, AnimationProperties::fromFlags(AnimationFlags::loop));

    // then: the channel co-owns the lip animation
    ASSERT_EQ(1ll, modelSceneNode->animationChannels().size());
    EXPECT_EQ(2l, lipAnim.use_count());

    // when: the external owner releases while the looping channel is still active
    modelSceneNode->update(0.5f);
    lipAnim.reset();
    modelSceneNode->update(0.5f);

    // then: the lip animation is still alive, kept by the channel, and usable
    auto &channels = modelSceneNode->animationChannels();
    ASSERT_EQ(1ll, channels.size());
    ASSERT_TRUE(static_cast<bool>(channels[0].lipAnim));
    EXPECT_EQ(1l, channels[0].lipAnim.use_count());
    EXPECT_NEAR(1.0f, channels[0].lipAnim->length(), 1e-5);
}

namespace {

struct EventLog : IAnimationEventListener {
    std::vector<std::string> names;
    void onEventSignalled(const std::string &name) override { names.push_back(name); }
};

} // namespace

TEST(ModelSceneNode, event_keyed_at_the_start_fires_once_as_the_animation_starts_and_on_each_loop) {
    // Visual effect models ("impact") key detonate at 0.0: their explosion
    // emitters only burst if that event fires.
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();
    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();
    auto audioModule = TestAudioModule();
    audioModule.init();
    auto resourceModule = TestResourceModule();
    resourceModule.init();
    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    std::vector<Animation::Event> events {{0.0f, "start"}, {0.5f, "middle"}};
    auto once = std::make_shared<Animation>("once", 1.0f, 0.0f, "root_node", nullptr, events);
    auto looped = std::make_shared<Animation>("looped", 1.0f, 0.0f, "root_node", nullptr, events);
    auto model = std::make_shared<Model>("fx_model", 0, rootNode, std::vector<std::shared_ptr<Animation>> {once, looped}, "", 1.0f);
    model->init();
    auto node = scene->newModel(model, ModelUsage::Projectile);
    node->init();
    EventLog log;
    node->setAnimationEventListener(log);

    node->playAnimation("once");
    node->update(0.0f); // no time passed: nothing yet
    EXPECT_TRUE(log.names.empty());
    node->update(0.1f);
    node->update(0.1f);
    node->update(0.4f);
    node->update(0.5f);
    EXPECT_EQ((std::vector<std::string> {"start", "middle"}), log.names);

    log.names.clear();
    node->playAnimation("looped", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    // Into the second loop and past its middle; a loop that wraps fires its
    // start event (upstream #455), so the run stops short of a third.
    for (int i = 0; i < 17; ++i) {
        node->update(0.1f);
    }
    EXPECT_EQ((std::vector<std::string> {"start", "middle", "start", "middle"}), log.names);
}

// Upstream #356: animation layers, backwards playback, head look-at, frame
// effects.

namespace {

struct LayerFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelNode> rootNode;
    std::shared_ptr<Model> model;
    std::shared_ptr<ModelSceneNode> node;
    EventLog log;

    LayerFixture() {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
        rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto head = std::make_shared<ModelNode>(1, "head", glm::vec3(0.0f, 0.0f, 1.7f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
        rootNode->addChild(head);
        std::vector<std::shared_ptr<Animation>> anims {
            std::make_shared<Animation>("walk", 1.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>()),
            std::make_shared<Animation>("run", 1.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>()),
            std::make_shared<Animation>("wave", 1.0f, 0.5f, "root_node", nullptr, std::vector<Animation::Event>()),
            std::make_shared<Animation>("rewind", 1.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event> {{0.25f, "early"}, {0.75f, "late"}})};
        model = std::make_shared<Model>("layered", 0, rootNode, anims, "", 1.0f);
        model->init();
        node = scene->newModel(model, ModelUsage::Creature);
        node->init();
        node->setAnimationEventListener(log);
    }
};

} // namespace

TEST(ModelSceneNode, a_layer_stays_above_the_base_animations_and_blends_in_and_out) {
    LayerFixture f;
    f.node->playAnimation("walk", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    f.node->playAnimation("wave", nullptr, AnimationProperties::fromFlags(AnimationFlags::layer | AnimationFlags::loop));
    f.node->playAnimation("run", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));

    const auto &channels = f.node->animationChannels();
    ASSERT_EQ(2u, channels.size()) << "the run replaced the walk under the layer";
    EXPECT_EQ("wave", channels[0].anim->name());
    ASSERT_TRUE(f.node->baseAnimationChannel());
    EXPECT_EQ("run", f.node->baseAnimationChannel()->get().anim->name());
    EXPECT_FLOAT_EQ(0.0f, channels[0].weight);

    f.node->update(0.25f);
    EXPECT_NEAR(0.5f, f.node->animationChannels()[0].weight, 1e-4f) << "half its 0.5 s transition";
    f.node->update(0.5f);
    EXPECT_FLOAT_EQ(1.0f, f.node->animationChannels()[0].weight);

    EXPECT_TRUE(f.node->fadeOutLayer("wave"));
    f.node->update(0.25f);
    ASSERT_EQ(2u, f.node->animationChannels().size()) << "still blending out";
    f.node->update(0.3f);
    f.node->update(0.0f);
    ASSERT_EQ(1u, f.node->animationChannels().size()) << "erased once blended out";
    EXPECT_EQ("run", f.node->animationChannels()[0].anim->name());
}

TEST(ModelSceneNode, removing_the_layers_leaves_the_base) {
    LayerFixture f;
    f.node->playAnimation("walk", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    f.node->playAnimation("wave", nullptr, AnimationProperties::fromFlags(AnimationFlags::layer | AnimationFlags::loop));
    f.node->removeLayers();
    ASSERT_EQ(1u, f.node->animationChannels().size());
    EXPECT_EQ("walk", f.node->animationChannels()[0].anim->name());
}

// alpha-0.4.5: Trask talks (end_trask01 E54) while he runs in and stops.
// A talking creature plays its body clip and the talk clip as overlays; the
// overlays of the earlier set used to pile up underneath, so the run he had
// stopped went on looping, its footsteps with it, for the rest of the
// conversation.
namespace {

struct TalkFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelNode> rootNode;
    std::shared_ptr<Model> model;
    std::shared_ptr<ModelSceneNode> node;
    EventLog log;

    TalkFixture() {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
        rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        std::vector<Animation::Event> steps {{0.25f, "snd_footstep"}, {0.75f, "snd_footstep"}};
        std::vector<std::shared_ptr<Animation>> anims {
            std::make_shared<Animation>("run", 1.0f, 0.0f, "root_node", nullptr, steps),
            std::make_shared<Animation>("tlknorm", 2.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>()),
            std::make_shared<Animation>("talk", 1.0f, 0.0f, "root_node", nullptr, std::vector<Animation::Event>())};
        model = std::make_shared<Model>("speaker", 0, rootNode, anims, "", 1.0f);
        model->init();
        node = scene->newModel(model, ModelUsage::Creature);
        node->init();
        node->setAnimationEventListener(log);
    }

    // As Creature::updateModelAnimation plays a talking creature's state.
    void talk(const std::string &body) {
        node->playAnimation(body, nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay | AnimationFlags::newOverlaySet | AnimationFlags::propagate));
        node->playAnimation("talk", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay | AnimationFlags::propagate));
    }

    std::vector<std::string> channelNames() const {
        std::vector<std::string> names;
        for (const auto &channel : node->animationChannels()) {
            names.push_back(channel.anim->name());
        }
        return names;
    }
};

} // namespace

TEST(ModelSceneNode, a_speaker_who_stops_running_stops_the_run_and_its_footsteps) {
    TalkFixture f;
    f.node->playAnimation("tlknorm", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopBlend));
    f.talk("tlknorm"); // the line starts
    f.talk("run");     // he runs in, still talking
    for (int i = 0; i < 8; ++i) {
        f.node->update(0.1f);
    }
    EXPECT_EQ(2u, f.log.names.size()) << "two strides while running";
    f.talk("tlknorm"); // he stops
    f.talk("tlknorm"); // the next line
    f.talk("tlknorm"); // and the next
    EXPECT_EQ((std::vector<std::string> {"talk", "tlknorm"}), f.channelNames());
    f.log.names.clear();
    for (int i = 0; i < 60; ++i) {
        f.node->update(0.1f);
    }
    EXPECT_TRUE(f.log.names.empty()) << "no footsteps from a run he is no longer playing";
}

TEST(ModelSceneNode, a_new_line_while_running_keeps_the_stride) {
    TalkFixture f;
    f.talk("run");
    for (int i = 0; i < 4; ++i) {
        f.node->update(0.1f);
    }
    f.talk("run"); // a new line, still running
    ASSERT_EQ((std::vector<std::string> {"talk", "run"}), f.channelNames());
    EXPECT_NEAR(0.4f, f.node->animationChannels()[1].time, 1e-4f) << "the run goes on from where it was";
    f.log.names.clear();
    for (int i = 0; i < 10; ++i) {
        f.node->update(0.1f);
    }
    EXPECT_EQ(2u, f.log.names.size()) << "one loop, two strides: not one per line";
}

TEST(ModelSceneNode, an_overlay_played_again_replaces_its_own_channel) {
    TalkFixture f;
    for (int i = 0; i < 5; ++i) {
        f.node->playAnimation("talk", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
        f.node->update(0.1f);
    }
    EXPECT_EQ((std::vector<std::string> {"talk"}), f.channelNames());
    f.node->playAnimation("tlknorm", nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
    EXPECT_EQ((std::vector<std::string> {"tlknorm", "talk"}), f.channelNames()) << "different overlays still run together";
}

TEST(ModelSceneNode, an_animation_played_backwards_runs_from_its_end_and_signals_events_in_reverse) {
    LayerFixture f;
    AnimationProperties properties;
    properties.speed = -1.0f;
    f.node->playAnimation("rewind", nullptr, properties);
    EXPECT_FLOAT_EQ(1.0f, f.node->animationChannels()[0].time);
    for (int i = 0; i < 10; ++i) {
        f.node->update(0.1f);
    }
    EXPECT_EQ((std::vector<std::string> {"late", "early"}), f.log.names);
    EXPECT_TRUE(f.node->isAnimationFinished());
}

TEST(ModelSceneNode, a_look_at_turns_the_bone_within_its_arc_and_returns_to_rest) {
    LayerFixture f;
    f.node->playAnimation("walk", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    ASSERT_FALSE(f.node->beginLookAt("no_such_bone", 60.0f, 30.0f));
    ASSERT_TRUE(f.node->beginLookAt("head", 30.0f, 30.0f));
    // Far off to the model's right (+X): a 90 degree turn, held to 30.
    f.node->setLookAtPoint(glm::vec3(100.0f, 0.0f, 1.7f));
    for (int i = 0; i < 60; ++i) {
        f.node->update(0.05f);
    }
    auto head = f.node->getNodeByName("head");
    glm::vec3 forward(head->localTransform() * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f));
    float yaw = glm::degrees(std::atan2(-forward.x, forward.y));
    EXPECT_NEAR(-30.0f, yaw, 0.5f) << "turned right, as far as the arc allows";

    f.node->endLookAt();
    EXPECT_FALSE(f.node->isLookingAt());
    for (int i = 0; i < 10; ++i) {
        f.node->update(0.05f);
    }
    glm::vec3 rest(f.node->getNodeByName("head")->localTransform() * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f));
    EXPECT_NEAR(0.0f, rest.x, 1e-4f);
    EXPECT_NEAR(1.0f, rest.y, 1e-4f);
}

TEST(SceneGraph, force_sight_is_a_video_effect_and_its_glow_pulses_between_half_and_full) {
    LayerFixture f;
    EXPECT_FALSE(f.scene->isForceSightEnabled());
    VideoEffect effect;
    effect.forceSight = true;
    f.scene->setVideoEffect(effect);
    EXPECT_TRUE(f.scene->isForceSightEnabled());
    float lowest = 1.0f, highest = 0.0f;
    for (int i = 0; i < 100; ++i) {
        f.scene->update(0.05f);
        lowest = std::min(lowest, f.scene->forceSightPulse());
        highest = std::max(highest, f.scene->forceSightPulse());
    }
    EXPECT_GE(lowest, 0.5f - 1e-4f);
    EXPECT_LE(highest, 1.0f + 1e-4f);
    EXPECT_LT(lowest, 0.6f);
    EXPECT_GT(highest, 0.9f);
    f.scene->setVideoEffect(std::nullopt);
    EXPECT_FALSE(f.scene->isForceSightEnabled());

    EXPECT_FALSE(f.scene->isSpeedBlurEnabled());
    f.scene->setSpeedBlur(true);
    EXPECT_TRUE(f.scene->isSpeedBlurEnabled());
}

TEST(ModelSceneNode, a_look_at_ends_when_a_new_model_has_no_such_bone) {
    // given
    auto graphicsOpt = GraphicsOptions();
    auto pipelineFactory = MockRenderPipelineFactory();

    auto graphicsModule = TestGraphicsModule();
    graphicsModule.init();

    auto audioModule = TestAudioModule();
    audioModule.init();

    auto resourceModule = TestResourceModule();
    resourceModule.init();

    auto scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());

    // A body with a head bone, swapped mid-look for a suit without one, as a
    // disguise does. The look is only applied while an animation plays.
    const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
    auto bodyRoot = std::make_shared<ModelNode>(0, "body", glm::vec3(0.0f), identity, true, nullptr);
    bodyRoot->addChild(std::make_shared<ModelNode>(1, "hturn_g", glm::vec3(0.0f), identity, true, bodyRoot.get()));
    auto body = std::make_shared<Model>("body", 0, bodyRoot, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    body->init();
    auto suitRoot = std::make_shared<ModelNode>(0, "suit", glm::vec3(0.0f), identity, true, nullptr);
    std::vector<std::shared_ptr<Animation>> suitAnimations;
    suitAnimations.push_back(std::make_shared<Animation>("default", 1.0f, 0.0f, "", nullptr, std::vector<Animation::Event>()));
    auto suit = std::make_shared<Model>("suit", 0, suitRoot, suitAnimations, "", 1.0f);
    suit->init();

    auto modelSceneNode = scene->newModel(body, ModelUsage::Creature);
    ASSERT_TRUE(modelSceneNode->beginLookAt("hturn_g", 60.0f, 30.0f));
    modelSceneNode->setLookAtPoint(glm::vec3(10.0f, 0.0f, 0.0f));

    // when
    modelSceneNode->setModel(suit);
    // The first frame on the new model starts its default animation.
    modelSceneNode->update(1.0f / 60.0f);

    // then
    EXPECT_NO_THROW(modelSceneNode->update(1.0f / 60.0f));
}

// Node shapes (ModelSceneNode::setNodeShape): an easter egg's prop pulls a
// head's face bones into another shape on top of whatever animates them.

namespace {

struct ShapeFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelNode> rootNode;
    std::shared_ptr<ModelNode> jaw;
    std::shared_ptr<ModelNode> lip;
    std::shared_ptr<ModelNode> brow;
    std::shared_ptr<ModelSceneNode> model;

    ShapeFixture() {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt, graphicsModule.services(), audioModule.services(), resourceModule.services());
        auto makeNode = [](uint16_t number, const std::string &name, glm::vec3 position, ModelNode *parent) {
            auto node = std::make_shared<ModelNode>(number, name, position, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, parent);
            if (parent) {
                parent->addChild(node);
            }
            return node;
        };
        rootNode = makeNode(0, "root_node", glm::vec3(0.0f), nullptr);
        jaw = makeNode(1, "f_jaw_g", glm::vec3(0.0f, 0.02f, 0.0f), rootNode.get());
        lip = makeNode(2, "f_Llm_g", glm::vec3(0.0f, 0.08f, 0.0f), jaw.get());
        brow = makeNode(3, "f_mdbrw_g", glm::vec3(0.0f, 0.08f, 0.09f), rootNode.get());

        // "chew": the jaw opens, keyed down on its own position.
        auto animRoot = makeNode(0, "root_node", glm::vec3(0.0f), nullptr);
        auto animJaw = makeNode(1, "f_jaw_g", glm::vec3(0.0f), animRoot.get());
        animJaw->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f, 0.02f, -0.01f));
        animJaw->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(0.0f, 0.02f, -0.01f));
        auto animations = std::vector<std::shared_ptr<Animation>> {
            std::make_shared<Animation>("chew", 1.0f, 0.0f, "root_node", animRoot, std::vector<Animation::Event>())};
        model = std::make_shared<ModelSceneNode>(
            std::make_shared<Model>("head", 0, rootNode, animations, "", 1.0f),
            ModelUsage::Creature, *scene, graphicsModule.services(), audioModule.services(), resourceModule.services());
        model->init();
    }

    glm::vec3 local(const std::string &name) {
        return glm::vec3(model->getNodeByName(name)->localTransform()[3]);
    }
    glm::vec3 world(const std::string &name) {
        return glm::vec3(model->getNodeByName(name)->absoluteTransform()[3]);
    }
};

void expectNear(glm::vec3 expected, glm::vec3 actual, const char *what) {
    EXPECT_NEAR(expected.x, actual.x, 1e-5f) << what;
    EXPECT_NEAR(expected.y, actual.y, 1e-5f) << what;
    EXPECT_NEAR(expected.z, actual.z, 1e-5f) << what;
}

} // namespace

TEST(ModelSceneNodeShape, a_shape_moves_and_scales_a_still_node_once_however_many_updates) {
    ShapeFixture f;
    ASSERT_TRUE(f.model->setNodeShape("F_MDBRW_G", glm::vec3(0.0f, 0.0f, 0.03f), glm::vec3(2.0f))) << "whatever the case";
    EXPECT_TRUE(f.model->hasNodeShape("f_mdbrw_g"));
    expectNear(glm::vec3(0.0f, 0.08f, 0.12f), f.local("f_mdbrw_g"), "at once");
    for (int i = 0; i < 5; ++i) {
        f.model->update(0.1f);
    }
    expectNear(glm::vec3(0.0f, 0.08f, 0.12f), f.local("f_mdbrw_g"), "never compounded");
    EXPECT_NEAR(2.0f, glm::length(glm::vec3(f.model->getNodeByName("f_mdbrw_g")->localTransform()[0])), 1e-5f) << "scaled in its own space";
    EXPECT_FALSE(f.model->setNodeShape("no_such_node", glm::vec3(1.0f), glm::vec3(1.0f)));
}

TEST(ModelSceneNodeShape, a_shape_sits_on_top_of_the_animation_and_children_follow) {
    ShapeFixture f;
    f.model->playAnimation("chew", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    ASSERT_TRUE(f.model->setNodeShape("f_jaw_g", glm::vec3(0.0f, 0.1f, -0.05f), glm::vec3(1.0f, 2.0f, 1.0f)));
    for (int i = 0; i < 4; ++i) {
        f.model->update(0.25f);
        // The animation's key (0, 0.02, -0.01) goes on top of the jaw's rest
        // position (0, 0.02, 0); the shape adds its offset to that pose.
        expectNear(glm::vec3(0.0f, 0.14f, -0.06f), f.local("f_jaw_g"), "animated jaw, shaped");
    }
    // The lip hangs off the jaw: 0.08 forward, stretched twice along y.
    expectNear(glm::vec3(0.0f, 0.14f + 0.16f, -0.06f), f.world("f_Llm_g"), "the child follows");
}

TEST(ModelSceneNodeShape, changing_or_clearing_a_shape_starts_from_the_pose_not_the_old_shape) {
    ShapeFixture f;
    ASSERT_TRUE(f.model->setNodeShape("f_mdbrw_g", glm::vec3(0.0f, 0.0f, 0.03f), glm::vec3(1.0f)));
    ASSERT_TRUE(f.model->setNodeShape("f_mdbrw_g", glm::vec3(0.0f, 0.0f, 0.05f), glm::vec3(1.0f)));
    f.model->update(0.1f);
    expectNear(glm::vec3(0.0f, 0.08f, 0.14f), f.local("f_mdbrw_g"), "the new shape replaces the old");
    f.model->clearNodeShapes();
    EXPECT_FALSE(f.model->hasNodeShape("f_mdbrw_g"));
    expectNear(glm::vec3(0.0f, 0.08f, 0.09f), f.local("f_mdbrw_g"), "back at rest");
    f.model->update(0.1f);
    expectNear(glm::vec3(0.0f, 0.08f, 0.09f), f.local("f_mdbrw_g"), "and stays there");
}

// A creature's model rebuilt in place (an appearance or body look change:
// Creature::updateModel) gets a new node tree. The shapes pointed into the old
// one, and hasNodeShape went on saying yes while nothing showed them: a co-op
// guest's Jar Jar lost his face (playtest v0.2.17).
TEST(ModelSceneNodeShape, a_shape_carries_over_to_a_new_model_with_its_node_and_ends_without_it) {
    ShapeFixture f;
    ASSERT_TRUE(f.model->setNodeShape("f_mdbrw_g", glm::vec3(0.0f, 0.0f, 0.03f), glm::vec3(1.0f)));
    ASSERT_TRUE(f.model->setNodeShape("f_jaw_g", glm::vec3(0.0f, 0.1f, -0.05f), glm::vec3(1.0f)));

    // The new model has the brow (its name in another case) and no jaw.
    auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto brow = std::make_shared<ModelNode>(1, "F_MdBrw_G", glm::vec3(0.0f, 0.08f, 0.09f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
    root->addChild(brow);
    f.model->setModel(std::make_shared<Model>("head2", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f));

    ASSERT_TRUE(f.model->getNodeByName("F_MdBrw_G"));
    ASSERT_NEAR(0.12f, f.local("F_MdBrw_G").z, 1e-5f) << "the brow is shaped on the new tree at once";
    EXPECT_TRUE(f.model->hasNodeShape("f_mdbrw_g"));
    EXPECT_FALSE(f.model->hasNodeShape("f_jaw_g")) << "its node is gone: the shape ends";
    for (int i = 0; i < 3; ++i) {
        f.model->update(0.1f);
    }
    expectNear(glm::vec3(0.0f, 0.08f, 0.12f), f.local("F_MdBrw_G"), "and stays on, never compounded");
}

namespace {

struct DeferredCatchupFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<ModelSceneNode> body;
    std::shared_ptr<ModelSceneNode> head;
    EventLog bodyEvents;
    EventLog headEvents;

    explicit DeferredCatchupFixture(bool withDefault = false) {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt,
                                             graphicsModule.services(),
                                             audioModule.services(),
                                             resourceModule.services());

        const glm::quat identity(1.0f, 0.0f, 0.0f, 0.0f);
        auto makeNode = [&identity](uint16_t number, const std::string &name, glm::vec3 pos, bool animated, ModelNode *parent) {
            auto node = std::make_shared<ModelNode>(number, name, pos, identity, animated, parent);
            if (parent) {
                parent->addChild(node);
            }
            return node;
        };

        // Body skeleton: root_node -> torso -> headhook
        auto bodyRoot = makeNode(0, "root_node", glm::vec3(0.0f), true, nullptr);
        auto torso = makeNode(1, "torso", glm::vec3(0.0f, 0.0f, 1.0f), true, bodyRoot.get());
        makeNode(2, "headhook", glm::vec3(0.0f, 0.0f, 0.7f), true, torso.get());

        // Body "walk": looping clip with position, orientation and two events.
        auto walkRoot = makeNode(0, "root_node", glm::vec3(0.0f), false, nullptr);
        auto walkTorso = makeNode(1, "torso", glm::vec3(0.0f), false, walkRoot.get());
        walkTorso->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        walkTorso->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(0.0f, 0.5f, 0.2f));
        walkTorso->quaternionTracks()[ControllerTypes::orientation].add(0.0f, identity);
        walkTorso->quaternionTracks()[ControllerTypes::orientation].add(
            1.0f, glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)));
        auto walkHook = makeNode(2, "headhook", glm::vec3(0.0f), false, walkTorso.get());
        walkHook->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        walkHook->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(0.2f, 0.1f, 0.0f));
        std::vector<Animation::Event> walkEvents {{0.25f, "step_l"}, {0.75f, "step_r"}};

        // Body "oneshot": non-looping clip finishing at 0.4 s.
        auto shotRoot = makeNode(0, "root_node", glm::vec3(0.0f), false, nullptr);
        auto shotTorso = makeNode(1, "torso", glm::vec3(0.0f), false, shotRoot.get());
        shotTorso->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        shotTorso->vectorTracks()[ControllerTypes::position].add(0.4f, glm::vec3(1.0f, 2.0f, 3.0f));
        auto shotHook = makeNode(2, "headhook", glm::vec3(0.0f), false, shotTorso.get());
        shotHook->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        shotHook->vectorTracks()[ControllerTypes::position].add(0.4f, glm::vec3(0.0f, 0.0f, 0.5f));
        std::vector<Animation::Event> shotEvents {{0.2f, "hit"}};

        std::vector<std::shared_ptr<Animation>> bodyAnims {
            std::make_shared<Animation>("walk", 1.0f, 0.0f, "root_node", walkRoot, walkEvents),
            std::make_shared<Animation>("oneshot", 0.4f, 0.0f, "root_node", shotRoot, shotEvents)};

        if (withDefault) {
            // Animates only headhook, leaving torso at whatever pose preceded it.
            auto defRoot = makeNode(0, "root_node", glm::vec3(0.0f), false, nullptr);
            auto defTorso = makeNode(1, "torso", glm::vec3(0.0f), false, defRoot.get());
            auto defHook = makeNode(2, "headhook", glm::vec3(0.0f), false, defTorso.get());
            defHook->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
            defHook->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(0.0f, 1.0f, 0.0f));
            bodyAnims.push_back(std::make_shared<Animation>("default", 1.0f, 0.0f, "root_node", defRoot, std::vector<Animation::Event>()));
        }

        auto bodyModel = std::make_shared<Model>("body", 0, bodyRoot, bodyAnims, "", 1.0f);
        bodyModel->init();
        body = scene->newModel(bodyModel, ModelUsage::Creature);
        body->setAnimationEventListener(bodyEvents);
        scene->addRoot(body);

        // Attached head model with its own animated jaw bone.
        auto headRoot = makeNode(0, "head_root", glm::vec3(0.0f), true, nullptr);
        makeNode(1, "jaw", glm::vec3(0.0f, 0.05f, 0.0f), true, headRoot.get());

        auto headWalkRoot = makeNode(0, "head_root", glm::vec3(0.0f), false, nullptr);
        auto headWalkJaw = makeNode(1, "jaw", glm::vec3(0.0f), false, headWalkRoot.get());
        headWalkJaw->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        headWalkJaw->vectorTracks()[ControllerTypes::position].add(1.0f, glm::vec3(0.0f, 0.1f, -0.05f));

        auto headShotRoot = makeNode(0, "head_root", glm::vec3(0.0f), false, nullptr);
        auto headShotJaw = makeNode(1, "jaw", glm::vec3(0.0f), false, headShotRoot.get());
        headShotJaw->vectorTracks()[ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
        headShotJaw->vectorTracks()[ControllerTypes::position].add(0.4f, glm::vec3(0.0f, 0.0f, -0.2f));

        std::vector<std::shared_ptr<Animation>> headAnims {
            std::make_shared<Animation>("walk", 1.0f, 0.0f, "head_root", headWalkRoot, std::vector<Animation::Event> {{0.5f, "blink"}}),
            std::make_shared<Animation>("oneshot", 0.4f, 0.0f, "head_root", headShotRoot, std::vector<Animation::Event>())};
        auto headModel = std::make_shared<Model>("head", 0, headRoot, headAnims, "", 1.0f);
        headModel->init();
        // Use Equipment usage so propagated clips resolve the attachment's own
        // animation set by name rather than reusing the parent's Animation.
        head = scene->newModel(headModel, ModelUsage::Equipment);
        head->setAnimationEventListener(headEvents);
        body->attach("headhook", *head);
    }
};

void expectMat4Near(const glm::mat4 &expected, const glm::mat4 &actual, const char *what, float eps = 1e-4f) {
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            EXPECT_NEAR(expected[col][row], actual[col][row], eps)
                << what << " [" << col << "][" << row << "]";
        }
    }
}

} // namespace

TEST(ModelSceneNodeDeferredPose, catchup_ticks_match_full_ticks_for_timers_events_and_bone_transforms) {
    DeferredCatchupFixture full;
    DeferredCatchupFixture deferred;

    const auto props = AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate);
    full.body->playAnimation("walk", nullptr, props);
    deferred.body->playAnimation("walk", nullptr, props);

    const glm::mat4 restTorso = deferred.body->getNodeByName("torso")->localTransform();
    const glm::mat4 restJaw = deferred.head->getNodeByName("jaw")->localTransform();

    constexpr float kDt = 0.2f;
    constexpr int kTicks = 6; // 1.2 s: crosses both events and wraps the 1.0 s loop

    for (int i = 0; i < kTicks; ++i) {
        full.scene->updateModelRoots(kDt, true);
    }
    for (int i = 0; i < kTicks - 1; ++i) {
        deferred.scene->updateModelRoots(kDt, false);
        // Intermediate catch-up ticks must leave bone transforms untouched.
        expectMat4Near(restTorso, deferred.body->getNodeByName("torso")->localTransform(), "deferred torso stays at rest");
        expectMat4Near(restJaw, deferred.head->getNodeByName("jaw")->localTransform(), "deferred attached jaw stays at rest");
    }
    // Events and timers still advanced identically during deferred ticks.
    EXPECT_EQ((std::vector<std::string> {"step_l", "step_r"}), deferred.bodyEvents.names);
    EXPECT_EQ((std::vector<std::string> {"blink"}), deferred.headEvents.names);

    // Final tick applies the full pose and absolute transforms.
    deferred.scene->updateModelRoots(kDt, true);

    ASSERT_EQ(full.body->animationChannels().size(), deferred.body->animationChannels().size());
    EXPECT_NEAR(full.body->animationChannels()[0].time, deferred.body->animationChannels()[0].time, 1e-5f);
    ASSERT_EQ(full.head->animationChannels().size(), deferred.head->animationChannels().size());
    EXPECT_NEAR(full.head->animationChannels()[0].time, deferred.head->animationChannels()[0].time, 1e-5f);

    EXPECT_EQ(full.bodyEvents.names, deferred.bodyEvents.names);
    EXPECT_EQ(full.headEvents.names, deferred.headEvents.names);

    expectMat4Near(full.body->getNodeByName("torso")->localTransform(),
                   deferred.body->getNodeByName("torso")->localTransform(), "torso local");
    expectMat4Near(full.body->getNodeByName("torso")->absoluteTransform(),
                   deferred.body->getNodeByName("torso")->absoluteTransform(), "torso absolute");
    expectMat4Near(full.body->getNodeByName("headhook")->absoluteTransform(),
                   deferred.body->getNodeByName("headhook")->absoluteTransform(), "headhook absolute");
    expectMat4Near(full.head->getNodeByName("jaw")->localTransform(),
                   deferred.head->getNodeByName("jaw")->localTransform(), "attached jaw local");
    expectMat4Near(full.head->getNodeByName("jaw")->absoluteTransform(),
                   deferred.head->getNodeByName("jaw")->absoluteTransform(), "attached jaw absolute");
}

TEST(ModelSceneNodeDeferredPose, non_looping_fire_forget_finishing_mid_catchup_applies_end_pose) {
    for (bool withDefault : {false, true}) {
        SCOPED_TRACE(withDefault ? "with_default_animation" : "without_default_animation");
        DeferredCatchupFixture full(withDefault);
        DeferredCatchupFixture deferred(withDefault);

        const auto props = AnimationProperties::fromFlags(AnimationFlags::fireForget | AnimationFlags::propagate);
        full.body->playAnimation("oneshot", nullptr, props);
        deferred.body->playAnimation("oneshot", nullptr, props);

        constexpr float kDt = 0.2f;
        // Tick 1: t=0.2 (fires "hit"); Tick 2: t=0.4 (finished); Tick 3: erased (+ starts "default"); Tick 4: final tick.
        for (int i = 0; i < 4; ++i) {
            full.scene->updateModelRoots(kDt, true);
        }
        for (int i = 0; i < 3; ++i) {
            deferred.scene->updateModelRoots(kDt, false);
        }
        deferred.scene->updateModelRoots(kDt, true);

        EXPECT_EQ(full.bodyEvents.names, deferred.bodyEvents.names);
        EXPECT_EQ((std::vector<std::string> {"hit"}), deferred.bodyEvents.names);
        EXPECT_EQ(full.body->isAnimationFinished(), deferred.body->isAnimationFinished());
        EXPECT_EQ(full.body->activeAnimationName(), deferred.body->activeAnimationName());

        // Torso must hold oneshot's end pose (1, 2, 1 + 3 = 4) in both cases.
        expectNear(glm::vec3(1.0f, 2.0f, 4.0f),
                   glm::vec3(deferred.body->getNodeByName("torso")->localTransform()[3]),
                   "oneshot end pose on torso");
        expectMat4Near(full.body->getNodeByName("torso")->localTransform(),
                       deferred.body->getNodeByName("torso")->localTransform(), "torso local");
        expectMat4Near(full.body->getNodeByName("torso")->absoluteTransform(),
                       deferred.body->getNodeByName("torso")->absoluteTransform(), "torso absolute");
        expectMat4Near(full.body->getNodeByName("headhook")->absoluteTransform(),
                       deferred.body->getNodeByName("headhook")->absoluteTransform(), "headhook absolute");
        expectMat4Near(full.head->getNodeByName("jaw")->localTransform(),
                       deferred.head->getNodeByName("jaw")->localTransform(), "attached jaw local");
        expectMat4Near(full.head->getNodeByName("jaw")->absoluteTransform(),
                       deferred.head->getNodeByName("jaw")->absoluteTransform(), "attached jaw absolute");
    }
}

TEST(ModelSceneNodeDeferredPose, non_looping_held_animation_finishing_mid_catchup_applies_end_pose) {
    DeferredCatchupFixture full;
    DeferredCatchupFixture deferred;

    const auto props = AnimationProperties::fromFlags(AnimationFlags::propagate);
    full.body->playAnimation("oneshot", nullptr, props);
    deferred.body->playAnimation("oneshot", nullptr, props);

    constexpr float kDt = 0.2f;
    for (int i = 0; i < 4; ++i) {
        full.scene->updateModelRoots(kDt, true);
    }
    for (int i = 0; i < 3; ++i) {
        deferred.scene->updateModelRoots(kDt, false);
    }
    deferred.scene->updateModelRoots(kDt, true);

    EXPECT_TRUE(deferred.body->isAnimationFinished());
    ASSERT_EQ(1u, deferred.body->animationChannels().size());
    EXPECT_FLOAT_EQ(0.4f, deferred.body->animationChannels()[0].time);
    EXPECT_EQ(full.bodyEvents.names, deferred.bodyEvents.names);

    expectMat4Near(full.body->getNodeByName("torso")->absoluteTransform(),
                   deferred.body->getNodeByName("torso")->absoluteTransform(), "held torso absolute");
    expectMat4Near(full.head->getNodeByName("jaw")->absoluteTransform(),
                   deferred.head->getNodeByName("jaw")->absoluteTransform(), "held jaw absolute");
}

TEST(ModelSceneNodeDeferredPose, refresh_stale_pose_applies_deferred_root_and_attachment_poses) {
    DeferredCatchupFixture full;
    DeferredCatchupFixture deferred;

    const auto props = AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate);
    full.body->playAnimation("walk", nullptr, props);
    deferred.body->playAnimation("walk", nullptr, props);

    constexpr float kDt = 0.2f;
    for (int i = 0; i < 3; ++i) {
        full.scene->updateModelRoots(kDt, true);
        deferred.scene->updateModelRoots(kDt, false);
    }

    // Simulates an early loop break before a final applyPose=true tick runs:
    // presentation refresh must pose both the root and its attachments.
    deferred.body->refreshStalePose();

    expectMat4Near(full.body->getNodeByName("torso")->absoluteTransform(),
                   deferred.body->getNodeByName("torso")->absoluteTransform(), "refreshed torso absolute");
    expectMat4Near(full.head->getNodeByName("jaw")->absoluteTransform(),
                   deferred.head->getNodeByName("jaw")->absoluteTransform(), "refreshed jaw absolute");
}

TEST(ModelSceneNodeDeferredPose, look_at_accumulates_time_across_deferred_catchup_ticks) {
    LayerFixture full;
    LayerFixture deferred;

    const auto loopProps = AnimationProperties::fromFlags(AnimationFlags::loop);
    full.node->playAnimation("walk", nullptr, loopProps);
    deferred.node->playAnimation("walk", nullptr, loopProps);

    ASSERT_TRUE(full.node->beginLookAt("head", 30.0f, 30.0f));
    ASSERT_TRUE(deferred.node->beginLookAt("head", 30.0f, 30.0f));
    const glm::vec3 target(100.0f, 0.0f, 1.7f);
    full.node->setLookAtPoint(target);
    deferred.node->setLookAtPoint(target);

    constexpr float kDt = 0.05f;
    for (int i = 0; i < 4; ++i) {
        full.node->updateWithPose(kDt, true);
    }
    for (int i = 0; i < 3; ++i) {
        deferred.node->updateWithPose(kDt, false);
    }
    deferred.node->updateWithPose(kDt, true);

    auto yawOf = [](ModelSceneNode &model) {
        glm::vec3 forward(model.getNodeByName("head")->localTransform() * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f));
        return glm::degrees(std::atan2(-forward.x, forward.y));
    };
    EXPECT_NEAR(yawOf(*full.node), yawOf(*deferred.node), 0.5f) << "look-at turn matches across catch-up";

    full.node->endLookAt();
    deferred.node->endLookAt();
    for (int i = 0; i < 4; ++i) {
        full.node->updateWithPose(kDt, true);
    }
    for (int i = 0; i < 3; ++i) {
        deferred.node->updateWithPose(kDt, false);
    }
    deferred.node->updateWithPose(kDt, true);

    expectMat4Near(full.node->getNodeByName("head")->localTransform(),
                   deferred.node->getNodeByName("head")->localTransform(), "look-at return matches across catch-up");
}
