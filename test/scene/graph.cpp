/* Copyright (c) 2026 The reone project contributors */

#include <memory>
#include <optional>

#include <gtest/gtest.h>

#include "reone/graphics/animation.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/types.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/grass.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/sound.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/system/threadutil.h"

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
using testing::ByMove;
using testing::NiceMock;
using testing::Return;
using testing::ReturnRef;

namespace {

struct GraphFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<Walkmesh> walkmesh {std::make_shared<Walkmesh>()};

    GraphFixture() {
        // The graph's update checks it runs on the main thread.
        markMainThread();
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt,
                                             graphicsModule.services(),
                                             audioModule.services(),
                                             resourceModule.services());
    }

    // The revision after an update, which is when the graph looks again.
    uint32_t revisionAfterUpdate() {
        scene->update(0.0f);
        return scene->walkmeshRevision();
    }
};

} // namespace

TEST(SceneGraph, walkmesh_revision_moves_on_when_a_walkmesh_comes_goes_switches_or_moves) {
    GraphFixture fixture;
    // Made directly, as newWalkmesh would also upload a mesh to draw.
    auto node = std::make_shared<WalkmeshSceneNode>(fixture.walkmesh, *fixture.scene,
                                                    fixture.graphicsModule.services(),
                                                    fixture.audioModule.services(),
                                                    fixture.resourceModule.services());
    fixture.scene->addRoot(node);
    uint32_t revision = fixture.revisionAfterUpdate();
    EXPECT_EQ(fixture.revisionAfterUpdate(), revision);

    node->setEnabled(false);
    EXPECT_NE(fixture.revisionAfterUpdate(), revision);
    revision = fixture.scene->walkmeshRevision();

    node->setLocalTransform(glm::translate(glm::vec3(1.0f, 0.0f, 0.0f)));
    EXPECT_NE(fixture.revisionAfterUpdate(), revision);
    revision = fixture.scene->walkmeshRevision();

    fixture.scene->removeRoot(*node);
    EXPECT_NE(fixture.revisionAfterUpdate(), revision);
    revision = fixture.scene->walkmeshRevision();

    fixture.scene->setLineOfSightSurfaces({1});
    EXPECT_NE(fixture.scene->walkmeshRevision(), revision);
}

TEST(SceneGraphs, a_renewed_graph_renders_with_the_pipeline_of_the_graph_it_replaces) {
    GraphFixture fixture;
    SceneGraphs graphs(fixture.pipelineFactory, fixture.graphicsOpt,
                       fixture.graphicsModule.services(),
                       fixture.audioModule.services(),
                       fixture.resourceModule.services());
    Texture target("target", TextureType::TwoDim, Texture::Properties {});
    auto pipeline = std::make_unique<NiceMock<MockRenderPipeline>>();
    ON_CALL(*pipeline, render(_)).WillByDefault(ReturnRef(target));
    std::unique_ptr<IRenderPipeline> made = std::move(pipeline);
    // One pipeline is made, for the first graph's first render.
    EXPECT_CALL(fixture.pipelineFactory, create(_, glm::ivec2(64, 48)))
        .WillOnce(Return(ByMove(std::move(made))));

    graphs.renew("view");
    graphs.get("view").render(glm::ivec2(64, 48));
    graphs.renew("view");
    EXPECT_EQ(&target, &graphs.get("view").render(glm::ivec2(64, 48)));
}

namespace {

// Whether the graph tells its pipeline it draws a GUI scene, with a model root
// of each usage given.
bool rendersAsGuiScene(std::initializer_list<ModelUsage> usages) {
    GraphFixture fixture;
    for (ModelUsage usage : usages) {
        auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto model = std::make_shared<Model>("model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        auto node = std::make_shared<ModelSceneNode>(model, usage, *fixture.scene,
                                                     fixture.graphicsModule.services(),
                                                     fixture.audioModule.services(),
                                                     fixture.resourceModule.services());
        node->init();
        fixture.scene->addRoot(node);
    }
    Texture target("target", TextureType::TwoDim, Texture::Properties {});
    auto pipeline = std::make_unique<NiceMock<MockRenderPipeline>>();
    ON_CALL(*pipeline, render(_)).WillByDefault(ReturnRef(target));
    std::optional<bool> gui;
    ON_CALL(*pipeline, setGuiScene(_)).WillByDefault([&gui](bool value) { gui = value; });
    std::unique_ptr<IRenderPipeline> made = std::move(pipeline);
    EXPECT_CALL(fixture.pipelineFactory, create(_, _)).WillOnce(Return(ByMove(std::move(made))));
    fixture.scene->render(glm::ivec2(64, 48));
    EXPECT_TRUE(gui.has_value());
    return gui.value_or(false);
}

} // namespace

// v0.2.17 playtest, 2026-12-07: the character sheet's view stands its light
// model in the GUI room, and with the room counted as a place the view drew
// with eye adaptation and volumetric light, a white panel.
TEST(SceneGraph, a_gui_model_in_the_gui_room_is_a_gui_scene) {
    EXPECT_TRUE(rendersAsGuiScene({ModelUsage::GUI}));
    EXPECT_TRUE(rendersAsGuiScene({ModelUsage::Room, ModelUsage::GUI}));
}

TEST(SceneGraph, rooms_alone_or_with_a_creature_are_not_a_gui_scene) {
    EXPECT_FALSE(rendersAsGuiScene({}));
    EXPECT_FALSE(rendersAsGuiScene({ModelUsage::Room}));
    EXPECT_FALSE(rendersAsGuiScene({ModelUsage::Room, ModelUsage::Creature}));
    // A creature beside the GUI model (the main menu's leader) makes it a place.
    EXPECT_FALSE(rendersAsGuiScene({ModelUsage::Room, ModelUsage::GUI, ModelUsage::Creature}));
}

namespace {

// The properties of a light that stands in a scene for the shadow choice.
struct TestLight {
    glm::vec3 position;
    float radius;
    glm::vec3 color {1.0f};
    int priority {0};
    int dynamicType {1};
    bool affectDynamic {false};
    bool shadow {true};

    TestLight(glm::vec3 position, float radius) :
        position(position), radius(radius) {
    }

    TestLight &black() {
        color = glm::vec3(0.0f);
        return *this;
    }

    TestLight &withPriority(int value) {
        priority = value;
        return *this;
    }

    TestLight &withType(int value) {
        dynamicType = value;
        return *this;
    }

    TestLight &affectingDynamic() {
        affectDynamic = true;
        return *this;
    }

    TestLight &unflagged() {
        shadow = false;
        return *this;
    }
};

struct ShadowFixture : GraphFixture {
    std::shared_ptr<CameraSceneNode> camera;
    std::vector<std::shared_ptr<ModelSceneNode>> models;

    ShadowFixture() {
        graphicsOpt.shadows = true;
        camera = scene->newCamera();
        scene->setActiveCamera(camera.get());
        moveCamera(glm::vec3(0.0f));
    }

    void moveCamera(const glm::vec3 &position) {
        camera->setLocalTransform(glm::translate(position));
    }

    ModelSceneNode &addLight(const TestLight &spec) {
        auto light = std::make_shared<ModelNode::Light>();
        light->priority = spec.priority;
        light->dynamicType = spec.dynamicType;
        light->affectDynamic = spec.affectDynamic;
        light->shadow = spec.shadow;
        auto rootNode = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto lightNode = std::make_shared<ModelNode>(1, "light_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
        lightNode->setLight(light);
        rootNode->addChild(lightNode);
        auto model = std::make_shared<Model>("light_model", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        auto modelNode = std::make_shared<ModelSceneNode>(model, ModelUsage::Room, *scene,
                                                          graphicsModule.services(),
                                                          audioModule.services(),
                                                          resourceModule.services());
        modelNode->init();
        auto lightSceneNode = static_cast<LightSceneNode *>(modelNode->getNodeByName("light_node"));
        lightSceneNode->setRadius(spec.radius);
        lightSceneNode->setColor(spec.color);
        modelNode->setLocalTransform(glm::translate(spec.position));
        scene->addRoot(modelNode);
        models.push_back(modelNode);
        return *modelNode;
    }

    // The position of the light that casts the shadow, if there is one.
    std::optional<glm::vec3> shadowAt() {
        scene->update(0.0f);
        if (!scene->hasShadowLight()) {
            return std::nullopt;
        }
        return scene->shadowLightPosition();
    }
};

} // namespace

TEST(SceneGraph, shadow_light_is_chosen_around_the_leader_not_the_camera) {
    ShadowFixture fixture;
    fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 6.0f));
    fixture.addLight(TestLight(glm::vec3(20.0f, 0.0f, 0.0f), 30.0f));
    fixture.scene->setShadowPoint(glm::vec3(0.0f));

    fixture.moveCamera(glm::vec3(19.0f, 0.0f, 0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
    fixture.moveCamera(glm::vec3(119.0f, 0.0f, 0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
    fixture.moveCamera(glm::vec3(0.0f, -100.0f, 40.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
}

TEST(SceneGraph, shadow_light_is_never_black) {
    ShadowFixture fixture;
    fixture.addLight(TestLight(glm::vec3(0.5f, 0.0f, 0.0f), 3.0f).black());
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    EXPECT_FALSE(fixture.shadowAt().has_value());

    fixture.addLight(TestLight(glm::vec3(4.0f, 0.0f, 0.0f), 6.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(4.0f, 0.0f, 0.0f));
}

TEST(SceneGraph, shadow_light_reaches_as_far_as_its_radius_in_plan_and_ignores_height) {
    ShadowFixture fixture;
    fixture.addLight(TestLight(glm::vec3(3.0f, 4.0f, 50.0f), 5.0f));
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(3.0f, 4.0f, 50.0f));

    ShadowFixture other;
    other.addLight(TestLight(glm::vec3(3.0f, 4.5f, 0.0f), 5.0f));
    other.scene->setShadowPoint(glm::vec3(0.0f));
    EXPECT_FALSE(other.shadowAt().has_value());
}

TEST(SceneGraph, shadow_light_must_be_flagged_sized_and_reach_creatures) {
    ShadowFixture fixture;
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 0.0f));
    fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 5.0f).unflagged());
    fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 5.0f).withType(0));
    EXPECT_FALSE(fixture.shadowAt().has_value());

    fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 5.0f).withType(0).affectingDynamic());
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
}

TEST(SceneGraph, shadow_light_is_ranked_by_priority_then_type_then_ratio) {
    {
        // Priority comes before how deep the point lies inside.
        ShadowFixture fixture;
        fixture.scene->setShadowPoint(glm::vec3(0.0f));
        fixture.addLight(TestLight(glm::vec3(9.0f, 0.0f, 0.0f), 10.0f).withPriority(1));
        fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 10.0f).withPriority(3));
        EXPECT_EQ(fixture.shadowAt(), glm::vec3(9.0f, 0.0f, 0.0f));
    }
    for (int type : {1, 2}) {
        // Types 1 and 2 come before type 0 at equal priority.
        ShadowFixture fixture;
        fixture.scene->setShadowPoint(glm::vec3(0.0f));
        fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 10.0f).withType(0).affectingDynamic());
        fixture.addLight(TestLight(glm::vec3(9.0f, 0.0f, 0.0f), 10.0f).withType(type));
        EXPECT_EQ(fixture.shadowAt(), glm::vec3(9.0f, 0.0f, 0.0f));
    }
    {
        // At equal priority and type the lower ratio wins.
        ShadowFixture fixture;
        fixture.scene->setShadowPoint(glm::vec3(0.0f));
        fixture.addLight(TestLight(glm::vec3(5.0f, 0.0f, 0.0f), 10.0f));
        fixture.addLight(TestLight(glm::vec3(0.0f, 2.0f, 0.0f), 10.0f));
        EXPECT_EQ(fixture.shadowAt(), glm::vec3(0.0f, 2.0f, 0.0f));
    }
    {
        // A better ranked light without the shadow flag is skipped.
        ShadowFixture fixture;
        fixture.scene->setShadowPoint(glm::vec3(0.0f));
        fixture.addLight(TestLight(glm::vec3(1.0f, 0.0f, 0.0f), 10.0f).withPriority(1).unflagged());
        fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 10.0f).withPriority(3));
        EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
    }
}

TEST(SceneGraph, shadow_light_is_chosen_around_the_camera_while_there_is_no_leader) {
    ShadowFixture fixture;
    fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 6.0f));
    fixture.addLight(TestLight(glm::vec3(20.0f, 0.0f, 0.0f), 30.0f));
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    fixture.moveCamera(glm::vec3(19.0f, 0.0f, 0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));

    fixture.scene->clearShadowPoint();
    // The light the camera was in is chosen once the old one has faded out.
    for (int i = 0; i < 10; ++i) {
        fixture.scene->update(0.1f);
    }
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(20.0f, 0.0f, 0.0f));
}

TEST(SceneGraph, shadow_light_changes_when_the_leader_moves_to_another_light) {
    ShadowFixture fixture;
    fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 6.0f));
    fixture.addLight(TestLight(glm::vec3(52.0f, 0.0f, 0.0f), 6.0f));
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    for (int i = 0; i < 10; ++i) {
        fixture.scene->update(0.1f);
    }
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));

    fixture.scene->setShadowPoint(glm::vec3(50.0f, 0.0f, 0.0f));
    for (int i = 0; i < 10; ++i) {
        fixture.scene->update(0.1f);
    }
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(52.0f, 0.0f, 0.0f));
}

TEST(SceneGraph, shadow_light_of_a_model_the_camera_culls_still_counts) {
    ShadowFixture fixture;
    auto &model = fixture.addLight(TestLight(glm::vec3(2.0f, 0.0f, 0.0f), 6.0f));
    model.setDrawDistance(10.0f);
    fixture.scene->setShadowPoint(glm::vec3(0.0f));
    fixture.moveCamera(glm::vec3(0.0f, 1.0f, 0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));

    fixture.moveCamera(glm::vec3(0.0f, 500.0f, 0.0f));
    EXPECT_EQ(fixture.shadowAt(), glm::vec3(2.0f, 0.0f, 0.0f));
    EXPECT_TRUE(model.isCulled());
}

namespace {

std::shared_ptr<Model> makeFountainEmitterModel(const std::string &name) {
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto emitter = std::make_shared<ModelNode::Emitter>();
    emitter->updateMode = ModelNode::Emitter::UpdateMode::Fountain;
    emitter->renderMode = ModelNode::Emitter::RenderMode::Normal;
    auto emitterNode = std::make_shared<ModelNode>(1, "fountain", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    emitterNode->setEmitter(emitter);
    emitterNode->floatTracks()[ControllerTypes::birthrate].add(0.0f, 10.0f);
    emitterNode->floatTracks()[ControllerTypes::lifeExp].add(0.0f, 1.0f);
    rootNode->addChild(emitterNode);
    auto model = std::make_shared<Model>(name, 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    return model;
}

std::shared_ptr<ModelNode> makeGrassAabbNode() {
    auto aabbNode = std::make_shared<ModelNode>(0, "aabb", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto triMesh = std::make_shared<ModelNode::TriangleMesh>();
    triMesh->mesh = std::make_shared<Mesh>(
        std::vector<Mesh::Vertex>(),
        Mesh::VertexLayoutBuilder().stride(3 * sizeof(float)).offPosition(0).build(),
        std::vector<Mesh::Face>());
    aabbNode->setMesh(triMesh);
    return aabbNode;
}

} // namespace

TEST(SceneGraph, clear_sweeps_unreferenced_roots_children_and_pools_while_preserving_externally_held_subtrees) {
    GraphFixture fixture;
    auto emitterModel = makeFountainEmitterModel("emitter_model");
    auto aabbNode = makeGrassAabbNode();

    // Externally held model (simulating a surviving party member) with an emitter particle pool.
    auto survivorModel = fixture.scene->newModel(emitterModel, ModelUsage::Creature);
    fixture.scene->addRoot(survivorModel);
    const size_t survivorNodeCount = fixture.scene->nodeCount();
    ASSERT_EQ(static_cast<size_t>(3 + kMaxParticles), survivorNodeCount);

    // Transient model and grass roots with no external owners once added to the scene.
    std::weak_ptr<SceneNode> transientWeak;
    std::weak_ptr<SceneNode> grassWeak;
    {
        auto transientModel = fixture.scene->newModel(emitterModel, ModelUsage::Placeable);
        transientWeak = transientModel;
        fixture.scene->addRoot(std::move(transientModel));

        auto grass = fixture.scene->newGrass(GrassProperties(), *aabbNode);
        grassWeak = grass;
        fixture.scene->addRoot(std::move(grass));
    }

    auto camera = fixture.scene->newCamera();
    camera->setPerspectiveProjection(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
    fixture.scene->setActiveCamera(camera.get());
    ASSERT_GT(fixture.scene->nodeCount(), survivorNodeCount + 2048u);

    fixture.scene->clear();

    EXPECT_TRUE(transientWeak.expired());
    EXPECT_TRUE(grassWeak.expired());
    // Only the externally held model subtree (including its pooled particles) and camera remain.
    EXPECT_EQ(survivorNodeCount + 1u, fixture.scene->nodeCount());

    // Re-attaching the surviving model and stepping it uses its preserved particle pool safely.
    survivorModel->setCullingEnabled(false);
    fixture.scene->addRoot(survivorModel);
    fixture.scene->update(0.2f);
    auto *survivorEmitter = static_cast<EmitterSceneNode *>(survivorModel->getNodeByName("fountain"));
    ASSERT_NE(nullptr, survivorEmitter);
    EXPECT_FALSE(survivorEmitter->children().empty());

    fixture.scene->setActiveCamera(nullptr);
    camera.reset();
    survivorModel.reset();
    fixture.scene->clear();
    EXPECT_EQ(0u, fixture.scene->nodeCount());
}

TEST(SceneGraph, sweep_preserves_externally_held_grass_cluster_pool_and_frees_when_released) {
    GraphFixture fixture;
    auto aabbNode = makeGrassAabbNode();

    auto grass = fixture.scene->newGrass(GrassProperties(), *aabbNode);
    const size_t grassNodeCount = fixture.scene->nodeCount();
    ASSERT_GT(grassNodeCount, 1u);

    // Not registered as a root, only held externally: grass and all pooled clusters stay alive.
    fixture.scene->clear();
    EXPECT_EQ(grassNodeCount, fixture.scene->nodeCount());

    std::weak_ptr<SceneNode> grassWeak = grass;
    grass.reset();
    fixture.scene->sweepUnreferenced();
    EXPECT_TRUE(grassWeak.expired());
    EXPECT_EQ(0u, fixture.scene->nodeCount());
}

// v0.2.18 hang on load: SoundSceneNode::update called SceneNode::update, which
// dispatched back to SoundSceneNode::updateWithPose -> update in an infinite
// tail-call loop on the first presentation update of any area with sound roots.
TEST(SceneGraph, sound_root_updates_without_recursing) {
    GraphFixture fixture;
    auto camera = fixture.scene->newCamera();
    camera->setPerspectiveProjection(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
    fixture.scene->setActiveCamera(camera.get());

    auto sound = fixture.scene->newSound();
    fixture.scene->addRoot(sound);

    sound->update(1.0f / 30.0f);
    sound->updateWithPose(1.0f / 30.0f, false);
    sound->updateWithPose(1.0f / 30.0f, true);
    fixture.scene->updatePresentation(1.0f / 30.0f);
    fixture.scene->update(1.0f / 30.0f);

    EXPECT_TRUE(sound->isAudibilityKnown());
}
