# Sakura Engine Roadmap

## Status convention

- **Implemented:** code and automated tests exist for the stated scope.
- **In progress:** work is underway but the scope is not complete.
- **Planned:** no production implementation is claimed.

## Phase 1 — Foundations

**Status: In progress**

- [x] Repository and contribution documentation
- [x] CMake build and pinned dependencies
- [x] Core logging
- [x] Type-safe event bus
- [x] Input state and transitions, including GLFW callback translation
- [x] Configuration persistence
- [x] Platform abstraction
- [x] Application lifecycle
- [x] Optional GLFW window backend implementation
- [x] Headless unit and application integration tests
- [x] Sanitizer tests and CI workflow definitions
- [ ] Desktop GLFW execution validation (requires X11/Xvfb or a graphical session)

The immediate goal is a reliable, buildable foundation. Documentation and tests are reviewed together with each change.

## Phase 2 — Graphics foundation

**Status: In progress — deterministic software renderer and Scene bridge implemented; Vulkan/device/render-graph scope remains planned**

- [x] Backend-independent mesh, material, camera, draw-command, and render-target APIs
- [x] Deterministic CPU indexed-triangle rasterization with clipping, depth testing, culling, and resource lifetime handling
- [x] Explicit Scene mesh/material/camera bridge using real entities and transforms
- [x] Renderer unit tests, Scene integration tests, and a verified headless PPM example
- [ ] Vulkan instance/device management, feature detection, swapchain, command buffers, descriptors, pipelines, GPU memory, synchronization, and hardware validation
- [ ] Render graph, shader compilation/cache, and OpenGL compatibility evaluation where a real fallback is available

## Phase 3 — Editor foundation

**Status: In progress — headless Scene-editing and Transform-animation clip-editing controllers implemented; visual editor remains planned**

- [x] Headless selection, naming, transform, hierarchy, mesh/material/camera editing through real Scene APIs
- [x] Undo/redo with full versioned entity IDs, validation, rollback, and stale-entity rejection
- [x] Persistent viewport/grid settings and Scene save integration
- [x] Editor unit tests covering real mutations, failures, files, and controller lifetime
- [x] Headless Transform clip/keyframe authoring with validation, undo/redo, and real Scene pose previews
- [ ] Dear ImGui docking, scene hierarchy/inspector widgets, windowed scene viewport, gizmos, asset browser, editor layouts, and editor integration tests

## Phase 4 — Rendering expansion

**Status: In progress — CPU textures, simple multi-light/PBR shading, original CPU toon ramps/specular/rim, IllusionRP-inspired character materials/OIT/post-processing/path tracing, and pinned reference sources implemented; GPU and remaining advanced rendering remain planned**

- [x] Backend-independent texture resources with nearest/linear filtering and repeat/clamp wrapping
- [x] Explicit directional/point lights, emissive colors, roughness/metallic shading, exposure, Reinhard/ACES tone mapping, and sRGB output
- [x] Scene material PBR and declarative toon fields with render-options forwarding through the Scene bridge
- [x] World-space Scene light components with JSON/prefab codecs and CPU bridge forwarding
- [x] Original CPU toon 2/3/4-band ramps, shadow/highlight tints, hard specular highlights, rim lighting, and pixel tests
- [x] Pinned license-reviewed reference-only HLSL sources and provenance notices under `docs/reference/toon/`
- [x] Opt-in CPU skin/hair/fabric materials, ordered alpha/OIT, advanced post-processing, deterministic CPU path tracing, and Scene advanced-material codecs
- [x] Pinned source-only IllusionRP snapshot with provenance/notices under `docs/reference/illusionrp/`
- [x] Numeric renderer and Scene integration tests plus sanitizer validation
- [ ] GPU shadows, IBL, full PBR, outline passes, advanced atmosphere/Nishita rendering, remaining post-processing, quality presets, asset serialization, and hardware capability detection

## Phase 5 — Gameplay systems

**Status: In progress — scene/component serialization, initial Jolt physics with fixed/point constraints, versioned world snapshots, contact/sensor events, the explicit Scene physics bridge, input movement, and the initial Lua runtime are implemented; advanced physics, automatic Scene synchronization, and script integration remain planned**

- [x] EnTT entities and validated Name/Transform/Parent component access
- [x] Versioned JSON scene load/save with stable entity identifiers and parent references
- [x] In-memory prefabs, nested instantiation, cycle detection and rollback
- [x] Parent-child hierarchies with cycle prevention and safe detachment
- [x] Initial Jolt rigid bodies, shapes, collision masks, fixed stepping, forces and raycasts
- [x] Post-update solid/sensor contact events with full IDs, cached removal data, and callback validation
- [x] Fixed-pose and point-anchor constraints with validation, enable/disable, removal, and body-cleanup tests
- [x] Versioned physics world JSON snapshots with body/constraint state, angular velocity, current point anchors, and transactional restore tests
- [x] Explicit scene–physics transform integration test and `ScenePhysicsSync` body/constraint bridge
- [x] Strict JSON codecs for all current audio/render/physics components and deep-copy prefab support with physics-reference remapping
- [ ] Prefab asset serialization and asset GUID references
- [ ] Hinge/slider/gear/pulley and other advanced joints, character controllers, and automatic Scene synchronization
- [x] Input-driven MovementSystem with real Scene Transform updates and batch validation
- [x] Real Lua 5.4 runtime with restricted libraries, disabled host-file loaders, source/file execution, and Scene position bindings
- [ ] Script components, hot reload, script assets, and broader gameplay bindings

The initial scene and physics slices provide real runtime behavior with tests. Stable entity references, explicit scene bridging, safe lifecycle behavior, and documented limitations are required for the remaining systems.

## Phase 6 — Advanced systems

**Status: In progress — keyframed Transform animation, headless Transform clip editing, CPU skeletal skinning and its Scene/renderer bridge, named-TRS playback, crossfades, explicit retargeting, animation graphs, deterministic CPU VFX, audio streaming/mixing/device, and audio–Scene bridge slices implemented; remaining systems planned**

- [x] Keyframed position/rotation/scale clips with interpolation and validation
- [x] Looping, non-looping completion, scrubbing and real Scene transform write-back
- [x] Mono/stereo PCM buffers, strict WAV I/O, resampling, looping, gain and listener spatialization
- [x] Explicit default/null miniaudio device backends; null callback tested, hardware validation pending
- [x] Incremental PCM16/float32 WAV streaming with bounded caches and lifecycle/error tests
- [x] Declarative Scene audio source/listener components, JSON/prefab support, and explicit synchronization bridge
- [x] CPU skeletal bones, inverse bind poses, weighted vertices, positions/normals, and validation tests
- [x] Named bone-TRS clip sampling and playback with looping, completion, scrubbing, and explicit mesh binding
- [x] Weighted skeletal clip blending and timed animation-graph transitions
- [x] Headless Transform clip/keyframe editing with undo/redo and Scene previews
- [x] Explicit one-to-one bone-name retargeting with local TRS values
- [x] CPU-skinned Scene/renderer bridge with evaluated vertices/UVs, animation updates, and resource tests
- [x] Deterministic CPU VFX particle runtime with bounded spawning, lifetime, motion, and seeded spread
- [ ] Audio editor integration, asset resolution, playable examples and verified audible hardware playback
- [ ] Skeletal clip authoring, clip asset codecs, and visual animation editing
- [ ] VFX Scene/renderer integration, runtime UI, shader graph and their visual editors

Visual tools must produce runtime-compatible data. The CPU skinning and animation slices do not claim automatic retargeting, GPU skinning, root motion, a visual animation editor, or skeletal Scene/prefab codecs. The CPU renderer bridge is implemented and tested. The standalone VFX runtime does not claim Scene/renderer integration, asset/editor integration, GPU simulation, or hardware performance. The audio streaming and audio–Scene bridge slices do not claim editor integration, asset resolution, playable examples, or audible hardware validation.

## Phase 7 — AI and networking

**Status: Planned**

Navigation, behavior trees, utility AI, perception, networking transport, sessions, replication, RPC, synchronization, and network debugging. Production multiplayer claims require reliability, security, and synchronization tests.

## Phase 8 — Production pipeline

**Status: Planned**

Asset database and importers, profiling, project launcher, packaging, deployment validation, and platform-specific builds. Missing SDKs and dependencies must be reported clearly.

## Phase 9 — Quality assurance and release preparation

**Status: Planned**

Comprehensive tests, the Sakura Test World, hardware/software compatibility runs, performance optimization, complete documentation, examples, and release preparation.

## Definition of done for a subsystem

A subsystem is complete only when all applicable criteria are true:

1. Architecture and public interfaces are designed and documented.
2. The implementation is functional and integrated with consumers.
3. Automated unit and integration tests have actually run.
4. Editor controls work when an editor exists.
5. Scripting APIs work where applicable.
6. Error handling and resource lifetime are safe.
7. Documentation and known limitations are current.
8. Realistic platform/hardware conditions have been tested or explicitly listed as untested.

## Known limitations at the current milestone

- The implemented scope is the Phase 1 core plus initial SakuraScene hierarchy/in-memory-prefab and declarative audio/render/physics components, Jolt physics with its explicit Scene bridge, keyframed Transform animation, standalone CPU skeletal skinning, audio WAV/streaming/mixer/device and audio–Scene bridge slices, a deterministic CPU software renderer with a Scene bridge, input movement, and the initial Lua runtime.
- Scene JSON currently serializes Name, Transform, Parent, declarative AudioSource/AudioListener data, current mesh/material/advanced-material/camera/light components, and declarative rigid-body/fixed/point-constraint components. Prefab asset files, arbitrary future component codecs, and texture/asset GUID references are not implemented. Unknown components cause explicit serialization errors rather than silent data loss.
- The editor currently edits existing Scene entities through a headless controller and provides a separate headless Transform-clip animation editor; entity creation/destruction commands, ImGui widgets, docking, gizmos, asset browsing, visual timelines, editor layouts, and a windowed viewport are not implemented.
- The software renderer currently handles indexed triangles, clipping/depth testing, nearest/linear textures, simple diffuse/unlit/multi-light/PBR shading, original CPU toon ramps/specular/rim lighting, emissive colors, tone mapping, and sRGB output. Opt-in native skin/hair/fabric responses, ordered alpha/weighted blended OIT, automatic exposure/bloom/volumetric scattering, Gran-Turismo/Filmic ACES, and deterministic CPU path tracing are implemented and tested. Outline passes, cast/contact/PCSS shadows, IBL, full PBR, remaining advanced atmosphere/IllusionRP passes, asset-backed textures, Vulkan/OpenGL backends, hardware presentation, and render graphs are not implemented. The pinned Unity/HLSL files under `docs/reference/toon/` and `docs/reference/illusionrp/` are reference-only and are not executed by the CPU renderer.
- Physics currently supports rigid bodies, box/sphere/capsule shapes, collision masks, fixed stepping, forces/impulses, raycasts, fixed/point constraints, versioned JSON world snapshots, post-update solid/sensor contact events, declarative Scene physics codecs, prefab copying, and the explicit `SakuraPhysicsScene` update/write-back bridge; hinge/slider/gear/pulley and other advanced joints, motors/limits/breakable constraints, character controllers, automatic Scene synchronization, and multithreaded stepping are not implemented. Contact events do not expose impulses, subshape IDs, custom validation filters, or persistent queues.
- Gameplay currently provides input-driven transform movement with external runtime settings and a separate restricted Lua runtime with basic Scene position bindings and disabled host-file loaders; it does not provide collision-aware character controllers, gameplay component serialization, script assets/hot reload, broader bindings, or playable-game validation.
- CPU skeletal skinning, named bone-TRS playback, weighted crossfades, explicit one-to-one bone-name retargeting, timed animation graphs, the CPU-skinned Scene/renderer bridge, and headless Transform clip/keyframe editing are implemented and tested. GPU skinning/renderer integration, clip files, automatic retargeting/axis conversion, root motion, skeletal clip authoring, visual animation editors, and skeletal Scene/prefab codecs are not implemented. Keyframed Transform animation remains the only Scene-driven transform-animation path.
- No Vulkan/OpenGL renderer, visual ImGui editor, full asset pipeline, audio editor integration, advanced script lifecycle/asset integration, UI, VFX Scene/renderer integration, AI, networking, agent server, or game packager exists yet. The implemented renderer is CPU-only, the editor is a headless data/controller slice, scripting is a restricted initial Lua runtime, and VFX is a standalone CPU particle runtime.
- Audio currently covers bounded incremental PCM16/float32 WAV streaming, mono/stereo buffers, PCM16 saving, mixing, spatialization, explicit default/null miniaudio devices, and an explicit Scene synchronization bridge; audible hardware playback remains unverified.
- Local desktop execution remains unavailable in the headless sandbox; desktop GLFW execution requires a graphical session and platform development dependencies, while bare-metal/hardware validation is still pending.
- Desktop window creation requires a graphical session and GLFW development dependencies.
- No hardware rendering or screenshot validation has been performed.
- No playable example games or Sakura Test World exist yet.
- Cross-platform support is a target, not a claim of tested coverage on every listed platform.

## Next vertical slice

The minimal real render/runtime vertical slice is complete: a mesh/camera/material path, a Scene integration test, and explicit validation limits. Completed follow-up slices include the headless real-Scene editor command controller, CPU texture/light/PBR/post-processing expansion, original CPU toon rendering with pinned license-reviewed reference sources, the IllusionRP-inspired native material/OIT/post-processing/path-tracing slice with pinned source provenance, current-component JSON/prefab serialization (including world-space Scene lights and advanced materials), and the explicit Scene physics bridge. The initial Lua scripting/runtime bridge is implemented with Scene bindings, explicit host-file-loader removal, and lifecycle tests. CPU skeletal bones/skinning is implemented with math and validation tests. Character controllers, remaining joint types, automatic Scene synchronization, visual animation editing, skeletal clip authoring, outline/advanced stylized rendering, and the Phase 2 Vulkan/device/swapchain/render-graph follow-up remain separate milestones. The standalone deterministic CPU VFX runtime is implemented and tested, but its Scene/renderer path remains a later milestone.
