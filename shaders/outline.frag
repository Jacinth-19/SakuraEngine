#version 450

layout(location = 0) in vec2 inUV;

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

layout(set = 2, binding = 1) uniform sampler2D baseColorTex;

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

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGBuffer;

void main() {
    vec4 baseSample = texture(baseColorTex, inUV) * mat.baseColorFactor;
    if (mat.flags.y == 1u && baseSample.a < mat.params0.z) discard;
    int vfxType = int(pc.vfxParams.x + 0.5);
    if (vfxType == 1 || vfxType == 2 || (vfxType == 3 && pc.vfxParams.y > 0.35)) discard;
    outGBuffer = vec4(0.0, 1.0, 0.0, 50.0);
    if (pc.pad0 != 0u) {
        outColor = vec4(scene.selectionOutline.rgb * 1.25, 1.0);
        return;
    }
    vec3 col = mix(mat.outlineColorFactor.rgb, scene.outlineOverride.rgb, scene.outlineOverride.a);
    outColor = vec4(col, 1.0);
}
