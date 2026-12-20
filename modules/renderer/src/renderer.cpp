#include "sakura/renderer/renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <utility>

#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace sakura::renderer {
namespace {

bool finite(const glm::vec2& value) {
  return std::isfinite(value.x) && std::isfinite(value.y);
}

bool finite(const glm::vec3& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finite(const glm::vec4& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) &&
         std::isfinite(value.w);
}

bool finite(const glm::mat3& value) {
  for (int column = 0; column < 3; ++column) {
    if (!finite(value[column])) {
      return false;
    }
  }
  return true;
}

bool finite(const glm::mat4& value) {
  for (int column = 0; column < 4; ++column) {
    if (!finite(value[column])) {
      return false;
    }
  }
  return true;
}

std::size_t pixel_count(std::uint32_t width, std::uint32_t height) {
  if (width == 0 || height == 0) {
    throw RendererError("render target dimensions must be positive");
  }
  const std::size_t w = width;
  const std::size_t h = height;
  if (w > std::numeric_limits<std::size_t>::max() / h) {
    throw RendererError("render target size overflow");
  }
  return w * h;
}

struct ClipVertex {
  glm::vec4 clip{0.0F};
  glm::vec3 world_position{0.0F};
  glm::vec3 world_normal{0.0F};
};

struct ScreenVertex {
  float x{0.0F};
  float y{0.0F};
  float depth{0.0F};
  float inverse_w{0.0F};
  glm::vec3 world_position{0.0F};
  glm::vec3 world_normal{0.0F};
};

enum class ClipPlane {
  PositiveW,
  Left,
  Right,
  Bottom,
  Top,
  Near,
  Far,
};

float plane_distance(const ClipVertex& vertex, ClipPlane plane) {
  switch (plane) {
    case ClipPlane::PositiveW:
      return vertex.clip.w - 1.0e-6F;
    case ClipPlane::Left:
      return vertex.clip.x + vertex.clip.w;
    case ClipPlane::Right:
      return vertex.clip.w - vertex.clip.x;
    case ClipPlane::Bottom:
      return vertex.clip.y + vertex.clip.w;
    case ClipPlane::Top:
      return vertex.clip.w - vertex.clip.y;
    case ClipPlane::Near:
      return vertex.clip.z + vertex.clip.w;
    case ClipPlane::Far:
      return vertex.clip.w - vertex.clip.z;
  }
  return -1.0F;
}

ClipVertex interpolate_clip(const ClipVertex& from, const ClipVertex& to, float amount) {
  ClipVertex result;
  result.clip = glm::mix(from.clip, to.clip, amount);
  result.world_position = glm::mix(from.world_position, to.world_position, amount);
  result.world_normal = glm::mix(from.world_normal, to.world_normal, amount);
  return result;
}

std::vector<ClipVertex> clip_polygon(const std::vector<ClipVertex>& input, ClipPlane plane) {
  if (input.empty()) {
    return {};
  }
  std::vector<ClipVertex> output;
  output.reserve(input.size() + 1U);
  for (std::size_t index = 0; index < input.size(); ++index) {
    const ClipVertex& current = input[index];
    const ClipVertex& next = input[(index + 1U) % input.size()];
    const float current_distance = plane_distance(current, plane);
    const float next_distance = plane_distance(next, plane);
    const bool current_inside = current_distance >= 0.0F;
    const bool next_inside = next_distance >= 0.0F;
    if (current_inside) {
      output.push_back(current);
    }
    if (current_inside != next_inside) {
      const float denominator = current_distance - next_distance;
      if (std::abs(denominator) > 1.0e-20F) {
        output.push_back(interpolate_clip(current, next, current_distance / denominator));
      }
    }
  }
  return output;
}

float edge(const ScreenVertex& from, const ScreenVertex& to, float x, float y) {
  return (to.x - from.x) * (y - from.y) - (to.y - from.y) * (x - from.x);
}

ScreenVertex make_screen_vertex(const ClipVertex& vertex, std::uint32_t width,
                                std::uint32_t height) {
  ScreenVertex result;
  result.inverse_w = 1.0F / vertex.clip.w;
  const float ndc_x = vertex.clip.x * result.inverse_w;
  const float ndc_y = vertex.clip.y * result.inverse_w;
  const float ndc_z = vertex.clip.z * result.inverse_w;
  result.x = (ndc_x * 0.5F + 0.5F) * static_cast<float>(width);
  result.y = (0.5F - ndc_y * 0.5F) * static_cast<float>(height);
  result.depth = (ndc_z + 1.0F) * 0.5F;
  result.world_position = vertex.world_position;
  result.world_normal = vertex.world_normal;
  return result;
}

void rasterize_triangle(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c,
                        const Material& material, RenderTarget& target) {
  const float area = edge(a, b, c.x, c.y);
  if (!std::isfinite(area) || std::abs(area) <= 1.0e-8F) {
    return;
  }
  // Screen Y points down, so a negative area is the front-facing winding.
  const bool back_facing = area > 0.0F;
  if (back_facing && !material.double_sided) {
    return;
  }

  const float min_x = std::min({a.x, b.x, c.x});
  const float max_x = std::max({a.x, b.x, c.x});
  const float min_y = std::min({a.y, b.y, c.y});
  const float max_y = std::max({a.y, b.y, c.y});
  if (max_x < 0.0F || min_x > static_cast<float>(target.width - 1U) || max_y < 0.0F ||
      min_y > static_cast<float>(target.height - 1U)) {
    return;
  }
  const int x_begin = static_cast<int>(std::max(0.0F, std::floor(min_x)));
  const int x_end = static_cast<int>(
      std::min(static_cast<float>(target.width - 1U), std::ceil(max_x)));
  const int y_begin = static_cast<int>(std::max(0.0F, std::floor(min_y)));
  const int y_end = static_cast<int>(
      std::min(static_cast<float>(target.height - 1U), std::ceil(max_y)));

  glm::vec3 face_normal = glm::cross(b.world_position - a.world_position,
                                     c.world_position - a.world_position);
  const float face_length = glm::length(face_normal);
  if (std::isfinite(face_length) && face_length > 1.0e-8F) {
    face_normal /= face_length;
  } else {
    face_normal = glm::vec3(0.0F, 0.0F, 1.0F);
  }
  const glm::vec3 light_direction = glm::normalize(glm::vec3(-0.4F, 0.8F, 0.6F));

  for (int y = y_begin; y <= y_end; ++y) {
    for (int x = x_begin; x <= x_end; ++x) {
      const float pixel_x = static_cast<float>(x) + 0.5F;
      const float pixel_y = static_cast<float>(y) + 0.5F;
      const float weight_a = edge(b, c, pixel_x, pixel_y) / area;
      const float weight_b = edge(c, a, pixel_x, pixel_y) / area;
      const float weight_c = edge(a, b, pixel_x, pixel_y) / area;
      constexpr float epsilon = -1.0e-6F;
      if (weight_a < epsilon || weight_b < epsilon || weight_c < epsilon) {
        continue;
      }
      const float depth = weight_a * a.depth + weight_b * b.depth + weight_c * c.depth;
      if (!std::isfinite(depth) || depth < 0.0F || depth > 1.0F) {
        continue;
      }
      const std::size_t pixel = static_cast<std::size_t>(y) * target.width +
                                static_cast<std::size_t>(x);
      if (depth >= target.depth[pixel]) {
        continue;
      }
      const float inverse_w = weight_a * a.inverse_w + weight_b * b.inverse_w +
                              weight_c * c.inverse_w;
      if (!std::isfinite(inverse_w) || inverse_w <= 0.0F) {
        continue;
      }
      glm::vec3 normal = (weight_a * a.world_normal * a.inverse_w +
                          weight_b * b.world_normal * b.inverse_w +
                          weight_c * c.world_normal * c.inverse_w) /
                         inverse_w;
      if (glm::length(normal) <= 1.0e-8F) {
        normal = face_normal;
      } else {
        normal = glm::normalize(normal);
      }
      if (back_facing) {
        normal = -normal;
      }

      float light = 1.0F;
      if (!material.unlit) {
        const float diffuse = std::max(0.0F, glm::dot(normal, light_direction));
        light = 0.2F + 0.8F * diffuse;
      }
      const glm::vec3 base_color(material.base_color.x, material.base_color.y,
                                 material.base_color.z);
      target.color[pixel] = glm::vec4(base_color * light, material.base_color.a);
      target.depth[pixel] = depth;
    }
  }
}

struct PreparedCommand {
  const Mesh* mesh{nullptr};
  const Material* material{nullptr};
  glm::mat4 model{1.0F};
  glm::mat4 view_projection{1.0F};
  glm::mat3 normal_matrix{1.0F};
};

ClipVertex make_clip_vertex(const Vertex& vertex, const PreparedCommand& command) {
  const glm::vec4 world = command.model * glm::vec4(vertex.position, 1.0F);
  ClipVertex result;
  result.clip = command.view_projection * world;
  result.world_position = glm::vec3(world);
  result.world_normal = command.normal_matrix * vertex.normal;
  if (!finite(result.clip) || !finite(result.world_position) || !finite(result.world_normal)) {
    throw RendererError("draw transform produced non-finite clip coordinates");
  }
  return result;
}

}  // namespace

void Mesh::validate() const {
  if (vertices.empty() || indices.size() < 3U || indices.size() % 3U != 0U) {
    throw RendererError("mesh requires vertices and a non-empty index list of triangles");
  }
  for (const Vertex& vertex : vertices) {
    if (!finite(vertex.position) || !finite(vertex.normal) || !finite(vertex.uv)) {
      throw RendererError("mesh vertex attributes must be finite");
    }
  }
  for (const std::uint32_t index : indices) {
    if (index >= vertices.size()) {
      throw RendererError("mesh index is outside the vertex array");
    }
  }
}

Mesh Mesh::triangle() {
  Mesh result;
  result.vertices = {{{-0.5F, -0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.0F, 0.0F}},
                     {{0.5F, -0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {1.0F, 0.0F}},
                     {{0.0F, 0.5F, 0.0F}, {0.0F, 0.0F, 1.0F}, {0.5F, 1.0F}}};
  result.indices = {0U, 1U, 2U};
  return result;
}

void Material::validate() const {
  if (!finite(base_color) || base_color.a < 0.0F || base_color.a > 1.0F) {
    throw RendererError("material base color must be finite with alpha in [0, 1]");
  }
}

void Camera::validate() const {
  if (!finite(position) || !finite(forward) || !finite(up) ||
      !std::isfinite(field_of_view_y) || !std::isfinite(aspect_ratio) ||
      !std::isfinite(near_plane) || !std::isfinite(far_plane)) {
    throw RendererError("camera values must be finite");
  }
  if (glm::length(forward) <= 1.0e-6F || glm::length(up) <= 1.0e-6F ||
      glm::length(glm::cross(forward, up)) <= 1.0e-6F) {
    throw RendererError("camera forward/up vectors must be non-zero and non-parallel");
  }
  constexpr float pi = 3.14159265358979323846F;
  if (field_of_view_y <= 0.0F || field_of_view_y >= pi || aspect_ratio <= 0.0F ||
      near_plane <= 0.0F || far_plane <= near_plane) {
    throw RendererError("camera projection parameters are invalid");
  }
}

RenderTarget::RenderTarget(std::uint32_t width, std::uint32_t height) {
  resize(width, height);
}

void RenderTarget::resize(std::uint32_t new_width, std::uint32_t new_height) {
  const std::size_t count = pixel_count(new_width, new_height);
  // Allocate both buffers before changing any observable target state.
  std::vector<glm::vec4> new_color(count);
  std::vector<float> new_depth(count);
  color = std::move(new_color);
  depth = std::move(new_depth);
  width = new_width;
  height = new_height;
}

void RenderTarget::validate() const {
  const std::size_t count = pixel_count(width, height);
  if (color.size() != count || depth.size() != count) {
    throw RendererError("render target buffers do not match its dimensions");
  }
}

class SoftwareRenderer::Impl {
 public:
  MeshId add_mesh(const Mesh& mesh) {
    mesh.validate();
    if (next_mesh == invalid_mesh) {
      throw RendererError("mesh ID space exhausted");
    }
    const MeshId id = next_mesh;
    const auto [it, inserted] = meshes.emplace(id, mesh);
    if (!inserted) {
      throw RendererError("mesh ID is already in use");
    }
    (void)it;
    ++next_mesh;
    return id;
  }

  MaterialId add_material(const Material& material) {
    material.validate();
    if (next_material == invalid_material) {
      throw RendererError("material ID space exhausted");
    }
    const MaterialId id = next_material;
    const auto [it, inserted] = materials.emplace(id, material);
    if (!inserted) {
      throw RendererError("material ID is already in use");
    }
    (void)it;
    ++next_material;
    return id;
  }

  void render(const Camera& camera, const std::vector<DrawCommand>& commands,
              RenderTarget& target, const glm::vec4& clear_color) const {
    camera.validate();
    target.validate();
    if (!finite(clear_color)) {
      throw RendererError("clear color must be finite");
    }

    const glm::vec3 forward = glm::normalize(camera.forward);
    glm::vec3 up = camera.up - forward * glm::dot(camera.up, forward);
    if (glm::length(up) <= 1.0e-6F) {
      throw RendererError("camera forward/up vectors cannot be parallel");
    }
    up = glm::normalize(up);
    const glm::mat4 view = glm::lookAt(camera.position, camera.position + forward, up);
    const glm::mat4 projection =
        glm::perspective(camera.field_of_view_y, camera.aspect_ratio, camera.near_plane,
                         camera.far_plane);
    const glm::mat4 view_projection = projection * view;
    if (!finite(view_projection)) {
      throw RendererError("camera produced a non-finite view-projection matrix");
    }

    // Validate the complete command batch before clearing the target.
    std::vector<PreparedCommand> prepared;
    prepared.reserve(commands.size());
    for (const DrawCommand& command : commands) {
      const auto mesh_it = meshes.find(command.mesh);
      const auto material_it = materials.find(command.material);
      if (mesh_it == meshes.end() || material_it == materials.end()) {
        throw RendererError("draw command references an unknown mesh or material");
      }
      if (!finite(command.transform)) {
        throw RendererError("draw transform must be finite");
      }
      const glm::mat3 normal_matrix =
          glm::transpose(glm::inverse(glm::mat3(command.transform)));
      if (!finite(normal_matrix)) {
        throw RendererError("draw transform must be invertible");
      }
      prepared.push_back(PreparedCommand{&mesh_it->second, &material_it->second,
                                         command.transform, view_projection, normal_matrix});
    }

    std::fill(target.color.begin(), target.color.end(), clear_color);
    std::fill(target.depth.begin(), target.depth.end(),
              std::numeric_limits<float>::infinity());

    constexpr ClipPlane planes[] = {ClipPlane::PositiveW, ClipPlane::Left, ClipPlane::Right,
                                    ClipPlane::Bottom, ClipPlane::Top, ClipPlane::Near,
                                    ClipPlane::Far};
    for (const PreparedCommand& command : prepared) {
      const Mesh& mesh = *command.mesh;
      for (std::size_t index = 0; index < mesh.indices.size(); index += 3U) {
        std::vector<ClipVertex> polygon;
        polygon.reserve(3U);
        for (std::size_t corner = 0; corner < 3U; ++corner) {
          polygon.push_back(make_clip_vertex(mesh.vertices[mesh.indices[index + corner]], command));
        }
        for (const ClipPlane plane : planes) {
          polygon = clip_polygon(polygon, plane);
          if (polygon.size() < 3U) {
            break;
          }
        }
        if (polygon.size() < 3U) {
          continue;
        }
        for (std::size_t corner = 1; corner + 1U < polygon.size(); ++corner) {
          const ScreenVertex a = make_screen_vertex(polygon[0], target.width, target.height);
          const ScreenVertex b = make_screen_vertex(polygon[corner], target.width, target.height);
          const ScreenVertex c = make_screen_vertex(polygon[corner + 1U], target.width,
                                                     target.height);
          rasterize_triangle(a, b, c, *command.material, target);
        }
      }
    }
  }

  std::unordered_map<MeshId, Mesh> meshes;
  std::unordered_map<MaterialId, Material> materials;
  MeshId next_mesh{1};
  MaterialId next_material{1};
};

SoftwareRenderer::SoftwareRenderer() : impl_(std::make_unique<Impl>()) {}

SoftwareRenderer::~SoftwareRenderer() = default;

MeshId SoftwareRenderer::add_mesh(const Mesh& mesh) {
  return impl_->add_mesh(mesh);
}

MaterialId SoftwareRenderer::add_material(const Material& material) {
  return impl_->add_material(material);
}

bool SoftwareRenderer::remove_mesh(MeshId mesh) noexcept {
  return impl_->meshes.erase(mesh) != 0U;
}

bool SoftwareRenderer::remove_material(MaterialId material) noexcept {
  return impl_->materials.erase(material) != 0U;
}

void SoftwareRenderer::clear() noexcept {
  impl_->meshes.clear();
  impl_->materials.clear();
}

std::size_t SoftwareRenderer::mesh_count() const noexcept {
  return impl_->meshes.size();
}

std::size_t SoftwareRenderer::material_count() const noexcept {
  return impl_->materials.size();
}

void SoftwareRenderer::render(const Camera& camera, const std::vector<DrawCommand>& commands,
                              RenderTarget& target, const glm::vec4& clear_color) const {
  impl_->render(camera, commands, target, clear_color);
}

}  // namespace sakura::renderer
