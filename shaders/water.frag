// SakuraEngine -- stylized water plane, fragment stage.
//
// Fresnel reflection of the sky dome, a tinted body colour, a tight anime sun highlight, and Gerstner
// Jacobian foam. All four pieces mirror renderer::waterNormal / waterFoam / shadeWater so the shipped
// frame and `--capture-postfx` agree. The stage itself is left dry: fragments inside the pedestal
// footprint are discarded, which turns the plane into the flooded plain around the stage.
#version 450

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec2 inPoint;

layout(set = 0, binding = 4) uniform sampler2D vtResolvedTex;  // GPU virtual-texture resolve
layout(set = 0, binding = 5) uniform sampler2D envRadianceTex;  // prefiltered environment radiance
layout(set = 0, binding = 6) uniform sampler2D envIrradianceTex;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGBuffer;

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


// --- shared environment helpers (same constants as renderer::directionToEquirect) -------------
vec2 dirToEquirect(vec3 dir) {
    const vec3 d = normalize(dir);
    return vec2(fract(0.5 + atan(d.z, d.x) * 0.15915494309), clamp(0.5 - asin(clamp(d.y, -1.0, 1.0)) * 0.31830988618, 0.0, 1.0));
}
vec3 environmentRadiance(sampler2D envMap, vec3 dir, float roughness, float maxLod) {
    return textureLod(envMap, dirToEquirect(dir), clamp(roughness, 0.0, 1.0) * maxLod).rgb;
}
vec3 environmentIrradiance(sampler2D envMap, vec3 normal) {
    return texture(envMap, dirToEquirect(normal)).rgb;
}

const vec2 kWaveDir0 = vec2(1.0, 0.0);
const float kWaveAmp0 = 0.10;
const float kWaveLen0 = 6.0;
const float kWaveSpeed0 = 1.1;
const float kWaveSteep0 = 0.35;

const vec2 kWaveDir1 = vec2(0.0, 1.0);
const float kWaveAmp1 = 0.07;
const float kWaveLen1 = 3.8;
const float kWaveSpeed1 = 1.5;
const float kWaveSteep1 = 0.30;

const vec2 kWaveDir2 = vec2(0.70710678, 0.70710678);
const float kWaveAmp2 = 0.04;
const float kWaveLen2 = 2.2;
const float kWaveSpeed2 = 2.0;
const float kWaveSteep2 = 0.25;

// WaterSettings defaults from PostProcessStack.hpp.
const vec3 kDeepColor = vec3(0.02, 0.09, 0.12);
const vec3 kShallowColor = vec3(0.10, 0.42, 0.44);
const vec3 kFoamColor = vec3(0.92, 0.94, 0.90);
const float kFoamThreshold = 0.62;
const float kStageHalfSize = 7.6; // pedestal is 14 m across; keep it out of the water

float wavePhase(vec2 dir, float wavelength, float speed, vec2 point, float time) {
    const float k = 6.2831853 / max(wavelength, 0.1);
    return k * dot(dir, point) - speed * k * time;
}

vec3 waterNormal(vec2 point, float time) {
    vec2 gradient = vec2(0.0);
    const float slope0 = kWaveAmp0 * (6.2831853 / kWaveLen0) * cos(wavePhase(kWaveDir0, kWaveLen0, kWaveSpeed0, point, time));
    const float slope1 = kWaveAmp1 * (6.2831853 / kWaveLen1) * cos(wavePhase(kWaveDir1, kWaveLen1, kWaveSpeed1, point, time));
    const float slope2 = kWaveAmp2 * (6.2831853 / kWaveLen2) * cos(wavePhase(kWaveDir2, kWaveLen2, kWaveSpeed2, point, time));
    gradient += slope0 * kWaveDir0;
    gradient += slope1 * kWaveDir1;
    gradient += slope2 * kWaveDir2;
    return normalize(vec3(-gradient.x, 1.0, -gradient.y));
}

float waterFoam(vec2 point, float time) {
    const float pinch0 = kWaveSteep0 * kWaveAmp0 * (6.2831853 / kWaveLen0) * sin(wavePhase(kWaveDir0, kWaveLen0, kWaveSpeed0, point, time));
    const float pinch1 = kWaveSteep1 * kWaveAmp1 * (6.2831853 / kWaveLen1) * sin(wavePhase(kWaveDir1, kWaveLen1, kWaveSpeed1, point, time));
    const float pinch2 = kWaveSteep2 * kWaveAmp2 * (6.2831853 / kWaveLen2) * sin(wavePhase(kWaveDir2, kWaveLen2, kWaveSpeed2, point, time));
    return clamp(pinch0 + pinch1 + pinch2, 0.0, 1.0);
}

void main() {
    if (abs(inPoint.x) < kStageHalfSize && abs(inPoint.y) < kStageHalfSize) discard;

    const float time = scene.envParams.x;
    const vec3 normal = waterNormal(inPoint, time);
    const vec3 toCamera = normalize(scene.cameraPos.xyz - inWorldPos);
    const float cosTheta = clamp(dot(normal, toCamera), 0.0, 1.0);
    const float fresnel = 0.02 + 0.98 * pow(1.0 - cosTheta, 5.0);

    // Reflection: the sky dome sampled along the view ray's vertical component.
    const vec3 reflected = reflect(-toCamera, normal);
    const vec3 sky = mix(scene.skyHorizonColor.rgb, scene.skyTopColor.rgb, clamp(reflected.y, 0.0, 1.0));
    const vec3 body = mix(kDeepColor, kShallowColor, pow(cosTheta, 0.6));
    vec3 color = sky * fresnel + body * (1.0 - fresnel);

    // Tight Blinn highlight: the anime "glint" band on the crests.
    const vec3 lightDirection = normalize(scene.lightDir.xyz);
    const vec3 halfVector = normalize(lightDirection + toCamera);
    const float glint = pow(clamp(dot(normal, halfVector), 0.0, 1.0), 220.0);
    color += scene.lightColor.rgb * glint * 1.6;

    const float foam = smoothstep(kFoamThreshold, kFoamThreshold + 0.16, waterFoam(inPoint, time));
    color = mix(color, kFoamColor, foam);

    // Fine surface detail comes from the virtual texture: the page table is resolved on the GPU
    // (shaders/vt_sample.comp) from the residency map the CPU built, so this sample is what proves
    // the VT path can actually shade. Scrolled with time so the tiles are readable in motion.
    const vec3 detail = texture(vtResolvedTex, inPoint * 0.045 + vec2(time * 0.004, time * 0.006)).rgb;
    color *= 0.80 + 0.40 * detail;

    const float viewDistance = length(scene.cameraPos.xyz - inWorldPos);
    outColor = vec4(color, 1.0);
    // Same G-buffer contract as vrm.frag: rgb = world normal, a = linear view distance.
    outGBuffer = vec4(normal, viewDistance);
}
