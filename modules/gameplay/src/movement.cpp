#include "sakura/gameplay/movement.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include <glm/gtc/quaternion.hpp>

namespace sakura::gameplay {
namespace {

bool finite(const glm::vec3& value) {
  return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool finite(const glm::quat& value) {
  return std::isfinite(value.w) && std::isfinite(value.x) && std::isfinite(value.y) &&
         std::isfinite(value.z);
}

glm::quat normalized_rotation(const glm::quat& value) {
  if (!finite(value)) {
    throw GameplayError("movement transform rotation must be finite");
  }
  const float length = glm::length(value);
  if (!std::isfinite(length) || length <= 1.0e-6F) {
    throw GameplayError("movement transform rotation must be non-zero");
  }
  return glm::normalize(value);
}

glm::vec3 rotate(const glm::quat& rotation, const glm::vec3& value) {
  const glm::vec3 imaginary(rotation.x, rotation.y, rotation.z);
  return value + 2.0F * glm::cross(imaginary,
                                   glm::cross(imaginary, value) + rotation.w * value);
}

scene::Entity as_entity(scene::EntityId id) {
  return static_cast<scene::Entity>(id);
}

glm::vec3 movement_direction(const MovementSettings& settings, const core::Input& input,
                             const scene::Transform& transform) {
  const float forward = input.is_key_down(settings.forward) ? 1.0F : 0.0F;
  const float backward = input.is_key_down(settings.backward) ? 1.0F : 0.0F;
  const float left = input.is_key_down(settings.left) ? 1.0F : 0.0F;
  const float right = input.is_key_down(settings.right) ? 1.0F : 0.0F;
  const float up = input.is_key_down(settings.up) ? 1.0F : 0.0F;
  const float down = input.is_key_down(settings.down) ? 1.0F : 0.0F;

  glm::vec3 direction;
  if (settings.local_space) {
    const glm::quat rotation = normalized_rotation(transform.rotation);
    glm::vec3 forward_direction = rotate(rotation, glm::vec3(0.0F, 0.0F, -1.0F));
    forward_direction.y = 0.0F;
    if (glm::length(forward_direction) <= 1.0e-6F) {
      // Looking straight up/down has no yaw; retain a stable world-forward fallback.
      forward_direction = glm::vec3(0.0F, 0.0F, -1.0F);
    } else {
      forward_direction = glm::normalize(forward_direction);
    }
    const glm::vec3 right_direction = {-forward_direction.z, 0.0F, forward_direction.x};
    direction = forward_direction * (forward - backward) +
                right_direction * (right - left);
    direction.y = up - down;
  } else {
    direction = {right - left, up - down, backward - forward};
  }
  const float length = glm::length(direction);
  if (length > 1.0F) {
    direction /= length;
  }
  return direction;
}

}  // namespace

void MovementSettings::validate() const {
  if (!std::isfinite(speed) || speed < 0.0F) {
    throw GameplayError("movement speed must be finite and non-negative");
  }
}

MovementSystem::MovementSystem(float max_delta_seconds) : max_delta_seconds_(max_delta_seconds) {
  if (!std::isfinite(max_delta_seconds_) || max_delta_seconds_ <= 0.0F) {
    throw GameplayError("maximum movement delta must be finite and positive");
  }
}

void MovementSystem::set(scene::EntityId entity, MovementSettings settings) {
  settings.validate();
  settings_[entity] = std::move(settings);
}

bool MovementSystem::remove(scene::EntityId entity) noexcept {
  return settings_.erase(entity) != 0U;
}

void MovementSystem::clear() noexcept {
  settings_.clear();
}

bool MovementSystem::contains(scene::EntityId entity) const noexcept {
  return settings_.contains(entity);
}

std::size_t MovementSystem::size() const noexcept {
  return settings_.size();
}

float MovementSystem::max_delta_seconds() const noexcept {
  return max_delta_seconds_;
}

std::size_t MovementSystem::update(float delta_seconds, scene::Scene& scene,
                                   const core::Input& input) {
  if (!std::isfinite(delta_seconds) || delta_seconds < 0.0F) {
    throw GameplayError("movement delta must be finite and non-negative");
  }
  const float delta = std::min(delta_seconds, max_delta_seconds_);
  std::vector<std::pair<scene::EntityId, MovementSettings>> ordered;
  ordered.reserve(settings_.size());
  for (const auto& [entity, settings] : settings_) {
    ordered.emplace_back(entity, settings);
  }
  std::sort(ordered.begin(), ordered.end(), [](const auto& lhs, const auto& rhs) {
    return lhs.first < rhs.first;
  });

  struct PendingPosition {
    scene::Entity entity;
    glm::vec3 position;
  };
  std::vector<PendingPosition> pending;
  pending.reserve(ordered.size());
  for (const auto& [id, settings] : ordered) {
    settings.validate();
    const scene::Entity entity = as_entity(id);
    if (!scene.valid(entity)) {
      throw GameplayError("movement entity is not valid in the target Scene");
    }
    if (!settings.enabled) {
      continue;
    }
    if (!scene.has_component<scene::Transform>(entity)) {
      throw GameplayError("movement entity requires a Transform component");
    }
    const auto& transform = scene.get_component<scene::Transform>(entity);
    if (!finite(transform.position) || !finite(transform.rotation)) {
      throw GameplayError("movement transform must be finite");
    }
    (void)normalized_rotation(transform.rotation);
    const glm::vec3 direction = movement_direction(settings, input, transform);
    if (glm::length(direction) <= 1.0e-8F || settings.speed == 0.0F || delta == 0.0F) {
      continue;
    }
    const glm::vec3 position = transform.position + direction * (settings.speed * delta);
    if (!finite(position)) {
      throw GameplayError("movement produced a non-finite position");
    }
    pending.push_back(PendingPosition{entity, position});
  }

  for (const PendingPosition& update : pending) {
    scene.get_component<scene::Transform>(update.entity).position = update.position;
  }
  return pending.size();
}

}  // namespace sakura::gameplay
