#include "sakura/editor/animation_editor.hpp"

#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "test_framework.hpp"

namespace {

using sakura::animation::AnimationClip;
using sakura::animation::QuaternionKeyframe;
using sakura::animation::TransformAnimator;
using sakura::animation::Vec3Keyframe;
using sakura::editor::AnimationEditor;
using sakura::editor::AnimationEditorError;
using sakura::scene::Entity;
using sakura::scene::Scene;
using sakura::scene::Transform;

bool near(float actual, float expected, float tolerance = 0.0002F) {
  return std::abs(actual - expected) <= tolerance;
}

bool near(const glm::vec3& actual, const glm::vec3& expected, float tolerance = 0.0002F) {
  return near(actual.x, expected.x, tolerance) && near(actual.y, expected.y, tolerance) &&
         near(actual.z, expected.z, tolerance);
}

template <typename Function>
bool editor_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const AnimationEditorError&) {
    return true;
  }
  return false;
}

sakura::animation::EntityId id_of(Entity entity) {
  return static_cast<sakura::animation::EntityId>(entt::to_integral(entity));
}

void clip_library_and_history() {
  AnimationEditor editor;
  SAKURA_CHECK(editor.clip_count() == 0U);
  SAKURA_CHECK(!editor.undo());
  SAKURA_CHECK(!editor.redo());

  editor.create_clip("move", 2.0F, false);
  editor.create_clip("idle", 1.0F, true);
  SAKURA_CHECK(editor.clip_count() == 2U);
  const std::vector<std::string> expected_names = {"idle", "move"};
  SAKURA_CHECK(editor.clip_names() == expected_names);
  SAKURA_CHECK(!editor.clip("move").looping());

  const auto history_before_errors = editor.undo_count();
  SAKURA_CHECK(editor_error_from([&] { editor.create_clip("move", 1.0F); }));
  SAKURA_CHECK(editor_error_from([&] { editor.create_clip("", 1.0F); }));
  SAKURA_CHECK(editor_error_from([&] { editor.create_clip("bad", 0.0F); }));
  SAKURA_CHECK(editor.clip_count() == 2U);
  SAKURA_CHECK(editor.undo_count() == history_before_errors);

  editor.add_position_key("move", Vec3Keyframe{1.0F, glm::vec3(2.0F, 0.0F, 0.0F)});
  editor.add_position_key("move", Vec3Keyframe{0.0F, glm::vec3(0.0F)});
  editor.add_position_key("move", Vec3Keyframe{2.0F, glm::vec3(4.0F, 0.0F, 0.0F)});
  SAKURA_CHECK(editor.clip("move").position_keys().size() == 3U);
  SAKURA_CHECK(near(editor.clip("move").position_keys()[0].time, 0.0F));
  SAKURA_CHECK(near(editor.clip("move").position_keys()[1].time, 1.0F));
  SAKURA_CHECK(near(editor.clip("move").position_keys()[2].time, 2.0F));

  const auto history_before_bad_duration = editor.undo_count();
  SAKURA_CHECK(editor_error_from([&] { editor.set_duration("move", 1.0F); }));
  SAKURA_CHECK(near(editor.clip("move").duration(), 2.0F));
  SAKURA_CHECK(editor.clip("move").position_keys().size() == 3U);
  SAKURA_CHECK(editor.undo_count() == history_before_bad_duration);

  editor.set_duration("move", 3.0F);
  SAKURA_CHECK(near(editor.clip("move").duration(), 3.0F));
  SAKURA_CHECK(editor.clip("move").position_keys().size() == 3U);
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(near(editor.clip("move").duration(), 2.0F));
  SAKURA_CHECK(editor.redo());
  SAKURA_CHECK(near(editor.clip("move").duration(), 3.0F));

  editor.set_looping("move", true);
  SAKURA_CHECK(editor.clip("move").looping());
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(!editor.clip("move").looping());
  SAKURA_CHECK(editor.redo());
  SAKURA_CHECK(editor.clip("move").looping());

  SAKURA_CHECK(editor_error_from([&] { editor.rename_clip("move", "idle"); }));
  SAKURA_CHECK(editor.has_clip("move"));
  editor.rename_clip("move", "walk");
  SAKURA_CHECK(!editor.has_clip("move"));
  SAKURA_CHECK(editor.has_clip("walk"));
  SAKURA_CHECK(editor.clip("walk").name() == "walk");
  SAKURA_CHECK(editor.clip("walk").position_keys().size() == 3U);
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(editor.has_clip("move"));
  SAKURA_CHECK(!editor.has_clip("walk"));
  SAKURA_CHECK(editor.redo());
  SAKURA_CHECK(editor.has_clip("walk"));

  SAKURA_CHECK(editor.remove_clip("idle"));
  SAKURA_CHECK(!editor.has_clip("idle"));
  SAKURA_CHECK(!editor.remove_clip("idle"));
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(editor.has_clip("idle"));
  SAKURA_CHECK(editor.redo());
  SAKURA_CHECK(!editor.has_clip("idle"));

  SAKURA_CHECK(editor.undo());
  editor.create_clip("new_clip", 1.0F);
  SAKURA_CHECK(editor.redo_count() == 0U);
  SAKURA_CHECK(editor.has_clip("new_clip"));
}

void keyframe_commands_validate_and_undo() {
  AnimationEditor editor;
  editor.create_clip("keys", 2.0F, false);
  editor.add_position_key("keys", Vec3Keyframe{1.0F, glm::vec3(1.0F)});
  editor.add_position_key("keys", Vec3Keyframe{0.0F, glm::vec3(0.0F)});
  editor.add_position_key("keys", Vec3Keyframe{2.0F, glm::vec3(2.0F)});

  const auto before_errors = editor.clip("keys").position_keys();
  const auto history_before_errors = editor.undo_count();
  SAKURA_CHECK(editor_error_from([&] {
    editor.add_position_key("keys", Vec3Keyframe{1.0F, glm::vec3(9.0F)});
  }));
  SAKURA_CHECK(editor_error_from([&] {
    editor.add_position_key("keys", Vec3Keyframe{-1.0F, glm::vec3(9.0F)});
  }));
  SAKURA_CHECK(editor_error_from([&] {
    editor.add_position_key("keys", Vec3Keyframe{3.0F, glm::vec3(9.0F)});
  }));
  SAKURA_CHECK(editor_error_from([&] {
    editor.add_position_key("keys", Vec3Keyframe{0.5F, glm::vec3(std::numeric_limits<float>::quiet_NaN())});
  }));
  SAKURA_CHECK(editor_error_from([&] { editor.remove_position_key("keys", 99U); }));
  SAKURA_CHECK(editor_error_from([&] {
    editor.update_position_key("keys", 0U, Vec3Keyframe{2.0F, glm::vec3(9.0F)});
  }));
  SAKURA_CHECK(editor.clip("keys").position_keys().size() == before_errors.size());
  for (std::size_t index = 0; index < before_errors.size(); ++index) {
    SAKURA_CHECK(near(editor.clip("keys").position_keys()[index].time, before_errors[index].time));
    SAKURA_CHECK(near(editor.clip("keys").position_keys()[index].value, before_errors[index].value));
  }
  SAKURA_CHECK(editor.undo_count() == history_before_errors);

  editor.update_position_key("keys", 1U, Vec3Keyframe{1.5F, glm::vec3(5.0F)});
  SAKURA_CHECK(near(editor.clip("keys").position_keys()[1].time, 1.5F));
  SAKURA_CHECK(near(editor.clip("keys").position_keys()[1].value, glm::vec3(5.0F)));
  editor.update_position_key("keys", 0U, Vec3Keyframe{0.5F, glm::vec3(3.0F)});
  SAKURA_CHECK(near(editor.clip("keys").position_keys()[0].time, 0.5F));
  SAKURA_CHECK(near(editor.clip("keys").position_keys()[1].time, 1.5F));
  editor.remove_position_key("keys", 1U);
  SAKURA_CHECK(editor.clip("keys").position_keys().size() == 2U);
  SAKURA_CHECK(near(editor.clip("keys").position_keys()[0].time, 0.5F));
  SAKURA_CHECK(near(editor.clip("keys").position_keys()[1].time, 2.0F));
  SAKURA_CHECK(editor.undo());
  SAKURA_CHECK(editor.clip("keys").position_keys().size() == 3U);
  SAKURA_CHECK(editor.redo());
  SAKURA_CHECK(editor.clip("keys").position_keys().size() == 2U);

  editor.set_position_keys("keys", {});
  SAKURA_CHECK(editor.clip("keys").position_keys().empty());
  SAKURA_CHECK(editor_error_from([&] { editor.remove_position_key("keys", 0U); }));

  const glm::quat identity(1.0F, 0.0F, 0.0F, 0.0F);
  editor.add_rotation_key("keys", QuaternionKeyframe{0.0F, identity});
  editor.add_rotation_key("keys", QuaternionKeyframe{2.0F, glm::quat(0.0F, 1.0F, 0.0F, 0.0F)});
  SAKURA_CHECK(editor.clip("keys").rotation_keys().size() == 2U);
  editor.update_rotation_key("keys", 0U, QuaternionKeyframe{1.0F, glm::quat(2.0F, 0.0F, 0.0F, 0.0F)});
  SAKURA_CHECK(near(editor.clip("keys").rotation_keys()[0].time, 1.0F));
  SAKURA_CHECK(near(glm::length(editor.clip("keys").rotation_keys()[0].value), 1.0F));
  editor.remove_rotation_key("keys", 0U);
  SAKURA_CHECK(editor.clip("keys").rotation_keys().size() == 1U);
  SAKURA_CHECK(editor_error_from([&] {
    editor.set_rotation_keys("keys", {QuaternionKeyframe{1.0F, identity},
                                      QuaternionKeyframe{1.0F, identity}});
  }));
  SAKURA_CHECK(editor.clip("keys").rotation_keys().size() == 1U);

  editor.set_scale_keys("keys", {Vec3Keyframe{0.0F, glm::vec3(1.0F)},
                                 Vec3Keyframe{2.0F, glm::vec3(3.0F)}});
  editor.add_scale_key("keys", Vec3Keyframe{1.0F, glm::vec3(2.0F)});
  SAKURA_CHECK(editor.clip("keys").scale_keys().size() == 3U);
  editor.update_scale_key("keys", 1U, Vec3Keyframe{1.5F, glm::vec3(4.0F)});
  SAKURA_CHECK(near(editor.clip("keys").scale_keys()[1].time, 1.5F));
  editor.remove_scale_key("keys", 0U);
  SAKURA_CHECK(editor.clip("keys").scale_keys().size() == 2U);
  SAKURA_CHECK(editor_error_from([&] {
    editor.add_scale_key("keys", Vec3Keyframe{0.5F, glm::vec3(std::numeric_limits<float>::infinity())});
  }));
  SAKURA_CHECK(editor.clip("keys").scale_keys().size() == 2U);
}

void preview_uses_real_scene_and_runtime_clips() {
  Scene scene("Animation editor preview");
  const Entity entity = scene.create_entity("Animated");
  Transform initial;
  initial.position = glm::vec3(9.0F);
  initial.scale = glm::vec3(2.0F);
  initial.rotation = glm::angleAxis(0.3F, glm::vec3(0.0F, 1.0F, 0.0F));
  scene.add_component<Transform>(entity, initial);

  AnimationEditor editor;
  editor.create_clip("move", 2.0F, false);
  editor.set_position_keys("move", {Vec3Keyframe{0.0F, glm::vec3(0.0F)},
                                    Vec3Keyframe{2.0F, glm::vec3(0.0F, 4.0F, 0.0F)}});
  editor.set_scale_keys("move", {Vec3Keyframe{0.0F, glm::vec3(1.0F)},
                                 Vec3Keyframe{2.0F, glm::vec3(3.0F)}});
  const auto history = editor.undo_count();

  editor.apply_preview(scene, entity, "move", 1.0F);
  SAKURA_CHECK(near(scene.get_component<Transform>(entity).position, glm::vec3(0.0F, 2.0F, 0.0F)));
  SAKURA_CHECK(near(scene.get_component<Transform>(entity).scale, glm::vec3(2.0F)));
  SAKURA_CHECK(near(std::abs(glm::dot(scene.get_component<Transform>(entity).rotation,
                                      initial.rotation)),
                    1.0F));
  SAKURA_CHECK(editor.undo_count() == history);

  editor.apply_preview(scene, entity, "move", 0.0F);
  SAKURA_CHECK(near(scene.get_component<Transform>(entity).position, glm::vec3(0.0F)));
  SAKURA_CHECK(near(scene.get_component<Transform>(entity).scale, glm::vec3(1.0F)));
  editor.apply_preview(scene, entity, "move", 2.0F);
  SAKURA_CHECK(near(scene.get_component<Transform>(entity).position, glm::vec3(0.0F, 4.0F, 0.0F)));
  SAKURA_CHECK(near(scene.get_component<Transform>(entity).scale, glm::vec3(3.0F)));

  const auto before_invalid = scene.get_component<Transform>(entity).position;
  SAKURA_CHECK(editor_error_from([&] { editor.apply_preview(scene, entity, "move", -0.1F); }));
  SAKURA_CHECK(editor_error_from([&] {
    editor.apply_preview(scene, entity, "move", std::numeric_limits<float>::quiet_NaN());
  }));
  SAKURA_CHECK(editor_error_from([&] { editor.apply_preview(scene, entity, "missing", 0.0F); }));
  SAKURA_CHECK(near(scene.get_component<Transform>(entity).position, before_invalid));

  const Entity no_transform = scene.create_entity("No transform");
  SAKURA_CHECK(editor_error_from([&] { editor.apply_preview(scene, no_transform, "move", 0.0F); }));
  SAKURA_CHECK(editor_error_from([&] { editor.apply_preview(scene, sakura::scene::null_entity, "move", 0.0F); }));

  // The edited library value is directly consumable by the existing animator.
  TransformAnimator animator;
  animator.play(id_of(entity), editor.clip("move"));
  SAKURA_CHECK(animator.update(1.0F, scene) == 1U);
  SAKURA_CHECK(near(animator.time(id_of(entity)), 1.0F));
  SAKURA_CHECK(near(scene.get_component<Transform>(entity).position, glm::vec3(0.0F, 2.0F, 0.0F)));

  const Entity original = entity;
  SAKURA_CHECK(scene.destroy_entity(original));
  const Entity recycled = scene.create_entity("Recycled");
  scene.add_component<Transform>(recycled);
  SAKURA_CHECK(entt::to_entity(recycled) == entt::to_entity(original));
  SAKURA_CHECK(editor_error_from([&] { editor.apply_preview(scene, original, "move", 0.0F); }));
  SAKURA_CHECK(near(scene.get_component<Transform>(recycled).position, glm::vec3(0.0F)));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("animation editor clip library and history",
                            clip_library_and_history, failures);
  sakura::testing::run_test("animation editor keyframe validation and undo",
                            keyframe_commands_validate_and_undo, failures);
  sakura::testing::run_test("animation editor preview uses real Scene and runtime clips",
                            preview_uses_real_scene_and_runtime_clips, failures);
  return failures == 0 ? 0 : 1;
}
