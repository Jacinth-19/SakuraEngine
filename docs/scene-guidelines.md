# SakuraScene development guidelines

## Current scope

The scene module provides EnTT-backed entities, `Name`, `Transform`, `Parent`,
declarative `AudioSource`/`AudioListener` components, in-memory mesh/material/
camera/light and declarative physics components, validated component access,
entity views, versioned JSON scene load/save, parent-child hierarchies, and in-memory
prefabs. Prefabs support deep component copying (including audio, render, light,
and physics components), nested instantiation, cycle detection, and rollback on
failed instantiation. Prefab asset files, asset GUID references, Scene-owned
animation components, skeletal JSON/prefab codecs, and editor integration are
not yet implemented. Runtime audio binding is provided separately by
`SakuraAudioScene`; rendering is provided separately by `SakuraRendererScene`;
physics binding is provided separately by `SakuraPhysicsScene`.

## Entity, hierarchy, and component rules

- Use `Scene::create_entity` and `Scene::destroy_entity` for lifecycle operations.
  Invalid entities are rejected by component access instead of reaching EnTT
  assertions.
- Entity identifiers, including EnTT version bits, are preserved in scene JSON.
  Loading requires exact identifier preservation and rejects duplicates.
- `Scene::set_parent` rejects cycles. Children have deterministic ordering, and
  destroying a parent detaches its direct children without silently destroying
  them.
- `entities()`, child order from arbitrary callers, and JSON entity order must
  not be treated as a persistence ordering contract beyond the APIs that
  explicitly guarantee it.
- `Scene` is not thread-safe. External synchronization is required if scenes are
  accessed concurrently.
- `view<Components...>()` exposes EnTT views for runtime systems. It does not
  bypass entity validation when components are accessed individually.

## JSON format

The root format is `sakura.scene`, version `1`. The root contains `format`,
`version`, `name`, and `entities`. Each entity contains an integer `id` and may
contain `name`, `transform`, `parent`, `audio_source`, `audio_listener`, `mesh`,
`material`, `camera`, `light`, `rigid_body`, and `physics_constraint` fields.
New optional fields are backward-compatible with version `1` files that do not
contain them.

A `transform` contains:

- `position`: three finite numbers `[x, y, z]`
- `rotation`: four finite numbers `[x, y, z, w]`
- `scale`: three finite numbers `[x, y, z]`

A `parent` value is an entity identifier and may refer to an entity that appears
later in the JSON array; loading resolves parent references in a second pass.
Unknown fields, unsupported versions, malformed transforms, negative IDs,
duplicate IDs, invalid identifiers, and invalid parent references are errors.

`audio_source` is an object with `clip_path` (string), `looping` and `playing`
(booleans), `volume` (finite number in `[0, 1]`), `reference_distance` (finite
positive number), `max_distance` (finite number at least `reference_distance`),
and `rolloff` (finite non-negative number). `audio_listener` is an object with an
`active` boolean. These fields contain declarative data only: runtime
`AudioStream` objects, mixer source IDs, and playback clocks are not serialized.
Clip paths remain strings until an asset resolver assigns GUIDs.

`mesh` contains `vertices` (an array of objects with finite `position`, `normal`,
and `uv` arrays), `indices` (non-negative integer triangle indices within the
vertex array), and `visible` (boolean). The index count must be non-empty and
divisible by three. `material` contains finite `base_color` `[r,g,b,a]` with
non-negative RGB and alpha in `[0,1]`, non-negative `emissive` `[r,g,b]`,
`roughness` and `metallic` in `[0,1]`, and `double_sided`/`unlit` booleans.
The optional `toon` object contains `enabled`, `ramp` (`two_step`, `three_step`,
or `four_step`), non-negative `shadow_color`/`highlight_color` multipliers,
non-negative `specular_strength` and `specular_color`, non-negative `rim_strength`
and `rim_color`, and positive `rim_power`. When present, all toon fields are
required and unknown fields are rejected; older version-1 material objects without
`toon` use the default disabled style. `unlit` bypasses toon lighting.

The optional entity `advanced_material` object enables the native advanced
material response when present. It requires `model` (`standard`, `skin`, `hair`,
or `fabric`), `tangent`, `subsurface_strength`, `subsurface_color`,
`subsurface_radius`, `anisotropy`, `sheen_strength`, `sheen_color`,
`sheen_roughness`, `hair_specular_strength`, and `hair_specular_power`, with the
same finite/range validation as the renderer. Hair and fabric require a non-zero
tangent. The component is backend-independent declarative data, is included in
strict JSON round trips and deep-copy prefabs, and is omitted without changing
the original material path.

`camera` contains finite `field_of_view_y` in `(0, pi)`, non-negative
`aspect_ratio` (zero means automatic), positive `near_plane`, a larger
`far_plane`, and an `active` boolean.

`light` contains `type` (`directional` or `point`), finite world-space `direction`,
`position`, and non-negative `color` arrays, non-negative `intensity`, positive
`range`, and an `active` boolean. Directional lights use `direction` as the
direction toward the light; point lights use `position` and linear attenuation
over `range`. Light values are world-space declarative data and do not require a
`Transform`. Inactive lights are preserved in JSON/prefabs but ignored by the
renderer bridge. All light fields are required when the optional entity field is
present, and unknown fields are rejected.

A `rigid_body` object requires an entity `transform` and contains `shape`, `type`,
`linear_velocity`, `angular_velocity`, `mass`, `friction`, `restitution`, `sensor`,
`collision_group`, and `collision_mask`. `shape` contains `type` (`box`, `sphere`,
or `capsule`), finite `half_extents`, `radius`, and `half_height`; box half extents
and sphere/capsule radii must be positive, and capsule half height is non-negative.
`type` is `static`, `dynamic`, or `kinematic`. Velocities are finite three-element
arrays; dynamic/kinematic mass is finite and positive, friction and restitution are
finite and non-negative, and static bodies have zero linear and angular velocity.
`sensor` is a boolean and collision group/mask are unsigned 32-bit integers.
Scene scale is declarative render/transform data and is not applied to collider
dimensions.

A `physics_constraint` object contains `type` (`fixed` or `point`), full Scene
entity identifiers `body1` and `body2`, and `enabled`. Both references must name
distinct existing `rigid_body` entities, and at least one connected body must be
dynamic. A point constraint also contains `shared_point` and finite `point1` and
`point2` world-space arrays. A fixed constraint welds the current relative pose
and ignores point fields. A constraint may be attached to a body entity or a
dedicated entity. Runtime Jolt body/constraint handles, contact queues, and solver
warm-start state are not serialized.

All current component types—`Name`, `Transform`, `Parent`, `AudioSource`,
`AudioListener`, `MeshComponent`, `MaterialComponent`, `AdvancedMaterialComponent`,
`CameraComponent`, `LightComponent`, `RigidBodyComponent`, and
`PhysicsConstraintComponent`—have
JSON codecs. If any other component type is present, `to_json` and `save` throw
`SceneError` rather
than silently dropping it. Removing the unsupported component
makes the scene serializable again. In particular, the animation module's
`SkeletalMeshComponent` is intentionally unsupported by the current JSON and
prefab paths; the CPU renderer bridge does not change that boundary. Custom
component codecs must be designed and tested before adding them to the format.
Texture asset references and asset GUID resolution are not part of these codecs
yet.

`sakura::physics::ScenePhysicsSync` (module `SakuraPhysicsScene`) is the explicit
runtime bridge for these components. Call `update(scene)` to reconcile Scene bodies/constraints with a
real `physics::World`, step that world separately, and call `write_back(scene)`
to copy simulated positions, rotations, and linear/angular velocities into the
Scene. The bridge preserves Transform scale and owns only its bindings. It does
not step the world automatically, provide a character controller, or serialize
solver state. Fixed constraints are reconstructed for explicit Scene pose edits;
point anchors remain explicit world-space configuration. See
`docs/physics-guidelines.md` for lifetime and validation rules.

Saves use a temporary file and rename; they do not provide cross-process locking
or multi-file transactions. In-memory `Prefab` and `PrefabLibrary` objects are
not serialized as prefab asset files by the scene format yet.

## Testing requirements

Tests cover entity creation/destruction, component validation, JSON round trips
(including audio, render components, and recycled IDs), malformed input,
unsupported components, hierarchy cycles/detachment, nested prefab instantiation
and deep component copying, prefab failure rollback, and real file save/load/
reload. Physics JSON/prefab reference remapping and the explicit physics bridge
are covered by `physics_scene_bridge_integration`; toon material and light JSON/
prefab copying, advanced-material JSON/prefab copying, and renderer forwarding are covered by the renderer tests. Renderer,
editor, prefab asset serialization, and audio have separate tests and explicit
bridge boundaries.
