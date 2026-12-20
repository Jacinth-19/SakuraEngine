#include "sakura/animation/animation_graph.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace sakura::animation {
namespace {

bool finite(float value) {
  return std::isfinite(value);
}

}  // namespace

void AnimationGraph::add_clip(SkeletonClip clip) {
  const std::string name = clip.name();
  if (clips_.find(name) != clips_.end()) {
    throw AnimationError("animation graph already contains the requested clip");
  }
  clips_.emplace(name, std::move(clip));
}

bool AnimationGraph::has_clip(const std::string& name) const {
  return clips_.find(name) != clips_.end();
}

std::size_t AnimationGraph::clip_count() const noexcept {
  return clips_.size();
}

AnimationGraph::State& AnimationGraph::require_state(const SkeletalMesh& mesh) {
  const auto it = states_.find(&mesh);
  if (it == states_.end()) {
    throw AnimationError("mesh does not have an animation graph state");
  }
  return it->second;
}

const AnimationGraph::State& AnimationGraph::require_state(const SkeletalMesh& mesh) const {
  const auto it = states_.find(&mesh);
  if (it == states_.end()) {
    throw AnimationError("mesh does not have an animation graph state");
  }
  return it->second;
}

AnimationGraph::Playback AnimationGraph::advance_playback(const SkeletonClip& clip,
                                                          Playback playback,
                                                          float delta_seconds) const {
  if (!playback.playing) {
    return playback;
  }
  const float next = playback.time + delta_seconds;
  if (!finite(next)) {
    throw AnimationError("animation graph playback time overflowed");
  }
  if (clip.looping()) {
    playback.time = std::fmod(next, clip.duration());
    if (playback.time < 0.0F) {
      playback.time += clip.duration();
    }
    playback.playing = true;
  } else if (next >= clip.duration()) {
    playback.time = clip.duration();
    playback.playing = false;
  } else {
    playback.time = next;
    playback.playing = true;
  }
  return playback;
}

std::vector<glm::mat4> AnimationGraph::evaluate_current(const State& state,
                                                        float time) const {
  if (state.mesh == nullptr) {
    throw AnimationError("animation graph state has no bound mesh");
  }
  const auto pose = sample_skeleton_pose(state.current_clip, *state.mesh, time);
  std::vector<glm::mat4> result(pose.size());
  for (std::size_t index = 0; index < pose.size(); ++index) {
    result[index] = compose_bone_transform(pose[index]);
  }
  return result;
}

std::vector<glm::mat4> AnimationGraph::evaluate_transition(
    const State& state, float previous_time, float current_time, float weight) const {
  if (!state.previous_clip.has_value()) {
    throw AnimationError("animation graph transition has no previous clip");
  }
  SkeletalClipBlender blender(*state.previous_clip, state.current_clip);
  blender.set_weight(weight);
  return blender.evaluate(*state.mesh, previous_time, current_time);
}

void AnimationGraph::play(SkeletalMesh& mesh, const std::string& clip_name) {
  const auto clip = clips_.find(clip_name);
  if (clip == clips_.end()) {
    throw AnimationError("animation graph does not contain the requested clip");
  }
  State candidate{&mesh, clip->second, Playback{0.0F, true}, std::nullopt,
                  Playback{0.0F, true}, 0.0F, 0.0F, false};
  (void)evaluate_current(candidate, 0.0F);
  states_.insert_or_assign(&mesh, std::move(candidate));
}

void AnimationGraph::transition_to(SkeletalMesh& mesh, const std::string& clip_name,
                                   float duration) {
  State& state = require_state(mesh);
  if (state.transitioning) {
    throw AnimationError("cannot start another transition while one is active");
  }
  const auto clip = clips_.find(clip_name);
  if (clip == clips_.end()) {
    throw AnimationError("animation graph does not contain the requested clip");
  }
  if (!finite(duration) || duration < 0.0F) {
    throw AnimationError("animation graph transition duration must be finite and non-negative");
  }

  if (duration == 0.0F) {
    State candidate{&mesh, clip->second, Playback{0.0F, true}, std::nullopt,
                    Playback{0.0F, true}, 0.0F, 0.0F, false};
    (void)evaluate_current(candidate, 0.0F);
    states_.insert_or_assign(&mesh, std::move(candidate));
    return;
  }

  // Validate both clips and the initial crossfade before replacing the state.
  SkeletalClipBlender validation(state.current_clip, clip->second);
  validation.set_weight(0.0F);
  (void)validation.evaluate(mesh, state.current.time, 0.0F);
  State candidate = state;
  candidate.previous_clip = state.current_clip;
  candidate.previous = state.current;
  candidate.current_clip = clip->second;
  candidate.current = Playback{0.0F, true};
  candidate.transition_elapsed = 0.0F;
  candidate.transition_duration = duration;
  candidate.transitioning = true;
  states_.insert_or_assign(&mesh, std::move(candidate));
}

bool AnimationGraph::remove(const SkeletalMesh& mesh) {
  return states_.erase(&mesh) != 0U;
}

void AnimationGraph::clear() noexcept {
  states_.clear();
}

bool AnimationGraph::contains(const SkeletalMesh& mesh) const noexcept {
  return states_.find(&mesh) != states_.end();
}

std::size_t AnimationGraph::size() const noexcept {
  return states_.size();
}

const std::string& AnimationGraph::current_clip_name(const SkeletalMesh& mesh) const {
  return require_state(mesh).current_clip.name();
}

float AnimationGraph::current_time(const SkeletalMesh& mesh) const {
  return require_state(mesh).current.time;
}

bool AnimationGraph::is_transitioning(const SkeletalMesh& mesh) const {
  return require_state(mesh).transitioning;
}

void AnimationGraph::apply(SkeletalMesh& mesh) const {
  const State& state = require_state(mesh);
  std::vector<glm::mat4> pose;
  if (state.transitioning) {
    if (!finite(state.transition_duration) || state.transition_duration <= 0.0F) {
      throw AnimationError("animation graph transition duration is invalid");
    }
    const float weight = std::clamp(state.transition_elapsed / state.transition_duration,
                                    0.0F, 1.0F);
    pose = evaluate_transition(state, state.previous.time, state.current.time, weight);
  } else {
    pose = evaluate_current(state, state.current.time);
  }
  state.mesh->set_pose(pose);
}

std::size_t AnimationGraph::update(float delta_seconds) {
  if (!finite(delta_seconds) || delta_seconds < 0.0F) {
    throw AnimationError("animation graph delta time must be finite and non-negative");
  }

  struct Pending {
    State* state;
    std::vector<glm::mat4> pose;
    Playback current;
    Playback previous;
    float transition_elapsed;
    bool transitioning;
    bool clear_previous;
  };
  std::vector<Pending> pending;
  pending.reserve(states_.size());

  for (auto& [mesh, state] : states_) {
    (void)mesh;
    if (!state.transitioning && !state.current.playing) {
      continue;
    }
    Playback next_current = advance_playback(state.current_clip, state.current, delta_seconds);
    Playback next_previous = state.previous;
    float next_elapsed = state.transition_elapsed;
    bool next_transitioning = state.transitioning;
    bool clear_previous = false;
    std::vector<glm::mat4> pose;

    if (state.transitioning) {
      if (!state.previous_clip.has_value() ||
          !finite(state.transition_duration) || state.transition_duration <= 0.0F) {
        throw AnimationError("animation graph transition state is invalid");
      }
      next_previous = advance_playback(*state.previous_clip, state.previous, delta_seconds);
      next_elapsed += delta_seconds;
      if (!finite(next_elapsed)) {
        throw AnimationError("animation graph transition time overflowed");
      }
      const float weight = next_elapsed >= state.transition_duration
                               ? 1.0F
                               : next_elapsed / state.transition_duration;
      pose = evaluate_transition(state, next_previous.time, next_current.time, weight);
      if (next_elapsed >= state.transition_duration) {
        next_transitioning = false;
        clear_previous = true;
      }
    } else {
      pose = evaluate_current(state, next_current.time);
    }
    pending.push_back(Pending{&state, std::move(pose), next_current, next_previous,
                              next_elapsed, next_transitioning, clear_previous});
  }

  for (auto& item : pending) {
    item.state->mesh->set_pose(item.pose);
    item.state->current = item.current;
    item.state->previous = item.previous;
    item.state->transition_elapsed = item.transition_elapsed;
    item.state->transitioning = item.transitioning;
    if (item.clear_previous) {
      item.state->previous_clip.reset();
    }
  }
  return pending.size();
}

}  // namespace sakura::animation
