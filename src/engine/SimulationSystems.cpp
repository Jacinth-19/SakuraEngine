#include "sakura/engine/SimulationSystems.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace sakura {
namespace {

inline Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 subv(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 scale(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot3(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float len3(Vec3 a) { return std::sqrt(dot3(a, a)); }

Vec3 rotateAroundAxis(Vec3 v, Vec3 axis, float angle) {
    const Vec3 k = (len3(axis) > 1.0e-6f) ? scale(axis, 1.0f / len3(axis)) : Vec3{0.0f, 1.0f, 0.0f};
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return add(add(scale(v, c), scale(cross(k, v), s)), scale(k, dot3(k, v) * (1.0f - c)));
}

} // namespace

// ===========================================================================
// Soft body
// ===========================================================================
SoftBodyLattice::SoftBodyLattice(int resolution, float sizeMeters, Vec3 centre) {
    resolution_ = std::max(2, resolution);
    spacing_ = sizeMeters / static_cast<float>(resolution_ - 1);
    origin_ = {centre.x - sizeMeters * 0.5f, centre.y - sizeMeters * 0.5f, centre.z - sizeMeters * 0.5f};
    restVolume_ = std::max(1.0e-6f, sizeMeters * sizeMeters * sizeMeters);

    positions_.resize(static_cast<std::size_t>(resolution_) * resolution_ * resolution_);
    for (int z = 0; z < resolution_; ++z) {
        for (int y = 0; y < resolution_; ++y) {
            for (int x = 0; x < resolution_; ++x) {
                positions_[indexOf(x, y, z)] = {origin_.x + static_cast<float>(x) * spacing_,
                                                origin_.y + static_cast<float>(y) * spacing_,
                                                origin_.z + static_cast<float>(z) * spacing_};
            }
        }
    }

    // Structural (axis) edges plus face diagonals: the diagonals are what stop the lattice
    // shearing into a parallelepiped as soon as it lands.
    const auto addConstraint = [this](std::uint32_t a, std::uint32_t b) {
        const float rest = len3(subv(positions_[b], positions_[a]));
        if (rest > 1.0e-5f) constraints_.push_back({a, b, rest});
    };
    for (int z = 0; z < resolution_; ++z) {
        for (int y = 0; y < resolution_; ++y) {
            for (int x = 0; x < resolution_; ++x) {
                const std::uint32_t here = indexOf(x, y, z);
                if (x + 1 < resolution_) addConstraint(here, indexOf(x + 1, y, z));
                if (y + 1 < resolution_) addConstraint(here, indexOf(x, y + 1, z));
                if (z + 1 < resolution_) addConstraint(here, indexOf(x, y, z + 1));
                if (x + 1 < resolution_ && y + 1 < resolution_) addConstraint(here, indexOf(x + 1, y + 1, z));
                if (y + 1 < resolution_ && z + 1 < resolution_) addConstraint(here, indexOf(x, y + 1, z + 1));
                if (x + 1 < resolution_ && z + 1 < resolution_) addConstraint(here, indexOf(x + 1, y, z + 1));
            }
        }
    }
    reset();
}

std::uint32_t SoftBodyLattice::indexOf(int x, int y, int z) const {
    return static_cast<std::uint32_t>((z * resolution_ + y) * resolution_ + x);
}

void SoftBodyLattice::reset() {
    previous_ = positions_;
    const float size = spacing_ * static_cast<float>(resolution_ - 1);
    for (int z = 0; z < resolution_; ++z) {
        for (int y = 0; y < resolution_; ++y) {
            for (int x = 0; x < resolution_; ++x) {
                positions_[indexOf(x, y, z)] = {origin_.x + static_cast<float>(x) * spacing_,
                                                origin_.y + static_cast<float>(y) * spacing_,
                                                origin_.z + static_cast<float>(z) * spacing_};
            }
        }
    }
    previous_ = positions_;
    restVolume_ = std::max(1.0e-6f, size * size * size);
}

void SoftBodyLattice::step(float deltaSeconds, const SoftBodySettings& settings) {
    const float dt = std::clamp(deltaSeconds, 1.0e-4f, 1.0f / 30.0f);
    const float dt2 = dt * dt;

    for (std::size_t i = 0; i < positions_.size(); ++i) {
        Vec3 velocity = scale(subv(positions_[i], previous_[i]), settings.velocityDamping);
        previous_[i] = positions_[i];
        positions_[i] = add(add(positions_[i], velocity), scale(settings.gravity, dt2));
    }

    for (int iteration = 0; iteration < std::max(1, settings.solverIterations); ++iteration) {
        for (const Constraint& constraint : constraints_) {
            Vec3& a = positions_[constraint.a];
            Vec3& b = positions_[constraint.b];
            const Vec3 delta = subv(b, a);
            const float length = len3(delta);
            if (length < 1.0e-6f) continue;
            const float difference = (length - constraint.restLength) / length;
            const float correction = 0.5f * difference * settings.stiffness;
            const Vec3 offset = scale(delta, correction);
            a = add(a, offset);
            b = subv(b, offset);
        }

        for (std::size_t i = 0; i < positions_.size(); ++i) {
            if (positions_[i].y < settings.groundY) {
                positions_[i].y = settings.groundY;
                // Coulomb-ish friction: bleed the tangential verlet delta instead of sliding forever.
                const Vec3 tangential = subv(positions_[i], previous_[i]);
                positions_[i].x -= tangential.x * settings.groundFriction;
                positions_[i].z -= tangential.z * settings.groundFriction;
            }
        }
    }
}

Vec3 SoftBodyLattice::centroid() const {
    if (positions_.empty()) return {};
    Vec3 sum{};
    for (const Vec3& p : positions_) sum = add(sum, p);
    return scale(sum, 1.0f / static_cast<float>(positions_.size()));
}

float SoftBodyLattice::maxStretch() const {
    float worst = 1.0f;
    for (const Constraint& constraint : constraints_) {
        const float length = len3(subv(positions_[constraint.b], positions_[constraint.a]));
        worst = std::max(worst, std::max(length / constraint.restLength, constraint.restLength / std::max(length, 1.0e-6f)));
    }
    return worst;
}

float SoftBodyLattice::volumeError() const {
    if (positions_.empty()) return 0.0f;
    Vec3 lo = positions_.front();
    Vec3 hi = positions_.front();
    for (const Vec3& p : positions_) {
        lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
        hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
    }
    const float volume = std::max(1.0e-9f, (hi.x - lo.x) * (hi.y - lo.y) * (hi.z - lo.z));
    return std::abs(volume - restVolume_) / restVolume_;
}

bool SoftBodyLattice::finite() const {
    for (const Vec3& p : positions_) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
    }
    return true;
}

// ===========================================================================
// Ragdoll
// ===========================================================================
RagdollChain::RagdollChain(int segmentCount, float segmentLength, Vec3 rootPosition) {
    segmentLength_ = std::max(0.05f, segmentLength);
    const int count = std::max(2, segmentCount);
    joints_.resize(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        joints_[static_cast<std::size_t>(i)] = {rootPosition.x, rootPosition.y - segmentLength_ * static_cast<float>(i),
                                                rootPosition.z};
    }
    previous_ = joints_;
    pinnedRoot_ = rootPosition;
}

void RagdollChain::setRoot(Vec3 position) {
    joints_.front() = position;
    previous_.front() = position;
    pinnedRoot_ = position;
}

void RagdollChain::step(float deltaSeconds, const RagdollSettings& settings) {
    const float dt = std::clamp(deltaSeconds, 1.0e-4f, 1.0f / 30.0f);
    const float dt2 = dt * dt;

    for (std::size_t i = 0; i < joints_.size(); ++i) {
        Vec3 velocity = scale(subv(joints_[i], previous_[i]), settings.damping);
        previous_[i] = joints_[i];
        joints_[i] = add(add(joints_[i], velocity), scale(settings.gravity, dt2));
    }
    if (rootPinned_) {
        joints_.front() = pinnedRoot_;
        previous_.front() = pinnedRoot_;
    }

    const float limit = std::clamp(settings.maxBendDegrees, 1.0f, 179.0f) * 3.14159265f / 180.0f;
    for (int iteration = 0; iteration < std::max(1, settings.iterations); ++iteration) {
        // Distance constraints (rope / bone lengths).
        for (std::size_t i = 0; i + 1 < joints_.size(); ++i) {
            Vec3& a = joints_[i];
            Vec3& b = joints_[i + 1];
            const Vec3 delta = subv(b, a);
            const float length = std::max(len3(delta), 1.0e-6f);
            const Vec3 correction = scale(delta, (length - segmentLength_) / length);
            if (i == 0 && rootPinned_) {
                b = subv(b, correction);
            } else {
                a = add(a, scale(correction, 0.5f));
                b = subv(b, scale(correction, 0.5f));
            }
        }

        // Hinge limits: clamp the bend between consecutive segments.
        for (std::size_t i = 1; i + 1 < joints_.size(); ++i) {
            const Vec3 u = subv(joints_[i - 1], joints_[i]);
            const Vec3 v = subv(joints_[i + 1], joints_[i]);
            const float lu = std::max(len3(u), 1.0e-6f);
            const float lv = std::max(len3(v), 1.0e-6f);
            const float cosAngle = std::clamp(dot3(u, v) / (lu * lv), -1.0f, 1.0f);
            // The included angle of a perfectly straight chain is 180 degrees, so the *bend* is
            // 180 - angle. Clamp the bend, not the included angle.
            const float angle = std::acos(cosAngle);
            const float bend = 3.14159265f - angle;
            if (bend <= limit) continue;
            Vec3 axis = cross(u, v);
            if (len3(axis) < 1.0e-6f) continue;
            const Vec3 corrected = rotateAroundAxis(v, axis, -(bend - limit));
            joints_[i + 1] = add(joints_[i], scale(corrected, lv));
        }

        // Ground.
        for (std::size_t i = 0; i < joints_.size(); ++i) {
            if (joints_[i].y < settings.groundY) {
                joints_[i].y = settings.groundY;
                const Vec3 tangential = subv(joints_[i], previous_[i]);
                joints_[i].x -= tangential.x * settings.groundFriction;
                joints_[i].z -= tangential.z * settings.groundFriction;
            }
        }
    }
}

std::vector<Vec3> RagdollChain::velocities() const {
    std::vector<Vec3> out(joints_.size());
    for (std::size_t i = 0; i < joints_.size(); ++i) out[i] = subv(joints_[i], previous_[i]);
    return out;
}

float RagdollChain::maxBendDegrees() const {
    float worst = 0.0f;
    for (std::size_t i = 1; i + 1 < joints_.size(); ++i) {
        const Vec3 u = subv(joints_[i - 1], joints_[i]);
        const Vec3 v = subv(joints_[i + 1], joints_[i]);
        const float lu = std::max(len3(u), 1.0e-6f);
        const float lv = std::max(len3(v), 1.0e-6f);
        const float included = std::acos(std::clamp(dot3(u, v) / (lu * lv), -1.0f, 1.0f));
        worst = std::max(worst, (3.14159265f - included) * 180.0f / 3.14159265f);
    }
    return worst;
}

bool RagdollChain::finite() const {
    for (const Vec3& p : joints_) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
    }
    return true;
}

// ===========================================================================
// SPH
// ===========================================================================
namespace {

float poly6(float r2, float h) {
    if (r2 >= h * h) return 0.0f;
    const float d = h * h - r2;
    return 315.0f / (64.0f * 3.14159265f * std::pow(h, 9.0f)) * d * d * d;
}

Vec3 spikyGradient(Vec3 r, float length, float h) {
    if (length >= h || length < 1.0e-6f) return {};
    const float coefficient = -45.0f / (3.14159265f * std::pow(h, 6.0f)) * (h - length) * (h - length);
    return scale(r, coefficient / length);
}

float viscosityLaplacian(float length, float h) {
    if (length >= h) return 0.0f;
    return 45.0f / (3.14159265f * std::pow(h, 6.0f)) * (h - length);
}

} // namespace

SphFluid::SphFluid(int count, int seed) {
    std::uint32_t state = static_cast<std::uint32_t>(seed) * 2654435761u + 1u;
    const auto random01 = [&state]() {
        state ^= state << 13u;
        state ^= state >> 17u;
        state ^= state << 5u;
        return static_cast<float>(state % 100000u) / 100000.0f;
    };
    // Dam break: particles packed into the -x/-z corner of the box.
    const int perAxis = std::max(2, static_cast<int>(std::ceil(std::cbrt(static_cast<double>(std::max(1, count))))));
    const float spacing = 0.09f;
    positions_.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const int x = i % perAxis;
        const int y = (i / perAxis) % perAxis;
        const int z = (i / (perAxis * perAxis)) % perAxis;
        positions_.push_back({-0.85f + static_cast<float>(x) * spacing + random01() * 0.01f,
                              0.15f + static_cast<float>(y) * spacing + random01() * 0.01f,
                              -0.85f + static_cast<float>(z) * spacing + random01() * 0.01f});
    }
    velocities_.assign(positions_.size(), Vec3{});

    // Calibrate the particle mass so the dam-break packing starts at the configured rest
    // density; otherwise every fluid launches itself apart on frame one.
    const float h = SphSettings{}.smoothingRadius;
    double sum = 0.0;
    for (std::size_t i = 0; i < positions_.size(); ++i) {
        float density = poly6(0.0f, h);
        for (std::size_t j = 0; j < positions_.size(); ++j) {
            if (i == j) continue;
            const Vec3 r = subv(positions_[i], positions_[j]);
            const float r2 = dot3(r, r);
            if (r2 < h * h) density += poly6(r2, h);
        }
        sum += density;
    }
    const double meanDensity = sum / std::max<std::size_t>(1u, positions_.size());
    calibratedMass_ = static_cast<float>(SphSettings{}.restDensity / std::max(1.0e-6, meanDensity));
}

float SphFluid::effectiveMass(const SphSettings& settings) const {
    return settings.particleMass > 0.0f ? settings.particleMass : calibratedMass_;
}

void SphFluid::setParticles(std::vector<Vec3> positions) {
    positions_ = std::move(positions);
    velocities_.assign(positions_.size(), Vec3{});
}

void SphFluid::step(float deltaSeconds, const SphSettings& settings) {
    if (positions_.empty()) return;
    const float dt = std::clamp(deltaSeconds, 1.0e-4f, 1.0f / 60.0f);
    const float h = std::max(0.02f, settings.smoothingRadius);
    const float support = h * std::max(1.0f, settings.supportRadiusScale);
    const float mass = effectiveMass(settings);

    // Spatial hash over the support radius.
    const float cell = std::max(0.02f, support);
    const auto cellIndex = [cell](Vec3 p, int axis) {
        const float value = (axis == 0) ? p.x : (axis == 1 ? p.y : p.z);
        return static_cast<std::int32_t>(std::floor(value / cell));
    };
    const auto hashCell = [](std::int32_t x, std::int32_t y, std::int32_t z) {
        return static_cast<std::uint64_t>(static_cast<std::uint32_t>(x) * 73856093u) ^
               (static_cast<std::uint64_t>(static_cast<std::uint32_t>(y) * 19349663u) << 21u) ^
               (static_cast<std::uint64_t>(static_cast<std::uint32_t>(z) * 83492791u) << 42u);
    };
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> grid;
    grid.reserve(positions_.size() * 2u);
    for (std::uint32_t i = 0; i < positions_.size(); ++i) {
        grid[hashCell(cellIndex(positions_[i], 0), cellIndex(positions_[i], 1), cellIndex(positions_[i], 2))]
            .push_back(i);
    }

    const std::size_t n = positions_.size();
    std::vector<float> density(n, 0.0f);
    std::vector<float> pressure(n, 0.0f);

    for (std::uint32_t i = 0; i < n; ++i) {
        const int cx = cellIndex(positions_[i], 0);
        const int cy = cellIndex(positions_[i], 1);
        const int cz = cellIndex(positions_[i], 2);
        float sum = poly6(0.0f, h);
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const auto it = grid.find(hashCell(cx + dx, cy + dy, cz + dz));
                    if (it == grid.end()) continue;
                    for (std::uint32_t j : it->second) {
                        if (j == i) continue;
                        const Vec3 r = subv(positions_[i], positions_[j]);
                        const float r2 = dot3(r, r);
                        if (r2 < h * h) sum += poly6(r2, h);
                    }
                }
            }
        }
        density[i] = mass * sum;
        pressure[i] = std::clamp(settings.gasConstant * (density[i] - settings.restDensity), -2.0e5f, 2.0e5f);
    }

    for (std::uint32_t i = 0; i < n; ++i) {
        const float densityI = std::max(density[i], 1.0e-3f);
        const int cx = cellIndex(positions_[i], 0);
        const int cy = cellIndex(positions_[i], 1);
        const int cz = cellIndex(positions_[i], 2);
        Vec3 pressureAccel{};
        Vec3 viscosityAccel{};
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const auto it = grid.find(hashCell(cx + dx, cy + dy, cz + dz));
                    if (it == grid.end()) continue;
                    for (std::uint32_t j : it->second) {
                        if (j == i) continue;
                        const Vec3 r = subv(positions_[i], positions_[j]);
                        const float length_ij = len3(r);
                        if (length_ij >= h || length_ij < 1.0e-6f) continue;
                        const float densityJ = std::max(density[j], 1.0e-3f);
                        // Müller et al. 2003: the particle mass cancels out of the *acceleration*
                        // form, which is what keeps this stable across mass calibrations.
                        const float shared = pressure[i] + pressure[j];
                        pressureAccel = subv(pressureAccel,
                                             scale(spikyGradient(r, length_ij, h),
                                                   shared * 0.5f / (densityJ * densityI)));
                        viscosityAccel = add(viscosityAccel,
                                             scale(subv(velocities_[j], velocities_[i]),
                                                   settings.viscosity / densityJ *
                                                       viscosityLaplacian(length_ij, h)));
                    }
                }
            }
        }
        Vec3 acceleration = add(settings.gravity, add(pressureAccel, viscosityAccel));
        acceleration = {std::clamp(acceleration.x, -400.0f, 400.0f), std::clamp(acceleration.y, -400.0f, 400.0f),
                        std::clamp(acceleration.z, -400.0f, 400.0f)};
        velocities_[i] = scale(add(velocities_[i], scale(acceleration, dt)), settings.damping);
    }

    // Integrate + box collision.
    const float bound = std::max(0.2f, settings.boxHalfExtent);
    for (std::uint32_t i = 0; i < n; ++i) {
        positions_[i] = add(positions_[i], scale(velocities_[i], dt));
        if (positions_[i].y < settings.floorY) {
            positions_[i].y = settings.floorY;
            velocities_[i].y = std::max(0.0f, velocities_[i].y);
            velocities_[i].x *= 0.9f;
            velocities_[i].z *= 0.9f;
        }
        for (int axis = 0; axis < 3; ++axis) {
            float& value = (axis == 0) ? positions_[i].x : (axis == 1 ? positions_[i].y : positions_[i].z);
            if (value < -bound) { value = -bound; }
            if (value > bound) { value = bound; }
        }
    }
}

float SphFluid::meanDensityError(const SphSettings& settings) const {
    if (positions_.empty()) return 0.0f;
    const float h = std::max(0.02f, settings.smoothingRadius);
    double total = 0.0;
    for (std::size_t i = 0; i < positions_.size(); ++i) {
        float sum = poly6(0.0f, h);
        for (std::size_t j = 0; j < positions_.size(); ++j) {
            if (i == j) continue;
            const Vec3 r = subv(positions_[i], positions_[j]);
            const float r2 = dot3(r, r);
            if (r2 < h * h) sum += poly6(r2, h);
        }
        const float density = effectiveMass(settings) * sum;
        total += std::abs(density - settings.restDensity) / settings.restDensity;
    }
    return static_cast<float>(total / static_cast<double>(positions_.size()));
}

float SphFluid::meanCompression(const SphSettings& settings) const {
    if (positions_.empty()) return 0.0f;
    const float h = std::max(0.02f, settings.smoothingRadius);
    const float mass = effectiveMass(settings);
    double total = 0.0;
    for (std::size_t i = 0; i < positions_.size(); ++i) {
        float sum = poly6(0.0f, h);
        for (std::size_t j = 0; j < positions_.size(); ++j) {
            if (i == j) continue;
            const Vec3 r = subv(positions_[i], positions_[j]);
            const float r2 = dot3(r, r);
            if (r2 < h * h) sum += poly6(r2, h);
        }
        const float ratio = (mass * sum) / std::max(1.0f, settings.restDensity);
        total += static_cast<double>(std::max(0.0f, ratio - 1.0f));
    }
    return static_cast<float>(total / static_cast<double>(positions_.size()));
}

float SphFluid::maxSpeed() const {
    float worst = 0.0f;
    for (const Vec3& v : velocities_) worst = std::max(worst, len3(v));
    return worst;
}

bool SphFluid::finite() const {
    for (const Vec3& p : positions_) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
    }
    for (const Vec3& v : velocities_) {
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    }
    return true;
}

Vec3 SphFluid::centroid() const {
    if (positions_.empty()) return {};
    Vec3 sum{};
    for (const Vec3& p : positions_) sum = add(sum, p);
    return scale(sum, 1.0f / static_cast<float>(positions_.size()));
}

// ===========================================================================
// Vehicle
// ===========================================================================
VehicleDynamics::VehicleDynamics(VehicleSettings settings) : settings_(settings) {}

void VehicleDynamics::reset(Vec3 position, float yawRadians) {
    state_ = VehicleState{};
    state_.position = position;
    state_.yawRadians = yawRadians;
    for (float& compression : state_.wheelCompression) compression = settings_.rideHeight * 0.5f;
}

float VehicleDynamics::frontAxleLoadNewtons() const {
    const float weight = settings_.massKg * 9.81f;
    // Static split is 50/50 here; load transfer is applied on top in step().
    return weight * 0.5f;
}

float VehicleDynamics::rearAxleLoadNewtons() const { return frontAxleLoadNewtons(); }

void VehicleDynamics::step(float deltaSeconds, float throttle, float brake, float steer, float surfaceFriction) {
    const float dt = std::clamp(deltaSeconds, 1.0e-4f, 0.05f);
    const float grip = std::max(0.05f, settings_.tireGrip * std::max(0.05f, surfaceFriction));
    const float speed = state_.speedMps;
    const float sign = (std::abs(speed) < 0.05f) ? 0.0f : (speed > 0.0f ? 1.0f : -1.0f);

    const float engine = std::clamp(throttle, 0.0f, 1.0f) * settings_.engineForce;
    const float braking = std::clamp(brake, 0.0f, 1.0f) * settings_.brakeForce;
    const float drag = settings_.aerodynamicDrag * speed * std::abs(speed);
    const float rolling = settings_.rollingResistance * speed;
    float longitudinal = engine - braking * sign - drag - rolling;
    // Tyres cannot deliver more force than the friction circle allows.
    const float maxLongitudinal = grip * settings_.massKg * 9.81f;
    longitudinal = std::clamp(longitudinal, -maxLongitudinal, maxLongitudinal);

    const float acceleration = longitudinal / settings_.massKg;
    state_.speedMps = speed + acceleration * dt;
    if (brake > 0.0f && std::abs(state_.speedMps) < 0.15f && throttle < 0.05f) state_.speedMps = 0.0f;

    // Steering authority shrinks with speed: full lock at a crawl, ~20% at highway speed.
    const float speedFactor = 1.0f / (1.0f + std::abs(state_.speedMps) * 0.06f);
    const float steerAngle = std::clamp(steer, -1.0f, 1.0f) * settings_.maxSteerRadians * speedFactor;
    const float yawRate = (settings_.wheelBase > 1.0e-3f)
                              ? state_.speedMps * std::tan(steerAngle) / settings_.wheelBase
                              : 0.0f;
    state_.yawRadians += yawRate * dt;

    // Bicycle model: the chassis follows its heading, so the car traces a real arc.
    const Vec3 forward{std::sin(state_.yawRadians), 0.0f, std::cos(state_.yawRadians)};
    state_.position = add(state_.position, scale(forward, state_.speedMps * dt));

    state_.lateralAcceleration = state_.speedMps * yawRate;
    const float rawSlip = std::atan2(state_.lateralAcceleration, 9.81f * grip);
    if (std::abs(rawSlip) > 0.35f) {
        // Beyond the grip limit the car understeers instead of pivoting on rails.
        state_.yawRadians -= yawRate * dt * 0.5f;
    }
    state_.slipAngleRadians = std::clamp(rawSlip, -0.35f, 0.35f);

    // Raycast suspension: compression follows the load transfer (brake dives the nose,
    // acceleration squats the rear).
    const float transfer = std::clamp(acceleration / 9.81f * 0.08f, -0.12f, 0.12f);
    const float staticCompression = settings_.rideHeight * 0.5f;
    state_.wheelCompression[0] = std::clamp(staticCompression - transfer, 0.02f, settings_.rideHeight);
    state_.wheelCompression[1] = state_.wheelCompression[0];
    state_.wheelCompression[2] = std::clamp(staticCompression + transfer, 0.02f, settings_.rideHeight);
    state_.wheelCompression[3] = state_.wheelCompression[2];
    state_.pitchRadians = (state_.wheelCompression[2] - state_.wheelCompression[0]) * 0.25f;
}

} // namespace sakura
