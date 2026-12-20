# SakuraAnimation development guidelines

## Current scope

`SakuraAnimation` implements keyframed `Transform` animation with real Scene integration. `AnimationClip` owns independent optional position, rotation, and scale tracks. `TransformAnimator` owns playback state for full EnTT entity identifiers and writes sampled values into actual `sakura::scene::Transform` components.

It also provides a standalone CPU `SkeletalMesh` runtime in `sakura/animation/skinning.hpp` for bone hierarchies, inverse bind poses, weighted vertices, and transformed positions/normals. This is not a claim of complete skeletal animation playback, animation graphs, retargeting, renderer integration, or visual editor support.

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

## CPU skeletal skinning

`SkeletalMesh` owns a bone array and original weighted vertices. Each `Bone` has a parent index and bind-local affine matrix; parents must precede children and `-1` denotes a root. The constructor validates the hierarchy, computes bind-world and inverse-bind matrices, and evaluates the bind pose. `set_pose` accepts one local affine matrix per bone and recomputes world matrices, per-bone skinning matrices, and evaluated vertices. `reset_to_bind_pose` restores the bind pose.

A `SkinnedVertex` has a position, normal, and one to four `VertexInfluence` entries. Influence bone indices must be valid; weights must be finite and non-negative with a finite positive sum. Weights are normalized during evaluation, so zero-weight entries are allowed but an all-zero vertex is rejected. Linear blend skinning uses `world * inverse_bind`; positions use homogeneous transformation, and normals use the inverse transpose of the blended linear matrix followed by normalization. Bind and animated world matrices must be finite, affine, and invertible. Invalid poses and vertices throw `AnimationError`; validation failures leave the previous evaluated pose unchanged.

`SkeletalMesh` is a CPU data runtime, not a Scene component or renderer resource. It does not own a Scene, animation clip, GPU buffer, or asset GUID. Skeletal clip playback, Scene/renderer bridge, clip files, graphs, blending between clips, retargeting, and editors remain separate work.

## Scene and identifier integration

Map `entt::to_integral(entity)` to `sakura::animation::EntityId`, preserving EnTT version bits. The animator does not own the Scene and does not serialize clips into the current `sakura.scene` format. Scene JSON and prefab asset serialization remain separate work.

The animator and `SkeletalMesh` are not thread-safe. External synchronization is required for concurrent playback, pose evaluation, or Scene access.

## Validation and limitations

Tests execute interpolation, shortest-path quaternion sampling, malformed clip rejection, looping, non-looping completion, scrubbing/resume, optional-channel preservation, batch updates, missing-transform errors, and real Scene transform write-back. Skinning tests execute hierarchy and inverse-bind evaluation, normalized weighted blending, non-uniform-scale normal transformation, bind-pose reset, malformed hierarchy/vertex/pose rejection, and rollback after invalid poses. Normal and ASan/UBSan runs are required.

Not yet implemented: skeletal clip playback, animation clips from files, animation graphs/state machines, blending between multiple clips, retargeting, root motion, events/callback tracks, compression, Scene/renderer skinning integration, and an animation editor. No hardware animation-performance claim is made.
