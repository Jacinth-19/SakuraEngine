#version 450

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inWorldNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inColor;
layout(location = 4) in vec3 inViewNormal;
layout(location = 5) in vec4 inLightClipPos;
layout(location = 6) in float inDebugWeight;

struct PointLightData {
    vec4 posRadius;    // xyz = worldPos, w = radius
    vec4 colorInt;     // rgb = color, w = intensity
};

struct AreaLightData {
    vec4 centerWidth;  // xyz = center, w = halfWidth
    vec4 normalHeight; // xyz = normal, w = halfHeight
    vec4 rightAxis;    // xyz = right axis, w = unused
    vec4 colorInt;     // rgb = color, w = intensity
};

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
    vec4 renderParams0;     // x = emissiveBoost, y = outlineMult, z = skinWarmth, w = hairAniso
    vec4 renderParams1;     // x = gridSpacing, y = gridOpacity, z = showPedestal, w = beatPulse
    vec4 outlineOverride;
    vec4 rimTintOverride;
    vec4 viewportSize;
    uvec4 debugParams;      // x = debugMode, y = selectedJoint, z = hasShadow, w = matcapOverride
    vec4 envParams;         // x = timeSec, y = cloudCoverage, z = sunGlow, w = starIntensity
    vec4 selectionOutline;
    uvec4 lightCounts;      // x = pointLightCount, y = areaLightCount, z = skyPreset, w = reflectZone
    PointLightData pointLights[6];
    AreaLightData areaLights[4];
} scene;

layout(set = 0, binding = 1) uniform sampler2D shadowMapTex;
layout(set = 0, binding = 2) uniform sampler2D studioMatcapTex;
layout(set = 0, binding = 3) uniform sampler2D vfxNoiseTex;

layout(set = 2, binding = 0) uniform MaterialUBO {
    vec4 baseColorFactor;
    vec4 shadeColorFactor;    // rgb = shadeColor, w = shadingToony
    vec4 rimColorFactor;      // rgb = rimColor, w = rimFresnelPower
    vec4 emissiveFactor;      // rgb = emissive, w = shadingShift
    vec4 outlineColorFactor;  // rgb = outlineColor, w = outlineWidth
    vec4 params0;             // x = rimLift, y = rimLightingMix, z = alphaCutoff, w = giEqualization
    vec4 params1;             // x = metallic, y = roughness, z = outlineWidthMode, w = hasNormalTex
    uvec4 flags;              // x = isMToon, y = alphaMode, z = doubleSided, w = hasMatcap
} mat;

layout(set = 2, binding = 1) uniform sampler2D baseColorTex;
layout(set = 2, binding = 2) uniform sampler2D shadeTex;
layout(set = 2, binding = 3) uniform sampler2D normalTex;
layout(set = 2, binding = 4) uniform sampler2D emissiveTex;
layout(set = 2, binding = 5) uniform sampler2D rimTex;
layout(set = 2, binding = 6) uniform sampler2D matcapTex;
// Baked lightmap: irradiance baked on the CPU (bakeLightmapIrradiance), encoded to sRGB RGBA8 and
// uploaded through the TextureUpload plan. Alpha is coverage, so an unbaked texel can be rejected.
layout(set = 2, binding = 7) uniform sampler2D lightmapTex;
// Roughness (r) + ambient occlusion (g) for this material, and the shared environment.
layout(set = 2, binding = 8) uniform sampler2D roughnessAoTex;
layout(set = 0, binding = 5) uniform sampler2D envRadianceTex;
layout(set = 0, binding = 6) uniform sampler2D envIrradianceTex;

layout(push_constant) uniform PushConstants {
    mat4 model;
    uint skinOffset;
    uint hasSkin;
    uint vertexCount;
    uint morphDeltaOffset;
    uint morphWeightOffset;
    uint activeMorphCount;
    uint pad0;
    uint toonParams; // 1 = apply the 2D SDF face shadow
    vec4 vfxParams; // x = vfxType (0..6), y = progress/time, z = intensity, w = blushAmount
    vec4 vfxTint;   // rgb = vfxTint, w = headWorldY
} pc;

layout(location = 0) out vec4 outColor;


// --- shared environment helpers (same constants as renderer::directionToEquirect) -------------
vec2 dirToEquirect(vec3 dir) {
    const vec3 d = normalize(dir);
    return vec2(fract(0.5 + atan(d.z, d.x) * 0.15915494309), clamp(0.5 - asin(clamp(d.y, -1.0, 1.0)) * 0.31830988618, 0.0, 1.0));
}
vec3 environmentRadiance(sampler2D envMap, vec3 dir, float roughness, float maxLod) {
    return textureLod(envMap, dirToEquirect(dir), clamp(roughness, 0.0, 1.0) * maxLod).rgb;
}
vec3 environmentIrradiance(sampler2D envMap, vec3 normal) {
    return texture(envMap, dirToEquirect(normal)).rgb;
}

const float kLightmapHalfExtent = 8.0;
const float kLightmapPlaneHeight = 0.03;
layout(location = 1) out vec4 outGBuffer;

float hash31(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float noise3(vec3 x) {
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = hash31(i + vec3(0, 0, 0));
    float n100 = hash31(i + vec3(1, 0, 0));
    float n010 = hash31(i + vec3(0, 1, 0));
    float n110 = hash31(i + vec3(1, 1, 0));
    float n001 = hash31(i + vec3(0, 0, 1));
    float n101 = hash31(i + vec3(1, 0, 1));
    float n011 = hash31(i + vec3(0, 1, 1));
    float n111 = hash31(i + vec3(1, 1, 1));
    return mix(
        mix(mix(n000, n100, f.x), mix(n010, n110, f.x), f.y),
        mix(mix(n001, n101, f.x), mix(n011, n111, f.x), f.y),
        f.z
    );
}

float fbm3(vec3 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        v += a * noise3(p);
        p = p * 2.07 + vec3(13.1, 7.7, 5.3);
        a *= 0.5;
    }
    return v;
}

const vec2 kPoisson16[16] = vec2[](
    vec2(-0.94201624, -0.39906216), vec2( 0.94558609, -0.76890725),
    vec2(-0.09418410, -0.92938870), vec2( 0.34495938,  0.29387760),
    vec2(-0.91588581,  0.45771432), vec2(-0.81544232, -0.87912464),
    vec2(-0.38277543,  0.27676845), vec2( 0.97484398,  0.75648379),
    vec2( 0.44323325, -0.97511554), vec2( 0.53742981, -0.47373420),
    vec2(-0.26496911, -0.41893023), vec2( 0.79197514,  0.19090188),
    vec2(-0.24188840,  0.99706507), vec2(-0.81409955,  0.91437590),
    vec2( 0.19984126,  0.78641367), vec2( 0.14383161, -0.14100790)
);

float interleavedGradientNoise(vec2 px) {
    return fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
}

// Tangentless derivative normal perturbation.
vec3 perturbNormal(vec3 N, vec3 V, vec2 uv) {
    vec3 mapN = texture(normalTex, uv).xyz * 2.0 - 1.0;
    if (length(mapN - vec3(0.0, 0.0, 1.0)) < 0.01) return N;
    vec3 dp1 = dFdx(inWorldPos);
    vec3 dp2 = dFdy(inWorldPos);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = dFdy(uv);
    vec3 dp2perp = cross(dp2, N);
    vec3 dp1perp = cross(N, dp1);
    vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
    float invmax = inversesqrt(max(dot(T, T), dot(B, B)) + 1e-8);
    mat3 TBN = mat3(T * invmax, B * invmax, N);
    return normalize(TBN * mapN);
}

float computeShadowFactor(vec4 lightClip, float ndotl) {
    if (scene.debugParams.z == 0u) return 1.0;
    vec3 projCoords = lightClip.xyz / max(lightClip.w, 1e-5);
    vec2 uv = projCoords.xy * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || projCoords.z < 0.0 || projCoords.z > 1.0) {
        return 1.0;
    }
    float bias = scene.lightDir.w + (1.0 - max(ndotl, 0.0)) * 0.0020;
    float radius = max(0.6, scene.fillLightDir.w) * 1.45;
    vec2 texelSize = vec2(1.0) / vec2(textureSize(shadowMapTex, 0));

    float ang = interleavedGradientNoise(gl_FragCoord.xy) * 6.2831853;
    float s = sin(ang);
    float c = cos(ang);
    mat2 rot = mat2(c, -s, s, c);

    uint rtxTier = scene.lightCounts.z;
    int tapCount = (rtxTier == 0u) ? 4 : ((rtxTier == 1u) ? 9 : 16);
    float shadow = 0.0;
    for (int i = 0; i < tapCount; ++i) {
        vec2 offset = (rot * kPoisson16[i]) * texelSize * radius;
        float pcfDepth = texture(shadowMapTex, uv + offset).r;
        shadow += (projCoords.z - bias > pcfDepth) ? 0.0 : 1.0;
    }
    shadow /= float(tapCount);
    float strength = clamp(scene.backLightDir.w, 0.0, 1.0);
    return mix(1.0, shadow, strength);
}

vec3 heatmapColor(float t) {
    t = clamp(t, 0.0, 1.0);
    if (t < 0.25) return mix(vec3(0.05, 0.08, 0.25), vec3(0.0, 0.75, 1.0), t * 4.0);
    if (t < 0.5) return mix(vec3(0.0, 0.75, 1.0), vec3(0.15, 0.95, 0.30), (t - 0.25) * 4.0);
    if (t < 0.75) return mix(vec3(0.15, 0.95, 0.30), vec3(1.0, 0.85, 0.10), (t - 0.5) * 4.0);
    return mix(vec3(1.0, 0.85, 0.10), vec3(1.0, 0.12, 0.10), (t - 0.75) * 4.0);
}

void main() {
    vec4 baseSample = texture(baseColorTex, inUV) * mat.baseColorFactor * inColor;
    float alpha = baseSample.a;

    if (mat.flags.y == 1u) {
        if (alpha < mat.params0.z) discard;
        alpha = 1.0;
    } else if (mat.flags.y == 0u) {
        alpha = 1.0;
    }

    vec3 N = normalize(inWorldNormal);
    if (!gl_FrontFacing && mat.flags.z != 0u) N = -N;
    vec3 V = normalize(scene.cameraPos.xyz - inWorldPos);
    if (mat.params1.w > 0.5) N = perturbNormal(N, V, inUV);

    float viewDist = length(scene.cameraPos.xyz - inWorldPos);
    outGBuffer = vec4(N, viewDist);

    // Dissolve teleport sweep: texture and FBM noise modulate a vertical edge.
    int vfxType = int(pc.vfxParams.x + 0.5);
    float vfxTime = scene.envParams.x;
    float vfxEdgeGlow = 0.0;
    float texNoise = texture(vfxNoiseTex, inWorldPos.xy * 1.15 + inWorldPos.zy * 0.75 + vec2(0.0, vfxTime * 0.14)).r;
    if (vfxType == 3) {
        float prog = clamp(pc.vfxParams.y, 0.0, 1.0);
        float n = mix(fbm3(inWorldPos * 4.5 + vec3(0.0, vfxTime * 0.25, 0.0)), texNoise, 0.65);
        float sweep = clamp((inWorldPos.y * 0.45 + 0.15) * 0.30 + n * 0.70, 0.0, 1.0);
        if (sweep < prog) discard;
        float distEdge = sweep - prog;
        vfxEdgeGlow = 1.0 - smoothstep(0.0, 0.12, distEdge);
    }

    // Procedural anime cheek blush and manga hatch marks on skin-like face pixels.
    float blushOverlay = 0.0;
    if (pc.vfxParams.w > 0.01 && pc.vfxTint.w > 0.2) {
        float headY = pc.vfxTint.w;
        float dy = inWorldPos.y - headY;
        float isSkin = smoothstep(0.015, 0.10, baseSample.r - baseSample.b) * step(0.42, baseSample.r);
        float faceBand = exp(-pow((dy - 0.015) / 0.075, 2.0));
        vec3 vN = normalize(inViewNormal);
        float cheekL = exp(-pow((vN.x - 0.36) / 0.22, 2.0));
        float cheekR = exp(-pow((vN.x + 0.36) / 0.22, 2.0));
        float cheekMask = (cheekL + cheekR) * smoothstep(0.05, 0.38, vN.z) * faceBand * isSkin;
        float hatch = 0.65 + 0.35 * smoothstep(0.25, 0.85, sin((inUV.x + inUV.y) * 280.0));
        blushOverlay = clamp(cheekMask * pc.vfxParams.w * hatch * 0.85, 0.0, 0.82);
        baseSample.rgb = mix(baseSample.rgb, vec3(1.0, 0.36, 0.48), blushOverlay * 0.65);
    }

    vec3 L = normalize(scene.lightDir.xyz);
    float ndotl = dot(N, L);
    float shadow = computeShadowFactor(inLightClipPos, ndotl);

    uint dbg = scene.debugParams.x;
    if (dbg == 1u) {
        vec2 c = floor(inUV * 16.0);
        float chk = mod(c.x + c.y, 2.0);
        outColor = vec4(mix(vec3(inUV, 0.25), vec3(0.92), chk * 0.35), alpha);
        return;
    } else if (dbg == 2u) {
        outColor = vec4(N * 0.5 + 0.5, alpha);
        return;
    } else if (dbg == 3u) {
        float d = clamp(length(scene.cameraPos.xyz - inWorldPos) / 10.0, 0.0, 1.0);
        outColor = vec4(vec3(1.0 - d), alpha);
        return;
    } else if (dbg == 4u) {
        outColor = vec4(heatmapColor(inDebugWeight), alpha);
        return;
    } else if (dbg == 7u) {
        outColor = vec4(vec3(shadow), alpha);
        return;
    }

    vec3 Lfill = normalize(scene.fillLightDir.xyz);
    vec3 Lback = normalize(scene.backLightDir.xyz);
    vec3 keyLight = scene.lightColor.rgb * scene.lightColor.a * shadow;
    vec3 fillLight = scene.fillLightColor.rgb * scene.fillLightColor.a * max(dot(N, Lfill) * 0.5 + 0.5, 0.0);
    vec3 backLight = scene.backLightColor.rgb * scene.backLightColor.a * pow(max(dot(N, Lback), 0.0), 1.5);

    vec3 skyBounceUp = mix(scene.skyHorizonColor.rgb, scene.skyTopColor.rgb, 0.55);
    vec3 skyBounceDown = mix(scene.skyGroundColor.rgb, scene.skyHorizonColor.rgb, 0.25);
    vec3 skyHemi = mix(skyBounceDown, skyBounceUp, clamp(N.y * 0.5 + 0.5, 0.0, 1.0));
    // The stage is 16 m across and the bake is taken on the floor plane; the bounds and the plane
    // height are the same constants the renderer bakes with (kLightmapHalfExtent / kLightmapPlaneHeight).
    const vec2 lightmapUv = (inWorldPos.xz + vec2(kLightmapHalfExtent)) / (2.0 * kLightmapHalfExtent);
    const vec4 baked = texture(lightmapTex, clamp(lightmapUv, vec2(0.0), vec2(1.0)));
    // Fade the bake out as geometry leaves the floor, so a tall mesh is not lit by the texel under
    // its feet alone.
    const float materialAo = texture(roughnessAoTex, inUV).g;
    const float ambientOcclusion = clamp(materialAo, 0.0, 1.0);
    const float bakeWeight = baked.a * smoothstep(3.5, 0.15, abs(inWorldPos.y - kLightmapPlaneHeight));
    const vec3 bakedGi = baked.rgb;
    // Ambient now comes from the environment irradiance map (the same convolution the CPU tests
    // cover), gated by the baked lightmap coverage and the material's AO map.
    const vec3 envDiffuse = environmentIrradiance(envIrradianceTex, N);
    vec3 ambient = mix(scene.ambientColor.rgb * scene.ambientColor.a, envDiffuse, 0.72);
    ambient = ambient * mix(1.0, ambientOcclusion, 0.85);
    ambient = mix(ambient, ambient * 0.45 + bakedGi, clamp(bakeWeight, 0.0, 1.0) * 0.75);

    vec3 finalRgb = vec3(0.0);
    vec3 rimContrib = vec3(0.0);
    vec3 shadeOnlyRgb = vec3(0.0);

    if (mat.flags.x != 0u) {
        vec3 litColor = baseSample.rgb;
        vec3 baseTexRgb = texture(baseColorTex, inUV).rgb * inColor.rgb;
        vec3 shadeSample = texture(shadeTex, inUV).rgb;
        vec3 shadeColor = baseTexRgb * shadeSample * mat.shadeColorFactor.rgb;

        float toony = clamp(mat.shadeColorFactor.w, 0.0, 0.99);
        float shift = mat.emissiveFactor.w;
        float feather = max(0.002, (1.0 - toony) * 0.5);

        // Wicked Engine SHADERTYPE_CARTOON (brdf.hlsli): 2-stage monochrome wraparound -> smoothstep -> warm SSS tint
        float shading = 0.0;
        if (mat.flags.x == 2u) {
            float sssWrap = 0.24 * scene.renderParams0.z;
            float ndlMono = ((ndotl + shift) + sssWrap) / (1.0 + sssWrap);
            shading = smoothstep(0.005, max(0.05, feather * 1.35), ndlMono) * mix(0.32, 1.0, shadow);
            vec3 sssTint = vec3(1.0, 0.58, 0.556);
            shadeColor = mix(shadeColor, shadeColor * sssTint * 1.16, clamp(scene.renderParams0.z * 0.45, 0.0, 0.45));
        } else {
            shading = smoothstep(-feather, feather, ndotl + shift) * mix(0.28, 1.0, shadow);
        }

        float terminator = exp(-pow((ndotl + shift) * 4.5, 2.0)) * scene.renderParams0.z;
        shadeColor += vec3(0.24, 0.07, 0.03) * terminator * litColor;
        shadeColor = mix(shadeColor, shadeColor * vec3(1.06, 0.97, 1.12), 0.32);

        vec3 gi = mix(ambient, vec3(dot(ambient, vec3(0.2126, 0.7152, 0.0722))), mat.params0.w * 0.5);
        vec3 baseShaded = mix(shadeColor, litColor, shading);
        shadeOnlyRgb = baseShaded;

        vec3 totalLight = keyLight * mix(0.42, 0.92, shading) + fillLight * 0.45 + backLight * 0.38 + gi * 0.78;
        finalRgb = baseShaded * totalLight;

        vec3 H = normalize(L + V);
        float NoH = clamp(dot(N, H), 0.0, 1.0);
        float corneaSpec = (mat.flags.x == 2u)
            ? smoothstep(0.978, 0.992, NoH) * 0.22 * shadow
            : pow(NoH, 48.0) * 0.14 * shadow;
        finalRgb += scene.lightColor.rgb * corneaSpec;

        // Wicked Engine SHADERTYPE_PBR_CLOTH Charlie microfacet sheen (Estevez & Kulla 2017)
        if ((mat.flags.z & 2u) != 0u) {
            float sheenRough = clamp(mat.params1.y, 0.18, 0.85);
            float invAlpha = 1.0 / sheenRough;
            float sin2h = max(1.0 - NoH * NoH, 0.0078125);
            float dCharlie = clamp((2.0 + invAlpha) * pow(sin2h, invAlpha * 0.5) / 6.2831853, 0.0, 4.0);
            float sheenVis = 1.0 / max(4.0 * (max(dot(N, L), 0.0) + max(dot(N, V), 0.0) - max(dot(N, L), 0.0) * max(dot(N, V), 0.0)), 0.35);
            vec3 sheenCol = mix(litColor, mat.rimColorFactor.rgb, 0.55);
            finalRgb += sheenCol * dCharlie * sheenVis * max(dot(N, L) * 0.5 + 0.5, 0.0) * 0.16;
        }

        // Anisotropic hair angel-ring highlight
        if (scene.renderParams0.w > 0.01) {
            vec3 Hshift = normalize(L + V + vec3(0.0, 0.24, 0.0));
            float anisoPrimary = pow(clamp(1.0 - abs(Hshift.y), 0.0, 1.0), 22.0);
            float anisoSecondary = pow(clamp(1.0 - abs(H.y), 0.0, 1.0), 12.0) * 0.45;
            float hairMask = (mat.params1.y < 0.30) ? 1.65 : 0.45;
            finalRgb += mix(baseSample.rgb, mat.rimColorFactor.rgb, 0.55) *
                        (anisoPrimary + anisoSecondary) * max(dot(N, L) * 0.5 + 0.5, 0.0) *
                        scene.renderParams0.w * 0.38 * hairMask;
        }

        if (mat.flags.w != 0u) {
            vec2 mcUV = normalize(inViewNormal).xy * 0.5 + 0.5;
            finalRgb += texture(matcapTex, mcUV).rgb * 0.35;
        }
        if (scene.debugParams.w != 0u) {
            vec2 mcUV = normalize(inViewNormal).xy * 0.5 + 0.5;
            finalRgb += texture(studioMatcapTex, mcUV).rgb * 0.30;
        }

        float fresnel = clamp(1.0 - max(dot(N, V), 0.0) + mat.params0.x, 0.0, 1.0);
        float rimPower = max(0.01, mat.rimColorFactor.w);
        float rimIntensity = pow(fresnel, rimPower);
        vec3 rimTexCol = texture(rimTex, inUV).rgb;
        vec3 rimBaseCol = mix(mat.rimColorFactor.rgb, scene.rimTintOverride.rgb, scene.rimTintOverride.a);
        vec3 rimLit = mix(vec3(1.0), keyLight * shading + gi, mat.params0.y);
        rimContrib = rimBaseCol * rimTexCol * rimIntensity * rimLit * (0.76 + scene.renderParams1.w * 0.85);
        vec3 skyFigureRim = mix(scene.skyHorizonColor.rgb, vec3(1.0), 0.45) * pow(fresnel, 3.0) * clamp(N.y * 0.5 + 0.5, 0.0, 1.0) * 0.20;
        finalRgb += rimContrib + skyFigureRim;
    } else {
        float halfLambert = ndotl * 0.5 + 0.5;
        vec3 H = normalize(L + V);
        float rough = clamp(mat.params1.y, 0.08, 1.0);
        float shininess = mix(128.0, 6.0, rough);
        float spec = pow(max(dot(N, H), 0.0), shininess) * mix(0.35, 0.04, rough);

        vec3 hemi = mix(ambient * 0.55, ambient * 0.95, N.y * 0.5 + 0.5);
        finalRgb = baseSample.rgb * (keyLight * max(ndotl, 0.0) + fillLight * 0.5 + backLight * 0.35 + hemi * halfLambert)
                 + vec3(spec) * keyLight;
        shadeOnlyRgb = baseSample.rgb * halfLambert;
    }

    // Point lights and representative-point rectangular area lights.
    vec3 extraDiffuse = vec3(0.0);
    vec3 extraSpec = vec3(0.0);
    float roughVal = (mat.flags.x != 0u) ? 0.36 : clamp(mat.params1.y, 0.08, 1.0);
    float shininessVal = mix(96.0, 12.0, roughVal);

    uint ptCount = min(scene.lightCounts.x, 6u);
    for (uint li = 0u; li < ptCount; ++li) {
        vec3 lp = scene.pointLights[li].posRadius.xyz;
        float lr = max(scene.pointLights[li].posRadius.w, 0.25);
        vec3 lcol = scene.pointLights[li].colorInt.rgb * scene.pointLights[li].colorInt.w;
        vec3 toL = lp - inWorldPos;
        float dist = length(toL);
        if (dist < lr) {
            vec3 Lpt = toL / max(dist, 1e-4);
            float u = clamp(dist / lr, 0.0, 1.0);
            float att = pow(1.0 - u * u, 2.0) / (1.0 + dist * dist * 0.45);
            float ndlPt = (mat.flags.x != 0u) ? smoothstep(-0.25, 0.45, dot(N, Lpt)) : max(dot(N, Lpt), 0.0);
            extraDiffuse += lcol * ndlPt * att;
            vec3 Hpt = normalize(Lpt + V);
            float sp = pow(max(dot(N, Hpt), 0.0), shininessVal) * (0.28 + 0.18 * scene.skyGroundColor.a);
            extraSpec += lcol * sp * att;
        }
    }

    uint arCount = min(scene.lightCounts.y, 4u);
    for (uint ai = 0u; ai < arCount; ++ai) {
        vec3 c = scene.areaLights[ai].centerWidth.xyz;
        float hw = max(scene.areaLights[ai].centerWidth.w, 0.05);
        vec3 nA = normalize(scene.areaLights[ai].normalHeight.xyz);
        float hh = max(scene.areaLights[ai].normalHeight.w, 0.05);
        vec3 rA = normalize(scene.areaLights[ai].rightAxis.xyz);
        vec3 uA = normalize(cross(nA, rA));
        vec3 acol = scene.areaLights[ai].colorInt.rgb * scene.areaLights[ai].colorInt.w;

        vec3 dP = inWorldPos - c;
        float px = clamp(dot(dP, rA), -hw, hw);
        float py = clamp(dot(dP, uA), -hh, hh);
        vec3 closestPt = c + rA * px + uA * py;
        vec3 toA = closestPt - inWorldPos;
        float distA = length(toA);
        vec3 Larea = toA / max(distA, 1e-4);
        float facingA = clamp(dot(nA, -Larea) * 0.65 + 0.35, 0.0, 1.0);
        float attA = clamp((hw * hh * 0.45 + 0.38) / (1.0 + distA * distA * 0.48), 0.0, 1.25);
        float ndlA = (mat.flags.x != 0u) ? smoothstep(-0.20, 0.50, dot(N, Larea)) : max(dot(N, Larea), 0.0);
        extraDiffuse += acol * ndlA * facingA * attA * 0.38;

        vec3 R = reflect(-V, N);
        float rDotN = dot(R, nA);
        vec3 specPt = closestPt;
        if (abs(rDotN) > 1e-4) {
            float tHit = dot(c - inWorldPos, nA) / rDotN;
            if (tHit > 0.0) {
                vec3 hit = inWorldPos + R * tHit - c;
                specPt = c + rA * clamp(dot(hit, rA), -hw, hw) + uA * clamp(dot(hit, uA), -hh, hh);
            }
        }
        vec3 Lspec = normalize(specPt - inWorldPos);
        float specAlign = max(dot(R, Lspec), 0.0);
        float areaSpec = pow(specAlign, mix(54.0, 8.0, roughVal)) * facingA * attA * 0.24;
        extraSpec += acol * areaSpec;
    }

    extraDiffuse = extraDiffuse / (vec3(1.0) + extraDiffuse * 0.48);
    extraSpec = extraSpec / (vec3(1.0) + extraSpec * 0.65);
    finalRgb += baseSample.rgb * extraDiffuse + extraSpec;

    if (scene.skyGroundColor.a > 0.05) {
        vec3 R = reflect(-V, N);
        float floorBounce = (1.0 - smoothstep(-0.55, 0.05, R.y)) * pow(1.0 - max(dot(N, V), 0.0), 2.5);
        vec3 bounceCol = mix(scene.skyHorizonColor.rgb * 0.55, scene.ambientColor.rgb, 0.4);
        finalRgb += bounceCol * floorBounce * scene.skyGroundColor.a * 0.35;
    }

    if (dbg == 5u) {
        outColor = vec4(shadeOnlyRgb, alpha);
        return;
    } else if (dbg == 6u) {
        outColor = vec4(rimContrib, alpha);
        return;
    }

    vec3 emissive = texture(emissiveTex, inUV).rgb * mat.emissiveFactor.rgb * scene.renderParams0.x;
    finalRgb += emissive;
    if (blushOverlay > 0.01) {
        finalRgb = mix(finalRgb, finalRgb * vec3(1.05, 0.65, 0.72) + vec3(0.28, 0.04, 0.08), blushOverlay * 0.72);
    }

    float fresnelVfx = pow(clamp(1.0 - max(dot(N, V), 0.0), 0.0, 1.0), 2.2);
    float vfxInt = clamp(pc.vfxParams.z, 0.0, 2.5);
    if (vfxType == 1) {
        float holoNoise = texture(vfxNoiseTex, vec2(inWorldPos.x * 1.6 + vfxTime * 0.12, inWorldPos.y * 2.2 - vfxTime * 0.55)).r;
        float scan = 0.42 + 0.58 * smoothstep(-0.2, 0.85, sin(inWorldPos.y * 85.0 - vfxTime * 11.0 + holoNoise * 2.5));
        float grid = smoothstep(0.86, 0.98, max(abs(sin(inWorldPos.x * 24.0)), abs(sin(inWorldPos.z * 24.0))));
        float flicker = 0.86 + 0.14 * sin(vfxTime * 37.0 + holoNoise * 4.0);
        vec3 holoCol = mix(pc.vfxTint.rgb, vec3(0.95, 0.35, 1.0), clamp(fresnelVfx * 0.55 + holoNoise * 0.25, 0.0, 1.0));
        float lumH = dot(finalRgb, vec3(0.3, 0.59, 0.11));
        finalRgb = mix(holoCol * 0.32, holoCol * (0.65 + lumH * 1.15), 0.94) * scan * flicker;
        finalRgb += holoCol * (fresnelVfx * 1.65 + grid * 0.85 + pow(holoNoise, 3.0) * 0.65) * vfxInt;
        alpha = clamp(alpha * mix(0.62, 0.96, fresnelVfx + grid * 0.5), 0.2, 1.0);
    } else if (vfxType == 2) {
        vec3 R = reflect(-V, N);
        vec3 warpN = N * 0.22 + vec3(sin(inWorldPos.y * 18.0 + vfxTime * 4.5), cos(inWorldPos.x * 16.0 - vfxTime * 3.8), 0.0) * 0.14;
        vec3 refrDir = normalize(mix(-V, R, 0.35) + warpN);
        vec3 skyEnv = mix(scene.skyGroundColor.rgb, mix(scene.skyHorizonColor.rgb, scene.skyTopColor.rgb, clamp(refrDir.y * 0.8 + 0.3, 0.0, 1.0)), smoothstep(-0.25, 0.35, refrDir.y));
        float ripple = 0.5 + 0.5 * sin(inWorldPos.y * 28.0 + inWorldPos.x * 14.0 - vfxTime * 5.0 + texNoise * 3.0);
        vec3 camoRim = mix(vec3(0.45, 0.95, 1.0), vec3(0.85, 0.55, 1.0), ripple);
        finalRgb = mix(skyEnv * 0.92, finalRgb * 0.35, 0.15) + camoRim * pow(fresnelVfx, 1.6) * 0.85 * vfxInt;
        alpha = clamp(0.28 + fresnelVfx * 0.62, 0.18, 0.95);
    } else if (vfxType == 3) {
        vec3 beamCol = mix(vec3(0.15, 0.95, 1.0), vec3(1.0, 0.45, 0.95), fresnelVfx);
        float beamBand = pow(0.5 + 0.5 * sin(inWorldPos.x * 40.0 + inWorldPos.z * 40.0 + vfxTime * 8.0 + texNoise * 4.0), 3.0);
        finalRgb += beamCol * (vfxEdgeGlow * 3.4 + beamBand * vfxEdgeGlow * 1.6) * vfxInt;
    } else if (vfxType == 4) {
        float pulse = 0.55 + 0.45 * abs(sin(vfxTime * 16.0));
        float glitchBar = smoothstep(0.70, 0.98, sin(inWorldPos.y * 55.0 + vfxTime * 42.0 + texNoise * 5.0));
        vec3 dmgCol = mix(vec3(1.0, 0.12, 0.12), vec3(1.0, 0.85, 0.72), fresnelVfx * 0.65);
        finalRgb = mix(finalRgb, dmgCol * 1.35, clamp(pulse * 0.62 * vfxInt, 0.0, 0.88));
        finalRgb += dmgCol * (fresnelVfx * 1.6 + glitchBar * 0.85 + pow(texNoise, 2.5) * 0.45) * pulse * vfxInt;
    } else if (vfxType == 5) {
        float ang = atan(inWorldPos.z, inWorldPos.x);
        float helix = smoothstep(0.58, 0.96, sin(inWorldPos.y * 10.0 - vfxTime * 6.5 + ang * 2.0 + texNoise * 2.2));
        float sparkle = pow(texNoise, 3.5) * 2.4;
        vec3 healCol = mix(vec3(0.15, 1.0, 0.58), vec3(0.55, 1.0, 0.92), fresnelVfx);
        finalRgb += healCol * (helix * 0.80 + fresnelVfx * 1.15 + sparkle * 0.65) * vfxInt;
    } else if (vfxType == 6) {
        float wavePos = inWorldPos.y * 2.4 + length(inWorldPos.xz) * 1.8 - vfxTime * 2.8 + texNoise * 2.6;
        vec3 rainbow = 0.52 + 0.48 * cos(wavePos + vec3(0.0, 2.094, 4.188));
        float irid = 0.45 + 0.55 * fresnelVfx;
        float band = 0.35 + 0.65 * (0.5 + 0.5 * sin(wavePos * 2.0));
        finalRgb = mix(finalRgb, finalRgb * (0.5 + rainbow * 1.35) + rainbow * 0.35, clamp(irid * band * vfxInt, 0.0, 0.92));
    }

    // AAA Anime 2D SDF Face Shadow + Kajiya-Kay Dual-Shift + View-Space MatCap Angel Ring parity with SoftwareRenderer
    if (pc.toonParams > 0u && inWorldPos.y > (pc.vfxTint.w - 0.16)) {
        vec3 Lxz = normalize(vec3(scene.lightDir.x, 0.0, scene.lightDir.z) + vec3(1e-5, 0.0, 1e-5));
        float fDotL = clamp(Lxz.z, -1.0, 1.0);
        float rDotL = Lxz.x;
        float lx = inWorldPos.x * (rDotL >= 0.0 ? 1.0 : -1.0);
        float ly = inWorldPos.y - pc.vfxTint.w;
        float sdf = clamp(0.50 + lx * 1.85 - abs(ly) * 0.72 + cos(clamp(lx * 6.0, -3.14, 3.14)) * 0.14, 0.0, 1.0);
        float thresh = 0.50 - 0.48 * fDotL;
        float sdfLit = smoothstep(thresh - 0.055, thresh + 0.055, sdf);
        finalRgb *= mix(0.86, 1.04, sdfLit);
    }
    if (mat.params1.y < 0.32) {
        vec3 nView = normalize(mat3(scene.view) * N);
        float ring = exp(-pow((nView.y - 0.36) * 6.5, 2.0)) * (1.0 - abs(nView.x) * 0.45);
        finalRgb += vec3(0.46, 0.32, 0.78) * ring * 0.38;
    }

    // Distance fog is applied once, in the composite (post.frag::applyHeightFog), so it matches
    // renderer::fogOpticalDepth instead of being a per-object exponential.

    outColor = vec4(finalRgb, alpha);
}
