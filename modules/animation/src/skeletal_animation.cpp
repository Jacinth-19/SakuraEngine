#include "sakura/animation/skeletal_animation.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>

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

bool finite(const glm::mat4& value) {
  for (std::size_t column = 0; column < 4; ++column) {
    const auto& vector = value[column];
    if (!finite(vector.x) || !finite(vector.y) || !finite(vector.z) || !finite(vector.w)) {
      return false;
    }
  }
  return true;
}

glm::quat normalized(const glm::quat& value) {
  if (!finite(value)) {
    throw AnimationError("bone rotation keys must contain finite values");
  }
  const float length_squared = glm::dot(value, value);
  if (!finite(length_squared) || length_squared <= 1.0e-12F) {
    throw AnimationError("bone rotation keys must have a non-zero length");
  }
  return glm::normalize(value);
}

void validate_transform(const BoneTransform& value) {
  if (!finite(value.position)) {
    throw AnimationError("bone position keys must contain finite values");
  }
  (void)normalized(value.rotation);
  if (!finite(value.scale) || value.scale.x == 0.0F || value.scale.y == 0.0F ||
      value.scale.z == 0.0F) {
    throw AnimationError("bone scale keys must be finite and non-zero on every axis");
  }
}

void validate_keys(const std::vector<BoneKeyframe>& keys, float duration) {
  float previous_time = -1.0F;
  for (const auto& key : keys) {
    if (!finite(key.time) || key.time < 0.0F || key.time > duration) {
      throw AnimationError("bone key time is outside the clip");
    }
    if (key.time <= previous_time) {
      throw AnimationError("bone key times must be strictly increasing");
    }
    validate_transform(key.value);
    previous_time = key.time;
  }
}

float clamped_time(float time, float duration) {
  if (!finite(time)) {
    throw AnimationError("skeletal animation sample time must be finite");
  }
  return std::clamp(time, 0.0F, duration);
}

const BoneKeyframe* lower_key(const std::vector<BoneKeyframe>& keys, float time) {
  const auto it = std::lower_bound(keys.begin(), keys.end(), time,
                                   [](const BoneKeyframe& key, float value) {
                                     return key.time < value;
                                   });
  return it == keys.begin() ? nullptr : &*std::prev(it);
}

const BoneKeyframe* upper_key(const std::vector<BoneKeyframe>& keys, float time) {
  const auto it = std::lower_bound(keys.begin(), keys.end(), time,
                                   [](const BoneKeyframe& key, float value) {
                                     return key.time < value;
                                   });
  return it == keys.end() ? nullptr : &*it;
}

BoneTransform sample_track(const BoneTrack& track, float time, float duration) {
  if (track.keys.empty()) {
    throw AnimationError("cannot sample an empty bone track");
  }
  const float sample_time = clamped_time(time, duration);
  if (sample_time <= track.keys.front().time) {
    return track.keys.front().value;
  }
  if (sample_time >= track.keys.back().time) {
    return track.keys.back().value;
  }
  const BoneKeyframe* lower = lower_key(track.keys, sample_time);
  const BoneKeyframe* upper = upper_key(track.keys, sample_time);
  if (lower == nullptr || upper == nullptr) {
    return track.keys.front().value;
  }
  const float alpha = (sample_time - lower->time) / (upper->time - lower->time);
  BoneTransform result;
  result.position = glm::mix(lower->value.position, upper->value.position, alpha);
  result.scale = glm::mix(lower->value.scale, upper->value.scale, alpha);
  glm::quat end = upper->value.rotation;
  if (glm::dot(lower->value.rotation, end) < 0.0F) {
    end = -end;
  }
  result.rotation = glm::normalize(
      glm::mix(lower->value.rotation, end, alpha));
  validate_transform(result);
  return result;
}

glm::mat4 compose(const BoneTransform& value) {
  return glm::translate(glm::mat4(1.0F), value.position) * glm::mat4_cast(value.rotation) *
         glm::scale(glm::mat4(1.0F), value.scale);
}

bool affine(const glm::mat4& value) {
  return value[0][3] == 0.0F && value[1][3] == 0.0F &&
         value[2][3] == 0.0F && value[3][3] == 1.0F;
}

void validate_pose_matrix(const glm::mat4& value) {
  const float determinant = glm::determinant(value);
  if (!finite(value) || !affine(value) || !finite(determinant) || determinant == 0.0F ||
      !finite(glm::inverse(value))) {
    throw AnimationError("sampled bone pose must be a finite, affine, invertible matrix");
  }
}

}  // namespace

SkeletonClip::SkeletonClip(std::string name, float duration, bool looping)
    : name_(std::move(name)), duration_(duration), looping_(looping) {
  if (name_.empty()) {
    throw AnimationError("skeleton clip name cannot be empty");
  }
  if (!finite(duration_) || duration_ <= 0.0F) {
    throw AnimationError("skeleton clip duration must be finite and positive");
  }
}

const std::string& SkeletonClip::name() const noexcept {
  return name_;
}

float SkeletonClip::duration() const noexcept {
  return duration_;
}

bool SkeletonClip::looping() const noexcept {
  return looping_;
}

void SkeletonClip::set_track(std::string bone_name, std::vector<BoneKeyframe> keys) {
  if (bone_name.empty()) {
    throw AnimationError("bone track name cannot be empty");
  }
  auto existing = std::find_if(tracks_.begin(), tracks_.end(), [&](const BoneTrack& track) {
    return track.bone_name == bone_name;
  });
  if (keys.empty()) {
    if (existing != tracks_.end()) {
      tracks_.erase(existing);
    }
    return;
  }
  validate_keys(keys, duration_);
  for (auto& key : keys) {
    key.value.rotation = normalized(key.value.rotation);
  }
  if (existing != tracks_.end()) {
    existing->keys = std::move(keys);
  } else {
    tracks_.push_back(BoneTrack{std::move(bone_name), std::move(keys)});
  }
}

bool SkeletonClip::has_track(const std::string& bone_name) const {
  return std::any_of(tracks_.begin(), tracks_.end(), [&](const BoneTrack& track) {
    return track.bone_name == bone_name;
  });
}

const std::vector<BoneTrack>& SkeletonClip::tracks() const noexcept {
  return tracks_;
}

BoneTransform SkeletonClip::sample(const std::string& bone_name, float time) const {
  const auto it = std::find_if(tracks_.begin(), tracks_.end(), [&](const BoneTrack& track) {
    return track.bone_name == bone_name;
  });
  if (it == tracks_.end()) {
    throw AnimationError("skeleton clip does not contain the requested bone track");
  }
  return sample_track(*it, time, duration_);
}

SkeletalAnimator::Player& SkeletalAnimator::require_player(const SkeletalMesh& mesh) {
  const auto it = players_.find(&mesh);
  if (it == players_.end()) {
    throw AnimationError("mesh does not have a skeletal animation player");
  }
  return it->second;
}

const SkeletalAnimator::Player& SkeletalAnimator::require_player(
    const SkeletalMesh& mesh) const {
  const auto it = players_.find(&mesh);
  if (it == players_.end()) {
    throw AnimationError("mesh does not have a skeletal animation player");
  }
  return it->second;
}

std::vector<glm::mat4> SkeletalAnimator::evaluate_pose(const Player& player,
                                                       float time) const {
  if (player.mesh == nullptr) {
    throw AnimationError("skeletal animation player has no bound mesh");
  }
  const auto& bones = player.mesh->bones();
  const auto& fallback = player.mesh->local_pose();
  if (fallback.size() != bones.size()) {
    throw AnimationError("bound mesh has an inconsistent local pose");
  }

  std::unordered_map<std::string, std::size_t> bone_indices;
  for (std::size_t index = 0; index < bones.size(); ++index) {
    if (bones[index].name.empty() || !bone_indices.emplace(bones[index].name, index).second) {
      throw AnimationError("skeletal animation requires unique, non-empty bone names");
    }
  }
  std::unordered_map<std::string, const BoneTrack*> tracks;
  for (const auto& track : player.clip.tracks()) {
    if (bone_indices.find(track.bone_name) == bone_indices.end()) {
      throw AnimationError("skeleton clip references a bone absent from the bound mesh");
    }
    if (!tracks.emplace(track.bone_name, &track).second) {
      throw AnimationError("skeleton clip contains duplicate bone tracks");
    }
  }

  std::vector<glm::mat4> pose(bones.size());
  for (std::size_t index = 0; index < bones.size(); ++index) {
    const auto track = tracks.find(bones[index].name);
    if (track == tracks.end()) {
      pose[index] = fallback[index];
    } else {
      pose[index] = compose(sample_track(*track->second, time, player.clip.duration()));
    }
    validate_pose_matrix(pose[index]);
  }
  return pose;
}

void SkeletalAnimator::play(SkeletalMesh& mesh, SkeletonClip clip) {
  Player candidate{&mesh, std::move(clip), 0.0F, true};
  // Validate names, tracks, and the initial pose before replacing an existing
  // player or changing the mesh.
  (void)evaluate_pose(candidate, 0.0F);
  players_.insert_or_assign(&mesh, std::move(candidate));
}

bool SkeletalAnimator::remove(const SkeletalMesh& mesh) {
  return players_.erase(&mesh) != 0U;
}

void SkeletalAnimator::clear() noexcept {
  players_.clear();
}

bool SkeletalAnimator::contains(const SkeletalMesh& mesh) const noexcept {
  return players_.find(&mesh) != players_.end();
}

std::size_t SkeletalAnimator::size() const noexcept {
  return players_.size();
}

float SkeletalAnimator::time(const SkeletalMesh& mesh) const {
  return require_player(mesh).time;
}

void SkeletalAnimator::set_time(const SkeletalMesh& mesh, float time) {
  auto& player = require_player(mesh);
  if (!finite(time) || time < 0.0F || time > player.clip.duration()) {
    throw AnimationError("skeletal animation scrub time is outside the clip");
  }
  player.time = time;
  player.playing = player.clip.looping() || time < player.clip.duration();
}

void SkeletalAnimator::apply(SkeletalMesh& mesh) const {
  const auto& player = require_player(mesh);
  std::vector<glm::mat4> pose = evaluate_pose(player, player.time);
  player.mesh->set_pose(pose);
}

std::size_t SkeletalAnimator::update(float delta_seconds) {
  if (!finite(delta_seconds) || delta_seconds < 0.0F) {
    throw AnimationError("skeletal animation delta time must be finite and non-negative");
  }

  struct Pending {
    Player* player;
    std::vector<glm::mat4> pose;
    float time;
    bool playing;
  };
  std::vector<Pending> pending;
  pending.reserve(players_.size());

  // Sample and validate every active player before writing any playback state.
  for (auto& [mesh, player] : players_) {
    (void)mesh;
    if (!player.playing) {
      continue;
    }
    const float next = player.time + delta_seconds;
    if (!finite(next)) {
      throw AnimationError("skeletal animation playback time overflowed");
    }
    float next_time = next;
    bool next_playing = true;
    if (player.clip.looping()) {
      next_time = std::fmod(next, player.clip.duration());
      if (next_time < 0.0F) {
        next_time += player.clip.duration();
      }
    } else if (next >= player.clip.duration()) {
      next_time = player.clip.duration();
      next_playing = false;
    }
    pending.push_back(Pending{&player, evaluate_pose(player, next_time), next_time,
                              next_playing});
  }

  for (auto& item : pending) {
    item.player->mesh->set_pose(item.pose);
    item.player->time = item.time;
    item.player->playing = item.playing;
  }
  return pending.size();
}

}  // namespace sakura::animation
