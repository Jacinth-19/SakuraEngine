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

}  // namespace sakura::scene
