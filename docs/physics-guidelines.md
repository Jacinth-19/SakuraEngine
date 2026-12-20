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
- added, persisted, and removed contact events for solid and sensor body pairs,
  including full body/entity IDs, per-side sensor flags, and contact geometry
- fixed constraints that preserve the current relative pose and point constraints
  that keep explicit world-space attachment points coincident

## Units and API conventions

Positions, dimensions, velocities, forces, and impulses use metre/second-based engine units. Box `half_extents` are half sizes, not full sizes. Capsule `half_height` is the half height of the cylindrical section; the total capsule height is `2 * (half_height + radius)`.

A `Ray::direction` is a displacement vector, not a normalized direction. Its length is the maximum ray distance. For example, a direction of `(0, 0, -10)` casts at most ten metres. A zero-length or non-finite ray is rejected.

Entity ID `0` is valid. `sakura::physics::invalid_entity` is the maximum `EntityId` value, while `invalid_body` is zero. Applications integrating EnTT should map the full `entt::to_integral(entity)` value, including version bits, rather than only the entity index.

## Lifetime and threading

Jolt allocator, factory, type registration, temporary allocator, and job-system initialization are reference counted across worlds. Each world still owns its own bodies and simulation. Destroying a world removes its Jolt constraints and bodies before the physics system and runtime are released. Removing a body also removes every constraint attached to it; constraint IDs are not reused.

The initial implementation uses Jolt's single-threaded job system. A `World` is not thread-safe. Do not add, remove, step, query, or mutate a world concurrently without external synchronization. Moved-from worlds should only be destroyed or assigned to; use the destination world for further operations.

`step(delta_seconds)` accumulates time and runs 1/60-second updates. `step_fixed(steps)` runs an exact number of fixed updates and is useful for deterministic tests. Zero delta is a no-op; negative or non-finite delta is rejected. Fixed-step time is consumed before contact callbacks run, so a callback exception cannot request the same interval twice.

## Constraints

`add_fixed_constraint(body1, body2)` welds the bodies' current relative position
and orientation. `add_point_constraint` accepts either one shared world-space
point or separate `point1`/`point2` world-space attachment points and keeps those
points coincident. Both return an opaque `ConstraintId`; `constraint_count`,
`contains_constraint`, `remove_constraint`, `set_constraint_enabled`, and
`constraint_enabled` manage the real Jolt constraint. At least one connected body
must be dynamic, body IDs must differ and exist, and point values must be finite.
Pairs without a dynamic body are rejected because Jolt has no dynamic body to
solve for.

Constraints do not automatically disable collisions between their bodies; set
collision masks explicitly when that is required. Fixed constraints do not expose
custom axes, and point constraints do not expose motors, limits, or breakage.
Hinge, slider, gear, pulley, and other joint types remain separate work. Constraint
creation validates before insertion and removes the Jolt constraint if world
record insertion fails. Body/world destruction performs the corresponding cleanup.

## Versioned world snapshots

`World::snapshot()` returns a portable `WorldState` containing gravity, the
fractional fixed-step accumulator, body settings, current transforms, linear and
angular velocities, and fixed/point constraint state. Bodies and constraints
refer to stable `EntityId` values rather than runtime `BodyId`/`ConstraintId`
values. Point anchors are captured as current world-space positions and are
reconstructed against the saved body transforms. `World::to_json()` writes a
version 1 `sakura.physics` JSON document; `World::from_json()` validates and
restores it. `World::restore()` builds a replacement world before swapping it in,
so invalid input leaves the original world unchanged and preserves its contact
handler while clearing transient event queues.

The codec does not serialize contact queues, solver warm-start impulses, asset
paths, or Scene components. Scene physics components and an explicit Scene
bridge are separate integration work; this snapshot API is not an automatic
Scene synchronization system or a physics asset pipeline.

## Contact and sensor events

`World::set_contact_event_handler` registers one `ContactEventHandler` per world;
passing an empty handler disables delivery. Jolt's contact listener queues
`ContactEvent` values during collision detection, and the handler is invoked
after the simulation update on the calling thread, not while Jolt bodies are
locked. Events with no registered handler are discarded. Events are manifold
notifications, so a body pair can produce more than one event in an update.

`ContactEventType` distinguishes `Added`, `Persisted`, and `Removed`. `body1` and
`body2` preserve Jolt's manifold ordering, while `entity1` and `entity2` contain
the original full entity IDs. `sensor1` and `sensor2` identify each side;
`involves_sensor()` reports whether either side is a sensor. Position, normal,
and penetration depth come from the manifold when contact points are available.
Removed events reuse the last cached manifold values because Jolt's removal
callback does not provide a new manifold. A removal can therefore be delivered
on a later update after `remove_body`; the cache preserves the old IDs. World
destruction does not emit callbacks.

Callbacks must not mutate or recursively step the same world. Physics mutations
and recursive stepping are rejected with `PhysicsError`; defer such commands
until the handler returns. If a handler throws, all queued events are attempted,
then the first exception is rethrown. Contact filtering still follows collision
masks and object layers. Sensors produce events without solid collision response;
this is not a gameplay trigger/asset system or a serialized event format.

## Scene integration

The physics module deliberately does not own a `Scene`. An integration consumer maps a full scene entity ID to `BodyDescription::entity`, creates a body from the scene `Transform`, steps the world, and copies the resulting transform back to the scene component. When the scene entity is destroyed, the consumer calls `World::remove_entity` with the same mapped ID. `tests/integration/physics_scene_integration_tests.cpp` executes this bridge.

Automatic transform synchronization, scene component codecs for physics bodies, and prefab-aware body creation are not implemented yet.

## Validation and known limitations

Tests execute real Jolt simulation for gravity, fixed stepping, collision response, collision masks, raycasts, shapes, forces/impulses, fixed-pose and point-anchor constraints, enable/disable and removal, invalid constraint/body/point validation, automatic body-removal cleanup, versioned JSON snapshot round trips after simulation, angular/linear velocity and current point-anchor preservation, subsequent-motion comparisons, malformed input and transactional restore, lifecycle validation, solid and sensor contact events, persisted/removed delivery, body-removal cache handling, collision-mask event filtering, callback exceptions, reentrant/mutation rejection, multiple worlds, concurrent independent-world lifetimes, and scene integration. Normal and ASan/UBSan runs are required before claiming changes.

Not yet implemented: hinge/slider/gear/pulley and other advanced joint types, motors/limits/breakable constraints, character controllers, mesh/height-field/terrain colliders, Scene physics component codecs and automatic Scene/prefab synchronization, broad-phase optimization policy, multithreaded job system, and deterministic cross-platform simulation guarantees. Contact events do not expose contact impulses, subshape IDs, custom validation filters, or persistent event queues.

The current raycast returns the nearest hit and does not yet expose a surface-normal/filter-options API. No hardware-specific physics performance claim is made.
