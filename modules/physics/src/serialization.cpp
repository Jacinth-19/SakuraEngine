#include "sakura/physics/physics.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <initializer_list>
#include <limits>
#include <string>
#include <utility>

namespace sakura::physics {
namespace {

using Json = nlohmann::json;
constexpr const char* physics_format = "sakura.physics";

void require_object(const Json& value, const char* context) {
  if (!value.is_object()) {
    throw PhysicsError(std::string(context) + " must be a JSON object");
  }
}

void require_array(const Json& value, const char* context) {
  if (!value.is_array()) {
    throw PhysicsError(std::string(context) + " must be a JSON array");
  }
}

void reject_unknown_fields(const Json& object,
                           std::initializer_list<const char*> allowed,
                           const char* context) {
  for (auto it = object.begin(); it != object.end(); ++it) {
    bool known = false;
    for (const char* field : allowed) {
      if (it.key() == field) {
        known = true;
        break;
      }
    }
    if (!known) {
      throw PhysicsError(std::string("unknown ") + context + " field '" + it.key() + "'");
    }
  }
}

float parse_float(const Json& value, const char* field) {
  if (!value.is_number()) {
    throw PhysicsError(std::string(field) + " must contain a number");
  }
  const float result = value.get<float>();
  if (!std::isfinite(result)) {
    throw PhysicsError(std::string(field) + " must be finite");
  }
  return result;
}

bool parse_bool(const Json& value, const char* field) {
  if (!value.is_boolean()) {
    throw PhysicsError(std::string(field) + " must be a boolean");
  }
  return value.get<bool>();
}

std::string parse_string(const Json& value, const char* field) {
  if (!value.is_string()) {
    throw PhysicsError(std::string(field) + " must be a string");
  }
  return value.get<std::string>();
}

std::uint64_t parse_u64(const Json& value, const char* field) {
  if (!value.is_number_integer() && !value.is_number_unsigned()) {
    throw PhysicsError(std::string(field) + " must be a non-negative integer");
  }
  if (value.is_number_unsigned()) {
    return value.get<std::uint64_t>();
  }
  const auto signed_value = value.get<std::int64_t>();
  if (signed_value < 0) {
    throw PhysicsError(std::string(field) + " must be a non-negative integer");
  }
  return static_cast<std::uint64_t>(signed_value);
}

std::uint32_t parse_u32(const Json& value, const char* field) {
  const std::uint64_t result = parse_u64(value, field);
  if (result > std::numeric_limits<std::uint32_t>::max()) {
    throw PhysicsError(std::string(field) + " exceeds the 32-bit range");
  }
  return static_cast<std::uint32_t>(result);
}

glm::vec3 parse_vec3(const Json& value, const char* field) {
  require_array(value, field);
  if (value.size() != 3U) {
    throw PhysicsError(std::string(field) + " must have three elements");
  }
  return {parse_float(value.at(0), field), parse_float(value.at(1), field),
          parse_float(value.at(2), field)};
}

glm::quat parse_quaternion(const Json& value) {
  require_array(value, "physics transform.rotation");
  if (value.size() != 4U) {
    throw PhysicsError("physics transform.rotation must have four elements");
  }
  // JSON uses x, y, z, w; GLM's constructor uses w, x, y, z.
  return {parse_float(value.at(3), "physics transform.rotation"),
          parse_float(value.at(0), "physics transform.rotation"),
          parse_float(value.at(1), "physics transform.rotation"),
          parse_float(value.at(2), "physics transform.rotation")};
}

Json vec3_to_json(const glm::vec3& value) {
  return Json::array({value.x, value.y, value.z});
}

Json quaternion_to_json(const glm::quat& value) {
  return Json::array({value.x, value.y, value.z, value.w});
}

Transform parse_transform(const Json& value) {
  require_object(value, "physics body transform");
  reject_unknown_fields(value, {"position", "rotation"}, "physics body transform");
  Transform result;
  result.position = parse_vec3(value.at("position"), "physics body position");
  result.rotation = parse_quaternion(value.at("rotation"));
  return result;
}

Json transform_to_json(const Transform& value) {
  return {{"position", vec3_to_json(value.position)},
          {"rotation", quaternion_to_json(value.rotation)}};
}

const char* body_type_to_string(BodyType type) {
  switch (type) {
    case BodyType::Static:
      return "static";
    case BodyType::Dynamic:
      return "dynamic";
    case BodyType::Kinematic:
      return "kinematic";
  }
  throw PhysicsError("unknown body type in physics snapshot");
}

BodyType parse_body_type(const Json& value) {
  const std::string type = parse_string(value, "physics body.type");
  if (type == "static") {
    return BodyType::Static;
  }
  if (type == "dynamic") {
    return BodyType::Dynamic;
  }
  if (type == "kinematic") {
    return BodyType::Kinematic;
  }
  throw PhysicsError("unknown physics body type '" + type + "'");
}

const char* shape_type_to_string(ShapeType type) {
  switch (type) {
    case ShapeType::Box:
      return "box";
    case ShapeType::Sphere:
      return "sphere";
    case ShapeType::Capsule:
      return "capsule";
  }
  throw PhysicsError("unknown shape type in physics snapshot");
}

Json shape_to_json(const Shape& shape) {
  return {{"type", shape_type_to_string(shape.type)},
          {"half_extents", vec3_to_json(shape.half_extents)},
          {"radius", shape.radius},
          {"half_height", shape.half_height}};
}

Shape parse_shape(const Json& value) {
  require_object(value, "physics body shape");
  reject_unknown_fields(value, {"type", "half_extents", "radius", "half_height"},
                        "physics body shape");
  const std::string type = parse_string(value.at("type"), "physics shape.type");
  Shape result;
  if (type == "box") {
    result.type = ShapeType::Box;
  } else if (type == "sphere") {
    result.type = ShapeType::Sphere;
  } else if (type == "capsule") {
    result.type = ShapeType::Capsule;
  } else {
    throw PhysicsError("unknown physics shape type '" + type + "'");
  }
  result.half_extents =
      parse_vec3(value.at("half_extents"), "physics shape.half_extents");
  result.radius = parse_float(value.at("radius"), "physics shape.radius");
  result.half_height = parse_float(value.at("half_height"), "physics shape.half_height");
  return result;
}

Json body_to_json(const BodyState& body) {
  return {{"entity", body.entity},
          {"shape", shape_to_json(body.shape)},
          {"type", body_type_to_string(body.type)},
          {"transform", transform_to_json(body.transform)},
          {"linear_velocity", vec3_to_json(body.linear_velocity)},
          {"angular_velocity", vec3_to_json(body.angular_velocity)},
          {"mass", body.mass},
          {"friction", body.friction},
          {"restitution", body.restitution},
          {"sensor", body.sensor},
          {"collision_group", body.collision_group},
          {"collision_mask", body.collision_mask}};
}

BodyState parse_body(const Json& value) {
  require_object(value, "physics body");
  reject_unknown_fields(value,
                        {"entity", "shape", "type", "transform", "linear_velocity",
                         "angular_velocity", "mass", "friction", "restitution", "sensor",
                         "collision_group", "collision_mask"},
                        "physics body");
  BodyState result;
  result.entity = parse_u64(value.at("entity"), "physics body.entity");
  result.shape = parse_shape(value.at("shape"));
  result.type = parse_body_type(value.at("type"));
  result.transform = parse_transform(value.at("transform"));
  result.linear_velocity =
      parse_vec3(value.at("linear_velocity"), "physics body.linear_velocity");
  result.angular_velocity =
      parse_vec3(value.at("angular_velocity"), "physics body.angular_velocity");
  result.mass = parse_float(value.at("mass"), "physics body.mass");
  result.friction = parse_float(value.at("friction"), "physics body.friction");
  result.restitution = parse_float(value.at("restitution"), "physics body.restitution");
  result.sensor = parse_bool(value.at("sensor"), "physics body.sensor");
  result.collision_group =
      parse_u32(value.at("collision_group"), "physics body.collision_group");
  result.collision_mask =
      parse_u32(value.at("collision_mask"), "physics body.collision_mask");
  return result;
}

const char* constraint_kind_to_string(ConstraintKind kind) {
  switch (kind) {
    case ConstraintKind::Fixed:
      return "fixed";
    case ConstraintKind::Point:
      return "point";
  }
  throw PhysicsError("unknown constraint kind in physics snapshot");
}

Json constraint_to_json(const ConstraintState& constraint) {
  Json result = {{"type", constraint_kind_to_string(constraint.kind)},
                 {"body1", constraint.body1},
                 {"body2", constraint.body2},
                 {"enabled", constraint.enabled}};
  if (constraint.kind == ConstraintKind::Point) {
    result["shared_point"] = constraint.shared_point;
    result["point1"] = vec3_to_json(constraint.point1);
    result["point2"] = vec3_to_json(constraint.point2);
  }
  return result;
}

ConstraintState parse_constraint(const Json& value) {
  require_object(value, "physics constraint");
  const std::string type = parse_string(value.at("type"), "physics constraint.type");
  ConstraintState result;
  if (type == "fixed") {
    result.kind = ConstraintKind::Fixed;
    reject_unknown_fields(value, {"type", "body1", "body2", "enabled"},
                          "physics fixed constraint");
  } else if (type == "point") {
    result.kind = ConstraintKind::Point;
    reject_unknown_fields(value,
                          {"type", "body1", "body2", "enabled", "shared_point", "point1",
                           "point2"},
                          "physics point constraint");
  } else {
    throw PhysicsError("unknown physics constraint type '" + type + "'");
  }
  result.body1 = parse_u64(value.at("body1"), "physics constraint.body1");
  result.body2 = parse_u64(value.at("body2"), "physics constraint.body2");
  result.enabled = parse_bool(value.at("enabled"), "physics constraint.enabled");
  if (result.kind == ConstraintKind::Point) {
    result.shared_point =
        parse_bool(value.at("shared_point"), "physics constraint.shared_point");
    result.point1 = parse_vec3(value.at("point1"), "physics constraint.point1");
    result.point2 = parse_vec3(value.at("point2"), "physics constraint.point2");
  }
  return result;
}

Json state_to_json(const WorldState& state) {
  Json bodies = Json::array();
  for (const BodyState& body : state.bodies) {
    bodies.push_back(body_to_json(body));
  }
  Json constraints = Json::array();
  for (const ConstraintState& constraint : state.constraints) {
    constraints.push_back(constraint_to_json(constraint));
  }
  return {{"format", physics_format},
          {"version", World::serialization_version},
          {"gravity", vec3_to_json(state.gravity)},
          {"accumulator", state.accumulator},
          {"bodies", std::move(bodies)},
          {"constraints", std::move(constraints)}};
}

WorldState parse_state(const Json& root) {
  require_object(root, "physics world");
  reject_unknown_fields(root, {"format", "version", "gravity", "accumulator", "bodies",
                               "constraints"},
                        "physics world");
  if (parse_string(root.at("format"), "physics format") != physics_format) {
    throw PhysicsError("physics format must be 'sakura.physics'");
  }
  if (parse_u64(root.at("version"), "physics version") != World::serialization_version) {
    throw PhysicsError("unsupported physics serialization version");
  }
  WorldState result;
  result.gravity = parse_vec3(root.at("gravity"), "physics gravity");
  result.accumulator = parse_float(root.at("accumulator"), "physics accumulator");
  if (result.accumulator < 0.0F) {
    throw PhysicsError("physics accumulator must be non-negative");
  }
  require_array(root.at("bodies"), "physics bodies");
  require_array(root.at("constraints"), "physics constraints");
  for (const auto& body : root.at("bodies")) {
    result.bodies.push_back(parse_body(body));
  }
  for (const auto& constraint : root.at("constraints")) {
    result.constraints.push_back(parse_constraint(constraint));
  }
  return result;
}

}  // namespace

std::string World::to_json() const {
  return state_to_json(snapshot()).dump(2);
}

World World::from_json(const std::string& serialized) {
  try {
    const WorldState state = parse_state(Json::parse(serialized));
    World world(state.gravity);
    world.restore(state);
    return world;
  } catch (const PhysicsError&) {
    throw;
  } catch (const std::exception& error) {
    throw PhysicsError("invalid physics JSON: " + std::string(error.what()));
  }
}

}  // namespace sakura::physics
