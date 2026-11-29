#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inColor;
layout(location = 4) in uvec4 inJoints;
layout(location = 5) in vec4 inWeights;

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
    vec4 envParams;
    vec4 selectionOutline;
} scene;

layout(std430, set = 1, binding = 0) readonly buffer SkinMatrices {
    mat4 joints[];
} skinBuf;

layout(std430, set = 1, binding = 1) readonly buffer MorphDeltas {
    vec4 deltas[];
} morphBuf;

layout(std430, set = 1, binding = 2) readonly buffer ActiveMorphs {
    uvec2 pairs[];
} activeMorphBuf;

layout(push_constant) uniform PushConstants {
    mat4 model;
    uint skinOffset;
    uint hasSkin;
    uint vertexCount;
    uint morphDeltaOffset;
    uint morphWeightOffset;
    uint activeMorphCount;
    uint pad0;
    uint pad1;
    vec4 vfxParams;
    vec4 vfxTint;
} pc;

layout(location = 0) out vec2 outUV;

void main() {
    vec3 pos = inPosition;
    for (uint i = 0u; i < pc.activeMorphCount; ++i) {
        uvec2 pair = activeMorphBuf.pairs[pc.morphWeightOffset + i];
        uint targetIdx = pair.x;
        float weight = uintBitsToFloat(pair.y);
        uint baseIdx = (pc.morphDeltaOffset + targetIdx * pc.vertexCount + uint(gl_VertexIndex)) * 2u;
        pos += morphBuf.deltas[baseIdx].xyz * weight;
    }

    mat4 modelMat = pc.model;
    if (pc.hasSkin != 0u) {
        modelMat = pc.model * (
            inWeights.x * skinBuf.joints[pc.skinOffset + inJoints.x] +
            inWeights.y * skinBuf.joints[pc.skinOffset + inJoints.y] +
            inWeights.z * skinBuf.joints[pc.skinOffset + inJoints.z] +
            inWeights.w * skinBuf.joints[pc.skinOffset + inJoints.w]
        );
    }

    outUV = inUV;
    gl_Position = scene.lightViewProj * (modelMat * vec4(pos, 1.0));
}
