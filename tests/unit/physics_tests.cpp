#include "sakura/physics/physics.hpp"

#include <cmath>
#include <future>
#include <string>
#include <vector>

#include "test_framework.hpp"

namespace {

using sakura::physics::BodyDescription;
using sakura::physics::BodyId;
using sakura::physics::BodyType;
using sakura::physics::PhysicsError;
using sakura::physics::Ray;
using sakura::physics::Shape;
using sakura::physics::Transform;
using sakura::physics::World;

bool near(float actual, float expected, float tolerance = 0.05F) {
  return std::abs(actual - expected) <= tolerance;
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

BodyDescription body(sakura::physics::EntityId entity, const Shape& shape) {
  BodyDescription result;
  result.entity = entity;
  result.shape = shape;
  return result;
}

void body_lifecycle_and_validation() {
  World world(glm::vec3(0.0F));
  const auto first = world.add_body(body(0, Shape::sphere(0.5F)));
  const auto second = world.add_body(body(42, Shape::box(glm::vec3(1.0F))));
  SAKURA_CHECK(first != sakura::physics::invalid_body);
  SAKURA_CHECK(second != first);
  SAKURA_CHECK(world.body_count() == 2U);
  SAKURA_CHECK(world.contains(first));
  SAKURA_CHECK(world.body_for_entity(0) == first);
  SAKURA_CHECK(world.entity_for_body(first) == 0);
  SAKURA_CHECK(world.body_for_entity(42) == second);
  SAKURA_CHECK(physics_error_from([&] { (void)world.add_body(body(0, Shape::sphere(1.0F))); }));

  auto invalid = body(99, Shape::sphere(0.0F));
  SAKURA_CHECK(physics_error_from([&] { (void)world.add_body(invalid); }));
  invalid = body(99, Shape::sphere(1.0F));
  invalid.rotation = glm::quat(0.0F, 0.0F, 0.0F, 0.0F);
  SAKURA_CHECK(physics_error_from([&] { (void)world.add_body(invalid); }));
  SAKURA_CHECK(world.body_count() == 2U);

  SAKURA_CHECK(world.remove_entity(0));
  SAKURA_CHECK(!world.contains(first));
  SAKURA_CHECK(world.body_for_entity(0) == sakura::physics::invalid_body);
  SAKURA_CHECK(!world.remove_body(first));
  SAKURA_CHECK(world.remove_body(second));
  SAKURA_CHECK(world.body_count() == 0U);
  SAKURA_CHECK(physics_error_from([&] { (void)world.transform(first); }));
}

void gravity_and_fixed_stepping() {
  World world(glm::vec3(0.0F, -10.0F, 0.0F));
  auto description = body(1, Shape::sphere(0.5F));
  description.position = glm::vec3(0.0F, 10.0F, 0.0F);
  description.mass = 2.0F;
  const auto falling = world.add_body(description);
  world.step_fixed(30);
  const auto transform = world.transform(falling);
  SAKURA_CHECK(transform.position.y < 10.0F);
  SAKURA_CHECK(transform.position.y > 0.0F);
  SAKURA_CHECK(world.linear_velocity(falling).y < -1.0F);

  World accumulator_world(glm::vec3(0.0F));
  auto moving = body(2, Shape::sphere(0.5F));
  moving.linear_velocity = glm::vec3(1.0F, 0.0F, 0.0F);
  const auto moving_body = accumulator_world.add_body(moving);
  accumulator_world.step(1.0F / 120.0F);
  const float before = accumulator_world.transform(moving_body).position.x;
  SAKURA_CHECK(near(before, 0.0F, 0.0001F));
  accumulator_world.step(1.0F / 120.0F);
  SAKURA_CHECK(accumulator_world.transform(moving_body).position.x > 0.0F);
  SAKURA_CHECK(physics_error_from([&] { accumulator_world.step(-1.0F); }));
}

void raycast_and_transforms() {
  World world(glm::vec3(0.0F));
  auto floor = body(10, Shape::box(glm::vec3(1.0F)));
  floor.type = BodyType::Static;
  const auto floor_body = world.add_body(floor);
  const auto hit = world.cast_ray(Ray{glm::vec3(0.0F, 0.0F, 5.0F),
                                      glm::vec3(0.0F, 0.0F, -10.0F)});
  SAKURA_CHECK(hit.has_value());
  SAKURA_CHECK(hit->body == floor_body);
  SAKURA_CHECK(hit->entity == 10);
  SAKURA_CHECK(near(hit->position.z, 1.0F, 0.001F));
  SAKURA_CHECK(near(hit->fraction, 0.4F, 0.001F));
  SAKURA_CHECK(near(hit->distance, 4.0F, 0.001F));
  SAKURA_CHECK(!world.cast_ray(Ray{glm::vec3(0.0F, 0.0F, 5.0F),
                                   glm::vec3(0.0F, 0.0F, 10.0F)}));
  SAKURA_CHECK(physics_error_from(
      [&] { (void)world.cast_ray(Ray{glm::vec3(0.0F), glm::vec3(0.0F)}); }));

  Transform transform;
  transform.position = glm::vec3(2.0F, 3.0F, 4.0F);
  transform.rotation = glm::angleAxis(0.5F, glm::vec3(0.0F, 1.0F, 0.0F));
  world.set_transform(floor_body, transform);
  const auto restored = world.transform(floor_body);
  SAKURA_CHECK(near(restored.position.x, 2.0F));
  SAKURA_CHECK(near(restored.position.y, 3.0F));
  SAKURA_CHECK(near(restored.position.z, 4.0F));
  SAKURA_CHECK(near(restored.rotation.w, transform.rotation.w, 0.001F));
}

void collision_and_collision_masks() {
  World world(glm::vec3(0.0F, -9.81F, 0.0F));
  auto floor = body(20, Shape::box(glm::vec3(5.0F, 0.5F, 5.0F)));
  floor.type = BodyType::Static;
  floor.position = glm::vec3(0.0F, 0.0F, 0.0F);
  (void)world.add_body(floor);
  auto ball = body(21, Shape::sphere(0.5F));
  ball.position = glm::vec3(0.0F, 5.0F, 0.0F);
  const auto ball_body = world.add_body(ball);
  world.step_fixed(180);
  const float resting_height = world.transform(ball_body).position.y;
  SAKURA_CHECK(resting_height > 0.5F);
  SAKURA_CHECK(resting_height < 2.0F);

  World filtered(glm::vec3(0.0F, -9.81F, 0.0F));
  auto filtered_floor = body(30, Shape::box(glm::vec3(5.0F, 0.5F, 5.0F)));
  filtered_floor.type = BodyType::Static;
  filtered_floor.collision_mask = 0;
  (void)filtered.add_body(filtered_floor);
  auto filtered_ball = body(31, Shape::sphere(0.5F));
  filtered_ball.position = glm::vec3(0.0F, 5.0F, 0.0F);
  const auto filtered_ball_body = filtered.add_body(filtered_ball);
  filtered.step_fixed(120);
  SAKURA_CHECK(filtered.transform(filtered_ball_body).position.y < 0.0F);
}

void concurrent_world_lifetimes() {
  std::vector<std::future<void>> jobs;
  for (int worker = 0; worker < 4; ++worker) {
    jobs.push_back(std::async(std::launch::async, [] {
      for (int iteration = 0; iteration < 5; ++iteration) {
        World world(glm::vec3(0.0F, -1.0F, 0.0F));
        const auto id = world.add_body(body(1000, Shape::sphere(0.5F)));
        world.step_fixed(2);
        SAKURA_CHECK(world.contains(id));
      }
    }));
  }
  for (auto& job : jobs) {
    job.get();
  }
}

void shapes_forces_and_multiple_worlds() {
  World first(glm::vec3(0.0F));
  auto dynamic = body(40, Shape::capsule(0.25F, 0.5F));
  dynamic.mass = 3.0F;
  const auto dynamic_body = first.add_body(dynamic);
  first.add_impulse(dynamic_body, glm::vec3(1.0F, 0.0F, 0.0F));
  SAKURA_CHECK(first.linear_velocity(dynamic_body).x > 0.0F);
  first.add_force(dynamic_body, glm::vec3(0.0F, 2.0F, 0.0F));

  auto kinematic = body(41, Shape::sphere(0.5F));
  kinematic.type = BodyType::Kinematic;
  const auto kinematic_body = first.add_body(kinematic);
  first.set_linear_velocity(kinematic_body, glm::vec3(1.0F, 2.0F, 3.0F));
  SAKURA_CHECK(near(first.linear_velocity(kinematic_body).z, 3.0F));

  auto static_body = body(42, Shape::box(glm::vec3(1.0F)));
  static_body.type = BodyType::Static;
  const auto static_id = first.add_body(static_body);
  SAKURA_CHECK(physics_error_from([&] { first.set_linear_velocity(static_id, glm::vec3(1.0F)); }));
  SAKURA_CHECK(physics_error_from([&] { first.add_force(static_id, glm::vec3(1.0F)); }));
  SAKURA_CHECK(physics_error_from([&] { first.add_impulse(static_id, glm::vec3(1.0F)); }));

  {
    World second(glm::vec3(0.0F, -1.0F, 0.0F));
    SAKURA_CHECK(near(second.gravity().y, -1.0F));
    (void)second.add_body(body(50, Shape::sphere(1.0F)));
    SAKURA_CHECK(second.body_count() == 1U);
  }
  SAKURA_CHECK(first.body_count() == 3U);
  first.set_gravity(glm::vec3(0.0F, -2.0F, 0.0F));
  SAKURA_CHECK(near(first.gravity().y, -2.0F));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("physics body lifecycle and validation", body_lifecycle_and_validation, failures);
  sakura::testing::run_test("physics gravity and fixed stepping", gravity_and_fixed_stepping, failures);
  sakura::testing::run_test("physics raycast and transforms", raycast_and_transforms, failures);
  sakura::testing::run_test("physics collision and masks", collision_and_collision_masks, failures);
  sakura::testing::run_test("physics shapes forces and multiple worlds", shapes_forces_and_multiple_worlds, failures);
  sakura::testing::run_test("physics concurrent world lifetimes", concurrent_world_lifetimes, failures);
  return failures == 0 ? 0 : 1;
}
