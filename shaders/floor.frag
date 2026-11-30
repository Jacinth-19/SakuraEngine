#version 450

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec4 inLightClipPos;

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
    vec4 renderParams1;     // x = gridSpacing, y = gridOpacity, z = showPedestal, w = beatPulse
    vec4 outlineOverride;
    vec4 rimTintOverride;
    vec4 viewportSize;
    uvec4 debugParams;
    vec4 envParams;
    vec4 selectionOutline;
    uvec4 lightCounts;      // x = point lights, y = area lights, z = tier, w = reflect zone
    PointLightData pointLights[6];
    AreaLightData areaLights[4];
} scene;

layout(set = 0, binding = 1) uniform sampler2D shadowMapTex;
layout(set = 0, binding = 5) uniform sampler2D envRadianceTex;
layout(set = 0, binding = 6) uniform sampler2D envIrradianceTex;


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

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGBuffer;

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

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash21(i), hash21(i + vec2(1, 0)), f.x),
               mix(hash21(i + vec2(0, 1)), hash21(i + vec2(1, 1)), f.x), f.y);
}

float gridLine(vec2 coord, float spacing, float thickness) {
    vec2 p = coord / max(spacing, 0.05);
    vec2 grid = abs(fract(p - 0.5) - 0.5) / max(fwidth(p), vec2(0.0001));
    float d = min(grid.x, grid.y);
    return 1.0 - min(d / thickness, 1.0);
}

float floorShadow(vec4 lightClip) {
    if (scene.debugParams.z == 0u) return 1.0;
    vec3 projCoords = lightClip.xyz / max(lightClip.w, 1e-5);
    vec2 uv = projCoords.xy * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || projCoords.z < 0.0 || projCoords.z > 1.0) {
        return 1.0;
    }
    vec2 texelSize = vec2(1.0) / vec2(textureSize(shadowMapTex, 0));
    float bias = max(0.0008, scene.lightDir.w);
    float radius = max(0.8, scene.fillLightDir.w) * 1.65;

    float ang = interleavedGradientNoise(gl_FragCoord.xy) * 6.2831853;
    float s = sin(ang);
    float c = cos(ang);
    mat2 rot = mat2(c, -s, s, c);

    float shadow = 0.0;
    for (int i = 0; i < 16; ++i) {
        float d = texture(shadowMapTex, uv + (rot * kPoisson16[i]) * texelSize * radius).r;
        shadow += (projCoords.z - bias > d) ? 0.0 : 1.0;
    }
    shadow /= 16.0;
    return mix(1.0, shadow, clamp(scene.backLightDir.w, 0.0, 1.0));
}

// Caustics under the wet floor (mirror of renderer::causticAt). Two warped ridge fields: the warp is
// what makes refracted light look like filaments rather than marble. The pattern is centred on its own
// mean so it redistributes light instead of dimming the floor by half.
float causticPattern(vec2 worldXZ, float timeSec, float waterDepth) {
    const float scale = 2.4;
    const float speed = 0.35;
    const float sharpness = 6.0;
    vec2 p = vec2(worldXZ.x * scale + timeSec * speed, worldXZ.y * scale - timeSec * speed * 0.6);
    float warpX = noise2(vec2(p.x * 0.7 + 11.3, p.y * 0.7 - 4.7)) - 0.5;
    float warpY = noise2(vec2(p.x * 0.7 - 7.1, p.y * 0.7 + 3.3)) - 0.5;
    vec2 warped = p + vec2(warpX, warpY) * 0.55;
    float ridgeA = 1.0 - abs(noise2(warped) * 2.0 - 1.0);
    float ridgeB = 1.0 - abs(noise2(vec2(warped.x * 1.7 + 5.5, warped.y * 1.7 - 2.5)) * 2.0 - 1.0);
    float shaped = pow(clamp(ridgeA * 0.62 + ridgeB * 0.48, 0.0, 1.0), sharpness);
    const float centre = 0.5 / (1.0 + 0.35 * sharpness);
    float depthFade = exp(-max(waterDepth, 0.0) * 0.25);
    return clamp((0.5 + (shaped - centre) * 2.0 * 0.85) * depthFade, 0.0, 1.0);
}

void main() {
    float r = length(inWorldPos.xz);
    float fade = 1.0 - smoothstep(8.0, 22.0, r);
    if (fade <= 0.001) discard;

    float spacing = max(0.1, scene.renderParams1.x);
    float minor = gridLine(inWorldPos.xz, spacing * 0.25, 1.0) * 0.14;
    float major = gridLine(inWorldPos.xz, spacing, 1.25) * 0.30;

    vec2 fw = max(fwidth(inWorldPos.xz), vec2(0.001));
    float axisZ = (1.0 - min(abs(inWorldPos.x) / max(fw.x * 1.6, 0.002), 1.0)) * 0.35;
    float axisX = (1.0 - min(abs(inWorldPos.z) / max(fw.y * 1.6, 0.002), 1.0)) * 0.35;

    float puddleNoise = noise2(inWorldPos.xz * 0.65);
    float mirrorZone = smoothstep(0.35, 0.72, puddleNoise) * 0.5 + 0.5;
    float reflStrength = clamp(scene.skyGroundColor.a * mirrorZone, 0.0, 1.0);
    vec2 rippleCell = fract(inWorldPos.xz * 0.42) - 0.5;
    float ripplePhase = sin(length(rippleCell) * 34.0 - scene.envParams.x * 5.2) * exp(-length(rippleCell) * 4.5);

    vec3 baseCol = mix(vec3(0.08, 0.10, 0.15), scene.skyHorizonColor.rgb * 0.35, 0.35);
    vec3 col = baseCol;
    col = mix(col, vec3(0.24, 0.29, 0.40), minor);
    col = mix(col, vec3(0.36, 0.43, 0.58), major);
    col = mix(col, vec3(0.84, 0.28, 0.32), axisX);
    col = mix(col, vec3(0.24, 0.62, 0.94), axisZ);

    // Caustics live in the wet zone and fade in with the mirror strength, so the dry concrete keeps
    // its texture and only the puddles carry the pattern. Doubling keeps the mean at 1.0: the pattern
    // redistributes the light that is already there.
    const float caustic = causticPattern(inWorldPos.xz, scene.envParams.x, 0.25);
    col *= mix(1.0, caustic * 2.0, clamp(reflStrength, 0.0, 1.0) * 0.6);

    float pedestalAlpha = 0.0;
    if (scene.renderParams1.z > 0.5) {
        float ring = exp(-pow((r - 0.85) * 28.0, 2.0));
        float innerDisc = (1.0 - smoothstep(0.80, 0.88, r)) * 0.28;
        vec3 ringCol = mix(vec3(0.28, 0.68, 0.98), vec3(0.70, 0.92, 1.0), scene.renderParams1.w);
        col = mix(col, vec3(0.11, 0.14, 0.22), innerDisc);
        col += ringCol * ring * (0.55 + scene.renderParams1.w * 0.5);
        pedestalAlpha = max(ring * 0.65, innerDisc);
    }

    vec3 N = normalize(vec3(ripplePhase * 0.045 * reflStrength, 1.0, ripplePhase * 0.045 * reflStrength));
    vec3 V = normalize(scene.cameraPos.xyz - inWorldPos);
    vec3 R = reflect(-V, N);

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
            float att = pow(1.0 - u * u, 2.0) / (1.0 + dist * dist * 0.35);
            col += lcol * max(Lpt.y, 0.0) * att * 0.45;
            vec3 Hpt = normalize(Lpt + V);
            float spec = pow(max(Hpt.y, 0.0), mix(18.0, 96.0, reflStrength));
            col += lcol * spec * att * (0.25 + 1.15 * reflStrength);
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
        vec3 closestPt = c + rA * clamp(dot(dP, rA), -hw, hw) + uA * clamp(dot(dP, uA), -hh, hh);
        vec3 toA = closestPt - inWorldPos;
        float distA = length(toA);
        vec3 Larea = toA / max(distA, 1e-4);
        float attA = (hw * hh * 2.2 + 0.6) / (1.0 + distA * distA * 0.30);
        col += acol * max(Larea.y, 0.0) * attA * 0.32;

        float rDotN = dot(R, nA);
        if (abs(rDotN) > 1e-4) {
            float tHit = dot(c - inWorldPos, nA) / rDotN;
            if (tHit > 0.0) {
                vec3 hit = inWorldPos + R * tHit - c;
                vec2 localHit = vec2(dot(hit, rA), dot(hit, uA));
                vec2 clampedHit = vec2(clamp(localHit.x, -hw, hw), clamp(localHit.y, -hh, hh));
                float edgeDist = length(localHit - clampedHit);
                float blur = mix(0.65, 0.06, reflStrength);
                float rectMask = exp(-edgeDist / max(blur, 0.02));
                col += acol * rectMask * (0.18 + 0.95 * reflStrength) * (1.0 / (1.0 + tHit * 0.06));
            }
        }
    }

    // Environment reflection: the same radiance map the sky draws, sampled through the roughness
    // mip chain. The grid stays crisp in the polished zones and blurs where the surface is rough.
    const float floorRoughness = mix(0.55, 0.06, reflStrength);
    const vec3 envSpecular = environmentRadiance(envRadianceTex, R, floorRoughness, 7.0);
    if (reflStrength > 0.01) {
        float fres = pow(1.0 - clamp(V.y, 0.0, 1.0), 2.8);
        col += envSpecular * (0.10 + 0.85 * fres) * reflStrength;
    }
    // Diffuse ambient from the environment's cosine convolution instead of a flat constant.
    const vec3 envDiffuse = environmentIrradiance(envIrradianceTex, N);
    col = mix(col, col * (0.35 + 0.85 * envDiffuse), 0.55);

    float shadow = floorShadow(inLightClipPos);

    // Wicked Engine analytical Capsule Soft Shadows (capsuleShadowHF.hlsli: Oat & Sander 2007)
    // Controlled via scene.skyTopColor.a (0 = off, >0 = 1 - fade)
    if (scene.skyTopColor.a > 0.01) {
        vec3 coneDir = normalize(scene.lightDir.xyz);
        float coneAngle = 0.58;
        float cosCone = cos(coneAngle);
        const vec3 capA[3] = vec3[](vec3(0.0, 0.98, 0.0), vec3(-0.14, 0.08, 0.03), vec3(0.14, 0.08, 0.03));
        const vec3 capB[3] = vec3[](vec3(0.0, 1.85, 0.0), vec3(-0.135, 0.88, 0.0), vec3(0.135, 0.88, 0.0));
        const float capR[3] = float[](0.25, 0.115, 0.115);
        float capShadow = 1.0;
        for (int ci = 0; ci < 3; ++ci) {
            vec3 ld = capB[ci] - capA[ci];
            vec3 l0 = capA[ci] - inWorldPos;
            float a = dot(coneDir, ld);
            float denom = max(dot(ld, ld) - a * a, 1e-5);
            float t = clamp(dot(l0, coneDir * a - ld) / denom, 0.0, 1.0);
            vec3 occluder = (capA[ci] + ld * t) - inWorldPos;
            float len2 = max(dot(occluder, occluder), 1e-5);
            float cosPhi = dot(occluder * inversesqrt(len2), coneDir);
            float cosTheta = sqrt(len2 / (capR[ci] * capR[ci] + len2));
            float r1 = acos(clamp(cosTheta, 0.0, 1.0));
            float d = acos(clamp(cosPhi, -1.0, 1.0));
            float inter = 0.0;
            if (min(r1, coneAngle) <= max(r1, coneAngle) - d) {
                inter = 1.0 - max(cosTheta, cosCone);
            } else if (r1 + coneAngle > d) {
                float dl = abs(r1 - coneAngle);
                float x = 1.0 - clamp((d - dl) / max(r1 + coneAngle - dl, 1e-4), 0.0, 1.0);
                inter = x * x * (-2.0 * x + 3.0) * (1.0 - max(cosTheta, cosCone));
            }
            float occ = clamp(1.0 - inter / max(1.0 - cosCone, 1e-4), 0.0, 1.0);
            capShadow *= occ;
        }
        shadow = min(shadow, mix(1.0, capShadow, clamp(scene.skyTopColor.a, 0.0, 1.0)));
    }

    col *= mix(0.42, 1.0, shadow);

    float lineAlpha = max(max(minor, major), max(axisX, axisZ));
    float shadowDarkness = (1.0 - shadow) * 0.58;
    float alpha = clamp(max(max(lineAlpha, pedestalAlpha), max(shadowDarkness, 0.32 + reflStrength * 0.45)) * scene.renderParams1.y, 0.0, 0.94) * fade;
    if (alpha <= 0.004) discard;

    outColor = vec4(col, alpha);
    outGBuffer = vec4(0.0, 1.0, 0.0, length(scene.cameraPos.xyz - inWorldPos));
}
