# Headless animation editor guidelines

## Current scope

`SakuraEditor::AnimationEditor` provides in-memory authoring for the existing
`animation::AnimationClip` Transform-clip type. It supports clip creation,
rename, removal, duration and looping changes, replacement of position,
rotation, and scale tracks, and ordered add/update/remove keyframe commands.
Every library edit is undoable/redoable. `clip_names()` returns sorted names for
deterministic presentation, and `clip(name)` exposes a const runtime clip that
can be copied into `TransformAnimator`.

`apply_preview(target, entity, name, time)` evaluates the selected clip at a
specific time through the real `TransformAnimator` and writes the entity's real
`scene::Transform`. It retains no animator or playback state and creates no
history entry. This is a headless data/command editor, **not** a visual ImGui
timeline, animation graph editor, asset browser, clip-file importer, or skeletal
clip authoring tool.

## Ownership and history

- The editor owns its clip library and history snapshots. It does not own or
  serialize a Scene, clip asset, GUID, prefab, or renderer resource.
- The editor and its library are not thread-safe. External mutation of a clip is
  not possible through the const accessor; copy a clip for independent runtime
  use. References returned by `clip()` must not be retained across library edits.
- Undo/redo contains only `AnimationEditor` library commands. Scene preview
  writes are not history entries, and external Scene changes are not observed by
  this editor's history.
- A failed edit is not committed. Duration changes that would put an existing
  key outside the clip, duplicate key times, invalid values/times/indices, and
  duplicate clip names are rejected without changing the library or history.

## Keyframe rules

The underlying `AnimationClip` rules apply: clip names are non-empty, durations
are finite and positive, key times are finite and within `[0, duration]`, and
track times are strictly increasing. Position and scale values must be finite;
rotation quaternions must be finite and non-zero and are normalized on insertion.
Empty track key lists remove that track. Key insertion sorts by time and rejects
duplicate times. Updating a key may move it to another valid time; it is reinserted
in sorted order. Removing the last key leaves an empty optional track.

## Preview and runtime integration

Preview uses full versioned EnTT identifiers through the existing animator. The
target entity must be valid and have a `Transform`; invalid entities, missing
transforms, unknown clips, and invalid preview times throw
`AnimationEditorError`. Optional tracks preserve unspecified Scene channels.
The edited clip can also be copied directly into `TransformAnimator` for normal
looping, scrubbing, completion, and Scene write-back. No clip serialization,
automatic retargeting, root motion, skeletal editing, visual editing, or hardware
animation-performance claim is made.

## Validation

The `animation_editor_unit` test executes real library mutations, all three
track types, ordered insertion and reordering, duplicate/invalid input rejection,
rollback, duration/looping changes, rename/remove history, undo/redo branching,
real Scene preview values, optional-channel preservation, direct animator
interoperability, and stale/recycled entity rejection. Normal and ASan/UBSan runs
are required. See `TESTING.md` for the executed inventory.
