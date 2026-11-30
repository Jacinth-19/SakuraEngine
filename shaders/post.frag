#version 450

layout(location = 0) in vec2 inUV;

struct PointLightData {
    vec4 posRadius;
    vec4 colorInt;
};

struct AreaLightData {
    vec4 centerWidth;
    vec4 normalHeight;
    vec4 rightAxis;
    vec4 colorInt;
};

layout(set = 0, binding = 0) uniform sampler2D hdrSceneTex;
layout(set = 0, binding = 1) uniform sampler2D hdrGBufTex;
layout(set = 0, binding = 3) uniform sampler2D hdrShadowTex;   // sun shadow map (depth)

struct DecalGpu {
    mat4 worldToDecal;   // unit cube in decal space -> discard outside it
    vec4 tint;           // rgb + opacity
    vec4 params;         // x = shape id: 0 ring, 1 burst, 2 chevron
};

layout(set = 0, binding = 5) uniform sampler2D envRadianceTex; // prefiltered environment radiance

layout(set = 0, binding = 4) readonly buffer DecalBuffer {
    uint decalCount;
    uint decalPad0;
    uint decalPad1;
    uint decalPad2;
    DecalGpu decals[];
} decalBuffer;
layout(set = 0, binding = 2) uniform SceneUBO {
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
    PointLightData pointLights[6];
    AreaLightData areaLights[4];
} scene;

layout(push_constant) uniform PostParams {
    vec4 texelSize;     // 1/w, 1/h, w, h
    vec4 grade0;        // exposure, contrast, saturation, gamma
    vec4 grade1;        // bloom strength, threshold, vignette, chromatic aberration
    uvec4 flags;        // tone map, AA, chroma mode, RTX tier override
    vec4 dofParams;     // enabled, focus distance, focus range, max blur pixels
    vec4 colorGrade2;   // temperature, tint, film grain, split-tone strength
} pp;

layout(location = 0) out vec4 outColor;

float luma(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}

float interleavedNoise(vec2 px) {
    return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
}

// 8-tap subpixel and edge-directed hybrid anti-aliasing.
vec3 sampleHybridAA8(vec2 uv) {
    vec2 inv = pp.texelSize.xy;
    vec3 rgbM = texture(hdrSceneTex, uv).rgb;
    if (pp.flags.y == 0u) return rgbM;

    vec3 rgbN = texture(hdrSceneTex, uv + vec2(0.0, -1.0) * inv).rgb;
    vec3 rgbS = texture(hdrSceneTex, uv + vec2(0.0,  1.0) * inv).rgb;
    vec3 rgbW = texture(hdrSceneTex, uv + vec2(-1.0, 0.0) * inv).rgb;
    vec3 rgbE = texture(hdrSceneTex, uv + vec2( 1.0, 0.0) * inv).rgb;
    vec3 rgbNW = texture(hdrSceneTex, uv + vec2(-1.0, -1.0) * inv).rgb;
    vec3 rgbNE = texture(hdrSceneTex, uv + vec2( 1.0, -1.0) * inv).rgb;
    vec3 rgbSW = texture(hdrSceneTex, uv + vec2(-1.0,  1.0) * inv).rgb;
    vec3 rgbSE = texture(hdrSceneTex, uv + vec2( 1.0,  1.0) * inv).rgb;

    float lM = luma(rgbM);
    float lNW = luma(rgbNW);
    float lNE = luma(rgbNE);
    float lSW = luma(rgbSW);
    float lSE = luma(rgbSE);
    float lN = luma(rgbN);
    float lS = luma(rgbS);
    float lW = luma(rgbW);
    float lE = luma(rgbE);

    float lMin = min(lM, min(min(lN, lS), min(lW, lE)));
    float lMax = max(lM, max(max(lN, lS), max(lW, lE)));
    float lRange = lMax - lMin;
    if (lRange < max(0.035, lMax * 0.08)) return rgbM;

    vec2 dir;
    dir.x = -((lNW + lNE) - (lSW + lSE));
    dir.y = ((lNW + lSW) - (lNE + lSE));
    float dirReduce = max((lNW + lNE + lSW + lSE) * 0.03125, 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-8.0), vec2(8.0)) * inv;

    vec3 rgbA = 0.5 * (
        texture(hdrSceneTex, uv + dir * (1.0 / 3.0 - 0.5)).rgb +
        texture(hdrSceneTex, uv + dir * (2.0 / 3.0 - 0.5)).rgb
    );
    vec3 rgbB = rgbA * 0.5 + 0.25 * (
        texture(hdrSceneTex, uv + dir * -0.5).rgb +
        texture(hdrSceneTex, uv + dir * 0.5).rgb
    );
    vec3 avg8 = (rgbN + rgbS + rgbW + rgbE) * 0.15 + (rgbNW + rgbNE + rgbSW + rgbSE) * 0.10;
    float lB = luma(rgbB);
    vec3 aa = (lB < lMin || lB > lMax) ? rgbA : rgbB;
    return mix(aa, avg8, 0.12);
}

vec3 reconstructWorldPos(vec2 uv, float linearDist) {
    vec2 ndc = uv * 2.0 - 1.0;
    mat4 invVP = inverse(scene.viewProj);
    vec4 pNear = invVP * vec4(ndc, 0.0, 1.0);
    vec4 pFar = invVP * vec4(ndc, 1.0, 1.0);
    vec3 rayDir = normalize(pFar.xyz / pFar.w - pNear.xyz / pNear.w);
    return scene.cameraPos.xyz + rayDir * linearDist;
}

vec2 dirToEquirect(vec3 dir) {
    const vec3 d = normalize(dir);
    return vec2(fract(0.5 + atan(d.z, d.x) * 0.15915494309),
                clamp(0.5 - asin(clamp(d.y, -1.0, 1.0)) * 0.31830988618, 0.0, 1.0));
}

vec3 environmentRadiance(vec3 dir, float roughness) {
    return textureLod(envRadianceTex, dirToEquirect(dir), clamp(roughness, 0.0, 1.0) * 7.0).rgb;
}

// World-space normal straight out of the depth buffer, so the screen-space terms do not depend on the
// g-buffer's normal convention (a pass that writes a view-space normal and one that writes world-space
// would otherwise disagree).
vec3 worldNormalFromDepth(vec2 uv, float centerDepth, mat4 invViewProj) {
    vec2 t = pp.texelSize.xy;
    float depthR = texture(hdrGBufTex, uv + vec2(t.x, 0.0)).w;
    float depthU = texture(hdrGBufTex, uv + vec2(0.0, -t.y)).w;
    if (depthR <= 0.0 || depthR > 400.0) depthR = centerDepth;
    if (depthU <= 0.0 || depthU > 400.0) depthU = centerDepth;

    vec2 ndc = uv * 2.0 - 1.0;
    vec3 p = scene.cameraPos.xyz + normalize((invViewProj * vec4(ndc, 1.0, 1.0)).xyz /
                                             max((invViewProj * vec4(ndc, 1.0, 1.0)).w, 1e-5) - scene.cameraPos.xyz) * centerDepth;
    vec2 ndcR = (uv + vec2(t.x, 0.0)) * 2.0 - 1.0;
    vec3 pR = scene.cameraPos.xyz + normalize((invViewProj * vec4(ndcR, 1.0, 1.0)).xyz /
                                              max((invViewProj * vec4(ndcR, 1.0, 1.0)).w, 1e-5) - scene.cameraPos.xyz) * depthR;
    vec2 ndcU = (uv + vec2(0.0, -t.y)) * 2.0 - 1.0;
    vec3 pU = scene.cameraPos.xyz + normalize((invViewProj * vec4(ndcU, 1.0, 1.0)).xyz /
                                              max((invViewProj * vec4(ndcU, 1.0, 1.0)).w, 1e-5) - scene.cameraPos.xyz) * depthU;
    vec3 n = cross(pR - p, pU - p);
    if (dot(n, n) < 1e-12) return vec3(0.0, 1.0, 0.0);
    n = normalize(n);
    return dot(n, scene.cameraPos.xyz - p) < 0.0 ? -n : n;
}

// Contact shadows: a short, jittered march toward the key light. Where the sun map is too coarse to
// resolve a prop sitting on the floor, this is the dark seam that grounds it. Constants mirror
// renderer::ContactShadowSettings (12 steps, 1.25 m, 0.40 m thickness, 0.015 m bias).
float contactShadowVisibility(vec3 worldPos) {
    if (scene.debugParams.z == 0u) return 1.0;
    const vec3 L = normalize(scene.lightDir.xyz);
    const float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    const int steps = 12;
    const float rayLength = 1.25;
    const float thickness = 0.40;
    const float bias = 0.015;
    vec3 origin = worldPos + L * bias;
    float occlusion = 0.0;
    float weight = 0.0;
    for (int i = 1; i <= steps; ++i) {
        float t = (float(i) + jitter) / float(steps);
        vec3 p = origin + L * (t * rayLength);
        vec4 clip = scene.viewProj * vec4(p, 1.0);
        if (clip.w <= 0.05) break;
        vec2 cuv = (clip.xy / clip.w) * 0.5 + 0.5;
        if (cuv.x < 0.0 || cuv.x > 1.0 || cuv.y < 0.0 || cuv.y > 1.0) break;
        float marched = length(p - scene.cameraPos.xyz);
        float stored = texture(hdrGBufTex, cuv).w;
        if (stored > 0.0 && stored < 400.0 && marched > stored + bias && marched < stored + thickness) {
            occlusion += (1.0 - t) * 0.5 + 0.5;
        }
        weight += 1.0;
    }
    if (weight < 0.5) return 1.0;
    return clamp(1.0 - (occlusion / weight) * 0.65, 0.0, 1.0);
}

// Screen-space reflections for every surface, not just the studio floor: Fresnel-weighted, with the
// environment map as the fallback when the ray leaves the screen. Constants mirror
// renderer::ScreenSpaceReflectionSettings.
vec3 applyScreenSpaceReflections(vec2 uv, vec3 worldPos, vec3 N, vec3 V) {
    if (scene.lightCounts.z == 0u) return vec3(0.0);
    vec3 R = normalize(reflect(-V, N));
    float fresnel = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 5.0);
    float strength = clamp(0.05 + fresnel * 0.95, 0.0, 1.0) * 0.55;
    if (strength < 0.02) return vec3(0.0);

    float confidence = 0.45;
    vec3 hitColor = environmentRadiance(R, 0.25);

    int steps = (scene.lightCounts.z >= 2u) ? 28 : 14;
    float stepLength = 0.20;
    for (int s = 1; s <= steps; ++s) {
        float t = stepLength * float(s);
        vec3 p = worldPos + R * t;
        vec4 clip = scene.viewProj * vec4(p, 1.0);
        if (clip.w <= 0.05) break;
        vec2 ruv = (clip.xy / clip.w) * 0.5 + 0.5;
        if (ruv.x < 0.01 || ruv.x > 0.99 || ruv.y < 0.01 || ruv.y > 0.99) break;
        float marched = length(p - scene.cameraPos.xyz);
        float stored = texture(hdrGBufTex, ruv).w;
        if (stored > 0.0 && stored < 400.0 && marched > stored && marched < stored + 0.6) {
            hitColor = texture(hdrSceneTex, ruv).rgb;
            float edge = min(min(ruv.x, 1.0 - ruv.x), min(ruv.y, 1.0 - ruv.y));
            confidence = smoothstep(0.0, 0.12, edge) * (1.0 - float(s) / float(steps + 1));
            break;
        }
    }
    return hitColor * (strength * confidence);
}

// ---------------------------------------------------------------------------
// Volumetric clouds (mirror of renderer::marchCloudLayer / cloudDensityAt)
//
// A slab between two altitudes, marched with a 3-tap sun march and a Henyey-Greenstein phase so the
// sun side of a cloud is bright and its underside is grey. The constants match CloudLayerSettings'
// defaults; `cloudParam` packs the clock into envParams.y as coverage.
// ---------------------------------------------------------------------------
const float kCloudBase = 220.0;
const float kCloudThickness = 300.0;

float cloudSaturate(float x) { return clamp(x, 0.0, 1.0); }
// Integer hash, bit-identical to renderer's hashUint: a sin-based hash is chaotic in the last bits, so
// an FMA contraction on the CPU or a 1-ulp sin on the GPU would give a completely different cloud field.
uint cloudHashUint(uint x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

float cloudHash(vec2 p) {
    uvec2 cell = uvec2(ivec2(floor(p)) + ivec2(32768));
    uint h = cloudHashUint(cell.x * 0x9E3779B1u ^ cloudHashUint(cell.y + 0x85EBCA77u));
    return float(h & 0x00FFFFFFu) / 16777216.0;
}

// Henyey-Greenstein, normalised to 1/(4 pi) at g = 0 exactly like renderer::cloudPhaseHG.
float cloudPhase(float cosTheta, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (12.566370614 * pow(1.0 + g2 - 2.0 * g * cosTheta, 1.5));
}

float cloudValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    const float a = cloudHash(i);
    const float b = cloudHash(i + vec2(1.0, 0.0));
    const float c = cloudHash(i + vec2(0.0, 1.0));
    const float d = cloudHash(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float cloudDensity(vec3 worldPosition, float coverage, float timeSec) {
    const float kCloudBase = 780.0;
    const float kCloudThickness = 820.0;
    float height = worldPosition.y - kCloudBase;
    if (height < 0.0 || height > kCloudThickness) return 0.0;
    // Height field, not a uniform slab: each column has its own top, so a ray crosses real gaps
    // between puffs instead of averaging a veil over 800 m of path. Mirrors renderer::cloudDensityAt.
    const vec2 domain = vec2(17.3, 9.1);
    vec2 drift = vec2(timeSec * 0.010, timeSec * 0.004);
    vec2 base = vec2(worldPosition.x + drift.x, worldPosition.z + drift.y) * 0.0009 + domain;
    vec2 detail = vec2(worldPosition.x + drift.x, worldPosition.z + drift.y) * 0.0042 + vec2(4.1, -1.7) + domain;
    float field = cloudValueNoise(base) * 0.68 + cloudValueNoise(detail) * 0.32;
    float threshold = 0.62 - 0.42 * coverage;
    field = cloudSaturate((field - threshold) / 0.22);
    field = field * field * (0.35 + 0.65 * field);
    if (field <= 0.0) return 0.0;
    float columnTop = kCloudThickness * (0.05 + 0.95 * field);
    if (height > columnTop) return 0.0;
    float heightFraction = height / max(columnTop, 1.0);
    float profile = pow(cloudSaturate(heightFraction * 3.4), 0.55) *
                    (1.0 - cloudSaturate((heightFraction - 0.58) / 0.42));
    float shoulder = smoothstep(0.0, 0.22, columnTop - height);
    return cloudSaturate(profile * shoulder * field);
}

// rgb = in-scattered light, a = transmittance (1 = no cloud). Mirrors renderer::marchCloudLayer.
vec4 marchClouds(vec3 cameraPosition, vec3 viewDirection, float coverage, float timeSec) {
    const float kCloudBase = 780.0;
    const float kCloudThickness = 820.0;
    const vec3 sunDirection = normalize(scene.lightDir.xyz);
    float layerTop = kCloudBase + kCloudThickness;
    float tEnter = 0.0;
    float tExit = 0.0;
    if (abs(viewDirection.y) < 1e-4) {
        if (cameraPosition.y < kCloudBase || cameraPosition.y > layerTop) return vec4(0.0, 0.0, 0.0, 1.0);
        tExit = kCloudThickness * 2.0;
    } else {
        float t0 = (kCloudBase - cameraPosition.y) / viewDirection.y;
        float t1 = (layerTop - cameraPosition.y) / viewDirection.y;
        tEnter = max(min(t0, t1), 0.0);
        tExit = max(t0, t1);
        if (tExit <= tEnter) return vec4(0.0, 0.0, 0.0, 1.0);
        tExit = min(tExit, tEnter + 12000.0);
    }
    const int steps = 32;
    float stepLength = (tExit - tEnter) / float(steps);
    float jitter = cloudHash(floor(gl_FragCoord.xy * 0.37));
    float transmittance = 1.0;
    vec3 inscatter = vec3(0.0);
    float phase = cloudPhase(dot(viewDirection, sunDirection), 0.42) * 8.0;
    const vec3 sunColour = scene.lightColor.rgb;
    const vec3 skyColour = mix(scene.skyTopColor.rgb, scene.skyHorizonColor.rgb, 0.45) * 1.15;
    for (int step = 0; step < steps; ++step) {
        float t = tEnter + (float(step) + jitter) * stepLength;
        vec3 samplePoint = cameraPosition + viewDirection * t;
        float density = cloudDensity(samplePoint, coverage, timeSec);
        if (density <= 1e-4) continue;
        float opticalDepth = 0.0;
        for (int s = 1; s <= 3; ++s) {
            opticalDepth += cloudDensity(samplePoint + sunDirection * (60.0 * float(s)), coverage, timeSec) * 60.0;
        }
        float sunTransmittance = exp(-opticalDepth * 0.055 * 0.9);
        float extinction = exp(-density * 0.055 * stepLength);
        float heightFraction = cloudSaturate((samplePoint.y - kCloudBase) / kCloudThickness);
        float underside = 0.30 + 0.70 * cloudSaturate(heightFraction * 1.6);
        float topLift = 0.55 + 0.45 * cloudSaturate(heightFraction * 2.2);
        vec3 lighting = sunColour * (phase * sunTransmittance * topLift * 1.6) + skyColour * (0.46 * underside);
        inscatter += lighting * (1.0 - extinction) * transmittance;
        transmittance *= extinction;
        if (transmittance < 0.01) break;
    }
    return vec4(inscatter, cloudSaturate(transmittance));
}

// Planar reflection: a horizontal reflector's reflection ray is the mirror of the view ray about the
// surface plane (renderer::mirrorRayAboutPlane). For a floor at y = planeHeight that is just flipping
// the ray's Y, which is why a wet floor can reflect the props standing on it without a second pass.
vec3 planarReflection(vec2 uv, vec3 worldPos, vec3 N, vec3 V, float planeHeight) {
    if (N.y < 0.55) return vec3(0.0);
    float fresnel = pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 5.0);
    float strength = clamp(0.04 + fresnel * 0.96, 0.0, 1.0) * 0.45;
    if (strength < 0.02) return vec3(0.0);
    vec3 ray = vec3(-V.x, V.y, -V.z);          // mirrored about the horizontal plane
    ray = normalize(ray);
    vec3 hitColour = environmentRadiance(ray, 0.2);
    int steps = (scene.lightCounts.z >= 2u) ? 22 : 12;
    for (int s = 1; s <= steps; ++s) {
        vec3 p = worldPos + ray * (0.20 * float(s));
        if (p.y < planeHeight) break;
        vec4 clip = scene.viewProj * vec4(p, 1.0);
        if (clip.w <= 0.05) break;
        vec2 ruv = (clip.xy / clip.w) * 0.5 + 0.5;
        if (ruv.x < 0.01 || ruv.x > 0.99 || ruv.y < 0.01 || ruv.y > 0.99) break;
        float marched = length(p - scene.cameraPos.xyz);
        float stored = texture(hdrGBufTex, ruv).w;
        if (stored > 0.0 && stored < 400.0 && marched > stored && marched < stored + 0.7) {
            hitColour = texture(hdrSceneTex, ruv).rgb;
            break;
        }
    }
    return hitColour * strength;
}

// Screen-space GI and horizon occlusion. Reflections and contact shadows used to live here but are now
// separate, general terms (applyScreenSpaceReflections / contactShadowVisibility).
void applyAnimeRtx(vec2 uv, inout vec3 col, uint tier) {
    if (tier == 0u) return;

    vec4 gbuf = texture(hdrGBufTex, uv);
    float centerDepth = gbuf.w;
    if (centerDepth > 400.0) return;

    vec3 N = normalize(gbuf.xyz);
    vec3 worldPos = reconstructWorldPos(uv, centerDepth);
    vec3 V = normalize(scene.cameraPos.xyz - worldPos);

    int giTaps = (tier == 1u) ? 4 : 12;
    float giRadius = (tier == 1u) ? 0.045 : 0.090;
    vec3 giAccum = vec3(0.0);
    float giWeight = 0.0;
    float aoAccum = 0.0;
    float aoWeight = 0.0;
    for (int i = 0; i < giTaps; ++i) {
        float ang = (float(i) + 0.37) * (6.2831853 / float(giTaps));
        float r = giRadius * (0.32 + 0.68 * fract(float(i) * 0.6180339 + 0.21));
        vec2 suv = uv + vec2(cos(ang), sin(ang) * (pp.texelSize.z * pp.texelSize.y)) * r;
        if (suv.x <= 0.01 || suv.x >= 0.99 || suv.y <= 0.01 || suv.y >= 0.99) continue;

        vec4 sg = texture(hdrGBufTex, suv);
        if (sg.w > 400.0) continue;
        float depthDiff = abs(sg.w - centerDepth);
        if (depthDiff > 2.2) continue;

        vec3 sPos = reconstructWorldPos(suv, sg.w);
        vec3 delta = sPos - worldPos;
        float dist = length(delta);
        if (dist < 0.025 || dist > 2.6) continue;
        vec3 dir = delta / dist;
        float nDotD = max(dot(N, dir), 0.0);
        float sFacing = max(dot(normalize(sg.xyz), -dir), 0.25);
        float w = nDotD * sFacing / (1.0 + dist * dist * 1.4);

        vec3 sCol = texture(hdrSceneTex, suv).rgb;
        giAccum += sCol * w;
        giWeight += w;

        float rangeCheck = 1.0 - smoothstep(0.15, 1.8, dist);
        aoAccum += smoothstep(0.08, 0.65, nDotD) * rangeCheck;
        aoWeight += 1.0;
    }
    if (aoWeight > 0.5) {
        float aoFactor = 1.0 - clamp((aoAccum / aoWeight) * ((tier == 2u) ? 0.42 : 0.24), 0.0, 0.48);
        col *= aoFactor;
    }
    if (giWeight > 1e-4) {
        vec3 giBounce = (giAccum / max(giWeight, 1.0)) * ((tier == 2u) ? 0.44 : 0.26);
        col += giBounce;
    }

}

float hexShape(vec2 p, float r) {
    p = abs(p);
    float d = max(p.x * 0.866025 + p.y * 0.5, p.y);
    return 1.0 - smoothstep(r * 0.65, r, d);
}

vec3 computeAnimeSunLensFlare(vec2 uv) {
    if (scene.lightCounts.w == 0u || scene.envParams.z <= 0.05) return vec3(0.0);
    vec3 sunDir = normalize(scene.lightDir.xyz);
    if (sunDir.y < -0.08) return vec3(0.0);

    vec3 sunWorld = scene.cameraPos.xyz + sunDir * 500.0;
    vec4 clip = scene.viewProj * vec4(sunWorld, 1.0);
    if (clip.w <= 0.05) return vec3(0.0);

    vec2 sunUV = (clip.xy / clip.w) * 0.5 + 0.5;
    if (sunUV.x < -0.35 || sunUV.x > 1.35 || sunUV.y < -0.35 || sunUV.y > 1.35) return vec3(0.0);

    float vis = 0.0;
    const vec2 offs[5] = vec2[](vec2(0, 0), vec2(0.012, 0), vec2(-0.012, 0), vec2(0, 0.012), vec2(0, -0.012));
    for (int i = 0; i < 5; ++i) {
        vec2 suv = clamp(sunUV + offs[i], vec2(0.002), vec2(0.998));
        float d = texture(hdrGBufTex, suv).w;
        vis += (d > 400.0) ? 0.2 : 0.0;
    }
    if (vis <= 0.02) return vec3(0.0);

    float aspect = pp.texelSize.z * pp.texelSize.y;
    vec2 dSun = (uv - sunUV) * vec2(aspect, 1.0);
    float distSun = length(dSun);
    vec3 sunCol = mix(scene.lightColor.rgb, vec3(1.0, 0.92, 0.78), 0.35);
    float strength = clamp(scene.envParams.z, 0.0, 1.5) * vis;
    vec3 flare = vec3(0.0);

    float ang = atan(dSun.y, dSun.x);
    float rays = pow(abs(cos(ang * 3.0)), 14.0) * exp(-distSun * 4.5);
    float corona = exp(-distSun * 6.5) * 0.55 + exp(-distSun * 18.0) * 0.85;
    flare += sunCol * (corona + rays * 0.95) * 0.75;

    vec2 anam = (uv - sunUV) * vec2(aspect * 0.28, 22.0);
    float streak = exp(-length(anam) * 2.8);
    flare += mix(sunCol, vec3(0.45, 0.85, 1.0), 0.45) * streak * 0.42;

    vec2 axis = vec2(0.5) - sunUV;
    const float pos[5] = float[](-0.28, 0.32, 0.62, 0.98, 1.38);
    const float rad[5] = float[](0.045, 0.068, 0.038, 0.085, 0.052);
    const vec3 cols[5] = vec3[](
        vec3(1.0, 0.65, 0.35),
        vec3(0.45, 0.90, 1.0),
        vec3(1.0, 0.55, 0.82),
        vec3(0.55, 1.0, 0.72),
        vec3(1.0, 0.82, 0.45)
    );
    for (int i = 0; i < 5; ++i) {
        vec2 gPos = sunUV + axis * pos[i];
        vec2 gp = (uv - gPos) * vec2(aspect, 1.0);
        float h = hexShape(gp, rad[i]);
        float ring = hexShape(gp, rad[i] * 1.05) - hexShape(gp, rad[i] * 0.78);
        flare += cols[i] * (h * 0.14 + max(ring, 0.0) * 0.22);
    }
    return flare * strength;
}

vec3 bloomPrefilter(vec3 c, float thresh) {
    float mx = max(max(c.r, c.g), c.b);
    float knee = thresh * 0.35 + 1e-4;
    float soft = clamp((mx - thresh + knee) / (2.0 * knee), 0.0, 1.0);
    soft = soft * soft;
    float contrib = max(mx - thresh, soft * knee * 0.5);
    return c * (contrib / max(mx, 1e-4));
}

vec3 sampleBloom(vec2 uv) {
    if (pp.grade1.x <= 1e-4) return vec3(0.0);
    float thresh = pp.grade1.y;
    vec2 invTight = pp.texelSize.xy * 2.5;
    vec2 invWide = pp.texelSize.xy * 7.5;

    vec3 sum = vec3(0.0);
    float wSum = 0.0;
    for (int x = -2; x <= 2; ++x) {
        for (int y = -2; y <= 2; ++y) {
            float w = exp(-float(x * x + y * y) * 0.32);
            vec3 c1 = bloomPrefilter(texture(hdrSceneTex, uv + vec2(x, y) * invTight).rgb, thresh);
            vec3 c2 = bloomPrefilter(texture(hdrSceneTex, uv + vec2(x, y) * invWide).rgb, thresh);
            sum += (c1 * 0.58 + c2 * 0.42) * w;
            wSum += w;
        }
    }
    return (sum / max(wSum, 1e-4)) * pp.grade1.x;
}

vec3 acesToneMap(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

vec3 agxDefaultContrastApprox(vec3 x) {
    vec3 x2 = x * x;
    vec3 x4 = x2 * x2;
    return 15.5 * x4 * x2
         - 40.14 * x4 * x
         + 31.96 * x4
         - 6.868 * x2 * x
         + 0.4298 * x2
         + 0.1191 * x
         - 0.00232;
}

vec3 agxToneMap(vec3 val) {
    const mat3 agx_mat = mat3(
        0.842479062253094, 0.0423282422610123, 0.0423756549057051,
        0.0784335999999992, 0.878468636469772, 0.0784336,
        0.0792237451477643, 0.0791661274605434, 0.879142973793104
    );
    const mat3 agx_mat_inv = mat3(
        1.19687900512017, -0.0528968517574562, -0.0529716355144438,
        -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
        -0.0990297440797205, -0.0989611768448433, 1.15107367264116
    );
    val = agx_mat * max(val, vec3(1e-6));
    val = clamp(log2(val), -12.47393, 4.026069);
    val = (val - (-12.47393)) / (4.026069 - (-12.47393));
    val = pow(clamp(agxDefaultContrastApprox(val), 0.0, 1.0), vec3(2.2));
    val = agx_mat_inv * val;
    val = pow(clamp(val, 0.0, 1.0), vec3(1.28));
    float agxLum = luma(val);
    val = mix(vec3(agxLum), val, 1.34);
    return clamp(val, 0.0, 1.0);
}

vec3 uchimuraToneMap(vec3 x) {
    const float P = 1.0;
    const float a = 1.0;
    const float m = 0.22;
    const float l = 0.4;
    const float c = 1.33;
    const float b = 0.0;
    float l0 = ((P - m) * l) / a;
    float S0 = m + l0;
    float S1 = m + a * l0;
    float C2 = (a * P) / (P - S1);
    float CP = -C2 / P;
    vec3 w0 = 1.0 - smoothstep(vec3(0.0), vec3(m), x);
    vec3 w2 = step(vec3(m + l0), x);
    vec3 w1 = 1.0 - w0 - w2;
    vec3 T = m * pow(max(x / m, vec3(0.0)), vec3(c)) + b;
    vec3 S = P - (P - S1) * exp(CP * (x - S0));
    vec3 L = m + a * (x - m);
    return clamp(T * w0 + L * w1 + S * w2, 0.0, 1.0);
}

vec3 uncharted2Partial(vec3 x) {
    const float A = 0.15, B = 0.50, C = 0.10, D = 0.20, E = 0.02, F = 0.30;
    return ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F)) - E / F;
}

vec3 uncharted2ToneMap(vec3 x) {
    float exposureBias = 2.0;
    vec3 curr = uncharted2Partial(x * exposureBias);
    vec3 whiteScale = 1.0 / uncharted2Partial(vec3(11.2));
    return clamp(curr * whiteScale, 0.0, 1.0);
}

// Signed thin-lens circle of confusion in pixels -- the exact formula used by
// renderer::circleOfConfusion (src/renderer/PostProcessStack.cpp), so the shipped frame and the
// --capture-postfx reference frame cannot drift apart. Focal length (50 mm) and aperture (f/2.0)
// match DofSettings defaults; imageHeightPixels comes in as texelSize.w.
float thinLensCocPixels(float depthMetres) {
    float s = max(depthMetres, 0.05);
    float f = 0.050;
    float aperture = 2.0;
    float focus = max(pp.dofParams.y, f * 1.5);
    float cocMeters = (f * f / (aperture * max(s - f, 1e-4))) * (abs(s - focus) / focus);
    float pixels = cocMeters * (max(pp.texelSize.w, 1.0) / 0.024);
    float signedPixels = (s > focus) ? pixels : -pixels;
    return clamp(signedPixels, -pp.dofParams.w, pp.dofParams.w);
}

// Golden-angle bokeh gather, sample for sample the same loop as renderer::bokehDof.
vec3 applyDepthOfField(vec2 uv, vec3 sharpCol, float centerDepth) {
    if (pp.dofParams.x < 0.5) return sharpCol;
    if (centerDepth <= 0.0) return sharpCol;
    float centerCoc = thinLensCocPixels(centerDepth);
    float radiusPixels = abs(centerCoc) * 0.5;
    if (radiusPixels < 0.5) return sharpCol;

    const int taps = 16;
    vec3 accum = sharpCol;
    float weightSum = 1.0;
    for (int t = 0; t < taps; ++t) {
        float r = radiusPixels * sqrt((float(t) + 0.5) / float(taps));
        float theta = float(t) * 2.39996323;
        vec2 suv = uv + vec2(cos(theta), sin(theta)) * r * pp.texelSize.xy;
        if (suv.x < 0.0 || suv.y < 0.0 || suv.x > 1.0 || suv.y > 1.0) continue;
        float tapDepth = texture(hdrGBufTex, suv).w;
        if (tapDepth <= 0.0) continue;
        float tapCoc = abs(thinLensCocPixels(tapDepth));
        float weight = clamp((tapCoc - r) / max(tapCoc, 1.0) + 0.35, 0.0, 1.0);
        if (weight <= 0.0) continue;
        accum += texture(hdrSceneTex, suv).rgb * weight;
        weightSum += weight;
    }
    return accum / max(weightSum, 1e-4);
}

// Ported from Wicked Engine's WickedEngine/shaders/outlinePS.hlsl:
// 3x3 Sobel depth + surface-normal discontinuity cartoon outline.
vec4 computeWickedCartoonOutline(vec2 uv) {
    float thickness = scene.outlineOverride.w;
    if (thickness <= 0.01) return vec4(0.0);

    vec4 centerG = texture(hdrGBufTex, uv);
    float middle = centerG.w;
    if (middle <= 0.01 || middle >= 180.0) return vec4(0.0);

    vec2 ox = vec2(thickness * pp.texelSize.x, 0.0);
    vec2 oy = vec2(0.0, thickness * pp.texelSize.y);

    float g00 = texture(hdrGBufTex, uv - oy - ox).w;
    float g01 = texture(hdrGBufTex, uv - oy).w;
    float g02 = texture(hdrGBufTex, uv - oy + ox).w;
    float g10 = texture(hdrGBufTex, uv - ox).w;
    float g12 = texture(hdrGBufTex, uv + ox).w;
    float g20 = texture(hdrGBufTex, uv + oy - ox).w;
    float g21 = texture(hdrGBufTex, uv + oy).w;
    float g22 = texture(hdrGBufTex, uv + oy + ox).w;

    float sx = -g00 - 2.0 * g01 - g02 + g20 + 2.0 * g21 + g22;
    float sy = -g00 - 2.0 * g10 - g20 + g02 + 2.0 * g12 + g22;
    float depthGrad = sqrt(sx * sx + sy * sy);
    float depthEdge = smoothstep(0.10 * middle, 0.22 * middle, depthGrad);

    vec3 nL = normalize(texture(hdrGBufTex, uv - ox).xyz);
    vec3 nR = normalize(texture(hdrGBufTex, uv + ox).xyz);
    vec3 nU = normalize(texture(hdrGBufTex, uv - oy).xyz);
    vec3 nD = normalize(texture(hdrGBufTex, uv + oy).xyz);
    float normDiff = (1.0 - clamp(dot(nL, nR), -1.0, 1.0)) + (1.0 - clamp(dot(nU, nD), -1.0, 1.0));
    float normEdge = smoothstep(0.55, 1.05, normDiff) * (1.0 - smoothstep(4.5, 12.0, middle));

    float edge = max(depthEdge, normEdge * 0.72);
    return vec4(scene.outlineOverride.rgb, edge * 0.88);
}

// ---------------------------------------------------------------------------
// Projected decals
// ---------------------------------------------------------------------------
// Screen-space projected decals: the depth buffer gives every pixel a world position, so a sticker
// wraps whatever geometry the decal volume intersects instead of only the flat floor plane. The
// shapes are the same procedural masks the old scene-pass quad used.
float decalRingMask(vec2 p) {
    const float band = abs(length(p) - 0.72);
    return 1.0 - smoothstep(0.06, 0.12, band);
}

float decalBurstMask(vec2 p) {
    const float angle = atan(p.y, p.x);
    const float radius = length(p);
    const float spikes = 0.42 + 0.30 * pow(abs(cos(angle * 2.0)), 3.0);
    return 1.0 - smoothstep(spikes - 0.06, spikes + 0.04, radius);
}

float decalChevronMask(vec2 p) {
    const float band = abs(p.y - 0.34 * abs(p.x) + 0.18);
    return (1.0 - smoothstep(0.08, 0.15, band)) * step(abs(p.x), 0.92);
}

vec3 applyDecals(vec3 color, vec3 worldPosition) {
    const uint count = min(decalBuffer.decalCount, 16u);
    for (uint i = 0u; i < count; ++i) {
        const DecalGpu decal = decalBuffer.decals[i];
        const vec3 local = (decal.worldToDecal * vec4(worldPosition, 1.0)).xyz;
        if (any(greaterThan(abs(local), vec3(1.0)))) continue;
        const uint shape = uint(max(decal.params.x, 0.0));
        float mask = decalRingMask(local.xy);
        if (shape == 1u) mask = decalBurstMask(local.xy);
        else if (shape == 2u) mask = decalChevronMask(local.xy);
        // Fade at the decal volume's rim so a piece clipped by geometry does not end in a hard edge.
        const float rim = 1.0 - smoothstep(0.86, 1.0, max(abs(local.x), abs(local.y)));
        const float alpha = mask * rim * clamp(decal.tint.a, 0.0, 1.0);
        if (alpha < 0.004) continue;
        const float falloff = 1.0 - 0.25 * clamp(length(local.xy), 0.0, 1.0);
        color = mix(color, decal.tint.rgb * falloff, alpha);
    }
    return color;
}

// ---------------------------------------------------------------------------
// Height fog + sun in-scatter (light shafts)
// ---------------------------------------------------------------------------
// Same three functions as renderer::fogOpticalDepth / henyeyGreenstein / applyFog, with the same
// FogSettings defaults, so the composite fogs every surface identically to the capture. The
// forward-scatter lobe is what reads as a shaft when the sun sits behind the fog.
const vec3 kFogInscatter = vec3(0.16, 0.18, 0.24);
const float kFogDensity = 0.020;
const float kFogHeightFalloff = 0.16;
const float kFogGroundY = 0.0;
const float kFogAnisotropy = 0.55;
const float kFogSunStrength = 1.0;
const int kShaftSteps = 8;      // shadow taps along the view ray

float henyeyGreenstein(float cosTheta, float g) {
    const float gg = clamp(g, -0.95, 0.95);
    const float denom = max(1e-4, 1.0 + gg * gg - 2.0 * gg * cosTheta);
    return (1.0 - gg * gg) / (4.0 * 3.14159265 * denom * sqrt(denom));
}

// 1 = lit, 0 = shadowed by the sun's shadow map. The march only needs a binary answer, so this is a
// single tap per step rather than the PCF octet the surfaces use.
float sunShadowVisibility(vec3 worldPosition) {
    if (scene.debugParams.z == 0u) return 1.0;
    const vec4 lightClip = scene.lightViewProj * vec4(worldPosition, 1.0);
    if (lightClip.w <= 1e-5) return 1.0;
    const vec3 projected = lightClip.xyz / lightClip.w;
    const vec2 uv = projected.xy * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || projected.z < 0.0 || projected.z > 1.0) {
        return 1.0;
    }
    const float stored = texture(hdrShadowTex, uv).r;
    return (projected.z - scene.lightDir.w > stored) ? 0.0 : 1.0;
}

float fogOpticalDepth(vec3 cameraPosition, vec3 worldPosition) {
    const vec3 delta = worldPosition - cameraPosition;
    const float segment = length(delta);
    if (segment < 1e-5) return 0.0;
    const float k = max(0.0, kFogHeightFalloff);
    const float rho0 = max(0.0, kFogDensity) * exp(-k * (cameraPosition.y - kFogGroundY));
    const float dy = delta.y;
    if (k < 1e-4) return rho0 * segment;
    const float factor = abs(dy) < 1e-4 ? segment : segment * (1.0 - exp(-k * dy)) / (k * dy);
    return max(0.0, rho0 * factor);
}

// Marches the camera->surface segment and accumulates the fraction of the fog the sun actually
// reaches: where geometry blocks the light, the in-scatter drops, and the lit breaks between shadows
// read as shafts. renderer::applyFog is the unshadowed form of the same integral.
float shaftLitFraction(vec3 cameraPosition, vec3 worldPosition) {
    if (scene.debugParams.z == 0u) return 1.0;
    float lit = 0.0;
    for (int i = 0; i < kShaftSteps; ++i) {
        const float t = (float(i) + 0.5) / float(kShaftSteps);
        lit += sunShadowVisibility(mix(cameraPosition, worldPosition, t));
    }
    return lit / float(kShaftSteps);
}

vec3 applyHeightFog(vec3 radiance, vec2 uv, float linearDist) {
    const vec3 worldPosition = reconstructWorldPos(uv, linearDist);
    const float opticalDepth = fogOpticalDepth(scene.cameraPos.xyz, worldPosition);
    const float transmittance = exp(-opticalDepth);
    const vec3 viewDirection = normalize(worldPosition - scene.cameraPos.xyz);
    const float phase = henyeyGreenstein(dot(viewDirection, normalize(scene.lightDir.xyz)), kFogAnisotropy) * 4.0;
    const float shadowed = mix(1.0, shaftLitFraction(scene.cameraPos.xyz, worldPosition),
                               clamp(scene.backLightDir.w, 0.0, 1.0));
    const float sunTerm = kFogSunStrength * max(0.0, phase) * shadowed;
    const vec3 inScatter = kFogInscatter * (1.0 + 0.75 * sunTerm);
    return radiance * transmittance + inScatter * (1.0 - transmittance);
}

void main() {
    vec3 col = sampleHybridAA8(inUV);
    float centerDepth = texture(hdrGBufTex, inUV).w;

    if (pp.flags.z == 0u) {
        vec4 wickedOutline = computeWickedCartoonOutline(inUV);
        col = mix(col, wickedOutline.rgb, wickedOutline.a);
    }

    if (pp.flags.z == 0u && pp.dofParams.x > 0.5) {
        col = applyDepthOfField(inUV, col, centerDepth);
    }

    // Projected decals and height fog for every surface in front of the sky (the sky is neither
    // decal-receiving nor fogged).
    if (centerDepth <= 0.0 || centerDepth >= 400.0) {
        // Sky pixels: march the cloud slab and composite it over the sky the sky.frag drew.
        const mat4 invViewProjClouds = inverse(scene.viewProj);
        const float ndcX = inUV.x * 2.0 - 1.0;
        const float ndcY = 1.0 - inUV.y * 2.0;
        const vec4 farPoint = invViewProjClouds * vec4(ndcX, ndcY, 1.0, 1.0);
        const vec3 viewRay = normalize(farPoint.xyz / max(farPoint.w, 1e-5) - scene.cameraPos.xyz);
        if (scene.envParams.y > 0.01) {
            const vec4 clouds = marchClouds(scene.cameraPos.xyz, viewRay, clamp(scene.envParams.y, 0.0, 1.0),
                                            scene.envParams.x);
            // Fade the deck out at the horizon: a grazing ray integrates kilometres of cloud and
            // saturates into a hard white band along the skyline.
            const float horizonFade = smoothstep(-0.01, 0.10, viewRay.y);
            const vec3 withClouds = col * clouds.a + clouds.rgb;
            col = mix(col, withClouds, horizonFade);
        }
    }
    if (centerDepth > 0.0 && centerDepth < 400.0) {
        const vec3 worldPosition = reconstructWorldPos(inUV, centerDepth);
        const mat4 invViewProj = inverse(scene.viewProj);
        const vec3 worldNormal = worldNormalFromDepth(inUV, centerDepth, invViewProj);
        const vec3 viewDirection = normalize(scene.cameraPos.xyz - worldPosition);
        col = applyDecals(col, worldPosition);
        col *= contactShadowVisibility(worldPosition);
        // Planar reflection for horizontal glossy surfaces: the wet floor and the water plain.
        col += planarReflection(inUV, worldPosition, worldNormal, viewDirection, 0.02);
        // Additive, so a reflection brightens a surface instead of replacing its shading.
        col += applyScreenSpaceReflections(inUV, worldPosition, worldNormal, viewDirection);
        col = applyHeightFog(col, inUV, centerDepth);
    }

    if (pp.grade1.w > 1e-4) {
        vec2 off = (inUV - 0.5) * pp.grade1.w * 0.012;
        col.r = texture(hdrSceneTex, inUV + off).r;
        col.b = texture(hdrSceneTex, inUV - off).b;
    }

    if (pp.flags.z == 0u) {
        uint tier = scene.lightCounts.z;
        if (pp.flags.w != 0u) tier = pp.flags.w;
        applyAnimeRtx(inUV, col, tier);
        col += computeAnimeSunLensFlare(inUV);
    }

    vec3 bloomCol = sampleBloom(inUV);
    vec3 halation = vec3(bloomCol.r * 1.18, bloomCol.g * 0.92, bloomCol.b * 0.88);
    col += halation;

    if (pp.flags.z != 0u) {
        outColor = vec4(clamp(col, 0.0, 1.0), 1.0);
        return;
    }

    float temp = pp.colorGrade2.x;
    float tint = pp.colorGrade2.y;
    col *= vec3(1.0 + temp * 0.14 + tint * 0.05, 1.0 - tint * 0.08, 1.0 - temp * 0.14 + tint * 0.05);
    col *= pp.grade0.x;

    if (pp.flags.x == 0u) {
        col = acesToneMap(col);
    } else if (pp.flags.x == 1u) {
        col = agxToneMap(col);
    } else if (pp.flags.x == 2u) {
        col = uchimuraToneMap(col);
    } else if (pp.flags.x == 3u) {
        col = uncharted2ToneMap(col);
    } else if (pp.flags.x == 4u) {
        col = col / (col + vec3(1.0));
    } else if (pp.flags.x == 6u) {
        // HDR10 Output: Linear Rec.709 -> ITU-R BT.2020 + 203-nit Paper White + SMPTE ST.2084 PQ EOTF^-1
        vec3 rec2020 = vec3(
            0.6274040 * col.r + 0.3292820 * col.g + 0.0433136 * col.b,
            0.0690970 * col.r + 0.9195400 * col.g + 0.0113612 * col.b,
            0.0163916 * col.r + 0.0880132 * col.g + 0.8955950 * col.b);
        vec3 nits = clamp(rec2020 * 203.0 / 10000.0, vec3(0.0), vec3(1.0));
        vec3 ym1 = pow(nits, vec3(0.1593017578125));
        col = pow((vec3(0.8359375) + 18.8515625 * ym1) / (vec3(1.0) + 18.6875 * ym1), vec3(78.84375));
    } else {
        col = clamp(col, 0.0, 1.0);
    }

    float lumaTone = luma(col);
    vec3 shadowSplit = vec3(0.95, 0.97, 1.08);
    vec3 highlightSplit = vec3(1.04, 1.01, 0.96);
    vec3 splitTint = mix(shadowSplit, highlightSplit, smoothstep(0.15, 0.85, lumaTone));
    col *= mix(vec3(1.0), splitTint, clamp(pp.colorGrade2.w, 0.0, 1.0));

    float maxC = max(max(col.r, col.g), col.b);
    float minC = min(min(col.r, col.g), col.b);
    float satCur = maxC - minC;
    float vibrance = 0.14 * (1.0 - satCur);
    col = mix(vec3(lumaTone), col, 1.0 + vibrance);

    col = (col - 0.5) * pp.grade0.y + 0.5;
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    col = mix(vec3(lum), col, pp.grade0.z);
    col = clamp(col, 0.0, 1.0);

    if (abs(pp.grade0.w - 1.0) > 1e-3) {
        col = pow(col, vec3(1.0 / max(0.1, pp.grade0.w)));
    }

    if (pp.grade1.z > 1e-4) {
        float d = length(inUV - 0.5) * 1.4142;
        float vig = 1.0 - smoothstep(0.45, 1.15, d) * pp.grade1.z;
        col *= vig;
    }

    if (pp.colorGrade2.z > 1e-4) {
        float gn = fract(sin(dot(inUV * pp.texelSize.zw + scene.envParams.x * 37.0, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
        col = clamp(col + gn * pp.colorGrade2.z, 0.0, 1.0);
    }

    // Optional Kuwahara Background Filter, Rotated Halftone Screentones, Speed-Lines & 2-Frame Impact Flash (pp.flags.w >= 2u)
    if (pp.flags.w >= 2u) {
        if (centerDepth > 3.6) {
            vec2 texel = pp.texelSize.xy;
            float bestVar = 1e9;
            vec3 bestMean = col;
            for (int q = 0; q < 4; ++q) {
                vec2 qSign = vec2((q & 1) == 0 ? -1.0 : 1.0, (q < 2) ? -1.0 : 1.0);
                vec3 m1 = vec3(0.0);
                float m2 = 0.0;
                for (int j = 0; j <= 2; ++j) {
                    for (int i = 0; i <= 2; ++i) {
                        vec3 s = texture(hdrSceneTex, inUV + qSign * vec2(float(i), float(j)) * texel).rgb;
                        float sl = dot(s, vec3(0.2126, 0.7152, 0.0722));
                        m1 += s;
                        m2 += sl * sl;
                    }
                }
                m1 /= 9.0;
                float ml = dot(m1, vec3(0.2126, 0.7152, 0.0722));
                float v = max(0.0, m2 / 9.0 - ml * ml);
                if (v < bestVar) {
                    bestVar = v;
                    bestMean = acesToneMap(m1);
                }
            }
            col = mix(col, bestMean, smoothstep(3.6, 5.2, centerDepth) * 0.65);
        }
        float aspect = pp.texelSize.z / max(pp.texelSize.w, 1.0);
        float curL = dot(col, vec3(0.2126, 0.7152, 0.0722));
        if (curL < 0.45 && centerDepth < 120.0) {
            vec2 rotUV = vec2(inUV.x * aspect * 0.7071 - inUV.y * 0.7071,
                              inUV.x * aspect * 0.7071 + inUV.y * 0.7071) * 145.0;
            vec2 cell = abs(fract(rotUV) - 0.5) * 2.0;
            if (length(cell) < clamp((0.45 - curL) * 1.8, 0.0, 0.8)) col *= 0.74;
        }
        vec2 dv = (inUV - vec2(0.5, 0.42)) * vec2(aspect, 1.0);
        float dist = length(dv);
        if (dist > 0.42) {
            float ang = atan(dv.y, dv.x);
            float sector = floor((ang + 3.14159265) / 6.2831853 * 130.0);
            float h = fract(sin(sector * 91.7 + floor(scene.envParams.x * 24.0) * 13.3) * 43758.5453);
            if (h > 0.70) {
                float af = abs(fract((ang + 3.14159265) / 6.2831853 * 130.0) - 0.5) * 2.0;
                float mask = (1.0 - smoothstep(0.15, 0.72, af)) * smoothstep(0.42, 0.88, dist);
                col = mix(col, vec3(0.98, 0.96, 1.0), mask * 0.65);
            }
        }
        if (pp.flags.w == 4u || pp.flags.w == 5u) {
            float stark = (curL > 0.48) ? 1.0 : 0.02;
            if (pp.flags.w == 5u) stark = 1.02 - stark;
            col = vec3(stark, stark * 0.97, stark * 0.99);
        }
    }

    outColor = vec4(col, 1.0);
}
