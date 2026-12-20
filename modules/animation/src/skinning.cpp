#include "sakura/animation/skinning.hpp"

#include <cmath>
#include <limits>
#include <utility>

#include <glm/gtc/matrix_inverse.hpp>

namespace sakura::animation {
namespace {

bool finite(float value) {
  return std::isfinite(value);
}

bool finite(const glm::vec3& value) {
  return finite(value.x) && finite(value.y) && finite(value.z);
}

bool finite(const glm::vec4& value) {
  return finite(value.x) && finite(value.y) && finite(value.z) && finite(value.w);
}

bool finite(const glm::mat4& value) {
  for (std::size_t column = 0; column < 4; ++column) {
    if (!finite(value[column])) {
      return false;
    }
  }
  return true;
}

bool affine(const glm::mat4& value) {
  // GLM matrices are column-major: the homogeneous row is element 3 of
  // each column, not the fourth column itself.
  return value[0][3] == 0.0F && value[1][3] == 0.0F &&
         value[2][3] == 0.0F && value[3][3] == 1.0F;
}

void require_finite_affine(const glm::mat4& value, const char* description) {
  if (!finite(value) || !affine(value)) {
    throw AnimationError(std::string(description) +
                         " must be a finite affine matrix");
  }
}

void require_invertible(const glm::mat4& value, const char* description) {
  const float determinant = glm::determinant(value);
  if (!finite(determinant) || determinant == 0.0F || !finite(glm::inverse(value))) {
    throw AnimationError(std::string(description) + " must be invertible");
  }
}

std::vector<glm::mat4> evaluate_hierarchy(
    const std::vector<Bone>& bones, const std::vector<glm::mat4>& local_transforms) {
  std::vector<glm::mat4> world(local_transforms.size());
  for (std::size_t index = 0; index < bones.size(); ++index) {
    const std::int32_t parent = bones[index].parent;
    if (parent == -1) {
      world[index] = local_transforms[index];
    } else {
      world[index] = world[static_cast<std::size_t>(parent)] * local_transforms[index];
    }
  }
  return world;
}

std::vector<SkinnedVertex> evaluate_vertices(
    const std::vector<SkinnedVertex>& vertices,
    const std::vector<glm::mat4>& skinning_matrices) {
  std::vector<SkinnedVertex> result = vertices;
  for (auto& vertex : result) {
    float total_weight = 0.0F;
    for (const auto& influence : vertex.influences) {
      total_weight += influence.weight;
    }
    if (!finite(total_weight) || total_weight <= 0.0F) {
      throw AnimationError("vertex weights must have a finite positive sum");
    }

    glm::mat4 blended(0.0F);
    for (const auto& influence : vertex.influences) {
      if (influence.weight == 0.0F) {
        continue;
      }
      blended += (influence.weight / total_weight) * skinning_matrices[influence.bone];
    }
    if (!finite(blended)) {
      throw AnimationError("skinned vertex matrix is not finite");
    }

    const glm::vec4 transformed_position =
        blended * glm::vec4(vertex.position, 1.0F);
    if (!finite(transformed_position) || transformed_position.w == 0.0F) {
      throw AnimationError("skinned vertex position is not finite");
    }
    vertex.position = glm::vec3(transformed_position / transformed_position.w);

    const glm::mat3 linear(blended);
    const float determinant = glm::determinant(linear);
    if (!finite(determinant) || determinant == 0.0F) {
      throw AnimationError("blended skinning matrix must be invertible for normals");
    }
    glm::vec3 transformed_normal = glm::inverseTranspose(linear) * vertex.normal;
    if (!finite(transformed_normal)) {
      throw AnimationError("skinned vertex normal is not finite");
    }
    const float normal_length = glm::length(transformed_normal);
    if (!finite(normal_length)) {
      throw AnimationError("skinned vertex normal length is not finite");
    }
    if (normal_length > 0.0F) {
      transformed_normal /= normal_length;
    } else if (glm::length(vertex.normal) > 0.0F) {
      throw AnimationError("skinned vertex normal collapsed to zero");
    }
    vertex.normal = transformed_normal;
  }
  return result;
}

}  // namespace

SkeletalMesh::SkeletalMesh(std::vector<Bone> bones, std::vector<SkinnedVertex> vertices)
    : bones_(std::move(bones)), vertices_(std::move(vertices)) {
  if (bones_.empty() && !vertices_.empty()) {
    throw AnimationError("a skinned vertex requires at least one bone");
  }

  bind_local_.reserve(bones_.size());
  for (std::size_t index = 0; index < bones_.size(); ++index) {
    const auto& bone = bones_[index];
    if (bone.parent < -1 ||
        (bone.parent >= 0 && static_cast<std::size_t>(bone.parent) >= index)) {
      throw AnimationError("bone parents must precede children and use -1 for roots");
    }
    require_finite_affine(bone.bind_local, "bone bind-local transform");
    bind_local_.push_back(bone.bind_local);
  }

  for (const auto& vertex : vertices_) {
    if (!finite(vertex.position) || !finite(vertex.normal)) {
      throw AnimationError("vertex position and normal must be finite");
    }
    if (vertex.influences.empty() || vertex.influences.size() > 4) {
      throw AnimationError("vertices require between one and four bone influences");
    }
    float total_weight = 0.0F;
    for (const auto& influence : vertex.influences) {
      if (influence.bone >= bones_.size()) {
        throw AnimationError("vertex influence references an invalid bone");
      }
      if (!finite(influence.weight) || influence.weight < 0.0F) {
        throw AnimationError("vertex weights must be finite and non-negative");
      }
      total_weight += influence.weight;
    }
    if (!finite(total_weight) || total_weight <= 0.0F) {
      throw AnimationError("vertex weights must have a finite positive sum");
    }
  }

  bind_world_ = evaluate_hierarchy(bones_, bind_local_);
  inverse_bind_.reserve(bones_.size());
  for (std::size_t index = 0; index < bind_world_.size(); ++index) {
    require_finite_affine(bind_world_[index], "bone bind-world transform");
    require_invertible(bind_world_[index], "bone bind-world transform");
    inverse_bind_.push_back(glm::inverse(bind_world_[index]));
  }
  apply_pose(bind_local_);
}

const std::vector<Bone>& SkeletalMesh::bones() const noexcept {
  return bones_;
}

const std::vector<SkinnedVertex>& SkeletalMesh::vertices() const noexcept {
  return vertices_;
}

const std::vector<SkinnedVertex>& SkeletalMesh::skinned_vertices() const noexcept {
  return skinned_vertices_;
}

const std::vector<glm::mat4>& SkeletalMesh::bind_local_transforms() const noexcept {
  return bind_local_;
}

const std::vector<glm::mat4>& SkeletalMesh::bind_world_transforms() const noexcept {
  return bind_world_;
}

const std::vector<glm::mat4>& SkeletalMesh::inverse_bind_matrices() const noexcept {
  return inverse_bind_;
}

const std::vector<glm::mat4>& SkeletalMesh::local_pose() const noexcept {
  return local_pose_;
}

const std::vector<glm::mat4>& SkeletalMesh::bone_world_transforms() const noexcept {
  return bone_world_;
}

const std::vector<glm::mat4>& SkeletalMesh::skinning_matrices() const noexcept {
  return skinning_matrices_;
}

void SkeletalMesh::set_pose(std::vector<glm::mat4> local_transforms) {
  apply_pose(local_transforms);
}

void SkeletalMesh::reset_to_bind_pose() {
  apply_pose(bind_local_);
}

void SkeletalMesh::apply_pose(const std::vector<glm::mat4>& local_transforms) {
  if (local_transforms.size() != bones_.size()) {
    throw AnimationError("pose must contain one local transform per bone");
  }
  for (const auto& transform : local_transforms) {
    require_finite_affine(transform, "bone pose transform");
  }

  // Evaluate everything into temporaries before changing the visible pose.
  std::vector<glm::mat4> world = evaluate_hierarchy(bones_, local_transforms);
  for (const auto& transform : world) {
    require_finite_affine(transform, "bone animated world transform");
    require_invertible(transform, "bone animated world transform");
  }
  std::vector<glm::mat4> skinning(world.size());
  for (std::size_t index = 0; index < world.size(); ++index) {
    skinning[index] = world[index] * inverse_bind_[index];
    require_finite_affine(skinning[index], "bone skinning matrix");
  }
  std::vector<SkinnedVertex> evaluated =
      evaluate_vertices(vertices_, skinning);

  local_pose_ = local_transforms;
  bone_world_ = std::move(world);
  skinning_matrices_ = std::move(skinning);
  skinned_vertices_ = std::move(evaluated);
}

SkeletalMeshComponent::SkeletalMeshComponent(SkeletalMesh mesh,
                                             std::vector<std::uint32_t> indices,
                                             bool visible)
    : mesh(std::move(mesh)), indices(std::move(indices)), visible(visible) {
  if (this->mesh.vertices().empty() || this->indices.empty() ||
      this->indices.size() % 3U != 0U) {
    throw AnimationError("skeletal mesh component requires vertices and triangle indices");
  }
  for (const std::uint32_t index : this->indices) {
    if (index >= this->mesh.vertices().size()) {
      throw AnimationError("skeletal mesh component index is outside the vertex array");
    }
  }
}

}  // namespace sakura::animation
