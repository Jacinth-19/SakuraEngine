#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "sakura/animation/animation.hpp"

namespace sakura::animation {

using BoneIndex = std::uint32_t;

// A bone local transform is relative to its parent. Parents must precede their
// children in the bone array; -1 denotes a root bone. This makes hierarchy
// evaluation deterministic and prevents cycles by construction.
struct Bone {
  std::string name;
  std::int32_t parent{-1};
  glm::mat4 bind_local{1.0F};
};

struct VertexInfluence {
  BoneIndex bone{0};
  float weight{0.0F};
};

// A vertex has at most four bone influences. Weights are normalized when the
// mesh is evaluated, so callers may use any finite non-negative weights with a
// positive sum. The original vertices are retained; evaluated vertices are
// returned separately.
struct SkinnedVertex {
  glm::vec3 position{0.0F};
  glm::vec3 normal{0.0F, 1.0F, 0.0F};
  std::vector<VertexInfluence> influences;
  glm::vec2 uv{0.0F};
};

// CPU linear-blend skinning for a bone hierarchy and weighted vertices.
// Matrices are finite affine transforms. Bind and animated world matrices must
// be invertible so positions and normals have well-defined transforms.
// This type does not own a Scene, renderer resources, or animation clips.
class SkeletalMesh {
 public:
  SkeletalMesh(std::vector<Bone> bones, std::vector<SkinnedVertex> vertices);

  const std::vector<Bone>& bones() const noexcept;
  const std::vector<SkinnedVertex>& vertices() const noexcept;
  const std::vector<SkinnedVertex>& skinned_vertices() const noexcept;

  const std::vector<glm::mat4>& bind_local_transforms() const noexcept;
  const std::vector<glm::mat4>& bind_world_transforms() const noexcept;
  const std::vector<glm::mat4>& inverse_bind_matrices() const noexcept;
  const std::vector<glm::mat4>& local_pose() const noexcept;
  const std::vector<glm::mat4>& bone_world_transforms() const noexcept;
  const std::vector<glm::mat4>& skinning_matrices() const noexcept;

  // Replaces the current local pose and recomputes world matrices, per-bone
  // skinning matrices, positions, and normalized normals. Validation errors
  // leave the previous pose and evaluated vertices unchanged.
  void set_pose(std::vector<glm::mat4> local_transforms);
  void reset_to_bind_pose();

 private:
  void apply_pose(const std::vector<glm::mat4>& local_transforms);

  std::vector<Bone> bones_;
  std::vector<SkinnedVertex> vertices_;
  std::vector<glm::mat4> bind_local_;
  std::vector<glm::mat4> bind_world_;
  std::vector<glm::mat4> inverse_bind_;
  std::vector<glm::mat4> local_pose_;
  std::vector<glm::mat4> bone_world_;
  std::vector<glm::mat4> skinning_matrices_;
  std::vector<SkinnedVertex> skinned_vertices_;
};

// Renderable Scene component owned by the animation module. The renderer/scene
// bridge evaluates mesh.skinned_vertices() into renderer vertices. Indices are
// validated here and again by the bridge because the component is mutable.
// Scene JSON deliberately rejects this component until a skeletal codec exists.
struct SkeletalMeshComponent {
  SkeletalMesh mesh;
  std::vector<std::uint32_t> indices;
  bool visible{true};

  SkeletalMeshComponent(SkeletalMesh mesh, std::vector<std::uint32_t> indices,
                        bool visible = true);
};

}  // namespace sakura::animation
