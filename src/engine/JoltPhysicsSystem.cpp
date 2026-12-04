#include "sakura/engine/JoltPhysicsSystem.hpp"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <chrono>
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace sakura {

namespace {

namespace Layers {
    static constexpr JPH::ObjectLayer NON_MOVING = 0;
    static constexpr JPH::ObjectLayer MOVING     = 1;
    static constexpr JPH::ObjectLayer NUM_LAYERS = 2;
}

namespace BroadPhaseLayers {
    static constexpr JPH::BroadPhaseLayer NON_MOVING(0);
    static constexpr JPH::BroadPhaseLayer MOVING(1);
    static constexpr JPH::uint NUM_LAYERS(2);
}

class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
public:
    BPLayerInterfaceImpl() {
        objectToBroadPhase_[Layers::NON_MOVING] = BroadPhaseLayers::NON_MOVING;
        objectToBroadPhase_[Layers::MOVING]     = BroadPhaseLayers::MOVING;
    }
    JPH::uint GetNumBroadPhaseLayers() const override { return BroadPhaseLayers::NUM_LAYERS; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override {
        return objectToBroadPhase_[inLayer];
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override {
        return (inLayer == BroadPhaseLayers::NON_MOVING) ? "NON_MOVING" : "MOVING";
    }
#endif
private:
    JPH::BroadPhaseLayer objectToBroadPhase_[Layers::NUM_LAYERS];
};

class ObjectVsBroadPhaseLayerFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override {
        if (inLayer1 == Layers::NON_MOVING) return inLayer2 == BroadPhaseLayers::MOVING;
        return true;
    }
};

class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer inObject1, JPH::ObjectLayer inObject2) const override {
        if (inObject1 == Layers::NON_MOVING) return inObject2 == Layers::MOVING;
        return true;
    }
};

void ensureGlobalJoltInitialized() {
    static std::once_flag sOnce;
    std::call_once(sOnce, []() {
        JPH::RegisterDefaultAllocator();
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
    });
}

JPH::RVec3 toJphRVec3(Vec3 v) noexcept { return JPH::RVec3(v.x, v.y, v.z); }
JPH::Vec3  toJphVec3(Vec3 v) noexcept  { return JPH::Vec3(v.x, v.y, v.z); }
JPH::Quat  toJphQuat(Quat q) noexcept  { return JPH::Quat(q.x, q.y, q.z, q.w); }
Vec3 fromJphVec3(JPH::RVec3 v) noexcept {
    return {static_cast<float>(v.GetX()), static_cast<float>(v.GetY()), static_cast<float>(v.GetZ())};
}
Quat fromJphQuat(JPH::Quat q) noexcept {
    return {q.GetX(), q.GetY(), q.GetZ(), q.GetW()};
}

} // namespace

struct JoltPhysicsWorld::Impl {
    std::unique_ptr<JPH::TempAllocatorImpl> tempAllocator;
    std::unique_ptr<JPH::JobSystemThreadPool> jobSystem;
    BPLayerInterfaceImpl bpLayerInterface;
    ObjectVsBroadPhaseLayerFilterImpl objVsBpFilter;
    ObjectLayerPairFilterImpl objPairFilter;
    std::unique_ptr<JPH::PhysicsSystem> physics;

    struct TrackedBody {
        JPH::BodyID bodyId;
        JoltBodySnapshot snap;
    };
    std::vector<TrackedBody> bodies;
    std::unordered_map<std::uint32_t, std::uint32_t> bodyIdToHandle;
    std::vector<JoltBodySnapshot> cachedSnapshots;

    JPH::Ref<JPH::CharacterVirtual> character;
    JoltCharacterState charState{};
    JoltPhysicsTelemetry stats{};

    void init() {
        ensureGlobalJoltInitialized();
        tempAllocator = std::make_unique<JPH::TempAllocatorImpl>(8u * 1024u * 1024u);
        jobSystem = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, 1);
        physics = std::make_unique<JPH::PhysicsSystem>();
        physics->Init(2048u, 0u, 2048u, 2048u, bpLayerInterface, objVsBpFilter, objPairFilter);
        physics->SetGravity(JPH::Vec3(0.0f, -9.81f, 0.0f));
        bodies.clear();
        bodyIdToHandle.clear();
        cachedSnapshots.clear();
        character = nullptr;
        charState = {};
        stats = {};
    }

    void syncSnapshots() {
        cachedSnapshots.resize(bodies.size());
        std::uint32_t activeDyn = 0u;
        const JPH::BodyInterface& bi = physics->GetBodyInterface();
        for (std::size_t i = 0u; i < bodies.size(); ++i) {
            TrackedBody& tb = bodies[i];
            JPH::RVec3 pos;
            JPH::Quat rot;
            bi.GetPositionAndRotation(tb.bodyId, pos, rot);
            tb.snap.position = fromJphVec3(pos);
            tb.snap.rotation = fromJphQuat(rot);
            tb.snap.isActive = bi.IsActive(tb.bodyId);
            if (tb.snap.isDynamic) {
                const JPH::Vec3 lv = bi.GetLinearVelocity(tb.bodyId);
                tb.snap.linearVelocity = {lv.GetX(), lv.GetY(), lv.GetZ()};
                if (tb.snap.isActive) ++activeDyn;
            }
            cachedSnapshots[i] = tb.snap;
        }
        stats.totalBodies = static_cast<std::uint32_t>(bodies.size());
        stats.activeDynamicBodies = activeDyn;
    }
};

JoltPhysicsWorld::JoltPhysicsWorld() : impl_(std::make_unique<Impl>()) {
    impl_->init();
}

JoltPhysicsWorld::~JoltPhysicsWorld() = default;

void JoltPhysicsWorld::resetWorld() {
    impl_->init();
}

std::uint32_t JoltPhysicsWorld::addStaticBox(const std::string& name, Vec3 center, Vec3 halfExtents, Quat rotation) {
    JPH::BoxShapeSettings shapeSet(toJphVec3({
        std::max(0.02f, halfExtents.x),
        std::max(0.02f, halfExtents.y),
        std::max(0.02f, halfExtents.z)}));
    shapeSet.SetEmbedded();
    auto res = shapeSet.Create();
    if (res.HasError()) return 0xFFFFFFFFu;

    JPH::BodyCreationSettings bcs(res.Get(), toJphRVec3(center), toJphQuat(normalize(rotation)),
                                  JPH::EMotionType::Static, Layers::NON_MOVING);
    bcs.mFriction = 0.72f;
    bcs.mRestitution = 0.15f;
    const JPH::BodyID id = impl_->physics->GetBodyInterface().CreateAndAddBody(bcs, JPH::EActivation::DontActivate);
    if (id.IsInvalid()) return 0xFFFFFFFFu;

    const std::uint32_t handle = static_cast<std::uint32_t>(impl_->bodies.size());
    JoltBodySnapshot s{};
    s.handle = handle;
    s.debugName = name;
    s.kind = JoltBodyShapeKind::Box;
    s.isDynamic = false;
    s.position = center;
    s.rotation = rotation;
    s.halfExtentsOrParams = halfExtents;
    impl_->bodies.push_back({id, s});
    impl_->bodyIdToHandle[id.GetIndexAndSequenceNumber()] = handle;
    impl_->syncSnapshots();
    return handle;
}

std::uint32_t JoltPhysicsWorld::addStaticTriangleMesh(const std::string& name, const MeshData& mesh, const Mat4& worldTransform) {
    if (mesh.indices.size() < 3u || mesh.vertices.empty()) return 0xFFFFFFFFu;

    JPH::TriangleList triList;
    triList.reserve(mesh.indices.size() / 3u);
    for (std::size_t i = 0u; i + 2u < mesh.indices.size(); i += 3u) {
        const Vertex& v0 = mesh.vertices[mesh.indices[i + 0u]];
        const Vertex& v1 = mesh.vertices[mesh.indices[i + 1u]];
        const Vertex& v2 = mesh.vertices[mesh.indices[i + 2u]];
        const Vec3 p0 = transformPoint(worldTransform, {v0.position[0], v0.position[1], v0.position[2]});
        const Vec3 p1 = transformPoint(worldTransform, {v1.position[0], v1.position[1], v1.position[2]});
        const Vec3 p2 = transformPoint(worldTransform, {v2.position[0], v2.position[1], v2.position[2]});
        if (length(cross(p1 - p0, p2 - p0)) < 1.0e-6f) continue;
        triList.emplace_back(JPH::Float3(p0.x, p0.y, p0.z),
                             JPH::Float3(p1.x, p1.y, p1.z),
                             JPH::Float3(p2.x, p2.y, p2.z));
    }
    if (triList.empty()) return 0xFFFFFFFFu;

    JPH::MeshShapeSettings meshSet(std::move(triList));
    auto res = meshSet.Create();
    if (res.HasError()) return 0xFFFFFFFFu;

    JPH::BodyCreationSettings bcs(res.Get(), JPH::RVec3::sZero(), JPH::Quat::sIdentity(),
                                  JPH::EMotionType::Static, Layers::NON_MOVING);
    bcs.mFriction = 0.80f;
    const JPH::BodyID id = impl_->physics->GetBodyInterface().CreateAndAddBody(bcs, JPH::EActivation::DontActivate);
    if (id.IsInvalid()) return 0xFFFFFFFFu;

    const std::uint32_t handle = static_cast<std::uint32_t>(impl_->bodies.size());
    JoltBodySnapshot s{};
    s.handle = handle;
    s.debugName = name;
    s.kind = JoltBodyShapeKind::StaticMesh;
    s.isDynamic = false;
    impl_->bodies.push_back({id, s});
    impl_->bodyIdToHandle[id.GetIndexAndSequenceNumber()] = handle;
    impl_->physics->OptimizeBroadPhase();
    impl_->syncSnapshots();
    return handle;
}

std::uint32_t JoltPhysicsWorld::addDynamicBox(const std::string& name, Vec3 position, Vec3 halfExtents, float massKg, float restitution) {
    JPH::BoxShapeSettings shapeSet(toJphVec3({
        std::max(0.03f, halfExtents.x),
        std::max(0.03f, halfExtents.y),
        std::max(0.03f, halfExtents.z)}));
    auto res = shapeSet.Create();
    if (res.HasError()) return 0xFFFFFFFFu;

    JPH::BodyCreationSettings bcs(res.Get(), toJphRVec3(position), JPH::Quat::sIdentity(),
                                  JPH::EMotionType::Dynamic, Layers::MOVING);
    bcs.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    bcs.mMassPropertiesOverride.mMass = std::max(0.2f, massKg);
    bcs.mRestitution = clamp(restitution, 0.0f, 0.95f);
    bcs.mFriction = 0.58f;
    const JPH::BodyID id = impl_->physics->GetBodyInterface().CreateAndAddBody(bcs, JPH::EActivation::Activate);
    if (id.IsInvalid()) return 0xFFFFFFFFu;

    const std::uint32_t handle = static_cast<std::uint32_t>(impl_->bodies.size());
    JoltBodySnapshot s{};
    s.handle = handle;
    s.debugName = name;
    s.kind = JoltBodyShapeKind::Box;
    s.isDynamic = true;
    s.isActive = true;
    s.position = position;
    s.halfExtentsOrParams = halfExtents;
    impl_->bodies.push_back({id, s});
    impl_->bodyIdToHandle[id.GetIndexAndSequenceNumber()] = handle;
    impl_->syncSnapshots();
    return handle;
}

std::uint32_t JoltPhysicsWorld::addDynamicSphere(const std::string& name, Vec3 position, float radius, float massKg, float restitution) {
    JPH::SphereShapeSettings shapeSet(std::max(0.03f, radius));
    auto res = shapeSet.Create();
    if (res.HasError()) return 0xFFFFFFFFu;

    JPH::BodyCreationSettings bcs(res.Get(), toJphRVec3(position), JPH::Quat::sIdentity(),
                                  JPH::EMotionType::Dynamic, Layers::MOVING);
    bcs.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    bcs.mMassPropertiesOverride.mMass = std::max(0.1f, massKg);
    bcs.mRestitution = clamp(restitution, 0.0f, 0.95f);
    bcs.mFriction = 0.42f;
    const JPH::BodyID id = impl_->physics->GetBodyInterface().CreateAndAddBody(bcs, JPH::EActivation::Activate);
    if (id.IsInvalid()) return 0xFFFFFFFFu;

    const std::uint32_t handle = static_cast<std::uint32_t>(impl_->bodies.size());
    JoltBodySnapshot s{};
    s.handle = handle;
    s.debugName = name;
    s.kind = JoltBodyShapeKind::Sphere;
    s.isDynamic = true;
    s.isActive = true;
    s.position = position;
    s.halfExtentsOrParams = {radius, radius, radius};
    impl_->bodies.push_back({id, s});
    impl_->bodyIdToHandle[id.GetIndexAndSequenceNumber()] = handle;
    impl_->syncSnapshots();
    return handle;
}

std::uint32_t JoltPhysicsWorld::addDynamicCapsule(const std::string& name, Vec3 position, float halfHeight, float radius, float massKg) {
    JPH::CapsuleShapeSettings shapeSet(std::max(0.04f, halfHeight), std::max(0.03f, radius));
    auto res = shapeSet.Create();
    if (res.HasError()) return 0xFFFFFFFFu;

    JPH::BodyCreationSettings bcs(res.Get(), toJphRVec3(position), JPH::Quat::sIdentity(),
                                  JPH::EMotionType::Dynamic, Layers::MOVING);
    bcs.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    bcs.mMassPropertiesOverride.mMass = std::max(0.5f, massKg);
    bcs.mRestitution = 0.25f;
    const JPH::BodyID id = impl_->physics->GetBodyInterface().CreateAndAddBody(bcs, JPH::EActivation::Activate);
    if (id.IsInvalid()) return 0xFFFFFFFFu;

    const std::uint32_t handle = static_cast<std::uint32_t>(impl_->bodies.size());
    JoltBodySnapshot s{};
    s.handle = handle;
    s.debugName = name;
    s.kind = JoltBodyShapeKind::Capsule;
    s.isDynamic = true;
    s.isActive = true;
    s.position = position;
    s.halfExtentsOrParams = {radius, halfHeight, 0.0f};
    impl_->bodies.push_back({id, s});
    impl_->bodyIdToHandle[id.GetIndexAndSequenceNumber()] = handle;
    impl_->syncSnapshots();
    return handle;
}

void JoltPhysicsWorld::setBodyLinearVelocity(std::uint32_t handle, Vec3 velocity) {
    if (handle >= impl_->bodies.size()) return;
    impl_->physics->GetBodyInterface().SetLinearVelocity(impl_->bodies[handle].bodyId, toJphVec3(velocity));
}

void JoltPhysicsWorld::applyImpulse(std::uint32_t handle, Vec3 impulse) {
    if (handle >= impl_->bodies.size()) return;
    impl_->physics->GetBodyInterface().AddImpulse(impl_->bodies[handle].bodyId, toJphVec3(impulse));
}

int JoltPhysicsWorld::applyKatanaShockwaveImpulse(Vec3 origin, float radiusMeters, float peakImpulse) {
    int affected = 0;
    JPH::BodyInterface& bi = impl_->physics->GetBodyInterface();
    for (auto& tb : impl_->bodies) {
        if (!tb.snap.isDynamic) continue;
        const Vec3 delta = fromJphVec3(bi.GetPosition(tb.bodyId)) - origin;
        const float dist = length(delta);
        if (dist < radiusMeters) {
            const Vec3 dir = (dist > 1.0e-4f) ? normalize(delta + Vec3{0.0f, 0.45f * dist, 0.0f}) : Vec3{0.0f, 1.0f, 0.0f};
            const float falloff = 1.0f - (dist / std::max(radiusMeters, 0.01f));
            bi.AddImpulse(tb.bodyId, toJphVec3(dir * (peakImpulse * falloff)));
            bi.AddAngularImpulse(tb.bodyId, JPH::Vec3(2.4f * falloff, 1.8f * falloff, -2.1f * falloff));
            ++affected;
        }
    }
    return affected;
}

void JoltPhysicsWorld::createCharacterController(Vec3 initialFeetPos, float capsuleRadius, float totalHeight) {
    const float cylHalf = std::max(0.05f, 0.5f * totalHeight - capsuleRadius);
    JPH::RefConst<JPH::Shape> standingShape = JPH::RotatedTranslatedShapeSettings(
        JPH::Vec3(0.0f, cylHalf + capsuleRadius, 0.0f),
        JPH::Quat::sIdentity(),
        new JPH::CapsuleShape(cylHalf, capsuleRadius)).Create().Get();

    JPH::Ref<JPH::CharacterVirtualSettings> settings = new JPH::CharacterVirtualSettings();
    settings->mShape = standingShape;
    settings->mMaxSlopeAngle = JPH::DegreesToRadians(46.0f);
    settings->mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -capsuleRadius);

    impl_->character = new JPH::CharacterVirtual(settings, toJphRVec3(initialFeetPos), JPH::Quat::sIdentity(), 0, impl_->physics.get());
    impl_->charState.position = initialFeetPos;
    impl_->charState.onGround = true;
}

void JoltPhysicsWorld::stepCharacterController(Vec3 desiredHorizontalVel, bool jumpPressed, float dtSeconds) {
    if (impl_->character == nullptr || dtSeconds <= 0.0f) return;

    impl_->character->UpdateGroundVelocity();
    const bool onGround = (impl_->character->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround);
    JPH::Vec3 curVel = impl_->character->GetLinearVelocity();

    float vy = onGround ? std::max(0.0f, impl_->character->GetGroundVelocity().GetY()) : curVel.GetY();
    if (onGround && jumpPressed) {
        vy = 5.6f; // Anime jump impulse
    }
    vy += impl_->physics->GetGravity().GetY() * dtSeconds;

    impl_->character->SetLinearVelocity(JPH::Vec3(desiredHorizontalVel.x, vy, desiredHorizontalVel.z));

    JPH::CharacterVirtual::ExtendedUpdateSettings updateSettings;
    impl_->character->ExtendedUpdate(
        dtSeconds,
        impl_->physics->GetGravity(),
        updateSettings,
        impl_->physics->GetDefaultBroadPhaseLayerFilter(Layers::MOVING),
        impl_->physics->GetDefaultLayerFilter(Layers::MOVING),
        {},
        {},
        *impl_->tempAllocator);

    impl_->charState.position = fromJphVec3(impl_->character->GetPosition());
    const JPH::Vec3 newVel = impl_->character->GetLinearVelocity();
    impl_->charState.linearVelocity = {newVel.GetX(), newVel.GetY(), newVel.GetZ()};
    impl_->charState.onGround = (impl_->character->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround);
    const JPH::Vec3 gn = impl_->character->GetGroundNormal();
    impl_->charState.groundNormal = {gn.GetX(), gn.GetY(), gn.GetZ()};
    impl_->stats.characterContacts = static_cast<std::uint32_t>(impl_->character->GetActiveContacts().size());
}

JoltCharacterState JoltPhysicsWorld::characterState() const noexcept {
    return impl_->charState;
}

void JoltPhysicsWorld::stepSimulation(float dtSeconds, int collisionSteps) {
    if (dtSeconds <= 0.0f) return;
    const auto t0 = std::chrono::steady_clock::now();
    impl_->physics->Update(dtSeconds, std::max(1, collisionSteps), impl_->tempAllocator.get(), impl_->jobSystem.get());
    impl_->syncSnapshots();
    const auto t1 = std::chrono::steady_clock::now();
    impl_->stats.lastStepMillis = std::chrono::duration<float, std::milli>(t1 - t0).count();
}

JoltRayHit JoltPhysicsWorld::castRay(Vec3 origin, Vec3 directionUnit, float maxDistance) const {
    JoltRayHit out{};
    const JPH::RRayCast ray(toJphRVec3(origin), toJphVec3(directionUnit * maxDistance));
    JPH::RayCastResult hit;
    if (impl_->physics->GetNarrowPhaseQuery().CastRay(ray, hit)) {
        out.hit = true;
        out.fraction = hit.mFraction;
        out.distance = hit.mFraction * maxDistance;
        const JPH::RVec3 hp = ray.GetPointOnRay(hit.mFraction);
        out.hitPoint = fromJphVec3(hp);

        JPH::BodyLockRead lock(impl_->physics->GetBodyLockInterface(), hit.mBodyID);
        if (lock.Succeeded()) {
            const JPH::Vec3 n = lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, hp);
            out.hitNormal = {n.GetX(), n.GetY(), n.GetZ()};
        }
        auto it = impl_->bodyIdToHandle.find(hit.mBodyID.GetIndexAndSequenceNumber());
        if (it != impl_->bodyIdToHandle.end()) out.bodyHandle = it->second;
    }
    return out;
}

std::vector<std::uint32_t> JoltPhysicsWorld::sweepKatanaHitbox(Vec3 startWorld, Vec3 endWorld, float bladeRadius) const {
    std::vector<std::uint32_t> hitHandles;
    const Vec3 mid = (startWorld + endWorld) * 0.5f;
    const Vec3 diff = endWorld - startWorld;
    const float halfLen = std::max(0.04f, length(diff) * 0.5f);
    const Quat orient = (length(diff) > 1.0e-4f)
        ? quatFromToRotation({0.0f, 1.0f, 0.0f}, normalize(diff))
        : Quat::identity();

    JPH::CapsuleShape bladeShape(halfLen, std::max(0.03f, bladeRadius));
    class Collector final : public JPH::CollideShapeCollector {
    public:
        std::vector<JPH::BodyID> ids;
        void AddHit(const JPH::CollideShapeResult& r) override { ids.push_back(r.mBodyID2); }
    } collector;

    const JPH::RMat44 com = JPH::RMat44::sRotationTranslation(toJphQuat(orient), toJphRVec3(mid));
    impl_->physics->GetNarrowPhaseQuery().CollideShape(
        &bladeShape, JPH::Vec3::sReplicate(1.0f), com,
        JPH::CollideShapeSettings{}, JPH::RVec3::sZero(), collector,
        impl_->physics->GetDefaultBroadPhaseLayerFilter(Layers::MOVING),
        impl_->physics->GetDefaultLayerFilter(Layers::MOVING));

    for (const JPH::BodyID& bid : collector.ids) {
        auto it = impl_->bodyIdToHandle.find(bid.GetIndexAndSequenceNumber());
        if (it != impl_->bodyIdToHandle.end() && impl_->bodies[it->second].snap.isDynamic) {
            if (std::find(hitHandles.begin(), hitHandles.end(), it->second) == hitHandles.end()) {
                hitHandles.push_back(it->second);
            }
        }
    }
    return hitHandles;
}

const std::vector<JoltBodySnapshot>& JoltPhysicsWorld::bodySnapshots() const noexcept {
    return impl_->cachedSnapshots;
}

JoltPhysicsTelemetry JoltPhysicsWorld::telemetry() const noexcept {
    return impl_->stats;
}

void JoltPhysicsWorld::buildDefaultShrinePhysicsArena(const MeshData* optionalTerrainMesh) {
    resetWorld();
    if (optionalTerrainMesh != nullptr && !optionalTerrainMesh->indices.empty()) {
        addStaticTriangleMesh("SakuraHighlandTerrain", *optionalTerrainMesh, Mat4::identity());
    } else {
        addStaticBox("ShrineCourtyardFloor", {0.0f, -0.25f, 0.0f}, {16.0f, 0.25f, 16.0f});
    }
    // Static Torii gate pillars & stone steps
    addStaticBox("ToriiPillarLeft",  {-2.15f, 1.75f, -2.95f}, {0.18f, 1.75f, 0.18f});
    addStaticBox("ToriiPillarRight", { 2.15f, 1.75f, -2.95f}, {0.18f, 1.75f, 0.18f});
    addStaticBox("ShrineStepStone",  { 0.0f,  0.12f, -1.65f}, {0.85f, 0.12f, 0.45f});

    // Dynamic Jolt rigid bodies: stacked wooden ema crates & luminous spirit orbs!
    addDynamicBox("ShrineCrate_A",   {-0.92f, 0.65f,  0.42f}, {0.17f, 0.17f, 0.17f}, 8.0f, 0.42f);
    addDynamicBox("ShrineCrate_B",   {-0.88f, 1.15f,  0.44f}, {0.15f, 0.15f, 0.15f}, 6.0f, 0.45f);
    addDynamicBox("ShrineCrate_C",   { 0.96f, 0.55f,  0.36f}, {0.17f, 0.17f, 0.17f}, 8.0f, 0.42f);
    addDynamicSphere("SpiritOrb_0",  {-0.58f, 1.35f,  0.68f}, 0.13f, 3.0f, 0.74f);
    addDynamicSphere("SpiritOrb_1",  { 0.66f, 1.48f,  0.62f}, 0.14f, 3.2f, 0.76f);
    addDynamicCapsule("TrainingDummy", {1.18f, 0.85f, -0.45f}, 0.34f, 0.16f, 22.0f);

    createCharacterController({0.0f, 0.05f, 0.0f}, 0.26f, 1.68f);
    impl_->physics->OptimizeBroadPhase();
}

} // namespace sakura
