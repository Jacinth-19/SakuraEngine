#include "sakura/editor/animation_editor.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace sakura::editor {
namespace {

AnimationEditorError animation_error(const animation::AnimationError& error) {
  return AnimationEditorError(std::string("animation editor error: ") + error.what());
}

void validate_key_time(float time, float duration) {
  if (!std::isfinite(time) || time < 0.0F || time > duration) {
    throw AnimationEditorError("animation key time must be finite and within the clip");
  }
}

template <typename T>
void insert_key(std::vector<animation::Keyframe<T>>& keys,
                const animation::Keyframe<T>& key, float duration) {
  validate_key_time(key.time, duration);
  const auto position = std::lower_bound(
      keys.begin(), keys.end(), key.time,
      [](const animation::Keyframe<T>& existing, float time) { return existing.time < time; });
  if (position != keys.end() && position->time == key.time) {
    throw AnimationEditorError("animation key times must be unique");
  }
  keys.insert(position, key);
}

template <typename T>
void update_key(std::vector<animation::Keyframe<T>>& keys, std::size_t index,
                const animation::Keyframe<T>& key, float duration) {
  if (index >= keys.size()) {
    throw AnimationEditorError("animation key index is out of range");
  }
  validate_key_time(key.time, duration);
  keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(index));
  insert_key(keys, key, duration);
}

template <typename T>
void remove_key(std::vector<animation::Keyframe<T>>& keys, std::size_t index) {
  if (index >= keys.size()) {
    throw AnimationEditorError("animation key index is out of range");
  }
  keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(index));
}

animation::AnimationClip copy_clip(const animation::AnimationClip& source,
                                   const std::string& name, float duration, bool looping) {
  animation::AnimationClip result(name, duration, looping);
  result.set_position_keys(source.position_keys());
  result.set_rotation_keys(source.rotation_keys());
  result.set_scale_keys(source.scale_keys());
  return result;
}

}  // namespace

const animation::AnimationClip& AnimationEditor::require_clip(const std::string& name) const {
  const auto found = clips_.find(name);
  if (found == clips_.end()) {
    throw AnimationEditorError("animation editor does not contain the requested clip");
  }
  return found->second;
}

template <typename Mutate>
void AnimationEditor::edit_clip(const std::string& name, Mutate&& mutate) {
  if (clips_.find(name) == clips_.end()) {
    throw AnimationEditorError("animation editor does not contain the requested clip");
  }
  ClipLibrary next = clips_;
  auto found = next.find(name);
  try {
    mutate(found->second);
  } catch (const AnimationEditorError&) {
    throw;
  } catch (const animation::AnimationError& error) {
    throw animation_error(error);
  }
  commit(std::move(next));
}

void AnimationEditor::commit(ClipLibrary next) {
  // Copy the current library before changing it. swap is non-throwing for the
  // standard allocator used by ClipLibrary, so a failed edit leaves history and
  // clip data in their previous state.
  undo_stack_.push_back(clips_);
  try {
    clips_.swap(next);
  } catch (...) {
    undo_stack_.pop_back();
    throw;
  }
  redo_stack_.clear();
}

void AnimationEditor::create_clip(const std::string& name, float duration, bool looping) {
  if (clips_.find(name) != clips_.end()) {
    throw AnimationEditorError("animation editor already contains the requested clip");
  }
  try {
    ClipLibrary next = clips_;
    next.emplace(name, animation::AnimationClip(name, duration, looping));
    commit(std::move(next));
  } catch (const animation::AnimationError& error) {
    throw animation_error(error);
  }
}

bool AnimationEditor::remove_clip(const std::string& name) {
  const auto found = clips_.find(name);
  if (found == clips_.end()) {
    return false;
  }
  ClipLibrary next = clips_;
  next.erase(found->first);
  commit(std::move(next));
  return true;
}

void AnimationEditor::rename_clip(const std::string& name, const std::string& new_name) {
  require_clip(name);
  if (name == new_name) {
    return;
  }
  if (clips_.find(new_name) != clips_.end()) {
    throw AnimationEditorError("animation editor already contains the requested clip name");
  }
  try {
    ClipLibrary next = clips_;
    const auto found = next.find(name);
    animation::AnimationClip replacement = copy_clip(
        found->second, new_name, found->second.duration(), found->second.looping());
    next.erase(found);
    next.emplace(new_name, std::move(replacement));
    commit(std::move(next));
  } catch (const animation::AnimationError& error) {
    throw animation_error(error);
  }
}

void AnimationEditor::set_duration(const std::string& name, float duration) {
  require_clip(name);
  try {
    ClipLibrary next = clips_;
    const auto found = next.find(name);
    animation::AnimationClip replacement = copy_clip(
        found->second, name, duration, found->second.looping());
    next.insert_or_assign(name, std::move(replacement));
    commit(std::move(next));
  } catch (const animation::AnimationError& error) {
    throw animation_error(error);
  }
}

void AnimationEditor::set_looping(const std::string& name, bool looping) {
  require_clip(name);
  try {
    ClipLibrary next = clips_;
    const auto found = next.find(name);
    animation::AnimationClip replacement = copy_clip(
        found->second, name, found->second.duration(), looping);
    next.insert_or_assign(name, std::move(replacement));
    commit(std::move(next));
  } catch (const animation::AnimationError& error) {
    throw animation_error(error);
  }
}

bool AnimationEditor::has_clip(const std::string& name) const {
  return clips_.find(name) != clips_.end();
}

std::size_t AnimationEditor::clip_count() const noexcept {
  return clips_.size();
}

std::vector<std::string> AnimationEditor::clip_names() const {
  std::vector<std::string> names;
  names.reserve(clips_.size());
  for (const auto& [name, clip] : clips_) {
    (void)clip;
    names.push_back(name);
  }
  std::sort(names.begin(), names.end());
  return names;
}

const animation::AnimationClip& AnimationEditor::clip(const std::string& name) const {
  return require_clip(name);
}

void AnimationEditor::set_position_keys(const std::string& name,
                                        std::vector<animation::Vec3Keyframe> keys) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    value.set_position_keys(std::move(keys));
  });
}

void AnimationEditor::set_rotation_keys(const std::string& name,
                                        std::vector<animation::QuaternionKeyframe> keys) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    value.set_rotation_keys(std::move(keys));
  });
}

void AnimationEditor::set_scale_keys(const std::string& name,
                                     std::vector<animation::Vec3Keyframe> keys) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    value.set_scale_keys(std::move(keys));
  });
}

void AnimationEditor::add_position_key(const std::string& name,
                                       const animation::Vec3Keyframe& key) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    auto keys = value.position_keys();
    insert_key(keys, key, value.duration());
    value.set_position_keys(std::move(keys));
  });
}

void AnimationEditor::add_rotation_key(const std::string& name,
                                       const animation::QuaternionKeyframe& key) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    auto keys = value.rotation_keys();
    insert_key(keys, key, value.duration());
    value.set_rotation_keys(std::move(keys));
  });
}

void AnimationEditor::add_scale_key(const std::string& name,
                                    const animation::Vec3Keyframe& key) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    auto keys = value.scale_keys();
    insert_key(keys, key, value.duration());
    value.set_scale_keys(std::move(keys));
  });
}

void AnimationEditor::update_position_key(const std::string& name, std::size_t index,
                                          const animation::Vec3Keyframe& key) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    auto keys = value.position_keys();
    update_key(keys, index, key, value.duration());
    value.set_position_keys(std::move(keys));
  });
}

void AnimationEditor::update_rotation_key(const std::string& name, std::size_t index,
                                          const animation::QuaternionKeyframe& key) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    auto keys = value.rotation_keys();
    update_key(keys, index, key, value.duration());
    value.set_rotation_keys(std::move(keys));
  });
}

void AnimationEditor::update_scale_key(const std::string& name, std::size_t index,
                                       const animation::Vec3Keyframe& key) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    auto keys = value.scale_keys();
    update_key(keys, index, key, value.duration());
    value.set_scale_keys(std::move(keys));
  });
}

void AnimationEditor::remove_position_key(const std::string& name, std::size_t index) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    auto keys = value.position_keys();
    remove_key(keys, index);
    value.set_position_keys(std::move(keys));
  });
}

void AnimationEditor::remove_rotation_key(const std::string& name, std::size_t index) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    auto keys = value.rotation_keys();
    remove_key(keys, index);
    value.set_rotation_keys(std::move(keys));
  });
}

void AnimationEditor::remove_scale_key(const std::string& name, std::size_t index) {
  edit_clip(name, [&](animation::AnimationClip& value) {
    auto keys = value.scale_keys();
    remove_key(keys, index);
    value.set_scale_keys(std::move(keys));
  });
}

void AnimationEditor::apply_preview(scene::Scene& target, scene::Entity entity,
                                    const std::string& name, float time) const {
  const animation::AnimationClip& source = require_clip(name);
  try {
    animation::TransformAnimator animator;
    const auto id = static_cast<animation::EntityId>(entt::to_integral(entity));
    animator.play(id, source);
    animator.set_time(id, time);
    animator.apply(id, target);
  } catch (const animation::AnimationError& error) {
    throw animation_error(error);
  }
}

bool AnimationEditor::undo() {
  if (undo_stack_.empty()) {
    return false;
  }
  redo_stack_.reserve(redo_stack_.size() + 1U);
  redo_stack_.push_back(clips_);
  try {
    clips_.swap(undo_stack_.back());
  } catch (...) {
    redo_stack_.pop_back();
    throw;
  }
  undo_stack_.pop_back();
  return true;
}

bool AnimationEditor::redo() {
  if (redo_stack_.empty()) {
    return false;
  }
  undo_stack_.reserve(undo_stack_.size() + 1U);
  undo_stack_.push_back(clips_);
  try {
    clips_.swap(redo_stack_.back());
  } catch (...) {
    undo_stack_.pop_back();
    throw;
  }
  redo_stack_.pop_back();
  return true;
}

void AnimationEditor::clear_history() noexcept {
  undo_stack_.clear();
  redo_stack_.clear();
}

std::size_t AnimationEditor::undo_count() const noexcept {
  return undo_stack_.size();
}

std::size_t AnimationEditor::redo_count() const noexcept {
  return redo_stack_.size();
}

}  // namespace sakura::editor
