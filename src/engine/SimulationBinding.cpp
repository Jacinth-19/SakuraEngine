#include "sakura/engine/SimulationBinding.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace sakura {
namespace {

// xorshift32: deterministic, no library RNG whose stream could differ across implementations.
struct Rng {
    std::uint32_t state = 1u;
    explicit Rng(std::uint32_t seed) : state(seed == 0u ? 0x9E3779B9u : seed) {}
    std::uint32_t next() {
        state ^= state << 13u;
        state ^= state >> 17u;
        state ^= state << 5u;
        return state;
    }
    float unit() { return static_cast<float>(next() & 0xFFFFFFu) / 16777216.0f; }
};

Vec3 nodeOrigin(const Mat4& matrix) { return transformPoint(matrix, Vec3{0.0f, 0.0f, 0.0f}); }

// Rest axis of a bone: the direction from the node to its first child at rest, falling back to +Y.
Vec3 restAxisOf(const Mat4& restWorld) {
    const Vec3 up = transformDirection(restWorld, Vec3{0.0f, 1.0f, 0.0f});
    return (length(up) > 1.0e-5f) ? normalize(up) : Vec3{0.0f, 1.0f, 0.0f};
}

} // namespace

// ---------------------------------------------------------------------------
// SkinningSkeleton
// ---------------------------------------------------------------------------
bool SkinningSkeleton::valid() const noexcept {
    if (joints.empty() || joints.size() != inverseBind.size() || restWorld.empty()) return false;
    for (int joint : joints) {
        if (joint < 0 || static_cast<std::size_t>(joint) >= restWorld.size()) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// RagdollSkinBinding
// ---------------------------------------------------------------------------
void RagdollSkinBinding::bind(SkinningSkeleton skeleton, std::vector<int> boneForJoint) {
    skeleton_ = std::move(skeleton);
    boneForJoint_ = std::move(boneForJoint);
    bound_ = skeleton_.valid() && !boneForJoint_.empty();
    drivenAncestor_.assign(skeleton_.restWorld.size(), -1);
    restRelativeToAncestor_.assign(skeleton_.restWorld.size(), Mat4::identity());
    maxPoseDelta_ = 0.0f;
    if (!bound_) return;

    std::vector<int> drivenForNode(skeleton_.restWorld.size(), -1);
    for (std::size_t i = 0; i < boneForJoint_.size(); ++i) {
        const int bone = boneForJoint_[i];
        if (bone < 0 || static_cast<std::size_t>(bone) >= drivenForNode.size()) continue;
        drivenForNode[static_cast<std::size_t>(bone)] = static_cast<int>(i);
    }

    // A node's driven ancestor is the nearest node at or above it driven by a ragdoll segment. Nodes
    // that no segment drives but sit under one follow it rigidly, which keeps the mesh from shearing.
    // `restWorld` is parent-before-child ordered in the VRM asset, so one forward sweep is enough.
    for (std::size_t n = 0; n < skeleton_.restWorld.size(); ++n) {
        if (drivenForNode[n] >= 0) {
            drivenAncestor_[n] = static_cast<int>(n);
            restRelativeToAncestor_[n] = Mat4::identity();
            continue;
        }
        for (std::size_t p = 0; p < n; ++p) {
            if (drivenAncestor_[p] < 0) continue;
            // Not a hierarchy lookup (the asset's parent list is not part of SkinningSkeleton), so the
            // fallback is the previous driven node above it in bind order: enough for a spine/limb rig
            // whose nodes are ordered root to tip, which is what VRM exports.
            drivenAncestor_[n] = drivenAncestor_[p];
        }
        if (drivenAncestor_[n] >= 0) {
            const Mat4 ancestorRest = skeleton_.restWorld[static_cast<std::size_t>(drivenAncestor_[n])];
            restRelativeToAncestor_[n] = inverse(ancestorRest) * skeleton_.restWorld[n];
        }
    }
}

std::vector<Mat4> RagdollSkinBinding::restPalette() const {
    std::vector<Mat4> palette;
    if (!skeleton_.valid()) return palette;
    palette.reserve(skeleton_.joints.size());
    for (std::size_t i = 0; i < skeleton_.joints.size(); ++i) {
        palette.push_back(skeleton_.restWorld[static_cast<std::size_t>(skeleton_.joints[i])] * skeleton_.inverseBind[i]);
    }
    return palette;
}

std::vector<Mat4> RagdollSkinBinding::paletteFromJoints(const std::vector<Vec3>& joints) const {
    std::vector<Mat4> palette = restPalette();
    if (!bound_ || joints.empty()) return palette;

    // Per driven node: the ragdoll transform relative to its rest position.
    std::vector<Mat4> drivenDelta(skeleton_.restWorld.size(), Mat4::identity());
    std::vector<bool> hasDelta(skeleton_.restWorld.size(), false);
    float worstDelta = 0.0f;

    for (std::size_t i = 0; i < boneForJoint_.size(); ++i) {
        const int bone = boneForJoint_[i];
        if (bone < 0 || static_cast<std::size_t>(bone) >= skeleton_.restWorld.size()) continue;
        if (i >= joints.size()) break;

        const Mat4& rest = skeleton_.restWorld[static_cast<std::size_t>(bone)];
        const Vec3 restOrigin = nodeOrigin(rest);
        const std::size_t index = static_cast<std::size_t>(bone);
        const Vec3 restAxis = restAxisOf(rest);
        // The segment direction: from this joint towards the next ragdoll joint, or the rest axis when
        // this is the last segment.
        const Vec3 target = (i + 1u < joints.size() && i + 1u < boneForJoint_.size())
            ? normalize(joints[i + 1u] - joints[i])
            : restAxis;
        const Quat aim = quatFromToRotation(restAxis, target);
        const Mat4 rotate = quatToMat4(aim);
        const Mat4 delta = translation(joints[i]) * rotate * translation(restOrigin * -1.0f);
        drivenDelta[index] = delta;
        hasDelta[index] = true;
        worstDelta = std::max(worstDelta, length(joints[i] - restOrigin));
    }
    maxPoseDelta_ = worstDelta;

    // Compose: driven bones use their own delta, everything else hangs off the nearest driven ancestor.
    std::vector<Mat4> posedWorld(skeleton_.restWorld.size(), Mat4::identity());
    for (std::size_t n = 0; n < skeleton_.restWorld.size(); ++n) {
        const int ancestor = drivenAncestor_[n];
        if (ancestor >= 0 && hasDelta[static_cast<std::size_t>(ancestor)]) {
            const Mat4& delta = drivenDelta[static_cast<std::size_t>(ancestor)];
            posedWorld[n] = delta * skeleton_.restWorld[static_cast<std::size_t>(ancestor)] *
                            restRelativeToAncestor_[n];
        } else {
            posedWorld[n] = skeleton_.restWorld[n];
        }
    }

    for (std::size_t i = 0; i < skeleton_.joints.size(); ++i) {
        const std::size_t node = static_cast<std::size_t>(skeleton_.joints[i]);
        palette[i] = posedWorld[node] * skeleton_.inverseBind[i];
    }
    return palette;
}

// ---------------------------------------------------------------------------
// LatticeDeform
// ---------------------------------------------------------------------------
void LatticeDeform::bind(Vec3 centre, float sizeMeters, int resolution, const std::vector<Vec3>& vertices) {
    resolution_ = std::max(2, resolution);
    spacing_ = sizeMeters / static_cast<float>(resolution_ - 1);
    origin_ = centre - Vec3{sizeMeters * 0.5f, sizeMeters * 0.5f, sizeMeters * 0.5f};
    restVertices_ = vertices;
    cornerIndices_.clear();
    cornerWeights_.clear();
    if (vertices.empty()) return;

    cornerIndices_.reserve(vertices.size() * 8u);
    cornerWeights_.reserve(vertices.size() * 8u);
    const int last = resolution_ - 1;
    for (const Vec3& vertex : vertices) {
        // Cell + local fraction, clamped into the cage.
        float fx = (vertex.x - origin_.x) / spacing_;
        float fy = (vertex.y - origin_.y) / spacing_;
        float fz = (vertex.z - origin_.z) / spacing_;
        fx = std::clamp(fx, 0.0f, static_cast<float>(last) - 1.0e-4f);
        fy = std::clamp(fy, 0.0f, static_cast<float>(last) - 1.0e-4f);
        fz = std::clamp(fz, 0.0f, static_cast<float>(last) - 1.0e-4f);
        const int cx = std::min(static_cast<int>(fx), last - 1);
        const int cy = std::min(static_cast<int>(fy), last - 1);
        const int cz = std::min(static_cast<int>(fz), last - 1);
        const float tx = fx - static_cast<float>(cx);
        const float ty = fy - static_cast<float>(cy);
        const float tz = fz - static_cast<float>(cz);
        for (int corner = 0; corner < 8; ++corner) {
            const int dx = corner & 1;
            const int dy = (corner >> 1) & 1;
            const int dz = (corner >> 2) & 1;
            const std::size_t index = static_cast<std::size_t>(cz + dz) * static_cast<std::size_t>(resolution_) *
                                          static_cast<std::size_t>(resolution_) +
                                      static_cast<std::size_t>(cy + dy) * static_cast<std::size_t>(resolution_) +
                                      static_cast<std::size_t>(cx + dx);
            const float weight = (dx ? tx : 1.0f - tx) * (dy ? ty : 1.0f - ty) * (dz ? tz : 1.0f - tz);
            cornerIndices_.push_back(static_cast<std::uint32_t>(index));
            cornerWeights_.push_back(weight);
        }
    }
}

std::vector<Vec3> LatticeDeform::deform(const std::vector<Vec3>& latticePositions) const {
    std::vector<Vec3> out;
    const std::size_t expectedParticles = static_cast<std::size_t>(resolution_) *
                                          static_cast<std::size_t>(resolution_) *
                                          static_cast<std::size_t>(resolution_);
    if (!bound() || latticePositions.size() != expectedParticles) return out;
    out.reserve(restVertices_.size());
    for (std::size_t v = 0; v < restVertices_.size(); ++v) {
        Vec3 moved{};
        for (int corner = 0; corner < 8; ++corner) {
            const std::uint32_t index = cornerIndices_[v * 8u + static_cast<std::size_t>(corner)];
            const float weight = cornerWeights_[v * 8u + static_cast<std::size_t>(corner)];
            moved = moved + latticePositions[index] * weight;
        }
        out.push_back(moved);
    }
    return out;
}

// ---------------------------------------------------------------------------
// VehicleRig
// ---------------------------------------------------------------------------
void VehicleRig::bind(const VehicleSettings& settings) {
    settings_ = settings;
    wheels_ = {};
    spinRadians_ = 0.0f;
    bound_ = true;
}

Mat4 VehicleRig::bodyTransform() const {
    const Mat4 yaw = rotationY(state_.yawRadians);
    const Mat4 pitch = rotationX(state_.pitchRadians);
    return translation(state_.position) * yaw * pitch;
}

void VehicleRig::update(const VehicleState& state, float deltaSeconds, float steerInput) {
    state_ = state;
    if (!bound_) return;

    // Wheel spin: speed / radius, accumulated so a stopped car stops rotating.
    const float wheelRadius = 0.34f;
    spinRadians_ += (state_.speedMps / std::max(wheelRadius, 0.05f)) * deltaSeconds;

    const float halfTrack = settings_.trackWidth * 0.5f;
    const float halfBase = settings_.wheelBase * 0.5f;
    const float steerAngle = std::clamp(steerInput, -1.0f, 1.0f) * settings_.maxSteerRadians;
    const Mat4 body = bodyTransform();

    for (int i = 0; i < 4; ++i) {
        const bool front = (i < 2);
        const float side = (i % 2 == 0) ? -1.0f : 1.0f;
        const float compression = state_.wheelCompression[i];
        // Suspension travel moves the wheel hub up by the compression, so the body sits above it.
        const Vec3 local{side * halfTrack, settings_.rideHeight - compression, front ? halfBase : -halfBase};
        WheelTransform& wheel = wheels_[static_cast<std::size_t>(i)];
        wheel.position = transformPoint(body, local);
        wheel.steerRadians = front ? steerAngle : 0.0f;
        wheel.spinRadians = spinRadians_;
        wheel.compression = compression;
    }
}

// ---------------------------------------------------------------------------
// Mesh-surface emission
// ---------------------------------------------------------------------------
float meshSurfaceArea(const std::vector<Vec3>& vertices, const std::vector<std::uint32_t>& indices) {
    float area = 0.0f;
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
        if (indices[i] >= vertices.size() || indices[i + 1] >= vertices.size() || indices[i + 2] >= vertices.size()) continue;
        const Vec3 a = vertices[indices[i]];
        const Vec3 b = vertices[indices[i + 1]];
        const Vec3 c = vertices[indices[i + 2]];
        area += length(cross(b - a, c - a)) * 0.5f;
    }
    return area;
}

std::vector<MeshParticle> emitFromMeshSurface(const std::vector<Vec3>& vertices,
                                              const std::vector<std::uint32_t>& indices, int count,
                                              std::uint32_t seed, Vec3 baseVelocity, float spread,
                                              float lifetimeSeconds) {
    std::vector<MeshParticle> particles;
    if (count <= 0 || indices.size() < 3u || vertices.empty()) return particles;

    // Area CDF over the triangles: a big triangle gets proportionally more samples.
    std::vector<float> cumulative;
    std::vector<std::size_t> triangleStart;
    float total = 0.0f;
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
        if (indices[i] >= vertices.size() || indices[i + 1] >= vertices.size() || indices[i + 2] >= vertices.size()) continue;
        const Vec3 a = vertices[indices[i]];
        const Vec3 b = vertices[indices[i + 1]];
        const Vec3 c = vertices[indices[i + 2]];
        total += length(cross(b - a, c - a)) * 0.5f;
        cumulative.push_back(total);
        triangleStart.push_back(i);
    }
    if (cumulative.empty() || total <= 0.0f) return particles;

    Rng rng(seed);
    particles.reserve(static_cast<std::size_t>(count));
    for (int n = 0; n < count; ++n) {
        const float pick = rng.unit() * total;
        const auto it = std::lower_bound(cumulative.begin(), cumulative.end(), pick);
        const std::size_t triangle = static_cast<std::size_t>(it - cumulative.begin());
        const std::size_t base = triangleStart[std::min(triangle, triangleStart.size() - 1u)];

        const Vec3 a = vertices[indices[base]];
        const Vec3 b = vertices[indices[base + 1u]];
        const Vec3 c = vertices[indices[base + 2u]];

        // Uniform barycentric sample (fold the unit square onto the simplex).
        float r1 = rng.unit();
        float r2 = rng.unit();
        float w0 = 1.0f - std::sqrt(r1);
        float w1 = std::sqrt(r1) * (1.0f - r2);
        float w2 = std::sqrt(r1) * r2;
        (void)w0;

        MeshParticle particle{};
        particle.position = a * w0 + b * w1 + c * w2;
        Vec3 normal = cross(b - a, c - a);
        const float normalLength = length(normal);
        if (normalLength < 1.0e-8f) continue;
        particle.normal = normal * (1.0f / normalLength);
        const Vec3 scattered{rng.unit() * 2.0f - 1.0f, rng.unit() * 2.0f - 1.0f, rng.unit() * 2.0f - 1.0f};
        particle.velocity = baseVelocity + (particle.normal * 0.65f + scattered * spread);
        particle.lifetimeSeconds = lifetimeSeconds;
        particles.push_back(particle);
    }
    return particles;
}

} // namespace sakura
