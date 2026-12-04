#version 450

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

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec4 outLightClipPos;

const vec2 kQuad[6] = vec2[](
    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0),
    vec2(-1.0, -1.0), vec2( 1.0,  1.0), vec2(-1.0,  1.0)
);

void main() {
    vec2 p = kQuad[gl_VertexIndex] * 14.0;
    vec3 world = vec3(p.x, 0.0, p.y);
    outWorldPos = world;
    outLightClipPos = scene.lightViewProj * vec4(world, 1.0);
    gl_Position = scene.viewProj * vec4(world, 1.0);
}
