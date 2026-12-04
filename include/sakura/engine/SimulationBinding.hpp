// SakuraEngine -- v0.10.4: the solvers finally drive geometry.
//
// v0.10.1 shipped SoftBodyLattice / RagdollChain / VehicleDynamics as tested CPU references with no
// consumer: nothing was skinned by them, nothing was drawn at their transforms, and nothing emitted
// from a mesh. This header is the bridge:
//
//   * `RagdollSkinBinding`  -- ragdoll joint positions -> a skinning palette (world * inverseBind) the
//                              GPU skinning shader already consumes.
//   * `LatticeDeform`       -- embed mesh vertices in a soft-body lattice and deform them by trilinear
//                              interpolation of the lattice's displacement, so a soft body moves a mesh.
//   * `VehicleRig`          -- vehicle state -> a body transform plus four wheel transforms carrying
//                              suspension compression, steering and spin.
//   * `emitFromMeshSurface` -- area-weighted triangle sampling so particles come from the mesh, not
//                              from a bounding box.
//
// Everything is pure CPU and deterministic so the tests can assert the properties that matter
// (rest pose is a no-op, deformation is smooth and bounded, wheel compression follows the state,
// emitted samples lie on triangles and respect their areas).

#pragma once

#include <cstdint>
#include <vector>

#include "sakura/core/Math.hpp"
#include "sakura/engine/SimulationSystems.hpp"

namespace sakura {

// ---------------------------------------------------------------------------
// 1. Ragdoll -> skinning palette
// ---------------------------------------------------------------------------
struct SkinningSkeleton {
    // Every node's rest world matrix (what the asset's bind pose is), and the palette description:
    // `joints[i]` is the node index palette slot `i` skins from, `inverseBind[i]` its inverse bind.
    std::vector<Mat4> restWorld;
    std::vector<int> joints;
    std::vector<Mat4> inverseBind;

    bool valid() const noexcept;
};

class RagdollSkinBinding {
public:
    // `boneForJoint[i]` is the node index that ragdoll segment `i` drives; the remaining bones keep
    // their rest transform (or inherit their parent's motion through the chain below them).
    void bind(SkinningSkeleton skeleton, std::vector<int> boneForJoint);

    // Rebuilds the palette from the ragdoll's current joint positions. Each driven bone is rotated so
    // its rest axis aims along the segment and translated onto the joint; children below a driven bone
    // follow it rigidly, so the mesh keeps its shape instead of stretching.
    std::vector<Mat4> paletteFromJoints(const std::vector<Vec3>& joints) const;

    // The palette for the rest pose (no simulation): exactly `restWorld * inverseBind`.
    std::vector<Mat4> restPalette() const;

    // Pose deltas in metres between the ragdoll and the rest bone positions (how far the pose moved).
    float maxPoseDelta() const noexcept { return maxPoseDelta_; }
    bool bound() const noexcept { return bound_; }
    std::size_t paletteSize() const noexcept { return skeleton_.joints.size(); }

private:
    SkinningSkeleton skeleton_{};
    std::vector<int> boneForJoint_{};
    // For each node, the driven ancestor it follows and the frozen rest transform relative to it.
    std::vector<int> drivenAncestor_{};
    std::vector<Mat4> restRelativeToAncestor_{};
    bool bound_ = false;
    mutable float maxPoseDelta_ = 0.0f;
};

// ---------------------------------------------------------------------------
// 2. Soft body -> mesh vertices (embedded lattice deformation)
// ---------------------------------------------------------------------------
class LatticeDeform {
public:
    // Binds `sizeMeters` cube centred on `centre` at `resolution` particles per axis, and stores every
    // vertex's trilinear cell + weights so deformation costs one interpolation per vertex.
    void bind(Vec3 centre, float sizeMeters, int resolution, const std::vector<Vec3>& vertices);

    // `latticePositions` must be the soft body's current positions (resolution^3, same ordering as
    // SoftBodyLattice). Vertices outside the cage clamp to the boundary cell.
    std::vector<Vec3> deform(const std::vector<Vec3>& latticePositions) const;

    std::size_t vertexCount() const noexcept { return restVertices_.size(); }
    int resolution() const noexcept { return resolution_; }
    bool bound() const noexcept { return resolution_ > 1 && !restVertices_.empty(); }

private:
    int resolution_ = 0;
    Vec3 origin_{};
    float spacing_ = 1.0f;
    std::vector<Vec3> restVertices_;
    // Per vertex: 8 lattice indices and 8 trilinear weights.
    std::vector<std::uint32_t> cornerIndices_;
    std::vector<float> cornerWeights_;
};

// ---------------------------------------------------------------------------
// 3. Vehicle -> transforms
// ---------------------------------------------------------------------------
struct WheelTransform {
    Vec3 position{};        // world, including suspension travel
    float steerRadians = 0.0f;
    float spinRadians = 0.0f;
    float compression = 0.0f;
};

class VehicleRig {
public:
    void bind(const VehicleSettings& settings);

    // Advances wheel spin from the vehicle's speed and rebuilds the body/wheel transforms.
    void update(const VehicleState& state, float deltaSeconds, float steerInput);

    Mat4 bodyTransform() const;
    const std::array<WheelTransform, 4>& wheels() const noexcept { return wheels_; }
    float spinRadians() const noexcept { return spinRadians_; }

private:
    VehicleSettings settings_{};
    VehicleState state_{};
    std::array<WheelTransform, 4> wheels_{};
    float spinRadians_ = 0.0f;
    bool bound_ = false;
};

// ---------------------------------------------------------------------------
// 4. Mesh-surface particle emission
// ---------------------------------------------------------------------------
struct MeshParticle {
    Vec3 position{};
    Vec3 normal{};
    Vec3 velocity{};
    float lifetimeSeconds = 1.0f;
};

// Area-weighted sampling: big triangles emit proportionally more particles. `spread` scatters the
// velocity into the surface normal's hemisphere, `normalBias` pushes the spawn off the surface so a
// soft-particle pass can fade it in without z-fighting the emitter.
std::vector<MeshParticle> emitFromMeshSurface(const std::vector<Vec3>& vertices,
                                              const std::vector<std::uint32_t>& indices, int count,
                                              std::uint32_t seed, Vec3 baseVelocity = {},
                                              float spread = 0.35f, float lifetimeSeconds = 1.0f);

// Total triangle area of a mesh, used by the emission density test.
float meshSurfaceArea(const std::vector<Vec3>& vertices, const std::vector<std::uint32_t>& indices);

} // namespace sakura
