#include "sakura/scene/scene.hpp"

#include <string>

#include "test_framework.hpp"

namespace {

using sakura::scene::Entity;
using sakura::scene::Name;
using sakura::scene::Scene;
using sakura::scene::SceneError;
using sakura::scene::Transform;

struct CustomComponent {
  int value;
};

template <typename Function>
bool scene_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const SceneError&) {
    return true;
  }
  return false;
}

void entities_and_components() {
  Scene scene("Entity test");
  const auto root = scene.create_entity("Root");
  const auto child = scene.create_entity();
  SAKURA_CHECK(scene.entity_count() == 2U);
  SAKURA_CHECK(scene.valid(root));
  SAKURA_CHECK(scene.has_component<Name>(root));
  SAKURA_CHECK(!scene.has_component<Name>(child));
  SAKURA_CHECK(scene.get_component<Name>(root).value == "Root");

  Transform transform;
  transform.position = {1.0F, 2.0F, 3.0F};
  scene.add_component<Transform>(child, transform);
  SAKURA_CHECK(scene.get_component<Transform>(child).position.y == 2.0F);
  SAKURA_CHECK(scene.remove_component<Transform>(child));
  SAKURA_CHECK(!scene.has_component<Transform>(child));
  SAKURA_CHECK(!scene.remove_component<Transform>(child));

  SAKURA_CHECK(!scene.destroy_entity(sakura::scene::null_entity));
  SAKURA_CHECK(scene.destroy_entity(child));
  SAKURA_CHECK(!scene.valid(child));
  SAKURA_CHECK(scene.entity_count() == 1U);
  SAKURA_CHECK(scene_error_from([&] { (void)scene.get_component<Name>(child); }));

  scene.clear();
  SAKURA_CHECK(scene.entity_count() == 0U);
}

void json_roundtrip() {
  Scene scene("Roundtrip");
  const auto root = scene.create_entity("Root");
  const auto child = scene.create_entity("Child");
  Transform transform;
  transform.position = {4.0F, 5.0F, 6.0F};
  transform.rotation = {0.5F, 0.5F, 0.5F, 0.5F};
  transform.scale = {2.0F, 3.0F, 4.0F};
  scene.add_component<Transform>(child, transform);

  const auto json = scene.to_json();
  SAKURA_CHECK(json.at("format") == "sakura.scene");
  SAKURA_CHECK(json.at("version") == 1);
  SAKURA_CHECK(json.at("entities").size() == 2U);

  Scene loaded = Scene::from_json(json);
  SAKURA_CHECK(loaded.name() == "Roundtrip");
  SAKURA_CHECK(loaded.entity_count() == 2U);
  const auto restored_root = static_cast<Entity>(entt::to_integral(root));
  const auto restored_child = static_cast<Entity>(entt::to_integral(child));
  SAKURA_CHECK(loaded.valid(restored_root));
  SAKURA_CHECK(loaded.valid(restored_child));
  SAKURA_CHECK(loaded.get_component<Name>(restored_root).value == "Root");
  SAKURA_CHECK(loaded.get_component<Name>(restored_child).value == "Child");
  const auto& restored_transform = loaded.get_component<Transform>(restored_child);
  SAKURA_CHECK(restored_transform.position.x == 4.0F);
  SAKURA_CHECK(restored_transform.position.y == 5.0F);
  SAKURA_CHECK(restored_transform.position.z == 6.0F);
  SAKURA_CHECK(restored_transform.rotation.x == 0.5F);
  SAKURA_CHECK(restored_transform.rotation.w == 0.5F);
  SAKURA_CHECK(restored_transform.scale.z == 4.0F);
}

void recycled_identifiers_survive_roundtrip() {
  Scene scene("Recycled IDs");
  const auto first = scene.create_entity("First");
  SAKURA_CHECK(scene.destroy_entity(first));
  const auto recycled = scene.create_entity("Recycled");
  SAKURA_CHECK(entt::to_entity(recycled) == entt::to_entity(first));

  Scene loaded = Scene::from_json(scene.to_json());
  const auto restored = static_cast<Entity>(entt::to_integral(recycled));
  SAKURA_CHECK(loaded.valid(restored));
  SAKURA_CHECK(loaded.get_component<Name>(restored).value == "Recycled");
  SAKURA_CHECK(loaded.entity_count() == 1U);
}

void invalid_json_is_rejected() {
  Scene scene("Validation");
  (void)scene.create_entity("Root");
  const auto valid_json = scene.to_json();

  auto wrong_version = valid_json;
  wrong_version["version"] = 99;
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(wrong_version); }));

  auto duplicate = valid_json;
  duplicate["entities"].push_back(duplicate["entities"].front());
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(duplicate); }));

  auto negative_id = valid_json;
  negative_id["entities"][0]["id"] = -1;
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(negative_id); }));

  auto unknown_field = valid_json;
  unknown_field["unexpected"] = true;
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(unknown_field); }));

  Scene with_transform("Validation");
  const auto entity = with_transform.create_entity();
  with_transform.add_component<Transform>(entity);
  auto bad_transform = with_transform.to_json();
  bad_transform["entities"][0]["transform"]["position"] = {1.0F, 2.0F};
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(bad_transform); }));
}

void unsupported_components_are_not_dropped() {
  Scene scene("Custom component");
  const auto entity = scene.create_entity();
  scene.add_component<CustomComponent>(entity, CustomComponent{7});
  SAKURA_CHECK(scene_error_from([&] { (void)scene.to_json(); }));

  SAKURA_CHECK(scene.remove_component<CustomComponent>(entity));
  const auto json = scene.to_json();
  SAKURA_CHECK(json.at("entities").size() == 1U);
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("scene entities and components", entities_and_components, failures);
  sakura::testing::run_test("scene JSON roundtrip", json_roundtrip, failures);
  sakura::testing::run_test("scene recycled identifiers", recycled_identifiers_survive_roundtrip, failures);
  sakura::testing::run_test("scene invalid JSON", invalid_json_is_rejected, failures);
  sakura::testing::run_test("scene unsupported components", unsupported_components_are_not_dropped, failures);
  return failures == 0 ? 0 : 1;
}
