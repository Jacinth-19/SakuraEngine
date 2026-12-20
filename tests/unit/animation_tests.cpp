#include "sakura/animation/animation.hpp"

#include <cmath>
#include <string>

#include "test_framework.hpp"

namespace {

using sakura::animation::AnimationClip;
using sakura::animation::AnimationError;
using sakura::animation::QuaternionKeyframe;
using sakura::animation::TransformAnimator;
using sakura::animation::Vec3Keyframe;

bool near(float actual, float expected, float tolerance = 0.0001F) {
  return std::abs(actual - expected) <= tolerance;
}

bool near(const glm::vec3& actual, const glm::vec3& expected, float tolerance = 0.0001F) {
  return near(actual.x, expected.x, tolerance) && near(actual.y, expected.y, tolerance) &&
         near(actual.z, expected.z, tolerance);
}

template <typename Function>
bool animation_error_from(Function&& function) {
  try {
    std::forward<Function>(function)();
  } catch (const AnimationError&) {
    return true;
  }
  return false;
}

sakura::animation::EntityId id_of(sakura::scene::Entity entity) {
  return static_cast<sakura::animation::EntityId>(entt::to_integral(entity));
}

void clip_interpolation_and_validation() {
  AnimationClip clip("movement", 2.0F, false);
  clip.set_position_keys({
      Vec3Keyframe{0.0F, glm::vec3(0.0F, 0.0F, 0.0F)},
      Vec3Keyframe{1.0F, glm::vec3(2.0F, 4.0F, 6.0F)},
      Vec3Keyframe{2.0F, glm::vec3(4.0F, 0.0F, 8.0F)},
  });
  clip.set_scale_keys({
      Vec3Keyframe{0.0F, glm::vec3(1.0F)},
      Vec3Keyframe{2.0F, glm::vec3(3.0F)},
  });
  SAKURA_CHECK(near(clip.position_at(0.5F), glm::vec3(1.0F, 2.0F, 3.0F)));
  SAKURA_CHECK(near(clip.position_at(1.5F), glm::vec3(3.0F, 2.0F, 7.0F)));
  SAKURA_CHECK(near(clip.position_at(-10.0F), glm::vec3(0.0F)));
  SAKURA_CHECK(near(clip.position_at(10.0F), glm::vec3(4.0F, 0.0F, 8.0F)));
  SAKURA_CHECK(near(clip.scale_at(1.0F), glm::vec3(2.0F)));

  const glm::quat identity(1.0F, 0.0F, 0.0F, 0.0F);
  clip.set_rotation_keys({
      QuaternionKeyframe{0.0F, identity},
      QuaternionKeyframe{2.0F, -identity},
  });
  const auto halfway = clip.rotation_at(1.0F);
  SAKURA_CHECK(near(std::abs(glm::dot(halfway, identity)), 1.0F));
  SAKURA_CHECK(animation_error_from([&] { (void)clip.position_at(std::numeric_limits<float>::quiet_NaN()); }));

  SAKURA_CHECK(animation_error_from([] { AnimationClip invalid("", 1.0F); }));
  SAKURA_CHECK(animation_error_from([] { AnimationClip invalid("bad", 0.0F); }));
  SAKURA_CHECK(animation_error_from([&] {
    clip.set_position_keys({Vec3Keyframe{1.0F, glm::vec3(1.0F)},
                            Vec3Keyframe{1.0F, glm::vec3(2.0F)}});
  }));
  SAKURA_CHECK(animation_error_from([&] {
    clip.set_position_keys({Vec3Keyframe{3.0F, glm::vec3(1.0F)}});
  }));
  SAKURA_CHECK(animation_error_from([&] {
    clip.set_rotation_keys({QuaternionKeyframe{0.0F, glm::quat(0.0F, 0.0F, 0.0F, 0.0F)}});
  }));
}

void animator_writes_real_scene_transforms() {
  sakura::scene::Scene scene("Animation integration");
  const auto entity = scene.create_entity("Animated");
  sakura::scene::Transform initial;
  initial.position = glm::vec3(9.0F);
  initial.scale = glm::vec3(2.0F);
  scene.add_component<sakura::scene::Transform>(entity, initial);

  AnimationClip clip("move", 2.0F, false);
  clip.set_position_keys({
      Vec3Keyframe{0.0F, glm::vec3(0.0F)},
      Vec3Keyframe{2.0F, glm::vec3(0.0F, 4.0F, 0.0F)},
  });
  TransformAnimator animator;
  animator.play(id_of(entity), clip);
  animator.apply(id_of(entity), scene);
  SAKURA_CHECK(near(scene.get_component<sakura::scene::Transform>(entity).position, glm::vec3(0.0F)));
  // The clip has no scale track, so the existing scale must be preserved.
  SAKURA_CHECK(near(scene.get_component<sakura::scene::Transform>(entity).scale, glm::vec3(2.0F)));

  SAKURA_CHECK(animator.update(1.0F, scene) == 1U);
  SAKURA_CHECK(near(animator.time(id_of(entity)), 1.0F));
  SAKURA_CHECK(near(scene.get_component<sakura::scene::Transform>(entity).position.y, 2.0F));
  SAKURA_CHECK(animator.update(1.0F, scene) == 1U);
  SAKURA_CHECK(near(animator.time(id_of(entity)), 2.0F));
  SAKURA_CHECK(near(scene.get_component<sakura::scene::Transform>(entity).position.y, 4.0F));
  SAKURA_CHECK(animator.update(1.0F, scene) == 0U);
  SAKURA_CHECK(near(scene.get_component<sakura::scene::Transform>(entity).position.y, 4.0F));

  animator.set_time(id_of(entity), 0.5F);
  animator.apply(id_of(entity), scene);
  SAKURA_CHECK(near(scene.get_component<sakura::scene::Transform>(entity).position.y, 1.0F));
  SAKURA_CHECK(animator.update(0.5F, scene) == 1U);
  SAKURA_CHECK(near(animator.time(id_of(entity)), 1.0F));
  SAKURA_CHECK(animator.remove(id_of(entity)));
  SAKURA_CHECK(!animator.remove(id_of(entity)));
}

void looping_batch_and_errors() {
  sakura::scene::Scene scene("Looping");
  const auto first = scene.create_entity("First");
  const auto second = scene.create_entity("Second");
  scene.add_component<sakura::scene::Transform>(first);
  scene.add_component<sakura::scene::Transform>(second);

  AnimationClip clip("loop", 1.0F, true);
  clip.set_position_keys({
      Vec3Keyframe{0.0F, glm::vec3(0.0F)},
      Vec3Keyframe{1.0F, glm::vec3(1.0F, 0.0F, 0.0F)},
  });
  TransformAnimator animator;
  animator.play(id_of(first), clip);
  animator.play(id_of(second), clip);
  SAKURA_CHECK(animator.update(0.75F, scene) == 2U);
  SAKURA_CHECK(near(scene.get_component<sakura::scene::Transform>(first).position.x, 0.75F));
  SAKURA_CHECK(animator.update(0.5F, scene) == 2U);
  SAKURA_CHECK(near(animator.time(id_of(first)), 0.25F));
  SAKURA_CHECK(near(scene.get_component<sakura::scene::Transform>(second).position.x, 0.25F));
  SAKURA_CHECK(animation_error_from([&] { (void)animator.update(-0.1F, scene); }));
  SAKURA_CHECK(near(animator.time(id_of(first)), 0.25F));

  const auto no_transform = scene.create_entity("No transform");
  animator.play(id_of(no_transform), clip);
  SAKURA_CHECK(animation_error_from([&] { (void)animator.update(0.1F, scene); }));
  SAKURA_CHECK(near(animator.time(id_of(no_transform)), 0.0F));
  animator.remove(id_of(no_transform));
  animator.clear();
  SAKURA_CHECK(animator.size() == 0U);
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("animation clip interpolation and validation",
                            clip_interpolation_and_validation, failures);
  sakura::testing::run_test("animation animator scene integration",
                            animator_writes_real_scene_transforms, failures);
  sakura::testing::run_test("animation looping batch and errors", looping_batch_and_errors, failures);
  return failures == 0 ? 0 : 1;
}
