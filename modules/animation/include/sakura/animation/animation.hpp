#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "sakura/scene/scene.hpp"

namespace sakura::animation {

using EntityId = std::uint64_t;
inline constexpr EntityId invalid_entity = std::numeric_limits<EntityId>::max();

class AnimationError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

template <typename T>
struct Keyframe {
  float time{0.0F};
  T value{};
};

using Vec3Keyframe = Keyframe<glm::vec3>;
using QuaternionKeyframe = Keyframe<glm::quat>;

// A clip contains independent optional tracks. Unspecified channels are left
// untouched by TransformAnimator instead of being reset to a default value.
class AnimationClip {
 public:
  AnimationClip(std::string name, float duration, bool looping = true);

  const std::string& name() const noexcept;
  float duration() const noexcept;
  bool looping() const noexcept;

  void set_position_keys(std::vector<Vec3Keyframe> keys);
  void set_rotation_keys(std::vector<QuaternionKeyframe> keys);
  void set_scale_keys(std::vector<Vec3Keyframe> keys);

  const std::vector<Vec3Keyframe>& position_keys() const noexcept;
  const std::vector<QuaternionKeyframe>& rotation_keys() const noexcept;
  const std::vector<Vec3Keyframe>& scale_keys() const noexcept;

  glm::vec3 position_at(float time) const;
  glm::quat rotation_at(float time) const;
  glm::vec3 scale_at(float time) const;

 private:
  std::string name_;
  float duration_;
  bool looping_;
  std::vector<Vec3Keyframe> position_keys_;
  std::vector<QuaternionKeyframe> rotation_keys_;
  std::vector<Vec3Keyframe> scale_keys_;
};

// Owns playback state for entities and writes sampled values into real Scene
// Transform components. Entity IDs must preserve the full EnTT identifier,
// including version bits. The animator does not own the Scene.
class TransformAnimator {
 public:
  void play(EntityId entity, AnimationClip clip);
  bool remove(EntityId entity);
  void clear() noexcept;

  bool contains(EntityId entity) const noexcept;
  std::size_t size() const noexcept;
  float time(EntityId entity) const;
  void set_time(EntityId entity, float time);

  // Applies the current pose without advancing playback.
  void apply(EntityId entity, scene::Scene& scene) const;

  // Advances all active clips and writes their current poses. Non-looping
  // clips remain applied at their final pose after finishing.
  std::size_t update(float delta_seconds, scene::Scene& scene);

 private:
  struct Player {
    AnimationClip clip;
    float time{0.0F};
    bool playing{true};
  };

  Player& require_player(EntityId entity);
  const Player& require_player(EntityId entity) const;

  std::unordered_map<EntityId, Player> players_;
};

}  // namespace sakura::animation
