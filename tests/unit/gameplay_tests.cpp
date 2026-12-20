#include "sakura/gameplay/movement.hpp"

#include <cmath>
#include <limits>
#include <utility>

#include <glm/gtc/quaternion.hpp>

#include "test_framework.hpp"

namespace {

using sakura::core::Input;
using sakura::gameplay::GameplayError;
using sakura::gameplay::MovementSettings;
using sakura::gameplay::MovementSystem;
using sakura::scene::Entity;
using sakura::scene::Scene;
using sakura::scene::Transform;

bool near(float actual, float expected, float tolerance = 0.0002F) {
  return std::abs(actual - expected) <= tolerance;
}

template <typename Function>
bool gameplay_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const GameplayError&) {
    return true;
  }
  return false;
}

MovementSettings test_settings() {
  MovementSettings settings;
  settings.speed = 2.0F;
  settings.forward = 1;
  settings.backward = 2;
  settings.left = 3;
  settings.right = 4;
  settings.up = 5;
  settings.down = 6;
  return settings;
}

void world_movement_and_delta_clamping() {
  Scene scene("Movement");
  const Entity entity = scene.create_entity("Player");
  scene.add_component<Transform>(entity);
  MovementSystem system(0.1F);
  system.set(entt::to_integral(entity), test_settings());
  Input input;
  input.set_key_state(1, true);
  input.set_key_state(4, true);
  input.set_key_state(5, true);

  // One second is clamped to 0.1 seconds; diagonal X/Z/Y motion is normalized.
  SAKURA_CHECK(system.update(1.0F, scene, input) == 1U);
  const auto& position = scene.get_component<Transform>(entity).position;
  const float expected = 0.2F / std::sqrt(3.0F);
  SAKURA_CHECK(near(position.x, expected));
  SAKURA_CHECK(near(position.y, expected));
  SAKURA_CHECK(near(position.z, -expected));

  input.set_key_state(1, false);
  input.set_key_state(4, false);
  input.set_key_state(5, false);
  SAKURA_CHECK(system.update(0.1F, scene, input) == 0U);
  SAKURA_CHECK(near(scene.get_component<Transform>(entity).position.x, expected));

  input.set_key_state(1, true);
  system.set(entt::to_integral(entity), [] {
    auto settings = test_settings();
    settings.local_space = true;
    return settings;
  }());
  scene.get_component<Transform>(entity).rotation =
      glm::angleAxis(3.14159265358979323846F * 0.5F, glm::vec3(0.0F, 1.0F, 0.0F));
  system.update(0.1F, scene, input);
  SAKURA_CHECK(scene.get_component<Transform>(entity).position.x < expected);
}

void movement_validation_and_batch_rollback() {
  Scene scene("Movement validation");
  const Entity valid = scene.create_entity("Valid");
  const Entity missing_transform = scene.create_entity("Missing");
  scene.add_component<Transform>(valid);
  MovementSystem system;
  system.set(entt::to_integral(valid), test_settings());
  system.set(entt::to_integral(missing_transform), test_settings());
  Input input;
  input.set_key_state(1, true);
  SAKURA_CHECK(gameplay_error_from([&] { (void)system.update(0.1F, scene, input); }));
  SAKURA_CHECK(near(scene.get_component<Transform>(valid).position.x, 0.0F));

  system.clear();
  system.set(entt::to_integral(valid), test_settings());
  system.set(999999U, test_settings());
  SAKURA_CHECK(gameplay_error_from([&] { (void)system.update(0.1F, scene, input); }));
  SAKURA_CHECK(near(scene.get_component<Transform>(valid).position.x, 0.0F));
  SAKURA_CHECK(gameplay_error_from([&] { (void)system.update(-0.1F, scene, input); }));
  SAKURA_CHECK(gameplay_error_from([&] {
    (void)system.update(std::numeric_limits<float>::quiet_NaN(), scene, input);
  }));
  SAKURA_CHECK(gameplay_error_from([] { MovementSystem invalid(0.0F); }));
  SAKURA_CHECK(gameplay_error_from([&] {
    auto settings = test_settings();
    settings.speed = -1.0F;
    system.set(entt::to_integral(valid), settings);
  }));
}

void movement_lifecycle_and_recycled_ids() {
  Scene scene("Movement lifecycle");
  const Entity original = scene.create_entity("Original");
  scene.add_component<Transform>(original);
  MovementSystem system;
  auto settings = test_settings();
  system.set(entt::to_integral(original), settings);
  SAKURA_CHECK(system.contains(entt::to_integral(original)));
  SAKURA_CHECK(system.size() == 1U);
  settings.enabled = false;
  system.set(entt::to_integral(original), settings);
  Input input;
  input.set_key_state(1, true);
  SAKURA_CHECK(system.update(0.1F, scene, input) == 0U);
  SAKURA_CHECK(system.remove(entt::to_integral(original)));
  SAKURA_CHECK(!system.remove(entt::to_integral(original)));

  system.set(entt::to_integral(original), test_settings());
  SAKURA_CHECK(scene.destroy_entity(original));
  const Entity recycled = scene.create_entity("Recycled");
  scene.add_component<Transform>(recycled);
  SAKURA_CHECK(entt::to_entity(recycled) == entt::to_entity(original));
  SAKURA_CHECK(entt::to_integral(recycled) != entt::to_integral(original));
  SAKURA_CHECK(gameplay_error_from([&] { (void)system.update(0.1F, scene, input); }));
  SAKURA_CHECK(near(scene.get_component<Transform>(recycled).position.x, 0.0F));
  system.clear();
  SAKURA_CHECK(system.size() == 0U);
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("gameplay world movement and delta clamping",
                            world_movement_and_delta_clamping, failures);
  sakura::testing::run_test("gameplay validation and batch rollback",
                            movement_validation_and_batch_rollback, failures);
  sakura::testing::run_test("gameplay lifecycle and recycled IDs",
                            movement_lifecycle_and_recycled_ids, failures);
  return failures == 0 ? 0 : 1;
}
