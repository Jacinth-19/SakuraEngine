// SakuraEngine -- v0.10.6: procedural meshes the engine can actually drive.
//
// The demo scene has been an assembly of spheres and capsules since v0.1. That was enough to prove
// skinning, outlines and the post stack, but it cannot show a silhouette that reads as a product:
// a car has a waistline, haunches, a greenhouse and wheels that sit in arches, and every one of
// those is a decision about geometry rather than a texture.
//
// `makeSportsCar()` is a lofted body: a profile of cross-sections swept along the length, capped at
// both ends, with the cabin, wheels, wing, splitter and lamps appended as their own closed shells.
// The result is watertight (every edge shared by exactly two triangles), unit-normal, and painted
// through vertex colour, which is what both the software renderer's prop toon material and the
// Vulkan material path read.

#pragma once

#include <cstdint>

#include "sakura/core/Scene.hpp"

namespace sakura::renderer {

struct SportsCarSpec {
    Vec3 origin{0.0f, 0.0f, 0.0f};   // rear-axle centre, on the ground plane
    float yawDegrees = 0.0f;
    Vec3 paintColour{0.74f, 0.10f, 0.16f};    // crimson enamel
    Vec3 accentColour{0.96f, 0.73f, 0.23f};   // gold rims and calipers
    Vec3 glassColour{0.055f, 0.075f, 0.115f};
    bool withWheels = true;
};

struct SportsCarParts {
    MeshData mesh;
    // Rear-axle-centre coordinates of the four wheels, in the order FL, FR, RL, RR.
    Vec3 wheelCentres[4]{};
    float wheelRadius = 0.34f;
    float wheelbase = 2.65f;
    float track = 1.62f;
    float length = 4.40f;
    float width = 1.95f;
    float height = 1.20f;
    std::uint32_t wheelTriangleCount = 0;
    std::uint32_t bodyTriangleCount = 0;
};

SportsCarSpec makeSportsCarSpec() noexcept;
SportsCarParts makeSportsCar(const SportsCarSpec& spec);

// Rotates (yaw about +Y) and translates a mesh in place, normals included. The car is built in local
// space, so placing it is the caller's decision.
MeshData transformMesh(const MeshData& mesh, float yawDegrees, Vec3 translation);

} // namespace sakura::renderer
