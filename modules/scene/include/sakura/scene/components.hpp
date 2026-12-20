#pragma once

#include <string>
#include <type_traits>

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

}  // namespace sakura::scene
