# SakuraPhysics development guidelines

## Current scope

`SakuraPhysics` is a real Jolt Physics `v5.7.0` backed module, not a mock or a wrapper around placeholder state. `sakura::physics::World` owns an independent Jolt `PhysicsSystem`. The public header exposes GLM math and opaque IDs; Jolt headers and types remain private to the implementation.

Implemented body features:

- static, dynamic, and kinematic motion types
- box, sphere, and capsule shapes with validated dimensions
- position/rotation transforms and linear velocity
- configurable mass for non-static bodies, friction, restitution, and sensor flags
- 32-bit collision group/mask values mapped to Jolt's 64-bit object-layer representation
- fixed-step simulation with a preserved fractional-time accumulator
- force and impulse application to dynamic bodies
- body/entity lookup, removal, and explicit stale-handle errors
- nearest-hit raycasts with body/entity mapping, hit position, fraction, and distance

## Units and API conventions

Positions, dimensions, velocities, forces, and impulses use metre/second-based engine units. Box `half_extents` are half sizes, not full sizes. Capsule `half_height` is the half height of the cylindrical section; the total capsule height is `2 * (half_height + radius)`.

A `Ray::direction` is a displacement vector, not a normalized direction. Its length is the maximum ray distance. For example, a direction of `(0, 0, -10)` casts at most ten metres. A zero-length or non-finite ray is rejected.

Entity ID `0` is valid. `sakura::physics::invalid_entity` is the maximum `EntityId` value, while `invalid_body` is zero. Applications integrating EnTT should map the full `entt::to_integral(entity)` value, including version bits, rather than only the entity index.

## Lifetime and threading

Jolt allocator, factory, type registration, temporary allocator, and job-system initialization are reference counted across worlds. Each world still owns its own bodies and simulation. Destroying a world destroys its Jolt bodies before the physics system and runtime are released.

The initial implementation uses Jolt's single-threaded job system. A `World` is not thread-safe. Do not add, remove, step, query, or mutate a world concurrently without external synchronization. Moved-from worlds should only be destroyed or assigned to; use the destination world for further operations.

`step(delta_seconds)` accumulates time and runs 1/60-second updates. `step_fixed(steps)` runs an exact number of fixed updates and is useful for deterministic tests. Zero delta is a no-op; negative or non-finite delta is rejected.

## Scene integration

The physics module deliberately does not own a `Scene`. An integration consumer maps a full scene entity ID to `BodyDescription::entity`, creates a body from the scene `Transform`, steps the world, and copies the resulting transform back to the scene component. When the scene entity is destroyed, the consumer calls `World::remove_entity` with the same mapped ID. `tests/integration/physics_scene_integration_tests.cpp` executes this bridge.

Automatic transform synchronization, scene component codecs for physics bodies, and prefab-aware body creation are not implemented yet.

## Validation and known limitations

Tests execute real Jolt simulation for gravity, fixed stepping, collision response, collision masks, raycasts, shapes, forces/impulses, lifecycle validation, multiple worlds, concurrent independent-world lifetimes, and scene integration. Normal and ASan/UBSan runs are required before claiming changes.

Not yet implemented: constraints/joints, character controllers, contact/trigger event callbacks, mesh/height-field/terrain colliders, physics serialization, broad-phase optimization policy, multithreaded job system, deterministic cross-platform simulation guarantees, and automatic scene/prefab synchronization. Sensors are represented in body settings, but trigger event delivery is not yet exposed.

The current raycast returns the nearest hit and does not yet expose a surface-normal/filter-options API. No hardware-specific physics performance claim is made.
