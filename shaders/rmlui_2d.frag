#version 450

// SakuraEngine v0.7.0 — Hardware Vulkan 2D RmlUi Subpass Fragment Shader
// Pipeline blend state: srcColor = ONE, dstColor = ONE_MINUS_SRC_ALPHA (premultiplied alpha)

layout(location = 0) in vec2 fragUV;
layout(location = 1) in vec4 fragColorPremul;
layout(location = 2) flat in uint fragHasTexture;

layout(set = 0, binding = 0) uniform sampler2D uRmlTexture;

layout(location = 0) out vec4 outColorPremul;

void main() {
    vec4 c = fragColorPremul;
    if (fragHasTexture != 0u) {
        c *= texture(uRmlTexture, fragUV);
    }
    if (c.a <= (1.0 / 255.0)) {
        discard;
    }
    outColorPremul = c;
}
