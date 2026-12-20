#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "sakura/animation/skeletal_animation.hpp"

namespace sakura::animation {

// A named collection of skeletal clips with one explicitly bound playback
// state per SkeletalMesh. Transitions crossfade from the current clip to the
// requested clip over a finite, non-negative duration. The graph owns clips;
// bound meshes must outlive their states and must not be moved or destroyed.
class AnimationGraph {
 public:
  void add_clip(SkeletonClip clip);
  bool has_clip(const std::string& name) const;
  std::size_t clip_count() const noexcept;

  void play(SkeletalMesh& mesh, const std::string& clip_name);
  void transition_to(SkeletalMesh& mesh, const std::string& clip_name,
                     float duration);
  bool remove(const SkeletalMesh& mesh);
  // Clears bound playback states but retains the graph's clip library.
  void clear() noexcept;

  bool contains(const SkeletalMesh& mesh) const noexcept;
  std::size_t size() const noexcept;
  const std::string& current_clip_name(const SkeletalMesh& mesh) const;
  float current_time(const SkeletalMesh& mesh) const;
  bool is_transitioning(const SkeletalMesh& mesh) const;

  void apply(SkeletalMesh& mesh) const;
  std::size_t update(float delta_seconds);

 private:
  struct Playback {
    float time{0.0F};
    bool playing{true};
  };

  struct State {
    SkeletalMesh* mesh{nullptr};
    SkeletonClip current_clip;
    Playback current;
    std::optional<SkeletonClip> previous_clip;
    Playback previous;
    float transition_elapsed{0.0F};
    float transition_duration{0.0F};
    bool transitioning{false};
  };

  State& require_state(const SkeletalMesh& mesh);
  const State& require_state(const SkeletalMesh& mesh) const;
  Playback advance_playback(const SkeletonClip& clip, Playback playback,
                            float delta_seconds) const;
  std::vector<glm::mat4> evaluate_current(const State& state, float time) const;
  std::vector<glm::mat4> evaluate_transition(const State& state, float previous_time,
                                             float current_time, float weight) const;

  std::unordered_map<std::string, SkeletonClip> clips_;
  std::unordered_map<const SkeletalMesh*, State> states_;
};

}  // namespace sakura::animation
