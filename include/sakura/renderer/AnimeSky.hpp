// SakuraEngine -- v0.10.6: the anime sky as a model, not a colour.
//
// Before this header the sky existed twice: once as three hard-coded colours in
// `VulkanRenderer::makeSceneUniform` plus a cloud band in `sky.frag`, and once as `MoodPalette` +
// `evaluateAnimeSky` inside the software renderer. Neither could say what time it was, so "sunset"
// was a preset someone tuned rather than a consequence of the sun's altitude.
//
// This is the single source of truth for both paths:
//
//   time of day (hours) -> sun / moon direction -> palette -> radiance + lighting
//
// The Vulkan UBO is filled from `animeSkyPalette()` / `animeSkyLighting()`, `sky.frag` mirrors
// `animeSkyRadiance()` in GLSL, and `SoftwareRenderer` calls `animeSkyRadiance()` directly, so a
// capture and the game cannot disagree about where the sun is.

#pragma once

#include <cstdint>

#include "sakura/core/Math.hpp"

namespace sakura::renderer {

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------
struct AnimeSkySettings {
    // Local solar time, hours. 6 = sunrise, 12 = noon, 18 = sunset, 0/24 = midnight.
    float timeOfDayHours = 17.4f;
    float cloudCover = 0.54f;    // 0 = clear, 1 = overcast
    float cloudSpeed = 0.02f;    // cloud-plane drift, uv units per second
    float turbidity = 0.35f;     // 0 = crisp anime blue, 1 = dusty amber haze
    float starIntensity = 0.85f; // scaled by the night factor, so it is invisible at noon
    float moonPhase = 0.62f;     // 0 = new, 0.5 = full, 1 = new again
    float sunDiscScale = 1.0f;   // the anime sun is drawn larger than the real 0.27 degrees
    float exposure = 1.0f;
};

// What the renderer uploads: three gradient colours plus the key/fill/ambient three-vectors.
struct AnimeSkyPalette {
    Vec3 zenith{0.075f, 0.11f, 0.28f};
    Vec3 horizon{0.82f, 0.46f, 0.57f};
    Vec3 ground{0.085f, 0.11f, 0.19f};
    Vec3 keyColour{1.0f, 0.82f, 0.68f};
    Vec3 fillColour{0.35f, 0.48f, 0.86f};
    Vec3 ambientColour{0.28f, 0.32f, 0.50f};
    // sin(sun altitude): +1 at the zenith, 0 at the horizon, -1 at midnight.
    float sunElevation = 0.2f;
    // 0 in daylight, 1 once the sun is 12 degrees below the horizon; the shader uses it to fade
    // stars and the moon in instead of testing the clock itself.
    float nightFactor = 0.0f;
};

struct AnimeSkyLighting {
    Vec3 keyDirection{0.0f, 1.0f, 0.0f};  // towards the key light (sun, or moon at night)
    Vec3 keyColour{1.0f, 0.82f, 0.68f};
    Vec3 fillColour{0.35f, 0.48f, 0.86f};
    Vec3 ambientColour{0.28f, 0.32f, 0.50f};
    float keyIntensity = 1.22f;
    float nightFactor = 0.0f;
    bool sunUp = true;
};

// ---------------------------------------------------------------------------
// Sun and moon
// ---------------------------------------------------------------------------
// Altitude peaks at 62 degrees at solar noon and is exactly 0 at 06:00 and 18:00, so sunrise and
// sunset are properties of the clock rather than of a tuned constant.
float animeSkySunElevation(float hours) noexcept;
Vec3 animeSkySunDirection(const AnimeSkySettings& settings) noexcept;
// The moon sits opposite the sun with a 14 degree tilt, which is where a full moon actually is.
Vec3 animeSkyMoonDirection(const AnimeSkySettings& settings) noexcept;
// Illuminated fraction of the disc for a phase in [0,1): 0 new, 0.5 full, 1 new.
float animeMoonIlluminatedFraction(float phase) noexcept;

// ---------------------------------------------------------------------------
// Palette + lighting
// ---------------------------------------------------------------------------
AnimeSkyPalette animeSkyPalette(const AnimeSkySettings& settings) noexcept;
AnimeSkyLighting animeSkyLighting(const AnimeSkySettings& settings) noexcept;

// ---------------------------------------------------------------------------
// Radiance
// ---------------------------------------------------------------------------
// The whole sky for one view ray: gradient, horizon glow, two-layer cumulus with a sun-side silver
// lining, stars and a Milky Way band that fade in with the night factor, the sun disc and its
// corona, and a phased moon. `timeSeconds` only drifts the clouds.
Vec3 animeSkyRadiance(Vec3 direction, const AnimeSkySettings& settings, float timeSeconds = 0.0f) noexcept;

// Value noise + fbm shared with the shaders (the GLSL is a line-for-line port of these).
float animeSkyHash21(Vec2 p) noexcept;
float animeSkyValueNoise(Vec2 p) noexcept;
float animeSkyFbm(Vec2 p) noexcept;

// Cloud coverage at a sky direction, in [0,1]. Exposed because it is the cheapest thing to test and
// the thing that used to be a magic number in two different shaders.
float animeSkyCloudCoverAt(Vec3 direction, const AnimeSkySettings& settings, float timeSeconds = 0.0f) noexcept;

} // namespace sakura::renderer
