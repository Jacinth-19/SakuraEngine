// SakuraEngine -- v0.10.7: the atmosphere, the light under the water, and the floor that is a mirror.
//
// Three effects that the frame has been missing, each with one CPU reference that the shaders mirror:
//
//   * `marchCloudLayer()`  -- volumetric cumulus: a slab between two altitudes, marched with a sun
//     march and a Henyey-Greenstein phase so the clouds have silver linings and a bright rim when the
//     sun is behind them. This is what `shaders/clouds.comp` runs at half resolution.
//   * `causticAt()`        -- the ridged, warped pattern the water focuses onto the floor. Driven by
//     world position and time, so it slides with the waves instead of scrolling as a texture.
//   * `planarReflection*()`-- the mirror camera and the mirrored ray for a horizontal reflector. A
//     planar reflection is not SSR: the reflection of a point is exact, so the ray is too.
//
// Everything here is deterministic, allocation-free, and unit-tested in `testV0107Volumetrics`.

#pragma once

#include <cstdint>

#include "sakura/core/Math.hpp"

namespace sakura::renderer {

// ---------------------------------------------------------------------------
// Volumetric clouds
// ---------------------------------------------------------------------------
struct CloudLayerSettings {
    float baseAltitudeMeters = 220.0f;   // where the slab starts, above the camera's ground plane
    float thicknessMeters = 300.0f;
    float coverage = 0.55f;              // 0 = clear sky, 1 = overcast
    float density = 0.020f;              // extinction per metre at full density
    float noiseScale = 0.0022f;          // 1/metres
    float detailScale = 0.011f;
    float windX = 0.010f;                // metres per second, scaled by the noise scale
    float windZ = 0.004f;
    int steps = 32;
    // The sun march is 3 taps: enough to darken the underside of a cloud without a second volume.
    int sunSteps = 3;
    // The far clip of the march. A grazing ray would otherwise integrate tens of kilometres of cloud
    // field through 32 samples, which aliases into static rather than haze.
    float maxMarchMeters = 12000.0f;
    float sunAbsorption = 0.9f;
    float phaseG = 0.42f;                // HG anisotropy; high forward scattering = silver lining
    // The direction the slab is lit from. It belongs to the caller, not to the module: a cloud deck lit
    // from a sun that disagrees with the sky's sun is the one thing that always reads as fake, and the
    // sky palette already knows where the sun is.
    Vec3 sunDirection{0.62f, 0.56f, 0.55f};
    float ambient = 0.35f;
    Vec3 sunColour{1.0f, 0.90f, 0.78f};
    Vec3 skyColour{0.42f, 0.52f, 0.78f};
};

struct CloudMarchResult {
    float transmittance = 1.0f;          // 1 = the ray missed every cloud
    Vec3 inscatter{};                    // premultiplied by (1 - transmittance)
    float sunTransmittance = 1.0f;       // what the sun gets through at the sample point
    int stepsTaken = 0;
    bool hitLayer = false;
};

// Density in [0,1] at a world point. Two octaves of value noise on the horizontal plane plus a
// vertical profile, so the slab has a flat base and a cauliflower top rather than being a box.
float cloudDensityAt(Vec3 worldPosition, const CloudLayerSettings& settings, float timeSeconds) noexcept;

CloudMarchResult marchCloudLayer(Vec3 cameraPosition, Vec3 viewDirection, const CloudLayerSettings& settings,
                                 float timeSeconds) noexcept;

// Henyey-Greenstein phase function, normalised so an isotropic cloud is 0.25.
float cloudPhaseHG(float cosTheta, float g) noexcept;

// ---------------------------------------------------------------------------
// Caustics
// ---------------------------------------------------------------------------
struct CausticsSettings {
    float scale = 2.4f;        // pattern cells per metre
    float speed = 0.35f;       // how fast the pattern slides, in cells/second
    float contrast = 0.85f;    // 0 = flat, 1 = full black-to-white
    float depthFalloff = 0.25f; // how quickly the caustic dims with water depth
    float sharpness = 6.0f;    // ridge exponent: higher = thinner bright filaments
};

// Caustic intensity in [0,1]: 0 away from the focus, 1 on a bright filament. The mean of the pattern
// over a cell is ~0.5 by construction, which is what the test pins so the floor does not get brighter
// just because caustics were switched on.
float causticAt(Vec2 worldXZ, float timeSeconds, float waterDepthMeters, const CausticsSettings& settings) noexcept;

// ---------------------------------------------------------------------------
// Planar reflections
// ---------------------------------------------------------------------------
// A reflectance matrix about the horizontal plane y = planeHeight: it mirrors positions and flips the
// normal's Y, which is exactly what a planar reflection camera needs.
Mat4 planarReflectionMatrix(float planeHeight) noexcept;
Vec3 mirrorPointAboutPlane(Vec3 point, float planeHeight) noexcept;
// Mirrors a ray: origins reflect like positions, directions get their Y negated.
void mirrorRayAboutPlane(Vec3 origin, Vec3 direction, float planeHeight, Vec3& mirroredOrigin,
                         Vec3& mirroredDirection) noexcept;

struct MirrorCamera {
    Vec3 position{};
    Vec3 forward{};
    Vec3 up{};
    Vec3 right{};
};

// The camera under the floor. Rendering the scene with it produces the reflection; the image needs a
// horizontal flip afterwards because the mirror inverts handedness.
MirrorCamera mirrorCameraAboutPlane(Vec3 position, Vec3 forward, Vec3 up, float planeHeight) noexcept;

// True when a world point is above the reflector: only those points can appear in it.
bool isReflectableFrom(Vec3 point, float planeHeight) noexcept;

} // namespace sakura::renderer
