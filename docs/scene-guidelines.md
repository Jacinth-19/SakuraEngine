# SakuraScene development guidelines

## Current scope

The scene module provides EnTT-backed entities, `Name`, `Transform`, `Parent`,
declarative `AudioSource`/`AudioListener` components, in-memory mesh/material/
camera components, validated component access, entity views, versioned JSON
scene load/save, parent-child hierarchies, and in-memory prefabs. Prefabs support
deep component copying (including audio and render components), nested
instantiation, cycle detection, and rollback on failed instantiation. Prefab
asset files, asset GUID references, Scene-owned animation components, skeletal
JSON/prefab codecs, and editor integration are not yet implemented. Runtime audio binding is provided separately by
`SakuraAudioScene`; rendering is provided separately by `SakuraRendererScene`.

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
`material`, and `camera` fields. New optional fields are backward-compatible
with version `1` files that do not contain them.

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
`camera` contains finite `field_of_view_y` in `(0, pi)`, non-negative
`aspect_ratio` (zero means automatic), positive `near_plane`, a larger
`far_plane`, and an `active` boolean.

All current component types—`Name`, `Transform`, `Parent`, `AudioSource`,
`AudioListener`, `MeshComponent`, `MaterialComponent`, and `CameraComponent`—have
JSON codecs. If any other component type is present, `to_json` and `save` throw
`SceneError` rather than silently dropping it. Removing the unsupported component
makes the scene serializable again. In particular, the animation module's
`SkeletalMeshComponent` is intentionally unsupported by the current JSON and
prefab paths; the CPU renderer bridge does not change that boundary. Custom
component codecs must be designed and tested before adding them to the format.
Texture asset references and asset GUID resolution are not part of these codecs
yet.

Saves use a temporary file and rename; they do not provide cross-process locking
or multi-file transactions. In-memory `Prefab` and `PrefabLibrary` objects are
not serialized as prefab asset files by the scene format yet.

## Testing requirements

Tests cover entity creation/destruction, component validation, JSON round trips
(including audio, render components, and recycled IDs), malformed input,
unsupported components, hierarchy cycles/detachment, nested prefab instantiation
and deep component copying, prefab failure rollback, and real file save/load/
reload. Renderer, editor, prefab asset serialization, and physics integration
require their own tests; physics and audio have separate explicit scene bridge
tests.
