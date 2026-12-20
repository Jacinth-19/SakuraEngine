# SakuraScene development guidelines

## Current scope

The initial scene module provides EnTT-backed entities, `Name` and `Transform` components, validated component access, entity views, and versioned JSON scene load/save. It does not yet provide prefabs, parent-child transform hierarchies, arbitrary component codecs, rendering components, physics, animation, or editor integration.

## Entity and component rules

- Use `Scene::create_entity` and `Scene::destroy_entity` for lifecycle operations. Invalid entities are rejected by component access instead of reaching EnTT assertions.
- Entity identifiers, including EnTT version bits, are preserved in scene JSON. Loading requires exact identifier preservation and rejects duplicates.
- `entities()` and JSON entity order are unspecified. Consumers must not rely on iteration order.
- `Scene` is not thread-safe. External synchronization is required if scenes are accessed concurrently.
- `view<Components...>()` exposes EnTT views for runtime systems. It does not bypass entity validation when components are accessed individually.

## JSON format

The root format is `sakura.scene`, version `1`. The root contains `format`, `version`, `name`, and `entities`. Each entity contains an integer `id` and may contain `name` and `transform` fields. A transform contains:

- `position`: three finite numbers `[x, y, z]`
- `rotation`: four finite numbers `[x, y, z, w]`
- `scale`: three finite numbers `[x, y, z]`

Unknown fields, unsupported versions, malformed transforms, negative IDs, duplicate IDs, and invalid identifiers are errors. Saves use a temporary file and rename; they do not provide cross-process locking or multi-file transactions.

Only `Name` and `Transform` currently have JSON codecs. If any other component type is present, `to_json` and `save` throw `SceneError` rather than silently dropping it. Removing the unsupported component makes the scene serializable again. Custom component codecs must be designed and tested before adding them to the format.

## Testing requirements

Test entity creation/destruction, component validation, JSON round trips (including recycled IDs), malformed input, unsupported components, and real file save/load/reload. Do not claim prefab, hierarchy, renderer, or editor support from this slice.
