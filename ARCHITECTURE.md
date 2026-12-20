# Sakura Engine Architecture

## 1. Design goals

Sakura Engine uses explicit module boundaries, owned resources, deterministic lifecycle rules, and testable interfaces. A feature is not considered complete because a file exists: it needs an implementation, integration with its consumers, tests, documentation, error handling, and recorded limitations.

The engine is being developed incrementally. The current milestone is Phase 1 foundations plus initial scene, physics, transform-animation, audio, deterministic software-rendering, headless editor-command, component-serialization, input-driven gameplay, initial Lua scripting, deterministic CPU VFX, and headless Transform-animation editing vertical slices; later modules are architectural targets, not claims of current functionality.

## 2. Module layout

Each eventual module lives under `modules/<module-name>/` with its own `CMakeLists.txt`, public headers, private sources, and tests where appropriate.

| Module | Responsibilities | Allowed dependencies |
| --- | --- | --- |
| `SakuraCore` | Application loop, logging, events, input state, configuration, platform and window abstraction | Standard library; pinned third-party support libraries |
| `SakuraRenderer` | Deterministic CPU triangle rasterization/path tracing, mesh/material/camera/texture resources, multi-light/PBR, advanced character materials, OIT and post-processing | GLM; future backend interfaces remain separate |
| `SakuraRendererScene` | Explicit bridge from static, CPU-skinned and path-traced Scene mesh/material/camera/light components to `SakuraRenderer` | SakuraScene, SakuraRenderer, and SakuraAnimation |
| `SakuraScene` | EnTT entities, Name/Transform/Parent and declarative audio/render/advanced-material/physics components, views, versioned JSON scenes, hierarchies and in-memory prefabs | EnTT, GLM and serialization support |
| `SakuraPhysics` | Jolt rigid bodies, box/sphere/capsule shapes, collision masks, fixed stepping, forces, raycasts and fixed/point constraints | GLM and pinned Jolt Physics; scene integration is an explicit consumer bridge |
| `SakuraPhysicsScene` | Explicit declarative Scene rigid-body/constraint binding, pose/velocity update and simulated write-back | SakuraScene, SakuraPhysics and GLM |
| `SakuraAnimation` | Keyframed Transform clips, interpolation, playback and Scene write-back; CPU skeletal bones/inverse-bind/weighted skinning | SakuraScene and GLM |
| `SakuraGameplay` | Input-driven MovementSystem settings and batched Scene Transform updates | SakuraCore and SakuraScene; future scripting/gameplay modules |
| `SakuraAudio` | Incremental WAV streams, buffers, sources, listeners, mixer, spatialization and miniaudio playback | Standard library, GLM and pinned miniaudio |
| `SakuraAudioScene` | Explicit binding of declarative Scene audio components to Scene transforms and a real audio mixer | SakuraScene and SakuraAudio |
| `SakuraScripting` | Real Lua 5.4 VM, restricted standard libraries, source/file execution and Scene position bindings; script assets/reload planned | SakuraScene; private Lua VM |
| `SakuraUI` | Runtime controls, layout, fonts, input and events | SakuraCore, SakuraScene, renderer interface |
| `SakuraVfx` | Deterministic CPU emitter settings, bounded particle simulation, lifetime and seeded spread; Scene/renderer/editor integration planned | Standard library and GLM |
| `SakuraAI` | Navigation, behavior trees, state machines and perception | SakuraCore, SakuraScene, SakuraPhysics |
| `SakuraNetworking` | Transport, sessions, replication, RPC and interpolation | SakuraCore, SakuraScene |
| `SakuraAssetPipeline` | Importers, asset database, GUIDs, cache and dependency graph | SakuraCore; importer libraries |
| `SakuraEditor` | Headless Scene commands plus undoable in-memory Transform-clip authoring and Scene pose previews; visual editor remains planned | SakuraCore, SakuraScene, SakuraAnimation; future Dear ImGui UI |
| `SakuraBuild` | Project validation, packaging and deployment | Engine modules and platform tooling |

The table describes intended ownership. It does not imply that planned modules already exist.

## 3. Dependency rules

1. Lower-level modules never depend on higher-level modules.
2. Core interfaces use standard C++ types where practical; backend-specific types stay behind interfaces.
3. Scene editor commands edit real runtime data through engine APIs. `AnimationEditor` explicitly owns runtime-compatible clip values; it does not maintain a disconnected Scene model.
4. Rendering and platform backends are selected at composition time, not scattered throughout gameplay code.
5. Serialization formats are versioned. Unknown or malformed data produces a clear error rather than silent data loss.
6. Public APIs document ownership, thread safety, and lifetime requirements.
7. Dependencies are pinned and their licenses recorded. No dependency is used to replace an engine subsystem wholesale.

## 4. Core services

### Application lifecycle

`Application` owns the run loop and coordinates a window, input state, event bus, logger, and an update callback. A window can request closure; the application can also request a stop. The loop uses a monotonic clock for delta time. Tests can use a real `IWindow` test double to exercise lifecycle behavior without a display server.

### Events

`EventBus` provides typed publish/subscribe with subscription tokens. Registration and removal are synchronized. Handlers are invoked outside the registry lock so they may subscribe or unsubscribe safely. A publish takes a snapshot; an unsubscribe does not retroactively cancel a handler already selected for that publish. Handler exceptions propagate to the publisher.

### Input

`Input` stores key and mouse-button down state plus per-frame pressed/released transitions and pointer position. The GLFW backend translates native key, mouse-button, and cursor callbacks into the core input API. `begin_frame()` clears transitions; it does not erase held state. A `GlfwInput` binding must be destroyed before its window and exclusively owns that window's user pointer.

### Configuration

`Configuration` stores a JSON object, supports typed values and JSON-pointer paths, validates input, and saves through a temporary file followed by rename. It is intended for project and editor settings, not as a replacement for versioned scene serialization.

### Logging

`Logger` wraps spdlog with a private implementation. Levels, flushing, and error reporting are explicit. Core code does not require a global logger singleton.

### Window abstraction

`IWindow` is the platform-independent window contract. `GlfwWindow` is compiled only when `SAKURA_ENABLE_WINDOWING` is enabled. GLFW initialization is reference counted so multiple windows can coexist. Headless builds deliberately omit the backend; they do not emulate a window or claim window integration coverage.

### Platform utilities

`Platform` identifies compile-time platforms and provides monotonic timing and process identification. Runtime feature detection and hardware capability selection belong to higher-level modules.

### Physics world and scene bridge

`SakuraPhysics` owns a Jolt `PhysicsSystem` behind `sakura::physics::World`. Its public API uses GLM values and opaque body/entity IDs; Jolt types do not leak into consumers. A world supports static, dynamic and kinematic bodies, box/sphere/capsule shapes, mass, friction/restitution, sensors, collision group/mask filtering, fixed-step updates, forces/impulses, transforms, velocity, raycasts, and fixed/point constraints. Version 1 JSON snapshots preserve portable body/constraint state, including current linear/angular velocity and point anchors; transactional restore rejects invalid input without mutating the existing world. Body creation validates input and rolls back partial resources on failure. Worlds share reference-counted Jolt runtime initialization but own independent simulations.

The initial job system is single-threaded. A `World` and its body maps are not thread-safe; external synchronization is required for concurrent access. The lower-level physics module does not silently own or mutate a `Scene`. `SakuraPhysicsScene` provides the explicit `ScenePhysicsSync` bridge for declarative rigid-body/constraint components: `update()` reconciles Scene state with real bodies/constraints, callers step the World separately, and `write_back()` copies simulated pose and linear/angular velocity into Scene components. Scene JSON/prefab codecs preserve the declarative fields and remap prefab body references; runtime Jolt handles and solver state are not serialized. `World::set_contact_event_handler` delivers queued solid/sensor contact events after each Jolt update, with full body/entity IDs, per-side sensor flags, and cached removal geometry; callbacks cannot mutate or recursively step the same world. See `docs/physics-guidelines.md` for event and lifetime rules.

Current limitations are no hinge/slider/gear/pulley or other advanced joint types, motors/limits/breakable constraints, character controllers, automatic Scene synchronization, or multithreaded job system. The explicit Scene bridge and its declarative codecs are implemented; these remaining items are not represented as completed features. See `docs/physics-guidelines.md` for the API contract and validation scope.

### Transform animation

`SakuraAnimation` provides validated keyframe clips and a `TransformAnimator` that writes sampled position, rotation, and scale into real Scene components. Optional tracks preserve unspecified channels. Playback supports looping, non-looping completion, scrubbing, shortest-path quaternion interpolation, and batch updates. Full EnTT identifiers are required so recycled entity versions cannot be confused. The animator does not own the Scene and is not thread-safe. `SakuraEditor::AnimationEditor` provides validated in-memory clip/keyframe authoring, undo/redo, and real Scene pose previews; it does not provide clip files, skeletal authoring, or a visual timeline. See `docs/animation-editor-guidelines.md`.

The CPU `SkeletalMesh` slice evaluates parent bone hierarchies, inverse bind matrices, normalized weighted vertices, positions, and inverse-transpose normals with validation and rollback. `SkeletalAnimator` plays validated named bone TRS clips on explicitly bound meshes with looping, completion, scrubbing, and fallback-pose preservation. `SkeletalClipBlender` provides weighted TRS crossfades, `SkeletalRetargeter` copies clips through explicit one-to-one bone-name maps, and `AnimationGraph` provides timed linear transitions with looping/completion handling. The animator and graph remain standalone rather than Scene-driven controllers; `SkeletalMeshComponent` provides an explicit CPU renderer bridge through `SakuraRendererScene`. Clip files, automatic retargeting/axis conversion, root motion, a visual animation editor, and skeletal Scene/prefab codecs remain unimplemented. See `docs/animation-guidelines.md` for the exact contract and validation scope.

### CPU VFX

`SakuraVfx` owns a deterministic `ParticleSystem` with validated emitter settings, bounded particle storage, seeded cone spread, semi-implicit acceleration/drag motion, lifetime handling, and spawn accumulation. Updates advance existing particles before spawning age-zero particles. The runtime is standalone and not thread-safe; Scene components, renderer integration, asset loading, visual editors, and GPU simulation remain separate milestones. See `docs/vfx-guidelines.md`.

### Gameplay movement

`SakuraGameplay` owns external `MovementSettings` keyed by full versioned EnTT
IDs and applies input-driven movement to real Scene Transforms. Updates use a
clamped delta, normalized direction, local/world space modes, and batch
validation before writing. The system does not own Scene/Input and is not a
Jolt character controller. Settings are runtime state, not Scene JSON, and
collision, physics integration, scripting, and playable-game validation remain
outside this slice. See `docs/gameplay-guidelines.md`.

### Lua scripting

`SakuraScripting` owns a private Lua 5.4.7 VM and exposes source/file execution
plus global function calls through `ScriptRuntime`. Only base, coroutine, table,
string, UTF-8, and math libraries are opened; host `io`, `os`, `debug`, and
`package` libraries are not opened, and the base library's `dofile`/`loadfile`
helpers are removed explicitly. Explicit bindings provide entity existence,
entity count, and Transform position get/set using full versioned EnTT IDs.
Lua errors become `ScriptingError` and restore the stack. The runtime does not
own its bound Scene and is not thread-safe. Script components, hot reload,
asset management, and broader gameplay bindings remain future work. See
`docs/scripting-guidelines.md`.

### Audio

`SakuraAudio` owns interleaved mono/stereo float buffers, pull-based WAV streams, and a mutex-protected mixer. It supports copied source buffers, bounded native-frame stream caches, deterministic source-ID ordering, linear resampling with loop-boundary interpolation, playback clocks, source/master gain, distance attenuation, and listener-oriented panning. WAV loading accepts strictly validated PCM16 and IEEE-float32 mono/stereo files; saving writes PCM16. Streams convert PCM16/float32 incrementally and report malformed input, read failures, and non-finite samples through `AudioError`. The public API uses standard C++ and GLM types, while miniaudio remains a private device implementation detail.

`AudioDevice` owns a miniaudio callback device and requires its mixer to outlive it. `Default` attempts enabled platform backends, excluding null and unconfigured custom backends, and does not silently substitute null; `Null` is an explicit deterministic headless backend. Mixer operations are synchronized but not lock-free real-time operations. Explicit null-backend tests exercise real callbacks for buffered and streamed sources; they do not validate speakers or audible hardware output.

`SakuraAudioScene` is the separate consumer bridge for Scene audio. `SceneAudioSync` binds full EnTT entity IDs to streamed mixer sources, applies source positions and the active listener pose from real `Transform` components, and writes mixer play/pause state back to `AudioSource::playing`. Scene JSON stores clip paths and declarative settings, never runtime stream or mixer handles. Editor integration, a playable audio example, an asset resolver, and audible hardware playback validation remain outside this slice. See `docs/audio-guidelines.md` for the exact contract and limitations.

## 5. Rendering and scene boundaries

`SakuraRenderer` currently provides a real deterministic CPU backend. It owns copied mesh/material/texture resources, renders indexed triangles with clipping and depth testing into owned color/depth targets, and exposes backend-independent data types. Its expansion slice adds nearest/linear texture sampling, explicit directional/point lights, simple roughness/metallic shading, emissive colors, tone mapping, exposure, and sRGB output. An opt-in original CPU toon path adds quantized 2/3/4-band diffuse ramps, shadow/highlight tints, hard specular highlights, and view-dependent rim lighting. The IllusionRP-inspired slice adds native skin/hair/fabric responses, ordered alpha and weighted blended OIT, automatic exposure/bloom/volumetric scattering, Gran-Turismo/Filmic ACES, and deterministic CPU path tracing with stochastic alpha. `SakuraRendererScene` explicitly converts visible Scene mesh entities, optional materials (including PBR, declarative toon, and optional advanced-material fields), active world-space light components, transforms, and one active camera into renderer resources, render options, and draw commands, and forwards render options and Scene-driven path tracing. It also converts `animation::SkeletalMeshComponent` instances by evaluating their current skinned vertices and UVs into renderer meshes on each update; static and skeletal mesh components on one entity are rejected. The bridge borrows its renderer, owns and cleans up only its own resource IDs, and uses full versioned entity identifiers. Skeletal Scene JSON and prefab codecs remain unsupported and fail explicitly. See `docs/renderer-guidelines.md` for the exact contract.

The initial `SakuraScene` module uses EnTT storage for entities and components, preserves EnTT identifier versions in JSON, and validates component access. Its current JSON codecs cover `Name`, `Transform`, optional `Parent` references, declarative `AudioSource`/`AudioListener` data, in-memory `MeshComponent`/`MaterialComponent`/optional `AdvancedMaterialComponent`/`CameraComponent` data (including declarative toon and advanced-material settings), world-space `LightComponent` data, and declarative rigid-body/fixed/point-constraint components; scenes containing other component types fail serialization explicitly rather than losing data. In-memory prefabs support deep component copying, including audio, render/light, and physics components, nested instantiation, cycle detection, constraint-reference remapping, and rollback; prefab asset files and asset GUID references are not yet implemented. Audio clip paths remain string references until the asset pipeline implements GUIDs and resolution. Physics, animation, audio, rendering, UI, and scripting consume scene interfaces rather than duplicating scene state.

The planned Vulkan/OpenGL backends, render graph, cast shadows, IBL, outline passes, remaining advanced atmosphere/IllusionRP passes, asset-backed textures, quality presets, and hardware presentation are not implemented by the CPU slice; its textures, simple/advanced PBR, post-processing, toon ramps/specular/rim, OIT, and path tracing are CPU reference features only. License-reviewed Unity/HLSL reference snapshots and their notices are retained under `docs/reference/toon/` and `docs/reference/illusionrp/`; they are not compiled or executed by SakuraRenderer. `SakuraEditor` currently provides a headless controller that edits real Scene data through undoable commands and persists real settings, plus a separate headless Transform-clip animation editor with undoable keyframe commands and Scene pose previews. Neither is an ImGui application and neither has a windowed viewport, docking, gizmos, visual timeline, or asset browser. See `docs/editor-guidelines.md`, `docs/animation-editor-guidelines.md`, and `docs/scene-guidelines.md` for the current contracts and limitations.

## 6. Architecture decision records

### ADR-001: C++20 and CMake

Use C++20 as the initial language baseline and CMake as the build entry point. C++23 features may be introduced only with compiler/feature detection and documented minimum toolchain changes.

### ADR-002: Pinned FetchContent dependencies

Use CMake FetchContent with pinned version tags for initial dependencies. Each build tree keeps its own fetch-content cache so different build types and sanitizer options do not share incompatible subbuilds. Reusing a configured build tree in disconnected mode supports offline builds after a successful online populate. Dependency versions and licenses are reviewed before upgrades.

### ADR-003: Explicit headless core builds

`SAKURA_ENABLE_WINDOWING=OFF` is a supported core-testing configuration. It removes GLFW rather than providing a fake window. Desktop window tests require a real display and are reported separately.

### ADR-004: No placeholder subsystem claims

Planned modules may have interfaces or documentation, but must be marked unimplemented until real code and tests exist. Silent stubs, mock gameplay, and misleading editor controls are prohibited.
