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

void main() {
    float h = 1.0 - inUV.y;
    vec3 horizon = scene.skyHorizonColor.rgb;
    vec3 sky = mix(horizon, scene.skyTopColor.rgb, smoothstep(0.0, 0.78, h));
    sky = mix(scene.skyGroundColor.rgb, sky, smoothstep(-0.08, 0.28, h));

    float cloudField = noise2(vec2(inUV.x * 7.0 + scene.envParams.x * 0.008, inUV.y * 16.0 - scene.envParams.x * 0.003));
    float cloudBand = exp(-pow((inUV.y - 0.34) * 7.0, 2.0));
    float clouds = smoothstep(0.56, 0.78, cloudField) * cloudBand * clamp(scene.envParams.y, 0.0, 1.0);
    sky = mix(sky, mix(horizon, vec3(1.0, 0.76, 0.72), 0.32), clouds * 0.44);

    vec2 sunUV = vec2(0.77, 0.25);
    vec2 sunDelta = (inUV - sunUV) * vec2(scene.viewportSize.x / max(scene.viewportSize.y, 1.0), 1.0);
    float sunDistance = length(sunDelta);
    float corona = exp(-sunDistance * 10.0) * clamp(scene.envParams.z, 0.0, 1.5);
    float sunDisk = 1.0 - smoothstep(0.014, 0.023, sunDistance);
    sky += vec3(1.0, 0.74, 0.47) * (corona * 0.34 + sunDisk * 1.5);

    float stars = step(0.9987, hash21(floor(inUV * scene.viewportSize.xy * 0.48)));
    stars *= smoothstep(0.25, 0.88, h) * clamp(scene.envParams.w, 0.0, 1.0);
    sky += vec3(0.58, 0.76, 1.0) * stars;

    outColor = vec4(sky, 1.0);
    outGBuffer = vec4(0.0, 1.0, 0.0, 500.0);
}
