#version 450

layout(location = 0) in vec2 inUV;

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

void main() {
    if (mat.flags.y == 1u) {
        float a = texture(baseColorTex, inUV).a * mat.baseColorFactor.a;
        if (a < mat.params0.z) discard;
    }
}
