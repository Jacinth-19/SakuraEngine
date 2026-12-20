# SakuraScene development guidelines

## Current scope

The scene module provides EnTT-backed entities, `Name`, `Transform`, `Parent`, and declarative `AudioSource`/`AudioListener` components, validated component access, entity views, versioned JSON scene load/save, parent-child hierarchies, and in-memory prefabs. Prefabs support deep component copying (including audio components), nested instantiation, cycle detection, and rollback on failed instantiation. Prefab asset files, arbitrary component codecs, rendering components, animation components, and editor integration are not yet implemented. Runtime audio binding is provided separately by `SakuraAudioScene`.

## Entity, hierarchy, and component rules

- Use `Scene::create_entity` and `Scene::destroy_entity` for lifecycle operations. Invalid entities are rejected by component access instead of reaching EnTT assertions.
- Entity identifiers, including EnTT version bits, are preserved in scene JSON. Loading requires exact identifier preservation and rejects duplicates.
- `Scene::set_parent` rejects cycles. Children have deterministic ordering, and destroying a parent detaches its direct children without silently destroying them.
- `entities()`, child order from arbitrary callers, and JSON entity order must not be treated as a persistence ordering contract beyond the APIs that explicitly guarantee it.
- `Scene` is not thread-safe. External synchronization is required if scenes are accessed concurrently.
- `view<Components...>()` exposes EnTT views for runtime systems. It does not bypass entity validation when components are accessed individually.

## JSON format

The root format is `sakura.scene`, version `1`. The root contains `format`, `version`, `name`, and `entities`. Each entity contains an integer `id` and may contain `name`, `transform`, `parent`, `audio_source`, and `audio_listener` fields. A transform contains:

- `position`: three finite numbers `[x, y, z]`
- `rotation`: four finite numbers `[x, y, z, w]`
- `scale`: three finite numbers `[x, y, z]`

A `parent` value is an entity identifier and may refer to an entity that appears later in the JSON array; loading resolves parent references in a second pass. Unknown fields, unsupported versions, malformed transforms, negative IDs, duplicate IDs, invalid identifiers, and invalid parent references are errors.

`audio_source` is an object with `clip_path` (string), `looping` and `playing` (booleans), `volume` (finite number in `[0, 1]`), `reference_distance` (finite positive number), `max_distance` (finite number at least `reference_distance`), and `rolloff` (finite non-negative number). `audio_listener` is an object with an `active` boolean. These fields are optional and backward-compatible with version `1` scenes. They contain declarative data only: runtime `AudioStream` objects, mixer source IDs, and playback clocks are not serialized. Clip paths remain strings until an asset resolver assigns GUIDs.

`Name`, `Transform`, `Parent`, `AudioSource`, and `AudioListener` currently have JSON codecs. If any other component type is present, `to_json` and `save` throw `SceneError` rather than silently dropping it. Removing the unsupported component makes the scene serializable again. Custom component codecs must be designed and tested before adding them to the format.

Saves use a temporary file and rename; they do not provide cross-process locking or multi-file transactions. In-memory `Prefab` and `PrefabLibrary` objects are not serialized by the scene format yet.

## Testing requirements

Tests cover entity creation/destruction, component validation, JSON round trips (including audio components and recycled IDs), malformed input, unsupported components, hierarchy cycles/detachment, nested prefab instantiation and audio-component copying, prefab failure rollback, and real file save/load/reload. Renderer, editor, prefab asset serialization, and physics integration require their own tests; physics and audio have separate explicit scene bridge tests.
