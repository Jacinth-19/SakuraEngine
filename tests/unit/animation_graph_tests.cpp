#include "sakura/animation/animation_graph.hpp"

#include <cmath>
#include <limits>
#include <string>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "test_framework.hpp"

namespace {

using sakura::animation::AnimationError;
using sakura::animation::AnimationGraph;
using sakura::animation::Bone;
using sakura::animation::BoneKeyframe;
using sakura::animation::BoneTransform;
using sakura::animation::SkeletonClip;
using sakura::animation::SkeletalMesh;

bool near(float actual, float expected, float tolerance = 0.0001F) {
  return std::abs(actual - expected) <= tolerance;
}

bool near(const glm::vec4& actual, const glm::vec4& expected, float tolerance = 0.0001F) {
  return near(actual.x, expected.x, tolerance) && near(actual.y, expected.y, tolerance) &&
         near(actual.z, expected.z, tolerance) && near(actual.w, expected.w, tolerance);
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

BoneTransform transform(glm::vec3 position = glm::vec3(0.0F)) {
  return BoneTransform{position, glm::quat(1.0F, 0.0F, 0.0F, 0.0F), glm::vec3(1.0F)};
}

SkeletalMesh make_mesh() {
  return SkeletalMesh({Bone{"root", -1, glm::mat4(1.0F)},
                       Bone{"child", 0,
                            glm::translate(glm::mat4(1.0F), glm::vec3(0.0F, 2.0F, 0.0F))}}, {});
}

SkeletonClip make_idle() {
  SkeletonClip clip("idle", 1.0F, true);
  clip.set_track("root", {BoneKeyframe{0.0F, transform()},
                          BoneKeyframe{1.0F, transform()}});
  return clip;
}

SkeletonClip make_walk() {
  SkeletonClip clip("walk", 2.0F, false);
  clip.set_track("root", {BoneKeyframe{0.0F, transform()},
                          BoneKeyframe{2.0F, transform(glm::vec3(2.0F, 0.0F, 0.0F))}});
  return clip;
}

void graph_transition_and_completion() {
  auto mesh = make_mesh();
  AnimationGraph graph;
  graph.add_clip(make_idle());
  graph.add_clip(make_walk());
  SAKURA_CHECK(graph.clip_count() == 2U);
  SAKURA_CHECK(graph.has_clip("idle"));
  SAKURA_CHECK(animation_error_from([&] { graph.add_clip(make_idle()); }));

  graph.play(mesh, "idle");
  graph.apply(mesh);
  SAKURA_CHECK(near(mesh.local_pose()[0][3], glm::vec4(0.0F, 0.0F, 0.0F, 1.0F)));
  graph.transition_to(mesh, "walk", 1.0F);
  SAKURA_CHECK(graph.current_clip_name(mesh) == "walk");
  SAKURA_CHECK(graph.is_transitioning(mesh));
  graph.apply(mesh);
  SAKURA_CHECK(near(mesh.local_pose()[0][3], glm::vec4(0.0F, 0.0F, 0.0F, 1.0F)));

  SAKURA_CHECK(graph.update(0.5F) == 1U);
  SAKURA_CHECK(near(graph.current_time(mesh), 0.5F));
  // idle x=0 and walk x=0.5 at the halfway crossfade, weighted 0.5:0.5.
  SAKURA_CHECK(near(mesh.local_pose()[0][3], glm::vec4(0.25F, 0.0F, 0.0F, 1.0F)));
  SAKURA_CHECK(graph.update(0.5F) == 1U);
  SAKURA_CHECK(!graph.is_transitioning(mesh));
  SAKURA_CHECK(near(graph.current_time(mesh), 1.0F));
  SAKURA_CHECK(near(mesh.local_pose()[0][3], glm::vec4(1.0F, 0.0F, 0.0F, 1.0F)));

  SAKURA_CHECK(graph.update(1.0F) == 1U);
  SAKURA_CHECK(near(graph.current_time(mesh), 2.0F));
  SAKURA_CHECK(near(mesh.local_pose()[0][3], glm::vec4(2.0F, 0.0F, 0.0F, 1.0F)));
  SAKURA_CHECK(graph.update(1.0F) == 0U);

  graph.transition_to(mesh, "idle", 0.0F);
  SAKURA_CHECK(!graph.is_transitioning(mesh));
  SAKURA_CHECK(graph.current_clip_name(mesh) == "idle");
  graph.apply(mesh);
  SAKURA_CHECK(near(mesh.local_pose()[0][3], glm::vec4(0.0F, 0.0F, 0.0F, 1.0F)));
  SAKURA_CHECK(graph.remove(mesh));
  SAKURA_CHECK(!graph.contains(mesh));
  SAKURA_CHECK(animation_error_from([&] { graph.apply(mesh); }));
  graph.clear();
  SAKURA_CHECK(graph.has_clip("walk"));
}

void graph_validation_and_sparse_transition() {
  auto mesh = make_mesh();
  AnimationGraph graph;
  graph.add_clip(make_idle());
  graph.add_clip(make_walk());
  SAKURA_CHECK(animation_error_from([&] { graph.play(mesh, "missing"); }));
  SAKURA_CHECK(!graph.contains(mesh));
  graph.play(mesh, "idle");
  SAKURA_CHECK(animation_error_from([&] { graph.transition_to(mesh, "missing", 1.0F); }));
  SAKURA_CHECK(animation_error_from([&] { graph.transition_to(mesh, "walk", -1.0F); }));
  SAKURA_CHECK(animation_error_from([&] {
    graph.transition_to(mesh, "walk", std::numeric_limits<float>::quiet_NaN());
  }));
  SAKURA_CHECK(!graph.is_transitioning(mesh));

  graph.transition_to(mesh, "walk", 1.0F);
  SAKURA_CHECK(animation_error_from([&] { graph.transition_to(mesh, "idle", 1.0F); }));
  SAKURA_CHECK(animation_error_from([&] { graph.update(-0.1F); }));
  SAKURA_CHECK(near(graph.current_time(mesh), 0.0F));
  graph.update(1.0F);
  SAKURA_CHECK(!graph.is_transitioning(mesh));

  // A sparse target clip preserves untracked bones through the shared pose
  // sampler instead of resetting them to a default transform.
  auto sparse_mesh = make_mesh();
  sparse_mesh.set_pose({glm::mat4(1.0F),
                        glm::translate(glm::mat4(1.0F), glm::vec3(0.0F, 5.0F, 0.0F))});
  AnimationGraph sparse_graph;
  SkeletonClip sparse("sparse", 1.0F, false);
  sparse.set_track("root", {BoneKeyframe{0.0F, transform()},
                            BoneKeyframe{1.0F, transform(glm::vec3(1.0F, 0.0F, 0.0F))}});
  sparse_graph.add_clip(sparse);
  sparse_graph.play(sparse_mesh, "sparse");
  sparse_graph.update(0.5F);
  SAKURA_CHECK(near(sparse_mesh.local_pose()[0][3].x, 0.5F));
  SAKURA_CHECK(near(sparse_mesh.local_pose()[1][3].y, 5.0F));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("animation graph transition and completion",
                            graph_transition_and_completion, failures);
  sakura::testing::run_test("animation graph validation and sparse transition",
                            graph_validation_and_sparse_transition, failures);
  return failures == 0 ? 0 : 1;
}
