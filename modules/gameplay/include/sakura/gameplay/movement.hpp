#pragma once

#include <cstddef>
#include <stdexcept>
#include <unordered_map>

#include <glm/glm.hpp>

#include "sakura/core/input.hpp"
#include "sakura/scene/scene.hpp"

namespace sakura::gameplay {

class GameplayError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct MovementSettings {
  // Default numeric key values are GLFW-compatible W/S/A/D/E/Q, but the API
  // uses core::Key values and has no GLFW dependency. Callers can rebind them.
  float speed{4.0F};
  bool enabled{true};
  bool local_space{false};
  core::Key forward{87};
  core::Key backward{83};
  core::Key left{65};
  core::Key right{68};
  core::Key up{69};
  core::Key down{81};

  void validate() const;
};

// Owns movement settings, not Scene entities or transforms. Full versioned EnTT
// IDs are required. update() borrows the Scene and Input and is not thread-safe.
// A frame delta is clamped to max_delta_seconds to limit large teleports.
class MovementSystem {
 public:
  explicit MovementSystem(float max_delta_seconds = 0.1F);

  void set(scene::EntityId entity, MovementSettings settings);
  bool remove(scene::EntityId entity) noexcept;
  void clear() noexcept;
  bool contains(scene::EntityId entity) const noexcept;
  std::size_t size() const noexcept;
  float max_delta_seconds() const noexcept;

  // Returns the number of entities whose positions changed. All settings,
  // entity IDs, transforms, and resulting positions are validated before any
  // scene transform is written, so validation failures are batch-atomic.
  std::size_t update(float delta_seconds, scene::Scene& scene, const core::Input& input);

 private:
  float max_delta_seconds_;
  std::unordered_map<scene::EntityId, MovementSettings> settings_;
};

}  // namespace sakura::gameplay
