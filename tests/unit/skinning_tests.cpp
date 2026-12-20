#include "sakura/animation/skinning.hpp"

#include <cmath>
#include <initializer_list>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

#include "test_framework.hpp"

namespace {

using sakura::animation::AnimationError;
using sakura::animation::Bone;
using sakura::animation::SkinnedVertex;
using sakura::animation::SkeletalMesh;
using sakura::animation::VertexInfluence;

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

bool near(const std::vector<glm::mat4>& actual, const std::vector<glm::mat4>& expected,
          float tolerance = 0.0001F) {
  if (actual.size() != expected.size()) {
    return false;
  }
  for (std::size_t index = 0; index < actual.size(); ++index) {
    if (!near(actual[index], expected[index], tolerance)) {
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

SkinnedVertex vertex(glm::vec3 position, glm::vec3 normal,
                     std::initializer_list<VertexInfluence> influences) {
  SkinnedVertex result;
  result.position = position;
  result.normal = normal;
  result.influences = influences;
  return result;
}

glm::mat4 translation(float x, float y, float z) {
  return glm::translate(glm::mat4(1.0F), glm::vec3(x, y, z));
}

void bind_pose_hierarchy_and_inverse_bind() {
  std::vector<Bone> bones{
      Bone{"root", -1, translation(1.0F, 0.0F, 0.0F)},
      Bone{"child", 0, translation(0.0F, 2.0F, 0.0F)},
  };
  SkeletalMesh mesh(std::move(bones), {
      vertex(glm::vec3(0.0F), glm::vec3(0.0F, 1.0F, 0.0F), {{1, 1.0F}}),
  });

  SAKURA_CHECK(near(mesh.bind_world_transforms()[0], translation(1.0F, 0.0F, 0.0F)));
  SAKURA_CHECK(near(mesh.bind_world_transforms()[1], translation(1.0F, 2.0F, 0.0F)));
  SAKURA_CHECK(near(mesh.skinning_matrices()[0], glm::mat4(1.0F)));
  SAKURA_CHECK(near(mesh.skinning_matrices()[1], glm::mat4(1.0F)));
  SAKURA_CHECK(near(mesh.skinned_vertices()[0].position, glm::vec3(0.0F)));

  mesh.set_pose({translation(2.0F, 0.0F, 0.0F), translation(0.0F, 3.0F, 0.0F)});
  SAKURA_CHECK(near(mesh.bone_world_transforms()[1], translation(2.0F, 3.0F, 0.0F)));
  // The child's bind world was (1, 2, 0), so its skin matrix translates by
  // (1, 1, 0), rather than merely applying the current local transform.
  SAKURA_CHECK(near(mesh.skinned_vertices()[0].position, glm::vec3(1.0F, 1.0F, 0.0F)));
  SAKURA_CHECK(near(mesh.vertices()[0].position, glm::vec3(0.0F)));

  mesh.reset_to_bind_pose();
  SAKURA_CHECK(near(mesh.skinned_vertices()[0].position, glm::vec3(0.0F)));
  SAKURA_CHECK(near(mesh.bone_world_transforms(), mesh.bind_world_transforms()));
}

void weighted_blending_and_normal_transform() {
  std::vector<Bone> two_roots{
      Bone{"first", -1, glm::mat4(1.0F)},
      Bone{"second", -1, glm::mat4(1.0F)},
  };
  SkeletalMesh blended(std::move(two_roots), {
      vertex(glm::vec3(0.0F), glm::vec3(0.0F, 1.0F, 0.0F),
             {{0, 1.0F}, {1, 3.0F}}),
  });
  blended.set_pose({translation(2.0F, 0.0F, 0.0F), translation(4.0F, 0.0F, 0.0F)});
  // Weights 1:3 normalize to 0.25:0.75, giving x = 0.25*2 + 0.75*4.
  SAKURA_CHECK(near(blended.skinned_vertices()[0].position, glm::vec3(3.5F, 0.0F, 0.0F)));

  SkeletalMesh scaled({Bone{"root", -1, glm::mat4(1.0F)}}, {
      vertex(glm::vec3(1.0F, 2.0F, 3.0F), glm::normalize(glm::vec3(1.0F, 1.0F, 0.0F)),
             {{0, 1.0F}}),
  });
  scaled.set_pose({glm::scale(glm::mat4(1.0F), glm::vec3(2.0F, 1.0F, 1.0F))});
  SAKURA_CHECK(near(scaled.skinned_vertices()[0].position, glm::vec3(2.0F, 2.0F, 3.0F)));
  const glm::vec3 expected_normal = glm::normalize(glm::vec3(0.5F, 1.0F, 0.0F));
  SAKURA_CHECK(near(scaled.skinned_vertices()[0].normal, expected_normal));
}

void skinning_validation_and_rollback() {
  SAKURA_CHECK(animation_error_from([] {
    SkeletalMesh invalid({Bone{"self", 0, glm::mat4(1.0F)}}, {});
  }));
  SAKURA_CHECK(animation_error_from([] {
    SkeletalMesh invalid({Bone{"root", -1, glm::mat4(1.0F)},
                          Bone{"bad", 2, glm::mat4(1.0F)}}, {});
  }));
  SAKURA_CHECK(animation_error_from([] {
    SkeletalMesh invalid({Bone{"singular", -1, glm::mat4(0.0F)}}, {});
  }));
  SAKURA_CHECK(animation_error_from([] {
    SkeletalMesh invalid({Bone{"root", -1, glm::mat4(1.0F)}}, {
        vertex(glm::vec3(0.0F), glm::vec3(0.0F, 1.0F, 0.0F), {{0, 0.0F}}),
    });
  }));
  SAKURA_CHECK(animation_error_from([] {
    SkeletalMesh invalid({Bone{"root", -1, glm::mat4(1.0F)}}, {
        vertex(glm::vec3(0.0F), glm::vec3(0.0F, 1.0F, 0.0F), {{1, 1.0F}}),
    });
  }));
  SAKURA_CHECK(animation_error_from([] {
    SkeletalMesh invalid({Bone{"root", -1, glm::mat4(1.0F)}}, {
        vertex(glm::vec3(0.0F), glm::vec3(0.0F, 1.0F, 0.0F), {{0, -1.0F}}),
    });
  }));
  SAKURA_CHECK(animation_error_from([] {
    SkeletalMesh invalid({Bone{"root", -1, glm::mat4(1.0F)}}, {
        vertex(glm::vec3(0.0F), glm::vec3(0.0F, 1.0F, 0.0F),
               {{0, 0.1F}, {0, 0.1F}, {0, 0.1F}, {0, 0.1F}, {0, 0.1F}}),
    });
  }));

  SkeletalMesh mesh({Bone{"root", -1, glm::mat4(1.0F)}}, {
      vertex(glm::vec3(1.0F, 2.0F, 3.0F), glm::vec3(0.0F, 1.0F, 0.0F), {{0, 1.0F}}),
  });
  mesh.set_pose({translation(2.0F, 0.0F, 0.0F)});
  const auto previous_position = mesh.skinned_vertices()[0].position;
  const auto previous_world = mesh.bone_world_transforms();
  SAKURA_CHECK(animation_error_from([&] { mesh.set_pose({}); }));
  SAKURA_CHECK(animation_error_from([&] { mesh.set_pose({glm::mat4(0.0F)}); }));
  SAKURA_CHECK(animation_error_from([&] {
    mesh.set_pose({glm::mat4(std::numeric_limits<float>::quiet_NaN())});
  }));
  SAKURA_CHECK(near(mesh.skinned_vertices()[0].position, previous_position));
  SAKURA_CHECK(near(mesh.bone_world_transforms(), previous_world));
}

}  // namespace

int main() {
  int failures = 0;
  sakura::testing::run_test("skinning bind pose and hierarchy",
                            bind_pose_hierarchy_and_inverse_bind, failures);
  sakura::testing::run_test("skinning weighted blending and normals",
                            weighted_blending_and_normal_transform, failures);
  sakura::testing::run_test("skinning validation and rollback",
                            skinning_validation_and_rollback, failures);
  return failures == 0 ? 0 : 1;
}
