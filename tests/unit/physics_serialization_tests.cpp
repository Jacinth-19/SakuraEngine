#include "sakura/physics/physics.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "test_framework.hpp"

namespace {

using sakura::physics::BodyDescription;
using sakura::physics::BodyState;
using sakura::physics::BodyType;
using sakura::physics::ConstraintKind;
using sakura::physics::ConstraintState;
using sakura::physics::PhysicsError;
using sakura::physics::Shape;
using sakura::physics::World;
using sakura::physics::WorldState;

bool near(float actual, float expected, float tolerance = 0.0002F) {
  return std::abs(actual - expected) <= tolerance;
}

bool near_vec(const glm::vec3& actual, const glm::vec3& expected,
              float tolerance = 0.0002F) {
  return near(actual.x, expected.x, tolerance) && near(actual.y, expected.y, tolerance) &&
         near(actual.z, expected.z, tolerance);
}

template <typename Function>
bool physics_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const PhysicsError&) {
    return true;
  }
  return false;
}

const BodyState& require_body_state(const WorldState& state,
                                    sakura::physics::EntityId entity) {
  const auto found = std::find_if(state.bodies.begin(), state.bodies.end(),
                                  [&](const BodyState& body) { return body.entity == entity; });
  if (found == state.bodies.end()) {
    throw std::runtime_error("missing body state");
  }
  return *found;
}

const ConstraintState& require_constraint_state(const WorldState& state,
                                                ConstraintKind kind,
                                                sakura::physics::EntityId first,
                                                sakura::physics::EntityId second) {
  const auto found = std::find_if(state.constraints.begin(), state.constraints.end(),
                                  [&](const ConstraintState& constraint) {
                                    return constraint.kind == kind &&
                                           constraint.body1 == first &&
                                           constraint.body2 == second;
                                  });
  if (found == state.constraints.end()) {
    throw std::runtime_error("missing constraint state");
  }
  return *found;
}

BodyDescription make_body(sakura::physics::EntityId entity, const Shape& shape,
                          const glm::vec3& position, const glm::vec3& velocity) {
  BodyDescription result;
  result.entity = entity;
  result.shape = shape;
  result.position = position;
  result.linear_velocity = velocity;
  result.collision_mask = 0;
  return result;
}

void json_round_trip_preserves_simulated_state() {
  World world(glm::vec3(0.0F));
  auto first = make_body(1, Shape::sphere(0.5F), glm::vec3(0.0F), glm::vec3(1.0F, 0.0F, 0.0F));
  first.mass = 2.0F;
  first.friction = 0.7F;
  first.restitution = 0.1F;
  const auto first_id = world.add_body(first);
  auto second = make_body(2, Shape::sphere(0.5F), glm::vec3(2.0F, 0.0F, 0.0F),
                          glm::vec3(-1.0F, 0.0F, 0.0F));
  second.mass = 3.0F;
  const auto second_id = world.add_body(second);
  (void)world.add_fixed_constraint(first_id, second_id);

  auto third = make_body(3, Shape::sphere(0.5F), glm::vec3(0.0F, 3.0F, 0.0F),
                         glm::vec3(0.0F, 1.0F, 0.0F));
  const auto third_id = world.add_body(third);
  auto fourth = make_body(4, Shape::sphere(0.5F), glm::vec3(2.0F, 3.0F, 0.0F),
                          glm::vec3(0.0F, -1.0F, 0.0F));
  const auto fourth_id = world.add_body(fourth);
  (void)world.add_point_constraint(third_id, fourth_id, glm::vec3(1.0F, 3.0F, 0.0F));

  auto floor = make_body(5, Shape::box(glm::vec3(2.0F, 0.5F, 2.0F)),
                         glm::vec3(0.0F, -2.0F, 0.0F), glm::vec3(0.0F));
  floor.type = BodyType::Static;
  (void)world.add_body(floor);

  world.step_fixed(10);
  world.step(0.5F * world.fixed_timestep());
  const WorldState before = world.snapshot();
  SAKURA_CHECK(before.bodies.size() == 5U);
  SAKURA_CHECK(before.constraints.size() == 2U);
  SAKURA_CHECK(before.accumulator > 0.0F);

  const std::string serialized = world.to_json();
  World restored = World::from_json(serialized);
  SAKURA_CHECK(restored.body_count() == world.body_count());
  SAKURA_CHECK(restored.constraint_count() == world.constraint_count());
  SAKURA_CHECK(near_vec(restored.gravity(), world.gravity()));
  SAKURA_CHECK(restored.body_for_entity(1) != sakura::physics::invalid_body);

  const WorldState after = restored.snapshot();
  SAKURA_CHECK(near(after.accumulator, before.accumulator));
  for (const BodyState& expected : before.bodies) {
    const BodyState& actual = require_body_state(after, expected.entity);
    SAKURA_CHECK(actual.type == expected.type);
    SAKURA_CHECK(actual.shape.type == expected.shape.type);
    SAKURA_CHECK(near_vec(actual.transform.position, expected.transform.position));
    SAKURA_CHECK(near_vec(actual.linear_velocity, expected.linear_velocity));
    SAKURA_CHECK(near_vec(actual.angular_velocity, expected.angular_velocity));
    SAKURA_CHECK(near(actual.mass, expected.mass));
    SAKURA_CHECK(near(actual.friction, expected.friction));
    SAKURA_CHECK(near(actual.restitution, expected.restitution));
    SAKURA_CHECK(actual.collision_group == expected.collision_group);
    SAKURA_CHECK(actual.collision_mask == expected.collision_mask);
  }
  const ConstraintState& expected_point =
      require_constraint_state(before, ConstraintKind::Point, 3, 4);
  const ConstraintState& actual_point =
      require_constraint_state(after, ConstraintKind::Point, 3, 4);
  SAKURA_CHECK(near_vec(actual_point.point1, expected_point.point1));
  SAKURA_CHECK(near_vec(actual_point.point2, expected_point.point2));
  SAKURA_CHECK(actual_point.enabled == expected_point.enabled);

  world.step_fixed(20);
  restored.step_fixed(20);
  for (const BodyState& expected : before.bodies) {
    const auto original_id = world.body_for_entity(expected.entity);
    const auto restored_id = restored.body_for_entity(expected.entity);
    SAKURA_CHECK(near_vec(world.transform(original_id).position,
                          restored.transform(restored_id).position, 0.001F));
  }
}

void restore_rejects_invalid_state_without_mutation() {
  World world(glm::vec3(0.0F, -2.0F, 0.0F));
  const auto id = world.add_body(make_body(10, Shape::sphere(0.5F), glm::vec3(1.0F, 2.0F, 3.0F),
                                           glm::vec3(0.0F)));
  const WorldState before = world.snapshot();
  WorldState invalid = before;
  invalid.bodies.front().mass = -1.0F;
  SAKURA_CHECK(physics_error_from([&] { world.restore(invalid); }));
  SAKURA_CHECK(world.body_count() == 1U);
  SAKURA_CHECK(world.contains(id));
  SAKURA_CHECK(near_vec(world.transform(id).position, before.bodies.front().transform.position));

  WorldState missing_body = before;
  missing_body.constraints.push_back(ConstraintState{});
  missing_body.constraints.back().body1 = 10;
  missing_body.constraints.back().body2 = 999;
  SAKURA_CHECK(physics_error_from([&] { world.restore(missing_body); }));
  SAKURA_CHECK(world.constraint_count() == 0U);

  SAKURA_CHECK(physics_error_from([] { (void)World::from_json("not json"); }));
  SAKURA_CHECK(physics_error_from([] {
    (void)World::from_json(R"({"format":"sakura.physics","version":999})");
  }));
  std::string unknown_field = world.to_json();
  const std::string gravity_key = "\"gravity\"";
  const auto position = unknown_field.find(gravity_key);
  SAKURA_CHECK(position != std::string::npos);
  unknown_field.replace(position, gravity_key.size(), "\"unknown\"");
  SAKURA_CHECK(physics_error_from([&] { (void)World::from_json(unknown_field); }));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("physics JSON round trip preserves simulated state",
                            json_round_trip_preserves_simulated_state, failures);
  sakura::testing::run_test("physics restore rejects invalid state without mutation",
                            restore_rejects_invalid_state_without_mutation, failures);
  return failures == 0 ? 0 : 1;
}
