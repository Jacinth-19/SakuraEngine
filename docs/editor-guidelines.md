# Editor foundation guidelines

## Current scope

`SakuraEditor` provides a headless `EditorController` data/command foundation.
It edits a caller-owned `SakuraScene` directly; it does not maintain a parallel
editor scene. The controller supports selection, names, transforms, parent
relationships, mesh visibility, materials, cameras, undo/redo, viewport/grid
settings, and saving through the existing Scene and Configuration formats.
A separate `AnimationEditor` provides headless, undoable in-memory Transform
clip authoring and real Scene pose previews; see
[animation-editor-guidelines.md](animation-editor-guidelines.md).

This is **not yet a visual editor**. Dear ImGui docking, a windowed scene
viewport, gizmos, an asset browser, editor-specific scene serialization, and
persistent editor layouts are not implemented. No editor screenshot or editor
integration with a running application is claimed. The controller also does not
create or destroy entities; those operations remain available through `Scene`
until editor commands for them are added.

## Ownership and thread safety

- `EditorController` borrows its `Scene`; the Scene must outlive the controller.
  Destroying the controller does not destroy or reset the Scene, and scene edits
  made through the controller remain in the Scene.
- The controller and Scene are not thread-safe. External Scene mutation is not
  observed by history. Call `clear_history()` after external structural changes
  or before using undo/redo after an entity has been destroyed/recycled.
- Commands store full versioned EnTT identifiers. A stale identifier is rejected
  by Scene validation instead of editing a recycled entity with the same index.
- Undo/redo only contains controller-originated edits. Selection and settings
  are not scene-history entries.

## Commands and errors

Transform, material, camera, and mesh edits require the corresponding component
to exist. Renaming an entity adds a `Name` component if needed, and undo removes
that component when the entity had no name before the edit. Reparenting uses
`Scene::set_parent`, including cycle prevention and safe detachment to the null
entity. Invalid transforms, colors, cameras, viewport dimensions, and grid sizes
are rejected before a command is committed.

A failed command is removed from the undo stack and best-effort reverted. Undo
and redo return `false` when their respective stack is empty. Scene validation
errors are surfaced as `EditorError` with command context. History is not a
database transaction and does not provide cross-process locking.

## Settings and scene files

Settings use the existing `core::Configuration` JSON object under `/editor`, with
`viewport_width`, `viewport_height`, `grid_enabled`, and `grid_size`. Defaults
are 1280x720, grid enabled, and grid size 1. `save_settings()` uses the
Configuration temporary-file/rename path. `save_scene()` uses the versioned
Scene JSON format, including current audio and render component codecs. Unknown
component types still fail explicitly rather than being silently lost. Texture
asset GUIDs and prefab asset files are not yet serialized.

## Validation

The editor unit tests execute real Scene component and hierarchy mutations,
undo/redo, selection, invalid-input rejection, settings save/load, scene save/
load (including render components), and controller lifetime behavior. The
separate animation-editor tests cover clip/keyframe commands, history, preview,
and runtime interoperability. They do not test ImGui widgets, docking, input
focus, a native window, visual timelines, or hardware rendering. See
`TESTING.md` for the executed test inventory.
