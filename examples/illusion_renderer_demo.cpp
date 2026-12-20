#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include <glm/gtc/matrix_transform.hpp>

#include "sakura/renderer/renderer.hpp"

namespace {

using sakura::renderer::AdvancedToneMapping;
using sakura::renderer::Camera;
using sakura::renderer::DrawCommand;
using sakura::renderer::Light;
using sakura::renderer::Material;
using sakura::renderer::Mesh;
using sakura::renderer::PathTracingOptions;
using sakura::renderer::RenderOptions;
using sakura::renderer::RenderTarget;
using sakura::renderer::SoftwareRenderer;
using sakura::renderer::SurfaceModel;
using sakura::renderer::TransparencyMode;

std::uint8_t linear_to_srgb(float value) {
  value = std::clamp(value, 0.0F, 1.0F);
  const float encoded = value <= 0.0031308F
                            ? value * 12.92F
                            : 1.055F * std::pow(value, 1.0F / 2.4F) - 0.055F;
  return static_cast<std::uint8_t>(std::lround(encoded * 255.0F));
}

bool write_ppm(const std::filesystem::path& path, const RenderTarget& target) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output) {
    std::cerr << "cannot open capture: " << path << '\n';
    return false;
  }
  output << "P6\n" << target.width << ' ' << target.height << "\n255\n";
  std::array<unsigned char, 3> rgb{};
  for (const glm::vec4& color : target.color) {
    rgb = {linear_to_srgb(color.x), linear_to_srgb(color.y), linear_to_srgb(color.z)};
    output.write(reinterpret_cast<const char*>(rgb.data()), 3);
  }
  if (!output) {
    std::cerr << "cannot write capture: " << path << '\n';
    return false;
  }
  return true;
}

glm::mat4 placement(float x, float y, float z, float scale) {
  return glm::translate(glm::mat4(1.0F), glm::vec3(x, y, z)) *
         glm::scale(glm::mat4(1.0F), glm::vec3(scale));
}

}  // namespace

int main(int argc, char** argv) {
  const std::filesystem::path raster_output =
      argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path("illusion_raster.ppm");
  const std::filesystem::path path_output =
      argc > 2 ? std::filesystem::path(argv[2]) : std::filesystem::path();
  try {
    SoftwareRenderer renderer;
    const auto mesh = renderer.add_mesh(Mesh::triangle());

    Material skin;
    skin.base_color = {0.65F, 0.25F, 0.18F, 1.0F};
    skin.roughness = 0.45F;
    skin.advanced.enabled = true;
    skin.advanced.model = SurfaceModel::Skin;
    skin.advanced.subsurface_strength = 0.4F;
    skin.advanced.subsurface_color = {1.0F, 0.35F, 0.2F};
    skin.advanced.subsurface_radius = {1.0F, 0.4F, 0.2F};
    const auto skin_material = renderer.add_material(skin);

    Material hair;
    hair.base_color = {0.9F, 0.1F, 0.2F, 0.45F};
    hair.roughness = 0.3F;
    hair.double_sided = true;
    hair.advanced.enabled = true;
    hair.advanced.model = SurfaceModel::Hair;
    hair.advanced.tangent = {1.0F, 0.0F, 0.0F};
    hair.advanced.hair_specular_strength = 0.8F;
    const auto hair_material = renderer.add_material(hair);

    Material fabric;
    fabric.base_color = {0.1F, 0.5F, 0.8F, 0.35F};
    fabric.roughness = 0.6F;
    fabric.double_sided = true;
    fabric.advanced.enabled = true;
    fabric.advanced.model = SurfaceModel::Fabric;
    fabric.advanced.tangent = {1.0F, 0.0F, 0.0F};
    fabric.advanced.anisotropy = 0.6F;
    fabric.advanced.sheen_strength = 0.5F;
    fabric.advanced.sheen_color = {0.4F, 0.8F, 1.0F};
    const auto fabric_material = renderer.add_material(fabric);

    const std::vector<DrawCommand> commands{
        DrawCommand{mesh, hair_material, placement(0.65F, 0.1F, 0.0F, 0.85F)},
        DrawCommand{mesh, fabric_material, placement(0.0F, -0.15F, -0.25F, 0.75F)},
        DrawCommand{mesh, skin_material, placement(-0.65F, 0.0F, -0.6F, 0.9F)},
    };
    Camera camera;
    camera.position = {0.0F, 0.0F, 2.5F};
    camera.aspect_ratio = 1.0F;
    RenderOptions options;
    options.ambient = glm::vec3(0.08F);
    options.transparency = TransparencyMode::WeightedBlendedOIT;
    options.advanced_tone_mapping = AdvancedToneMapping::GranTurismo;
    options.bloom_strength = 0.25F;
    options.bloom_threshold = 0.5F;
    options.bloom_radius = 2.0F;
    Light key;
    key.direction = glm::normalize(glm::vec3(-0.4F, 0.8F, 1.0F));
    key.intensity = 1.2F;
    options.lights = {key};

    RenderTarget raster(256, 256);
    renderer.render_with_options(camera, commands, raster, options,
                                 glm::vec4(0.015F, 0.02F, 0.04F, 1.0F));
    if (!write_ppm(raster_output, raster)) {
      return 1;
    }
    std::cout << "Wrote IllusionRP-inspired CPU raster capture to " << raster_output << '\n';

    if (!path_output.empty()) {
      PathTracingOptions path_options;
      path_options.samples_per_pixel = 4;
      path_options.max_bounces = 3;
      path_options.seed = 19;
      RenderTarget path_traced(128, 128);
      renderer.path_trace(camera, commands, path_traced, path_options, options,
                          glm::vec4(0.015F, 0.02F, 0.04F, 1.0F));
      if (!write_ppm(path_output, path_traced)) {
        return 1;
      }
      std::cout << "Wrote deterministic CPU path-traced capture to " << path_output << '\n';
    }
    std::cout << "No GPU, Unity runtime, GLFW window, or hardware presentation is involved.\n";
  } catch (const std::exception& error) {
    std::cerr << "IllusionRP-inspired demo failed: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
