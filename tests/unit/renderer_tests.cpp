#include "sakura/renderer/renderer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include "test_framework.hpp"

namespace {

using sakura::renderer::Camera;
using sakura::renderer::DrawCommand;
using sakura::renderer::Light;
using sakura::renderer::LightType;
using sakura::renderer::Material;
using sakura::renderer::Mesh;
using sakura::renderer::RenderOptions;
using sakura::renderer::RenderTarget;
using sakura::renderer::RendererError;
using sakura::renderer::SoftwareRenderer;
using sakura::renderer::Texture;
using sakura::renderer::ToonRamp;
using sakura::renderer::ToneMapping;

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

Mesh constant_uv_mesh(float u, float v) {
  Mesh mesh = Mesh::triangle();
  for (auto& vertex : mesh.vertices) {
    vertex.uv = {u, v};
  }
  return mesh;
}

glm::vec4 render_toon_pixel(Material material, const Mesh& mesh,
                            const glm::vec3& light_direction, float intensity = 1.0F) {
  SoftwareRenderer renderer;
  const auto mesh_id = renderer.add_mesh(mesh);
  const auto material_id = renderer.add_material(material);
  Camera camera;
  camera.aspect_ratio = 1.0F;
  RenderTarget target(32, 32);
  RenderOptions options;
  options.ambient = glm::vec3(0.0F);
  Light light;
  light.direction = light_direction;
  light.intensity = intensity;
  options.lights = {light};
  renderer.render_with_options(camera, {DrawCommand{mesh_id, material_id, glm::mat4(1.0F)}},
                               target, options);
  return target.color[pixel(32, 16, 16)];
}

float srgb_encode(float value) {
  value = std::clamp(value, 0.0F, 1.0F);
  return value <= 0.0031308F ? value * 12.92F
                             : 1.055F * std::pow(value, 1.0F / 2.4F) - 0.055F;
}

void validation_and_resource_lifecycle() {
  Mesh mesh = Mesh::triangle();
  mesh.validate();
  const auto invalid_index = mesh;
  auto bad_mesh = invalid_index;
  bad_mesh.indices[0] = 99U;
  SAKURA_CHECK(renderer_error_from([&] { bad_mesh.validate(); }));
  SAKURA_CHECK(renderer_error_from([] { Mesh empty; empty.validate(); }));

  Material material;
  material.base_color.a = 2.0F;
  SAKURA_CHECK(renderer_error_from([&] { material.validate(); }));
  Camera camera;
  camera.near_plane = 0.0F;
  SAKURA_CHECK(renderer_error_from([&] { camera.validate(); }));
  camera = Camera{};
  camera.up = camera.forward;
  SAKURA_CHECK(renderer_error_from([&] { camera.validate(); }));

  SAKURA_CHECK(renderer_error_from([] { RenderTarget target(0, 4); }));
  RenderTarget target(4, 4);
  target.validate();
  SAKURA_CHECK(target.color.size() == 16U);
  SAKURA_CHECK(target.depth.size() == 16U);
  target.color.pop_back();
  SAKURA_CHECK(renderer_error_from([&] { target.validate(); }));

  SoftwareRenderer renderer;
  const auto mesh_id = renderer.add_mesh(Mesh::triangle());
  Material material_default;
  material_default.unlit = true;
  const auto material_id = renderer.add_material(material_default);
  SAKURA_CHECK(renderer.mesh_count() == 1U);
  SAKURA_CHECK(renderer.material_count() == 1U);
  SAKURA_CHECK(renderer.remove_mesh(mesh_id));
  SAKURA_CHECK(!renderer.remove_mesh(mesh_id));
  SAKURA_CHECK(renderer.remove_material(material_id));
  SAKURA_CHECK(!renderer.remove_material(material_id));
  const auto next_mesh = renderer.add_mesh(Mesh::triangle());
  SAKURA_CHECK(next_mesh != mesh_id);
  renderer.clear();
  SAKURA_CHECK(renderer.mesh_count() == 0U);
  SAKURA_CHECK(renderer.material_count() == 0U);
}

void software_triangle_depth_and_draw_order() {
  SoftwareRenderer renderer;
  const auto mesh = renderer.add_mesh(Mesh::triangle());
  Material red;
  red.base_color = {1.0F, 0.0F, 0.0F, 1.0F};
  red.unlit = true;
  const auto red_material = renderer.add_material(red);
  Material green = red;
  green.base_color = {0.0F, 1.0F, 0.0F, 1.0F};
  const auto green_material = renderer.add_material(green);

  Camera camera;
  camera.aspect_ratio = 1.0F;
  camera.far_plane = 10.0F;
  RenderTarget target(32, 32);
  const DrawCommand near_red{mesh, red_material, glm::mat4(1.0F)};
  DrawCommand far_green{mesh, green_material, glm::mat4(1.0F)};
  far_green.transform = glm::translate(far_green.transform, glm::vec3(0.0F, 0.0F, -1.0F));

  renderer.render(camera, {near_red, far_green}, target, glm::vec4(0.0F, 0.0F, 0.0F, 1.0F));
  const auto center = pixel(32, 16, 16);
  SAKURA_CHECK(near(target.color[center].x, 1.0F));
  SAKURA_CHECK(near(target.color[center].y, 0.0F));
  SAKURA_CHECK(near(target.color[center].z, 0.0F));
  SAKURA_CHECK(std::isfinite(target.depth[center]));
  SAKURA_CHECK(target.depth[center] >= 0.0F && target.depth[center] <= 1.0F);
  const auto corner = pixel(32, 0, 0);
  SAKURA_CHECK(near(target.color[corner].x, 0.0F));
  SAKURA_CHECK(std::isinf(target.depth[corner]));

  renderer.render(camera, {far_green, near_red}, target, glm::vec4(0.0F));
  SAKURA_CHECK(near(target.color[center].x, 1.0F));
  SAKURA_CHECK(near(target.color[center].y, 0.0F));

  DrawCommand behind{mesh, red_material, glm::mat4(1.0F)};
  behind.transform = glm::translate(behind.transform, glm::vec3(0.0F, 0.0F, 3.0F));
  renderer.render(camera, {behind}, target, glm::vec4(0.0F, 0.0F, 0.0F, 1.0F));
  SAKURA_CHECK(near(target.color[center].x, 0.0F));
  SAKURA_CHECK(std::isinf(target.depth[center]));

  SAKURA_CHECK(renderer_error_from([&] {
    renderer.render(camera, {DrawCommand{9999U, red_material, glm::mat4(1.0F)}}, target);
  }));
  SAKURA_CHECK(renderer_error_from([&] {
    renderer.render(camera, {DrawCommand{mesh, 9999U, glm::mat4(1.0F)}}, target);
  }));
}

void texture_filtering_and_lifetime() {
  SoftwareRenderer renderer;
  Texture texture;
  texture.width = 2;
  texture.height = 1;
  texture.pixels = {{1.0F, 0.0F, 0.0F, 1.0F}, {0.0F, 1.0F, 0.0F, 1.0F}};
  const auto texture_id = renderer.add_texture(texture);
  SAKURA_CHECK(renderer.texture_count() == 1U);

  Material material;
  material.base_color = {1.0F, 1.0F, 1.0F, 1.0F};
  material.unlit = true;
  material.texture = texture_id;
  const auto material_id = renderer.add_material(material);
  SAKURA_CHECK(!renderer.remove_texture(texture_id));

  Camera camera;
  camera.aspect_ratio = 1.0F;
  RenderTarget target(32, 32);
  const auto nearest_mesh = renderer.add_mesh(constant_uv_mesh(0.25F, 0.25F));
  renderer.render(camera, {DrawCommand{nearest_mesh, material_id, glm::mat4(1.0F)}}, target);
  const auto center = pixel(32, 16, 16);
  SAKURA_CHECK(near(target.color[center].x, 1.0F));
  SAKURA_CHECK(near(target.color[center].y, 0.0F));

  const auto midpoint_mesh = renderer.add_mesh(constant_uv_mesh(0.5F, 0.5F));
  renderer.render(camera, {DrawCommand{midpoint_mesh, material_id, glm::mat4(1.0F)}}, target);
  SAKURA_CHECK(near(target.color[center].x, 0.0F));
  SAKURA_CHECK(near(target.color[center].y, 1.0F));
  texture.filter = Texture::Filter::Linear;
  const auto linear_texture = renderer.add_texture(texture);
  material.texture = linear_texture;
  const auto linear_material = renderer.add_material(material);
  renderer.render(camera, {DrawCommand{midpoint_mesh, linear_material, glm::mat4(1.0F)}}, target);
  SAKURA_CHECK(near(target.color[center].x, 0.5F, 0.001F));
  SAKURA_CHECK(near(target.color[center].y, 0.5F, 0.001F));
  SAKURA_CHECK(near(target.color[center].z, 0.0F, 0.001F));

  SAKURA_CHECK(renderer.remove_material(material_id));
  SAKURA_CHECK(renderer.remove_texture(texture_id));
  SAKURA_CHECK(!renderer.remove_texture(texture_id));
  SAKURA_CHECK(renderer.remove_material(linear_material));
  SAKURA_CHECK(renderer.remove_texture(linear_texture));

  Material dangling = material;
  dangling.texture = 999999U;
  const auto dangling_material = renderer.add_material(dangling);
  target.color[center] = {0.125F, 0.25F, 0.5F, 1.0F};
  SAKURA_CHECK(renderer_error_from([&] {
    renderer.render(camera, {DrawCommand{midpoint_mesh, dangling_material, glm::mat4(1.0F)}},
                   target);
  }));
  SAKURA_CHECK(near(target.color[center].x, 0.125F));
  SAKURA_CHECK(near(target.color[center].y, 0.25F));
}

void multi_light_and_post_processing() {
  SoftwareRenderer renderer;
  const auto mesh = renderer.add_mesh(Mesh::triangle());
  Material material;
  material.base_color = {0.5F, 0.5F, 0.5F, 1.0F};
  material.roughness = 1.0F;
  material.metallic = 0.0F;
  const auto material_id = renderer.add_material(material);
  Camera camera;
  camera.aspect_ratio = 1.0F;
  RenderTarget target(32, 32);
  const auto center = pixel(32, 16, 16);

  RenderOptions options;
  options.ambient = glm::vec3(0.0F);
  Light directional;
  directional.type = LightType::Directional;
  directional.direction = {0.0F, 0.0F, 1.0F};
  options.lights = {directional};
  renderer.render_with_options(camera, {DrawCommand{mesh, material_id, glm::mat4(1.0F)}}, target,
                               options);
  // Lambert .5 plus the small roughness-limited specular contribution .02.
  SAKURA_CHECK(near(target.color[center].x, 0.52F, 0.002F));

  Light point;
  point.type = LightType::Point;
  point.position = {0.0F, 0.0F, 1.0F};
  point.range = 2.0F;
  options.lights = {point};
  renderer.render_with_options(camera, {DrawCommand{mesh, material_id, glm::mat4(1.0F)}}, target,
                               options);
  // The point is one unit away with range two: half intensity/attenuation.
  SAKURA_CHECK(near(target.color[center].x, 0.26F, 0.002F));

  Material hdr;
  hdr.base_color = {2.0F, 0.5F, 0.0F, 1.0F};
  hdr.unlit = true;
  const auto hdr_material = renderer.add_material(hdr);
  options.lights.clear();
  options.ambient = glm::vec3(0.2F);
  options.tone_mapping = ToneMapping::Reinhard;
  options.output_srgb = true;
  renderer.render_with_options(camera, {DrawCommand{mesh, hdr_material, glm::mat4(1.0F)}}, target,
                               options);
  SAKURA_CHECK(near(target.color[center].x, srgb_encode(2.0F / 3.0F), 0.001F));
  SAKURA_CHECK(near(target.color[center].y, srgb_encode(1.0F / 3.0F), 0.001F));
  SAKURA_CHECK(near(target.color[center].z, 0.0F, 0.001F));
  SAKURA_CHECK(near(target.color[center].a, 1.0F));

  options.exposure = 0.0F;
  SAKURA_CHECK(renderer_error_from([&] {
    renderer.render_with_options(camera, {DrawCommand{mesh, hdr_material, glm::mat4(1.0F)}},
                                 target, options);
  }));
}

void toon_ramps_specular_and_rim() {
  Material material;
  material.base_color = {0.5F, 0.5F, 0.5F, 1.0F};
  material.roughness = 1.0F;
  material.toon.enabled = true;
  material.toon.ramp = ToonRamp::TwoStep;
  material.toon.shadow_color = glm::vec3(0.0F);
  material.toon.highlight_color = glm::vec3(1.0F);
  material.toon.specular_strength = 0.0F;
  material.toon.rim_strength = 0.0F;

  const auto lit = render_toon_pixel(material, Mesh::triangle(), {0.0F, 0.0F, 1.0F});
  SAKURA_CHECK(near(lit.x, 0.5F));
  const auto shadow = render_toon_pixel(material, Mesh::triangle(), {1.0F, 0.0F, 0.0F});
  SAKURA_CHECK(near(shadow.x, 0.0F));

  material.toon.ramp = ToonRamp::ThreeStep;
  const glm::vec3 half_light = glm::normalize(glm::vec3(1.7320508F, 0.0F, 1.0F));
  const auto middle = render_toon_pixel(material, Mesh::triangle(), half_light);
  SAKURA_CHECK(near(middle.x, 0.25F, 0.001F));
  material.toon.ramp = ToonRamp::FourStep;
  const auto four_band = render_toon_pixel(material, Mesh::triangle(), half_light);
  SAKURA_CHECK(near(four_band.x, 1.0F / 3.0F, 0.001F));

  material.toon.ramp = ToonRamp::TwoStep;
  material.toon.shadow_color = {0.2F, 0.4F, 0.6F};
  const auto tinted_shadow =
      render_toon_pixel(material, Mesh::triangle(), {1.0F, 0.0F, 0.0F});
  SAKURA_CHECK(near(tinted_shadow.x, 0.1F, 0.001F));
  SAKURA_CHECK(near(tinted_shadow.y, 0.2F, 0.001F));
  SAKURA_CHECK(near(tinted_shadow.z, 0.3F, 0.001F));

  material.toon.shadow_color = glm::vec3(0.0F);
  material.toon.specular_strength = 0.5F;
  material.toon.specular_color = {1.0F, 0.0F, 0.0F};
  const auto specular = render_toon_pixel(material, Mesh::triangle(), {0.0F, 0.0F, 1.0F});
  SAKURA_CHECK(near(specular.x, 1.0F, 0.001F));
  SAKURA_CHECK(near(specular.y, 0.5F, 0.001F));
  SAKURA_CHECK(near(specular.z, 0.5F, 0.001F));

  Material rim = material;
  rim.base_color = {0.0F, 0.0F, 0.0F, 1.0F};
  rim.toon.specular_strength = 0.0F;
  rim.toon.rim_strength = 0.5F;
  rim.toon.rim_color = {0.0F, 1.0F, 0.0F};
  rim.toon.rim_power = 2.0F;
  Mesh rim_mesh = Mesh::triangle();
  for (auto& vertex : rim_mesh.vertices) {
    vertex.normal = {1.0F, 0.0F, 0.0F};
  }
  const auto rim_pixel = render_toon_pixel(rim, rim_mesh, {0.0F, 0.0F, 1.0F}, 0.0F);
  SAKURA_CHECK(near(rim_pixel.y, 0.5F, 0.001F));

  Material invalid;
  invalid.toon.ramp = static_cast<ToonRamp>(99);
  SAKURA_CHECK(renderer_error_from([&] { invalid.validate(); }));
  invalid = Material{};
  invalid.toon.rim_power = 0.0F;
  SAKURA_CHECK(renderer_error_from([&] { invalid.validate(); }));
  invalid = Material{};
  invalid.toon.shadow_color = {-1.0F, 0.0F, 0.0F};
  SAKURA_CHECK(renderer_error_from([&] { invalid.validate(); }));
}

void expanded_validation() {
  Texture texture;
  SAKURA_CHECK(renderer_error_from([&] { texture.validate(); }));
  texture.width = 1;
  texture.height = 1;
  texture.pixels = {{1.0F, 1.0F, 1.0F, 2.0F}};
  SAKURA_CHECK(renderer_error_from([&] { texture.validate(); }));
  Material material;
  material.roughness = 2.0F;
  SAKURA_CHECK(renderer_error_from([&] { material.validate(); }));
  Light light;
  light.direction = {0.0F, 0.0F, 0.0F};
  SAKURA_CHECK(renderer_error_from([&] { light.validate(); }));
  RenderOptions options;
  options.exposure = std::numeric_limits<float>::quiet_NaN();
  SAKURA_CHECK(renderer_error_from([&] { options.validate(); }));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("renderer validation and resource lifecycle",
                            validation_and_resource_lifecycle, failures);
  sakura::testing::run_test("renderer software triangle depth and draw order",
                            software_triangle_depth_and_draw_order, failures);
  sakura::testing::run_test("renderer texture filtering and lifetime",
                            texture_filtering_and_lifetime, failures);
  sakura::testing::run_test("renderer multi-light and post-processing",
                            multi_light_and_post_processing, failures);
  sakura::testing::run_test("renderer original CPU toon ramps, specular, and rim",
                            toon_ramps_specular_and_rim, failures);
  sakura::testing::run_test("renderer expanded validation", expanded_validation, failures);
  return failures == 0 ? 0 : 1;
}
