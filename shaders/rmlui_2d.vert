#version 450

// SakuraEngine v0.7.0 — Hardware Vulkan 2D RmlUi Subpass Vertex Shader
// Consumes exact RmlGpuVertex { vec2 posPx; vec2 uv; uint rgba8Premul; } emitted by RmlUiSystem::captureGpuDrawStream

layout(location = 0) in vec2 inPosPx;
layout(location = 1) in vec2 inUV;
layout(location = 2) in vec4 inColorPremul; // normalized RGBA8 premultiplied vertex color

layout(push_constant) uniform RmlUiPushConstants {
    vec2 invViewportSize; // (1.0 / width, 1.0 / height)
    vec2 translatePx;     // per-batch pixel offset (already baked or dynamic)
    uint hasTexture;      // 1 = sample premultiplied glyph/sprite texture, 0 = solid CSS quad
    float dpScale;        // wiCanvas DPI virtual-resolution scale factor
} pc;

layout(location = 0) out vec2 fragUV;
layout(location = 1) out vec4 fragColorPremul;
layout(location = 2) flat out uint fragHasTexture;

void main() {
    vec2 scaledPx = (inPosPx + pc.translatePx) * pc.dpScale;
    vec2 ndc = scaledPx * pc.invViewportSize * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    fragUV = inUV;
    fragColorPremul = inColorPremul;
    fragHasTexture = pc.hasTexture;
}
