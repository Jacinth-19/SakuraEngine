#include "sakura/animation/skeletal_animation.hpp"

#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include "test_framework.hpp"

namespace {

using sakura::animation::AnimationError;
using sakura::animation::Bone;
using sakura::animation::BoneKeyframe;
using sakura::animation::BoneTransform;
using sakura::animation::SkeletonClip;
using sakura::animation::SkeletalAnimator;
using sakura::animation::SkeletalMesh;

bool near(float actual, float expected, float tolerance = 0.0001F) {
  return std::abs(actual - expected) <= tolerance;
}

bool near(const glm::vec3& actual, const glm::vec3& expected, float tolerance = 0.0001F) {
  return near(actual.x, expected.x, tolerance) && near(actual.y, expected.y, tolerance) &&
         near(actual.z, expected.z, tolerance);
}

bool near(const glm::vec4& actual, const glm::vec4& expected, float tolerance = 0.0001F) {
  return near(actual.x, expected.x, tolerance) && near(actual.y, expected.y, tolerance) &&
         near(actual.z, expected.z, tolerance) && near(actual.w, expected.w, tolerance);
}

bool near(const glm::mat4& actual, const glm::mat4& expected, float tolerance = 0.0001F) {
  for (std::size_t column = 0; column < 4; ++column) {
    if (!near(actual[column], expected[column], tolerance)) {
      return false;
    }
  }
  return true;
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

glm::mat4 translation(float x, float y, float z) {
  return glm::translate(glm::mat4(1.0F), glm::vec3(x, y, z));
}

BoneTransform transform(glm::vec3 position = glm::vec3(0.0F),
                        glm::quat rotation = glm::quat(1.0F, 0.0F, 0.0F, 0.0F),
                        glm::vec3 scale = glm::vec3(1.0F)) {
  return BoneTransform{position, rotation, scale};
}

SkeletalMesh make_mesh() {
  return SkeletalMesh({Bone{"root", -1, glm::mat4(1.0F)},
                       Bone{"child", 0, translation(0.0F, 2.0F, 0.0F)}}, {});
}

void skeletal_clip_sampling_and_playback() {
  auto mesh = make_mesh();
  mesh.set_pose({glm::mat4(1.0F), translation(0.0F, 5.0F, 0.0F)});
  SkeletonClip clip("walk", 2.0F, false);
  clip.set_track("root", {
      BoneKeyframe{0.0F, transform()},
      BoneKeyframe{2.0F, transform(glm::vec3(2.0F, 0.0F, 0.0F))},
  });
  SAKURA_CHECK(near(clip.sample("root", 1.0F).position, glm::vec3(1.0F, 0.0F, 0.0F)));

  SkeletalAnimator animator;
  animator.play(mesh, clip);
  animator.apply(mesh);
  SAKURA_CHECK(near(mesh.local_pose()[0], glm::mat4(1.0F)));
  // The clip has no child track, so its current local pose is preserved.
  SAKURA_CHECK(near(mesh.local_pose()[1], translation(0.0F, 5.0F, 0.0F)));

  SAKURA_CHECK(animator.update(1.0F) == 1U);
  SAKURA_CHECK(near(animator.time(mesh), 1.0F));
  SAKURA_CHECK(near(mesh.local_pose()[0][3], glm::vec4(1.0F, 0.0F, 0.0F, 1.0F)));
  SAKURA_CHECK(animator.update(1.0F) == 1U);
  SAKURA_CHECK(near(animator.time(mesh), 2.0F));
  SAKURA_CHECK(near(mesh.local_pose()[0][3], glm::vec4(2.0F, 0.0F, 0.0F, 1.0F)));
  SAKURA_CHECK(animator.update(1.0F) == 0U);

  animator.set_time(mesh, 0.5F);
  animator.apply(mesh);
  SAKURA_CHECK(near(mesh.local_pose()[0][3], glm::vec4(0.5F, 0.0F, 0.0F, 1.0F)));
  SAKURA_CHECK(animator.remove(mesh));
  SAKURA_CHECK(!animator.contains(mesh));
  SAKURA_CHECK(animation_error_from([&] { animator.apply(mesh); }));
}

void skeletal_rotation_and_looping() {
  auto mesh = make_mesh();
  const glm::quat identity(1.0F, 0.0F, 0.0F, 0.0F);
  const glm::quat end_rotation =
      glm::angleAxis(glm::pi<float>() * 0.5F, glm::vec3(0.0F, 1.0F, 0.0F));
  SkeletonClip clip("turn", 1.0F, true);
  clip.set_track("root", {
      BoneKeyframe{0.0F, transform(glm::vec3(0.0F), identity)},
      BoneKeyframe{1.0F, transform(glm::vec3(0.0F), end_rotation)},
  });
  SkeletalAnimator animator;
  animator.play(mesh, clip);
  animator.update(0.5F);
  const glm::quat quarter_turn =
      glm::angleAxis(glm::pi<float>() * 0.25F, glm::vec3(0.0F, 1.0F, 0.0F));
  SAKURA_CHECK(near(mesh.local_pose()[0], glm::mat4_cast(quarter_turn)));

  animator.update(0.75F);
  SAKURA_CHECK(near(animator.time(mesh), 0.25F));
  animator.update(0.5F);
  SAKURA_CHECK(near(animator.time(mesh), 0.75F));
}

void skeletal_animation_validation_and_replacement() {
  SAKURA_CHECK(animation_error_from([] { SkeletonClip invalid("", 1.0F); }));
  SAKURA_CHECK(animation_error_from([] { SkeletonClip invalid("bad", 0.0F); }));
  SkeletonClip clip("validation", 1.0F);
  SAKURA_CHECK(animation_error_from([&] { clip.set_track("", {BoneKeyframe{0.0F, transform()}}); }));
  SAKURA_CHECK(animation_error_from([&] {
    clip.set_track("root", {BoneKeyframe{0.5F, transform()}, BoneKeyframe{0.5F, transform()}});
  }));
  SAKURA_CHECK(animation_error_from([&] {
    clip.set_track("root", {BoneKeyframe{2.0F, transform()}});
  }));
  SAKURA_CHECK(animation_error_from([&] {
    clip.set_track("root", {BoneKeyframe{0.0F, transform(glm::vec3(0.0F),
                                                        glm::quat(0.0F, 0.0F, 0.0F, 0.0F))}});
  }));
  SAKURA_CHECK(animation_error_from([&] {
    clip.set_track("root", {BoneKeyframe{0.0F, transform(glm::vec3(0.0F),
                                                        glm::quat(1.0F, 0.0F, 0.0F, 0.0F),
                                                        glm::vec3(0.0F, 1.0F, 1.0F))}});
  }));
  SAKURA_CHECK(animation_error_from([&] {
    clip.set_track("root", {BoneKeyframe{0.0F, transform(glm::vec3(
        std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F))}});
  }));

  auto mesh = make_mesh();
  SkeletonClip unknown("unknown", 1.0F);
  unknown.set_track("missing", {BoneKeyframe{0.0F, transform()}});
  SkeletalAnimator animator;
  SAKURA_CHECK(animation_error_from([&] { animator.play(mesh, unknown); }));
  SAKURA_CHECK(!animator.contains(mesh));

  SkeletonClip valid("valid", 1.0F);
  valid.set_track("root", {BoneKeyframe{0.0F, transform()},
                           BoneKeyframe{1.0F, transform(glm::vec3(1.0F, 0.0F, 0.0F))}});
  animator.play(mesh, valid);
  SAKURA_CHECK(animation_error_from([&] { animator.play(mesh, unknown); }));
  SAKURA_CHECK(animator.contains(mesh));
  SAKURA_CHECK(near(animator.time(mesh), 0.0F));
  SAKURA_CHECK(animation_error_from([&] { animator.update(-0.1F); }));
  SAKURA_CHECK(near(animator.time(mesh), 0.0F));
  SAKURA_CHECK(animation_error_from([&] { animator.set_time(mesh, 2.0F); }));

  valid.set_track("root", {});
  SAKURA_CHECK(!valid.has_track("root"));
  SAKURA_CHECK(animation_error_from([&] { (void)valid.sample("root", 0.0F); }));

  SkeletalMesh duplicate_names({Bone{"same", -1, glm::mat4(1.0F)},
                                Bone{"same", -1, glm::mat4(1.0F)}}, {});
  SAKURA_CHECK(animation_error_from([&] { animator.play(duplicate_names, valid); }));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("skeletal clip sampling and playback",
                            skeletal_clip_sampling_and_playback, failures);
  sakura::testing::run_test("skeletal rotation and looping",
                            skeletal_rotation_and_looping, failures);
  sakura::testing::run_test("skeletal animation validation and replacement",
                            skeletal_animation_validation_and_replacement, failures);
  return failures == 0 ? 0 : 1;
}
