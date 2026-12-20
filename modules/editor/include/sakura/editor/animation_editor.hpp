#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "sakura/animation/animation.hpp"
#include "sakura/scene/scene.hpp"

namespace sakura::editor {

class AnimationEditorError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Headless authoring for runtime AnimationClip values. The library is owned by
// this editor; callers can copy a clip into TransformAnimator for playback.
// apply_preview evaluates a clip at a specific time and writes a real Scene
// Transform without advancing an animator. This is not an ImGui timeline,
// asset browser, clip-file codec, or skeletal-clip editor.
class AnimationEditor {
 public:
  AnimationEditor() = default;

  void create_clip(const std::string& name, float duration, bool looping = true);
  bool remove_clip(const std::string& name);
  void rename_clip(const std::string& name, const std::string& new_name);
  void set_duration(const std::string& name, float duration);
  void set_looping(const std::string& name, bool looping);

  bool has_clip(const std::string& name) const;
  std::size_t clip_count() const noexcept;
  std::vector<std::string> clip_names() const;
  const animation::AnimationClip& clip(const std::string& name) const;

  // Replacing a track uses the same validation as AnimationClip. Empty key
  // lists remove that track. Rotation keys are normalized by AnimationClip.
  void set_position_keys(const std::string& name, std::vector<animation::Vec3Keyframe> keys);
  void set_rotation_keys(const std::string& name,
                         std::vector<animation::QuaternionKeyframe> keys);
  void set_scale_keys(const std::string& name, std::vector<animation::Vec3Keyframe> keys);

  // Keyframe commands insert in time order and reject duplicate times. Updating
  // a key may move it to a new time; the resulting track must remain valid.
  void add_position_key(const std::string& name, const animation::Vec3Keyframe& key);
  void add_rotation_key(const std::string& name, const animation::QuaternionKeyframe& key);
  void add_scale_key(const std::string& name, const animation::Vec3Keyframe& key);
  void update_position_key(const std::string& name, std::size_t index,
                           const animation::Vec3Keyframe& key);
  void update_rotation_key(const std::string& name, std::size_t index,
                           const animation::QuaternionKeyframe& key);
  void update_scale_key(const std::string& name, std::size_t index,
                        const animation::Vec3Keyframe& key);
  void remove_position_key(const std::string& name, std::size_t index);
  void remove_rotation_key(const std::string& name, std::size_t index);
  void remove_scale_key(const std::string& name, std::size_t index);

  // Applies the selected clip at time to an entity's real Transform. The target
  // Scene is borrowed only for this call; no playback state is retained.
  void apply_preview(scene::Scene& target, scene::Entity entity, const std::string& name,
                     float time) const;

  // Library edits are undoable. Preview calls do not create history entries.
  bool undo();
  bool redo();
  void clear_history() noexcept;
  std::size_t undo_count() const noexcept;
  std::size_t redo_count() const noexcept;

 private:
  using ClipLibrary = std::unordered_map<std::string, animation::AnimationClip>;

  const animation::AnimationClip& require_clip(const std::string& name) const;
  template <typename Mutate>
  void edit_clip(const std::string& name, Mutate&& mutate);
  void commit(ClipLibrary next);

  ClipLibrary clips_;
  std::vector<ClipLibrary> undo_stack_;
  std::vector<ClipLibrary> redo_stack_;
};

}  // namespace sakura::editor
