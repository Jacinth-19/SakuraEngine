// SakuraEngine -- v0.10.1 "parity" rendering core: the effects Wicked Engine ships that the
// Vulkan path still lacked (GTAO/SSAO, bokeh DOF, motion blur, TAA, volumetric height fog,
// interactive water, tiled decals, virtual-texture sampling, lightmap baking, soft particles).
//
// These are deterministic CPU reference implementations over linear-depth / normal / colour
// buffers. They are the contract the GPU passes must match: the same maths is unit-tested here,
// and `--capture-postfx` renders a frame through this exact code, so a shader that disagrees
// with the reference is a test failure rather than a matter of taste.
//
// Deliberately NOT here: hardware ray tracing (already exists), DX12/Metal backends (see
// docs/WICKED_PARITY.md -- they need a device this repo cannot build against).

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "sakura/core/Math.hpp"

namespace sakura::renderer {

// ---------------------------------------------------------------------------
// Frames
// ---------------------------------------------------------------------------
struct ColorFrame {
    std::uint32_t width = 0u;
    std::uint32_t height = 0u;
    std::vector<Vec3> pixels; // linear HDR RGB, row-major, top-to-bottom

    ColorFrame() = default;
    ColorFrame(std::uint32_t w, std::uint32_t h, Vec3 fill = {})
        : width(w), height(h), pixels(static_cast<std::size_t>(w) * h, fill) {}

    Vec3& at(std::uint32_t x, std::uint32_t y) { return pixels[static_cast<std::size_t>(y) * width + x]; }
    const Vec3& at(std::uint32_t x, std::uint32_t y) const {
        return pixels[static_cast<std::size_t>(y) * width + x];
    }
    bool valid() const noexcept { return width > 0u && height > 0u && pixels.size() == static_cast<std::size_t>(width) * height; }
};

struct DepthNormalFrame {
    std::uint32_t width = 0u;
    std::uint32_t height = 0u;
    std::vector<float> linearDepth; // view-space positive metres (0 = background)
    std::vector<Vec3> normal;       // view-space unit normal

    bool valid() const noexcept {
        return width > 0u && height > 0u &&
               linearDepth.size() == static_cast<std::size_t>(width) * height &&
               normal.size() == linearDepth.size();
    }
};

// Pinhole intrinsics shared by every screen-space pass here.
struct PostCamera {
    float tanHalfFovY = 0.4142f; // tan(22.5 deg)
    float aspect = 16.0f / 9.0f;
    Vec3 position{};
    Vec3 forward{0.0f, 0.0f, 1.0f};
    Vec3 right{1.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};
    float nearPlane = 0.1f;
    float farPlane = 200.0f;
};

// Reconstructs the view-space position of a pixel from its linear depth.
Vec3 viewPositionFromDepth(const PostCamera& camera, std::uint32_t width, std::uint32_t height,
                           std::uint32_t x, std::uint32_t y, float linearDepth);

// ---------------------------------------------------------------------------
// 1. TAA -- jitter + history resolve
// ---------------------------------------------------------------------------
Vec2 haltonJitter(std::uint32_t frameIndex, std::uint32_t sampleCount = 16u);

struct TaaSettings {
    float historyBlend = 0.10f;  // weight of the new frame (higher = less ghosting, more noise)
    float depthReject = 0.02f;   // relative depth delta that counts as a disocclusion
    float velocityRejectPixels = 24.0f;
    bool neighbourhoodClamp = true;
};

struct TaaHistory {
    ColorFrame color;
    std::vector<float> depth;
    std::uint32_t frameIndex = 0u;
    bool valid = false;
    void reset() { color = {}; depth.clear(); frameIndex = 0u; valid = false; }
};

// Resolves one jittered frame against the history. A disoccluded (depth-mismatched) or
// off-screen-reprojected pixel falls back to the current frame, which is what stops the
// "ghost arm" artefact when a character walks behind geometry.
ColorFrame taaResolve(const ColorFrame& current, const DepthNormalFrame& depth, const std::vector<Vec2>& velocityPixels,
                      TaaHistory& history, const TaaSettings& settings = {});

// ---------------------------------------------------------------------------
// 2. GTAO / SSAO
// ---------------------------------------------------------------------------
struct GtaoSettings {
    float radiusMeters = 1.2f;
    float bias = 0.02f;
    float intensity = 1.6f;
    float power = 1.8f;
    int slices = 6;   // horizon directions
    int steps = 4;    // samples along each horizon
    float depthCutoff = 0.25f; // relative depth discontinuity accepted inside the radius
};

// Returns per-pixel visibility in [0,1] (1 = fully open, 0 = fully occluded).
std::vector<float> gtaoOcclusion(const DepthNormalFrame& frame, const PostCamera& camera, const GtaoSettings& settings = {});

// Applies occlusion to a colour frame (multiply; background untouched).
void applyOcclusion(ColorFrame& color, const std::vector<float>& visibility);

// ---------------------------------------------------------------------------
// 3. Bokeh DOF + motion blur
// ---------------------------------------------------------------------------
struct DofSettings {
    float focusDistance = 4.0f;   // metres
    float focusRange = 2.0f;      // metres of acceptable sharpness
    float maxCocPixels = 12.0f;
    float focalLengthMm = 50.0f;
    float fStop = 2.0f;
    float imageHeightPixels = 1080.0f; // sensor 24 mm maps to this many rows
};

// Signed circle of confusion in pixels: >0 behind the focal plane, <0 in front.
float circleOfConfusion(float linearDepth, const DofSettings& settings);

ColorFrame bokehDof(const ColorFrame& color, const std::vector<float>& depth, const DofSettings& settings,
                    int tapCount = 16);

ColorFrame motionBlur(const ColorFrame& color, const std::vector<Vec2>& velocityPixels, int sampleCount = 8);

// ---------------------------------------------------------------------------
// 4. Volumetric height fog + light shafts
// ---------------------------------------------------------------------------
struct FogSettings {
    Vec3 inscatter{0.16f, 0.18f, 0.24f};
    float density = 0.020f;      // 1/m at groundY
    float heightFalloff = 0.16f; // 1/m
    float groundY = 0.0f;
    float anisotropy = 0.55f;    // Henyey-Greenstein g
    float sunScatterStrength = 1.0f;
};

// Optical depth of the segment camera->worldPos through exponential height fog.
float fogOpticalDepth(Vec3 cameraPosition, Vec3 worldPosition, const FogSettings& settings);

// Per-pixel fogged radiance including the directional sun in-scatter (light shafts).
Vec3 applyFog(Vec3 radiance, Vec3 worldPosition, const PostCamera& camera, Vec3 sunDirection,
              const FogSettings& settings);

// Henyey-Greenstein phase function, exposed for the light-shaft tests.
float henyeyGreenstein(float cosTheta, float g);

// ---------------------------------------------------------------------------
// 5. Interactive water (Gerstner sum, analytic normals, Jacobian foam)
// ---------------------------------------------------------------------------
struct GerstnerWave {
    Vec2 direction{1.0f, 0.0f}; // unit, points along wave travel
    float amplitude = 0.15f;    // m
    float wavelength = 6.0f;    // m
    float steepness = 0.4f;     // Q; keep sum(Q*A) <= 1 to avoid self-intersection
    float speed = 1.0f;
};

struct WaterSettings {
    Vec3 deepColor{0.02f, 0.09f, 0.12f};
    Vec3 shallowColor{0.10f, 0.42f, 0.44f};
    Vec3 foamColor{0.92f, 0.94f, 0.90f};
    float foamThreshold = 0.62f;
    float refractionMeters = 0.06f;
};

float waterHeight(const std::vector<GerstnerWave>& waves, Vec2 point, float time);
Vec3 waterNormal(const std::vector<GerstnerWave>& waves, Vec2 point, float time);
float waterFoam(const std::vector<GerstnerWave>& waves, Vec2 point, float time);
Vec3 shadeWater(Vec3 viewDirection, Vec3 normal, Vec3 skyColor, const WaterSettings& settings);

// ---------------------------------------------------------------------------
// 6. Tiled decals
// ---------------------------------------------------------------------------
struct DecalInstance {
    Vec3 center{};
    Vec3 halfExtent{1.0f, 1.0f, 1.0f};
    float yawRadians = 0.0f;
    Vec3 tint{1.0f, 1.0f, 1.0f};
    float opacity = 1.0f;
};

// World point -> decal-local UV in [0,1]^2. False when the point is outside the projector box.
bool projectIntoDecal(const DecalInstance& decal, Vec3 worldPosition, Vec2& outUv);

// Splits the screen into tiles and bins the decals that reach each tile (world-space bounds ->
// screen tiles, the same lists a tiled/clustered forward pass would upload).
struct DecalTileBin {
    int tilesX = 32;
    int tilesY = 18;
    std::vector<std::vector<std::uint32_t>> tiles; // decal indices per tile, insertion ordered
};

DecalTileBin binDecals(const std::vector<DecalInstance>& decals, const PostCamera& camera, std::uint32_t width,
                       std::uint32_t height, int tilesX = 32, int tilesY = 18);

// ---------------------------------------------------------------------------
// 7. Virtual texture sampling + feedback
// ---------------------------------------------------------------------------
struct VtPageKey {
    std::uint32_t texture = 0u;
    std::uint32_t mip = 0u;
    std::uint32_t x = 0u;
    std::uint32_t y = 0u;
    bool operator==(const VtPageKey& o) const noexcept {
        return texture == o.texture && mip == o.mip && x == o.x && y == o.y;
    }
};

struct VtSamplingResult {
    bool resident = false;
    std::uint32_t fallbackMip = 0u; // finest resident mip (sampled instead of `wanted`)
    std::uint32_t atlasSlot = 0u;   // physical page slot when resident
};

// Page table + residency + one-shot feedback queue. `mipBias` raises the requested mip when the
// atlas is full, which is exactly the "degrade instead of hitch" behaviour Wicked's virtual
// textures use.
class VirtualTextureTable {
public:
    VirtualTextureTable(std::uint32_t pageSize = 128u, std::uint32_t atlasPages = 64u);

    std::uint32_t makeResident(std::uint32_t texture, std::uint32_t mip, std::uint32_t x, std::uint32_t y);
    bool evict(std::uint32_t texture, std::uint32_t mip, std::uint32_t x, std::uint32_t y);
    VtSamplingResult sample(float u, float v, std::uint32_t texture, std::uint32_t wantedMip);
    // Queued requests, without duplicates, oldest first.
    std::vector<VtPageKey> drainFeedback();
    std::uint32_t residentCount() const noexcept { return static_cast<std::uint32_t>(pages_.size()); }
    std::uint32_t pageSize() const noexcept { return pageSize_; }
    float atlasOccupancy() const noexcept {
        return atlasPages_ == 0u ? 0.0f : static_cast<float>(pages_.size()) / static_cast<float>(atlasPages_);
    }
    // Automatic mip bias applied once occupancy passes `threshold`.
    void setBiasThreshold(float threshold, std::uint32_t extraMips) {
        biasThreshold_ = threshold;
        extraMips_ = extraMips;
    }

    // Flattens the residency map into the array a GPU shader can index directly: one block per mip,
    // `vtFlatPageAxis(mip)^2` entries of atlas slot (or `kVtMissingSlot`). The layout is shared with
    // shaders/vt_sample.comp, and `vtResolveSample` is the CPU resolver it mirrors.
    std::vector<std::uint32_t> buildFlatPageTable(std::uint32_t texture, std::uint32_t mipCount) const;

private:
    struct Hash {
        std::size_t operator()(const VtPageKey& k) const noexcept {
            std::size_t h = k.texture;
            h = h * 1315423911u ^ k.mip;
            h = h * 1315423911u ^ k.x;
            h = h * 1315423911u ^ k.y;
            return h;
        }
    };
    std::uint32_t pageSize_;
    std::uint32_t atlasPages_;
    std::uint32_t nextSlot_ = 0u;
    float biasThreshold_ = 0.85f;
    std::uint32_t extraMips_ = 2u;
    std::unordered_map<VtPageKey, std::uint32_t, Hash> pages_;
    std::vector<VtPageKey> feedback_;
};

// Sentinel written by buildFlatPageTable() for a page that is not resident.
constexpr std::uint32_t kVtMissingSlot = 0xFFFFFFFFu;

// Pages per axis at `mip`, clamped so the flat table cannot grow without bound.
std::uint32_t vtFlatPageAxis(std::uint32_t mip) noexcept;
// Index of `mip`'s first entry inside the flat table.
std::uint32_t vtFlatMipOffset(std::uint32_t mip) noexcept;
// Entries needed for `mipCount` mip levels.
std::uint32_t vtFlatTableSize(std::uint32_t mipCount) noexcept;

struct VtResolveResult {
    bool resident = false;
    std::uint32_t mip = 0;   // mip actually used (never coarser than the wanted one)
    std::uint32_t atlasSlot = 0;
    std::uint32_t tileX = 0;
    std::uint32_t tileY = 0;
    float localU = 0.0f;     // position inside the page, [0,1)
    float localV = 0.0f;
};

// GPU-side sampling without the residency bias and without queueing feedback: the shader resolves
// the same slot for the same uv/mip. A miss walks up to the finest resident ancestor.
VtResolveResult vtResolveSample(const std::vector<std::uint32_t>& table, std::uint32_t wantedMip, float u,
                                float v);

// Atlas address of a page origin in a `tilesPerRow` x `tilesPerRow` grid of `pageSize` pages.
void vtAtlasPageOrigin(std::uint32_t slot, std::uint32_t pageSize, std::uint32_t tilesPerRow,
                       std::uint32_t& x, std::uint32_t& y) noexcept;

// ---------------------------------------------------------------------------
// 8. Lightmap baking + soft particles
// ---------------------------------------------------------------------------
struct BakeLight {
    Vec3 position{};
    Vec3 color{1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float radius = 0.0f; // 0 = point falloff, >0 = sphere area light
    bool isDirectional = false;
    Vec3 direction{0.0f, -1.0f, 0.0f};
};

struct BakeOccluder {
    Vec3 min{};
    Vec3 max{};
};

struct BakeSettings {
    int hemisphereSamples = 32;
    int bounces = 0;          // 0 = direct only
    float ambient = 0.02f;
    float texelBias = 0.001f;
};

// Direct (+ optional one bounce of ambient) irradiance per texel. Deterministic hemisphere
// sampling, so the same input always produces the same atlas.
std::vector<Vec3> bakeLightmapIrradiance(const std::vector<Vec3>& positions, const std::vector<Vec3>& normals,
                                         const std::vector<BakeLight>& lights, const std::vector<BakeOccluder>& occluders,
                                         const BakeSettings& settings = {});

// The demo stage's bake rig: a cool key light, a warm practical near one corner and a box proxy for
// the figure standing on the stage. Shared by the Vulkan renderer and the capture tool so the two
// cannot drift apart; a game would feed its own lights and collider boxes here instead.
std::vector<BakeLight> stageBakeLights();
std::vector<BakeOccluder> stageBakeOccluders();

// Texel-centre bake grid on a plane: `width * height` positions spanning the plane, row-major, so
// texel (x, y) of the returned image is `y * width + x`. The renderer bakes a ground lightmap with
// this and the tests use it to keep the demo and the assertions on the same layout.
struct LightmapGrid {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    Vec3 origin{};
    Vec3 axisU{1.0f, 0.0f, 0.0f};
    Vec3 axisV{0.0f, 0.0f, 1.0f};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    float extentU = 1.0f;
    float extentV = 1.0f;
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    // uv of a world position inside the grid, for the shader-side projection.
    Vec2 uvOf(Vec3 worldPosition) const noexcept;
};
LightmapGrid makeLightmapGrid(Vec3 origin, Vec3 axisU, Vec3 axisV, float extentU, float extentV, Vec3 normal,
                              std::uint32_t width, std::uint32_t height);

// Linear irradiance -> the sRGB-encoded RGBA8 texels an `ImportedTexture` carries. Alpha is the
// coverage mask (1 where a surface was baked, 0 where the bake had nothing), so a shader can tell a
// deliberately-black texel from an unlit one.
float lightmapSrgbEncode(float linear) noexcept;
std::vector<std::uint8_t> encodeLightmapRgba8(const std::vector<Vec3>& irradiance,
                                              const std::vector<float>& coverage);

// Ray/AABB slab test used by the bake and the placement checks. `tMin` < 0 on a miss.
bool rayIntersectsAabb(Vec3 origin, Vec3 direction, const BakeOccluder& box, float& tMin);

// ---------------------------------------------------------------------------
// 9. Screen-space effects: FXAA, contact shadows and reflections
// ---------------------------------------------------------------------------
// Edge-direction FXAA operating on the linear-HDR colour buffer, which is what `post.frag` does before
// its tonemap. A flat region must come back unchanged; a hard step must be blended along its edge.
struct FxaaSettings {
    float edgeThreshold = 0.0312f;    // absolute luma contrast that counts as an edge
    float relativeThreshold = 0.125f; // contrast relative to the neighbourhood's luma range
    float blendStrength = 0.85f;
};

std::vector<Vec3> fxaaFilter(const std::vector<Vec3>& color, std::uint32_t width, std::uint32_t height,
                             const FxaaSettings& settings = {});

// Short ray toward the light in screen space: the shadow an occluder casts where the sun map is too
// coarse to resolve it. Returns visibility in [0, 1] (1 = lit).
struct ContactShadowSettings {
    int steps = 12;
    float rayLengthMeters = 1.25f;
    float thicknessMeters = 0.4f;
    float strength = 0.65f;
    float normalBias = 0.015f;
};

float screenSpaceContactShadows(const DepthNormalFrame& frame, const PostCamera& camera, std::uint32_t pixelX,
                                std::uint32_t pixelY, Vec3 worldPosition, Vec3 worldNormal, Vec3 lightDirection,
                                const ContactShadowSettings& settings = {});

// Ray-marched reflection against `frame`'s linear depth. The caller samples its colour buffer at the
// returned uv and falls back to the environment map when `hit` is false.
struct ScreenSpaceReflectionSettings {
    int steps = 28;
    float stepMeters = 0.22f;
    float thicknessMeters = 0.6f;
    float edgeFade = 0.12f;
    float roughness = 0.25f; // widens the search start; 0 is a mirror
};

struct ScreenSpaceReflectionHit {
    bool hit = false;
    float u = 0.0f;
    float v = 0.0f;
    float distanceMeters = 0.0f;
    float confidence = 0.0f; // 1 in the middle of the screen, falling to 0 at the border
};

ScreenSpaceReflectionHit screenSpaceReflection(const DepthNormalFrame& frame, const PostCamera& camera,
                                               Vec3 worldPosition, Vec3 worldNormal,
                                               const ScreenSpaceReflectionSettings& settings = {});

// World -> screen for the same projection the shaders use. Returns false when behind the camera.
bool projectToScreen(const PostCamera& camera, Vec3 worldPosition, float& u, float& v, float& viewDepth) noexcept;

// Soft-particle depth fade: 0 at/behind geometry, 1 once `softRange` in front of it.
float softParticleFade(float sceneDepth, float particleDepth, float softRange);
// Push a particle out of geometry it has already entered (depth-buffer collision response).
Vec3 collideParticleWithDepth(Vec3 position, Vec3 velocity, float sceneDepth, float pixelWorldSize,
                              float restitution = 0.25f);

} // namespace sakura::renderer
