#pragma once

#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
#include "sakura/engine/JoltPhysicsSystem.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

namespace sakura {

// ============================================================================
// 1. Analytical Capsule Primitive (mirrors Wicked Engine wi::primitive::Capsule)
// ============================================================================
struct CapsulePrimitive {
    Vec3 base{0.0f, 0.28f, 0.0f};
    Vec3 tip{0.0f, 1.42f, 0.0f};
    float radius{0.28f};

    static float closestPointsOnSegments(Vec3 p1, Vec3 q1, Vec3 p2, Vec3 q2,
                                         Vec3& outC1, Vec3& outC2) noexcept;

    bool intersects(const CapsulePrimitive& other,
                    Vec3* outContactPoint = nullptr,
                    Vec3* outContactNormal = nullptr,
                    float* outPenetration = nullptr) const noexcept;

    MeshData buildDebugCageMesh(Vec3 colorLinearRGB, int radialSlices = 12) const;
};

// ============================================================================
// 2. Melee Hitbox / Hurtbox Combat, Hit-Stop, Camera Shake & Damage Popups
// ============================================================================
enum class CombatFaction : std::uint8_t {
    PlayerParty = 0,
    ShrineEnemy = 1,
    NeutralProp = 2
};

enum class AttackWindowPhase : std::uint8_t {
    Idle = 0,
    Startup = 1,
    Active = 2,
    Recovery = 3
};

struct MeleeAttackSpec {
    std::string moveName{"LightSlash_1"};
    float startupSec{0.07f};
    float activeSec{0.16f};
    float recoverySec{0.20f};
    float capsuleRadius{0.22f};
    int baseDamage{185};
    float critChance{0.28f};
    float hitStopSeconds{0.055f};
    float cameraShakeTrauma{0.38f};
    float knockbackSpeed{4.8f};
    int spiritGain{14};
    bool triggerTwoFrameImpactFlash{false};
};

struct ActiveHitboxInstance {
    std::uint32_t swingId{0};
    std::uint32_t ownerEntity{0};
    CombatFaction attackerFaction{CombatFaction::PlayerParty};
    MeleeAttackSpec spec{};
    float elapsedSec{0.0f};
    CapsulePrimitive worldCapsule{};
    Vec3 attackForward{0.0f, 0.0f, 1.0f};
    std::unordered_set<std::uint32_t> alreadyHitEntities;

    AttackWindowPhase phase() const noexcept;
    bool isFinished() const noexcept {
        return elapsedSec >= (spec.startupSec + spec.activeSec + spec.recoverySec);
    }
};

struct HurtboxCombatant {
    std::uint32_t entityId{0};
    std::string displayName{"Astral Komainu"};
    CombatFaction faction{CombatFaction::ShrineEnemy};
    CapsulePrimitive hurtCapsule{};
    Vec3 worldFeetPos{0.0f, 0.0f, 0.0f};
    int hp{600};
    int maxHp{600};
    float invulnerabilityTimer{0.0f}; // i-frames on dash or post-hit
    float hitFlashTimer{0.0f};
    bool alive{true};
};

struct CombatHitEvent {
    std::uint32_t swingId{0};
    std::uint32_t attackerEntity{0};
    std::uint32_t victimEntity{0};
    std::string victimName;
    std::string moveName;
    int damageDealt{0};
    bool isCritical{false};
    bool defeatedVictim{false};
    Vec3 contactWorldPos{0.0f, 1.0f, 0.0f};
    Vec3 knockbackVelocity{0.0f, 0.0f, 0.0f};
};

struct FloatingDamagePopup {
    Vec3 worldPos{0.0f, 1.4f, 0.0f};
    int damage{0};
    bool isCritical{false};
    bool isHeal{false};
    std::string prefixLabel; // e.g. "CRIT!", "FINISHER!", "+HP"
    float ageSec{0.0f};
    float lifetimeSec{1.15f};
};

class MeleeCombatSystem {
public:
    void clear();

    std::uint32_t registerOrUpdateCombatant(const HurtboxCombatant& combatant);
    HurtboxCombatant* findCombatant(std::uint32_t entityId) noexcept;
    const HurtboxCombatant* findCombatant(std::uint32_t entityId) const noexcept;
    const std::vector<HurtboxCombatant>& combatants() const noexcept { return combatants_; }

    // Spawns a startup -> active -> recovery melee hitbox swing
    std::uint32_t beginMeleeSwing(std::uint32_t ownerEntity,
                                  CombatFaction faction,
                                  const MeleeAttackSpec& spec,
                                  const CapsulePrimitive& initialCapsule,
                                  Vec3 forwardDir);

    void updateSwingSocket(std::uint32_t swingId, const CapsulePrimitive& currentWorldCapsule, Vec3 forwardDir);

    void spawnFloatingPopup(Vec3 worldPos, int amount, bool isCrit, bool isHeal = false, const std::string& label = {});

    // Steps hit-stop timer, camera shake trauma, swing windows, and capsule-vs-capsule intersections!
    // Returns simulation time scale for characters (0.0 during active hit-stop freeze, 1.0 otherwise).
    float stepCombat(float rawDtSeconds, const std::function<void(const CombatHitEvent&)>& onHitCallback = {});

    bool isInHitStop() const noexcept { return hitStopRemaining_ > 0.0f; }
    float hitStopRemaining() const noexcept { return hitStopRemaining_; }
    Vec3 cameraShakeOffset() const noexcept { return currentShakeOffset_; }
    bool isTwoFrameImpactFlashActive() const noexcept { return impactFlashFrames_ > 0; }
    std::uint32_t activeSwingCount() const noexcept { return static_cast<std::uint32_t>(activeSwings_.size()); }

    const std::vector<ActiveHitboxInstance>& activeSwings() const noexcept { return activeSwings_; }
    const std::vector<FloatingDamagePopup>& popups() const noexcept { return popups_; }

    // Builds wireframe debug meshes for all alive hurtboxes (emerald/cyan) and active hitboxes (crimson/amber)
    void appendDebugCapsuleMeshes(std::vector<MeshData>& outOpaqueMeshes) const;

    // Renders crisp world-projected anime damage numbers, target lock-on reticle & enemy HP bars onto an RGBA8 framebuffer
    void renderWorldOverlayOnto(renderer::ImageRGBA8& targetImage,
                                const Mat4& viewProjMatrix,
                                bool drawEnemyHealthBars = true,
                                std::uint32_t lockedTargetEntityId = 0u) const;

    // Renders a crisp Unity-style #FF8C1A Orange Selection Silhouette Outline around selected 3D GameObjects!
    static void drawMeshSelectionSilhouetteOnto(renderer::ImageRGBA8& targetImage,
                                                const std::vector<MeshData>& selectedMeshes,
                                                const Mat4& modelMatrix,
                                                const Mat4& viewProjMatrix,
                                                Vec4 outlineColor = {1.0f, 0.55f, 0.10f, 1.0f},
                                                int thicknessPx = 2);

private:
    std::uint32_t nextSwingId_{1u};
    std::uint32_t rngState_{0xA341316Cu};
    std::vector<HurtboxCombatant> combatants_;
    std::vector<ActiveHitboxInstance> activeSwings_;
    std::vector<FloatingDamagePopup> popups_;

    float hitStopRemaining_{0.0f};
    float shakeTrauma_{0.0f};
    float shakePhase_{0.0f};
    Vec3 currentShakeOffset_{0.0f, 0.0f, 0.0f};
    int impactFlashFrames_{0};
};

// ============================================================================
// 3. 3rd-Person Orbit & Lock-On Camera with Spring-Arm Anti-Clip Raycast
// ============================================================================
class ThirdPersonSpringArmCamera {
public:
    float yawRadians{0.18f};
    float pitchRadians{0.22f};
    float targetArmLength{3.35f};
    float minArmLength{0.75f};
    float wallSafetyMargin{0.24f};
    Vec3 pivotHeightOffset{0.0f, 1.32f, 0.0f};
    float verticalFovDeg{42.0f};

    void setLockOnTarget(bool enabled, Vec3 targetWorldPos = {0.0f, 1.1f, 0.0f}) noexcept {
        lockOnActive_ = enabled;
        lockOnWorldPos_ = targetWorldPos;
    }
    bool isLockOnActive() const noexcept { return lockOnActive_; }

    // Updates orbit angles, evaluates Jolt + BVH spring-arm raycast to prevent wall/floor clipping,
    // and adds optional MeleeCombatSystem trauma shake!
    renderer::CameraSetup evaluateCamera(Vec3 characterFeetWorldPos,
                                         Vec2 lookDeltaRadians,
                                         float dtSeconds,
                                         const JoltPhysicsWorld* optionalJolt = nullptr,
                                         const SceneBVH* optionalBvh = nullptr,
                                         Vec3 shakeOffset = {0.0f, 0.0f, 0.0f});

    float currentArmLength() const noexcept { return smoothedArmLength_; }
    bool wasClippedLastFrame() const noexcept { return clippedLastFrame_; }

private:
    float smoothedArmLength_{3.35f};
    bool lockOnActive_{false};
    Vec3 lockOnWorldPos_{0.0f, 1.1f, 0.0f};
    bool clippedLastFrame_{false};
};

} // namespace sakura
