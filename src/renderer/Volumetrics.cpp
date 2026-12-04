#include "sakura/renderer/Volumetrics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace sakura::renderer {
namespace {

float saturate(float v) noexcept { return std::clamp(v, 0.0f, 1.0f); }

// An integer hash, not `fract(sin(dot(p, ...)) * 43758.5)`. The sin hash is chaotic in the last bits,
// so a compiler that contracts `a * b + c` into an FMA (or a GPU whose sin is 1 ulp off) produces a
// *completely different* noise field, and the CPU and GLSL clouds would disagree on every puff. Integer
// arithmetic is bit-exact on both, which is what makes the shader port a port rather than a lookalike.
std::uint32_t hashUint(std::uint32_t x) noexcept {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

float hash12(Vec2 p) noexcept {
    const auto ix = static_cast<std::uint32_t>(static_cast<std::int32_t>(p.x));
    const auto iy = static_cast<std::uint32_t>(static_cast<std::int32_t>(p.y));
    const std::uint32_t h = hashUint(ix * 0x9E3779B1u ^ hashUint(iy + 0x85EBCA77u));
    return static_cast<float>(h & 0x00FFFFFFu) / 16777216.0f;
}

float valueNoise(Vec2 p) noexcept {
    const Vec2 i{std::floor(p.x), std::floor(p.y)};
    const Vec2 f{p.x - i.x, p.y - i.y};
    const Vec2 u{f.x * f.x * (3.0f - 2.0f * f.x), f.y * f.y * (3.0f - 2.0f * f.y)};
    const float a = hash12(i);
    const float b = hash12(Vec2{i.x + 1.0f, i.y});
    const float c = hash12(Vec2{i.x, i.y + 1.0f});
    const float d = hash12(Vec2{i.x + 1.0f, i.y + 1.0f});
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

sakura::Vec2 operator+(Vec2 a, Vec2 b) noexcept { return {a.x + b.x, a.y + b.y}; }

} // namespace

float cloudPhaseHG(float cosTheta, float g) noexcept {
    const float g2 = g * g;
    const float denominator = std::pow(std::max(1.0f + g2 - 2.0f * g * cosTheta, 1.0e-4f), 1.5f);
    // 1/(4*pi) normalisation so g = 0 comes out at 0.0796 rather than 1.
    return (1.0f - g2) / (4.0f * 3.14159265f * denominator);
}

float cloudDensityAt(Vec3 worldPosition, const CloudLayerSettings& settings, float timeSeconds) noexcept {
    const float height = worldPosition.y - settings.baseAltitudeMeters;
    if (height < 0.0f || height > settings.thicknessMeters) return 0.0f;

    // The cloud is a *height field*, not a uniform slab. Each column has its own top, so a ray crosses
    // real gaps between puffs instead of averaging a veil over 500 m of path -- a slab with 3D-ish noise
    // integrates to overcast, and overcast is what the first capture looked like. The column tops are
    // the cauliflower silhouette; the profile inside a column gives the flat base and the rounded top.
    const Vec2 drift{timeSeconds * settings.windX, timeSeconds * settings.windZ};
    // A domain offset matters: valueNoise is built on sin(), so the world origin sits on a zero of
    // the hash and a camera at x = z = 0 would look up at a cloudless hole. The shader uses the same
    // constant.
    const Vec2 domain{17.3f, 9.1f};
    const Vec2 base{(worldPosition.x + drift.x) * settings.noiseScale + domain.x,
                    (worldPosition.z + drift.y) * settings.noiseScale + domain.y};
    const Vec2 detail{(worldPosition.x + drift.x) * settings.detailScale + 4.1f + domain.x,
                      (worldPosition.z + drift.y) * settings.detailScale - 1.7f + domain.y};
    const float large = valueNoise(base);
    const float small = valueNoise(detail);
    float field = large * 0.68f + small * 0.32f;

    // Coverage moves the threshold, not the amplitude: raising it grows the same clouds instead of
    // multiplying the density of a fixed shape.
    // Coverage moves the threshold, not the amplitude: raising it grows the same clouds instead of
    // multiplying the density of a fixed shape. The 0.22 denominator is the contrast window -- narrower
    // than the full range so the cores actually reach high density instead of the whole deck staying
    // half-transparent.
    const float threshold = 0.62f - 0.42f * saturate(settings.coverage);
    field = saturate((field - threshold) / 0.22f);
    field = field * field * (0.35f + 0.65f * field);
    if (field <= 0.0f) return 0.0f;

    // A covered column is tall (up to the slab top), a gap is a stub just above the base plane.
    const float columnTop = settings.thicknessMeters * (0.05f + 0.95f * field);
    if (height > columnTop) return 0.0f;

    // Vertical profile inside the column: fat base, rounded top, and a soft shoulder so the column edge
    // does not read as a cut cylinder.
    const float heightFraction = height / std::max(columnTop, 1.0f);
    const float profile = std::pow(saturate(heightFraction * 3.4f), 0.55f) *
                          (1.0f - saturate((heightFraction - 0.58f) / 0.42f));
    const float shoulder = smoothstep(0.0f, 0.22f, columnTop - height);
    return saturate(profile * shoulder * field);
}

CloudMarchResult marchCloudLayer(Vec3 cameraPosition, Vec3 viewDirection, const CloudLayerSettings& settings,
                                 float timeSeconds) noexcept {
    CloudMarchResult result{};
    const Vec3 dir = normalize(viewDirection);
    const float layerTop = settings.baseAltitudeMeters + settings.thicknessMeters;

    // Slab intersection first: a ray that never enters the layer costs nothing.
    float tEnter = 0.0f;
    float tExit = 0.0f;
    if (std::abs(dir.y) < 1.0e-4f) {
        if (cameraPosition.y < settings.baseAltitudeMeters || cameraPosition.y > layerTop) return result;
        tEnter = 0.0f;
        tExit = settings.thicknessMeters * 2.0f;
    } else {
        const float t0 = (settings.baseAltitudeMeters - cameraPosition.y) / dir.y;
        const float t1 = (layerTop - cameraPosition.y) / dir.y;
        tEnter = std::max(std::min(t0, t1), 0.0f);
        tExit = std::max(t0, t1);
        if (tExit <= tEnter) return result;
        tExit = std::min(tExit, tEnter + std::max(settings.maxMarchMeters, settings.thicknessMeters));
    }
    result.hitLayer = true;

    const int steps = std::max(settings.steps, 2);
    const float stepLength = (tExit - tEnter) / static_cast<float>(steps);
    // Dithered start per ray so a low step count produces noise instead of banding.
    const float jitter = hash12(Vec2{std::floor(dir.x * 53.7f), std::floor(dir.z * 91.3f)});
    float transmittance = 1.0f;
    Vec3 inscatter{0.0f, 0.0f, 0.0f};
    const Vec3 sunDir = normalize(settings.sunDirection);

    for (int step = 0; step < steps; ++step) {
        const float t = tEnter + (static_cast<float>(step) + jitter) * stepLength;
        const Vec3 samplePoint = cameraPosition + dir * t;
        const float density = cloudDensityAt(samplePoint, settings, timeSeconds);
        if (density <= 1.0e-4f) continue;
        result.stepsTaken = step + 1;

        // Light march towards the sun: 3 taps through the same density field.
        float opticalDepth = 0.0f;
        const float sunStep = 60.0f;   // reach deep enough to find a shadow inside a 500 m slab
        for (int s = 1; s <= settings.sunSteps; ++s) {
            const Vec3 sunPoint = samplePoint + sunDir * (sunStep * static_cast<float>(s));
            opticalDepth += cloudDensityAt(sunPoint, settings, timeSeconds) * sunStep;
        }
        const float sunTransmittance = std::exp(-opticalDepth * settings.density * settings.sunAbsorption);
        result.sunTransmittance = std::min(result.sunTransmittance, sunTransmittance);

        // Beer-Lambert extinction along the view ray.
        const float extinction = std::exp(-density * settings.density * stepLength);
        const float phase = cloudPhaseHG(dot(dir, sunDir), settings.phaseG) * 5.0f;
        // Shape, not just density. A cloud is lit from above: its underside is a grey lid, its top is
        // sunlit, and a grazing ray that only ever sees the underside must not come out as bright as one
        // that crosses a sunlit summit. Without this the slab renders as a uniform milky wash -- which is
        // what the first capture of this round looked like.
        const float heightFraction = saturate((samplePoint.y - settings.baseAltitudeMeters) /
                                              std::max(settings.thicknessMeters, 1.0f));
        const float underside = 0.30f + 0.70f * saturate(heightFraction * 1.6f);
        const float topLift = 0.55f + 0.45f * saturate(heightFraction * 2.2f);
        const Vec3 lighting = settings.sunColour * (phase * sunTransmittance * topLift * 1.6f) +
                              settings.skyColour * (settings.ambient * underside);
        // Energy-conserving scatter: what this segment removes times what it scatters.
        const Vec3 scattered = lighting * (1.0f - extinction);
        inscatter = inscatter + scattered * transmittance;
        transmittance *= extinction;
        if (transmittance < 0.01f) break;
    }

    result.transmittance = saturate(transmittance);
    result.inscatter = inscatter;
    return result;
}

float causticAt(Vec2 worldXZ, float timeSeconds, float waterDepthMeters, const CausticsSettings& settings) noexcept {
    // Two warped ridge fields. The warp is what makes caustics look like refracted light rather than
    // marble: the pattern is displaced by a second, slower noise before the ridge is taken.
    const Vec2 p{worldXZ.x * settings.scale + timeSeconds * settings.speed,
                 worldXZ.y * settings.scale - timeSeconds * settings.speed * 0.6f};
    const float warpX = valueNoise(Vec2{p.x * 0.7f + 11.3f, p.y * 0.7f - 4.7f}) - 0.5f;
    const float warpY = valueNoise(Vec2{p.x * 0.7f - 7.1f, p.y * 0.7f + 3.3f}) - 0.5f;
    const Vec2 warped{p.x + warpX * 0.55f, p.y + warpY * 0.55f};

    const float ridgeA = 1.0f - std::abs(valueNoise(warped) * 2.0f - 1.0f);
    const float ridgeB = 1.0f - std::abs(valueNoise(Vec2{warped.x * 1.7f + 5.5f, warped.y * 1.7f - 2.5f}) * 2.0f - 1.0f);
    const float shaped = std::pow(saturate(ridgeA * 0.62f + ridgeB * 0.48f), settings.sharpness);

    // A powered ridge has a low mean, so it is centred on its own mean before it is applied:
    // caustics redistribute light, they do not add it. Without this the floor dims by 60% the moment
    // the effect is switched on, which is the bug the test caught the first time it ran.
    const float centre = 0.5f / (1.0f + 0.35f * settings.sharpness);
    // Dim with depth: a thick water column spreads the focus out.
    const float depthFade = std::exp(-std::max(waterDepthMeters, 0.0f) * settings.depthFalloff);
    const float value = 0.5f + (shaped - centre) * 2.0f * saturate(settings.contrast);
    return saturate(value * depthFade);
}

Mat4 planarReflectionMatrix(float planeHeight) noexcept {
    Mat4 m = Mat4::identity();
    // y' = 2h - y, and the normal's Y flips with it.
    m(1, 1) = -1.0f;
    m(1, 3) = 2.0f * planeHeight;
    return m;
}

Vec3 mirrorPointAboutPlane(Vec3 point, float planeHeight) noexcept {
    return {point.x, 2.0f * planeHeight - point.y, point.z};
}

void mirrorRayAboutPlane(Vec3 origin, Vec3 direction, float planeHeight, Vec3& mirroredOrigin,
                         Vec3& mirroredDirection) noexcept {
    mirroredOrigin = mirrorPointAboutPlane(origin, planeHeight);
    mirroredDirection = Vec3{direction.x, -direction.y, direction.z};
}

MirrorCamera mirrorCameraAboutPlane(Vec3 position, Vec3 forward, Vec3 up, float planeHeight) noexcept {
    MirrorCamera camera{};
    camera.position = mirrorPointAboutPlane(position, planeHeight);
    camera.forward = Vec3{forward.x, -forward.y, forward.z};
    // The up vector is mirrored twice, because rolling the camera over as well as flipping it would
    // produce an image that is the right way up but mirrored left to right.
    camera.up = Vec3{-up.x, up.y, -up.z};
    camera.right = cross(camera.forward, camera.up);
    return camera;
}

bool isReflectableFrom(Vec3 point, float planeHeight) noexcept {
    return point.y > planeHeight;
}

} // namespace sakura::renderer
