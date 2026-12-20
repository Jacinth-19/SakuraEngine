#include "sakura/physics/physics.hpp"

#include <algorithm>
#include <cmath>
#include <future>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "test_framework.hpp"

namespace {

using sakura::physics::BodyDescription;
using sakura::physics::BodyId;
using sakura::physics::BodyType;
using sakura::physics::ContactEvent;
using sakura::physics::ContactEventType;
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

void fixed_constraints_and_validation() {
  World world(glm::vec3(0.0F));
  auto first = body(400, Shape::sphere(0.5F));
  first.collision_mask = 0;
  const auto first_id = world.add_body(first);
  auto second = body(401, Shape::sphere(0.5F));
  second.position = glm::vec3(2.0F, 0.0F, 0.0F);
  second.collision_mask = 0;
  const auto second_id = world.add_body(second);

  const auto constraint = world.add_fixed_constraint(first_id, second_id);
  SAKURA_CHECK(constraint != sakura::physics::invalid_constraint);
  SAKURA_CHECK(world.contains_constraint(constraint));
  SAKURA_CHECK(world.constraint_count() == 1U);
  SAKURA_CHECK(world.constraint_enabled(constraint));
  SAKURA_CHECK(physics_error_from([&] { (void)world.add_fixed_constraint(first_id, first_id); }));
  SAKURA_CHECK(physics_error_from([&] {
    (void)world.add_fixed_constraint(sakura::physics::invalid_body, second_id);
  }));
  SAKURA_CHECK(world.constraint_count() == 1U);

  world.set_linear_velocity(first_id, glm::vec3(1.0F, 0.0F, 0.0F));
  world.step_fixed(60);
  const auto first_transform = world.transform(first_id);
  const auto second_transform = world.transform(second_id);
  SAKURA_CHECK(second_transform.position.x > 0.1F);
  SAKURA_CHECK(near((first_transform.position - second_transform.position).x, -2.0F, 0.3F));
  SAKURA_CHECK(near((first_transform.position - second_transform.position).y, 0.0F, 0.3F));
  SAKURA_CHECK(near((first_transform.position - second_transform.position).z, 0.0F, 0.3F));

  world.set_constraint_enabled(constraint, false);
  SAKURA_CHECK(!world.constraint_enabled(constraint));
  world.set_linear_velocity(first_id, glm::vec3(1.0F, 0.0F, 0.0F));
  world.set_linear_velocity(second_id, glm::vec3(-1.0F, 0.0F, 0.0F));
  world.step_fixed(30);
  const auto separated = world.transform(first_id).position -
                         world.transform(second_id).position;
  SAKURA_CHECK(std::abs(separated.x + 2.0F) > 0.1F);
  SAKURA_CHECK(world.remove_constraint(constraint));
  SAKURA_CHECK(!world.contains_constraint(constraint));
  SAKURA_CHECK(world.constraint_count() == 0U);
  SAKURA_CHECK(!world.remove_constraint(constraint));
  SAKURA_CHECK(physics_error_from([&] { world.set_constraint_enabled(constraint, true); }));

  auto static_first = body(402, Shape::sphere(0.5F));
  static_first.type = BodyType::Static;
  const auto static_first_id = world.add_body(static_first);
  auto static_second = body(403, Shape::sphere(0.5F));
  static_second.type = BodyType::Static;
  const auto static_second_id = world.add_body(static_second);
  SAKURA_CHECK(physics_error_from([&] {
    (void)world.add_fixed_constraint(static_first_id, static_second_id);
  }));
  SAKURA_CHECK(physics_error_from([&] {
    (void)world.add_point_constraint(static_first_id, static_second_id, glm::vec3(0.0F));
  }));
}

void point_constraints_and_body_cleanup() {
  World world(glm::vec3(0.0F));
  auto first = body(410, Shape::sphere(0.5F));
  first.collision_mask = 0;
  const auto first_id = world.add_body(first);
  auto second = body(411, Shape::sphere(0.5F));
  second.position = glm::vec3(2.0F, 0.0F, 0.0F);
  second.collision_mask = 0;
  const auto second_id = world.add_body(second);
  const auto constraint = world.add_point_constraint(
      first_id, second_id, glm::vec3(1.0F, 0.0F, 0.0F),
      glm::vec3(1.0F, 0.0F, 0.0F));
  SAKURA_CHECK(world.contains_constraint(constraint));
  SAKURA_CHECK(physics_error_from([&] {
    (void)world.add_point_constraint(first_id, second_id,
                                     glm::vec3(std::numeric_limits<float>::quiet_NaN()));
  }));

  world.set_linear_velocity(first_id, glm::vec3(1.0F, 0.0F, 0.0F));
  world.step_fixed(60);
  const auto first_transform = world.transform(first_id);
  const auto second_transform = world.transform(second_id);
  const glm::vec3 first_anchor = first_transform.position +
                                 first_transform.rotation * glm::vec3(1.0F, 0.0F, 0.0F);
  const glm::vec3 second_anchor = second_transform.position +
                                  second_transform.rotation * glm::vec3(-1.0F, 0.0F, 0.0F);
  SAKURA_CHECK(glm::length(first_anchor - second_anchor) < 0.3F);

  SAKURA_CHECK(world.remove_constraint(constraint));
  const auto one_point = world.add_point_constraint(first_id, second_id, glm::vec3(1.0F, 0.0F, 0.0F));
  SAKURA_CHECK(world.contains_constraint(one_point));
  SAKURA_CHECK(world.remove_body(first_id));
  SAKURA_CHECK(!world.contains_constraint(one_point));
  SAKURA_CHECK(world.constraint_count() == 0U);
  world.step_fixed(1);

  {
    World scoped(glm::vec3(0.0F));
    auto scoped_first = body(420, Shape::sphere(0.5F));
    const auto scoped_first_id = scoped.add_body(scoped_first);
    auto scoped_second = body(421, Shape::sphere(0.5F));
    scoped_second.position = glm::vec3(2.0F, 0.0F, 0.0F);
    const auto scoped_second_id = scoped.add_body(scoped_second);
    (void)scoped.add_fixed_constraint(scoped_first_id, scoped_second_id);
  }
}

void contact_and_sensor_events() {
  World sensor_world(glm::vec3(0.0F));
  auto area = body(200, Shape::box(glm::vec3(2.0F)));
  area.type = BodyType::Static;
  area.sensor = true;
  const auto area_id = sensor_world.add_body(area);
  auto ball = body(201, Shape::sphere(0.5F));
  const auto ball_id = sensor_world.add_body(ball);

  std::vector<ContactEvent> events;
  sensor_world.set_contact_event_handler([&](const ContactEvent& event) {
    events.push_back(event);
  });
  sensor_world.step_fixed(1);
  SAKURA_CHECK(!events.empty());
  const ContactEvent added = events.front();
  SAKURA_CHECK(added.type == ContactEventType::Added);
  SAKURA_CHECK((added.body1 == area_id && added.body2 == ball_id) ||
               (added.body1 == ball_id && added.body2 == area_id));
  SAKURA_CHECK((added.entity1 == 200 && added.entity2 == 201) ||
               (added.entity1 == 201 && added.entity2 == 200));
  SAKURA_CHECK(added.involves_sensor());
  SAKURA_CHECK((added.body1 == area_id && added.sensor1) ||
               (added.body2 == area_id && added.sensor2));
  SAKURA_CHECK(std::isfinite(added.position.x) && std::isfinite(added.normal.y) &&
               std::isfinite(added.penetration_depth));

  sensor_world.step_fixed(1);
  SAKURA_CHECK(std::any_of(events.begin(), events.end(), [](const ContactEvent& event) {
    return event.type == ContactEventType::Persisted;
  }));

  Transform moved;
  moved.position = glm::vec3(10.0F, 0.0F, 0.0F);
  sensor_world.set_transform(ball_id, moved);
  sensor_world.step_fixed(1);
  const auto removed = std::find_if(events.begin(), events.end(), [](const ContactEvent& event) {
    return event.type == ContactEventType::Removed;
  });
  SAKURA_CHECK(removed != events.end());
  SAKURA_CHECK(removed->involves_sensor());
  SAKURA_CHECK(removed->body1 == added.body1 && removed->body2 == added.body2);
  SAKURA_CHECK(removed->entity1 == added.entity1 && removed->entity2 == added.entity2);

  World solid_world(glm::vec3(0.0F));
  auto floor = body(210, Shape::box(glm::vec3(2.0F)));
  floor.type = BodyType::Static;
  const auto floor_id = solid_world.add_body(floor);
  auto solid_ball = body(211, Shape::sphere(0.5F));
  solid_ball.position = glm::vec3(2.25F, 0.0F, 0.0F);
  const auto solid_ball_id = solid_world.add_body(solid_ball);
  std::vector<ContactEvent> solid_events;
  solid_world.set_contact_event_handler([&](const ContactEvent& event) {
    solid_events.push_back(event);
  });
  solid_world.step_fixed(1);
  SAKURA_CHECK(!solid_events.empty());
  SAKURA_CHECK(solid_events.front().type == ContactEventType::Added);
  SAKURA_CHECK(!solid_events.front().involves_sensor());
  SAKURA_CHECK((solid_events.front().body1 == floor_id &&
                solid_events.front().body2 == solid_ball_id) ||
               (solid_events.front().body1 == solid_ball_id &&
                solid_events.front().body2 == floor_id));

  World filtered_world(glm::vec3(0.0F));
  auto filtered_floor = body(220, Shape::box(glm::vec3(2.0F)));
  filtered_floor.type = BodyType::Static;
  filtered_floor.collision_mask = 0;
  (void)filtered_world.add_body(filtered_floor);
  auto filtered_ball = body(221, Shape::sphere(0.5F));
  (void)filtered_world.add_body(filtered_ball);
  std::size_t filtered_events = 0;
  filtered_world.set_contact_event_handler([&](const ContactEvent&) { ++filtered_events; });
  filtered_world.step_fixed(3);
  SAKURA_CHECK(filtered_events == 0U);
}

void contact_removal_survives_body_removal() {
  World world(glm::vec3(0.0F));
  auto area = body(250, Shape::box(glm::vec3(2.0F)));
  area.type = BodyType::Static;
  area.sensor = true;
  (void)world.add_body(area);
  auto ball = body(251, Shape::sphere(0.5F));
  const auto ball_id = world.add_body(ball);
  std::vector<ContactEvent> events;
  world.set_contact_event_handler([&](const ContactEvent& event) { events.push_back(event); });
  world.step_fixed(1);
  SAKURA_CHECK(!events.empty());
  SAKURA_CHECK(world.remove_body(ball_id));
  world.step_fixed(1);
  SAKURA_CHECK(std::any_of(events.begin(), events.end(), [&](const ContactEvent& event) {
    return event.type == ContactEventType::Removed &&
           (event.body1 == ball_id || event.body2 == ball_id);
  }));
}

void contact_handler_errors_are_contained() {
  World world(glm::vec3(0.0F));
  auto area = body(300, Shape::box(glm::vec3(2.0F)));
  area.type = BodyType::Static;
  area.sensor = true;
  (void)world.add_body(area);
  auto ball = body(301, Shape::sphere(0.5F));
  (void)world.add_body(ball);

  std::size_t calls = 0;
  world.set_contact_event_handler([&](const ContactEvent&) {
    ++calls;
    throw std::runtime_error("contact callback failure");
  });
  bool callback_threw = false;
  try {
    world.step_fixed(1);
  } catch (const std::runtime_error& error) {
    callback_threw = std::string(error.what()) == "contact callback failure";
  }
  SAKURA_CHECK(callback_threw);
  SAKURA_CHECK(calls > 0U);
  world.set_contact_event_handler({});
  world.step_fixed(1);

  World reentrant_world(glm::vec3(0.0F));
  auto reentrant_area = body(310, Shape::box(glm::vec3(2.0F)));
  reentrant_area.type = BodyType::Static;
  reentrant_area.sensor = true;
  (void)reentrant_world.add_body(reentrant_area);
  auto reentrant_ball = body(311, Shape::sphere(0.5F));
  const auto reentrant_ball_id = reentrant_world.add_body(reentrant_ball);
  reentrant_world.set_contact_event_handler([&](const ContactEvent&) {
    reentrant_world.step_fixed(1);
  });
  SAKURA_CHECK(physics_error_from([&] { reentrant_world.step_fixed(1); }));
  reentrant_world.set_contact_event_handler({});
  reentrant_world.step_fixed(1);

  reentrant_world.set_contact_event_handler([&](const ContactEvent&) {
    reentrant_world.remove_body(reentrant_ball_id);
  });
  SAKURA_CHECK(physics_error_from([&] { reentrant_world.step_fixed(1); }));
  reentrant_world.set_contact_event_handler({});
  SAKURA_CHECK(reentrant_world.contains(reentrant_ball_id));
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
  sakura::testing::run_test("physics fixed constraints and validation",
                            fixed_constraints_and_validation, failures);
  sakura::testing::run_test("physics point constraints and body cleanup",
                            point_constraints_and_body_cleanup, failures);
  sakura::testing::run_test("physics contact and sensor events", contact_and_sensor_events, failures);
  sakura::testing::run_test("physics contact removal survives body removal",
                            contact_removal_survives_body_removal, failures);
  sakura::testing::run_test("physics contact handler errors are contained",
                            contact_handler_errors_are_contained, failures);
  sakura::testing::run_test("physics concurrent world lifetimes", concurrent_world_lifetimes, failures);
  return failures == 0 ? 0 : 1;
}
