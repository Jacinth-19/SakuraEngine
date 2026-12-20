#include "sakura/renderer/renderer.hpp"

#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include "test_framework.hpp"

namespace {

using sakura::renderer::Camera;
using sakura::renderer::DrawCommand;
using sakura::renderer::Material;
using sakura::renderer::Mesh;
using sakura::renderer::RenderTarget;
using sakura::renderer::RendererError;
using sakura::renderer::SoftwareRenderer;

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

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("renderer validation and resource lifecycle",
                            validation_and_resource_lifecycle, failures);
  sakura::testing::run_test("renderer software triangle depth and draw order",
                            software_triangle_depth_and_draw_order, failures);
  return failures == 0 ? 0 : 1;
}
