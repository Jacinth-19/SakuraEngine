#include "sakura/renderer_scene/scene_renderer.hpp"

#include "sakura/animation/skeletal_animation.hpp"

#include <cmath>
#include <utility>
#include <vector>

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
using sakura::scene::LightComponent;
using sakura::scene::MaterialComponent;
using sakura::scene::MeshComponent;
using sakura::scene::Scene;
using sakura::scene::Transform;
using sakura::animation::AnimationError;
using sakura::animation::Bone;
using sakura::animation::BoneKeyframe;
using sakura::animation::BoneTransform;
using sakura::animation::SkeletonClip;
using sakura::animation::SkeletalAnimator;
using sakura::animation::SkeletalMesh;
using sakura::animation::SkeletalMeshComponent;
using sakura::animation::SkinnedVertex;
using sakura::scene::SceneError;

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
bool animation_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const AnimationError&) {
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

SkeletalMeshComponent skinned_triangle_component() {
  const Mesh triangle = Mesh::triangle();
  std::vector<SkinnedVertex> vertices;
  vertices.reserve(triangle.vertices.size());
  for (const auto& source : triangle.vertices) {
    SkinnedVertex vertex;
    vertex.position = source.position;
    vertex.normal = source.normal;
    vertex.uv = source.uv;
    vertex.influences = {{0, 1.0F}};
    vertices.push_back(std::move(vertex));
  }
  SkeletalMesh mesh({Bone{"root", -1, glm::mat4(1.0F)}}, std::move(vertices));
  return SkeletalMeshComponent(std::move(mesh), triangle.indices);
}

void add_skeletal_triangle(Scene& scene, sakura::scene::Entity entity,
                           const glm::vec4& color) {
  scene.add_component<Transform>(entity);
  scene.add_component<SkeletalMeshComponent>(entity, skinned_triangle_component());
  MaterialComponent material;
  material.base_color = color;
  material.unlit = true;
  scene.add_component<MaterialComponent>(entity, material);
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

  material.toon.enabled = true;
  material.toon.ramp = sakura::scene::ToonRamp::TwoStep;
  material.toon.shadow_color = glm::vec3(0.0F);
  material.toon.highlight_color = glm::vec3(1.0F);
  material.toon.specular_strength = 0.0F;
  material.toon.rim_strength = 0.0F;
  bridge.render_with_options(scene, target, options);
  SAKURA_CHECK(near(target.color[pixel(32, 16, 16)].x, 0.5F, 0.002F));
}

void scene_lights_cross_bridge() {
  Scene scene("Scene lights");
  const auto mesh_entity = scene.create_entity("Triangle");
  add_triangle(scene, mesh_entity, {0.5F, 0.5F, 0.5F, 1.0F});
  auto& material = scene.get_component<MaterialComponent>(mesh_entity);
  material.unlit = false;
  material.roughness = 1.0F;
  material.metallic = 0.0F;
  material.toon.enabled = true;
  material.toon.ramp = sakura::scene::ToonRamp::TwoStep;
  material.toon.shadow_color = glm::vec3(0.0F);
  material.toon.highlight_color = glm::vec3(1.0F);
  material.toon.specular_strength = 0.0F;
  material.toon.rim_strength = 0.0F;
  const auto camera_entity = scene.create_entity("Camera");
  add_camera(scene, camera_entity);

  const auto light_entity = scene.create_entity("Scene light");
  LightComponent scene_light;
  scene_light.type = sakura::scene::LightType::Directional;
  scene_light.direction = {0.0F, 0.0F, 1.0F};
  scene.add_component<LightComponent>(light_entity, scene_light);

  SoftwareRenderer renderer;
  SceneRenderer bridge(renderer);
  RenderTarget target(32, 32);
  RenderOptions options;
  options.ambient = glm::vec3(0.0F);
  Light opposing_light;
  opposing_light.direction = {0.0F, 0.0F, -1.0F};
  options.lights = {opposing_light};

  // The Scene light contributes the lit band; the explicit opposing light does not.
  bridge.render_with_options(scene, target, options);
  SAKURA_CHECK(near(target.color[pixel(32, 16, 16)].x, 0.5F, 0.002F));

  scene.get_component<LightComponent>(light_entity).active = false;
  bridge.render_with_options(scene, target, options);
  SAKURA_CHECK(near(target.color[pixel(32, 16, 16)].x, 0.0F, 0.002F));

  auto& updated_light = scene.get_component<LightComponent>(light_entity);
  updated_light.active = true;
  updated_light.type = sakura::scene::LightType::Point;
  updated_light.position = {0.0F, 0.0F, 1.0F};
  updated_light.range = 10.0F;
  options.lights.clear();
  bridge.render_with_options(scene, target, options);
  // Distance 1 with range 10 gives 0.9 linear attenuation.
  SAKURA_CHECK(near(target.color[pixel(32, 16, 16)].x, 0.45F, 0.002F));

  updated_light.type = sakura::scene::LightType::Directional;
  updated_light.direction = {0.0F, 0.0F, 1.0F};
  updated_light.intensity = 0.0F;
  bridge.render(scene, target);
  // An active Scene light selects the explicit path even at zero intensity;
  // the legacy directional light must not be used as a fallback.
  SAKURA_CHECK(near(target.color[pixel(32, 16, 16)].x, 0.0F, 0.002F));

  updated_light.range = 0.0F;
  SAKURA_CHECK(renderer_error_from([&] { bridge.render(scene, target); }));
}

void scene_skinned_render_path_and_updates() {
  Scene scene("Skinned renderer path");
  const auto mesh_entity = scene.create_entity("Skinned triangle");
  add_skeletal_triangle(scene, mesh_entity, {0.0F, 1.0F, 0.0F, 1.0F});
  const auto camera_entity = scene.create_entity("Camera");
  add_camera(scene, camera_entity);

  SoftwareRenderer renderer;
  SceneRenderer bridge(renderer);
  RenderTarget target(32, 32);
  bridge.render(scene, target, {0.0F, 0.0F, 0.0F, 1.0F});
  SAKURA_CHECK(bridge.draw_count() == 1U);
  SAKURA_CHECK(renderer.mesh_count() == 1U);
  SAKURA_CHECK(near(target.color[pixel(32, 16, 16)].y, 1.0F));

  auto& skeletal = scene.get_component<SkeletalMeshComponent>(mesh_entity);
  SkeletonClip clip("move", 1.0F, false);
  clip.set_track("root", {
      BoneKeyframe{0.0F, BoneTransform{}},
      BoneKeyframe{1.0F, BoneTransform{glm::vec3(2.0F, 0.0F, 0.0F),
                                      glm::quat(1.0F, 0.0F, 0.0F, 0.0F),
                                      glm::vec3(1.0F)}},
  });
  SkeletalAnimator animator;
  animator.play(skeletal.mesh, clip);
  SAKURA_CHECK(animator.update(1.0F) == 1U);
  bridge.render(scene, target);
  SAKURA_CHECK(bridge.draw_count() == 1U);
  SAKURA_CHECK(renderer.mesh_count() == 1U);
  SAKURA_CHECK(near(target.color[pixel(32, 16, 16)].y, 0.0F));

  skeletal.visible = false;
  bridge.render(scene, target);
  SAKURA_CHECK(bridge.draw_count() == 0U);
  SAKURA_CHECK(renderer.mesh_count() == 0U);
  SAKURA_CHECK(renderer.material_count() == 0U);
  skeletal.visible = true;

  // The current Scene format rejects unsupported components instead of
  // silently dropping skeletal data.
  SAKURA_CHECK(scene_error_from([&] { (void)scene.to_json(); }));
  bridge.render(scene, target);
  SAKURA_CHECK(bridge.draw_count() == 1U);
}

void scene_skinned_render_validation() {
  {
    Scene scene("Ambiguous mesh components");
    const auto entity = scene.create_entity();
    add_skeletal_triangle(scene, entity, {1.0F, 0.0F, 0.0F, 1.0F});
    scene.add_component<MeshComponent>(entity, triangle_component());
    const auto camera = scene.create_entity();
    add_camera(scene, camera);
    SoftwareRenderer renderer;
    SceneRenderer bridge(renderer);
    RenderTarget target(8, 8);
    SAKURA_CHECK(renderer_error_from([&] { bridge.render(scene, target); }));
  }
  {
    Scene scene("Invalid skinned indices");
    const auto entity = scene.create_entity();
    add_skeletal_triangle(scene, entity, {1.0F, 0.0F, 0.0F, 1.0F});
    scene.get_component<SkeletalMeshComponent>(entity).indices = {99};
    const auto camera = scene.create_entity();
    add_camera(scene, camera);
    SoftwareRenderer renderer;
    SceneRenderer bridge(renderer);
    RenderTarget target(8, 8);
    SAKURA_CHECK(renderer_error_from([&] { bridge.render(scene, target); }));
  }
  {
    auto component = skinned_triangle_component();
    SAKURA_CHECK(animation_error_from([&] {
      SkeletalMeshComponent invalid(std::move(component.mesh), {});
    }));
  }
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
  sakura::testing::run_test("renderer scene lights cross the bridge", scene_lights_cross_bridge,
                            failures);
  sakura::testing::run_test("renderer scene skinned path and updates",
                            scene_skinned_render_path_and_updates, failures);
  sakura::testing::run_test("renderer scene skinned validation",
                            scene_skinned_render_validation, failures);
  sakura::testing::run_test("renderer scene validation and recycled entities",
                            scene_render_validation_and_recycled_entities, failures);
  return failures == 0 ? 0 : 1;
}
