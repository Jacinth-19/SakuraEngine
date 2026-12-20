# SakuraAnimation development guidelines

## Current scope

`SakuraAnimation` implements keyframed `Transform` animation with real Scene integration. `AnimationClip` owns independent optional position, rotation, and scale tracks. `TransformAnimator` owns playback state for full EnTT entity identifiers and writes sampled values into actual `sakura::scene::Transform` components.

It also provides a standalone CPU `SkeletalMesh` runtime in `sakura/animation/skinning.hpp` for bone hierarchies, inverse bind poses, weighted vertices, and transformed positions/normals. `SkeletalAnimator` in `sakura/animation/skeletal_animation.hpp` plays named bone TRS clips on an explicitly bound mesh. `SkeletalClipBlender`, `SkeletalRetargeter`, and `AnimationGraph` provide weighted crossfades, explicit bone-name retargeting, and timed graph transitions. These are not claims of automatic retargeting, GPU renderer integration, or visual ImGui editor support; the explicit CPU Scene/renderer bridge is described below. Headless Transform-clip authoring is available through `SakuraEditor::AnimationEditor`; see [animation-editor-guidelines.md](animation-editor-guidelines.md).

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

`SkeletalMesh` is a CPU data runtime and does not own a Scene, animation clip, GPU buffer, or asset GUID. `SkeletalMeshComponent` wraps a mesh with render indices and visibility; `SakuraRendererScene` converts its current `skinned_vertices()` (including UVs) into renderer meshes on each update. The component is mutable, so the bridge validates indices again. Current Scene JSON and prefab paths reject this unsupported component rather than dropping it. Playback, blending, explicit retargeting, and graphs remain standalone paths rather than Scene-driven controllers; clip files, automatic retargeting, visual animation editors, and GPU presentation remain separate work.

## Skeletal clip playback

`SkeletonClip` owns a duration, looping flag, and named `BoneTrack` entries. Each key contains a complete local `BoneTransform` (position, quaternion rotation, and scale). Key times are finite, within the clip, and strictly increasing. Positions and scales must be finite; rotations must be finite and non-zero and are normalized. Scale components must be non-zero because the skinning runtime requires invertible transforms. Setting a track with an empty key list removes it.

`SkeletonClip::sample` clamps time to the clip range, linearly interpolates position and scale, and uses shortest-path normalized quaternion interpolation for rotation. `SkeletalAnimator::play` binds a mesh by reference and validates that bone names are unique/non-empty, every clip track exists on that mesh, and the initial pose is valid. Tracks not present in a clip preserve the mesh's current local pose. `apply` writes the current pose without advancing time; `update` advances looping and non-looping players; `set_time` scrubs; `remove` and `clear` discard playback state without resetting the mesh.

A bound mesh must outlive its animator binding and must not be moved or destroyed while bound. The animator does not own or reset the mesh and is not thread-safe. Each `SkeletalMesh::set_pose` call has validation rollback; the animator does not claim a transaction across multiple independently bound meshes.

## Clip blending and retargeting

`SkeletalClipBlender` owns two clips and a weight in `[0, 1]`; zero selects the first clip and one selects the second. `evaluate` samples both clips independently at the supplied times, blends position and scale linearly, and blends rotations with shortest-path normalized quaternion interpolation. Sparse tracks are supported: an untracked bone uses the bound mesh's current local pose, which must be decomposable as TRS without shear. Evaluation does not advance clip time. `apply` writes the blended pose to the mesh.

`SkeletalRetargeter` copies a clip through an explicit one-to-one source-to-target bone-name map. Every source track must have a mapping, and every mapped name must exist on the corresponding mesh. Unmapped target bones remain untracked. Values stay in local TRS space: automatic axis conversion, scale compensation, root-motion transfer, and hierarchy-aware space conversion are not implemented.

## Animation graphs

`AnimationGraph` owns a named clip library and one playback state per explicitly bound mesh. `play` selects a clip at time zero. `transition_to` starts a linear crossfade over a finite, non-negative duration; zero duration selects the target immediately. A transition advances both clips, respects looping and non-looping completion, and finishes at the target clip. Starting a second transition while one is active is rejected; `play` can explicitly replace the state. `apply` evaluates without advancing time, and `update` advances all active states. `clear` removes bound states but retains the clip library.

Graph and blender mesh bindings have the same lifetime and thread-safety rules as `SkeletalAnimator`. Graph evaluation requires untracked fallback matrices to be TRS-decomposable without shear. As with the animator, updates do not claim a transaction across multiple independently bound meshes.

## Scene and identifier integration

Map `entt::to_integral(entity)` to `sakura::animation::EntityId`, preserving EnTT version bits. The animator does not own the Scene and does not serialize clips into the current `sakura.scene` format. Scene JSON and prefab asset serialization remain separate work.

The animator and `SkeletalMesh` are not thread-safe. External synchronization is required for concurrent playback, pose evaluation, or Scene access.

## Validation and limitations

Tests execute interpolation, shortest-path quaternion sampling, malformed clip rejection, looping, non-looping completion, scrubbing/resume, optional-channel preservation, batch updates, missing-transform errors, and real Scene transform write-back. Skinning tests execute hierarchy and inverse-bind evaluation, normalized weighted blending, non-uniform-scale normal transformation, bind-pose reset, malformed hierarchy/vertex/pose rejection, and rollback after invalid poses. Skeletal playback tests execute named TRS sampling, quaternion interpolation, looping/completion, scrubbing, fallback-pose preservation, mesh binding, invalid-track rejection, and player replacement rollback. Blending/retargeting tests execute TRS decomposition round trips, sparse crossfades, weight validation, explicit map validation, and retargeted playback. Graph tests execute named clip libraries, timed crossfades, completion, immediate transitions, sparse fallback preservation, and error rollback. Normal and ASan/UBSan runs are required.

The CPU-skinned Scene/renderer bridge is implemented and tested, but its Scene JSON/prefab codec remains unsupported. Not yet implemented: animation clips from files, automatic retargeting or axis conversion, root motion, events/callback tracks, compression, skeletal-clip authoring, visual ImGui animation editing, and skeletal Scene/prefab codecs. The headless Transform-clip editor is implemented separately. No hardware animation-performance claim is made.
