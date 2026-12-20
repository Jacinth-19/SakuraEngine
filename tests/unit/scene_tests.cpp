#include "sakura/scene/scene.hpp"
#include "sakura/scene/prefab.hpp"

#include <cmath>
#include <string>

#include "test_framework.hpp"

namespace {

using sakura::scene::AudioListener;
using sakura::scene::AudioSource;
using sakura::scene::CameraComponent;
using sakura::scene::Entity;
using sakura::scene::LightComponent;
using sakura::scene::LightType;
using sakura::scene::MaterialComponent;
using sakura::scene::MeshComponent;
using sakura::scene::Name;
using sakura::scene::Scene;
using sakura::scene::SceneError;
using sakura::scene::ToonRamp;
using sakura::scene::Transform;

struct CustomComponent {
  int value;
};

bool near(float actual, float expected, float tolerance = 0.0001F) {
  return std::abs(actual - expected) <= tolerance;
}

sakura::scene::Entity find_named(const Scene& scene, const std::string& name) {
  for (const auto entity : scene.entities()) {
    if (scene.has_component<Name>(entity) && scene.get_component<Name>(entity).value == name) {
      return entity;
    }
  }
  return sakura::scene::null_entity;
}

std::size_t json_entity_index(const Scene::Json& json, const std::string& name) {
  const auto& entities = json.at("entities");
  for (std::size_t index = 0; index < entities.size(); ++index) {
    if (entities[index].value("name", "") == name) {
      return index;
    }
  }
  return entities.size();
}

template <typename Function>
bool scene_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const SceneError&) {
    return true;
  }
  return false;
}

template <typename Function>
bool prefab_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const sakura::scene::PrefabError&) {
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

void hierarchy_and_json_references() {
  Scene scene("Hierarchy");
  const auto root = scene.create_entity("Root");
  const auto child = scene.create_entity("Child");
  const auto grandchild = scene.create_entity("Grandchild");
  scene.set_parent(child, root);
  scene.set_parent(grandchild, child);

  SAKURA_CHECK(scene.parent_of(child) == root);
  SAKURA_CHECK(scene.parent_of(grandchild) == child);
  SAKURA_CHECK(scene.children_of(root).size() == 1U);
  SAKURA_CHECK(scene.descendants_of(root).size() == 2U);
  SAKURA_CHECK(scene_error_from([&] { scene.set_parent(root, grandchild); }));
  scene.set_parent(root, sakura::scene::null_entity);
  SAKURA_CHECK(scene.parent_of(root) == sakura::scene::null_entity);

  Scene loaded = Scene::from_json(scene.to_json());
  const auto loaded_root = static_cast<Entity>(entt::to_integral(root));
  const auto loaded_child = static_cast<Entity>(entt::to_integral(child));
  const auto loaded_grandchild = static_cast<Entity>(entt::to_integral(grandchild));
  SAKURA_CHECK(loaded.parent_of(loaded_child) == loaded_root);
  SAKURA_CHECK(loaded.parent_of(loaded_grandchild) == loaded_child);

  SAKURA_CHECK(scene.destroy_entity(root));
  SAKURA_CHECK(scene.parent_of(child) == sakura::scene::null_entity);
  SAKURA_CHECK(scene.parent_of(grandchild) == child);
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

void prefab_instantiation_and_nested_prefabs() {
  Scene leaf_scene("Leaf");
  const auto leaf_root = leaf_scene.create_entity("LeafRoot");
  const auto leaf_child = leaf_scene.create_entity("LeafChild");
  leaf_scene.set_parent(leaf_child, leaf_root);
  Transform leaf_transform;
  leaf_transform.position = {3.0F, 4.0F, 5.0F};
  leaf_scene.add_component<Transform>(leaf_child, leaf_transform);
  AudioSource leaf_audio;
  leaf_audio.clip_path = "clips/leaf.wav";
  leaf_audio.looping = true;
  leaf_scene.add_component<AudioSource>(leaf_child, leaf_audio);
  leaf_scene.add_component<AudioListener>(leaf_child, AudioListener{false});
  sakura::scene::Prefab leaf(std::move(leaf_scene), leaf_root);

  Scene assembly_scene("Assembly");
  const auto assembly_root = assembly_scene.create_entity("AssemblyRoot");
  const auto mount = assembly_scene.create_entity("Mount");
  assembly_scene.set_parent(mount, assembly_root);
  sakura::scene::Prefab assembly(std::move(assembly_scene), assembly_root);
  assembly.add_nested("leaf", mount);

  sakura::scene::PrefabLibrary library;
  library.add("leaf", std::move(leaf));
  library.add("assembly", std::move(assembly));

  Scene target("Target");
  const auto external = target.create_entity("External");
  const auto instance = library.instantiate(target, "assembly", external);
  SAKURA_CHECK(target.valid(instance));
  SAKURA_CHECK(target.parent_of(instance) == external);
  SAKURA_CHECK(target.entity_count() == 5U);

  const auto mounted = find_named(target, "Mount");
  const auto instantiated_leaf = find_named(target, "LeafRoot");
  const auto instantiated_leaf_child = find_named(target, "LeafChild");
  SAKURA_CHECK(target.valid(mounted));
  SAKURA_CHECK(target.valid(instantiated_leaf));
  SAKURA_CHECK(target.valid(instantiated_leaf_child));
  SAKURA_CHECK(target.parent_of(mounted) == instance);
  SAKURA_CHECK(target.parent_of(instantiated_leaf) == mounted);
  SAKURA_CHECK(target.parent_of(instantiated_leaf_child) == instantiated_leaf);
  SAKURA_CHECK(target.get_component<Transform>(instantiated_leaf_child).position.x == 3.0F);
  SAKURA_CHECK(target.get_component<AudioSource>(instantiated_leaf_child).clip_path == "clips/leaf.wav");
  SAKURA_CHECK(target.get_component<AudioSource>(instantiated_leaf_child).looping);
  SAKURA_CHECK(!target.get_component<AudioListener>(instantiated_leaf_child).active);
  SAKURA_CHECK(target.descendants_of(instance).size() == 3U);

  const auto second_instance = library.instantiate(target, "assembly");
  SAKURA_CHECK(second_instance != instance);
  SAKURA_CHECK(target.entity_count() == 9U);
  SAKURA_CHECK(target.descendants_of(second_instance).size() == 3U);
  SAKURA_CHECK(library.get("leaf").scene().entity_count() == 2U);

  Scene loaded = Scene::from_json(target.to_json());
  SAKURA_CHECK(loaded.entity_count() == target.entity_count());
  SAKURA_CHECK(loaded.descendants_of(static_cast<Entity>(entt::to_integral(instance))).size() == 3U);
}

void prefab_cycles_and_failures_roll_back() {
  Scene a_scene("A");
  const auto a_root = a_scene.create_entity("A");
  sakura::scene::Prefab a(std::move(a_scene), a_root);
  a.add_nested("B", a_root);
  Scene b_scene("B");
  const auto b_root = b_scene.create_entity("B");
  sakura::scene::Prefab b(std::move(b_scene), b_root);
  b.add_nested("A", b_root);

  sakura::scene::PrefabLibrary library;
  library.add("A", std::move(a));
  library.add("B", std::move(b));
  Scene target("Rollback");
  const auto existing = target.create_entity("Existing");
  const auto count_before = target.entity_count();
  SAKURA_CHECK(prefab_error_from([&] { (void)library.instantiate(target, "A"); }));
  SAKURA_CHECK(target.entity_count() == count_before);
  SAKURA_CHECK(target.valid(existing));
  SAKURA_CHECK(prefab_error_from([&] { (void)library.instantiate(target, "missing"); }));
  SAKURA_CHECK(target.entity_count() == count_before);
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

void audio_components_json_roundtrip() {
  Scene scene("Audio components");
  const auto entity = scene.create_entity("Audio");
  scene.add_component<Transform>(entity);
  AudioSource source;
  source.clip_path = "clips/test.wav";
  source.looping = true;
  source.playing = false;
  source.volume = 0.4F;
  source.reference_distance = 2.0F;
  source.max_distance = 20.0F;
  source.rolloff = 1.5F;
  scene.add_component<AudioSource>(entity, source);
  scene.add_component<AudioListener>(entity, AudioListener{false});

  const auto json = scene.to_json();
  SAKURA_CHECK(json.at("version") == 1);
  SAKURA_CHECK(json.at("entities")[0].at("audio_source").at("clip_path") == "clips/test.wav");
  SAKURA_CHECK(json.at("entities")[0].at("audio_source").at("playing") == false);
  SAKURA_CHECK(json.at("entities")[0].at("audio_listener").at("active") == false);

  Scene loaded = Scene::from_json(json);
  const auto restored = static_cast<Entity>(entt::to_integral(entity));
  const auto& restored_source = loaded.get_component<AudioSource>(restored);
  SAKURA_CHECK(restored_source.clip_path == "clips/test.wav");
  SAKURA_CHECK(restored_source.looping);
  SAKURA_CHECK(!restored_source.playing);
  SAKURA_CHECK(near(restored_source.volume, 0.4F));
  SAKURA_CHECK(near(restored_source.reference_distance, 2.0F));
  SAKURA_CHECK(near(restored_source.max_distance, 20.0F));
  SAKURA_CHECK(near(restored_source.rolloff, 1.5F));
  SAKURA_CHECK(!loaded.get_component<AudioListener>(restored).active);

  auto bad_gain = json;
  bad_gain["entities"][0]["audio_source"]["volume"] = -0.1F;
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(bad_gain); }));
  auto bad_listener = json;
  bad_listener["entities"][0]["audio_listener"]["active"] = "yes";
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(bad_listener); }));
  auto unknown = json;
  unknown["entities"][0]["audio_source"]["unexpected"] = true;
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(unknown); }));
}

void render_components_json_and_prefab() {
  Scene scene("Render components");
  const auto entity = scene.create_entity("RenderEntity");
  scene.add_component<Transform>(entity);
  MeshComponent mesh;
  mesh.vertices = {
      {sakura::scene::RenderVertex{{-0.5F, -0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.0F, 0.0F}}},
      {sakura::scene::RenderVertex{{0.5F, -0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {1.0F, 0.0F}}},
      {sakura::scene::RenderVertex{{0.0F, 0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.5F, 1.0F}}},
  };
  mesh.indices = {0U, 1U, 2U};
  mesh.visible = false;
  scene.add_component<MeshComponent>(entity, mesh);
  MaterialComponent material;
  material.base_color = {0.2F, 0.4F, 0.6F, 0.8F};
  material.emissive = {0.1F, 0.2F, 0.3F};
  material.roughness = 0.25F;
  material.metallic = 0.75F;
  material.double_sided = true;
  material.unlit = true;
  material.toon.enabled = true;
  material.toon.ramp = ToonRamp::FourStep;
  material.toon.shadow_color = {0.1F, 0.2F, 0.3F};
  material.toon.highlight_color = {0.8F, 0.9F, 1.0F};
  material.toon.specular_strength = 0.4F;
  material.toon.specular_color = {1.0F, 0.5F, 0.25F};
  material.toon.rim_strength = 0.3F;
  material.toon.rim_color = {0.2F, 0.4F, 0.6F};
  material.toon.rim_power = 3.0F;
  scene.add_component<MaterialComponent>(entity, material);
  CameraComponent camera;
  camera.field_of_view_y = 1.2F;
  camera.aspect_ratio = 1.5F;
  camera.near_plane = 0.2F;
  camera.far_plane = 50.0F;
  camera.active = false;
  scene.add_component<CameraComponent>(entity, camera);

  const auto json = scene.to_json();
  SAKURA_CHECK(json.at("entities")[0].at("mesh").at("indices").size() == 3U);
  SAKURA_CHECK(json.at("entities")[0].at("material").at("roughness") == 0.25F);
  SAKURA_CHECK(json.at("entities")[0].at("material").at("toon").at("ramp") == "four_step");
  SAKURA_CHECK(json.at("entities")[0].at("camera").at("active") == false);
  Scene loaded = Scene::from_json(json);
  const auto restored = static_cast<Entity>(entt::to_integral(entity));
  SAKURA_CHECK(!loaded.get_component<MeshComponent>(restored).visible);
  SAKURA_CHECK(near(loaded.get_component<MaterialComponent>(restored).metallic, 0.75F));
  SAKURA_CHECK(loaded.get_component<MaterialComponent>(restored).toon.ramp == ToonRamp::FourStep);
  SAKURA_CHECK(near(loaded.get_component<MaterialComponent>(restored).toon.rim_power, 3.0F));
  SAKURA_CHECK(near(loaded.get_component<CameraComponent>(restored).far_plane, 50.0F));

  auto legacy_material = json;
  legacy_material["entities"][0]["material"].erase("toon");
  Scene legacy_loaded = Scene::from_json(legacy_material);
  SAKURA_CHECK(!legacy_loaded.get_component<MaterialComponent>(restored).toon.enabled);

  auto bad_index = json;
  bad_index["entities"][0]["mesh"]["indices"][0] = 99;
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(bad_index); }));
  auto bad_material = json;
  bad_material["entities"][0]["material"]["roughness"] = 2.0F;
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(bad_material); }));
  auto bad_toon = json;
  bad_toon["entities"][0]["material"]["toon"]["ramp"] = "invalid";
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(bad_toon); }));
  auto bad_camera = json;
  bad_camera["entities"][0]["camera"]["near_plane"] = -1.0F;
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(bad_camera); }));

  sakura::scene::Prefab prefab(std::move(scene), entity);
  sakura::scene::PrefabLibrary library;
  library.add("render", std::move(prefab));
  Scene target("Render prefab target");
  const auto instance = library.instantiate(target, "render");
  SAKURA_CHECK(target.valid(instance));
  SAKURA_CHECK(target.get_component<MeshComponent>(instance).vertices.size() == 3U);
  SAKURA_CHECK(target.get_component<MaterialComponent>(instance).double_sided);
  SAKURA_CHECK(target.get_component<MaterialComponent>(instance).toon.enabled);
  SAKURA_CHECK(target.get_component<MaterialComponent>(instance).toon.ramp == ToonRamp::FourStep);
  SAKURA_CHECK(!target.get_component<CameraComponent>(instance).active);
  target.get_component<MeshComponent>(instance).vertices[0].position.x = 9.0F;
  SAKURA_CHECK(library.get("render").scene().get_component<MeshComponent>(entity).vertices[0].position.x != 9.0F);
}

void light_components_json_and_prefab() {
  Scene scene("Light components");
  const auto directional_entity = scene.create_entity("Directional");
  LightComponent directional;
  directional.type = LightType::Directional;
  directional.direction = {0.0F, 0.0F, 1.0F};
  directional.position = {1.0F, 2.0F, 3.0F};
  directional.color = {0.8F, 0.9F, 1.0F};
  directional.intensity = 0.75F;
  directional.range = 20.0F;
  scene.add_component<LightComponent>(directional_entity, directional);

  const auto point_entity = scene.create_entity("Point");
  LightComponent point;
  point.type = LightType::Point;
  point.direction = glm::vec3(0.0F);
  point.position = {4.0F, 5.0F, 6.0F};
  point.color = {0.2F, 0.4F, 0.6F};
  point.intensity = 2.0F;
  point.range = 30.0F;
  point.active = false;
  scene.add_component<LightComponent>(point_entity, point);

  const auto json = scene.to_json();
  const auto directional_index = json_entity_index(json, "Directional");
  const auto point_index = json_entity_index(json, "Point");
  SAKURA_CHECK(directional_index < json.at("entities").size());
  SAKURA_CHECK(point_index < json.at("entities").size());
  SAKURA_CHECK(json.at("entities")[directional_index].at("light").at("type") == "directional");
  SAKURA_CHECK(json.at("entities")[directional_index].at("light").at("intensity") == 0.75F);
  SAKURA_CHECK(json.at("entities")[point_index].at("light").at("type") == "point");
  SAKURA_CHECK(json.at("entities")[point_index].at("light").at("active") == false);

  Scene loaded = Scene::from_json(json);
  const auto restored_directional = static_cast<Entity>(entt::to_integral(directional_entity));
  const auto restored_point = static_cast<Entity>(entt::to_integral(point_entity));
  const auto& restored = loaded.get_component<LightComponent>(restored_directional);
  SAKURA_CHECK(restored.type == LightType::Directional);
  SAKURA_CHECK(restored.direction.z == 1.0F);
  SAKURA_CHECK(restored.position.y == 2.0F);
  SAKURA_CHECK(near(restored.color.x, 0.8F));
  SAKURA_CHECK(near(restored.intensity, 0.75F));
  SAKURA_CHECK(near(restored.range, 20.0F));
  const auto& restored_point_light = loaded.get_component<LightComponent>(restored_point);
  SAKURA_CHECK(restored_point_light.type == LightType::Point);
  SAKURA_CHECK(restored_point_light.position.x == 4.0F);
  SAKURA_CHECK(!restored_point_light.active);

  auto bad_type = json;
  bad_type["entities"][directional_index]["light"]["type"] = "spot";
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(bad_type); }));
  auto bad_range = json;
  bad_range["entities"][directional_index]["light"]["range"] = 0.0F;
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(bad_range); }));
  auto bad_direction = json;
  bad_direction["entities"][directional_index]["light"]["direction"] = {0.0F, 0.0F, 0.0F};
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(bad_direction); }));
  auto unknown = json;
  unknown["entities"][directional_index]["light"]["unexpected"] = true;
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(unknown); }));

  auto without_light = json;
  without_light["entities"][directional_index].erase("light");
  Scene legacy_loaded = Scene::from_json(without_light);
  SAKURA_CHECK(!legacy_loaded.has_component<LightComponent>(restored_directional));

  sakura::scene::Prefab prefab(std::move(scene), directional_entity);
  sakura::scene::PrefabLibrary library;
  library.add("lights", std::move(prefab));
  Scene target("Light prefab target");
  const auto instance = library.instantiate(target, "lights");
  SAKURA_CHECK(target.get_component<LightComponent>(instance) == directional);
  const auto copied_point = find_named(target, "Point");
  SAKURA_CHECK(target.valid(copied_point));
  SAKURA_CHECK(target.get_component<LightComponent>(copied_point) == point);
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
  sakura::testing::run_test("scene hierarchy and JSON references", hierarchy_and_json_references, failures);
  sakura::testing::run_test("scene recycled identifiers", recycled_identifiers_survive_roundtrip, failures);
  sakura::testing::run_test("scene prefab instantiation and nesting", prefab_instantiation_and_nested_prefabs, failures);
  sakura::testing::run_test("scene prefab failure rollback", prefab_cycles_and_failures_roll_back, failures);
  sakura::testing::run_test("scene invalid JSON", invalid_json_is_rejected, failures);
  sakura::testing::run_test("scene audio component JSON", audio_components_json_roundtrip, failures);
  sakura::testing::run_test("scene render component JSON and prefab", render_components_json_and_prefab,
                            failures);
  sakura::testing::run_test("scene light component JSON and prefab", light_components_json_and_prefab,
                            failures);
  sakura::testing::run_test("scene unsupported components", unsupported_components_are_not_dropped, failures);
  return failures == 0 ? 0 : 1;
}
