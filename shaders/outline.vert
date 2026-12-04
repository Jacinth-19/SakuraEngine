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
    vec4 renderParams0;     // y = outline multiplier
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

layout(set = 2, binding = 0) uniform MaterialUBO {
    vec4 baseColorFactor;
    vec4 shadeColorFactor;
    vec4 rimColorFactor;
    vec4 emissiveFactor;
    vec4 outlineColorFactor;
    vec4 params0;
    vec4 params1;
    uvec4 flags;
} mat;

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
    vec3 nrm = inNormal;
    for (uint i = 0u; i < pc.activeMorphCount; ++i) {
        uvec2 pair = activeMorphBuf.pairs[pc.morphWeightOffset + i];
        uint targetIdx = pair.x;
        float weight = uintBitsToFloat(pair.y);
        uint baseIdx = (pc.morphDeltaOffset + targetIdx * pc.vertexCount + uint(gl_VertexIndex)) * 2u;
        pos += morphBuf.deltas[baseIdx].xyz * weight;
        nrm += morphBuf.deltas[baseIdx + 1u].xyz * weight;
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

    vec4 worldPos = modelMat * vec4(pos, 1.0);
    mat3 normalMat = transpose(inverse(mat3(modelMat)));
    vec3 worldNrm = normalize(normalMat * nrm);

    float width = mat.outlineColorFactor.w * scene.renderParams0.y * max(inColor.r, 0.0);
    float zBias = inColor.g;
    float mode = mat.params1.z;
    if (pc.pad0 != 0u) {
        float dist = length(scene.cameraPos.xyz - worldPos.xyz);
        float selW = max(0.0055, dist * 0.0028) * scene.selectionOutline.w;
        worldPos.xyz += worldNrm * selW;
    } else if (mode > 1.5) {
        float dist = length(scene.cameraPos.xyz - worldPos.xyz);
        worldPos.xyz += worldNrm * width * dist * 0.35;
    } else if (mode > 0.5) {
        worldPos.xyz += worldNrm * width;
    }

    outUV = inUV;
    vec4 clip = scene.viewProj * worldPos;
    clip.z += zBias * clip.w;
    gl_Position = clip;
}
