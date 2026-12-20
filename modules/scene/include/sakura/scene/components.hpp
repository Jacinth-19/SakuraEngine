#pragma once

#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace sakura::scene {

using Entity = entt::entity;
using EntityId = std::underlying_type_t<Entity>;
inline constexpr Entity null_entity = entt::null;

struct Name {
  std::string value;
};

struct Parent {
  Entity value{null_entity};
};

struct Transform {
  glm::vec3 position{0.0F};
  // GLM quaternion constructor order is w, x, y, z.
  glm::quat rotation{1.0F, 0.0F, 0.0F, 0.0F};
  glm::vec3 scale{1.0F};
};

// Declarative audio data. Runtime AudioStream and mixer source handles belong
// to the audio/scene bridge and are deliberately not part of this component.
// clip_path is a string asset reference until the asset pipeline assigns GUIDs.
struct AudioSource {
  std::string clip_path;
  bool looping{false};
  bool playing{true};
  float volume{1.0F};
  float reference_distance{1.0F};
  float max_distance{100.0F};
  float rolloff{1.0F};
};

// The listener pose is read from this entity's Transform. Inactive listeners
// are ignored by the audio/scene synchronization bridge.
struct AudioListener {
  bool active{true};
};

// In-memory rendering data. These components intentionally do not have JSON
// codecs yet: Scene::to_json rejects them rather than dropping mesh/camera
// data. The renderer/scene bridge converts them to renderer resources.
struct RenderVertex {
  glm::vec3 position{0.0F};
  glm::vec3 normal{0.0F, 0.0F, 1.0F};
  glm::vec2 uv{0.0F};

  bool operator==(const RenderVertex&) const = default;
};

struct MeshComponent {
  std::vector<RenderVertex> vertices;
  std::vector<std::uint32_t> indices;
  bool visible{true};

  bool operator==(const MeshComponent&) const = default;
};

struct MaterialComponent {
  glm::vec4 base_color{0.8F, 0.8F, 0.8F, 1.0F};
  glm::vec3 emissive{0.0F};
  float roughness{0.5F};
  float metallic{0.0F};
  // Texture asset references/resolution are a later asset-pipeline milestone.
  bool double_sided{false};
  bool unlit{false};

  bool operator==(const MaterialComponent&) const = default;
};

struct CameraComponent {
  float field_of_view_y{1.0471975512F};
  // Zero selects the render target's aspect ratio automatically.
  float aspect_ratio{0.0F};
  float near_plane{0.1F};
  float far_plane{100.0F};
  bool active{true};

  bool operator==(const CameraComponent&) const = default;
};

}  // namespace sakura::scene
