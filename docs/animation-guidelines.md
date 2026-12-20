# SakuraAnimation development guidelines

## Current scope

`SakuraAnimation` implements keyframed `Transform` animation with real Scene integration. `AnimationClip` owns independent optional position, rotation, and scale tracks. `TransformAnimator` owns playback state for full EnTT entity identifiers and writes sampled values into actual `sakura::scene::Transform` components.

This is an initial transform-animation slice, not a claim of complete skeletal animation, animation graphs, retargeting, or visual editor support.

## Clip rules

- Clip names are non-empty and durations are finite and positive.
- Key times are finite, within `[0, duration]`, and strictly increasing.
- Position and scale keys contain finite GLM vectors.
- Rotation keys are finite, non-zero quaternions and are normalized when inserted.
- Tracks may be empty. Empty tracks return their default sample value through the clip API, while `TransformAnimator` leaves the corresponding Scene channel unchanged.
- Sampling clamps to the clip range. Vector tracks use linear interpolation. Quaternion tracks use normalized linear interpolation with shortest-path sign correction.

## Playback rules

- `play` replaces the player for an entity and starts at time zero.
- `set_time` scrubs within the clip. Scrubbing a non-looping clip back before its end resumes playback; scrubbing to the end leaves the final pose applied.
- `update(delta, scene)` validates the active batch before advancing it. Delta must be finite and non-negative.
- Looping clips wrap with `fmod`; non-looping clips stop at their final pose and remain applied.
- `update` returns the number of active players advanced in that call. Finished players are retained so their final pose can still be inspected or scrubbed.
- `apply` writes the current pose without advancing time. `remove` and `clear` discard playback state, not Scene components.

The animator requires every active target entity to exist and have a `Transform` component. It throws `AnimationError` for invalid entities, missing transforms, malformed clips, invalid scrub times, and invalid delta values. It does not silently create components or skip missing entities.

## Scene and identifier integration

Map `entt::to_integral(entity)` to `sakura::animation::EntityId`, preserving EnTT version bits. The animator does not own the Scene and does not serialize clips into the current `sakura.scene` format. Scene JSON and prefab asset serialization remain separate work.

The animator is not thread-safe. External synchronization is required for concurrent playback or Scene access.

## Validation and limitations

Tests execute interpolation, shortest-path quaternion sampling, malformed clip rejection, looping, non-looping completion, scrubbing/resume, optional-channel preservation, batch updates, missing-transform errors, and real Scene transform write-back. Normal and ASan/UBSan runs are required.

Not yet implemented: skeletal bones/skinning, animation clips from files, animation graphs/state machines, blending between multiple clips, retargeting, root motion, events/callback tracks, compression, and an animation editor. No hardware animation-performance claim is made.
