#version 450

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inColor;
layout(location = 4) in uvec4 inJoints;
layout(location = 5) in vec4 inWeights;

struct PointLightData {
    vec4 posRadius;
    vec4 colorInt;
};

struct AreaLightData {
    vec4 centerWidth;
    vec4 normalHeight;
    vec4 rightAxis;
    vec4 colorInt;
};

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
    uvec4 lightCounts;
    PointLightData pointLights[6];
    AreaLightData areaLights[4];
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
    uint pad0;         // outline-selection flag
    uint toonParams;   // 1 = apply the 2D SDF face shadow (mirrors Scene.hpp)
    vec4 vfxParams;
    vec4 vfxTint;
} pc;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outWorldNormal;
layout(location = 2) out vec2 outUV;
layout(location = 3) out vec4 outColor;
layout(location = 4) out vec3 outViewNormal;
layout(location = 5) out vec4 outLightClipPos;
layout(location = 6) out float outDebugWeight;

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
    float dbgW = 0.0;
    if (pc.hasSkin != 0u) {
        modelMat =
            inWeights.x * skinBuf.joints[pc.skinOffset + inJoints.x] +
            inWeights.y * skinBuf.joints[pc.skinOffset + inJoints.y] +
            inWeights.z * skinBuf.joints[pc.skinOffset + inJoints.z] +
            inWeights.w * skinBuf.joints[pc.skinOffset + inJoints.w];
        // Preserve the instance transform for crowd offsets and scene placement.
        modelMat = pc.model * modelMat;

        uint selJ = scene.debugParams.y;
        if (inJoints.x == selJ) dbgW += inWeights.x;
        if (inJoints.y == selJ) dbgW += inWeights.y;
        if (inJoints.z == selJ) dbgW += inWeights.z;
        if (inJoints.w == selJ) dbgW += inWeights.w;
    }

    vec4 worldPos = modelMat * vec4(pos, 1.0);
    mat3 normalMat = transpose(inverse(mat3(modelMat)));
    vec3 worldNrm = normalize(normalMat * nrm);

    outWorldPos = worldPos.xyz;
    outWorldNormal = worldNrm;
    outUV = inUV;
    outColor = inColor;
    outViewNormal = normalize(mat3(scene.view) * worldNrm);
    outLightClipPos = scene.lightViewProj * worldPos;
    outDebugWeight = dbgW;

    gl_Position = scene.viewProj * worldPos;
}
