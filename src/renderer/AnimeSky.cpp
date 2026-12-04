#include "sakura/renderer/AnimeSky.hpp"

#include <algorithm>
#include <cmath>

namespace sakura::renderer {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

float saturate(float v) noexcept { return std::clamp(v, 0.0f, 1.0f); }
float smoothstep01(float edge0, float edge1, float x) noexcept {
    if (edge0 == edge1) return x < edge0 ? 0.0f : 1.0f;
    const float t = saturate((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}
Vec3 scaleColour(Vec3 c, float s) noexcept { return {c.x * s, c.y * s, c.z * s}; }
Vec3 addColour(Vec3 a, Vec3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 lerpColour(Vec3 a, Vec3 b, float t) noexcept { return mix(a, b, saturate(t)); }

// One keyframe of the time-of-day palette, keyed on the sun's elevation rather than on the clock,
// so a palette is continuous through sunrise and sunset.
struct Keyframe {
    float elevation;
    Vec3 zenith;
    Vec3 horizon;
    Vec3 ground;
    Vec3 key;
    Vec3 fill;
    Vec3 ambient;
};

constexpr Keyframe kKeyframes[] = {
    // deep night: the moon is the only key light
    {-0.85f, {0.020f, 0.030f, 0.090f}, {0.055f, 0.080f, 0.190f}, {0.020f, 0.026f, 0.060f},
     {0.72f, 0.82f, 1.00f}, {0.30f, 0.36f, 0.70f}, {0.115f, 0.140f, 0.285f}},
    // civil twilight
    {-0.12f, {0.055f, 0.060f, 0.185f}, {0.360f, 0.220f, 0.360f}, {0.045f, 0.048f, 0.110f},
     {0.86f, 0.72f, 0.92f}, {0.34f, 0.34f, 0.62f}, {0.180f, 0.185f, 0.330f}},
    // the horizon is still burning
    {0.02f, {0.105f, 0.105f, 0.300f}, {0.960f, 0.470f, 0.380f}, {0.080f, 0.070f, 0.150f},
     {1.00f, 0.70f, 0.52f}, {0.40f, 0.44f, 0.80f}, {0.250f, 0.240f, 0.380f}},
    // golden hour
    {0.30f, {0.120f, 0.130f, 0.330f}, {0.980f, 0.610f, 0.360f}, {0.095f, 0.090f, 0.165f},
     {1.00f, 0.80f, 0.58f}, {0.42f, 0.48f, 0.86f}, {0.310f, 0.300f, 0.430f}},
    // late morning
    {0.62f, {0.190f, 0.360f, 0.760f}, {0.720f, 0.820f, 0.960f}, {0.130f, 0.140f, 0.200f},
     {1.00f, 0.95f, 0.88f}, {0.46f, 0.56f, 0.94f}, {0.360f, 0.400f, 0.560f}},
    // noon
    {0.98f, {0.150f, 0.360f, 0.820f}, {0.760f, 0.860f, 0.980f}, {0.150f, 0.160f, 0.210f},
     {1.00f, 0.98f, 0.94f}, {0.48f, 0.58f, 0.96f}, {0.380f, 0.430f, 0.580f}},
};
constexpr int kKeyframeCount = static_cast<int>(sizeof(kKeyframes) / sizeof(kKeyframes[0]));

} // namespace

float animeSkyHash21(Vec2 p) noexcept {
    const float h = std::sin(p.x * 127.1f + p.y * 311.7f) * 43758.5453123f;
    return h - std::floor(h);
}

float animeSkyValueNoise(Vec2 p) noexcept {
    const Vec2 i{std::floor(p.x), std::floor(p.y)};
    const Vec2 f{p.x - i.x, p.y - i.y};
    const Vec2 u{f.x * f.x * (3.0f - 2.0f * f.x), f.y * f.y * (3.0f - 2.0f * f.y)};
    const float a = animeSkyHash21(i);
    const float b = animeSkyHash21(Vec2{i.x + 1.0f, i.y});
    const float c = animeSkyHash21(Vec2{i.x, i.y + 1.0f});
    const float d = animeSkyHash21(Vec2{i.x + 1.0f, i.y + 1.0f});
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float animeSkyFbm(Vec2 p) noexcept {
    float sum = 0.0f;
    float amplitude = 0.5f;
    for (int octave = 0; octave < 4; ++octave) {
        sum += amplitude * animeSkyValueNoise(p);
        p = Vec2{p.x * 2.03f + 13.7f, p.y * 2.01f + 7.3f};
        amplitude *= 0.5f;
    }
    return sum;
}

float animeSkySunElevation(float hours) noexcept {
    float h = std::fmod(hours, 24.0f);
    if (h < 0.0f) h += 24.0f;
    // 06:00 -> 0, 12:00 -> 1, 18:00 -> 0, 00:00 -> -1.
    return std::sin(kPi * (h - 6.0f) / 12.0f);
}

Vec3 animeSkySunDirection(const AnimeSkySettings& settings) noexcept {
    float h = std::fmod(settings.timeOfDayHours, 24.0f);
    if (h < 0.0f) h += 24.0f;
    const float riseFactor = std::sin(kPi * (h - 6.0f) / 12.0f);
    const float altitude = 62.0f * kDegToRad * riseFactor;
    // 15 degrees of azimuth per hour: east at sunrise, south-west at sunset.
    const float azimuth = (-90.0f + 15.0f * (h - 6.0f)) * kDegToRad;
    const float cosAltitude = std::cos(altitude);
    return normalize(Vec3{std::sin(azimuth) * cosAltitude, std::sin(altitude), std::cos(azimuth) * cosAltitude});
}

Vec3 animeSkyMoonDirection(const AnimeSkySettings& settings) noexcept {
    // Opposite the sun, tilted 14 degrees so a full moon is not exactly the anti-sun point.
    const Vec3 sun = animeSkySunDirection(settings);
    const Vec3 tilted = Vec3{-sun.x, -sun.y * 0.96f, -sun.z} + Vec3{0.0f, -0.12f, 0.0f};
    const float lengthSq = dot(tilted, tilted);
    if (lengthSq < 1.0e-6f) return Vec3{0.0f, 1.0f, 0.0f};
    return tilted * (1.0f / std::sqrt(lengthSq));
}

float animeMoonIlluminatedFraction(float phase) noexcept {
    float q = std::fmod(phase, 1.0f);
    if (q < 0.0f) q += 1.0f;
    return 0.5f * (1.0f - std::cos(2.0f * kPi * q));
}

AnimeSkyPalette animeSkyPalette(const AnimeSkySettings& settings) noexcept {
    AnimeSkyPalette palette{};
    palette.sunElevation = animeSkySunElevation(settings.timeOfDayHours);
    palette.nightFactor = smoothstep01(0.02f, -0.16f, palette.sunElevation);

    // Find the bracketing keyframes and interpolate by elevation: continuous through sunset.
    int upper = 0;
    while (upper < kKeyframeCount - 1 && kKeyframes[upper].elevation < palette.sunElevation) ++upper;
    if (upper == 0) upper = 1;
    const Keyframe& a = kKeyframes[upper - 1];
    const Keyframe& b = kKeyframes[upper];
    const float span = b.elevation - a.elevation;
    const float t = span > 1.0e-5f ? saturate((palette.sunElevation - a.elevation) / span) : 0.0f;
    // Smoother than a linear ramp, so the golden hour has a shoulder instead of a step.
    const float blend = t * t * (3.0f - 2.0f * t);

    palette.zenith = lerpColour(a.zenith, b.zenith, blend);
    palette.horizon = lerpColour(a.horizon, b.horizon, blend);
    palette.ground = lerpColour(a.ground, b.ground, blend);
    palette.keyColour = lerpColour(a.key, b.key, blend);
    palette.fillColour = lerpColour(a.fill, b.fill, blend);
    palette.ambientColour = lerpColour(a.ambient, b.ambient, blend);

    // Turbidity pushes the horizon towards dust and lifts the ambient: the anime haze pass.
    const float haze = saturate(settings.turbidity);
    palette.horizon = lerpColour(palette.horizon, Vec3{0.98f, 0.72f, 0.48f}, haze * 0.35f * (1.0f - palette.nightFactor));
    palette.ambientColour = addColour(palette.ambientColour, scaleColour(palette.horizon, haze * 0.05f));
    return palette;
}

AnimeSkyLighting animeSkyLighting(const AnimeSkySettings& settings) noexcept {
    const AnimeSkyPalette palette = animeSkyPalette(settings);
    AnimeSkyLighting lighting{};
    lighting.nightFactor = palette.nightFactor;
    // Below the horizon the moon takes over as the key light, which is why a night scene still has
    // a directional shadow.
    lighting.sunUp = palette.sunElevation > 0.0f;
    lighting.keyDirection = lighting.sunUp ? animeSkySunDirection(settings) : animeSkyMoonDirection(settings);
    lighting.keyColour = palette.keyColour;
    lighting.fillColour = palette.fillColour;
    lighting.ambientColour = palette.ambientColour;
    const float daylight = saturate(palette.sunElevation * 3.2f + 0.30f);
    lighting.keyIntensity = (0.24f + 1.06f * daylight) * (1.0f - 0.45f * palette.nightFactor);
    return lighting;
}

float animeSkyCloudCoverAt(Vec3 direction, const AnimeSkySettings& settings, float timeSeconds) noexcept {
    const float y = saturate(direction.y);
    if (y <= 0.02f) return 0.0f;
    const Vec2 cloudUV{
        direction.x / (y + 0.28f) * 1.15f + timeSeconds * settings.cloudSpeed * 8.0f,
        direction.z / (y + 0.28f) * 1.15f + 2.4f};
    const float n1 = animeSkyFbm(Vec2{cloudUV.x * 1.4f, cloudUV.y * 1.4f});
    const float n2 = animeSkyFbm(Vec2{cloudUV.x * 2.9f + 4.1f, cloudUV.y * 2.9f - 1.7f});
    const float field = n1 * 0.72f + n2 * 0.34f;
    // Cover moves the threshold, not the amplitude: an overcast sky is the same cloud with a lower
    // cut-off, which is what keeps the cloud edges coherent as the slider moves.
    const float threshold = 0.78f - 0.34f * saturate(settings.cloudCover);
    const float puff = smoothstep01(threshold, threshold + 0.20f, field);
    const float band = smoothstep01(0.02f, 0.22f, y) * (1.0f - smoothstep01(0.72f, 0.98f, y));
    return saturate(puff * band * saturate(settings.cloudCover * 1.6f));
}

Vec3 animeSkyRadiance(Vec3 direction, const AnimeSkySettings& settings, float timeSeconds) noexcept {
    const AnimeSkyPalette palette = animeSkyPalette(settings);
    const Vec3 dir = normalize(direction);
    const float y = std::clamp(dir.y, -1.0f, 1.0f);
    const float upT = std::pow(saturate(y), 0.58f);

    // Continuous at y = 0 by construction: the glow term below is what makes the band bright, so the
    // gradient itself does not need a step there.
    Vec3 sky = y >= 0.0f ? lerpColour(palette.horizon, palette.zenith, upT)
                         : lerpColour(palette.horizon, palette.ground, saturate(-y * 2.5f));

    // Horizon glow: thicker with turbidity, and it never quite reaches black.
    const float horizonGlow = std::exp(-std::abs(y) * 5.8f);
    sky = addColour(sky, scaleColour(palette.horizon, horizonGlow * (0.26f + 0.22f * saturate(settings.turbidity))));

    // Milky Way: a broad band across the sky, only where it is dark.
    if (palette.nightFactor > 0.01f) {
        const Vec3 bandAxis = normalize(Vec3{0.36f, 0.42f, -0.83f});
        const float bandDistance = std::abs(dot(dir, bandAxis));
        const float band = std::exp(-bandDistance * bandDistance * 26.0f);
        const float grain = animeSkyFbm(Vec2{dir.x * 9.0f + dir.y * 5.0f, dir.z * 9.0f - 3.0f});
        const float milky = band * smoothstep01(0.35f, 0.75f, grain) * 0.16f;
        sky = addColour(sky, scaleColour(Vec3{0.62f, 0.70f, 0.96f}, milky * palette.nightFactor));
    }

    // Clouds: lit on the sun side, shadowed on the far side, with a silver lining near the sun.
    const float cover = animeSkyCloudCoverAt(dir, settings, timeSeconds);
    if (cover > 0.004f) {
        const Vec2 cloudUV{
            dir.x / (saturate(y) + 0.28f) * 1.15f + timeSeconds * settings.cloudSpeed * 8.0f,
            dir.z / (saturate(y) + 0.28f) * 1.15f + 2.4f};
        const float litTop = smoothstep01(0.42f, 0.78f,
                                          animeSkyFbm(Vec2{cloudUV.x * 1.4f, cloudUV.y * 1.4f + 0.14f}));
        Vec3 cloudShadow = lerpColour(scaleColour(palette.zenith, 1.35f), scaleColour(palette.horizon, 0.85f), 0.5f);
        Vec3 cloudLit = scaleColour(lerpColour(Vec3{1.0f, 0.95f, 0.92f}, palette.keyColour, 0.35f), 1.25f);
        // Night clouds are moonlight-tinted rather than white.
        cloudLit = lerpColour(cloudLit, scaleColour(palette.keyColour, 0.55f), palette.nightFactor * 0.75f);
        Vec3 cloudColour = lerpColour(cloudShadow, cloudLit, litTop);

        const Vec3 sunDir = animeSkySunDirection(settings);
        const float towardSun = saturate(dot(dir, sunDir));
        cloudColour = addColour(cloudColour, scaleColour(palette.keyColour,
                                                         std::pow(towardSun, 8.0f) * 0.35f * (1.0f - palette.nightFactor)));
        sky = lerpColour(sky, cloudColour, cover * 0.78f);
    }

    // Stars: a jittered cell grid, only on the dark side, twinkling with time.
    if (palette.nightFactor > 0.02f && y > 0.06f) {
        const Vec2 cell{std::floor(dir.x * 95.0f), std::floor(dir.y * 95.0f + dir.z * 73.0f)};
        const float starRand = animeSkyHash21(cell);
        if (starRand > 0.994f) {
            const float twinkle = 0.6f + 0.4f * std::sin(timeSeconds * 3.0f + starRand * 50.0f);
            const float star = twinkle * smoothstep01(0.06f, 0.42f, y) * (1.0f - cover * 0.9f);
            sky = addColour(sky, scaleColour(Vec3{0.95f, 0.96f, 1.0f}, star * settings.starIntensity *
                                                                          palette.nightFactor * 0.85f));
        }
    }

    // Sun disc + corona. The radius scales with sunDiscScale so the anime sun can be big at dusk.
    const Vec3 sunDir = animeSkySunDirection(settings);
    const float sunCos = dot(dir, sunDir);
    if (sunCos > 0.60f && palette.sunElevation > -0.10f) {
        const float sunAngle = std::acos(std::clamp(sunCos, -1.0f, 1.0f));
        const float discRadius = 0.032f * std::max(settings.sunDiscScale, 0.2f);
        const float disc = 1.0f - smoothstep01(discRadius, discRadius * 1.4f, sunAngle);
        const float corona = std::exp(-sunAngle * 11.0f) * 0.65f + std::exp(-sunAngle * 3.5f) * 0.22f;
        // The disc dims and reddens as it approaches the horizon: the horizon is a longer air path.
        const float reddening = 1.0f - saturate(palette.sunElevation * 2.5f);
        const Vec3 discColour = lerpColour(palette.keyColour, Vec3{1.0f, 0.42f, 0.22f}, reddening * 0.55f);
        sky = addColour(sky, scaleColour(discColour, disc * 3.4f + corona * 0.95f));
    }

    // Moon: a disc with a phase terminator, only at night, scaled by the night factor.
    if (palette.nightFactor > 0.02f) {
        const Vec3 moonDir = animeSkyMoonDirection(settings);
        const float moonCos = dot(dir, moonDir);
        if (moonCos > 0.97f) {
            const Vec3 right = normalize(cross(moonDir, Vec3{0.0f, 1.0f, 0.0f}));
            const Vec3 up = cross(right, moonDir);
            const float angle = std::acos(std::clamp(moonCos, -1.0f, 1.0f));
            const float radius = 0.028f;
            const float disc = 1.0f - smoothstep01(radius, radius * 1.25f, angle);
            if (disc > 0.001f) {
                const float localX = dot(dir, right) / radius;
                // Cosine terminator: the lit side is the side facing the sun.
                float q = std::fmod(settings.moonPhase, 1.0f);
                if (q < 0.0f) q += 1.0f;
                const float terminator = std::cos(2.0f * kPi * q) * 0.9f;
                const float lit = saturate((localX * (q < 0.5f ? 1.0f : -1.0f) + terminator) * 2.4f + 0.5f);
                // Kept under 1.0 on purpose: a moon brighter than the bloom threshold turns into a
                // plus-shaped lens flare, which is the one thing that breaks the anime sky's calm.
                const Vec3 moonColour = scaleColour(Vec3{0.86f, 0.90f, 1.0f}, 0.72f * lit + 0.05f);
                sky = addColour(sky, scaleColour(moonColour, disc * palette.nightFactor * 1.15f));
            }
        }
    }

    return scaleColour(sky, std::max(settings.exposure, 0.0f));
}

} // namespace sakura::renderer
