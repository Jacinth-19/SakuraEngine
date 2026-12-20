#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "sakura/animation/skinning.hpp"

namespace sakura::animation {

// A complete local TRS value for one bone. Clips use these values rather than
// interpolating matrices, so rotations use shortest-path quaternion sampling.
struct BoneTransform {
  glm::vec3 position{0.0F};
  glm::quat rotation{1.0F, 0.0F, 0.0F, 0.0F};
  glm::vec3 scale{1.0F};
};

using BoneKeyframe = Keyframe<BoneTransform>;

// A named bone track. A clip may contain a subset of the mesh's bones; bones
// without tracks retain their current local pose during playback.
struct BoneTrack {
  std::string bone_name;
  std::vector<BoneKeyframe> keys;
};

class SkeletonClip {
 public:
  SkeletonClip(std::string name, float duration, bool looping = true);

  const std::string& name() const noexcept;
  float duration() const noexcept;
  bool looping() const noexcept;

  // Sets or replaces a track. An empty key list removes the track.
  void set_track(std::string bone_name, std::vector<BoneKeyframe> keys);
  bool has_track(const std::string& bone_name) const;
  const std::vector<BoneTrack>& tracks() const noexcept;

  // Samples one track with clamped time and shortest-path quaternion blending.
  BoneTransform sample(const std::string& bone_name, float time) const;

 private:
  std::string name_;
  float duration_;
  bool looping_;
  std::vector<BoneTrack> tracks_;
};

// Owns playback state for explicitly bound SkeletalMesh instances. A bound mesh
// must not be moved or destroyed while it is bound; the animator does not own
// or reset the mesh. The animator and bound meshes are not thread-safe.
class SkeletalAnimator {
 public:
  void play(SkeletalMesh& mesh, SkeletonClip clip);
  bool remove(const SkeletalMesh& mesh);
  void clear() noexcept;

  bool contains(const SkeletalMesh& mesh) const noexcept;
  std::size_t size() const noexcept;
  float time(const SkeletalMesh& mesh) const;
  void set_time(const SkeletalMesh& mesh, float time);

  // Applies the current clip pose without advancing playback.
  void apply(SkeletalMesh& mesh) const;

  // Advances all active players and writes their sampled poses. Non-looping
  // clips remain applied at their final pose after finishing.
  std::size_t update(float delta_seconds);

 private:
  struct Player {
    SkeletalMesh* mesh{nullptr};
    SkeletonClip clip;
    float time{0.0F};
    bool playing{true};
  };

  Player& require_player(const SkeletalMesh& mesh);
  const Player& require_player(const SkeletalMesh& mesh) const;
  std::vector<glm::mat4> evaluate_pose(const Player& player, float time) const;

  std::unordered_map<const SkeletalMesh*, Player> players_;
};

}  // namespace sakura::animation
