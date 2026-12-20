#include "sakura/renderer_scene/scene_renderer.hpp"

#include <cmath>
#include <cstddef>
#include <utility>

#include <entt/entity/entity.hpp>

#include "sakura/scene/prefab.hpp"
#include "sakura/scene/scene.hpp"
#include "test_framework.hpp"

namespace {

using sakura::renderer::Camera;
using sakura::renderer::PathTracingOptions;
using sakura::renderer::RenderOptions;
using sakura::renderer::RenderTarget;
using sakura::renderer::SceneRenderer;
using sakura::renderer::SoftwareRenderer;
using sakura::scene::AdvancedMaterialComponent;
using sakura::scene::AdvancedSurfaceModel;
using sakura::scene::CameraComponent;
using sakura::scene::Entity;
using sakura::scene::LightComponent;
using sakura::scene::MaterialComponent;
using sakura::scene::MeshComponent;
using sakura::scene::Prefab;
using sakura::scene::PrefabLibrary;
using sakura::scene::RenderVertex;
using sakura::scene::Scene;
using sakura::scene::Transform;

bool near(float actual, float expected, float tolerance = 0.0002F) {
  return std::abs(actual - expected) <= tolerance;
}

template <typename Function>
bool scene_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const sakura::scene::SceneError&) {
    return true;
  }
  return false;
}

MeshComponent triangle_mesh() {
  MeshComponent mesh;
  mesh.vertices = {
      {RenderVertex{{-0.5F, -0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.0F, 0.0F}}},
      {RenderVertex{{0.5F, -0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {1.0F, 0.0F}}},
      {RenderVertex{{0.0F, 0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.5F, 1.0F}}},
  };
  mesh.indices = {0U, 1U, 2U};
  return mesh;
}

Scene make_render_scene(bool advanced, bool emissive = false) {
  Scene scene("Advanced renderer integration");
  const Entity mesh_entity = scene.create_entity("Triangle");
  scene.add_component<Transform>(mesh_entity);
  scene.add_component<MeshComponent>(mesh_entity, triangle_mesh());
  MaterialComponent material;
  material.base_color = emissive ? glm::vec4(0.0F, 0.0F, 0.0F, 1.0F)
                                 : glm::vec4(0.1F, 0.1F, 0.1F, 1.0F);
  material.roughness = 1.0F;
  if (emissive) {
    material.emissive = {0.4F, 0.2F, 0.1F};
    material.unlit = true;
  }
  scene.add_component<MaterialComponent>(mesh_entity, material);
  if (advanced) {
    AdvancedMaterialComponent settings;
    settings.model = AdvancedSurfaceModel::Hair;
    settings.tangent = {1.0F, 0.0F, 0.0F};
    settings.hair_specular_strength = 1.0F;
    settings.subsurface_strength = 0.0F;
    scene.add_component<AdvancedMaterialComponent>(mesh_entity, settings);
  }

  const Entity camera_entity = scene.create_entity("Camera");
  Transform camera_transform;
  camera_transform.position = {0.0F, 0.0F, 1.0F};
  scene.add_component<Transform>(camera_entity, camera_transform);
  CameraComponent camera;
  camera.aspect_ratio = 1.0F;
  scene.add_component<CameraComponent>(camera_entity, camera);

  const Entity light_entity = scene.create_entity("Light");
  LightComponent light;
  light.type = sakura::scene::LightType::Directional;
  light.direction = {0.0F, 0.0F, 1.0F};
  light.intensity = 1.0F;
  scene.add_component<LightComponent>(light_entity, light);
  return scene;
}

void advanced_component_json_and_prefab() {
  Scene scene("Advanced JSON");
  const Entity entity = scene.create_entity("Hair");
  scene.add_component<Transform>(entity);
  scene.add_component<MeshComponent>(entity, triangle_mesh());
  scene.add_component<MaterialComponent>(entity, MaterialComponent{});
  AdvancedMaterialComponent advanced;
  advanced.model = AdvancedSurfaceModel::Hair;
  advanced.tangent = {0.0F, 1.0F, 0.0F};
  advanced.subsurface_strength = 0.4F;
  advanced.subsurface_color = {0.8F, 0.4F, 0.2F};
  advanced.subsurface_radius = {1.0F, 2.0F, 3.0F};
  advanced.anisotropy = 0.25F;
  advanced.sheen_strength = 0.3F;
  advanced.sheen_color = {0.2F, 0.4F, 0.6F};
  advanced.sheen_roughness = 0.7F;
  advanced.hair_specular_strength = 0.8F;
  advanced.hair_specular_power = 64.0F;
  scene.add_component<AdvancedMaterialComponent>(entity, advanced);

  const auto json = scene.to_json();
  SAKURA_CHECK(json.at("entities")[0].at("advanced_material").at("model") == "hair");
  SAKURA_CHECK(json.at("entities")[0].at("advanced_material").at("hair_specular_power") == 64.0F);
  Scene loaded = Scene::from_json(json);
  const Entity restored = static_cast<Entity>(entt::to_integral(entity));
  const auto& restored_advanced = loaded.get_component<AdvancedMaterialComponent>(restored);
  SAKURA_CHECK(restored_advanced.model == AdvancedSurfaceModel::Hair);
  SAKURA_CHECK(near(restored_advanced.tangent.y, 1.0F));
  SAKURA_CHECK(near(restored_advanced.subsurface_radius.z, 3.0F));
  SAKURA_CHECK(near(restored_advanced.hair_specular_power, 64.0F));

  auto invalid = json;
  invalid["entities"][0]["advanced_material"]["model"] = "invalid";
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(invalid); }));
  invalid = json;
  invalid["entities"][0]["advanced_material"]["tangent"] = {0.0F, 0.0F, 0.0F};
  SAKURA_CHECK(scene_error_from([&] { (void)Scene::from_json(invalid); }));

  Prefab prefab(std::move(scene), entity);
  PrefabLibrary library;
  library.add("advanced", std::move(prefab));
  Scene target;
  (void)library.instantiate(target, "advanced");
  bool found = false;
  for (const Entity candidate : target.entities()) {
    if (target.has_component<AdvancedMaterialComponent>(candidate)) {
      found = true;
      SAKURA_CHECK(target.get_component<AdvancedMaterialComponent>(candidate).model ==
                   AdvancedSurfaceModel::Hair);
    }
  }
  SAKURA_CHECK(found);
}

void scene_renderer_forwards_advanced_materials_and_path_traces() {
  Scene standard_scene = make_render_scene(false);
  Scene advanced_scene = make_render_scene(true);
  SoftwareRenderer standard_renderer;
  SoftwareRenderer advanced_renderer;
  SceneRenderer standard_bridge(standard_renderer);
  SceneRenderer advanced_bridge(advanced_renderer);
  RenderTarget standard_target(32, 32);
  RenderTarget advanced_target(32, 32);
  RenderOptions options;
  options.ambient = glm::vec3(0.0F);
  standard_bridge.render_with_options(standard_scene, standard_target, options);
  advanced_bridge.render_with_options(advanced_scene, advanced_target, options);
  const auto center = static_cast<std::size_t>(16) * 32 + 16;
  SAKURA_CHECK(advanced_target.color[center].x > standard_target.color[center].x + 0.01F);

  Scene emissive_scene = make_render_scene(false, true);
  SoftwareRenderer path_renderer;
  SceneRenderer path_bridge(path_renderer);
  RenderTarget path_target(16, 16);
  PathTracingOptions path_options;
  path_options.samples_per_pixel = 1;
  path_options.max_bounces = 1;
  path_options.ambient = glm::vec3(0.0F);
  path_options.seed = 11;
  path_bridge.path_trace(emissive_scene, path_target, path_options);
  const auto path_center = static_cast<std::size_t>(8) * 16 + 8;
  SAKURA_CHECK(near(path_target.color[path_center].x, 0.4F, 0.001F));
  SAKURA_CHECK(near(path_target.color[path_center].y, 0.2F, 0.001F));
  SAKURA_CHECK(near(path_target.color[path_center].z, 0.1F, 0.001F));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("advanced Scene JSON and prefab integration",
                            advanced_component_json_and_prefab, failures);
  sakura::testing::run_test("advanced Scene renderer and path tracing integration",
                            scene_renderer_forwards_advanced_materials_and_path_traces, failures);
  return failures == 0 ? 0 : 1;
}
