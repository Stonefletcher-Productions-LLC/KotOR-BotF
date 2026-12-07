#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "embedded.h"

TEST(OITModelShader, transparent_material_keeps_authored_alpha_and_lighting) {
    const std::string shader = reone::testfixtures::oitModelShader;
    ASSERT_FALSE(shader.empty());

    auto textureAlpha = shader.find("float diffuseAlpha = mainTexSample.a;");
    auto applyTextureAlpha = shader.find("objectAlpha *= diffuseAlpha;");
    auto lightLoop = shader.find("for (int i = 0; i < uNumLights; ++i)");
    auto litColor = shader.find("vec3 objectColor = lighting * uColor.rgb * diffuseColor;");
    auto applyAuthoredAlpha = shader.find("objectColor *= objectAlpha;");
    auto encodeContribution = shader.find("objectAlpha = clamp(rgbToLuma(objectColor), 0.0, 1.0);");

    EXPECT_NE(std::string::npos, textureAlpha);
    EXPECT_NE(std::string::npos, applyTextureAlpha);
    EXPECT_NE(std::string::npos, lightLoop);
    EXPECT_NE(std::string::npos, litColor);
    EXPECT_NE(std::string::npos, applyAuthoredAlpha);
    EXPECT_NE(std::string::npos, encodeContribution);
    EXPECT_LT(textureAlpha, applyTextureAlpha);
    EXPECT_LT(lightLoop, litColor);
    EXPECT_LT(litColor, applyAuthoredAlpha);
    EXPECT_LT(applyAuthoredAlpha, encodeContribution);

    // The old path replaced texture alpha with RGB luminance before lighting,
    // which made a blue additive texture visible even under zero light.
    EXPECT_EQ(std::string::npos, shader.find("diffuseAlpha = rgbToLuma(mainTexSample.rgb);"));
}

// Shiny creatures: environment maps are looked up in eye space, as the
// original's fixed-function reflection texgen does (GL_REFLECTION_MAP /
// GL_SPHERE_MAP with no texture matrix), not in world space. The game's
// CM_SpecMap and CM_BareMetal repeat one highlight on all six faces; looked up
// in world space, the copies and the face seams sweep over a creature's
// polygons as it or the camera moves.
TEST(EnvMapShader, looks_up_environment_maps_in_eye_space) {
    const std::string include = reone::testfixtures::envMapShaderInclude;
    ASSERT_FALSE(include.empty());

    auto toEye = include.find("normalize(mat3(uView) * worldR)");
    auto eyeR = include.find("vec3 R = envMapEyeReflection(worldR);");
    auto cube = include.find("return texture(texCube, R);");
    auto sphere = include.find("float m = 2.0 * sqrt(R.x * R.x + R.y * R.y + (R.z + 1.0) * (R.z + 1.0));");
    EXPECT_NE(std::string::npos, toEye);
    EXPECT_NE(std::string::npos, eyeR);
    EXPECT_NE(std::string::npos, cube);
    EXPECT_NE(std::string::npos, sphere);
    EXPECT_LT(eyeR, cube);
    EXPECT_LT(eyeR, sphere);

}

// Pink slabs: room geometry keeps the world-space lookup. In eye space a map
// such as CM_BareMetal, named by retextures of the rooms, washed each wall or
// floor polygon facing the camera over in one flat colour. Rooms are drawn
// with FEATURE_STATIC; creatures are not, and keep the eye-space lookup.
TEST(EnvMapShader, room_geometry_keeps_the_world_space_lookup) {
    const std::string include = reone::testfixtures::envMapShaderInclude;
    ASSERT_FALSE(include.empty());

    auto sample = include.find("vec4 sampleEnvMap(");
    auto staticBranch = include.find("if (isFeatureEnabled(FEATURE_STATIC)) {", sample);
    auto world = include.find("return sampleWorldEnvMap(tex2D, texCube, worldR);", sample);
    auto eyeR = include.find("vec3 R = envMapEyeReflection(worldR);", sample);
    ASSERT_NE(std::string::npos, sample);
    ASSERT_NE(std::string::npos, staticBranch);
    ASSERT_NE(std::string::npos, world);
    ASSERT_NE(std::string::npos, eyeR);
    EXPECT_LT(staticBranch, world);
    EXPECT_LT(world, eyeR);

    auto worldLookup = include.find("vec4 sampleWorldEnvMap(");
    ASSERT_NE(std::string::npos, worldLookup);
    EXPECT_NE(std::string::npos, include.find("return texture(texCube, worldR);", worldLookup));
    EXPECT_NE(std::string::npos, include.find("0.5 + atan(d.x, d.z) / (2.0 * PI)", worldLookup));
}

TEST(EnvMapShader, model_shaders_add_the_reflection_masked_by_texture_alpha) {
    // Retail adds the reflection over the lit texture, weighted by one minus
    // the texture's alpha; only where it is looked up changes.
    const std::string retro = reone::testfixtures::retroOpaqueModelShader;
    const std::string oit = reone::testfixtures::oitModelShader;
    ASSERT_FALSE(retro.empty());
    ASSERT_FALSE(oit.empty());

    auto retroR = retro.find("vec3 R = reflect(-viewDir, normal);");
    auto retroSample = retro.find("sampleEnvMap(sEnvMap, sEnvMapCube, R)");
    auto retroAdd = retro.find("color += envmapSample.rgb * (1.0 - mainTexSample.a) * envScale;");
    EXPECT_NE(std::string::npos, retroR);
    EXPECT_NE(std::string::npos, retroSample);
    EXPECT_NE(std::string::npos, retroAdd);
    EXPECT_LT(retroR, retroSample);
    EXPECT_LT(retroSample, retroAdd);

    auto oitR = oit.find("vec3 R = reflect(I, normal);");
    auto oitSample = oit.find("sampleEnvMap(sEnvMap, sEnvMapCube, R)");
    auto oitAdd = oit.find("objectColor += envmapSample.rgb * (1.0 - diffuseAlpha);");
    EXPECT_NE(std::string::npos, oitR);
    EXPECT_NE(std::string::npos, oitSample);
    EXPECT_NE(std::string::npos, oitAdd);
    EXPECT_LT(oitR, oitSample);
    EXPECT_LT(oitSample, oitAdd);
}

namespace {

// The shader's math, on the CPU: the world reflection turned by the view.
glm::vec3 envMapEyeReflection(const glm::mat4 &view, const glm::vec3 &worldR) {
    return glm::normalize(glm::mat3(view) * worldR);
}

glm::vec3 worldReflection(const glm::vec3 &cameraPos, const glm::vec3 &surfacePos, const glm::vec3 &normal) {
    return glm::reflect(glm::normalize(surfacePos - cameraPos), glm::normalize(normal));
}

glm::vec2 sphereMapUV(const glm::vec3 &R) {
    float m = 2.0f * std::sqrt(R.x * R.x + R.y * R.y + (R.z + 1.0f) * (R.z + 1.0f));
    return glm::vec2(R.x, R.y) / std::max(m, 1e-4f) + 0.5f;
}

void expectNear(const glm::vec3 &expected, const glm::vec3 &actual) {
    EXPECT_NEAR(expected.x, actual.x, 1e-4f);
    EXPECT_NEAR(expected.y, actual.y, 1e-4f);
    EXPECT_NEAR(expected.z, actual.z, 1e-4f);
}

} // namespace

TEST(EnvMapShader, eye_reflection_matches_fixed_function_reflection_texgen) {
    // GL_REFLECTION_MAP reflects the eye-space vertex direction off the
    // eye-space normal. Turning the world reflection by the view gives the same.
    const glm::vec3 camera(3.0f, -4.0f, 1.8f);
    const glm::mat4 view = glm::lookAt(camera, glm::vec3(0.5f, 0.2f, 1.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    const glm::vec3 surface(0.4f, 0.1f, 1.2f);
    const glm::vec3 normal = glm::normalize(glm::vec3(0.3f, -0.8f, 0.5f));

    glm::vec3 eyePos(view * glm::vec4(surface, 1.0f));
    glm::vec3 eyeNormal = glm::normalize(glm::mat3(view) * normal);
    glm::vec3 texgen = glm::reflect(glm::normalize(eyePos), eyeNormal);

    expectNear(texgen, envMapEyeReflection(view, worldReflection(camera, surface, normal)));
}

TEST(EnvMapShader, a_surface_facing_the_camera_reflects_the_same_spot_as_the_camera_circles_it) {
    // A creature's chest facing the camera keeps its highlight as the camera
    // orbits; in world space it slid across the cube map's faces and seams.
    const glm::vec3 target(0.0f, 0.0f, 1.0f);
    glm::vec3 firstWorldR(0.0f);
    bool worldRMoved = false;
    for (float yaw = 0.0f; yaw < glm::two_pi<float>(); yaw += 0.5f) {
        glm::vec3 camera = target + 3.0f * glm::vec3(std::cos(yaw), std::sin(yaw), 0.0f);
        glm::mat4 view = glm::lookAt(camera, target, glm::vec3(0.0f, 0.0f, 1.0f));
        glm::vec3 facing = glm::normalize(camera - target);
        glm::vec3 worldR = worldReflection(camera, target, facing);
        if (yaw == 0.0f) {
            firstWorldR = worldR;
        } else if (glm::length(worldR - firstWorldR) > 0.1f) {
            worldRMoved = true;
        }
        glm::vec3 eyeR = envMapEyeReflection(view, worldR);
        expectNear(glm::vec3(0.0f, 0.0f, 1.0f), eyeR);
        glm::vec2 uv = sphereMapUV(eyeR);
        EXPECT_NEAR(0.5f, uv.x, 1e-4f);
        EXPECT_NEAR(0.5f, uv.y, 1e-4f);
    }
    EXPECT_TRUE(worldRMoved);
}
