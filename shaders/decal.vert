// SakuraEngine -- projected decal, vertex stage.
//
// One unit quad in decal space, transformed by a per-decal matrix pushed by the renderer. The quad
// sits a hair above the surface it decorates, so depth test LEQUAL keeps it from z-fighting while it
// still clips against geometry in front of it.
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

layout(push_constant) uniform DecalPush {
    mat4 decalToWorld;
    vec4 tint;              // rgb = colour, a = opacity
    vec4 params;            // x = shape id
} decal;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec2 outDecalPoint;
layout(location = 2) flat out uint outShape;

void main() {
    const vec2 kQuad[6] = vec2[](
        vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0),
        vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));
    const vec2 point = kQuad[gl_VertexIndex];
    const vec4 world = decal.decalToWorld * vec4(point, 0.0, 1.0);
    outWorldPos = world.xyz;
    outDecalPoint = point;
    outShape = uint(max(decal.params.x, 0.0));
    gl_Position = scene.viewProj * world;
}
