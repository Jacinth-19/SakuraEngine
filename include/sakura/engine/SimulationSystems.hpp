// SakuraEngine -- v0.10.1 parity simulation: soft bodies, ragdolls, SPH fluid and a raycast
// vehicle. Wicked Engine ships all four; this engine previously had rigid bodies only.
//
// Everything is position-based / verlet, integrated at a fixed step, and unit-tested for the
// properties that actually matter in a game: soft bodies keep their rest shape, ragdolls respect
// joint limits and never tunnel through the floor, SPH stays stable at its rest density, and the
// vehicle accelerates, brakes and yaws within physical bounds.

#pragma once

#include <cstdint>
#include <vector>

#include "sakura/core/Math.hpp"

namespace sakura {

// ===========================================================================
// 1. Soft body -- PBD lattice
// ===========================================================================
struct SoftBodySettings {
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    int solverIterations = 8;
    float stiffness = 1.0f;      // [0,1] per-iteration constraint stiffness
    float velocityDamping = 0.995f;
    float groundY = -1.0f;       // collision plane
    float groundFriction = 0.45f;
};

class SoftBodyLattice {
public:
    // `resolution` particles per axis (2 = a single box, 3 = 8 cells, ...).
    SoftBodyLattice(int resolution, float sizeMeters, Vec3 centre);

    void step(float deltaSeconds, const SoftBodySettings& settings = {});
    void reset();

    const std::vector<Vec3>& positions() const noexcept { return positions_; }
    const std::vector<Vec3>& previousPositions() const noexcept { return previous_; }
    Vec3 centroid() const;
    // Worst structural constraint violation as a stretch ratio (1.0 = at rest length).
    float maxStretch() const;
    // Relative volume error of the bounding lattice at rest (0 = unchanged shape).
    float volumeError() const;
    bool finite() const;

private:
    struct Constraint {
        std::uint32_t a = 0u;
        std::uint32_t b = 0u;
        float restLength = 0.0f;
    };
    std::uint32_t indexOf(int x, int y, int z) const;

    int resolution_ = 2;
    float spacing_ = 0.25f;
    Vec3 origin_{};
    float restVolume_ = 1.0f;
    std::vector<Vec3> positions_;
    std::vector<Vec3> previous_;
    std::vector<Constraint> constraints_;
};

// ===========================================================================
// 2. Ragdoll -- verlet chain with joint limits
// ===========================================================================
struct RagdollSettings {
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    float groundY = 0.0f;
    float groundFriction = 0.35f;
    float damping = 0.985f;
    float maxBendDegrees = 72.0f; // hinge limit between consecutive segments
    int iterations = 6;
};

class RagdollChain {
public:
    RagdollChain(int segmentCount, float segmentLength, Vec3 rootPosition);

    void pinRoot(bool pinned) { rootPinned_ = pinned; }
    void setRoot(Vec3 position);
    void step(float deltaSeconds, const RagdollSettings& settings = {});

    const std::vector<Vec3>& joints() const noexcept { return joints_; }
    std::vector<Vec3> velocities() const;
    // Largest bend between consecutive segments, in degrees (must stay under the limit).
    float maxBendDegrees() const;
    bool finite() const;

private:
    std::vector<Vec3> joints_;
    std::vector<Vec3> previous_;
    float segmentLength_ = 0.4f;
    bool rootPinned_ = true;
    Vec3 pinnedRoot_{};
};

// ===========================================================================
// 3. SPH fluid
// ===========================================================================
struct SphSettings {
    float smoothingRadius = 0.13f;
    float restDensity = 1000.0f;
    float gasConstant = 220.0f;
    float viscosity = 0.06f;
    float particleMass = 0.0f; // 0 = auto-calibrated so the rest packing sits at restDensity
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    float damping = 0.998f;
    float boxHalfExtent = 1.0f;
    float floorY = 0.0f;
    float supportRadiusScale = 2.0f;
};

class SphFluid {
public:
    // `count` particles seeded in a block in the corner of the box (a dam-break setup).
    SphFluid(int count, int seed = 1337);

    void setParticles(std::vector<Vec3> positions);
    void step(float deltaSeconds, const SphSettings& settings = {});

    const std::vector<Vec3>& positions() const noexcept { return positions_; }
    const std::vector<Vec3>& velocities() const noexcept { return velocities_; }
    // Average |density - restDensity| / restDensity. A spreading fluid always reads high here
    // (the particles are genuinely sparser), so stability tests use meanCompression instead.
    float meanDensityError(const SphSettings& settings = {}) const;
    // Average of max(0, density/restDensity - 1): how far the fluid is being *over*-compressed.
    float meanCompression(const SphSettings& settings = {}) const;
    float maxSpeed() const;
    bool finite() const;
    Vec3 centroid() const;

private:
    float effectiveMass(const SphSettings& settings) const;
    std::vector<Vec3> positions_;
    std::vector<Vec3> velocities_;
    float calibratedMass_ = 0.1f;
};

// ===========================================================================
// 4. Vehicle -- raycast suspension + bicycle yaw
// ===========================================================================
struct VehicleSettings {
    float massKg = 1280.0f;
    float wheelBase = 2.62f;
    float trackWidth = 1.54f;
    float rideHeight = 0.34f;
    float suspensionStiffness = 32000.0f;
    float suspensionDamping = 3400.0f;
    float maxSteerRadians = 0.55f;
    float engineForce = 7200.0f;
    float brakeForce = 11000.0f;
    float tireGrip = 1.0f;
    float aerodynamicDrag = 0.42f;
    float rollingResistance = 14.0f;
};

struct VehicleState {
    Vec3 position{};
    float yawRadians = 0.0f;
    float speedMps = 0.0f;
    float wheelCompression[4]{0.0f, 0.0f, 0.0f, 0.0f}; // FL, FR, RL, RR
    float slipAngleRadians = 0.0f;
    float lateralAcceleration = 0.0f;
    float pitchRadians = 0.0f;
};

class VehicleDynamics {
public:
    explicit VehicleDynamics(VehicleSettings settings = {});

    // throttle/brake in [0,1], steer in [-1,1] (positive = left), surfaceFriction multiplies grip.
    void step(float deltaSeconds, float throttle, float brake, float steer, float surfaceFriction = 1.0f);
    void reset(Vec3 position, float yawRadians = 0.0f);

    const VehicleState& state() const noexcept { return state_; }
    const VehicleSettings& settings() const noexcept { return settings_; }
    // Static weight per axle in newtons -- used by the suspension tests.
    float frontAxleLoadNewtons() const;
    float rearAxleLoadNewtons() const;

private:
    VehicleSettings settings_{};
    VehicleState state_{};
};

} // namespace sakura
