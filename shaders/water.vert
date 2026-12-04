// SakuraEngine -- stylized water plane, vertex stage.
//
// The grid is generated from gl_VertexIndex (no vertex buffer, one draw call) and displaced by the
// same three Gerstner waves the capture uses, with the same constants as
// renderer::waterHeight (src/renderer/PostProcessStack.cpp) -- so the demo scene and
// `--capture-postfx` cannot drift apart.
#version 450

layout(set = 0, binding = 0) uniform SceneUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 lightViewProj;
    vec4 cameraPos;
    vec4 lightDir;
    vec4 lightColor;
    vec4 fillLightDir;
    vec4 fillLightColor;
    vec4 backLightDir;
    vec4 backLightColor;
    vec4 ambientColor;
    vec4 fogColor;
    vec4 skyTopColor;
    vec4 skyHorizonColor;
    vec4 skyGroundColor;
    vec4 renderParams0;
    vec4 renderParams1;
    vec4 outlineOverride;
    vec4 rimTintOverride;
    vec4 viewportSize;
    uvec4 debugParams;
    vec4 envParams;         // x = elapsed seconds
} scene;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec2 outPoint;

const int kGridQuads = 128;   // 128 x 128 quads = 32 768 triangles from 98 304 indices
const float kExtent = 60.0;   // half-size of the plane, metres
const float kWaterLevel = 0.02;

// The three waves of the capture's stage (GerstnerWave: direction, amplitude, wavelength,
// steepness, speed).
const vec2 kWaveDir0 = vec2(1.0, 0.0);
const float kWaveAmp0 = 0.10;
const float kWaveLen0 = 6.0;
const float kWaveSpeed0 = 1.1;

const vec2 kWaveDir1 = vec2(0.0, 1.0);
const float kWaveAmp1 = 0.07;
const float kWaveLen1 = 3.8;
const float kWaveSpeed1 = 1.5;

const vec2 kWaveDir2 = vec2(0.70710678, 0.70710678);
const float kWaveAmp2 = 0.04;
const float kWaveLen2 = 2.2;
const float kWaveSpeed2 = 2.0;

float wavePhase(vec2 dir, float wavelength, float speed, vec2 point, float time) {
    const float k = 6.2831853 / max(wavelength, 0.1);
    return k * dot(dir, point) - speed * k * time;
}

float waterHeight(vec2 point, float time) {
    return kWaveAmp0 * sin(wavePhase(kWaveDir0, kWaveLen0, kWaveSpeed0, point, time)) +
           kWaveAmp1 * sin(wavePhase(kWaveDir1, kWaveLen1, kWaveSpeed1, point, time)) +
           kWaveAmp2 * sin(wavePhase(kWaveDir2, kWaveLen2, kWaveSpeed2, point, time));
}

void main() {
    const int quad = gl_VertexIndex / 6;
    const int corner = gl_VertexIndex % 6;
    const ivec2 cell = ivec2(quad % kGridQuads, quad / kGridQuads);

    // Two triangles per cell: (0,0) (1,0) (1,1) / (0,0) (1,1) (0,1).
    vec2 local;
    if (corner == 0) local = vec2(0.0, 0.0);
    else if (corner == 1) local = vec2(1.0, 0.0);
    else if (corner == 2) local = vec2(1.0, 1.0);
    else if (corner == 3) local = vec2(0.0, 0.0);
    else if (corner == 4) local = vec2(1.0, 1.0);
    else local = vec2(0.0, 1.0);

    const vec2 uv = (vec2(cell) + local) / float(kGridQuads);
    const vec2 point = (uv * 2.0 - 1.0) * kExtent;
    const float height = waterHeight(point, scene.envParams.x);

    const vec3 world = vec3(point.x, kWaterLevel + height, point.y);
    outWorldPos = world;
    outPoint = point;
    gl_Position = scene.viewProj * vec4(world, 1.0);
}
