#include "sakura/physics/physics.hpp"
#include "sakura/scene/scene.hpp"

#include <cmath>

#include "test_framework.hpp"

namespace {

sakura::physics::EntityId scene_entity_id(sakura::scene::Entity entity) {
  return static_cast<sakura::physics::EntityId>(entt::to_integral(entity));
}

void scene_transform_round_trip_through_physics() {
  sakura::scene::Scene scene("Physics integration");
  const auto entity = scene.create_entity("Falling body");
  sakura::scene::Transform initial;
  initial.position = glm::vec3(0.0F, 4.0F, 0.0F);
  scene.add_component<sakura::scene::Transform>(entity, initial);

  sakura::physics::World world(glm::vec3(0.0F, -9.81F, 0.0F));
  sakura::physics::BodyDescription description;
  description.entity = scene_entity_id(entity);
  description.shape = sakura::physics::Shape::sphere(0.5F);
  description.position = initial.position;
  const auto body = world.add_body(description);
  SAKURA_CHECK(world.body_for_entity(description.entity) == body);

  world.step_fixed(30);
  const auto simulated = world.transform(body);
  auto& scene_transform = scene.get_component<sakura::scene::Transform>(entity);
  scene_transform.position = simulated.position;
  scene_transform.rotation = simulated.rotation;
  SAKURA_CHECK(scene_transform.position.y < initial.position.y);
  SAKURA_CHECK(std::abs(scene_transform.position.y - simulated.position.y) < 0.0001F);

  SAKURA_CHECK(scene.destroy_entity(entity));
  SAKURA_CHECK(world.remove_entity(description.entity));
  SAKURA_CHECK(!world.contains(body));
  SAKURA_CHECK(world.body_count() == 0U);
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("scene and physics transform integration",
                            scene_transform_round_trip_through_physics, failures);
  return failures == 0 ? 0 : 1;
}
