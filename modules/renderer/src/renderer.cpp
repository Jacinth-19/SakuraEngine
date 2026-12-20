#include "sakura/renderer/renderer.hpp"

#include <algorithm>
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

bool nonnegative(const glm::vec3& value) {
  return value.x >= 0.0F && value.y >= 0.0F && value.z >= 0.0F;
}

std::size_t pixel_count(std::uint32_t width, std::uint32_t height) {
  if (width == 0 || height == 0) {
    throw RendererError("image dimensions must be positive");
  }
  const std::size_t w = width;
  const std::size_t h = height;
  if (w > std::numeric_limits<std::size_t>::max() / h) {
    throw RendererError("image size overflow");
  }
  return w * h;
}

struct ClipVertex {
  glm::vec4 clip{0.0F};
  glm::vec3 world_position{0.0F};
  glm::vec3 world_normal{0.0F};
  glm::vec2 uv{0.0F};
};

struct ScreenVertex {
  float x{0.0F};
  float y{0.0F};
  float depth{0.0F};
  float inverse_w{0.0F};
  glm::vec3 world_position{0.0F};
  glm::vec3 world_normal{0.0F};
  glm::vec2 uv{0.0F};
};

enum class ClipPlane { PositiveW, Left, Right, Bottom, Top, Near, Far };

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
  result.uv = glm::mix(from.uv, to.uv, amount);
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
  result.uv = vertex.uv;
  if (!std::isfinite(result.x) || !std::isfinite(result.y) || !std::isfinite(result.depth)) {
    throw RendererError("clip coordinates produced a non-finite screen vertex");
  }
  return result;
}

std::uint32_t wrapped_index(int index, std::uint32_t size, Texture::Wrap wrap) {
  if (wrap == Texture::Wrap::ClampToEdge) {
    return static_cast<std::uint32_t>(std::clamp(index, 0, static_cast<int>(size - 1U)));
  }
  int wrapped = index % static_cast<int>(size);
  if (wrapped < 0) {
    wrapped += static_cast<int>(size);
  }
  return static_cast<std::uint32_t>(wrapped);
}

glm::vec4 sample_texture(const Texture& texture, glm::vec2 uv) {
  if (!finite(uv)) {
    throw RendererError("texture coordinates must be finite");
  }
  if (texture.wrap == Texture::Wrap::Repeat) {
    uv.x -= std::floor(uv.x);
    uv.y -= std::floor(uv.y);
  } else if (texture.wrap == Texture::Wrap::ClampToEdge) {
    uv = glm::clamp(uv, glm::vec2(0.0F), glm::vec2(1.0F));
  } else {
    throw RendererError("texture wrap mode is invalid");
  }

  if (texture.filter == Texture::Filter::Nearest) {
    const int x = static_cast<int>(std::floor(uv.x * static_cast<float>(texture.width)));
    const int y = static_cast<int>(std::floor(uv.y * static_cast<float>(texture.height)));
    const auto ix = wrapped_index(x, texture.width, texture.wrap);
    const auto iy = wrapped_index(y, texture.height, texture.wrap);
    return texture.pixels[static_cast<std::size_t>(iy) * texture.width + ix];
  }
  if (texture.filter != Texture::Filter::Linear) {
    throw RendererError("texture filter mode is invalid");
  }

  // Texture coordinates address texel centers at (i + 0.5) / size.
  const float x = uv.x * static_cast<float>(texture.width) - 0.5F;
  const float y = uv.y * static_cast<float>(texture.height) - 0.5F;
  const int x0 = static_cast<int>(std::floor(x));
  const int y0 = static_cast<int>(std::floor(y));
  const float tx = x - static_cast<float>(x0);
  const float ty = y - static_cast<float>(y0);
  const auto ix0 = wrapped_index(x0, texture.width, texture.wrap);
  const auto ix1 = wrapped_index(x0 + 1, texture.width, texture.wrap);
  const auto iy0 = wrapped_index(y0, texture.height, texture.wrap);
  const auto iy1 = wrapped_index(y0 + 1, texture.height, texture.wrap);
  const glm::vec4 top_left = texture.pixels[static_cast<std::size_t>(iy0) * texture.width + ix0];
  const glm::vec4 top_right = texture.pixels[static_cast<std::size_t>(iy0) * texture.width + ix1];
  const glm::vec4 bottom_left = texture.pixels[static_cast<std::size_t>(iy1) * texture.width + ix0];
  const glm::vec4 bottom_right = texture.pixels[static_cast<std::size_t>(iy1) * texture.width + ix1];
  return glm::mix(glm::mix(top_left, top_right, tx), glm::mix(bottom_left, bottom_right, tx), ty);
}

float aces_tonemap(float value) {
  const float mapped = (value * (2.51F * value + 0.03F)) /
                       (value * (2.43F * value + 0.59F) + 0.14F);
  return std::clamp(mapped, 0.0F, 1.0F);
}

float linear_to_srgb(float value) {
  value = std::clamp(value, 0.0F, 1.0F);
  return value <= 0.0031308F ? value * 12.92F
                             : 1.055F * std::pow(value, 1.0F / 2.4F) - 0.055F;
}

float quantize_toon_ramp(float value, ToonRamp ramp) {
  int steps = 0;
  switch (ramp) {
    case ToonRamp::TwoStep:
      steps = 2;
      break;
    case ToonRamp::ThreeStep:
      steps = 3;
      break;
    case ToonRamp::FourStep:
      steps = 4;
      break;
    default:
      throw RendererError("toon ramp mode is invalid");
  }
  const float scaled = std::clamp(value, 0.0F, 1.0F) * static_cast<float>(steps);
  const float band = std::min(std::floor(scaled), static_cast<float>(steps - 1));
  return band / static_cast<float>(steps - 1);
}

glm::vec4 shade_fragment(const glm::vec3& normal, const glm::vec3& world_position,
                         glm::vec2 uv, const Material& material, const Texture* texture,
                         const Camera& camera, const RenderOptions& options) {
  glm::vec4 texel(1.0F);
  if (texture != nullptr) {
    texel = sample_texture(*texture, uv);
  }
  const glm::vec3 base = glm::vec3(material.base_color.x, material.base_color.y,
                                   material.base_color.z) *
                         glm::vec3(texel.x, texel.y, texel.z);
  const float alpha = material.base_color.a * texel.a;
  if (material.unlit) {
    return glm::vec4(base + material.emissive, alpha);
  }

  glm::vec3 n = normal;
  if (glm::length(n) <= 1.0e-8F) {
    n = glm::vec3(0.0F, 0.0F, 1.0F);
  } else {
    n = glm::normalize(n);
  }
  glm::vec3 view = camera.position - world_position;
  if (glm::length(view) <= 1.0e-8F) {
    view = -camera.forward;
  } else {
    view = glm::normalize(view);
  }

  const bool legacy_light = options.lights.empty();
  const bool toon = material.toon.enabled;
  const glm::vec3 ambient = legacy_light ? glm::vec3(0.2F) : options.ambient;
  glm::vec3 color = toon
                        ? base * ambient * material.toon.shadow_color + material.emissive
                        : base * ambient + material.emissive;
  const float shininess = glm::mix(2.0F, 256.0F, 1.0F - material.roughness);
  const float specular_strength = glm::mix(0.04F, 1.0F, material.metallic) *
                                  (1.0F - 0.5F * material.roughness);

  auto accumulate_light = [&](const Light& light) {
    glm::vec3 toward_light;
    float attenuation = 1.0F;
    if (light.type == LightType::Directional) {
      toward_light = glm::normalize(light.direction);
    } else if (light.type == LightType::Point) {
      const glm::vec3 delta = light.position - world_position;
      const float distance = glm::length(delta);
      if (distance <= 1.0e-8F || distance >= light.range) {
        return;
      }
      toward_light = delta / distance;
      attenuation = 1.0F - distance / light.range;
    } else {
      return;
    }
    const float diffuse = std::max(0.0F, glm::dot(n, toward_light));
    glm::vec3 half_vector = toward_light + view;
    const glm::vec3 light_color = light.color * (light.intensity * attenuation);
    if (toon) {
      float specular = 0.0F;
      if (glm::length(half_vector) > 1.0e-8F) {
        half_vector = glm::normalize(half_vector);
        const float lobe = std::pow(std::max(0.0F, glm::dot(n, half_vector)), shininess);
        specular = lobe >= 0.5F ? material.toon.specular_strength : 0.0F;
      }
      const float ramp = quantize_toon_ramp(diffuse, material.toon.ramp);
      const glm::vec3 ramp_color =
          glm::mix(material.toon.shadow_color, material.toon.highlight_color, ramp);
      color += light_color *
               (base * ramp_color * (1.0F - material.metallic) +
                material.toon.specular_color * specular);
    } else {
      float specular = 0.0F;
      if (glm::length(half_vector) > 1.0e-8F) {
        half_vector = glm::normalize(half_vector);
        specular = std::pow(std::max(0.0F, glm::dot(n, half_vector)), shininess) *
                   specular_strength;
      }
      color += light_color * (base * (diffuse * (1.0F - material.metallic)) +
                              glm::vec3(specular));
    }
  };

  if (legacy_light) {
    Light light;
    light.direction = glm::normalize(glm::vec3(-0.4F, 0.8F, 0.6F));
    accumulate_light(light);
  } else {
    for (const Light& light : options.lights) {
      accumulate_light(light);
    }
  }
  if (toon && material.toon.rim_strength > 0.0F) {
    const float facing = std::clamp(glm::dot(n, view), 0.0F, 1.0F);
    const float rim = std::pow(1.0F - facing, material.toon.rim_power);
    color += material.toon.rim_color * (material.toon.rim_strength * rim);
  }
  return glm::vec4(color, alpha);
}

void rasterize_triangle(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c,
                        const Material& material, const Texture* texture, const Camera& camera,
                        const RenderOptions& options, RenderTarget& target) {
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
      if (depth > target.depth[pixel]) {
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
      const glm::vec2 uv = (weight_a * a.uv * a.inverse_w +
                            weight_b * b.uv * b.inverse_w +
                            weight_c * c.uv * c.inverse_w) /
                           inverse_w;
      const glm::vec3 world_position = (weight_a * a.world_position * a.inverse_w +
                                        weight_b * b.world_position * b.inverse_w +
                                        weight_c * c.world_position * c.inverse_w) /
                                       inverse_w;
      target.color[pixel] = shade_fragment(normal, world_position, uv, material, texture, camera,
                                           options);
      target.depth[pixel] = depth;
    }
  }
}

struct PreparedCommand {
  const Mesh* mesh{nullptr};
  const Material* material{nullptr};
  const Texture* texture{nullptr};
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
  result.uv = vertex.uv;
  if (!finite(result.clip) || !finite(result.world_position) || !finite(result.world_normal) ||
      !finite(result.uv)) {
    throw RendererError("draw transform produced non-finite clip coordinates");
  }
  return result;
}

void post_process(RenderTarget& target, const RenderOptions& options) {
  if (options.tone_mapping == ToneMapping::None && !options.output_srgb) {
    return;
  }
  for (glm::vec4& color : target.color) {
    glm::vec3 rgb(color.x, color.y, color.z);
    rgb = glm::max(rgb, glm::vec3(0.0F)) * options.exposure;
    if (options.tone_mapping == ToneMapping::Reinhard) {
      rgb = rgb / (glm::vec3(1.0F) + rgb);
    } else if (options.tone_mapping == ToneMapping::ACES) {
      rgb = {aces_tonemap(rgb.x), aces_tonemap(rgb.y), aces_tonemap(rgb.z)};
    } else if (options.tone_mapping != ToneMapping::None) {
      throw RendererError("tone mapping mode is invalid");
    }
    if (options.output_srgb) {
      rgb = {linear_to_srgb(rgb.x), linear_to_srgb(rgb.y), linear_to_srgb(rgb.z)};
    }
    color = glm::vec4(rgb, color.a);
  }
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

void Texture::validate() const {
  const std::size_t count = pixel_count(width, height);
  if (pixels.size() != count) {
    throw RendererError("texture pixel buffer does not match its dimensions");
  }
  if (filter != Filter::Nearest && filter != Filter::Linear) {
    throw RendererError("texture filter mode is invalid");
  }
  if (wrap != Wrap::Repeat && wrap != Wrap::ClampToEdge) {
    throw RendererError("texture wrap mode is invalid");
  }
  for (const glm::vec4& pixel : pixels) {
    if (!finite(pixel) || pixel.x < 0.0F || pixel.y < 0.0F || pixel.z < 0.0F ||
        pixel.a < 0.0F || pixel.a > 1.0F) {
      throw RendererError("texture pixels must be finite with non-negative RGB and alpha in [0, 1]");
    }
  }
}

void ToonSettings::validate() const {
  if (ramp != ToonRamp::TwoStep && ramp != ToonRamp::ThreeStep && ramp != ToonRamp::FourStep) {
    throw RendererError("toon ramp mode is invalid");
  }
  if (!finite(shadow_color) || !finite(highlight_color) || !finite(specular_color) ||
      !finite(rim_color) || !nonnegative(shadow_color) || !nonnegative(highlight_color) ||
      !nonnegative(specular_color) || !nonnegative(rim_color) ||
      !std::isfinite(specular_strength) || !std::isfinite(rim_strength) ||
      !std::isfinite(rim_power) || specular_strength < 0.0F || rim_strength < 0.0F ||
      rim_power <= 0.0F) {
    throw RendererError("toon colors, strengths, or rim power are invalid");
  }
}

void Material::validate() const {
  toon.validate();
  if (!finite(base_color) || !finite(emissive) || !std::isfinite(roughness) ||
      !std::isfinite(metallic) || base_color.x < 0.0F || base_color.y < 0.0F ||
      base_color.z < 0.0F || base_color.a < 0.0F || base_color.a > 1.0F ||
      !nonnegative(emissive) || roughness < 0.0F || roughness > 1.0F || metallic < 0.0F ||
      metallic > 1.0F) {
    throw RendererError("material values must be finite with valid color/PBR ranges");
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

void Light::validate() const {
  if (!finite(direction) || !finite(position) || !finite(color) ||
      !std::isfinite(intensity) || !std::isfinite(range) || !nonnegative(color) ||
      intensity < 0.0F || range <= 0.0F ||
      (type == LightType::Directional && glm::length(direction) <= 1.0e-6F) ||
      (type != LightType::Directional && type != LightType::Point)) {
    throw RendererError("light values or type are invalid");
  }
}

void RenderOptions::validate() const {
  if (!finite(ambient) || !nonnegative(ambient) || !std::isfinite(exposure) || exposure <= 0.0F) {
    throw RendererError("render ambient/exposure values are invalid");
  }
  if (tone_mapping != ToneMapping::None && tone_mapping != ToneMapping::Reinhard &&
      tone_mapping != ToneMapping::ACES) {
    throw RendererError("tone mapping mode is invalid");
  }
  for (const Light& light : lights) {
    light.validate();
  }
}

RenderTarget::RenderTarget(std::uint32_t width, std::uint32_t height) {
  resize(width, height);
}

void RenderTarget::resize(std::uint32_t new_width, std::uint32_t new_height) {
  const std::size_t count = pixel_count(new_width, new_height);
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

  TextureId add_texture(const Texture& texture) {
    texture.validate();
    if (next_texture == invalid_texture) {
      throw RendererError("texture ID space exhausted");
    }
    const TextureId id = next_texture;
    const auto [it, inserted] = textures.emplace(id, texture);
    if (!inserted) {
      throw RendererError("texture ID is already in use");
    }
    (void)it;
    ++next_texture;
    return id;
  }

  void render(const Camera& camera, const std::vector<DrawCommand>& commands,
              RenderTarget& target, const RenderOptions& options,
              const glm::vec4& clear_color) const {
    camera.validate();
    options.validate();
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
      const Texture* texture = nullptr;
      if (material_it->second.texture != invalid_texture) {
        const auto texture_it = textures.find(material_it->second.texture);
        if (texture_it == textures.end()) {
          throw RendererError("material references an unknown texture");
        }
        texture = &texture_it->second;
      }
      if (!finite(command.transform)) {
        throw RendererError("draw transform must be finite");
      }
      const glm::mat3 normal_matrix =
          glm::transpose(glm::inverse(glm::mat3(command.transform)));
      if (!finite(normal_matrix)) {
        throw RendererError("draw transform must be invertible");
      }
      prepared.push_back(PreparedCommand{&mesh_it->second, &material_it->second, texture,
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
          rasterize_triangle(a, b, c, *command.material, command.texture, camera, options, target);
        }
      }
    }
    post_process(target, options);
  }

  std::unordered_map<MeshId, Mesh> meshes;
  std::unordered_map<MaterialId, Material> materials;
  std::unordered_map<TextureId, Texture> textures;
  MeshId next_mesh{1};
  MaterialId next_material{1};
  TextureId next_texture{1};
};

SoftwareRenderer::SoftwareRenderer() : impl_(std::make_unique<Impl>()) {}

SoftwareRenderer::~SoftwareRenderer() = default;

MeshId SoftwareRenderer::add_mesh(const Mesh& mesh) {
  return impl_->add_mesh(mesh);
}

MaterialId SoftwareRenderer::add_material(const Material& material) {
  return impl_->add_material(material);
}

TextureId SoftwareRenderer::add_texture(const Texture& texture) {
  return impl_->add_texture(texture);
}

bool SoftwareRenderer::remove_mesh(MeshId mesh) noexcept {
  return impl_->meshes.erase(mesh) != 0U;
}

bool SoftwareRenderer::remove_material(MaterialId material) noexcept {
  return impl_->materials.erase(material) != 0U;
}

bool SoftwareRenderer::remove_texture(TextureId texture) noexcept {
  for (const auto& [id, material] : impl_->materials) {
    (void)id;
    if (material.texture == texture) {
      return false;
    }
  }
  return impl_->textures.erase(texture) != 0U;
}

void SoftwareRenderer::clear() noexcept {
  impl_->meshes.clear();
  impl_->materials.clear();
  impl_->textures.clear();
}

std::size_t SoftwareRenderer::mesh_count() const noexcept {
  return impl_->meshes.size();
}

std::size_t SoftwareRenderer::material_count() const noexcept {
  return impl_->materials.size();
}

std::size_t SoftwareRenderer::texture_count() const noexcept {
  return impl_->textures.size();
}

void SoftwareRenderer::render(const Camera& camera, const std::vector<DrawCommand>& commands,
                              RenderTarget& target, const glm::vec4& clear_color) const {
  impl_->render(camera, commands, target, RenderOptions{}, clear_color);
}

void SoftwareRenderer::render_with_options(const Camera& camera,
                                           const std::vector<DrawCommand>& commands,
                                           RenderTarget& target, const RenderOptions& options,
                                           const glm::vec4& clear_color) const {
  impl_->render(camera, commands, target, options, clear_color);
}

}  // namespace sakura::renderer
