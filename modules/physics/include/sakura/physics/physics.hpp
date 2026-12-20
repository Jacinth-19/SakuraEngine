#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <limits>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace sakura::physics {

using EntityId = std::uint64_t;
using BodyId = std::uint64_t;
using ConstraintId = std::uint64_t;
inline constexpr BodyId invalid_body = 0;
inline constexpr ConstraintId invalid_constraint = 0;
inline constexpr EntityId invalid_entity = std::numeric_limits<EntityId>::max();

enum class BodyType {
  Static,
  Dynamic,
  Kinematic,
};

enum class ShapeType {
  Box,
  Sphere,
  Capsule,
};

// Dimensions use the same convention as Jolt: box half extents and capsule
// radius/half height of the cylindrical section. All dimensions are in metres.
struct Shape {
  ShapeType type{ShapeType::Box};
  glm::vec3 half_extents{0.5F};
  float radius{0.5F};
  float half_height{0.5F};

  static Shape box(const glm::vec3& half_extents);
  static Shape sphere(float radius);
  static Shape capsule(float radius, float half_height);
};

struct BodyDescription {
  EntityId entity{invalid_entity};
  Shape shape{};
  BodyType type{BodyType::Dynamic};
  glm::vec3 position{0.0F};
  // GLM quaternion constructor order is w, x, y, z.
  glm::quat rotation{1.0F, 0.0F, 0.0F, 0.0F};
  glm::vec3 linear_velocity{0.0F};
  float mass{1.0F};
  float friction{0.5F};
  float restitution{0.0F};
  bool sensor{false};
  // Jolt's layer filter uses a group and a reciprocal mask. The defaults
  // collide with every other body in the default group.
  std::uint32_t collision_group{1};
  std::uint32_t collision_mask{0xFFFFFFFFU};
};

struct Transform {
  glm::vec3 position{0.0F};
  glm::quat rotation{1.0F, 0.0F, 0.0F, 0.0F};
};

// Portable physics state uses entity IDs rather than runtime BodyId values.
// BodyState contains both persistent settings and the current simulated pose.
struct BodyState {
  EntityId entity{invalid_entity};
  Shape shape{};
  BodyType type{BodyType::Dynamic};
  Transform transform{};
  glm::vec3 linear_velocity{0.0F};
  glm::vec3 angular_velocity{0.0F};
  float mass{1.0F};
  float friction{0.5F};
  float restitution{0.0F};
  bool sensor{false};
  std::uint32_t collision_group{1};
  std::uint32_t collision_mask{0xFFFFFFFFU};
};

enum class ConstraintKind {
  Fixed,
  Point,
};

// Point anchors are current world-space positions. They are reconstructed
// against the saved body transforms during restore. Fixed constraints ignore
// the point fields and preserve the saved relative pose.
struct ConstraintState {
  ConstraintKind kind{ConstraintKind::Fixed};
  EntityId body1{invalid_entity};
  EntityId body2{invalid_entity};
  bool enabled{true};
  bool shared_point{true};
  glm::vec3 point1{0.0F};
  glm::vec3 point2{0.0F};
};

struct WorldState {
  glm::vec3 gravity{0.0F, -9.81F, 0.0F};
  // Fractional fixed-step time is preserved; contact queues and runtime IDs are not.
  float accumulator{0.0F};
  std::vector<BodyState> bodies;
  std::vector<ConstraintState> constraints;
};

// The direction is a displacement, not a normalized vector. Its length is the
// maximum ray distance, which makes distance limits explicit at the call site.
struct Ray {
  glm::vec3 origin{0.0F};
  glm::vec3 direction{0.0F, 0.0F, -1.0F};
};

struct RayHit {
  BodyId body{invalid_body};
  EntityId entity{invalid_entity};
  glm::vec3 position{0.0F};
  float fraction{0.0F};
  float distance{0.0F};
};

enum class ContactEventType {
  Added,
  Persisted,
  Removed,
};

// Body 1/body 2 preserve Jolt's manifold ordering. Sensor flags identify each
// side independently. Removed events reuse the last known contact geometry;
// they do not claim to contain a new manifold.
struct ContactEvent {
  ContactEventType type{ContactEventType::Added};
  BodyId body1{invalid_body};
  BodyId body2{invalid_body};
  EntityId entity1{invalid_entity};
  EntityId entity2{invalid_entity};
  bool sensor1{false};
  bool sensor2{false};
  glm::vec3 position{0.0F};
  glm::vec3 normal{0.0F, 0.0F, 1.0F};
  float penetration_depth{0.0F};

  bool involves_sensor() const noexcept { return sensor1 || sensor2; }
};

using ContactEventHandler = std::function<void(const ContactEvent&)>;

class PhysicsError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class World {
 public:
  World();
  explicit World(const glm::vec3& gravity);
  ~World();

  World(World&&) noexcept;
  World& operator=(World&&) noexcept;
  World(const World&) = delete;
  World& operator=(const World&) = delete;

  BodyId add_body(const BodyDescription& description);
  bool remove_body(BodyId body);
  bool remove_entity(EntityId entity);
  bool contains(BodyId body) const;
  std::size_t body_count() const noexcept;

  BodyId body_for_entity(EntityId entity) const noexcept;
  EntityId entity_for_body(BodyId body) const noexcept;

  // Fixed constraints weld the bodies' current relative pose. Point constraints
  // keep two explicit world-space attachment points coincident. At least one
  // connected body must be dynamic. Constraints do not disable body collisions.
  ConstraintId add_fixed_constraint(BodyId body1, BodyId body2, bool enabled = true);
  ConstraintId add_point_constraint(BodyId body1, BodyId body2,
                                    const glm::vec3& world_point, bool enabled = true);
  ConstraintId add_point_constraint(BodyId body1, BodyId body2,
                                    const glm::vec3& point1, const glm::vec3& point2,
                                    bool enabled = true);
  bool remove_constraint(ConstraintId constraint);
  bool contains_constraint(ConstraintId constraint) const;
  std::size_t constraint_count() const noexcept;
  void set_constraint_enabled(ConstraintId constraint, bool enabled);
  bool constraint_enabled(ConstraintId constraint) const;

  Transform transform(BodyId body) const;
  void set_transform(BodyId body, const Transform& transform);
  glm::vec3 linear_velocity(BodyId body) const;
  void set_linear_velocity(BodyId body, const glm::vec3& velocity);
  glm::vec3 angular_velocity(BodyId body) const;
  void set_angular_velocity(BodyId body, const glm::vec3& velocity);
  void add_force(BodyId body, const glm::vec3& force);
  void add_impulse(BodyId body, const glm::vec3& impulse);

  void set_gravity(const glm::vec3& gravity);
  glm::vec3 gravity() const;

  // Version 1 JSON serialization preserves portable body/constraint state.
  // Restore is transactional: invalid input leaves this world unchanged.
  static constexpr std::uint32_t serialization_version = 1;
  WorldState snapshot() const;
  void restore(const WorldState& state);
  std::string to_json() const;
  static World from_json(const std::string& serialized);

  // Advances by a fixed 1/60 second step. The accumulator preserves leftover
  // time between calls. A step never runs with a zero or negative dt.
  void step(float delta_seconds);
  void step_fixed(std::size_t steps = 1);
  float fixed_timestep() const noexcept;

  std::optional<RayHit> cast_ray(const Ray& ray) const;

  // Contact callbacks are queued by Jolt and delivered after each simulation
  // update. An empty handler disables delivery. Callbacks must not mutate or
  // recursively step the same World; defer such commands until the callback
  // returns. Handler exceptions are rethrown after all queued events are tried.
  void set_contact_event_handler(ContactEventHandler handler);

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace sakura::physics
