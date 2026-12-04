#version 450

layout(location = 0) in vec2 inUV;
layout(location = 1) in vec4 inTint;

layout(set = 1, binding = 1) uniform sampler2D spriteTex;

layout(push_constant) uniform BillboardPC {
    vec4 posSize;
    vec4 colorTint;
    vec4 params;
} bb;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGBuffer;

void main() {
    outGBuffer = vec4(0.0, 1.0, 0.0, 50.0);
    if (bb.params.z > 3.5) {
        float v = clamp(inUV.y, 0.0, 1.0);
        float halfW = mix(0.08, 0.95, v);
        float dx = (inUV.x * 2.0 - 1.0) / halfW;
        float core = exp(-dx * dx * 2.8) * (1.0 - smoothstep(0.04, 1.0, v)) * smoothstep(0.0, 0.08, v);
        if (core < 0.01) discard;
        outColor = vec4(inTint.rgb * (1.35 + core * 0.65), core * inTint.a);
        return;
    }
    if (bb.params.z > 2.5) {
        vec4 tex = texture(spriteTex, inUV);
        float luma = dot(tex.rgb, vec3(0.299, 0.587, 0.114));
        float alpha = luma * inTint.a;
        if (alpha < 0.02) discard;
        outColor = vec4(max(tex.rgb, vec3(luma)) * inTint.rgb * 1.75, alpha);
        return;
    }
    if (bb.params.z > 1.5) {
        vec2 p = inUV * 2.0 - 1.0;
        float core = exp(-p.y * p.y * 8.0) * (1.0 - smoothstep(0.15, 1.0, abs(p.x)));
        if (core < 0.02) discard;
        outColor = vec4(inTint.rgb * (1.2 + core * 0.4), core * inTint.a);
        return;
    }
    if (bb.params.z > 0.5) {
        vec2 p = inUV * 2.0 - 1.0;
        float notch = smoothstep(0.0, 0.35, p.y) * max(0.0, 0.35 - abs(p.x) * 1.4);
        float d = length(vec2(p.x * 1.35, p.y)) + notch * 0.6;
        float alpha = 1.0 - smoothstep(0.65, 0.95, d);
        if (alpha < 0.02) discard;
        outColor = vec4(inTint.rgb * 1.15, alpha * inTint.a);
        return;
    }

    vec4 tex = texture(spriteTex, inUV);
    if (tex.a < 0.04) discard;
    outColor = vec4(tex.rgb * inTint.rgb * 1.15, tex.a * inTint.a);
}
