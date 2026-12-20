#include "sakura/animation/animation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <iterator>
#include <utility>

namespace sakura::animation {
namespace {

bool finite(float value) {
  return std::isfinite(value);
}

bool finite(const glm::vec3& value) {
  return finite(value.x) && finite(value.y) && finite(value.z);
}

bool finite(const glm::quat& value) {
  return finite(value.w) && finite(value.x) && finite(value.y) && finite(value.z);
}

glm::quat normalized(const glm::quat& value) {
  if (!finite(value)) {
    throw AnimationError("quaternion keys must contain finite values");
  }
  const float length_squared = glm::dot(value, value);
  if (!finite(length_squared) || length_squared <= 1.0e-12F) {
    throw AnimationError("quaternion keys must have a non-zero length");
  }
  return glm::normalize(value);
}

template <typename T, typename Validate>
void validate_keys(const std::vector<Keyframe<T>>& keys, float duration,
                   Validate&& validate, const char* track_name) {
  float previous_time = -1.0F;
  for (const auto& key : keys) {
    if (!finite(key.time) || key.time < 0.0F || key.time > duration) {
      throw AnimationError(std::string(track_name) + " key time is outside the clip");
    }
    if (key.time <= previous_time) {
      throw AnimationError(std::string(track_name) + " key times must be strictly increasing");
    }
    validate(key.value);
    previous_time = key.time;
  }
}

float clamped_time(float time, float duration) {
  if (!finite(time)) {
    throw AnimationError("animation sample time must be finite");
  }
  return std::clamp(time, 0.0F, duration);
}

template <typename T>
const Keyframe<T>* lower_key(const std::vector<Keyframe<T>>& keys, float time) {
  const auto it = std::lower_bound(keys.begin(), keys.end(), time,
                                   [](const Keyframe<T>& key, float value) {
                                     return key.time < value;
                                   });
  return it == keys.begin() ? nullptr : &*std::prev(it);
}

template <typename T>
const Keyframe<T>* upper_key(const std::vector<Keyframe<T>>& keys, float time) {
  const auto it = std::lower_bound(keys.begin(), keys.end(), time,
                                   [](const Keyframe<T>& key, float value) {
                                     return key.time < value;
                                   });
  return it == keys.end() ? nullptr : &*it;
}

glm::vec3 sample_vec3(const std::vector<Vec3Keyframe>& keys, float time,
                      float duration, const glm::vec3& fallback) {
  const float sample_time = clamped_time(time, duration);
  if (keys.empty()) {
    return fallback;
  }
  if (sample_time <= keys.front().time) {
    return keys.front().value;
  }
  if (sample_time >= keys.back().time) {
    return keys.back().value;
  }
  const auto* lower = lower_key(keys, sample_time);
  const auto* upper = upper_key(keys, sample_time);
  if (lower == nullptr || upper == nullptr) {
    return keys.front().value;
  }
  const float span = upper->time - lower->time;
  const float alpha = (sample_time - lower->time) / span;
  return glm::mix(lower->value, upper->value, alpha);
}

glm::quat sample_quaternion(const std::vector<QuaternionKeyframe>& keys, float time,
                            float duration) {
  const float sample_time = clamped_time(time, duration);
  if (keys.empty()) {
    return glm::quat(1.0F, 0.0F, 0.0F, 0.0F);
  }
  if (sample_time <= keys.front().time) {
    return keys.front().value;
  }
  if (sample_time >= keys.back().time) {
    return keys.back().value;
  }
  const auto* lower = lower_key(keys, sample_time);
  const auto* upper = upper_key(keys, sample_time);
  if (lower == nullptr || upper == nullptr) {
    return keys.front().value;
  }
  glm::quat end = upper->value;
  if (glm::dot(lower->value, end) < 0.0F) {
    end = -end;
  }
  return glm::normalize(glm::mix(lower->value, end, (sample_time - lower->time) /
                                                   (upper->time - lower->time)));
}

scene::Entity scene_entity(EntityId id) {
  if (id == invalid_entity || id > static_cast<EntityId>(std::numeric_limits<scene::EntityId>::max())) {
    throw AnimationError("animation entity ID is outside the EnTT identifier range");
  }
  return static_cast<scene::Entity>(static_cast<scene::EntityId>(id));
}

void require_scene_transform(scene::Scene& scene, EntityId id) {
  const auto entity = scene_entity(id);
  if (!scene.valid(entity)) {
    throw AnimationError("animation entity is not valid in the target scene");
  }
  if (!scene.has_component<scene::Transform>(entity)) {
    throw AnimationError("animated entity does not have a Transform component");
  }
}

}  // namespace

AnimationClip::AnimationClip(std::string name, float duration, bool looping)
    : name_(std::move(name)), duration_(duration), looping_(looping) {
  if (name_.empty()) {
    throw AnimationError("animation clip name cannot be empty");
  }
  if (!finite(duration_) || duration_ <= 0.0F) {
    throw AnimationError("animation clip duration must be finite and positive");
  }
}

const std::string& AnimationClip::name() const noexcept {
  return name_;
}

float AnimationClip::duration() const noexcept {
  return duration_;
}

bool AnimationClip::looping() const noexcept {
  return looping_;
}

void AnimationClip::set_position_keys(std::vector<Vec3Keyframe> keys) {
  validate_keys(keys, duration_, [](const glm::vec3& value) {
    if (!finite(value)) {
      throw AnimationError("position keys must contain finite values");
    }
  }, "position");
  position_keys_ = std::move(keys);
}

void AnimationClip::set_rotation_keys(std::vector<QuaternionKeyframe> keys) {
  validate_keys(keys, duration_, [](const glm::quat& value) { (void)normalized(value); },
                "rotation");
  for (auto& key : keys) {
    key.value = normalized(key.value);
  }
  rotation_keys_ = std::move(keys);
}

void AnimationClip::set_scale_keys(std::vector<Vec3Keyframe> keys) {
  validate_keys(keys, duration_, [](const glm::vec3& value) {
    if (!finite(value)) {
      throw AnimationError("scale keys must contain finite values");
    }
  }, "scale");
  scale_keys_ = std::move(keys);
}

const std::vector<Vec3Keyframe>& AnimationClip::position_keys() const noexcept {
  return position_keys_;
}

const std::vector<QuaternionKeyframe>& AnimationClip::rotation_keys() const noexcept {
  return rotation_keys_;
}

const std::vector<Vec3Keyframe>& AnimationClip::scale_keys() const noexcept {
  return scale_keys_;
}

glm::vec3 AnimationClip::position_at(float time) const {
  return sample_vec3(position_keys_, time, duration_, glm::vec3(0.0F));
}

glm::quat AnimationClip::rotation_at(float time) const {
  return sample_quaternion(rotation_keys_, time, duration_);
}

glm::vec3 AnimationClip::scale_at(float time) const {
  return sample_vec3(scale_keys_, time, duration_, glm::vec3(1.0F));
}

TransformAnimator::Player& TransformAnimator::require_player(EntityId entity) {
  const auto it = players_.find(entity);
  if (it == players_.end()) {
    throw AnimationError("entity does not have an animation player");
  }
  return it->second;
}

const TransformAnimator::Player& TransformAnimator::require_player(EntityId entity) const {
  const auto it = players_.find(entity);
  if (it == players_.end()) {
    throw AnimationError("entity does not have an animation player");
  }
  return it->second;
}

void TransformAnimator::play(EntityId entity, AnimationClip clip) {
  (void)scene_entity(entity);
  players_.insert_or_assign(entity, Player{std::move(clip), 0.0F, true});
}

bool TransformAnimator::remove(EntityId entity) {
  return players_.erase(entity) != 0U;
}

void TransformAnimator::clear() noexcept {
  players_.clear();
}

bool TransformAnimator::contains(EntityId entity) const noexcept {
  return players_.find(entity) != players_.end();
}

std::size_t TransformAnimator::size() const noexcept {
  return players_.size();
}

float TransformAnimator::time(EntityId entity) const {
  return require_player(entity).time;
}

void TransformAnimator::set_time(EntityId entity, float time) {
  auto& player = require_player(entity);
  if (!finite(time) || time < 0.0F || time > player.clip.duration()) {
    throw AnimationError("animation scrub time is outside the clip");
  }
  player.time = time;
  player.playing = player.clip.looping() || time < player.clip.duration();
}

void TransformAnimator::apply(EntityId entity, scene::Scene& target) const {
  require_scene_transform(target, entity);
  const auto& player = require_player(entity);
  const auto scene_id = scene_entity(entity);
  auto& transform = target.get_component<scene::Transform>(scene_id);
  if (!player.clip.position_keys().empty()) {
    transform.position = player.clip.position_at(player.time);
  }
  if (!player.clip.rotation_keys().empty()) {
    transform.rotation = player.clip.rotation_at(player.time);
  }
  if (!player.clip.scale_keys().empty()) {
    transform.scale = player.clip.scale_at(player.time);
  }
}

std::size_t TransformAnimator::update(float delta_seconds, scene::Scene& target) {
  if (!finite(delta_seconds) || delta_seconds < 0.0F) {
    throw AnimationError("animation delta time must be finite and non-negative");
  }
  // Validate the whole batch before changing any playback state or scene data.
  for (const auto& [entity, player] : players_) {
    if (player.playing) {
      require_scene_transform(target, entity);
      if (!finite(player.time + delta_seconds)) {
        throw AnimationError("animation playback time overflowed");
      }
    }
  }

  std::size_t updated = 0;
  for (auto& [entity, player] : players_) {
    if (!player.playing) {
      continue;
    }
    const float next = player.time + delta_seconds;
    if (!finite(next)) {
      throw AnimationError("animation playback time overflowed");
    }
    if (player.clip.looping()) {
      player.time = std::fmod(next, player.clip.duration());
      if (player.time < 0.0F) {
        player.time += player.clip.duration();
      }
    } else if (next >= player.clip.duration()) {
      player.time = player.clip.duration();
      player.playing = false;
    } else {
      player.time = next;
    }
    apply(entity, target);
    ++updated;
  }
  return updated;
}

}  // namespace sakura::animation
