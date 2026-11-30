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
    vec4 selectionOutline;
    uvec4 lightCounts;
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

float fbm(vec2 p) {
    float sum = 0.0;
    float amplitude = 0.5;
    for (int octave = 0; octave < 4; ++octave) {
        sum += amplitude * noise2(p);
        p = p * 2.03 + vec2(13.7, 7.3);
        amplitude *= 0.5;
    }
    return sum;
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

    // ---- the sky model --------------------------------------------------------------------------
    // Mirrors renderer::animeSkyRadiance(): same palette in the UBO, same fbm, same threshold curve.
    // The renderer fills skyHorizonColor.a with the night factor, envParams with (time, cloud cover,
    // sun disc scale, star intensity) and lightCounts.w with the moon phase, so this shader does not
    // have to know what time it is -- only the CPU model does.
    const float nightFactor = clamp(scene.skyHorizonColor.a, 0.0, 1.0);
    const float timeSec = scene.envParams.x;
    // renderParams0.z, not envParams.y: envParams.y is the *volumetric* deck's coverage, and when that
    // deck is on this analytic band has to be off or the sky carries two cloud models at once.
    const float cloudCover = clamp(scene.renderParams0.z, 0.0, 1.0);
    const float sunScale = max(scene.envParams.z, 0.2);
    const float starPower = clamp(scene.envParams.w, 0.0, 1.0);
    const float moonPhase = clamp(float(scene.lightCounts.w) / 255.0, 0.0, 1.0);
    const vec3 keyDir = normalize(scene.lightDir.xyz);

    // Milky Way: one broad band, grain from the same noise, only where it is dark.
    if (nightFactor > 0.01) {
        const vec3 bandAxis = normalize(vec3(0.36, 0.42, -0.83));
        const float bandDistance = abs(dot(viewDir, bandAxis));
        const float band = exp(-bandDistance * bandDistance * 26.0);
        const float grain = fbm(viewDir.xz * 9.0 + vec2(viewDir.y * 5.0, -3.0));
        sky += vec3(0.62, 0.70, 0.96) * (band * smoothstep(0.35, 0.75, grain) * 0.16 * nightFactor);
    }

    // Cumulus: two octaves on the plane projection, coverage moving the threshold rather than the
    // amplitude so the cloud edges stay coherent as the cover changes.
    float cover = 0.0;
    if (viewDir.y > 0.02) {
        const vec2 cloudUV = viewDir.xz / (viewDir.y + 0.28) * 1.15 + vec2(timeSec * 0.16, 2.4);
        const float n1 = fbm(cloudUV * 1.4);
        const float n2 = fbm(cloudUV * 2.9 + vec2(4.1, -1.7));
        const float field = n1 * 0.72 + n2 * 0.34;
        const float threshold = 0.78 - 0.34 * cloudCover;
        const float puff = smoothstep(threshold, threshold + 0.20, field);
        const float band = smoothstep(0.02, 0.22, viewDir.y) * (1.0 - smoothstep(0.72, 0.98, viewDir.y));
        cover = clamp(puff * band * clamp(cloudCover * 1.6, 0.0, 1.0), 0.0, 1.0);
        if (cover > 0.004) {
            const float litTop = smoothstep(0.42, 0.78, fbm(cloudUV * 1.4 + vec2(0.0, 0.14)));
            vec3 cloudShadow = mix(scene.skyTopColor.rgb * 1.35, scene.skyHorizonColor.rgb * 0.85, 0.5);
            vec3 cloudLit = mix(vec3(1.0, 0.95, 0.92), scene.lightColor.rgb, 0.35) * 1.25;
            cloudLit = mix(cloudLit, scene.lightColor.rgb * 0.55, nightFactor * 0.75);
            vec3 cloudColour = mix(cloudShadow, cloudLit, litTop);
            // Silver lining on the sun side -- the thing that makes a cloud look lit rather than painted.
            cloudColour += scene.lightColor.rgb * (pow(max(dot(viewDir, keyDir), 0.0), 8.0) * 0.35 * (1.0 - nightFactor));
            sky = mix(sky, cloudColour, cover * 0.78);
        }
    }

    // Stars + twinkle, gated by the night factor and eaten by the clouds.
    if (nightFactor > 0.02 && viewDir.y > 0.06) {
        const vec2 cell = floor(vec2(viewDir.x, viewDir.y + viewDir.z * 0.77) * 95.0);
        const float starRand = hash21(cell);
        if (starRand > 0.994) {
            const float twinkle = 0.6 + 0.4 * sin(timeSec * 3.0 + starRand * 50.0);
            const float star = twinkle * smoothstep(0.06, 0.42, viewDir.y) * (1.0 - cover * 0.9);
            sky += vec3(0.95, 0.96, 1.0) * (star * starPower * nightFactor * 0.85);
        }
    }

    // The key light's own disc: the sun by day, the moon by night, always where the shadows come from.
    const float keyCos = dot(viewDir, keyDir);
    if (keyCos > 0.60) {
        const float keyAngle = acos(clamp(keyCos, -1.0, 1.0));
        if (nightFactor < 0.5) {
            const float radius = 0.032 * sunScale;
            const float disc = 1.0 - smoothstep(radius, radius * 1.4, keyAngle);
            const float corona = exp(-keyAngle * 11.0) * 0.65 + exp(-keyAngle * 3.5) * 0.22;
            sky += scene.lightColor.rgb * scene.lightColor.a * (disc * 3.4 + corona * 0.95);
        } else {
            const float radius = 0.028;
            const float disc = 1.0 - smoothstep(radius, radius * 1.25, keyAngle);
            if (disc > 0.001) {
                const vec3 moonRight = normalize(cross(keyDir, vec3(0.0, 1.0, 0.0)));
                const float localX = dot(viewDir, moonRight) / radius;
                const float terminator = cos(6.2831853 * moonPhase) * 0.9;
                const float lit = clamp((localX * (moonPhase < 0.5 ? 1.0 : -1.0) + terminator) * 2.4 + 0.5, 0.0, 1.0);
                // Under the bloom threshold on purpose: a brighter moon turns into a lens flare.
                sky += vec3(0.86, 0.90, 1.0) * (0.72 * lit + 0.05) * (disc * nightFactor * 1.15);
            }
        }
    }

    outColor = vec4(sky, 1.0);
    outGBuffer = vec4(0.0, 1.0, 0.0, 500.0);
}
