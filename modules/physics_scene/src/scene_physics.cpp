#include "sakura/physics_scene/scene_physics.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace sakura::physics {
namespace {

constexpr float kEpsilon = 1.0e-6F;

bool finite(const glm::vec3& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finite(const glm::quat& value) {
  return std::isfinite(value.w) && std::isfinite(value.x) && std::isfinite(value.y) &&
         std::isfinite(value.z);
}

glm::quat normalized_rotation(const glm::quat& value) {
  const float length = glm::length(value);
  if (!std::isfinite(length) || length <= kEpsilon) {
    throw PhysicsError("scene physics rotation must be finite and non-zero");
  }
  return glm::normalize(value);
}

BodyType body_type(scene::PhysicsBodyType type) {
  switch (type) {
    case scene::PhysicsBodyType::Static:
      return BodyType::Static;
    case scene::PhysicsBodyType::Dynamic:
      return BodyType::Dynamic;
    case scene::PhysicsBodyType::Kinematic:
      return BodyType::Kinematic;
  }
  throw PhysicsError("unknown Scene physics body type");
}

ShapeType shape_type(scene::PhysicsShapeType type) {
  switch (type) {
    case scene::PhysicsShapeType::Box:
      return ShapeType::Box;
    case scene::PhysicsShapeType::Sphere:
      return ShapeType::Sphere;
    case scene::PhysicsShapeType::Capsule:
      return ShapeType::Capsule;
  }
  throw PhysicsError("unknown Scene physics shape type");
}

Shape shape_for(const scene::PhysicsShape& value) {
  Shape result;
  result.type = shape_type(value.type);
  result.half_extents = value.half_extents;
  result.radius = value.radius;
  result.half_height = value.half_height;
  if (!finite(result.half_extents) || !std::isfinite(result.radius) ||
      !std::isfinite(result.half_height)) {
    throw PhysicsError("scene physics shape values must be finite");
  }
  switch (result.type) {
    case ShapeType::Box:
      if (result.half_extents.x <= 0.0F || result.half_extents.y <= 0.0F ||
          result.half_extents.z <= 0.0F) {
        throw PhysicsError("scene physics box half extents must be positive");
      }
      break;
    case ShapeType::Sphere:
      if (result.radius <= 0.0F) {
        throw PhysicsError("scene physics sphere radius must be positive");
      }
      break;
    case ShapeType::Capsule:
      if (result.radius <= 0.0F || result.half_height < 0.0F) {
        throw PhysicsError("scene physics capsule dimensions are invalid");
      }
      break;
  }
  return result;
}

void validate_body(const scene::RigidBodyComponent& body, const scene::Transform& transform) {
  (void)shape_for(body.shape);
  if (!finite(transform.position) || !finite(transform.rotation) ||
      !finite(body.linear_velocity) || !finite(body.angular_velocity) ||
      !std::isfinite(body.mass) || !std::isfinite(body.friction) ||
      !std::isfinite(body.restitution) || body.friction < 0.0F || body.restitution < 0.0F ||
      (body.type != scene::PhysicsBodyType::Static && body.mass <= 0.0F)) {
    throw PhysicsError("scene rigid body settings or transform are invalid");
  }
  if (body.type == scene::PhysicsBodyType::Static &&
      (glm::length(body.linear_velocity) > kEpsilon ||
       glm::length(body.angular_velocity) > kEpsilon)) {
    throw PhysicsError("static Scene bodies cannot have linear or angular velocity");
  }
  (void)normalized_rotation(transform.rotation);
}

BodyDescription description_for(const scene::RigidBodyComponent& body,
                                const scene::Transform& transform,
                                EntityId entity) {
  BodyDescription result;
  result.entity = entity;
  result.shape = shape_for(body.shape);
  result.type = body_type(body.type);
  result.position = transform.position;
  result.rotation = normalized_rotation(transform.rotation);
  result.linear_velocity = body.linear_velocity;
  result.mass = body.mass;
  result.friction = body.friction;
  result.restitution = body.restitution;
  result.sensor = body.sensor;
  result.collision_group = body.collision_group;
  result.collision_mask = body.collision_mask;
  return result;
}

bool same_body_settings(const scene::RigidBodyComponent& first,
                        const scene::RigidBodyComponent& second) {
  return first.shape == second.shape && first.type == second.type && first.mass == second.mass &&
         first.friction == second.friction && first.restitution == second.restitution &&
         first.sensor == second.sensor && first.collision_group == second.collision_group &&
         first.collision_mask == second.collision_mask;
}

scene::Transform normalized_transform(scene::Transform value) {
  value.rotation = normalized_rotation(value.rotation);
  return value;
}

bool same_pose(const scene::Transform& first, const scene::Transform& second) {
  return first.position == second.position && first.rotation == second.rotation;
}

bool same_constraint_structure(const scene::PhysicsConstraintComponent& first,
                               const scene::PhysicsConstraintComponent& second) {
  if (first.type != second.type || first.body1 != second.body1 || first.body2 != second.body2) {
    return false;
  }
  if (first.type == scene::PhysicsConstraintComponent::Type::Point) {
    return first.shared_point == second.shared_point && first.point1 == second.point1 &&
           first.point2 == second.point2;
  }
  return true;
}

struct BodyRequest {
  scene::Entity entity{scene::null_entity};
  EntityId entity_id{invalid_entity};
  scene::RigidBodyComponent body{};
  scene::Transform transform{};
};

struct ConstraintRequest {
  scene::Entity entity{scene::null_entity};
  scene::PhysicsConstraintComponent constraint{};
};

}  // namespace

class ScenePhysicsSync::Impl {
 public:
  explicit Impl(World& world) : world_(world) {}

  ~Impl() {
    try {
      clear();
    } catch (...) {
      // World destruction remains responsible for any objects left after an
      // exceptional mutation (for example, mutation from a contact callback).
    }
  }

  void update(scene::Scene& scene) {
    std::vector<BodyRequest> body_requests;
    std::vector<ConstraintRequest> constraint_requests;
    std::unordered_set<EntityId> current_bodies;
    std::unordered_set<std::uint64_t> current_constraints;

    // Take copies and validate the complete batch before mutating the World.
    for (const auto entity : scene.entities()) {
      if (scene.has_component<scene::RigidBodyComponent>(entity)) {
        if (!scene.has_component<scene::Transform>(entity)) {
          throw PhysicsError("scene rigid body entities require a Transform component");
        }
        BodyRequest request;
        request.entity = entity;
        request.entity_id = static_cast<EntityId>(entt::to_integral(entity));
        request.body = scene.get_component<scene::RigidBodyComponent>(entity);
        request.transform = scene.get_component<scene::Transform>(entity);
        validate_body(request.body, request.transform);
        body_requests.push_back(std::move(request));
        current_bodies.insert(body_requests.back().entity_id);
      }
      if (scene.has_component<scene::PhysicsConstraintComponent>(entity)) {
        ConstraintRequest request;
        request.entity = entity;
        request.constraint = scene.get_component<scene::PhysicsConstraintComponent>(entity);
        constraint_requests.push_back(std::move(request));
        current_constraints.insert(static_cast<std::uint64_t>(entt::to_integral(entity)));
      }
    }

    // Build lookups with stable request storage and validate every reference,
    // including references to entities without body components.
    std::unordered_map<EntityId, const BodyRequest*> bodies_by_entity;
    std::unordered_map<std::uint64_t, const ConstraintRequest*> constraints_by_entity;
    for (const auto& request : constraint_requests) {
      constraints_by_entity.emplace(static_cast<std::uint64_t>(entt::to_integral(request.entity)),
                                    &request);
    }
    std::unordered_map<EntityId, BodyType> body_types;
    for (const auto& request : body_requests) {
      bodies_by_entity.emplace(request.entity_id, &request);
      body_types.emplace(request.entity_id, body_type(request.body.type));
      const BodyId external = world_.body_for_entity(request.entity_id);
      if (external != invalid_body) {
        const auto binding = bodies_.find(request.entity_id);
        if (binding == bodies_.end() || binding->second.id != external) {
          throw PhysicsError("Scene entity ID is already owned by another physics body");
        }
      }
    }
    for (const auto& request : constraint_requests) {
      const auto& constraint = request.constraint;
      if (constraint.type != scene::PhysicsConstraintComponent::Type::Fixed &&
          constraint.type != scene::PhysicsConstraintComponent::Type::Point) {
        throw PhysicsError("unknown Scene physics constraint type");
      }
      if (constraint.body1 == scene::null_entity || constraint.body2 == scene::null_entity ||
          constraint.body1 == constraint.body2 ||
          (constraint.type == scene::PhysicsConstraintComponent::Type::Point &&
           (!finite(constraint.point1) || !finite(constraint.point2)))) {
        throw PhysicsError("scene physics constraint body references or points are invalid");
      }
      const auto first_id = static_cast<EntityId>(entt::to_integral(constraint.body1));
      const auto second_id = static_cast<EntityId>(entt::to_integral(constraint.body2));
      const auto first = bodies_by_entity.find(first_id);
      const auto second = bodies_by_entity.find(second_id);
      if (first == bodies_by_entity.end() || second == bodies_by_entity.end()) {
        throw PhysicsError("scene physics constraint references a missing rigid body");
      }
      if (body_types.at(first_id) != BodyType::Dynamic &&
          body_types.at(second_id) != BodyType::Dynamic) {
        throw PhysicsError("a constraint requires at least one dynamic body");
      }
    }

    std::unordered_set<EntityId> replace_bodies;
    for (const auto& request : body_requests) {
      const auto binding = bodies_.find(request.entity_id);
      if (binding == bodies_.end() || !world_.contains(binding->second.id) ||
          !same_body_settings(binding->second.component, request.body)) {
        replace_bodies.insert(request.entity_id);
      }
    }

    const auto fixed_pose_changed = [&](const ConstraintRequest& request) {
      if (request.constraint.type != scene::PhysicsConstraintComponent::Type::Fixed) {
        return false;
      }
      const auto first_id = static_cast<EntityId>(entt::to_integral(request.constraint.body1));
      const auto second_id = static_cast<EntityId>(entt::to_integral(request.constraint.body2));
      const auto first_request = bodies_by_entity.find(first_id);
      const auto second_request = bodies_by_entity.find(second_id);
      if (first_request == bodies_by_entity.end() || second_request == bodies_by_entity.end()) {
        return true;
      }
      const auto first_binding = bodies_.find(first_id);
      const auto second_binding = bodies_.find(second_id);
      if (first_binding == bodies_.end() || second_binding == bodies_.end()) {
        return true;
      }
      return !same_pose(first_binding->second.transform,
                        normalized_transform(first_request->second->transform)) ||
             !same_pose(second_binding->second.transform,
                        normalized_transform(second_request->second->transform));
    };

    std::unordered_set<std::uint64_t> replace_constraints;
    for (const auto& [entity, binding] : constraints_) {
      const auto request_it = constraints_by_entity.find(entity);
      if (request_it == constraints_by_entity.end()) {
        replace_constraints.insert(entity);
        continue;
      }
      const auto& request = *request_it->second;
      const auto first_body = bodies_.find(
          static_cast<EntityId>(entt::to_integral(request.constraint.body1)));
      const auto second_body = bodies_.find(
          static_cast<EntityId>(entt::to_integral(request.constraint.body2)));
      if (!world_.contains_constraint(binding.id) ||
          replace_bodies.contains(static_cast<EntityId>(entt::to_integral(
              request.constraint.body1))) ||
          replace_bodies.contains(static_cast<EntityId>(entt::to_integral(
              request.constraint.body2))) ||
          first_body == bodies_.end() || second_body == bodies_.end() ||
          first_body->second.id != binding.body1 || second_body->second.id != binding.body2 ||
          fixed_pose_changed(request) ||
          !same_constraint_structure(binding.component, request.constraint)) {
        replace_constraints.insert(entity);
      }
    }
    for (auto it = constraints_.begin(); it != constraints_.end();) {
      if (replace_constraints.contains(it->first) ||
          !current_constraints.contains(it->first)) {
        (void)world_.remove_constraint(it->second.id);
        it = constraints_.erase(it);
      } else {
        ++it;
      }
    }
    for (auto it = bodies_.begin(); it != bodies_.end();) {
      if (!current_bodies.contains(it->first)) {
        (void)world_.remove_body(it->second.id);
        it = bodies_.erase(it);
      } else {
        ++it;
      }
    }
    for (const auto entity : replace_bodies) {
      const auto binding = bodies_.find(entity);
      if (binding != bodies_.end()) {
        (void)world_.remove_body(binding->second.id);
        bodies_.erase(binding);
      }
    }

    for (const auto& request : body_requests) {
      BodyId id = invalid_body;
      const auto existing = bodies_.find(request.entity_id);
      if (existing == bodies_.end()) {
        const BodyDescription description =
            description_for(request.body, request.transform, request.entity_id);
        id = world_.add_body(description);
        if (request.body.type != scene::PhysicsBodyType::Static) {
          world_.set_angular_velocity(id, request.body.angular_velocity);
        }
        bodies_.emplace(request.entity_id,
                        BodyBinding{id, request.body, normalized_transform(request.transform)});
      } else {
        id = existing->second.id;
        world_.set_transform(id, Transform{request.transform.position,
                                           normalized_rotation(request.transform.rotation)});
        if (request.body.type != scene::PhysicsBodyType::Static) {
          world_.set_linear_velocity(id, request.body.linear_velocity);
          world_.set_angular_velocity(id, request.body.angular_velocity);
        }
        existing->second.component = request.body;
        existing->second.transform = normalized_transform(request.transform);
      }
    }

    for (const auto& request : constraint_requests) {
      const auto entity = static_cast<std::uint64_t>(entt::to_integral(request.entity));
      const auto existing = constraints_.find(entity);
      if (existing != constraints_.end()) {
        world_.set_constraint_enabled(existing->second.id, request.constraint.enabled);
        existing->second.component = request.constraint;
        continue;
      }
      const BodyId first = bodies_.at(
          static_cast<EntityId>(entt::to_integral(request.constraint.body1))).id;
      const BodyId second = bodies_.at(
          static_cast<EntityId>(entt::to_integral(request.constraint.body2))).id;
      ConstraintId id = invalid_constraint;
      if (request.constraint.type == scene::PhysicsConstraintComponent::Type::Fixed) {
        id = world_.add_fixed_constraint(first, second, request.constraint.enabled);
      } else if (request.constraint.shared_point) {
        id = world_.add_point_constraint(first, second, request.constraint.point1,
                                         request.constraint.enabled);
      } else {
        id = world_.add_point_constraint(first, second, request.constraint.point1,
                                         request.constraint.point2, request.constraint.enabled);
      }
      constraints_.emplace(entity, ConstraintBinding{id, request.constraint, first, second});
    }
  }

  void write_back(scene::Scene& scene) {
    struct WriteBackRequest {
      scene::Entity entity{scene::null_entity};
      BodyId body{invalid_body};
      Transform transform{};
      glm::vec3 linear_velocity{0.0F};
      glm::vec3 angular_velocity{0.0F};
    };

    std::vector<WriteBackRequest> requests;
    requests.reserve(bodies_.size());
    std::unordered_set<EntityId> written;
    for (const auto entity : scene.entities()) {
      const auto entity_id = static_cast<EntityId>(entt::to_integral(entity));
      const auto binding = bodies_.find(entity_id);
      if (binding == bodies_.end()) {
        continue;
      }
      if (!scene.has_component<scene::RigidBodyComponent>(entity) ||
          !scene.has_component<scene::Transform>(entity)) {
        throw PhysicsError("bound Scene entity is no longer valid for physics write-back");
      }
      if (!world_.contains(binding->second.id)) {
        throw PhysicsError("bound physics body was removed outside the Scene bridge");
      }
      WriteBackRequest request;
      request.entity = entity;
      request.body = binding->second.id;
      request.transform = world_.transform(request.body);
      request.linear_velocity = world_.linear_velocity(request.body);
      request.angular_velocity = world_.angular_velocity(request.body);
      requests.push_back(request);
      written.insert(entity_id);
    }
    if (written.size() != bodies_.size()) {
      throw PhysicsError("a bound Scene physics entity was removed");
    }

    // All bindings and runtime bodies were validated before the first write.
    for (const auto& request : requests) {
      auto& binding = bodies_.at(static_cast<EntityId>(entt::to_integral(request.entity)));
      auto& scene_transform = scene.get_component<scene::Transform>(request.entity);
      scene_transform.position = request.transform.position;
      scene_transform.rotation = request.transform.rotation;
      binding.transform.position = request.transform.position;
      binding.transform.rotation = request.transform.rotation;
      auto& body = scene.get_component<scene::RigidBodyComponent>(request.entity);
      body.linear_velocity = request.linear_velocity;
      body.angular_velocity = request.angular_velocity;
    }
  }

  void clear() {
    for (const auto& [entity, binding] : constraints_) {
      (void)entity;
      (void)world_.remove_constraint(binding.id);
    }
    constraints_.clear();
    for (const auto& [entity, binding] : bodies_) {
      (void)entity;
      (void)world_.remove_body(binding.id);
    }
    bodies_.clear();
  }

  std::size_t body_count() const noexcept { return bodies_.size(); }
  std::size_t constraint_count() const noexcept { return constraints_.size(); }

 private:
  struct BodyBinding {
    BodyId id{invalid_body};
    scene::RigidBodyComponent component{};
    scene::Transform transform{};
  };
  struct ConstraintBinding {
    ConstraintId id{invalid_constraint};
    scene::PhysicsConstraintComponent component{};
    BodyId body1{invalid_body};
    BodyId body2{invalid_body};
  };

  World& world_;
  std::unordered_map<EntityId, BodyBinding> bodies_;
  std::unordered_map<std::uint64_t, ConstraintBinding> constraints_;
};

ScenePhysicsSync::ScenePhysicsSync(World& world) : impl_(std::make_unique<Impl>(world)) {}
ScenePhysicsSync::~ScenePhysicsSync() = default;

void ScenePhysicsSync::update(scene::Scene& scene) { impl_->update(scene); }
void ScenePhysicsSync::write_back(scene::Scene& scene) { impl_->write_back(scene); }
void ScenePhysicsSync::clear() { impl_->clear(); }
std::size_t ScenePhysicsSync::body_count() const noexcept { return impl_->body_count(); }
std::size_t ScenePhysicsSync::constraint_count() const noexcept {
  return impl_->constraint_count();
}

}  // namespace sakura::physics
