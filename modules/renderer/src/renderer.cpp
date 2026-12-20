#include "sakura/renderer/renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>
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

float oren_nayar(float no_v, float no_l, float vo_l, float roughness) {
  constexpr float pi = 3.14159265358979323846F;
  const float alpha = std::clamp(roughness, 0.0F, 1.0F);
  const float s = vo_l - no_v * no_l;
  const float denominator = std::max(std::max(no_v, no_l), 1.0e-4F);
  const float s_over_t = std::max(s / denominator, s);
  const float constant = 0.5F - 2.0F / (3.0F * pi);
  const float normalization = 1.0F - alpha * (1.0F - 1.0F / (1.0F + constant));
  return std::max(0.0F, normalization * (1.0F + alpha * s_over_t));
}

glm::vec3 advanced_tangent(const glm::vec3& normal, const glm::vec3& requested) {
  glm::vec3 tangent = requested - normal * glm::dot(normal, requested);
  if (glm::length(tangent) <= 1.0e-6F) {
    tangent = glm::cross(normal, glm::vec3(0.0F, 1.0F, 0.0F));
  }
  if (glm::length(tangent) <= 1.0e-6F) {
    tangent = glm::cross(normal, glm::vec3(1.0F, 0.0F, 0.0F));
  }
  if (glm::length(tangent) <= 1.0e-6F) {
    return glm::vec3(1.0F, 0.0F, 0.0F);
  }
  return glm::normalize(tangent);
}

// Evaluate the direct-light response for the opt-in character models. The
// light color and distance attenuation are applied by the caller. These compact
// CPU models follow the same visual roles as IllusionRP's skin, Kajiya-Kay hair,
// and anisotropic/Oren-Nayar fabric shaders without requiring Unity or HLSL.
glm::vec3 evaluate_advanced_material(const Material& material, const glm::vec3& base,
                                     const glm::vec3& normal, const glm::vec3& view,
                                     const glm::vec3& toward_light, float shininess,
                                     float specular_strength) {
  const AdvancedMaterialSettings& advanced = material.advanced;
  const glm::vec3 half_vector = glm::length(toward_light + view) > 1.0e-8F
                                    ? glm::normalize(toward_light + view)
                                    : normal;
  const float no_l = glm::dot(normal, toward_light);
  const float no_v = std::clamp(glm::dot(normal, view), 0.0F, 1.0F);
  const float no_h = std::clamp(glm::dot(normal, half_vector), 0.0F, 1.0F);
  const float vo_l = glm::dot(toward_light, view);

  if (advanced.model == SurfaceModel::Skin) {
    constexpr float wrap = 0.35F;
    const float diffuse = std::max(0.0F, (no_l + wrap) / (1.0F + wrap));
    const float transmission_amount = std::max(0.0F, -no_l);
    const glm::vec3 radius = glm::max(advanced.subsurface_radius, glm::vec3(0.001F));
    const glm::vec3 transmission = advanced.subsurface_color *
                                   glm::exp(-radius * (0.25F + transmission_amount));
    glm::vec3 response = base * diffuse * (1.0F - material.metallic);
    response += transmission * (advanced.subsurface_strength * transmission_amount * 0.5F);
    const float primary = std::pow(no_h, std::max(2.0F, shininess));
    const float secondary = std::pow(no_h, std::max(2.0F, shininess * 0.25F));
    response += glm::vec3(glm::mix(primary, secondary, 0.35F) * specular_strength);
    return response;
  }

  if (advanced.model == SurfaceModel::Hair) {
    const glm::vec3 tangent = advanced_tangent(normal, advanced.tangent);
    const float tangent_dot_half = glm::dot(tangent, half_vector);
    const float sin_squared = std::clamp(1.0F - tangent_dot_half * tangent_dot_half, 0.0F, 1.0F);
    const float broad = 0.1F * std::pow(sin_squared, 50.0F);
    const float sharp = 0.12F *
                        std::pow(sin_squared, std::max(1.0F, advanced.hair_specular_power * 4.0F));
    const float specular = advanced.hair_specular_strength * (broad + sharp);
    const float backlit = std::pow(std::max(0.0F, -vo_l), 4.0F);
    glm::vec3 response = base * ((0.5F + 0.5F * std::abs(no_l)) * (1.0F - material.metallic));
    response += glm::vec3(specular);
    response += advanced.subsurface_color * (advanced.subsurface_strength * backlit);
    return response;
  }

  if (advanced.model == SurfaceModel::Fabric) {
    const glm::vec3 tangent = advanced_tangent(normal, advanced.tangent);
    const glm::vec3 bitangent = glm::normalize(glm::cross(normal, tangent));
    const float diffuse = std::max(0.0F, no_l) *
                          oren_nayar(no_v, std::max(0.0F, no_l), vo_l, material.roughness);
    const float exponent = glm::mix(8.0F, 256.0F, 1.0F - material.roughness);
    const float tangent_half = glm::dot(tangent, half_vector);
    const float bitangent_half = glm::dot(bitangent, half_vector);
    const float anisotropy = 1.0F + advanced.anisotropy *
                                      (tangent_half * tangent_half -
                                       bitangent_half * bitangent_half);
    const float specular = std::pow(no_h, exponent) * specular_strength *
                           std::max(0.1F, anisotropy);
    const float sheen_exponent = 2.0F / std::max(0.01F, advanced.sheen_roughness *
                                                              advanced.sheen_roughness);
    const float sheen = advanced.sheen_strength * std::pow(1.0F - no_h, sheen_exponent);
    glm::vec3 response = base * diffuse * (1.0F - material.metallic);
    response += glm::vec3(specular) + advanced.sheen_color * sheen;
    return response;
  }

  return glm::vec3(0.0F);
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
    if (material.advanced.enabled && material.advanced.model != SurfaceModel::Standard) {
      color += light_color *
               evaluate_advanced_material(material, base, n, view, toward_light, shininess,
                                          specular_strength);
      return;
    }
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

enum class RasterPass { Single, Opaque, Transparent };

struct OitBuffer {
  explicit OitBuffer(std::size_t count)
      : accumulation(count, glm::vec4(0.0F)), revealage(count, 1.0F) {}

  std::vector<glm::vec4> accumulation;
  std::vector<float> revealage;
};

float oit_weight(const glm::vec4& color, float depth) {
  const float alpha = std::clamp(color.a, 0.0F, 1.0F);
  const float color_alpha = std::max({color.x, color.y, color.z}) * alpha;
  const float adjusted_alpha = std::max(std::min(1.0F, color_alpha), alpha);
  const float z = std::max(0.0F, depth);
  const float denominator = 1.0e-5F + std::pow(z / 5.0F, 2.0F) +
                            std::pow(z / 200.0F, 6.0F);
  const float depth_factor = std::clamp(10.0F / denominator, 1.0e-2F, 3.0e3F);
  return adjusted_alpha * depth_factor;
}

void rasterize_triangle(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c,
                        const Material& material, const Texture* texture, const Camera& camera,
                        const RenderOptions& options, RenderTarget& target, RasterPass pass,
                        OitBuffer* oit) {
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
      const glm::vec4 fragment = shade_fragment(normal, world_position, uv, material, texture,
                                                camera, options);
      const bool translucent = fragment.a < 1.0F;
      if ((pass == RasterPass::Opaque && translucent) ||
          (pass == RasterPass::Transparent && !translucent)) {
        continue;
      }
      if (pass == RasterPass::Transparent) {
        const float alpha = std::clamp(fragment.a, 0.0F, 1.0F);
        if (oit != nullptr) {
          const float weight = oit_weight(fragment, depth);
          oit->accumulation[pixel] +=
              glm::vec4(fragment.x * weight, fragment.y * weight, fragment.z * weight, weight);
          oit->revealage[pixel] *= 1.0F - alpha;
        } else {
          const glm::vec4& background = target.color[pixel];
          target.color[pixel] = glm::vec4(
              glm::vec3(fragment) * alpha + glm::vec3(background) * (1.0F - alpha),
              alpha + background.a * (1.0F - alpha));
        }
        // Transparent passes never write depth, so they cannot hide later
        // translucent fragments or change the opaque depth buffer.
        continue;
      }
      target.color[pixel] = fragment;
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

float luminance(const glm::vec3& color) {
  return 0.2126F * color.x + 0.7152F * color.y + 0.0722F * color.z;
}

float weight_f(float x, float e0, float e1) {
  if (x <= e0) {
    return 0.0F;
  }
  if (x >= e1) {
    return 1.0F;
  }
  const float a = (x - e0) / (e1 - e0);
  return a * a * (3.0F - 2.0F * a);
}

float linear_weight_f(float x, float e0, float e1) {
  if (x <= e0) {
    return 0.0F;
  }
  if (x >= e1) {
    return 1.0F;
  }
  return (x - e0) / (e1 - e0);
}

float gran_turismo_tonemap(float x) {
  if (x <= 0.0F) {
    return 0.0F;
  }
  // Default artist controls from IllusionRP's GranTurismoTonemapping.hlsl:
  // brightness=1, contrast=1, linear start=.22, linear length=.4.
  constexpr float e = 2.71828F;
  constexpr float brightness = 1.0F;
  constexpr float contrast = 1.0F;
  constexpr float linear_start = 0.22F;
  constexpr float linear_length = 0.4F;
  constexpr float shoulder = 1.33F;
  const float l0 = (brightness - linear_start) * linear_length / contrast;
  const float linear_x = linear_start + contrast * (x - linear_start);
  const float toe_x = linear_start * std::pow(x / linear_start, shoulder);
  const float s0 = linear_start + l0;
  const float s1 = linear_start + contrast * l0;
  const float c2 = contrast * brightness / (brightness - s1);
  const float shoulder_x =
      brightness - (brightness - s1) * std::pow(e, -(c2 * (x - s0) / brightness));
  const float w0 = 1.0F - weight_f(x, 0.0F, linear_start);
  const float w2 = linear_weight_f(x, linear_start + l0, linear_start + l0);
  const float w1 = 1.0F - w0 - w2;
  return std::max(0.0F, toe_x * w0 + linear_x * w1 + shoulder_x * w2);
}

void apply_bloom(RenderTarget& target, const RenderOptions& options) {
  const std::size_t count = target.color.size();
  std::vector<glm::vec3> bright(count, glm::vec3(0.0F));
  for (std::size_t index = 0; index < count; ++index) {
    const glm::vec3 rgb = glm::max(glm::vec3(target.color[index]), glm::vec3(0.0F));
    const float l = luminance(rgb);
    const float contribution = l > options.bloom_threshold
                                   ? (l - options.bloom_threshold) / std::max(l, 1.0e-4F)
                                   : 0.0F;
    bright[index] = rgb * contribution;
  }
  const int radius = std::max(1, static_cast<int>(std::ceil(options.bloom_radius)));
  const float sigma = std::max(1.0F, options.bloom_radius);
  std::vector<glm::vec3> horizontal(count, glm::vec3(0.0F));
  std::vector<glm::vec3> blurred(count, glm::vec3(0.0F));
  for (std::uint32_t y = 0; y < target.height; ++y) {
    for (std::uint32_t x = 0; x < target.width; ++x) {
      glm::vec3 sum(0.0F);
      float weight_sum = 0.0F;
      for (int dx = -radius; dx <= radius; ++dx) {
        const int sx = std::clamp(static_cast<int>(x) + dx, 0,
                                  static_cast<int>(target.width) - 1);
        const float weight = std::exp(-static_cast<float>(dx * dx) / (2.0F * sigma * sigma));
        sum += bright[static_cast<std::size_t>(y) * target.width +
                      static_cast<std::size_t>(sx)] * weight;
        weight_sum += weight;
      }
      horizontal[static_cast<std::size_t>(y) * target.width + x] = sum / weight_sum;
    }
  }
  for (std::uint32_t y = 0; y < target.height; ++y) {
    for (std::uint32_t x = 0; x < target.width; ++x) {
      glm::vec3 sum(0.0F);
      float weight_sum = 0.0F;
      for (int dy = -radius; dy <= radius; ++dy) {
        const int sy = std::clamp(static_cast<int>(y) + dy, 0,
                                  static_cast<int>(target.height) - 1);
        const float weight = std::exp(-static_cast<float>(dy * dy) / (2.0F * sigma * sigma));
        sum += horizontal[static_cast<std::size_t>(sy) * target.width + x] * weight;
        weight_sum += weight;
      }
      blurred[static_cast<std::size_t>(y) * target.width + x] = sum / weight_sum;
    }
  }
  for (std::size_t index = 0; index < count; ++index) {
    target.color[index] = glm::vec4(glm::vec3(target.color[index]) +
                                        blurred[index] * options.bloom_strength,
                                    target.color[index].a);
  }
}

void apply_volumetric(RenderTarget& target, const RenderOptions& options,
                      const std::vector<glm::vec4>& source) {
  for (std::uint32_t y = 0; y < target.height; ++y) {
    for (std::uint32_t x = 0; x < target.width; ++x) {
      const glm::vec2 uv((static_cast<float>(x) + 0.5F) / target.width,
                         (static_cast<float>(y) + 0.5F) / target.height);
      glm::vec3 scatter(0.0F);
      float weight_sum = 0.0F;
      for (int step = 1; step <= 8; ++step) {
        const float t = static_cast<float>(step) / 8.0F;
        const glm::vec2 sample_uv = glm::mix(uv, options.volumetric_light_uv, t);
        const int sx = std::clamp(static_cast<int>(sample_uv.x * target.width), 0,
                                  static_cast<int>(target.width) - 1);
        const int sy = std::clamp(static_cast<int>(sample_uv.y * target.height), 0,
                                  static_cast<int>(target.height) - 1);
        const glm::vec3 rgb = glm::max(glm::vec3(source[static_cast<std::size_t>(sy) *
                                                        target.width + sx]),
                                       glm::vec3(0.0F));
        const float l = luminance(rgb);
        const float bright = std::max(0.0F, l - options.bloom_threshold * 0.5F) /
                             std::max(l, 1.0e-4F);
        const float distance = glm::length(sample_uv - uv);
        const float weight = std::exp(-distance * distance /
                                      (2.0F * options.volumetric_radius *
                                       options.volumetric_radius));
        scatter += rgb * (bright * weight);
        weight_sum += weight;
      }
      const std::size_t index = static_cast<std::size_t>(y) * target.width + x;
      target.color[index] = glm::vec4(
          glm::vec3(target.color[index]) +
              options.volumetric_color *
                  (options.volumetric_strength * scatter / std::max(weight_sum, 1.0e-4F) *
                   0.05F),
          target.color[index].a);
    }
  }
}

void post_process(RenderTarget& target, const RenderOptions& options) {
  const bool has_bloom = options.bloom_strength > 0.0F;
  const bool has_volumetric = options.volumetric_strength > 0.0F;
  if (options.tone_mapping == ToneMapping::None &&
      options.advanced_tone_mapping == AdvancedToneMapping::None && !options.output_srgb &&
      !options.automatic_exposure && !has_bloom && !has_volumetric) {
    return;
  }

  float exposure = options.exposure;
  if (options.automatic_exposure) {
    double total = 0.0;
    for (const glm::vec4& color : target.color) {
      total += luminance(glm::max(glm::vec3(color), glm::vec3(0.0F)));
    }
    const float average = static_cast<float>(total / std::max<std::size_t>(target.color.size(), 1U));
    exposure *= std::clamp(0.18F / std::max(average, 1.0e-4F), 0.01F, 100.0F);
  }

  std::vector<glm::vec4> source;
  if (has_volumetric) {
    source = target.color;
  }
  if (has_bloom) {
    apply_bloom(target, options);
  }
  if (has_volumetric) {
    apply_volumetric(target, options, source);
  }

  for (glm::vec4& color : target.color) {
    glm::vec3 rgb = glm::max(glm::vec3(color), glm::vec3(0.0F)) * exposure;
    if (options.advanced_tone_mapping == AdvancedToneMapping::GranTurismo) {
      rgb = {gran_turismo_tonemap(rgb.x), gran_turismo_tonemap(rgb.y),
             gran_turismo_tonemap(rgb.z)};
    } else if (options.advanced_tone_mapping == AdvancedToneMapping::FilmicACES) {
      rgb = {aces_tonemap(rgb.x), aces_tonemap(rgb.y), aces_tonemap(rgb.z)};
    } else if (options.tone_mapping == ToneMapping::Reinhard) {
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

struct PathVertex {
  glm::vec3 position{0.0F};
  glm::vec3 normal{0.0F, 0.0F, 1.0F};
  glm::vec2 uv{0.0F};
};

struct PathTriangle {
  PathVertex a;
  PathVertex b;
  PathVertex c;
  const Material* material{nullptr};
  const Texture* texture{nullptr};
};

struct PathHit {
  const PathTriangle* triangle{nullptr};
  float distance{0.0F};
  float u{0.0F};
  float v{0.0F};
  glm::vec3 position{0.0F};
  glm::vec3 normal{0.0F, 0.0F, 1.0F};
  glm::vec2 uv{0.0F};
};

PathVertex make_path_vertex(const Vertex& vertex, const PreparedCommand& command) {
  const glm::vec4 world = command.model * glm::vec4(vertex.position, 1.0F);
  PathVertex result;
  result.position = glm::vec3(world);
  result.normal = command.normal_matrix * vertex.normal;
  result.uv = vertex.uv;
  if (!finite(world) || !finite(result.position) || !finite(result.normal) ||
      !finite(result.uv)) {
    throw RendererError("draw transform produced non-finite path vertex");
  }
  return result;
}

std::vector<PathTriangle> make_path_triangles(const std::vector<PreparedCommand>& commands) {
  std::vector<PathTriangle> triangles;
  for (const PreparedCommand& command : commands) {
    const Mesh& mesh = *command.mesh;
    for (std::size_t index = 0; index < mesh.indices.size(); index += 3U) {
      PathTriangle triangle;
      triangle.a = make_path_vertex(mesh.vertices[mesh.indices[index]], command);
      triangle.b = make_path_vertex(mesh.vertices[mesh.indices[index + 1U]], command);
      triangle.c = make_path_vertex(mesh.vertices[mesh.indices[index + 2U]], command);
      triangle.material = command.material;
      triangle.texture = command.texture;
      triangles.push_back(std::move(triangle));
    }
  }
  return triangles;
}

bool intersect_path_triangle(const glm::vec3& origin, const glm::vec3& direction,
                             const PathTriangle& triangle, float& distance, float& u,
                             float& v) {
  const glm::vec3 edge1 = triangle.b.position - triangle.a.position;
  const glm::vec3 edge2 = triangle.c.position - triangle.a.position;
  const glm::vec3 p = glm::cross(direction, edge2);
  const float determinant = glm::dot(edge1, p);
  if (std::abs(determinant) <= 1.0e-8F ||
      (determinant < 0.0F && !triangle.material->double_sided)) {
    return false;
  }
  const float inverse_determinant = 1.0F / determinant;
  const glm::vec3 t = origin - triangle.a.position;
  u = glm::dot(t, p) * inverse_determinant;
  if (u < 0.0F || u > 1.0F) {
    return false;
  }
  const glm::vec3 q = glm::cross(t, edge1);
  v = glm::dot(direction, q) * inverse_determinant;
  if (v < 0.0F || u + v > 1.0F) {
    return false;
  }
  distance = glm::dot(edge2, q) * inverse_determinant;
  return std::isfinite(distance) && distance > 1.0e-4F;
}

bool trace_path_ray(const std::vector<PathTriangle>& triangles, const glm::vec3& origin,
                    const glm::vec3& direction, PathHit& hit, float max_distance) {
  float nearest = std::numeric_limits<float>::infinity();
  const PathTriangle* nearest_triangle = nullptr;
  float nearest_u = 0.0F;
  float nearest_v = 0.0F;
  for (const PathTriangle& triangle : triangles) {
    float distance = 0.0F;
    float u = 0.0F;
    float v = 0.0F;
    if (intersect_path_triangle(origin, direction, triangle, distance, u, v) &&
        distance <= max_distance && distance < nearest) {
      nearest = distance;
      nearest_triangle = &triangle;
      nearest_u = u;
      nearest_v = v;
    }
  }
  if (nearest_triangle == nullptr) {
    return false;
  }
  const float w = 1.0F - nearest_u - nearest_v;
  hit.triangle = nearest_triangle;
  hit.distance = nearest;
  hit.u = nearest_u;
  hit.v = nearest_v;
  hit.position = origin + direction * nearest;
  const glm::vec3 interpolated_normal = nearest_triangle->a.normal * w +
                                        nearest_triangle->b.normal * nearest_u +
                                        nearest_triangle->c.normal * nearest_v;
  hit.normal = glm::length(interpolated_normal) > 1.0e-8F
                   ? glm::normalize(interpolated_normal)
                   : glm::vec3(0.0F);
  if (glm::length(hit.normal) <= 1.0e-8F) {
    const glm::vec3 geometric =
        glm::cross(nearest_triangle->b.position - nearest_triangle->a.position,
                   nearest_triangle->c.position - nearest_triangle->a.position);
    hit.normal = glm::length(geometric) > 1.0e-8F ? glm::normalize(geometric) : -direction;
  }
  if (glm::dot(hit.normal, direction) > 0.0F) {
    hit.normal = -hit.normal;
  }
  hit.uv = nearest_triangle->a.uv * w + nearest_triangle->b.uv * nearest_u +
           nearest_triangle->c.uv * nearest_v;
  return true;
}

glm::vec3 cosine_hemisphere(const glm::vec3& normal, std::mt19937& random) {
  std::uniform_real_distribution<float> distribution(0.0F, 1.0F);
  const float r1 = distribution(random);
  const float r2 = distribution(random);
  const float radius = std::sqrt(r2);
  const float phi = 6.28318530717958647692F * r1;
  const float x = radius * std::cos(phi);
  const float y = radius * std::sin(phi);
  const float z = std::sqrt(std::max(0.0F, 1.0F - r2));
  glm::vec3 tangent = advanced_tangent(normal, glm::vec3(1.0F, 0.0F, 0.0F));
  const glm::vec3 bitangent = glm::normalize(glm::cross(normal, tangent));
  return glm::normalize(tangent * x + bitangent * y + normal * z);
}

glm::vec3 trace_path(const std::vector<PathTriangle>& triangles, glm::vec3 origin,
                     glm::vec3 direction, const RenderOptions& options,
                     const PathTracingOptions& path_options, const glm::vec3& background,
                     std::mt19937& random, float primary_max_distance) {
  glm::vec3 radiance(0.0F);
  glm::vec3 throughput(1.0F);
  std::uniform_real_distribution<float> distribution(0.0F, 1.0F);
  std::uint32_t bounce = 0;
  bool primary_ray = true;
  while (true) {
    PathHit hit;
    const float max_distance = primary_ray
                                   ? primary_max_distance
                                   : std::numeric_limits<float>::infinity();
    if (!trace_path_ray(triangles, origin, direction, hit, max_distance)) {
      radiance += throughput * background;
      break;
    }
    const Material& material = *hit.triangle->material;
    glm::vec4 texel(1.0F);
    if (hit.triangle->texture != nullptr) {
      texel = sample_texture(*hit.triangle->texture, hit.uv);
    }
    const glm::vec3 base = glm::vec3(material.base_color) * glm::vec3(texel);
    const float alpha = std::clamp(material.base_color.a * texel.a, 0.0F, 1.0F);
    if (alpha <= 0.0F || (alpha < 1.0F && distribution(random) > alpha)) {
      // Stochastic transparency: continue through the surface without adding
      // its emission or direct lighting. Unlike a scattering bounce, this does
      // not consume the path's bounce budget, so the background remains reachable.
      if (primary_ray) {
        primary_max_distance -= hit.distance + 1.0e-4F;
        if (primary_max_distance <= 0.0F) {
          radiance += throughput * background;
          break;
        }
      }
      origin = hit.position + direction * 1.0e-4F;
      continue;
    }
    // Only the camera ray is bounded by the far plane. Secondary rays may
    // continue through the rest of the scene.
    primary_ray = false;
    if (alpha < 1.0F) {
      throughput /= alpha;
    }
    radiance += throughput * material.emissive;
    if (material.unlit) {
      radiance += throughput * base;
      break;
    }

    glm::vec3 direct = base * path_options.ambient;
    const glm::vec3 view = -direction;
    const float shininess = glm::mix(2.0F, 256.0F, 1.0F - material.roughness);
    const float specular_strength = glm::mix(0.04F, 1.0F, material.metallic) *
                                    (1.0F - 0.5F * material.roughness);
    auto accumulate_direct = [&](const Light& light) {
      glm::vec3 toward_light;
      float attenuation = 1.0F;
      if (light.type == LightType::Directional) {
        toward_light = glm::normalize(light.direction);
      } else if (light.type == LightType::Point) {
        const glm::vec3 delta = light.position - hit.position;
        const float distance = glm::length(delta);
        if (distance <= 1.0e-8F || distance >= light.range) {
          return;
        }
        toward_light = delta / distance;
        attenuation = 1.0F - distance / light.range;
      } else {
        return;
      }
      const float diffuse = std::max(0.0F, glm::dot(hit.normal, toward_light));
      const glm::vec3 light_color = light.color * (light.intensity * attenuation);
      glm::vec3 specular(0.0F);
      if (glm::length(toward_light + view) > 1.0e-8F) {
        const glm::vec3 half_vector = glm::normalize(toward_light + view);
        specular = glm::vec3(std::pow(std::max(0.0F, glm::dot(hit.normal, half_vector)),
                                      shininess) *
                             specular_strength);
      }
      direct += light_color *
                (base * (diffuse * (1.0F - material.metallic)) + specular);
    };
    if (options.lights.empty()) {
      Light legacy;
      legacy.direction = glm::normalize(glm::vec3(-0.4F, 0.8F, 0.6F));
      accumulate_direct(legacy);
    } else {
      for (const Light& light : options.lights) {
        accumulate_direct(light);
      }
    }
    radiance += throughput * direct;

    if (bounce >= path_options.max_bounces) {
      break;
    }
    if (bounce >= 2U) {
      if (distribution(random) > path_options.russian_roulette) {
        break;
      }
      // Compensate for stochastic termination so the expected throughput is
      // preserved rather than systematically darkening longer paths.
      throughput /= path_options.russian_roulette;
    }
    throughput *= base;
    direction = cosine_hemisphere(hit.normal, random);
    origin = hit.position + hit.normal * 1.0e-4F;
    ++bounce;
  }
  return glm::max(radiance, glm::vec3(0.0F));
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

void AdvancedMaterialSettings::validate() const {
  if (model != SurfaceModel::Standard && model != SurfaceModel::Skin &&
      model != SurfaceModel::Hair && model != SurfaceModel::Fabric) {
    throw RendererError("advanced surface model is invalid");
  }
  if (!finite(tangent) || !finite(subsurface_color) || !finite(subsurface_radius) ||
      !finite(sheen_color) || !nonnegative(subsurface_color) ||
      !nonnegative(subsurface_radius) || !nonnegative(sheen_color) ||
      !std::isfinite(subsurface_strength) || !std::isfinite(anisotropy) ||
      !std::isfinite(sheen_strength) || !std::isfinite(sheen_roughness) ||
      !std::isfinite(hair_specular_strength) || !std::isfinite(hair_specular_power) ||
      subsurface_strength < 0.0F || subsurface_strength > 1.0F || anisotropy < -1.0F ||
      anisotropy > 1.0F || sheen_strength < 0.0F || sheen_strength > 1.0F ||
      sheen_roughness <= 0.0F || hair_specular_strength < 0.0F ||
      hair_specular_power <= 0.0F || subsurface_radius.x <= 0.0F ||
      subsurface_radius.y <= 0.0F || subsurface_radius.z <= 0.0F ||
      (enabled && (model == SurfaceModel::Hair || model == SurfaceModel::Fabric) &&
       glm::length(tangent) <= 1.0e-6F)) {
    throw RendererError("advanced material values or tangent are invalid");
  }
}

void Material::validate() const {
  toon.validate();
  advanced.validate();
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
  if (advanced_tone_mapping != AdvancedToneMapping::None &&
      advanced_tone_mapping != AdvancedToneMapping::GranTurismo &&
      advanced_tone_mapping != AdvancedToneMapping::FilmicACES) {
    throw RendererError("advanced tone mapping mode is invalid");
  }
  if (transparency != TransparencyMode::DepthWrite &&
      transparency != TransparencyMode::AlphaBlend &&
      transparency != TransparencyMode::WeightedBlendedOIT) {
    throw RendererError("transparency mode is invalid");
  }
  if (!std::isfinite(bloom_strength) || !std::isfinite(bloom_threshold) ||
      !std::isfinite(bloom_radius) || !std::isfinite(volumetric_strength) ||
      !std::isfinite(volumetric_radius) || !finite(volumetric_color) ||
      !nonnegative(volumetric_color) || !finite(volumetric_light_uv) ||
      bloom_strength < 0.0F || bloom_threshold < 0.0F || bloom_radius <= 0.0F ||
      bloom_radius > 64.0F || volumetric_strength < 0.0F || volumetric_radius <= 0.0F ||
      volumetric_radius > 4.0F ||
      volumetric_light_uv.x < 0.0F || volumetric_light_uv.x > 1.0F ||
      volumetric_light_uv.y < 0.0F || volumetric_light_uv.y > 1.0F) {
    throw RendererError("post-processing values are invalid");
  }
  for (const Light& light : lights) {
    light.validate();
  }
}

void PathTracingOptions::validate() const {
  if (samples_per_pixel == 0U || max_bounces == 0U || !std::isfinite(russian_roulette) ||
      russian_roulette <= 0.0F || russian_roulette > 1.0F || !finite(ambient) ||
      !nonnegative(ambient)) {
    throw RendererError("path tracing sample, bounce, roulette, or ambient values are invalid");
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
    auto draw_pass = [&](RasterPass pass, OitBuffer* oit) {
      for (const PreparedCommand& command : prepared) {
        const Mesh& mesh = *command.mesh;
        for (std::size_t index = 0; index < mesh.indices.size(); index += 3U) {
          std::vector<ClipVertex> polygon;
          polygon.reserve(3U);
          for (std::size_t corner = 0; corner < 3U; ++corner) {
            polygon.push_back(
                make_clip_vertex(mesh.vertices[mesh.indices[index + corner]], command));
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
            rasterize_triangle(a, b, c, *command.material, command.texture, camera, options,
                               target, pass, oit);
          }
        }
      }
    };

    if (options.transparency == TransparencyMode::DepthWrite) {
      draw_pass(RasterPass::Single, nullptr);
    } else {
      // Opaque geometry establishes the depth buffer first. Translucent
      // geometry is then evaluated without changing that depth buffer.
      draw_pass(RasterPass::Opaque, nullptr);
      if (options.transparency == TransparencyMode::WeightedBlendedOIT) {
        OitBuffer oit(target.color.size());
        draw_pass(RasterPass::Transparent, &oit);
        for (std::size_t pixel = 0; pixel < target.color.size(); ++pixel) {
          const glm::vec4& accumulated = oit.accumulation[pixel];
          const float revealage = std::clamp(oit.revealage[pixel], 0.0F, 1.0F);
          const glm::vec3 average =
              glm::vec3(accumulated) / std::clamp(accumulated.a, 1.0e-4F, 5.0e4F);
          const glm::vec3 background = glm::vec3(target.color[pixel]);
          target.color[pixel] = glm::vec4(
              average * (1.0F - revealage) + background * revealage,
              (1.0F - revealage) + target.color[pixel].a * revealage);
        }
      } else {
        draw_pass(RasterPass::Transparent, nullptr);
      }
    }
    post_process(target, options);
  }

  void path_trace(const Camera& camera, const std::vector<DrawCommand>& commands,
                  RenderTarget& target, const PathTracingOptions& path_options,
                  const RenderOptions& options, const glm::vec4& clear_color) const {
    camera.validate();
    path_options.validate();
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
    const glm::mat4 inverse_view_projection = glm::inverse(view_projection);
    if (!finite(view_projection) || !finite(inverse_view_projection)) {
      throw RendererError("camera produced a non-finite view-projection matrix");
    }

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
    const std::vector<PathTriangle> triangles = make_path_triangles(prepared);

    std::fill(target.color.begin(), target.color.end(), clear_color);
    std::fill(target.depth.begin(), target.depth.end(),
              std::numeric_limits<float>::infinity());
    for (std::uint32_t y = 0; y < target.height; ++y) {
      for (std::uint32_t x = 0; x < target.width; ++x) {
        const std::size_t pixel = static_cast<std::size_t>(y) * target.width + x;
        std::mt19937 random(path_options.seed +
                            static_cast<std::uint32_t>(pixel * 0x9E3779B9U));
        std::uniform_real_distribution<float> jitter(0.0F, 1.0F);
        glm::vec3 accumulated(0.0F);
        for (std::uint32_t sample = 0; sample < path_options.samples_per_pixel; ++sample) {
          const float screen_x = (static_cast<float>(x) + jitter(random)) /
                                 static_cast<float>(target.width);
          const float screen_y = (static_cast<float>(y) + jitter(random)) /
                                 static_cast<float>(target.height);
          const float ndc_x = screen_x * 2.0F - 1.0F;
          const float ndc_y = 1.0F - screen_y * 2.0F;
          const glm::vec4 near_clip = inverse_view_projection *
                                      glm::vec4(ndc_x, ndc_y, -1.0F, 1.0F);
          const glm::vec4 far_clip = inverse_view_projection *
                                     glm::vec4(ndc_x, ndc_y, 1.0F, 1.0F);
          if (std::abs(near_clip.w) <= 1.0e-8F || std::abs(far_clip.w) <= 1.0e-8F) {
            throw RendererError("camera ray produced an invalid clip coordinate");
          }
          const glm::vec3 ray_origin = glm::vec3(near_clip) / near_clip.w;
          const glm::vec3 ray_end = glm::vec3(far_clip) / far_clip.w;
          const glm::vec3 ray_delta = ray_end - ray_origin;
          const float ray_length = glm::length(ray_delta);
          if (!finite(ray_origin) || !finite(ray_end) || !std::isfinite(ray_length) ||
              ray_length <= 1.0e-8F) {
            throw RendererError("camera ray produced an invalid ray");
          }
          const glm::vec3 direction = ray_delta / ray_length;
          accumulated += trace_path(triangles, ray_origin, direction, options, path_options,
                                    glm::vec3(clear_color), random, ray_length);
        }
        target.color[pixel] = glm::vec4(
            accumulated / static_cast<float>(path_options.samples_per_pixel), clear_color.a);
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

void SoftwareRenderer::path_trace(const Camera& camera,
                                  const std::vector<DrawCommand>& commands,
                                  RenderTarget& target,
                                  const PathTracingOptions& path_options,
                                  const RenderOptions& options,
                                  const glm::vec4& clear_color) const {
  impl_->path_trace(camera, commands, target, path_options, options, clear_color);
}

}  // namespace sakura::renderer
