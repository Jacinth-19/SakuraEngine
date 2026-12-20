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

using TextureId = std::uint64_t;
inline constexpr TextureId invalid_texture = 0;

struct Texture {
  enum class Filter { Nearest, Linear };
  enum class Wrap { Repeat, ClampToEdge };

  std::uint32_t width{0};
  std::uint32_t height{0};
  std::vector<glm::vec4> pixels;
  Filter filter{Filter::Nearest};
  Wrap wrap{Wrap::Repeat};

  void validate() const;
  bool operator==(const Texture&) const = default;
};

enum class ToonRamp { TwoStep, ThreeStep, FourStep };

// Opt-in, backend-independent cel-shading controls. Colors are non-negative
// multipliers; shadow_color is used for ambient and the lowest diffuse band,
// while highlight_color is used for the fully lit band. Specular highlights
// use a hard 0.5 cutoff and rim lighting is view-dependent.
struct ToonSettings {
  bool enabled{false};
  ToonRamp ramp{ToonRamp::ThreeStep};
  glm::vec3 shadow_color{0.35F, 0.35F, 0.45F};
  glm::vec3 highlight_color{1.0F};
  float specular_strength{0.25F};
  glm::vec3 specular_color{1.0F};
  float rim_strength{0.0F};
  glm::vec3 rim_color{1.0F};
  float rim_power{2.0F};

  void validate() const;
  bool operator==(const ToonSettings&) const = default;
};

struct Material {
  glm::vec4 base_color{0.8F, 0.8F, 0.8F, 1.0F};
  glm::vec3 emissive{0.0F};
  float roughness{0.5F};
  float metallic{0.0F};
  TextureId texture{invalid_texture};
  bool double_sided{false};
  bool unlit{false};
  ToonSettings toon{};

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

enum class LightType { Directional, Point };

struct Light {
  // Directional lights use direction as the direction toward the light.
  // Point lights use position and a positive range with linear attenuation.
  LightType type{LightType::Directional};
  glm::vec3 direction{0.0F, 1.0F, 0.0F};
  glm::vec3 position{0.0F};
  glm::vec3 color{1.0F};
  float intensity{1.0F};
  float range{10.0F};

  void validate() const;
};

enum class ToneMapping { None, Reinhard, ACES };

struct RenderOptions {
  // An empty light list selects the legacy single directional light. Supplying
  // lights enables the explicit multi-light path and the ambient value below.
  std::vector<Light> lights;
  glm::vec3 ambient{0.2F};
  ToneMapping tone_mapping{ToneMapping::None};
  float exposure{1.0F};
  // When true, RGB is encoded with the sRGB transfer function after optional
  // tone mapping. Depth and alpha are not transformed.
  bool output_srgb{false};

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
// opaque triangles into a RenderTarget with a depth buffer. It supports
// nearest/linear texture sampling, simple multi-light Lambert/specular shading,
// opt-in quantized CPU toon ramps/specular/rim lighting, emissive materials,
// optional tone mapping and sRGB output. Alpha is stored
// but not blended. This is not a Vulkan/OpenGL backend and does not provide GPU
// synchronization, shader compilation, shadows, IBL, a render graph, or hardware
// presentation. The class is not thread-safe.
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
  TextureId add_texture(const Texture& texture);
  bool remove_mesh(MeshId mesh) noexcept;
  bool remove_material(MaterialId material) noexcept;
  bool remove_texture(TextureId texture) noexcept;
  void clear() noexcept;
  std::size_t mesh_count() const noexcept;
  std::size_t material_count() const noexcept;
  std::size_t texture_count() const noexcept;

  // Draw commands are evaluated in vector order. The target is cleared before
  // rendering; later opaque fragments win the depth test.
  void render(const Camera& camera, const std::vector<DrawCommand>& commands,
              RenderTarget& target, const glm::vec4& clear_color = glm::vec4(0.0F)) const;
  void render_with_options(const Camera& camera, const std::vector<DrawCommand>& commands,
                           RenderTarget& target, const RenderOptions& options,
                           const glm::vec4& clear_color = glm::vec4(0.0F)) const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace sakura::renderer
