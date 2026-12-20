#include "sakura/renderer/renderer.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include "test_framework.hpp"

namespace {

using sakura::renderer::AdvancedMaterialSettings;
using sakura::renderer::AdvancedToneMapping;
using sakura::renderer::Camera;
using sakura::renderer::DrawCommand;
using sakura::renderer::Light;
using sakura::renderer::Material;
using sakura::renderer::Mesh;
using sakura::renderer::PathTracingOptions;
using sakura::renderer::RenderOptions;
using sakura::renderer::RenderTarget;
using sakura::renderer::RendererError;
using sakura::renderer::SoftwareRenderer;
using sakura::renderer::SurfaceModel;
using sakura::renderer::TransparencyMode;
using sakura::renderer::Vertex;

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

glm::vec4 render_material_pixel(Material material, const Light& light) {
  SoftwareRenderer renderer;
  const auto mesh = renderer.add_mesh(Mesh::triangle());
  const auto material_id = renderer.add_material(material);
  Camera camera;
  camera.aspect_ratio = 1.0F;
  RenderTarget target(32, 32);
  RenderOptions options;
  options.ambient = glm::vec3(0.0F);
  options.lights = {light};
  renderer.render_with_options(camera, {DrawCommand{mesh, material_id, glm::mat4(1.0F)}}, target,
                               options);
  return target.color[pixel(32, 16, 16)];
}

double color_sum(const RenderTarget& target) {
  double result = 0.0;
  for (const glm::vec4& color : target.color) {
    result += static_cast<double>(color.x) + color.y + color.z;
  }
  return result;
}

Mesh closed_room_mesh() {
  Mesh mesh;
  auto add_face = [&mesh](const std::array<glm::vec3, 4>& positions,
                          const glm::vec3& normal) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& position : positions) {
      mesh.vertices.push_back(Vertex{position, normal, glm::vec2(0.0F)});
    }
    mesh.indices.insert(mesh.indices.end(),
                        {base, base + 1U, base + 2U, base, base + 2U, base + 3U});
  };
  add_face({glm::vec3(-1.0F, -1.0F, -1.0F), glm::vec3(1.0F, -1.0F, -1.0F),
            glm::vec3(1.0F, 1.0F, -1.0F), glm::vec3(-1.0F, 1.0F, -1.0F)},
           {0.0F, 0.0F, -1.0F});
  add_face({glm::vec3(-1.0F, -1.0F, 1.0F), glm::vec3(1.0F, -1.0F, 1.0F),
            glm::vec3(1.0F, 1.0F, 1.0F), glm::vec3(-1.0F, 1.0F, 1.0F)},
           {0.0F, 0.0F, 1.0F});
  add_face({glm::vec3(-1.0F, -1.0F, -1.0F), glm::vec3(-1.0F, -1.0F, 1.0F),
            glm::vec3(-1.0F, 1.0F, 1.0F), glm::vec3(-1.0F, 1.0F, -1.0F)},
           {-1.0F, 0.0F, 0.0F});
  add_face({glm::vec3(1.0F, -1.0F, -1.0F), glm::vec3(1.0F, -1.0F, 1.0F),
            glm::vec3(1.0F, 1.0F, 1.0F), glm::vec3(1.0F, 1.0F, -1.0F)},
           {1.0F, 0.0F, 0.0F});
  add_face({glm::vec3(-1.0F, -1.0F, -1.0F), glm::vec3(1.0F, -1.0F, -1.0F),
            glm::vec3(1.0F, -1.0F, 1.0F), glm::vec3(-1.0F, -1.0F, 1.0F)},
           {0.0F, -1.0F, 0.0F});
  add_face({glm::vec3(-1.0F, 1.0F, -1.0F), glm::vec3(1.0F, 1.0F, -1.0F),
            glm::vec3(1.0F, 1.0F, 1.0F), glm::vec3(-1.0F, 1.0F, 1.0F)},
           {0.0F, 1.0F, 0.0F});
  return mesh;
}

void advanced_material_validation_and_response() {
  Material standard;
  standard.base_color = {0.1F, 0.1F, 0.1F, 1.0F};
  standard.roughness = 1.0F;
  Light light;
  light.direction = {0.0F, 0.0F, 1.0F};

  Material hair = standard;
  hair.advanced.enabled = true;
  hair.advanced.model = SurfaceModel::Hair;
  hair.advanced.tangent = {1.0F, 0.0F, 0.0F};
  hair.advanced.hair_specular_strength = 1.0F;
  hair.advanced.subsurface_strength = 0.0F;
  const glm::vec4 standard_pixel = render_material_pixel(standard, light);
  const glm::vec4 hair_pixel = render_material_pixel(hair, light);
  SAKURA_CHECK(hair_pixel.x > standard_pixel.x + 0.01F);

  Material skin = standard;
  skin.base_color = {0.2F, 0.4F, 0.6F, 1.0F};
  skin.advanced.enabled = true;
  skin.advanced.model = SurfaceModel::Skin;
  skin.advanced.subsurface_strength = 1.0F;
  skin.advanced.subsurface_color = {1.0F, 0.2F, 0.1F};
  Light back_light;
  back_light.direction = {0.0F, 0.0F, -1.0F};
  Material standard_skin = skin;
  standard_skin.advanced.enabled = false;
  const glm::vec4 standard_back = render_material_pixel(standard_skin, back_light);
  const glm::vec4 skin_back = render_material_pixel(skin, back_light);
  SAKURA_CHECK(skin_back.x > standard_back.x + 0.01F);

  Material fabric = standard;
  fabric.base_color = {0.0F, 0.0F, 0.0F, 1.0F};
  fabric.advanced.enabled = true;
  fabric.advanced.model = SurfaceModel::Fabric;
  fabric.advanced.tangent = {1.0F, 0.0F, 0.0F};
  fabric.advanced.sheen_strength = 1.0F;
  fabric.advanced.sheen_color = {0.0F, 1.0F, 0.0F};
  fabric.advanced.sheen_roughness = 0.9F;
  Light fabric_light;
  fabric_light.direction = glm::normalize(glm::vec3(1.0F, 0.0F, 0.1F));
  Material standard_fabric_material = fabric;
  standard_fabric_material.advanced.enabled = false;
  const glm::vec4 standard_fabric = render_material_pixel(standard_fabric_material, fabric_light);
  const glm::vec4 fabric_pixel = render_material_pixel(fabric, fabric_light);
  SAKURA_CHECK(fabric_pixel.y > 0.0F);
  SAKURA_CHECK(fabric_pixel.y >= standard_fabric.y);

  Material invalid;
  invalid.advanced.enabled = true;
  invalid.advanced.model = static_cast<SurfaceModel>(99);
  SAKURA_CHECK(renderer_error_from([&] { invalid.validate(); }));
  invalid = Material{};
  invalid.advanced.enabled = true;
  invalid.advanced.model = SurfaceModel::Hair;
  invalid.advanced.tangent = glm::vec3(0.0F);
  SAKURA_CHECK(renderer_error_from([&] { invalid.validate(); }));
  invalid = Material{};
  invalid.advanced.anisotropy = 2.0F;
  SAKURA_CHECK(renderer_error_from([&] { invalid.validate(); }));
}

void transparency_modes_are_order_independent_when_requested() {
  SoftwareRenderer renderer;
  const auto mesh = renderer.add_mesh(Mesh::triangle());
  Material red;
  red.unlit = true;
  red.base_color = {1.0F, 0.0F, 0.0F, 0.5F};
  const auto red_material = renderer.add_material(red);
  Material green = red;
  green.base_color = {0.0F, 1.0F, 0.0F, 0.5F};
  const auto green_material = renderer.add_material(green);
  DrawCommand near_red{mesh, red_material, glm::mat4(1.0F)};
  DrawCommand far_green{mesh, green_material,
                        glm::translate(glm::mat4(1.0F), glm::vec3(0.0F, 0.0F, -1.0F))};
  Camera camera;
  camera.aspect_ratio = 1.0F;
  RenderTarget first(32, 32);
  RenderTarget second(32, 32);
  RenderOptions options;
  options.transparency = TransparencyMode::WeightedBlendedOIT;
  renderer.render_with_options(camera, {near_red, far_green}, first, options,
                               glm::vec4(0.0F, 0.0F, 0.0F, 1.0F));
  renderer.render_with_options(camera, {far_green, near_red}, second, options,
                               glm::vec4(0.0F, 0.0F, 0.0F, 1.0F));
  const auto center = pixel(32, 16, 16);
  SAKURA_CHECK(first.color[center].x > 0.0F);
  SAKURA_CHECK(first.color[center].y > 0.0F);
  SAKURA_CHECK(near(first.color[center].x, second.color[center].x, 0.0001F));
  SAKURA_CHECK(near(first.color[center].y, second.color[center].y, 0.0001F));
  SAKURA_CHECK(near(first.color[center].z, second.color[center].z, 0.0001F));

  RenderOptions blend_options;
  blend_options.transparency = TransparencyMode::AlphaBlend;
  RenderTarget blended(32, 32);
  renderer.render_with_options(camera, {near_red, far_green}, blended, blend_options,
                               glm::vec4(0.0F, 0.0F, 0.0F, 1.0F));
  SAKURA_CHECK(blended.color[center].x > 0.0F);
  SAKURA_CHECK(blended.color[center].y > 0.0F);

  RenderTarget original(32, 32);
  renderer.render_with_options(camera, {near_red, far_green}, original, RenderOptions{},
                               glm::vec4(0.0F, 0.0F, 0.0F, 1.0F));
  SAKURA_CHECK(near(original.color[center].x, 1.0F));
  SAKURA_CHECK(near(original.color[center].a, 0.5F));
  SAKURA_CHECK(std::isfinite(original.depth[center]));
}

RenderTarget render_hdr_with_options(RenderOptions options) {
  SoftwareRenderer renderer;
  const auto mesh = renderer.add_mesh(Mesh::triangle());
  Material hdr;
  hdr.unlit = true;
  hdr.base_color = {4.0F, 1.0F, 0.5F, 1.0F};
  const auto material = renderer.add_material(hdr);
  Camera camera;
  camera.aspect_ratio = 1.0F;
  RenderTarget target(32, 32);
  renderer.render_with_options(camera, {DrawCommand{mesh, material, glm::mat4(1.0F)}}, target,
                               options, glm::vec4(0.0F));
  return target;
}

void post_processing_effects_are_real() {
  RenderOptions plain_options;
  const RenderTarget plain = render_hdr_with_options(plain_options);
  RenderOptions bloom_options = plain_options;
  bloom_options.bloom_strength = 0.5F;
  bloom_options.bloom_threshold = 0.1F;
  bloom_options.bloom_radius = 2.0F;
  const RenderTarget bloomed = render_hdr_with_options(bloom_options);
  SAKURA_CHECK(color_sum(bloomed) > color_sum(plain));

  RenderOptions exposure_options = plain_options;
  exposure_options.automatic_exposure = true;
  const RenderTarget exposed = render_hdr_with_options(exposure_options);
  const auto center = pixel(32, 16, 16);
  SAKURA_CHECK(!near(exposed.color[center].x, plain.color[center].x, 0.0001F));

  RenderOptions volumetric_options = plain_options;
  volumetric_options.bloom_threshold = 0.1F;
  volumetric_options.volumetric_strength = 0.5F;
  volumetric_options.volumetric_radius = 0.5F;
  const RenderTarget volumetric = render_hdr_with_options(volumetric_options);
  SAKURA_CHECK(color_sum(volumetric) > color_sum(plain));

  for (const AdvancedToneMapping mode : {AdvancedToneMapping::GranTurismo,
                                         AdvancedToneMapping::FilmicACES}) {
    RenderOptions tone_options = plain_options;
    tone_options.advanced_tone_mapping = mode;
    const RenderTarget toned = render_hdr_with_options(tone_options);
    SAKURA_CHECK(std::isfinite(toned.color[center].x));
    SAKURA_CHECK(std::isfinite(toned.color[center].y));
    SAKURA_CHECK(std::isfinite(toned.color[center].z));
    SAKURA_CHECK(toned.color[center].x >= 0.0F);
  }

  RenderOptions invalid = plain_options;
  invalid.bloom_radius = 1000.0F;
  SAKURA_CHECK(renderer_error_from([&] { invalid.validate(); }));
  invalid = plain_options;
  invalid.volumetric_light_uv = {2.0F, 0.0F};
  SAKURA_CHECK(renderer_error_from([&] { invalid.validate(); }));
}

void path_tracing_emission_determinism_and_validation() {
  SoftwareRenderer renderer;
  const auto mesh = renderer.add_mesh(Mesh::triangle());
  Material emissive;
  emissive.base_color = {0.0F, 0.0F, 0.0F, 1.0F};
  emissive.emissive = {0.4F, 0.2F, 0.1F};
  const auto emissive_material = renderer.add_material(emissive);
  Camera camera;
  camera.aspect_ratio = 1.0F;
  PathTracingOptions path_options;
  path_options.samples_per_pixel = 1;
  path_options.max_bounces = 1;
  path_options.ambient = glm::vec3(0.0F);
  path_options.seed = 7;
  RenderOptions options;
  options.ambient = glm::vec3(0.0F);
  RenderTarget emitted(16, 16);
  renderer.path_trace(camera, {DrawCommand{mesh, emissive_material, glm::mat4(1.0F)}}, emitted,
                      path_options, options);
  const auto center = pixel(16, 8, 8);
  SAKURA_CHECK(near(emitted.color[center].x, 0.4F, 0.001F));
  SAKURA_CHECK(near(emitted.color[center].y, 0.2F, 0.001F));
  SAKURA_CHECK(near(emitted.color[center].z, 0.1F, 0.001F));

  Material diffuse;
  diffuse.base_color = {0.5F, 0.5F, 0.5F, 1.0F};
  const auto diffuse_material = renderer.add_material(diffuse);
  path_options.samples_per_pixel = 4;
  path_options.max_bounces = 3;
  path_options.ambient = glm::vec3(0.05F);
  path_options.seed = 42;
  Light light;
  light.direction = {0.0F, 0.0F, 1.0F};
  light.intensity = 0.5F;
  options.lights = {light};
  RenderTarget first(16, 16);
  RenderTarget second(16, 16);
  const std::vector<DrawCommand> commands{
      DrawCommand{mesh, diffuse_material, glm::mat4(1.0F)}};
  renderer.path_trace(camera, commands, first, path_options, options);
  renderer.path_trace(camera, commands, second, path_options, options);
  for (std::size_t index = 0; index < first.color.size(); ++index) {
    SAKURA_CHECK(near(first.color[index].x, second.color[index].x, 0.000001F));
    SAKURA_CHECK(near(first.color[index].y, second.color[index].y, 0.000001F));
    SAKURA_CHECK(near(first.color[index].z, second.color[index].z, 0.000001F));
  }

  SoftwareRenderer alpha_renderer;
  const auto alpha_mesh = alpha_renderer.add_mesh(Mesh::triangle());
  Material invisible;
  invisible.unlit = true;
  invisible.base_color = {1.0F, 0.0F, 0.0F, 0.0F};
  const auto invisible_material = alpha_renderer.add_material(invisible);
  Material green_emissive;
  green_emissive.unlit = true;
  green_emissive.base_color = {0.0F, 0.0F, 0.0F, 1.0F};
  green_emissive.emissive = {0.0F, 0.8F, 0.2F};
  const auto green_material = alpha_renderer.add_material(green_emissive);
  const std::vector<DrawCommand> alpha_commands{
      DrawCommand{alpha_mesh, invisible_material, glm::mat4(1.0F)},
      DrawCommand{alpha_mesh, green_material,
                  glm::translate(glm::mat4(1.0F), glm::vec3(0.0F, 0.0F, -1.0F))},
  };
  PathTracingOptions alpha_path_options;
  alpha_path_options.samples_per_pixel = 1;
  alpha_path_options.max_bounces = 1;
  alpha_path_options.ambient = glm::vec3(0.0F);
  alpha_path_options.seed = 5;
  RenderOptions alpha_options;
  alpha_options.ambient = glm::vec3(0.0F);
  RenderTarget alpha_target(16, 16);
  alpha_renderer.path_trace(camera, alpha_commands, alpha_target, alpha_path_options,
                            alpha_options);
  SAKURA_CHECK(near(alpha_target.color[pixel(16, 8, 8)].y, 0.8F, 0.001F));
  SAKURA_CHECK(near(alpha_target.color[pixel(16, 8, 8)].x, 0.0F, 0.001F));

  RenderTarget transparent_background(16, 16);
  alpha_renderer.path_trace(camera, {DrawCommand{alpha_mesh, invisible_material, glm::mat4(1.0F)}},
                            transparent_background, alpha_path_options, alpha_options,
                            glm::vec4(0.1F, 0.2F, 0.3F, 0.4F));
  SAKURA_CHECK(near(transparent_background.color[pixel(16, 8, 8)].x, 0.1F, 0.001F));
  SAKURA_CHECK(near(transparent_background.color[pixel(16, 8, 8)].y, 0.2F, 0.001F));
  SAKURA_CHECK(near(transparent_background.color[pixel(16, 8, 8)].z, 0.3F, 0.001F));

  Camera clipped_camera = camera;
  clipped_camera.far_plane = 2.0F;
  RenderTarget clipped_target(16, 16);
  alpha_renderer.path_trace(
      clipped_camera,
      {DrawCommand{alpha_mesh, green_material,
                   glm::translate(glm::mat4(1.0F), glm::vec3(0.0F, 0.0F, -3.0F))}},
      clipped_target, alpha_path_options, alpha_options,
      glm::vec4(0.1F, 0.2F, 0.3F, 0.4F));
  SAKURA_CHECK(near(clipped_target.color[pixel(16, 8, 8)].x, 0.1F, 0.001F));
  SAKURA_CHECK(near(clipped_target.color[pixel(16, 8, 8)].y, 0.2F, 0.001F));
  SAKURA_CHECK(near(clipped_target.color[pixel(16, 8, 8)].z, 0.3F, 0.001F));

  RenderOptions indirect_options;
  Light zero_light;
  zero_light.intensity = 0.0F;
  indirect_options.lights = {zero_light};
  PathTracingOptions indirect_path_options;
  indirect_path_options.samples_per_pixel = 1;
  indirect_path_options.max_bounces = 1;
  indirect_path_options.ambient = glm::vec3(0.0F);
  indirect_path_options.seed = 23;
  RenderTarget indirect_target(16, 16);
  renderer.path_trace(camera, {DrawCommand{mesh, diffuse_material, glm::mat4(1.0F)}},
                      indirect_target, indirect_path_options, indirect_options,
                      glm::vec4(0.2F, 0.4F, 0.6F, 1.0F));
  SAKURA_CHECK(near(indirect_target.color[pixel(16, 8, 8)].x, 0.1F, 0.001F));
  SAKURA_CHECK(near(indirect_target.color[pixel(16, 8, 8)].y, 0.2F, 0.001F));
  SAKURA_CHECK(near(indirect_target.color[pixel(16, 8, 8)].z, 0.3F, 0.001F));

  RenderTarget background(4, 4);
  renderer.path_trace(camera, {}, background, path_options, options,
                      glm::vec4(0.1F, 0.2F, 0.3F, 0.4F));
  SAKURA_CHECK(near(background.color[0].x, 0.1F));
  SAKURA_CHECK(near(background.color[0].y, 0.2F));
  SAKURA_CHECK(near(background.color[0].z, 0.3F));

  SoftwareRenderer room_renderer;
  const auto room_mesh = room_renderer.add_mesh(closed_room_mesh());
  Material room_material;
  room_material.base_color = {1.0F, 1.0F, 1.0F, 1.0F};
  room_material.emissive = {1.0F, 1.0F, 1.0F};
  room_material.roughness = 1.0F;
  room_material.double_sided = true;
  const auto room_material_id = room_renderer.add_material(room_material);
  Camera room_camera;
  room_camera.position = {0.0F, 0.0F, 0.0F};
  room_camera.aspect_ratio = 1.0F;
  RenderOptions room_options;
  room_options.lights = {zero_light};
  PathTracingOptions room_path_options;
  room_path_options.samples_per_pixel = 2048;
  room_path_options.max_bounces = 4;
  room_path_options.ambient = glm::vec3(0.0F);
  room_path_options.seed = 91;
  room_path_options.russian_roulette = 1.0F;
  RenderTarget room_full(1, 1);
  RenderTarget room_roulette(1, 1);
  const std::vector<DrawCommand> room_commands{
      DrawCommand{room_mesh, room_material_id, glm::mat4(1.0F)}};
  room_renderer.path_trace(room_camera, room_commands, room_full, room_path_options, room_options);
  room_path_options.russian_roulette = 0.5F;
  room_renderer.path_trace(room_camera, room_commands, room_roulette, room_path_options,
                           room_options);
  // An uninterrupted path collects five units. With compensation, roulette
  // outcomes 3, 5, and 9 have the same expected value; without it they do not.
  SAKURA_CHECK(near(room_full.color[0].x, 5.0F, 0.001F));
  SAKURA_CHECK(near(room_roulette.color[0].x, 5.0F, 0.6F));

  path_options.samples_per_pixel = 0;
  SAKURA_CHECK(renderer_error_from([&] {
    renderer.path_trace(camera, commands, first, path_options, options);
  }));
  path_options.samples_per_pixel = 1;
  RenderTarget unchanged(4, 4);
  unchanged.color[0] = {0.7F, 0.8F, 0.9F, 1.0F};
  SAKURA_CHECK(renderer_error_from([&] {
    renderer.path_trace(camera, {DrawCommand{9999U, diffuse_material, glm::mat4(1.0F)}}, unchanged,
                        path_options, options);
  }));
  SAKURA_CHECK(near(unchanged.color[0].x, 0.7F));

  const float huge = 3.0e38F;
  const glm::mat4 huge_transform =
      glm::translate(glm::mat4(1.0F), glm::vec3(huge)) *
      glm::scale(glm::mat4(1.0F), glm::vec3(huge));
  RenderTarget invalid_transform_target(4, 4);
  invalid_transform_target.color[0] = {0.7F, 0.8F, 0.9F, 1.0F};
  SAKURA_CHECK(renderer_error_from([&] {
    renderer.path_trace(camera, {DrawCommand{mesh, diffuse_material, huge_transform}},
                        invalid_transform_target, path_options, options);
  }));
  SAKURA_CHECK(near(invalid_transform_target.color[0].x, 0.7F));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("advanced renderer validation and material response",
                            advanced_material_validation_and_response, failures);
  sakura::testing::run_test("advanced renderer transparency modes",
                            transparency_modes_are_order_independent_when_requested, failures);
  sakura::testing::run_test("advanced renderer post-processing effects",
                            post_processing_effects_are_real, failures);
  sakura::testing::run_test("advanced renderer CPU path tracing",
                            path_tracing_emission_determinism_and_validation, failures);
  return failures == 0 ? 0 : 1;
}
