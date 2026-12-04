#pragma once

#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sakura {

enum class JoltBodyShapeKind : std::uint8_t {
    Box = 0,
    Sphere = 1,
    Capsule = 2,
    StaticMesh = 3
};

struct JoltBodySnapshot {
    std::uint32_t handle{0};
    std::string debugName;
    JoltBodyShapeKind kind{JoltBodyShapeKind::Box};
    bool isDynamic{false};
    bool isActive{false};
    Vec3 position{};
    Quat rotation{Quat::identity()};
    Vec3 halfExtentsOrParams{0.25f, 0.25f, 0.25f}; // Box: halfExtents; Sphere: (radius,0,0); Capsule: (radius, halfHeight, 0)
    Vec3 linearVelocity{};
};

struct JoltCharacterState {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 linearVelocity{0.0f, 0.0f, 0.0f};
    bool onGround{true};
    Vec3 groundNormal{0.0f, 1.0f, 0.0f};
};

struct JoltRayHit {
    bool hit{false};
    float fraction{1.0f};
    float distance{0.0f};
    Vec3 hitPoint{};
    Vec3 hitNormal{0.0f, 1.0f, 0.0f};
    std::uint32_t bodyHandle{0xFFFFFFFFu};
};

struct JoltPhysicsTelemetry {
    std::uint32_t totalBodies{0};
    std::uint32_t activeDynamicBodies{0};
    std::uint32_t characterContacts{0};
    float lastStepMillis{0.0f};
};

class JoltPhysicsWorld {
public:
    JoltPhysicsWorld();
    ~JoltPhysicsWorld();

    JoltPhysicsWorld(const JoltPhysicsWorld&) = delete;
    JoltPhysicsWorld& operator=(const JoltPhysicsWorld&) = delete;

    void resetWorld();

    // Static environment colliders (floors, Torii shrine pillars, Highland Terrain triangle meshes)
    std::uint32_t addStaticBox(const std::string& name, Vec3 center, Vec3 halfExtents, Quat rotation = Quat::identity());
    std::uint32_t addStaticTriangleMesh(const std::string& name, const MeshData& mesh, const Mat4& worldTransform = Mat4::identity());

    // Dynamic rigid bodies (shrine crates, stone lanterns, bouncing spirit orbs, ragdoll capsules)
    std::uint32_t addDynamicBox(const std::string& name, Vec3 position, Vec3 halfExtents, float massKg = 12.0f, float restitution = 0.35f);
    std::uint32_t addDynamicSphere(const std::string& name, Vec3 position, float radius, float massKg = 4.0f, float restitution = 0.65f);
    std::uint32_t addDynamicCapsule(const std::string& name, Vec3 position, float halfHeight, float radius, float massKg = 18.0f);

    void setBodyLinearVelocity(std::uint32_t handle, Vec3 velocity);
    void applyImpulse(std::uint32_t handle, Vec3 impulse);
    int applyKatanaShockwaveImpulse(Vec3 origin, float radiusMeters, float peakImpulse);

    // Real JPH::CharacterVirtual Capsule Controller (gravity, jump, dash, ExtendedUpdate stair step-up!)
    void createCharacterController(Vec3 initialFeetPos, float capsuleRadius = 0.28f, float totalHeight = 1.68f);
    void stepCharacterController(Vec3 desiredHorizontalVel, bool jumpPressed, float dtSeconds);
    JoltCharacterState characterState() const noexcept;

    // Step Jolt PhysicsSystem simulation
    void stepSimulation(float dtSeconds, int collisionSteps = 1);

    // Queries
    JoltRayHit castRay(Vec3 origin, Vec3 directionUnit, float maxDistance) const;
    std::vector<std::uint32_t> sweepKatanaHitbox(Vec3 startWorld, Vec3 endWorld, float bladeRadius) const;

    const std::vector<JoltBodySnapshot>& bodySnapshots() const noexcept;
    JoltPhysicsTelemetry telemetry() const noexcept;

    // Convenience helper to populate default Shrine Courtyard + Dynamic Props
    void buildDefaultShrinePhysicsArena(const MeshData* optionalTerrainMesh = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sakura
