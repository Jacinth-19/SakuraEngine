#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sakura/core/Math.hpp"
#include "sakura/engine/VFXSystem.hpp" // MeshData

namespace sakura::renderer {
struct ImageRGBA8;
struct RenderFrameSettings;
}

namespace sakura::anime {

// ============================================================================
// Hair: cards + jiggle bones
//   The shipping recipe for mobile-class titles (and the approach CoD Mobile's
//   bespoke hair path implements): alpha-clipped hair *cards* with a dual-lobe
//   anisotropic highlight, driven by a 2-4 bone spring chain per hair mass.
//   No strand simulation, no blended transparency, no per-strand draw calls.
// ============================================================================
enum class HairMassKind : std::uint8_t {
    Bangs = 0,      // short, stiff, barely moves
    SideLock = 1,
    Ponytail = 2,   // long, soft, the money shot
    TwinTail = 3,
    LongBackHair = 4,
    Count = 5
};

const char* hairMassKindName(HairMassKind kind) noexcept;

struct JiggleTuning {
    float stiffness = 60.0f;         // spring pull toward the rest pose
    float damping = 5.5f;            // velocity damping
    float gravity = 1.1f;            // world-space pull on the tip
    float maxSwingDegrees = 35.0f;   // hard clamp vs the animated rest direction
    float maxStretchMeters = 0.02f;  // inextensible strand
    float inheritHeadMotion = 1.0f;  // 0..1 how much head translation drags hair
    float restLengthMeters = 0.42f;
    float idleSpeedEpsilon = 0.015f; // below this the chain sleeps (zero cost)
};

// Short bob -> stiff (120/8), long ponytail -> soft (40-60/5).
JiggleTuning jiggleTuningFor(HairMassKind kind) noexcept;

// A 2-4 joint spring-damper chain. Purely cosmetic: never networked, never
// gameplay-authoritative, exactly like shipped mobile FPS hair.
class JiggleBoneChain {
public:
    HairMassKind kind = HairMassKind::Ponytail;
    JiggleTuning tuning{};
    int jointCount = 3;              // 2-4 is the documented sweet spot

    void initialize(const Vec3& rootWorld, const Vec3& restDirection);
    void simulate(float dt,
                  const Vec3& rootWorld,
                  const Vec3& restDirection,
                  const Vec3& headWorldVelocity,
                  bool springsEnabled = true);

    bool isSleeping() const noexcept { return sleeping_; }
    int activeJointCount() const noexcept { return jointCount; }
    const std::vector<Vec3>& joints() const noexcept { return joints_; }
    Vec3 tip() const noexcept { return joints_.empty() ? Vec3{} : joints_.back(); }
    float swingDegrees() const noexcept { return lastSwingDegrees_; }

    // Interpolated joint position at t in [0..1] along the chain.
    Vec3 sampleAt(float t) const;

private:
    void solveConstraints(const Vec3& rootWorld, const Vec3& restDirection, bool springsEnabled);

    std::vector<Vec3> joints_{};
    std::vector<Vec3> velocities_{};
    Vec3 rootWorld_{};       // scalp attachment (sampleAt(0) returns this)
    Vec3 restTipWorld_{};
    Vec3 lastRestDirection_{0.0f, -1.0f, 0.0f};
    float lastSwingDegrees_ = 0.0f;
    bool sleeping_ = false;
};

// ---------------------------------------------------------------------------
// Hair cards
// ---------------------------------------------------------------------------
struct HairCardVertex {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec2 uv{0.0f, 0.0f};
    Vec3 tangent{0.0f, -1.0f, 0.0f};  // strand direction (the anisotropy axis)
    Vec3 normal{0.0f, 0.0f, 1.0f};
    float taper = 1.0f;              // 1 at the root, 0 at the tip
};

struct HairCardMesh {
    std::vector<HairCardVertex> vertices;
    std::vector<std::uint32_t> indices;
    int cardCount = 0;
    int triangleCount() const noexcept { return static_cast<int>(indices.size() / 3u); }
};

// Builds `cardsAcross x cardsAlong` alpha-clipped ribbons following the chain.
// Cards are fanned around the strand with a small outward lift so the layers do
// not z-fight, the way production hair cards are authored.
HairCardMesh buildHairCardMesh(const JiggleBoneChain& chain,
                               int cardsAcross,
                               int segmentsAlong,
                               float widthMeters,
                               float layerLift = 0.012f,
                               float fanSpreadRadians = 2.10f,
                               float lateralSpreadMeters = 0.0f);

// Simple LOD ladder used by the caller: LOD0 full cards, LOD1 half cards (rigid),
// LOD2 a painted shell (no cards at all).
struct HairCardLod {
    int cardsAcross = 6;
    int segmentsAlong = 5;
    bool springsEnabled = true;
    int triangleBudget = 900;
};
HairCardLod hairCardLodFor(int lodLevel) noexcept;

// ---------------------------------------------------------------------------
// Anisotropic (Kajiya-Kay style) card shading
// ---------------------------------------------------------------------------
struct HairShadeParams {
    Vec3 lightDirection = normalize(Vec3{-0.42f, 0.72f, 0.55f});
    Vec3 lightColor{1.0f, 0.93f, 0.86f};
    Vec3 rootColor{0.33f, 0.20f, 0.26f};
    Vec3 tipColor{0.95f, 0.72f, 0.78f};
    float primaryExponent = 140.0f;   // tight highlight band
    float secondaryExponent = 16.0f;  // broad sheen
    float specularStrength = 0.85f;
    float wrapDiffuse = 0.45f;        // fake SSS translucency
    float alphaClip = 0.5f;           // cutout, never blended
    float strandFrequency = 26.0f;    // procedural strand mask across the card
    float ambient = 0.40f;
    bool twoSided = true;
    Vec3 rimColor{1.0f, 0.86f, 0.90f};
    float rimStrength = 0.22f;
};

// Returns the number of shaded (non-clipped) pixels; 0 means the mesh missed the view.
int renderHairCardsOnto(renderer::ImageRGBA8& target,
                        const HairCardMesh& mesh,
                        const Mat4& viewProj,
                        const Vec3& cameraPosition,
                        const HairShadeParams& params);

// Anisotropic specular lobe shared by the CPU shading path (exposed for tests).
float hairAnisotropicSpecular(const Vec3& tangent, const Vec3& viewDir, const Vec3& lightDir,
                              float exponent, float shift = 0.0f) noexcept;

} // namespace sakura::anime
