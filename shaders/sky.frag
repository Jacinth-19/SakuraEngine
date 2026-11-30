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
} scene;

layout(set = 0, binding = 5) uniform sampler2D envRadianceTex;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGBuffer;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash21(i), hash21(i + vec2(1.0, 0.0)), f.x),
               mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), f.x), f.y);
}

vec2 dirToEquirect(vec3 dir) {
    const vec3 d = normalize(dir);
    return vec2(fract(0.5 + atan(d.z, d.x) * 0.15915494309),
                clamp(0.5 - asin(clamp(d.y, -1.0, 1.0)) * 0.31830988618, 0.0, 1.0));
}

void main() {
    float h = 1.0 - inUV.y;
    // Reconstruct the view ray for this pixel and read the *environment radiance map* the reflections
    // and the IBL already use. The sky is therefore the environment, not a second guess at it, and the
    // sun below is placed from scene.lightDir instead of a hard-coded screen UV.
    const mat4 invViewProj = inverse(scene.viewProj);
    const vec4 farPoint = invViewProj * vec4(inUV.x * 2.0 - 1.0, 1.0 - inUV.y * 2.0, 1.0, 1.0);
    const vec3 viewDir = normalize(farPoint.xyz / max(farPoint.w, 1e-5) - scene.cameraPos.xyz);
    vec3 sky = textureLod(envRadianceTex, dirToEquirect(viewDir), 0.0).rgb;

    float cloudField = noise2(vec2(inUV.x * 7.0 + scene.envParams.x * 0.008, inUV.y * 16.0 - scene.envParams.x * 0.003));
    float cloudBand = exp(-pow((inUV.y - 0.34) * 7.0, 2.0));
    float clouds = smoothstep(0.56, 0.78, cloudField) * cloudBand * clamp(scene.envParams.y, 0.0, 1.0);
    sky = mix(sky, mix(scene.skyHorizonColor.rgb, vec3(1.0, 0.76, 0.72), 0.32), clouds * 0.44);

    // The sun disc and corona come from the real key direction, so the highlight, the shadows and the
    // reflections all agree about where the light is.
    const float sunDot = max(dot(viewDir, normalize(scene.lightDir.xyz)), 0.0);
    const float corona = pow(sunDot, 24.0) * clamp(scene.envParams.z, 0.0, 1.5);
    const float sunDisk = smoothstep(0.99965, 0.99985, sunDot);
    sky += scene.lightColor.rgb * scene.lightColor.a * (corona * 0.16 + sunDisk * 2.4);

    float stars = step(0.9987, hash21(floor(inUV * scene.viewportSize.xy * 0.48)));
    stars *= smoothstep(0.25, 0.88, h) * clamp(scene.envParams.w, 0.0, 1.0);
    sky += vec3(0.58, 0.76, 1.0) * stars;

    outColor = vec4(sky, 1.0);
    outGBuffer = vec4(0.0, 1.0, 0.0, 500.0);
}
