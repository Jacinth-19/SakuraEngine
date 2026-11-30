// SakuraEngine -- projected decal, fragment stage.
//
// The stickers are procedural: a ring, a four-point burst and a chevron band, each evaluated as a
// signed-distance mask in decal space. They read the same way as the decal pool in
// `--capture-postfx` (tint + opacity + hard anime edge) without needing an atlas.
#version 450

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec2 inDecalPoint;
layout(location = 2) flat in uint inShape;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGBuffer; // colour writes are masked off for this attachment

layout(push_constant) uniform DecalPush {
    mat4 decalToWorld;
    vec4 tint;
    vec4 params;
} decal;

float ringMask(vec2 p) {
    const float radius = length(p);
    const float band = abs(radius - 0.72);
    return 1.0 - smoothstep(0.06, 0.12, band);
}

float burstMask(vec2 p) {
    const float angle = atan(p.y, p.x);
    const float radius = length(p);
    const float spikes = 0.42 + 0.30 * pow(abs(cos(angle * 2.0)), 3.0);
    return 1.0 - smoothstep(spikes - 0.06, spikes + 0.04, radius);
}

float chevronMask(vec2 p) {
    const float band = abs(p.y - 0.34 * abs(p.x) + 0.18);
    const float inside = step(abs(p.x), 0.92);
    return (1.0 - smoothstep(0.08, 0.15, band)) * inside;
}

void main() {
    float mask = 0.0;
    if (inShape == 0u) mask = ringMask(inDecalPoint);
    else if (inShape == 1u) mask = burstMask(inDecalPoint);
    else mask = chevronMask(inDecalPoint);

    const float alpha = mask * clamp(decal.tint.a, 0.0, 1.0);
    if (alpha < 0.004) discard;

    // A soft inner gradient keeps the flat sticker from reading as a pure silhouette.
    const float falloff = 1.0 - 0.25 * clamp(length(inDecalPoint), 0.0, 1.0);
    outColor = vec4(decal.tint.rgb * falloff, alpha);
    outGBuffer = vec4(0.0, 1.0, 0.0, length(inWorldPos));
}
