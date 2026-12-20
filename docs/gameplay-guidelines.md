# Gameplay guidelines

## Current scope

`SakuraGameplay` currently provides `MovementSystem`, an input-driven movement
bridge for real Scene transforms. `MovementSettings` is owned by the system and
keyed by full versioned EnTT entity IDs; it is not a Scene component and is not
serialized by Scene JSON. The system does not own the Scene or Input objects.

The defaults use numeric GLFW-compatible W/S/A/D/E/Q key values for convenience,
but the public API uses `core::Key` values and has no GLFW dependency. Callers
can rebind every direction. World-space movement uses X/Z plane forward `-Z`,
right `+X`, and vertical Y. Local-space forward/strafe follows the Transform
yaw; looking straight up/down uses a stable world-forward fallback. Diagonal
direction is normalized so it does not increase speed. E/Q provide vertical
movement in the default bindings.

## Update contract

- `set()` validates and stores/replaces settings. `remove()`, `clear()`,
  `contains()`, and `size()` manage the external settings map.
- `update(delta_seconds, scene, input)` rejects negative or non-finite deltas and
  clamps large positive deltas to `max_delta_seconds` (default 0.1 seconds).
- Enabled entities require valid full entity IDs and Transform components.
  Disabled entities are ignored after entity validation. Speeds must be finite
  and non-negative; transforms and resulting positions must be finite.
- All ordered settings, entities, transforms, and pending positions are validated
  before any transform is written. A validation failure therefore does not
  partially move earlier entities in the same update.
- The return value is the number of entities whose positions changed, not the
  number of settings entries.
- The system is not thread-safe. External Scene destruction/recycling can make a
  stored ID stale; update reports an error instead of modifying the recycled
  entity. Clear or replace stale settings after structural Scene changes.

## Limitations

Movement is a simple transform controller, not a Jolt character controller. It
does not perform collision response, gravity, constraints, contact events,
animation blending, or automatic Scene synchronization. Physics world snapshots
and declarative Scene physics components are provided by the separate physics
and `SakuraPhysicsScene` modules; `MovementSystem` does not serialize or drive
them. Movement settings are runtime state rather than versioned Scene data. Lua
scripting, script components, reload lifecycle, and script-driven gameplay are
separate future milestones. No playable game or hardware input validation is
claimed; tests use the backend-independent `core::Input` API headlessly.

## Validation

The gameplay unit tests execute real Scene Transform writes using `core::Input`,
including normalized diagonal/vertical motion, local-space rotation, delta
clamping, disabled/removed settings, invalid input, stale/recycled IDs, missing
transforms, and batch rollback. See `TESTING.md` for the executed inventory.
