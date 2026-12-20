#include "sakura/renderer_scene/scene_renderer.hpp"

#include <cmath>
#include <utility>

#include "test_framework.hpp"

namespace {

using sakura::renderer::Camera;
using sakura::renderer::Light;
using sakura::renderer::LightType;
using sakura::renderer::Mesh;
using sakura::renderer::RenderOptions;
using sakura::renderer::RenderTarget;
using sakura::renderer::RendererError;
using sakura::renderer::SceneRenderer;
using sakura::renderer::SoftwareRenderer;
using sakura::scene::CameraComponent;
using sakura::scene::MaterialComponent;
using sakura::scene::MeshComponent;
using sakura::scene::Scene;
using sakura::scene::Transform;

bool near(float actual, float expected, float tolerance = 0.0002F) {
  return std::abs(actual - expected) <= tolerance;
}

template <typename Function>
bool renderer_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const RendererError&) {
    return true;
  }
  return false;
}

std::size_t pixel(std::uint32_t width, std::uint32_t x, std::uint32_t y) {
  return static_cast<std::size_t>(y) * width + x;
}

MeshComponent triangle_component() {
  const Mesh triangle = Mesh::triangle();
  MeshComponent result;
  result.vertices.reserve(triangle.vertices.size());
  for (const auto& vertex : triangle.vertices) {
    result.vertices.push_back(sakura::scene::RenderVertex{vertex.position, vertex.normal, vertex.uv});
  }
  result.indices = triangle.indices;
  return result;
}

void add_triangle(Scene& scene, sakura::scene::Entity entity, const glm::vec4& color) {
  scene.add_component<Transform>(entity);
  scene.add_component<MeshComponent>(entity, triangle_component());
  MaterialComponent material;
  material.base_color = color;
  material.unlit = true;
  scene.add_component<MaterialComponent>(entity, material);
}

void add_camera(Scene& scene, sakura::scene::Entity entity) {
  Transform transform;
  transform.position = {0.0F, 0.0F, 1.0F};
  scene.add_component<Transform>(entity, transform);
  scene.add_component<CameraComponent>(entity);
}

void scene_render_path_and_updates() {
  Scene scene("Renderer path");
  const auto mesh_entity = scene.create_entity("Triangle");
  add_triangle(scene, mesh_entity, {0.0F, 1.0F, 0.0F, 1.0F});
  const auto camera_entity = scene.create_entity("Camera");
  add_camera(scene, camera_entity);

  SoftwareRenderer renderer;
  SceneRenderer bridge(renderer);
  RenderTarget target(32, 32);
  bridge.render(scene, target, {0.0F, 0.0F, 0.0F, 1.0F});
  SAKURA_CHECK(bridge.draw_count() == 1U);
  SAKURA_CHECK(renderer.mesh_count() == 1U);
  SAKURA_CHECK(renderer.material_count() == 1U);
  const auto center = pixel(32, 16, 16);
  SAKURA_CHECK(near(target.color[center].x, 0.0F));
  SAKURA_CHECK(near(target.color[center].y, 1.0F));
  SAKURA_CHECK(near(target.color[center].z, 0.0F));
  SAKURA_CHECK(near(target.color[pixel(32, 0, 0)].x, 0.0F));

  auto& mesh_transform = scene.get_component<Transform>(mesh_entity);
  mesh_transform.position = {2.0F, 0.0F, 0.0F};
  bridge.render(scene, target);
  SAKURA_CHECK(near(target.color[center].y, 0.0F));
  mesh_transform.position = {0.0F, 0.0F, 0.0F};
  scene.get_component<MaterialComponent>(mesh_entity).base_color = {0.0F, 0.0F, 1.0F, 1.0F};
  bridge.render(scene, target);
  SAKURA_CHECK(near(target.color[center].z, 1.0F));
  SAKURA_CHECK(renderer.mesh_count() == 1U);
  SAKURA_CHECK(renderer.material_count() == 1U);

  auto& camera_transform = scene.get_component<Transform>(camera_entity);
  camera_transform.position = {2.0F, 0.0F, 1.0F};
  bridge.render(scene, target);
  SAKURA_CHECK(near(target.color[center].z, 0.0F));
  camera_transform.position = {0.0F, 0.0F, 1.0F};
  scene.get_component<MeshComponent>(mesh_entity).visible = false;
  bridge.render(scene, target);
  SAKURA_CHECK(bridge.draw_count() == 0U);
  SAKURA_CHECK(renderer.mesh_count() == 0U);
  SAKURA_CHECK(renderer.material_count() == 0U);

  scene.get_component<MeshComponent>(mesh_entity).visible = true;
  scene.get_component<CameraComponent>(camera_entity).active = false;
  bridge.render(scene, target);
  SAKURA_CHECK(bridge.draw_count() == 1U);
  SAKURA_CHECK(near(target.color[center].z, 1.0F));
  bridge.clear();
  SAKURA_CHECK(bridge.draw_count() == 0U);
  SAKURA_CHECK(renderer.mesh_count() == 0U);
  SAKURA_CHECK(renderer.material_count() == 0U);

  const auto json = scene.to_json();
  Scene restored = Scene::from_json(json);
  const auto restored_mesh = static_cast<sakura::scene::Entity>(entt::to_integral(mesh_entity));
  const auto restored_camera = static_cast<sakura::scene::Entity>(entt::to_integral(camera_entity));
  SAKURA_CHECK(restored.get_component<MeshComponent>(restored_mesh).vertices.size() == 3U);
  SAKURA_CHECK(near(restored.get_component<MaterialComponent>(restored_mesh).base_color.z, 1.0F));
  SAKURA_CHECK(!restored.get_component<CameraComponent>(restored_camera).active);
}

void scene_render_options_and_pbr() {
  Scene scene("Scene lighting");
  const auto mesh_entity = scene.create_entity("Triangle");
  add_triangle(scene, mesh_entity, {0.5F, 0.5F, 0.5F, 1.0F});
  auto& material = scene.get_component<MaterialComponent>(mesh_entity);
  material.unlit = false;
  material.roughness = 1.0F;
  material.metallic = 0.0F;
  const auto camera_entity = scene.create_entity("Camera");
  add_camera(scene, camera_entity);

  SoftwareRenderer renderer;
  SceneRenderer bridge(renderer);
  RenderTarget target(32, 32);
  RenderOptions options;
  options.ambient = glm::vec3(0.0F);
  Light light;
  light.type = LightType::Directional;
  light.direction = {0.0F, 0.0F, 1.0F};
  options.lights = {light};
  bridge.render_with_options(scene, target, options);
  SAKURA_CHECK(near(target.color[pixel(32, 16, 16)].x, 0.52F, 0.002F));
}

void scene_render_validation_and_recycled_entities() {
  {
    Scene scene("Missing transform");
    const auto entity = scene.create_entity();
    scene.add_component<MeshComponent>(entity, triangle_component());
    SoftwareRenderer renderer;
    SceneRenderer bridge(renderer);
    RenderTarget target(8, 8);
    SAKURA_CHECK(renderer_error_from([&] { bridge.render(scene, target); }));
    SAKURA_CHECK(bridge.draw_count() == 0U);
  }

  {
    Scene scene("Multiple cameras");
    const auto first = scene.create_entity();
    const auto second = scene.create_entity();
    add_camera(scene, first);
    add_camera(scene, second);
    SoftwareRenderer renderer;
    SceneRenderer bridge(renderer);
    RenderTarget target(8, 8);
    SAKURA_CHECK(renderer_error_from([&] { bridge.render(scene, target); }));
  }

  {
    Scene scene("Recycled render entity");
    const auto original = scene.create_entity();
    add_triangle(scene, original, {1.0F, 0.0F, 0.0F, 1.0F});
    SoftwareRenderer renderer;
    SceneRenderer bridge(renderer);
    RenderTarget target(8, 8);
    bridge.render(scene, target);
    SAKURA_CHECK(bridge.draw_count() == 1U);
    SAKURA_CHECK(scene.destroy_entity(original));
    const auto recycled = scene.create_entity();
    SAKURA_CHECK(entt::to_entity(recycled) == entt::to_entity(original));
    SAKURA_CHECK(entt::to_integral(recycled) != entt::to_integral(original));
    add_triangle(scene, recycled, {1.0F, 0.0F, 0.0F, 1.0F});
    bridge.render(scene, target);
    SAKURA_CHECK(bridge.draw_count() == 1U);
    SAKURA_CHECK(scene.destroy_entity(recycled));
    bridge.render(scene, target);
    SAKURA_CHECK(bridge.draw_count() == 0U);
    SAKURA_CHECK(renderer.mesh_count() == 0U);
    SAKURA_CHECK(renderer.material_count() == 0U);
  }
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("renderer scene path and updates", scene_render_path_and_updates,
                            failures);
  sakura::testing::run_test("renderer scene options and PBR", scene_render_options_and_pbr,
                            failures);
  sakura::testing::run_test("renderer scene validation and recycled entities",
                            scene_render_validation_and_recycled_entities, failures);
  return failures == 0 ? 0 : 1;
}
