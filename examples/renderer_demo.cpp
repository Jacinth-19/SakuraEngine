#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include <glm/glm.hpp>

#include "sakura/renderer/renderer.hpp"
#include "sakura/renderer_scene/scene_renderer.hpp"
#include "sakura/scene/scene.hpp"

namespace {

using sakura::renderer::RenderTarget;
using sakura::renderer::SceneRenderer;
using sakura::renderer::SoftwareRenderer;
using sakura::scene::CameraComponent;
using sakura::scene::Entity;
using sakura::scene::MaterialComponent;
using sakura::scene::MeshComponent;
using sakura::scene::RenderVertex;
using sakura::scene::Scene;
using sakura::scene::Transform;

MeshComponent triangle() {
  MeshComponent mesh;
  mesh.vertices = {
      {{-0.65F, -0.55F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.0F, 0.0F}},
      {{0.65F, -0.55F, 0.0F}, {0.0F, 0.0F, 1.0F}, {1.0F, 0.0F}},
      {{0.0F, 0.65F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.5F, 1.0F}},
  };
  mesh.indices = {0U, 1U, 2U};
  return mesh;
}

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
    std::cerr << "cannot open renderer capture: " << path << '\n';
    return false;
  }
  output << "P6\n" << target.width << ' ' << target.height << "\n255\n";
  std::array<unsigned char, 3> rgb{};
  for (const glm::vec4& color : target.color) {
    rgb = {linear_to_srgb(color.x), linear_to_srgb(color.y), linear_to_srgb(color.z)};
    output.write(reinterpret_cast<const char*>(rgb.data()), 3);
  }
  if (!output) {
    std::cerr << "cannot write renderer capture: " << path << '\n';
    return false;
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  const std::filesystem::path output =
      argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path("renderer_demo.ppm");
  try {
    Scene scene("Software renderer demo");
    const Entity mesh_entity = scene.create_entity("Triangle");
    scene.add_component<Transform>(mesh_entity);
    scene.add_component<MeshComponent>(mesh_entity, triangle());
    MaterialComponent material;
    material.base_color = {0.85F, 0.22F, 0.12F, 1.0F};
    material.unlit = true;
    scene.add_component<MaterialComponent>(mesh_entity, material);

    const Entity camera_entity = scene.create_entity("Camera");
    Transform camera_transform;
    camera_transform.position = {0.0F, 0.0F, 1.5F};
    scene.add_component<Transform>(camera_entity, camera_transform);
    scene.add_component<CameraComponent>(camera_entity);

    SoftwareRenderer renderer;
    SceneRenderer scene_renderer(renderer);
    RenderTarget target(256, 256);
    scene_renderer.render(scene, target, {0.025F, 0.035F, 0.06F, 1.0F});
    if (!write_ppm(output, target)) {
      return 1;
    }
    std::cout << "Rendered " << scene_renderer.draw_count()
              << " Scene draw(s) with the deterministic software backend to " << output
              << "\nNo GPU, GLFW window, or hardware presentation is involved.\n";
  } catch (const std::exception& error) {
    std::cerr << "renderer demo failed: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
