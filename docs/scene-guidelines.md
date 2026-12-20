# SakuraScene development guidelines

## Current scope

The scene module provides EnTT-backed entities, `Name`, `Transform`, and `Parent` components, validated component access, entity views, versioned JSON scene load/save, parent-child hierarchies, and in-memory prefabs. Prefabs support deep component copying, nested instantiation, cycle detection, and rollback on failed instantiation. Prefab asset files, arbitrary component codecs, rendering components, animation components, and editor integration are not yet implemented.

## Entity, hierarchy, and component rules

- Use `Scene::create_entity` and `Scene::destroy_entity` for lifecycle operations. Invalid entities are rejected by component access instead of reaching EnTT assertions.
- Entity identifiers, including EnTT version bits, are preserved in scene JSON. Loading requires exact identifier preservation and rejects duplicates.
- `Scene::set_parent` rejects cycles. Children have deterministic ordering, and destroying a parent detaches its direct children without silently destroying them.
- `entities()`, child order from arbitrary callers, and JSON entity order must not be treated as a persistence ordering contract beyond the APIs that explicitly guarantee it.
- `Scene` is not thread-safe. External synchronization is required if scenes are accessed concurrently.
- `view<Components...>()` exposes EnTT views for runtime systems. It does not bypass entity validation when components are accessed individually.

## JSON format

The root format is `sakura.scene`, version `1`. The root contains `format`, `version`, `name`, and `entities`. Each entity contains an integer `id` and may contain `name`, `transform`, and `parent` fields. A transform contains:

- `position`: three finite numbers `[x, y, z]`
- `rotation`: four finite numbers `[x, y, z, w]`
- `scale`: three finite numbers `[x, y, z]`

A `parent` value is an entity identifier and may refer to an entity that appears later in the JSON array; loading resolves parent references in a second pass. Unknown fields, unsupported versions, malformed transforms, negative IDs, duplicate IDs, invalid identifiers, and invalid parent references are errors.

Only `Name`, `Transform`, and `Parent` currently have JSON codecs. If any other component type is present, `to_json` and `save` throw `SceneError` rather than silently dropping it. Removing the unsupported component makes the scene serializable again. Custom component codecs must be designed and tested before adding them to the format.

Saves use a temporary file and rename; they do not provide cross-process locking or multi-file transactions. In-memory `Prefab` and `PrefabLibrary` objects are not serialized by the scene format yet.

## Testing requirements

Tests cover entity creation/destruction, component validation, JSON round trips (including recycled IDs), malformed input, unsupported components, hierarchy cycles/detachment, nested prefab instantiation, prefab failure rollback, and real file save/load/reload. Renderer, editor, prefab asset serialization, and physics integration require their own tests; physics has a separate explicit scene bridge test.
