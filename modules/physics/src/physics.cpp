#include <Jolt/Jolt.h>

#include "sakura/physics/physics.hpp"

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/Memory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceMask.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterMask.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterMask.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/Shape/SubShapeIDPair.h>
#include <Jolt/Physics/EPhysicsUpdateError.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sakura::physics {
namespace {

constexpr float kFixedTimestep = 1.0F / 60.0F;
constexpr float kEpsilon = 1.0e-6F;

bool finite(const glm::vec3& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finite(const glm::quat& value) {
  return std::isfinite(value.w) && std::isfinite(value.x) && std::isfinite(value.y) &&
         std::isfinite(value.z);
}

void require_finite_vector(const glm::vec3& value, const char* name) {
  if (!finite(value)) {
    throw PhysicsError(std::string(name) + " must contain only finite values");
  }
}

glm::quat normalized_rotation(const glm::quat& rotation) {
  if (!finite(rotation)) {
    throw PhysicsError("rotation must contain only finite values");
  }
  const float length_squared = glm::dot(rotation, rotation);
  if (!std::isfinite(length_squared) || length_squared <= kEpsilon * kEpsilon) {
    throw PhysicsError("rotation must have a non-zero length");
  }
  return glm::normalize(rotation);
}

JPH::Vec3 to_vec3(const glm::vec3& value) {
  return JPH::Vec3(value.x, value.y, value.z);
}

JPH::RVec3 to_rvec3(const glm::vec3& value) {
  return JPH::RVec3(value.x, value.y, value.z);
}

JPH::Quat to_quat(const glm::quat& value) {
  return JPH::Quat(value.x, value.y, value.z, value.w);
}

glm::vec3 from_vec3(const JPH::Vec3& value) {
  return glm::vec3(value.GetX(), value.GetY(), value.GetZ());
}

glm::vec3 from_rvec3(const JPH::RVec3& value) {
  return glm::vec3(static_cast<float>(value.GetX()), static_cast<float>(value.GetY()),
                   static_cast<float>(value.GetZ()));
}

glm::quat from_quat(const JPH::Quat& value) {
  return glm::quat(value.GetW(), value.GetX(), value.GetY(), value.GetZ());
}

JPH::EMotionType to_motion_type(BodyType type) {
  switch (type) {
    case BodyType::Static:
      return JPH::EMotionType::Static;
    case BodyType::Dynamic:
      return JPH::EMotionType::Dynamic;
    case BodyType::Kinematic:
      return JPH::EMotionType::Kinematic;
  }
  throw PhysicsError("unknown body type");
}

JPH::Ref<JPH::Shape> create_shape(const Shape& shape) {
  auto create = [](const JPH::ShapeSettings& settings) {
    auto result = settings.Create();
    if (result.HasError()) {
      throw PhysicsError(std::string("Jolt could not create shape: ") + result.GetError().c_str());
    }
    return result.Get();
  };

  switch (shape.type) {
    case ShapeType::Box: {
      require_finite_vector(shape.half_extents, "box half extents");
      if (shape.half_extents.x <= 0.0F || shape.half_extents.y <= 0.0F ||
          shape.half_extents.z <= 0.0F) {
        throw PhysicsError("box half extents must be positive");
      }
      const JPH::BoxShapeSettings settings(to_vec3(shape.half_extents));
      return create(settings);
    }
    case ShapeType::Sphere: {
      if (!std::isfinite(shape.radius) || shape.radius <= 0.0F) {
        throw PhysicsError("sphere radius must be finite and positive");
      }
      const JPH::SphereShapeSettings settings(shape.radius);
      return create(settings);
    }
    case ShapeType::Capsule: {
      if (!std::isfinite(shape.radius) || shape.radius <= 0.0F ||
          !std::isfinite(shape.half_height) || shape.half_height < 0.0F) {
        throw PhysicsError("capsule radius must be positive and half height non-negative");
      }
      const JPH::CapsuleShapeSettings settings(shape.half_height, shape.radius);
      return create(settings);
    }
  }
  throw PhysicsError("unknown shape type");
}

void validate_description(const BodyDescription& description) {
  if (description.entity == invalid_entity) {
    throw PhysicsError("a body must be associated with a valid entity");
  }
  require_finite_vector(description.position, "body position");
  require_finite_vector(description.linear_velocity, "body linear velocity");
  (void)normalized_rotation(description.rotation);
  if (!std::isfinite(description.friction) || description.friction < 0.0F) {
    throw PhysicsError("friction must be finite and non-negative");
  }
  if (!std::isfinite(description.restitution) || description.restitution < 0.0F) {
    throw PhysicsError("restitution must be finite and non-negative");
  }
  if (description.type != BodyType::Static &&
      (!std::isfinite(description.mass) || description.mass <= 0.0F)) {
    throw PhysicsError("dynamic and kinematic bodies need a finite positive mass");
  }
}

struct JoltRuntime {
  std::unique_ptr<JPH::Factory> factory;
  JPH::Factory* previous_factory{nullptr};
  JPH::TempAllocatorMalloc temp_allocator;
  JPH::JobSystemSingleThreaded job_system;

  JoltRuntime() {
    JPH::RegisterDefaultAllocator();
    try {
      factory = std::make_unique<JPH::Factory>();
      previous_factory = JPH::Factory::sInstance;
      JPH::Factory::sInstance = factory.get();
      JPH::RegisterTypes();
      job_system.Init(2048);
    } catch (...) {
      if (factory != nullptr && JPH::Factory::sInstance == factory.get()) {
        JPH::Factory::sInstance = previous_factory;
      }
      factory.reset();
      throw;
    }
  }

  ~JoltRuntime() {
    if (factory != nullptr && JPH::Factory::sInstance == factory.get()) {
      JPH::Factory::sInstance = previous_factory;
    }
    factory.reset();
  }
};

std::mutex runtime_mutex;
JoltRuntime* runtime_instance = nullptr;
std::size_t runtime_users = 0;

void destroy_runtime_if_unused() noexcept {
  if (runtime_users == 0 && runtime_instance != nullptr) {
    JoltRuntime* const old = std::exchange(runtime_instance, nullptr);
    delete old;
  }
}

std::shared_ptr<JoltRuntime> acquire_runtime() {
  std::lock_guard<std::mutex> lock(runtime_mutex);
  if (runtime_users == 0) {
    runtime_instance = new JoltRuntime();
  }
  ++runtime_users;
  JoltRuntime* const raw = runtime_instance;
  try {
    return std::shared_ptr<JoltRuntime>(raw, [](JoltRuntime*) {
      std::lock_guard<std::mutex> release_lock(runtime_mutex);
      if (runtime_users > 0) {
        --runtime_users;
      }
      if (runtime_users == 0) {
        // Destroy Jolt while holding the same mutex used for acquisition, so
        // factory registration and destruction cannot race another world.
        destroy_runtime_if_unused();
      }
    });
  } catch (...) {
    --runtime_users;
    if (runtime_users == 0) {
      destroy_runtime_if_unused();
    }
    throw;
  }
}

}  // namespace

Shape Shape::box(const glm::vec3& half_extents) {
  Shape result;
  result.type = ShapeType::Box;
  result.half_extents = half_extents;
  return result;
}

Shape Shape::sphere(float radius) {
  Shape result;
  result.type = ShapeType::Sphere;
  result.radius = radius;
  return result;
}

Shape Shape::capsule(float radius, float half_height) {
  Shape result;
  result.type = ShapeType::Capsule;
  result.radius = radius;
  result.half_height = half_height;
  return result;
}

class World::Impl {
 public:
  class ContactListenerImpl final : public JPH::ContactListener {
   public:
    explicit ContactListenerImpl(Impl& owner) : owner_(owner) {}

    void OnContactAdded(const JPH::Body& body1, const JPH::Body& body2,
                        const JPH::ContactManifold& manifold,
                        JPH::ContactSettings& settings) noexcept override;
    void OnContactPersisted(const JPH::Body& body1, const JPH::Body& body2,
                            const JPH::ContactManifold& manifold,
                            JPH::ContactSettings& settings) noexcept override;
    void OnContactRemoved(const JPH::SubShapeIDPair& pair) noexcept override;

   private:
    Impl& owner_;
  };

  explicit Impl(const glm::vec3& initial_gravity)
      : runtime(acquire_runtime()),
        broad_phase(2),
        object_vs_broad_phase(broad_phase),
        physics(),
        contact_listener(*this) {
    require_finite_vector(initial_gravity, "gravity");
    // The last broad-phase layer is the fallback for groups not explicitly
    // assigned to the first layer. Object-layer pair filtering still applies.
    broad_phase.ConfigureLayer(JPH::BroadPhaseLayer(0), 1, 0);
    broad_phase.ConfigureLayer(JPH::BroadPhaseLayer(1), 0, 0);
    physics.Init(1024, 64, 1024, 1024, broad_phase, object_vs_broad_phase,
                 object_layer_pair_filter);
    physics.SetGravity(to_vec3(initial_gravity));
    physics.SetContactListener(&contact_listener);
  }

  ~Impl() {
    physics.SetContactListener(nullptr);
    pending_events.clear();
    for (const auto& entry : constraints_by_id) {
      physics.RemoveConstraint(entry.second.constraint.GetPtr());
    }
    constraints_by_id.clear();
    auto& bodies = physics.GetBodyInterface();
    for (const auto& entry : bodies_by_id) {
      const BodyRecord& record = entry.second;
      if (bodies.IsAdded(record.jolt_id)) {
        bodies.RemoveBody(record.jolt_id);
      }
      bodies.DestroyBody(record.jolt_id);
    }
  }

  struct BodyRecord {
    BodyId id{invalid_body};
    EntityId entity{invalid_entity};
    JPH::BodyID jolt_id;
    Shape shape{};
    BodyType type{BodyType::Dynamic};
    std::uint32_t collision_group{1};
    std::uint32_t collision_mask{0xFFFFFFFFU};
    bool sensor{false};
    float mass{1.0F};
    float friction{0.5F};
    float restitution{0.0F};
  };

  struct ConstraintRecord {
    ConstraintId id{invalid_constraint};
    JPH::Ref<JPH::Constraint> constraint;
    BodyId body1{invalid_body};
    BodyId body2{invalid_body};
  };

  ConstraintRecord& require_constraint(ConstraintId id);
  const ConstraintRecord& require_constraint(ConstraintId id) const;
  ConstraintId add_fixed_constraint(BodyId body1, BodyId body2, bool enabled);
  ConstraintId add_point_constraint(BodyId body1, BodyId body2, const glm::vec3& point1,
                                    const glm::vec3& point2, bool enabled);
  ConstraintId store_constraint(BodyId body1, BodyId body2,
                                JPH::Ref<JPH::Constraint> constraint);
  bool remove_constraint(ConstraintId id);
  void remove_constraints_for_body(BodyId body);
  void set_constraint_enabled(ConstraintId id, bool enabled);
  bool constraint_enabled(ConstraintId id) const;

  ContactEvent make_contact_event(const JPH::Body& body1, const JPH::Body& body2,
                                  const JPH::ContactManifold& manifold,
                                  ContactEventType type) const;
  void record_contact(const JPH::Body& body1, const JPH::Body& body2,
                      const JPH::ContactManifold& manifold, ContactEventType type);
  void remove_contact(const JPH::SubShapeIDPair& pair);
  void capture_exception() noexcept;
  void dispatch_events();
  void require_not_dispatching() const {
    if (dispatching_events) {
      throw PhysicsError("World cannot be mutated or stepped from a contact callback");
    }
  }

  BodyRecord& require_body(BodyId id) {
    const auto it = bodies_by_id.find(id);
    if (it == bodies_by_id.end()) {
      throw PhysicsError("unknown or destroyed physics body");
    }
    return it->second;
  }

  const BodyRecord& require_body(BodyId id) const {
    const auto it = bodies_by_id.find(id);
    if (it == bodies_by_id.end()) {
      throw PhysicsError("unknown or destroyed physics body");
    }
    return it->second;
  }

  BodyId add_body(const BodyDescription& description) {
    require_not_dispatching();
    validate_description(description);
    if (bodies_by_entity.find(description.entity) != bodies_by_entity.end()) {
      throw PhysicsError("entity already has a physics body");
    }

    const BodyId external_id = next_body_id++;
    if (external_id == invalid_body) {
      throw PhysicsError("physics body ID space exhausted");
    }

    auto shape = create_shape(description.shape);
    JPH::BodyCreationSettings settings(
        shape.GetPtr(), to_rvec3(description.position), to_quat(normalized_rotation(description.rotation)),
        to_motion_type(description.type),
        JPH::ObjectLayerPairFilterMask::sGetObjectLayer(description.collision_group,
                                                        description.collision_mask));
    settings.mLinearVelocity = to_vec3(description.linear_velocity);
    settings.mFriction = description.friction;
    settings.mRestitution = description.restitution;
    settings.mIsSensor = description.sensor;
    settings.mUserData = external_id;
    if (description.type != BodyType::Static) {
      settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
      settings.mMassPropertiesOverride.mMass = description.mass;
    }

    auto& body_interface = physics.GetBodyInterface();
    JPH::BodyID jolt_id;
    bool created = false;
    bool added = false;
    try {
      JPH::Body* body = body_interface.CreateBody(settings);
      if (body == nullptr) {
        throw PhysicsError("Jolt could not create physics body");
      }
      created = true;
      jolt_id = body->GetID();
      if (jolt_id.IsInvalid()) {
        throw PhysicsError("Jolt returned an invalid body ID");
      }
      body_interface.AddBody(jolt_id, JPH::EActivation::Activate);
      added = true;

      BodyRecord record;
      record.id = external_id;
      record.entity = description.entity;
      record.jolt_id = jolt_id;
      record.shape = description.shape;
      record.type = description.type;
      record.collision_group = description.collision_group;
      record.collision_mask = description.collision_mask;
      record.sensor = description.sensor;
      record.mass = description.mass;
      record.friction = description.friction;
      record.restitution = description.restitution;
      bodies_by_id.emplace(external_id, record);
      bodies_by_entity.emplace(description.entity, external_id);
      bodies_by_jolt.emplace(jolt_id.GetIndexAndSequenceNumber(), external_id);
    } catch (...) {
      bodies_by_jolt.erase(jolt_id.GetIndexAndSequenceNumber());
      bodies_by_entity.erase(description.entity);
      bodies_by_id.erase(external_id);
      if (added) {
        body_interface.RemoveBody(jolt_id);
      }
      if (created) {
        body_interface.DestroyBody(jolt_id);
      }
      throw;
    }
    return external_id;
  }

  bool remove_body(BodyId id) {
    require_not_dispatching();
    const auto it = bodies_by_id.find(id);
    if (it == bodies_by_id.end()) {
      return false;
    }
    const BodyRecord record = it->second;
    remove_constraints_for_body(id);
    auto& body_interface = physics.GetBodyInterface();
    if (body_interface.IsAdded(record.jolt_id)) {
      body_interface.RemoveBody(record.jolt_id);
    }
    body_interface.DestroyBody(record.jolt_id);
    bodies_by_jolt.erase(record.jolt_id.GetIndexAndSequenceNumber());
    bodies_by_entity.erase(record.entity);
    bodies_by_id.erase(it);
    return true;
  }

  bool remove_entity(EntityId entity) {
    require_not_dispatching();
    const auto it = bodies_by_entity.find(entity);
    return it != bodies_by_entity.end() && remove_body(it->second);
  }

  Transform transform(BodyId id) const {
    const BodyRecord& record = require_body(id);
    JPH::RVec3 position;
    JPH::Quat rotation;
    physics.GetBodyInterface().GetPositionAndRotation(record.jolt_id, position, rotation);
    return Transform{from_rvec3(position), from_quat(rotation)};
  }

  void set_transform(BodyId id, const Transform& value) {
    require_not_dispatching();
    require_finite_vector(value.position, "body position");
    const BodyRecord& record = require_body(id);
    physics.GetBodyInterface().SetPositionAndRotation(
        record.jolt_id, to_rvec3(value.position), to_quat(normalized_rotation(value.rotation)),
        JPH::EActivation::Activate);
  }

  glm::vec3 linear_velocity(BodyId id) const {
    const BodyRecord& record = require_body(id);
    if (record.type == BodyType::Static) {
      return glm::vec3(0.0F);
    }
    return from_vec3(physics.GetBodyInterface().GetLinearVelocity(record.jolt_id));
  }

  void set_linear_velocity(BodyId id, const glm::vec3& velocity) {
    require_not_dispatching();
    require_finite_vector(velocity, "body linear velocity");
    const BodyRecord& record = require_body(id);
    if (record.type == BodyType::Static) {
      throw PhysicsError("static bodies cannot have a linear velocity");
    }
    physics.GetBodyInterface().SetLinearVelocity(record.jolt_id, to_vec3(velocity));
  }

  glm::vec3 angular_velocity(BodyId id) const {
    const BodyRecord& record = require_body(id);
    if (record.type == BodyType::Static) {
      return glm::vec3(0.0F);
    }
    return from_vec3(physics.GetBodyInterface().GetAngularVelocity(record.jolt_id));
  }

  void set_angular_velocity(BodyId id, const glm::vec3& velocity) {
    require_not_dispatching();
    require_finite_vector(velocity, "body angular velocity");
    const BodyRecord& record = require_body(id);
    if (record.type == BodyType::Static) {
      throw PhysicsError("static bodies cannot have an angular velocity");
    }
    physics.GetBodyInterface().SetAngularVelocity(record.jolt_id, to_vec3(velocity));
  }

  void add_force(BodyId id, const glm::vec3& force) {
    require_not_dispatching();
    require_finite_vector(force, "force");
    const BodyRecord& record = require_body(id);
    if (record.type != BodyType::Dynamic) {
      throw PhysicsError("forces can only be applied to dynamic bodies");
    }
    physics.GetBodyInterface().AddForce(record.jolt_id, to_vec3(force));
  }

  void add_impulse(BodyId id, const glm::vec3& impulse) {
    require_not_dispatching();
    require_finite_vector(impulse, "impulse");
    const BodyRecord& record = require_body(id);
    if (record.type != BodyType::Dynamic) {
      throw PhysicsError("impulses can only be applied to dynamic bodies");
    }
    physics.GetBodyInterface().AddImpulse(record.jolt_id, to_vec3(impulse));
  }

  void update_once() {
    if (dispatching_events) {
      throw PhysicsError("cannot recursively step a World from a contact callback");
    }
    const auto error = physics.Update(fixed_timestep, 1, &runtime->temp_allocator,
                                      &runtime->job_system);
    if (callback_exception) {
      auto exception = std::exchange(callback_exception, nullptr);
      pending_events.clear();
      std::rethrow_exception(exception);
    }
    if (error != JPH::EPhysicsUpdateError::None) {
      pending_events.clear();
      throw PhysicsError("Jolt physics update reported error flags " +
                         std::to_string(static_cast<std::uint32_t>(error)));
    }
    dispatch_events();
  }

  void step(float delta_seconds) {
    require_not_dispatching();
    if (!std::isfinite(delta_seconds) || delta_seconds < 0.0F) {
      throw PhysicsError("delta time must be finite and non-negative");
    }
    if (delta_seconds == 0.0F) {
      return;
    }
    accumulator += delta_seconds;
    while (accumulator >= fixed_timestep) {
      // Consume the fixed step before callbacks run so an exception cannot
      // cause the same simulation interval to be requested twice.
      accumulator -= fixed_timestep;
      update_once();
    }
  }

  void step_fixed(std::size_t steps) {
    require_not_dispatching();
    for (std::size_t i = 0; i < steps; ++i) {
      update_once();
    }
  }

  std::optional<RayHit> cast_ray(const Ray& ray) const {
    require_finite_vector(ray.origin, "ray origin");
    require_finite_vector(ray.direction, "ray direction");
    const float ray_length = glm::length(ray.direction);
    if (!std::isfinite(ray_length) || ray_length <= kEpsilon) {
      throw PhysicsError("ray direction must have a non-zero finite length");
    }

    const JPH::RRayCast jolt_ray(to_rvec3(ray.origin), to_vec3(ray.direction));
    JPH::RayCastResult hit;
    if (!physics.GetNarrowPhaseQuery().CastRay(jolt_ray, hit)) {
      return std::nullopt;
    }
    const auto external = bodies_by_jolt.find(hit.mBodyID.GetIndexAndSequenceNumber());
    if (external == bodies_by_jolt.end()) {
      return std::nullopt;
    }
    const BodyRecord& record = require_body(external->second);
    const glm::vec3 position = ray.origin + ray.direction * hit.mFraction;
    return RayHit{record.id, record.entity, position, hit.mFraction,
                  ray_length * hit.mFraction};
  }

  std::shared_ptr<JoltRuntime> runtime;
  JPH::BroadPhaseLayerInterfaceMask broad_phase;
  JPH::ObjectVsBroadPhaseLayerFilterMask object_vs_broad_phase;
  JPH::ObjectLayerPairFilterMask object_layer_pair_filter;
  JPH::PhysicsSystem physics;
  ContactListenerImpl contact_listener;
  std::map<JPH::SubShapeIDPair, ContactEvent> contact_cache;
  std::vector<ContactEvent> pending_events;
  ContactEventHandler contact_handler;
  std::exception_ptr callback_exception;
  bool dispatching_events{false};
  std::unordered_map<BodyId, BodyRecord> bodies_by_id;
  std::unordered_map<EntityId, BodyId> bodies_by_entity;
  std::unordered_map<std::uint32_t, BodyId> bodies_by_jolt;
  std::unordered_map<ConstraintId, ConstraintRecord> constraints_by_id;
  BodyId next_body_id{1};
  ConstraintId next_constraint_id{1};
  float accumulator{0.0F};
  float fixed_timestep{kFixedTimestep};
};

World::Impl::ConstraintRecord& World::Impl::require_constraint(ConstraintId id) {
  const auto found = constraints_by_id.find(id);
  if (found == constraints_by_id.end()) {
    throw PhysicsError("unknown or destroyed physics constraint");
  }
  return found->second;
}

const World::Impl::ConstraintRecord& World::Impl::require_constraint(ConstraintId id) const {
  const auto found = constraints_by_id.find(id);
  if (found == constraints_by_id.end()) {
    throw PhysicsError("unknown or destroyed physics constraint");
  }
  return found->second;
}

ConstraintId World::Impl::store_constraint(
    BodyId body1, BodyId body2, JPH::Ref<JPH::Constraint> constraint) {
  if (constraint.GetPtr() == nullptr) {
    throw PhysicsError("cannot store an empty physics constraint");
  }
  if (next_constraint_id == invalid_constraint) {
    throw PhysicsError("physics constraint ID space exhausted");
  }
  const ConstraintId id = next_constraint_id++;
  JPH::Constraint* const raw = constraint.GetPtr();
  physics.AddConstraint(raw);
  try {
    ConstraintRecord record;
    record.id = id;
    record.constraint = std::move(constraint);
    record.body1 = body1;
    record.body2 = body2;
    constraints_by_id.emplace(id, std::move(record));
  } catch (...) {
    physics.RemoveConstraint(raw);
    throw;
  }
  return id;
}

ConstraintId World::Impl::add_fixed_constraint(BodyId body1, BodyId body2, bool enabled) {
  require_not_dispatching();
  if (body1 == body2) {
    throw PhysicsError("a constraint requires two different bodies");
  }
  const BodyRecord& first = require_body(body1);
  const BodyRecord& second = require_body(body2);
  if (first.type != BodyType::Dynamic && second.type != BodyType::Dynamic) {
    throw PhysicsError("a constraint requires at least one dynamic body");
  }
  JPH::Body* const first_body = physics.GetBodyLockInterfaceNoLock().TryGetBody(first.jolt_id);
  JPH::Body* const second_body = physics.GetBodyLockInterfaceNoLock().TryGetBody(second.jolt_id);
  if (first_body == nullptr || second_body == nullptr) {
    throw PhysicsError("constraint body is no longer valid");
  }
  JPH::FixedConstraintSettings settings;
  settings.mSpace = JPH::EConstraintSpace::WorldSpace;
  settings.mAutoDetectPoint = true;
  settings.mEnabled = enabled;
  JPH::Ref<JPH::Constraint> constraint =
      new JPH::FixedConstraint(*first_body, *second_body, settings);
  return store_constraint(body1, body2, std::move(constraint));
}

ConstraintId World::Impl::add_point_constraint(BodyId body1, BodyId body2,
                                               const glm::vec3& point1,
                                               const glm::vec3& point2, bool enabled) {
  require_not_dispatching();
  require_finite_vector(point1, "constraint point1");
  require_finite_vector(point2, "constraint point2");
  if (body1 == body2) {
    throw PhysicsError("a constraint requires two different bodies");
  }
  const BodyRecord& first = require_body(body1);
  const BodyRecord& second = require_body(body2);
  if (first.type != BodyType::Dynamic && second.type != BodyType::Dynamic) {
    throw PhysicsError("a constraint requires at least one dynamic body");
  }
  JPH::Body* const first_body = physics.GetBodyLockInterfaceNoLock().TryGetBody(first.jolt_id);
  JPH::Body* const second_body = physics.GetBodyLockInterfaceNoLock().TryGetBody(second.jolt_id);
  if (first_body == nullptr || second_body == nullptr) {
    throw PhysicsError("constraint body is no longer valid");
  }
  JPH::PointConstraintSettings settings;
  settings.mSpace = JPH::EConstraintSpace::WorldSpace;
  settings.mPoint1 = to_rvec3(point1);
  settings.mPoint2 = to_rvec3(point2);
  settings.mEnabled = enabled;
  JPH::Ref<JPH::Constraint> constraint =
      new JPH::PointConstraint(*first_body, *second_body, settings);
  return store_constraint(body1, body2, std::move(constraint));
}

bool World::Impl::remove_constraint(ConstraintId id) {
  require_not_dispatching();
  const auto found = constraints_by_id.find(id);
  if (found == constraints_by_id.end()) {
    return false;
  }
  physics.RemoveConstraint(found->second.constraint.GetPtr());
  constraints_by_id.erase(found);
  return true;
}

void World::Impl::remove_constraints_for_body(BodyId body) {
  std::vector<ConstraintId> attached;
  for (const auto& [id, record] : constraints_by_id) {
    if (record.body1 == body || record.body2 == body) {
      attached.push_back(id);
    }
  }
  for (const ConstraintId id : attached) {
    (void)remove_constraint(id);
  }
}

void World::Impl::set_constraint_enabled(ConstraintId id, bool enabled) {
  require_not_dispatching();
  require_constraint(id).constraint->SetEnabled(enabled);
}

bool World::Impl::constraint_enabled(ConstraintId id) const {
  return require_constraint(id).constraint->GetEnabled();
}

ContactEvent World::Impl::make_contact_event(const JPH::Body& body1,
                                             const JPH::Body& body2,
                                             const JPH::ContactManifold& manifold,
                                             ContactEventType type) const {
  const BodyRecord& first = require_body(static_cast<BodyId>(body1.GetUserData()));
  const BodyRecord& second = require_body(static_cast<BodyId>(body2.GetUserData()));
  ContactEvent event;
  event.type = type;
  event.body1 = first.id;
  event.body2 = second.id;
  event.entity1 = first.entity;
  event.entity2 = second.entity;
  event.sensor1 = first.sensor;
  event.sensor2 = second.sensor;
  if (!manifold.mRelativeContactPointsOn1.empty()) {
    event.position = from_rvec3(manifold.GetWorldSpaceContactPointOn1(0));
  }
  event.normal = from_vec3(manifold.mWorldSpaceNormal);
  event.penetration_depth = manifold.mPenetrationDepth;
  if (!finite(event.position) || !finite(event.normal) ||
      !std::isfinite(event.penetration_depth)) {
    throw PhysicsError("Jolt returned non-finite contact event data");
  }
  return event;
}

void World::Impl::record_contact(const JPH::Body& body1, const JPH::Body& body2,
                                 const JPH::ContactManifold& manifold,
                                 ContactEventType type) {
  const JPH::SubShapeIDPair pair(body1.GetID(), manifold.mSubShapeID1, body2.GetID(),
                                 manifold.mSubShapeID2);
  ContactEvent event = make_contact_event(body1, body2, manifold, type);
  contact_cache.insert_or_assign(pair, event);
  pending_events.push_back(event);
}

void World::Impl::remove_contact(const JPH::SubShapeIDPair& pair) {
  const auto found = contact_cache.find(pair);
  if (found == contact_cache.end()) {
    return;
  }
  ContactEvent event = found->second;
  event.type = ContactEventType::Removed;
  pending_events.push_back(event);
  contact_cache.erase(found);
}

void World::Impl::capture_exception() noexcept {
  if (!callback_exception) {
    callback_exception = std::current_exception();
  }
}

void World::Impl::dispatch_events() {
  if (pending_events.empty()) {
    return;
  }
  if (!contact_handler) {
    pending_events.clear();
    return;
  }
  if (dispatching_events) {
    throw PhysicsError("reentrant contact event dispatch");
  }

  ContactEventHandler handler = contact_handler;
  std::vector<ContactEvent> events;
  events.swap(pending_events);
  dispatching_events = true;
  std::exception_ptr first_exception;
  try {
    for (const auto& event : events) {
      try {
        handler(event);
      } catch (...) {
        if (!first_exception) {
          first_exception = std::current_exception();
        }
      }
    }
  } catch (...) {
    dispatching_events = false;
    throw;
  }
  dispatching_events = false;
  if (first_exception) {
    std::rethrow_exception(first_exception);
  }
}

void World::Impl::ContactListenerImpl::OnContactAdded(
    const JPH::Body& body1, const JPH::Body& body2,
    const JPH::ContactManifold& manifold, JPH::ContactSettings&) noexcept {
  try {
    owner_.record_contact(body1, body2, manifold, ContactEventType::Added);
  } catch (...) {
    owner_.capture_exception();
  }
}

void World::Impl::ContactListenerImpl::OnContactPersisted(
    const JPH::Body& body1, const JPH::Body& body2,
    const JPH::ContactManifold& manifold, JPH::ContactSettings&) noexcept {
  try {
    owner_.record_contact(body1, body2, manifold, ContactEventType::Persisted);
  } catch (...) {
    owner_.capture_exception();
  }
}

void World::Impl::ContactListenerImpl::OnContactRemoved(
    const JPH::SubShapeIDPair& pair) noexcept {
  try {
    owner_.remove_contact(pair);
  } catch (...) {
    owner_.capture_exception();
  }
}

World::World() : World(glm::vec3(0.0F, -9.81F, 0.0F)) {}

World::World(const glm::vec3& gravity) : impl_(std::make_unique<Impl>(gravity)) {}

World::~World() = default;
World::World(World&&) noexcept = default;
World& World::operator=(World&&) noexcept = default;

BodyId World::add_body(const BodyDescription& description) {
  return impl_->add_body(description);
}

bool World::remove_body(BodyId body) {
  return impl_->remove_body(body);
}

bool World::remove_entity(EntityId entity) {
  return impl_->remove_entity(entity);
}

bool World::contains(BodyId body) const {
  return impl_ != nullptr && impl_->bodies_by_id.find(body) != impl_->bodies_by_id.end();
}

std::size_t World::body_count() const noexcept {
  return impl_ == nullptr ? 0U : impl_->bodies_by_id.size();
}

BodyId World::body_for_entity(EntityId entity) const noexcept {
  if (impl_ == nullptr) {
    return invalid_body;
  }
  const auto it = impl_->bodies_by_entity.find(entity);
  return it == impl_->bodies_by_entity.end() ? invalid_body : it->second;
}

EntityId World::entity_for_body(BodyId body) const noexcept {
  if (impl_ == nullptr) {
    return invalid_entity;
  }
  const auto it = impl_->bodies_by_id.find(body);
  return it == impl_->bodies_by_id.end() ? invalid_entity : it->second.entity;
}

ConstraintId World::add_fixed_constraint(BodyId body1, BodyId body2, bool enabled) {
  return impl_->add_fixed_constraint(body1, body2, enabled);
}

ConstraintId World::add_point_constraint(BodyId body1, BodyId body2,
                                         const glm::vec3& world_point, bool enabled) {
  return impl_->add_point_constraint(body1, body2, world_point, world_point, enabled);
}

ConstraintId World::add_point_constraint(BodyId body1, BodyId body2,
                                         const glm::vec3& point1, const glm::vec3& point2,
                                         bool enabled) {
  return impl_->add_point_constraint(body1, body2, point1, point2, enabled);
}

bool World::remove_constraint(ConstraintId constraint) {
  return impl_->remove_constraint(constraint);
}

bool World::contains_constraint(ConstraintId constraint) const {
  return impl_ != nullptr &&
         impl_->constraints_by_id.find(constraint) != impl_->constraints_by_id.end();
}

std::size_t World::constraint_count() const noexcept {
  return impl_ == nullptr ? 0U : impl_->constraints_by_id.size();
}

void World::set_constraint_enabled(ConstraintId constraint, bool enabled) {
  impl_->set_constraint_enabled(constraint, enabled);
}

bool World::constraint_enabled(ConstraintId constraint) const {
  return impl_->constraint_enabled(constraint);
}

Transform World::transform(BodyId body) const {
  return impl_->transform(body);
}

void World::set_transform(BodyId body, const Transform& value) {
  impl_->set_transform(body, value);
}

glm::vec3 World::linear_velocity(BodyId body) const {
  return impl_->linear_velocity(body);
}

void World::set_linear_velocity(BodyId body, const glm::vec3& velocity) {
  impl_->set_linear_velocity(body, velocity);
}

glm::vec3 World::angular_velocity(BodyId body) const {
  return impl_->angular_velocity(body);
}

void World::set_angular_velocity(BodyId body, const glm::vec3& velocity) {
  impl_->set_angular_velocity(body, velocity);
}

void World::add_force(BodyId body, const glm::vec3& force) {
  impl_->add_force(body, force);
}

void World::add_impulse(BodyId body, const glm::vec3& impulse) {
  impl_->add_impulse(body, impulse);
}

void World::set_gravity(const glm::vec3& value) {
  impl_->require_not_dispatching();
  require_finite_vector(value, "gravity");
  impl_->physics.SetGravity(to_vec3(value));
}

glm::vec3 World::gravity() const {
  return from_vec3(impl_->physics.GetGravity());
}

WorldState World::snapshot() const {
  if (impl_ == nullptr) {
    throw PhysicsError("cannot snapshot a moved-from physics world");
  }
  WorldState state;
  state.gravity = from_vec3(impl_->physics.GetGravity());
  state.accumulator = impl_->accumulator;
  for (const auto& [id, record] : impl_->bodies_by_id) {
    BodyState body;
    body.entity = record.entity;
    body.shape = record.shape;
    body.type = record.type;
    body.transform = impl_->transform(id);
    body.linear_velocity = impl_->linear_velocity(id);
    body.angular_velocity = impl_->angular_velocity(id);
    body.mass = record.mass;
    body.friction = record.friction;
    body.restitution = record.restitution;
    body.sensor = record.sensor;
    body.collision_group = record.collision_group;
    body.collision_mask = record.collision_mask;
    state.bodies.push_back(std::move(body));
  }
  std::sort(state.bodies.begin(), state.bodies.end(),
            [](const BodyState& first, const BodyState& second) {
              return first.entity < second.entity;
            });

  for (const auto& [id, record] : impl_->constraints_by_id) {
    (void)id;
    const auto& first = impl_->require_body(record.body1);
    const auto& second = impl_->require_body(record.body2);
    ConstraintState constraint;
    constraint.body1 = first.entity;
    constraint.body2 = second.entity;
    constraint.enabled = record.constraint->GetEnabled();
    if (record.constraint->GetSubType() == JPH::EConstraintSubType::Fixed) {
      constraint.kind = ConstraintKind::Fixed;
    } else if (record.constraint->GetSubType() == JPH::EConstraintSubType::Point) {
      constraint.kind = ConstraintKind::Point;
      const auto* point = dynamic_cast<const JPH::PointConstraint*>(record.constraint.GetPtr());
      const JPH::Body* first_body =
          impl_->physics.GetBodyLockInterfaceNoLock().TryGetBody(first.jolt_id);
      const JPH::Body* second_body =
          impl_->physics.GetBodyLockInterfaceNoLock().TryGetBody(second.jolt_id);
      if (point == nullptr || first_body == nullptr || second_body == nullptr) {
        throw PhysicsError("cannot snapshot an invalid point constraint");
      }
      constraint.point1 = from_rvec3(
          first_body->GetCenterOfMassTransform() * point->GetLocalSpacePoint1());
      constraint.point2 = from_rvec3(
          second_body->GetCenterOfMassTransform() * point->GetLocalSpacePoint2());
      constraint.shared_point = glm::length(constraint.point1 - constraint.point2) <= kEpsilon;
    } else {
      throw PhysicsError("cannot serialize an unsupported constraint type");
    }
    state.constraints.push_back(std::move(constraint));
  }
  std::sort(state.constraints.begin(), state.constraints.end(),
            [](const ConstraintState& first, const ConstraintState& second) {
              return std::tie(first.body1, first.body2, first.kind, first.enabled,
                              first.shared_point, first.point1.x, first.point1.y,
                              first.point1.z, first.point2.x, first.point2.y,
                              first.point2.z) <
                     std::tie(second.body1, second.body2, second.kind, second.enabled,
                              second.shared_point, second.point1.x, second.point1.y,
                              second.point1.z, second.point2.x, second.point2.y,
                              second.point2.z);
            });
  return state;
}

void World::restore(const WorldState& state) {
  if (impl_ == nullptr) {
    throw PhysicsError("cannot restore a moved-from physics world");
  }
  impl_->require_not_dispatching();
  if (!std::isfinite(state.accumulator) || state.accumulator < 0.0F) {
    throw PhysicsError("physics accumulator must be finite and non-negative");
  }

  auto replacement = std::make_unique<Impl>(state.gravity);
  replacement->contact_handler = impl_->contact_handler;
  std::unordered_map<EntityId, BodyId> body_ids;
  for (const BodyState& body : state.bodies) {
    BodyDescription description;
    description.entity = body.entity;
    description.shape = body.shape;
    description.type = body.type;
    description.position = body.transform.position;
    description.rotation = body.transform.rotation;
    description.linear_velocity = body.linear_velocity;
    require_finite_vector(body.angular_velocity, "body angular velocity");
    if (body.type == BodyType::Static && glm::length(body.angular_velocity) > kEpsilon) {
      throw PhysicsError("static bodies cannot have angular velocity");
    }
    description.mass = body.mass;
    description.friction = body.friction;
    description.restitution = body.restitution;
    description.sensor = body.sensor;
    description.collision_group = body.collision_group;
    description.collision_mask = body.collision_mask;
    const BodyId id = replacement->add_body(description);
    if (body.type != BodyType::Static) {
      replacement->set_angular_velocity(id, body.angular_velocity);
    }
    if (!body_ids.emplace(body.entity, id).second) {
      throw PhysicsError("duplicate entity in physics snapshot");
    }
  }
  for (const ConstraintState& constraint : state.constraints) {
    const auto first = body_ids.find(constraint.body1);
    const auto second = body_ids.find(constraint.body2);
    if (first == body_ids.end() || second == body_ids.end()) {
      throw PhysicsError("physics snapshot constraint references a missing body");
    }
    if (constraint.kind == ConstraintKind::Fixed) {
      replacement->add_fixed_constraint(first->second, second->second, constraint.enabled);
    } else if (constraint.kind == ConstraintKind::Point) {
      require_finite_vector(constraint.point1, "constraint point1");
      require_finite_vector(constraint.point2, "constraint point2");
      if (constraint.shared_point) {
        replacement->add_point_constraint(first->second, second->second, constraint.point1,
                                          constraint.point1, constraint.enabled);
      } else {
        replacement->add_point_constraint(first->second, second->second, constraint.point1,
                                          constraint.point2, constraint.enabled);
      }
    } else {
      throw PhysicsError("unknown physics constraint kind");
    }
  }
  replacement->accumulator = state.accumulator;
  impl_ = std::move(replacement);
}

void World::step(float delta_seconds) {
  impl_->step(delta_seconds);
}

void World::step_fixed(std::size_t steps) {
  impl_->step_fixed(steps);
}

float World::fixed_timestep() const noexcept {
  return impl_ == nullptr ? kFixedTimestep : impl_->fixed_timestep;
}

std::optional<RayHit> World::cast_ray(const Ray& ray) const {
  return impl_->cast_ray(ray);
}

void World::set_contact_event_handler(ContactEventHandler handler) {
  impl_->contact_handler = std::move(handler);
}

}  // namespace sakura::physics
