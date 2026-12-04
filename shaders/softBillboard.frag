#version 450

// Second billboard pass -- soft particles.
//
// This pass runs after the scene render pass has ended, in its own colour-only pass, so the g-buffer
// is a *sampled* image here instead of an attachment. That is the whole point: the scene pass cannot
// sample the depth it is writing, so a billboard drawn inside it can only cut a hard edge where it
// meets the floor. Here every fragment asks the g-buffer how far the geometry behind it is and fades
// with renderer::softParticleFade.

layout(location = 0) in vec2 inUV;
layout(location = 1) in vec4 inTint;
layout(location = 2) in vec3 inWorld;

layout(set = 0, binding = 0) uniform SceneUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 lightViewProj;
    vec4 cameraPos;
} scene;

// G-buffer: rgb = view normal, a = linear distance from the camera (metres).
layout(set = 1, binding = 0) uniform sampler2D gBufferTex;

layout(push_constant) uniform BillboardPC {
    vec4 posSize;
    vec4 colorTint;
    vec4 params;    // x = rotation, y = width scale, z = shape, w = soft range in metres
} bb;

// Only one output: this pass has a single colour attachment (the scene has already been shaded, so
// there is no g-buffer to write).
layout(location = 0) out vec4 outColor;

// The GLSL half of renderer::softParticleFade -- same function, same constants.
float softParticleFade(float sceneDepth, float particleDepth, float softRange) {
    if (softRange <= 1e-5) return particleDepth < sceneDepth ? 1.0 : 0.0;
    return clamp((sceneDepth - particleDepth) / softRange, 0.0, 1.0);
}

void main() {
    vec2 p = inUV * 2.0 - 1.0;
    // A soft puff: a radial falloff with a slightly ragged rim so it is not a perfect disc.
    float grain = 0.86 + 0.14 * sin(atan(p.y, p.x) * 7.0 + p.x * 5.0);
    float radial = length(p * vec2(1.0, 1.15)) / grain;
    float coverage = 1.0 - smoothstep(0.25, 1.0, radial);
    if (coverage < 0.004) discard;

    vec2 screenUV = gl_FragCoord.xy * vec2(1.0) / vec2(textureSize(gBufferTex, 0));
    float sceneDistance = texture(gBufferTex, screenUV).a;
    if (sceneDistance <= 0.0) sceneDistance = 1e4;  // sky: nothing to fade against
    const float particleDistance = length(inWorld - scene.cameraPos.xyz);
    const float fade = softParticleFade(sceneDistance, particleDistance, bb.params.w);

    float alpha = coverage * inTint.a * fade;
    if (alpha < 0.004) discard;
    outColor = vec4(inTint.rgb, alpha);
}
