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

// TRS utilities shared by playback, blending, graphs, and retargeting.
glm::mat4 compose_bone_transform(const BoneTransform& value);
BoneTransform decompose_bone_transform(const glm::mat4& value);
BoneTransform blend_bone_transforms(const BoneTransform& first,
                                    const BoneTransform& second, float weight);

// Samples every bone in a mesh. Tracked bones come from the clip; untracked
// bones are decomposed from the mesh's current local pose. This path requires
// untracked matrices to be representable as TRS without shear.
std::vector<BoneTransform> sample_skeleton_pose(const SkeletonClip& clip,
                                                const SkeletalMesh& mesh, float time);

// Owns two clips and a normalized crossfade weight. Zero selects the first
// clip and one selects the second. Evaluation does not advance either clip.
class SkeletalClipBlender {
 public:
  SkeletalClipBlender(SkeletonClip first, SkeletonClip second);

  void set_weight(float weight);
  float weight() const noexcept;
  const SkeletonClip& first_clip() const noexcept;
  const SkeletonClip& second_clip() const noexcept;

  std::vector<glm::mat4> evaluate(const SkeletalMesh& mesh, float first_time,
                                  float second_time) const;
  void apply(SkeletalMesh& mesh, float first_time, float second_time) const;

 private:
  SkeletonClip first_;
  SkeletonClip second_;
  float weight_{0.0F};
};

struct RetargetBinding {
  std::string source_bone;
  std::string target_bone;
};

// Copies clip tracks through an explicit source-to-target bone-name map.
// Values remain in local TRS space; no automatic axis conversion, scale
// compensation, or root-motion transfer is performed.
class SkeletalRetargeter {
 public:
  SkeletonClip retarget(const SkeletonClip& clip, const SkeletalMesh& source,
                        const SkeletalMesh& target,
                        const std::vector<RetargetBinding>& bindings) const;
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
