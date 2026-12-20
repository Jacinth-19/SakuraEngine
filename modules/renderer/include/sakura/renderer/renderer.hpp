#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

#include <glm/glm.hpp>

namespace sakura::renderer {

class RendererError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct Vertex {
  glm::vec3 position{0.0F};
  glm::vec3 normal{0.0F, 0.0F, 1.0F};
  glm::vec2 uv{0.0F};

  bool operator==(const Vertex&) const = default;
};

struct Mesh {
  std::vector<Vertex> vertices;
  std::vector<std::uint32_t> indices;

  void validate() const;
  static Mesh triangle();

  bool operator==(const Mesh&) const = default;
};

struct Material {
  glm::vec4 base_color{0.8F, 0.8F, 0.8F, 1.0F};
  bool double_sided{false};
  bool unlit{false};

  void validate() const;
  bool operator==(const Material&) const = default;
};

struct Camera {
  glm::vec3 position{0.0F, 0.0F, 1.0F};
  glm::vec3 forward{0.0F, 0.0F, -1.0F};
  glm::vec3 up{0.0F, 1.0F, 0.0F};
  float field_of_view_y{1.0471975512F};
  float aspect_ratio{16.0F / 9.0F};
  float near_plane{0.1F};
  float far_plane{100.0F};

  void validate() const;
};

struct RenderTarget {
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::vector<glm::vec4> color;
  std::vector<float> depth;

  RenderTarget() = default;
  RenderTarget(std::uint32_t width, std::uint32_t height);

  void resize(std::uint32_t width, std::uint32_t height);
  void validate() const;
};

using MeshId = std::uint64_t;
using MaterialId = std::uint64_t;
inline constexpr MeshId invalid_mesh = 0;
inline constexpr MaterialId invalid_material = 0;

struct DrawCommand {
  MeshId mesh{invalid_mesh};
  MaterialId material{invalid_material};
  glm::mat4 transform{1.0F};
};

// A deterministic CPU reference backend. It renders indexed, single-pass
// opaque triangles into a linear-color RenderTarget with a depth buffer.
// Alpha is stored but not blended. This is not a Vulkan/OpenGL backend and
// does not provide GPU synchronization, shader compilation, PBR, textures,
// or hardware presentation. The class is not thread-safe.
class SoftwareRenderer {
 public:
  SoftwareRenderer();
  ~SoftwareRenderer();

  SoftwareRenderer(const SoftwareRenderer&) = delete;
  SoftwareRenderer& operator=(const SoftwareRenderer&) = delete;
  SoftwareRenderer(SoftwareRenderer&&) = delete;
  SoftwareRenderer& operator=(SoftwareRenderer&&) = delete;

  // Resources are copied into the renderer. IDs remain invalid after removal.
  MeshId add_mesh(const Mesh& mesh);
  MaterialId add_material(const Material& material);
  bool remove_mesh(MeshId mesh) noexcept;
  bool remove_material(MaterialId material) noexcept;
  void clear() noexcept;
  std::size_t mesh_count() const noexcept;
  std::size_t material_count() const noexcept;

  // Draw commands are evaluated in vector order. The target is cleared before
  // rendering; later opaque fragments win the depth test.
  void render(const Camera& camera, const std::vector<DrawCommand>& commands,
              RenderTarget& target, const glm::vec4& clear_color = glm::vec4(0.0F)) const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace sakura::renderer
