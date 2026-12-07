// An environment map is looked up as the original's fixed-function reflection
// texgen looks it up: in eye space, with no texture matrix (GL_REFLECTION_MAP
// for a cube map, GL_SPHERE_MAP for a 2D map). The game's maps are made for
// that: CM_SpecMap and CM_BareMetal repeat one highlight on all six faces, so
// in eye space a surface facing the camera catches one highlight that holds
// still as the camera turns. Looked up in world space, every face's copy and
// every face seam lands somewhere on a creature, and they sweep over its
// polygons as it or the camera moves (shiny, flashing aliens and Sith).
//
// worldR is the reflection of the view ray off the surface, in world space.
// The view's rotation turns it into the eye-space reflection that texgen
// computes from the eye-space vertex and normal.
vec3 envMapEyeReflection(vec3 worldR) {
    return normalize(mat3(uView) * worldR);
}

// Room geometry keeps the world-space lookup it had before. In eye space every
// wall or floor polygon facing the camera catches the same middle of the map,
// so a map such as CM_BareMetal, which retextures of the rooms name in their
// TXI, washed whole polygons over in one flat colour (Taris Upper City).
vec4 sampleWorldEnvMap(sampler2D tex2D, samplerCube texCube, vec3 worldR) {
    if (isFeatureEnabled(FEATURE_ENVMAPCUBE)) {
        return texture(texCube, worldR);
    }
    vec3 d = normalize(-worldR);
    vec2 uv = vec2(
        0.5 + atan(d.x, d.z) / (2.0 * PI),
        0.5 - asin(d.y) / PI);
    return texture(tex2D, uv);
}

vec4 sampleEnvMap(sampler2D tex2D, samplerCube texCube, vec3 worldR) {
    if (isFeatureEnabled(FEATURE_STATIC)) {
        return sampleWorldEnvMap(tex2D, texCube, worldR);
    }
    vec3 R = envMapEyeReflection(worldR);
    if (isFeatureEnabled(FEATURE_ENVMAPCUBE)) {
        return texture(texCube, R);
    }
    // GL_SPHERE_MAP: m = 2 * |R + (0, 0, 1)|.
    float m = 2.0 * sqrt(R.x * R.x + R.y * R.y + (R.z + 1.0) * (R.z + 1.0));
    return texture(tex2D, R.xy / max(m, 1e-4) + 0.5);
}
