#version 450

// Second billboard pass: same camera-facing quad as billboard.vert, but it also carries the world
// position through to the fragment stage, because the fragment stage is where the depth test happens.

layout(set = 0, binding = 0) uniform SceneUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 lightViewProj;
    vec4 cameraPos;
} scene;

layout(push_constant) uniform BillboardPC {
    vec4 posSize;
    vec4 colorTint;
    vec4 params;
} bb;

layout(location = 0) out vec2 outUV;
layout(location = 1) out vec4 outTint;
layout(location = 2) out vec3 outWorld;

void main() {
    const vec2 kCorners[6] = vec2[](
        vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0),
        vec2(-1.0, -1.0), vec2( 1.0,  1.0), vec2(-1.0,  1.0)
    );
    const vec2 kUVs[6] = vec2[](
        vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(1.0, 0.0),
        vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(0.0, 0.0)
    );

    vec2 corner = kCorners[gl_VertexIndex % 6];
    float c = cos(bb.params.x);
    float s = sin(bb.params.x);
    vec2 rotCorner = vec2(corner.x * c - corner.y * s, corner.x * s + corner.y * c);
    rotCorner.x *= max(0.2, bb.params.y);

    vec3 camRight = vec3(scene.view[0][0], scene.view[1][0], scene.view[2][0]);
    vec3 camUp = vec3(scene.view[0][1], scene.view[1][1], scene.view[2][1]);
    vec3 worldPos = bb.posSize.xyz + (camRight * rotCorner.x + camUp * rotCorner.y) * bb.posSize.w;
    outUV = kUVs[gl_VertexIndex % 6];
    outTint = bb.colorTint;
    outWorld = worldPos;
    gl_Position = scene.viewProj * vec4(worldPos, 1.0);
}
