#version 450

layout(location = 0) out vec2 outUV;

const vec2 kVerts[3] = vec2[](
    vec2(-1.0, -1.0),
    vec2( 3.0, -1.0),
    vec2(-1.0,  3.0)
);

void main() {
    vec2 p = kVerts[gl_VertexIndex];
    outUV = p * 0.5 + 0.5;
    gl_Position = vec4(p, 0.0, 1.0);
}
