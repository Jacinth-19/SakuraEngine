# Testing Sakura Engine

## Policy

Every executed test must have a real result. A skipped test must be reported as skipped, never as a pass. A subsystem is not complete until its implementation, integration, documentation, error handling, and realistic tests are present.

Tests are registered with CTest. Unit tests exercise individual core behavior; integration tests exercise composition and lifecycle. Test code must not require network access after dependencies have been cached.

## Run all configured tests

```sh
cmake -S . -B build -G Ninja \
  -DSAKURA_ENABLE_WINDOWING=OFF \
  -DSAKURA_BUILD_TESTS=ON \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

List tests without running them:

```sh
ctest --test-dir build -N
```

Run a specific test:

```sh
ctest --test-dir build -R core_events --output-on-failure
```

## Current test groups

- **Core unit tests:** event publication/subscription/removal, input transitions, configuration round trips and errors, platform utilities, and logging behavior.
- **Core integration tests:** application startup/update/stop using a real `IWindow` test implementation.
- **Scene unit tests:** entity lifecycle, component validation, JSON validation (including declarative audio, render/toon/advanced-material/light, and physics components), malformed mesh/material/camera/toon/advanced-material/light/physics data, recycled identifiers, hierarchy cycles/detachment, nested prefabs and deep audio/render/toon/advanced-material/light/physics-component copying, rollback, and unsupported-component handling.
- **Scene integration tests:** real filesystem save, load, modification, and reload with stable entity IDs.
- **Physics unit tests:** real Jolt body lifecycle/validation, gravity and fixed stepping, raycasts, transforms, collision response/masks, shapes, forces/impulses, fixed-pose and point-anchor constraints, enable/disable and removal, invalid constraint/body/point validation, automatic body-removal cleanup, solid/sensor contact events, persisted/removed delivery, body-removal cache handling, callback exceptions and reentrancy/mutation rejection, multiple worlds, and concurrent independent-world lifetimes.
- **Physics serialization unit tests:** versioned JSON round trips after simulation, body settings and linear/angular velocity preservation, current fixed/point constraint state, subsequent-motion comparisons, malformed input/version/unknown-field rejection, and transactional restore without mutation.
- **Physics–scene integration:** full versioned entity-ID mapping, simulated transform write-back, and body cleanup after scene entity destruction.
- **Physics–Scene bridge integration:** real Jolt body pose/linear/angular-velocity synchronization, scale-preserving write-back, fixed/point constraint binding and replacement, invalid-batch rejection before binding, kinematic/dynamic validation, Scene JSON round trips, malformed references, and prefab body-reference remapping.
- **Animation unit/integration tests:** clip interpolation and validation, quaternion shortest-path sampling, looping/completion/scrubbing, optional-channel preservation, batch errors, and real Scene Transform write-back.
- **Skinning unit tests:** bone hierarchy and inverse-bind evaluation, normalized weighted blending, non-uniform-scale normal transforms, bind-pose reset, malformed hierarchy/vertex/pose rejection, and rollback after invalid poses.
- **Skeletal animation unit tests:** named bone-TRS sampling, quaternion interpolation, looping/completion, scrubbing, fallback-pose preservation, explicit mesh binding, invalid-track rejection, player replacement rollback, TRS decomposition, sparse crossfades, and explicit retarget maps.
- **Animation graph unit tests:** named clip libraries, timed linear crossfades, looping/completion during transitions, immediate transitions, sparse fallback preservation, and validation/error rollback.
- **VFX unit tests:** validated emitter settings and deltas, spawn timing and bounded storage, motion, drag, lifetime/dead-slot reuse, emitter toggling, clear/reset behavior, exact same-seed reproducibility, different-seed divergence, fractional spawning, settings replacement, and numeric-error rollback.
- **Audio unit tests:** PCM generation and WAV round trips, strict malformed-RIFF rejection, IEEE-float32 loading, PCM16 extrema/clipping, bounded incremental stream reads, stream resampling/loop/seek/EOF and error handling, buffered/streamed mixer parity, stereo/channel conversion, copied-buffer ownership, deterministic gain, listener transforms, spatialization, validation, device restart, and real miniaudio null-backend callbacks for buffered and streamed sources. Null callbacks are not physical playback tests.
- **Audio–Scene integration tests:** real WAV-backed source binding, Transform position and listener-rotation synchronization, pause/resume and EOF write-back, missing-replacement preservation, serialized-scene restoration, validation, and full recycled EnTT identifier handling.
- **Renderer unit tests:** resource/camera/target validation, mesh/material/texture lifecycle, actual software-rasterized pixels, clear/depth buffers, draw order, nearest/linear texture sampling, unknown-resource errors, numeric directional/point lighting, original CPU toon ramp bands/tints/hard specular/rim output and invalid toon settings, Reinhard/sRGB output, and expanded PBR/light/options validation.
- **Advanced renderer unit tests:** skin/hair/fabric response and validation, OIT order independence, alpha blending, bloom/exposure/volumetric/advanced tone mapping, path-traced emission/determinism/backgrounds, stochastic alpha, scattering-bounce budgeting, compensated Russian roulette, camera far-plane clipping, and error handling.
- **Renderer–Scene integration tests:** real Scene triangle rendering, transform/material/camera updates, visibility, active-camera fallback, recycled full entity IDs, resource cleanup, PBR material/light and declarative toon/advanced-material options crossing the bridge, Scene directional/point lights with inactive filtering and attenuation, render-component JSON round trips including toon/advanced materials/lights, Scene-driven path tracing, and animation-driven CPU-skinned triangle rendering with visibility, resource cleanup, invalid-index, ambiguous-component, and unsupported-serialization coverage.
- **Editor unit tests:** real Scene selection, naming, transform/hierarchy/component edits, undo/redo, invalid-input and cycle rejection, stale entity versions, persistent settings, Scene save/load (including render components), and controller lifetime.
- **Animation editor unit tests:** in-memory Transform clip creation/rename/removal, duration/looping changes, ordered position/rotation/scale keyframe commands, validation and rollback, undo/redo branching, real Scene pose previews, direct animator interoperability, optional-channel preservation, and stale/recycled entity rejection.
- **Gameplay unit tests:** real core-Input-driven Scene Transform movement, normalized diagonal/vertical and local-space motion, delta clamping, disable/remove lifecycle, invalid input/settings, missing transforms, stale/recycled IDs, and batch rollback.
- **Scripting unit tests:** real Lua 5.4 source/file execution and global calls, restricted-library checks, Scene entity/position bindings, syntax/runtime/file errors and stack recovery, invalid coordinates/entities, missing transforms, recycled IDs, unbound scenes, and runtime/Scene lifetime.
- **Optional desktop integration:** GLFW initialization, window creation, close requests, and real key/mouse/cursor callback translation only when windowing is enabled and a display is available. Otherwise the test is skipped with an explanation.

The window test returns CTest's configured skip code (`77`) and prints the reason for a skip. CTest therefore reports it as **Skipped**, rather than as a passing window test. CI logs should still be reviewed for unexpected skips.

## Tests not yet implemented

There are currently no Vulkan renderer/device/swapchain, ImGui/docking/windowed-editor or visual-animation-timeline, prefab-asset-serialization, arbitrary-future-component-codec, advanced-physics (advanced joint types/character controllers/automatic Scene synchronization), automatic-retargeting/root-motion/GPU-renderer-integration/skeletal-scene-codecs, skeletal-clip-authoring, VFX Scene/renderer or GPU-particle validation, audio-editor/hardware-playback, advanced script lifecycle/asset integration, UI, networking, asset-pipeline, project-packaging, hardware-renderer, editor-capture, or screenshot tests. Their absence is a known limitation, not a successful validation. The implemented hierarchy, in-memory prefab, initial physics and explicit Scene physics bridge, transform-animation, CPU skinning, skeletal playback, blending/retargeting, animation graphs, deterministic CPU VFX, audio streaming/mixing/null-device, audio–Scene bridge, CPU software-renderer with original toon shading and the IllusionRP-inspired native material/OIT/post-processing/path-tracing slice, headless editor-controller, headless animation editor, gameplay movement, and initial Lua scripting scopes have the tests listed above. The pinned reference-only HLSL/C# snapshots are documentation/provenance artifacts, not GPU test coverage. The renderer demos' PPM/PNG captures are verified software-render output, not hardware or editor screenshots.

## Adding tests

1. Add a focused test source under `tests/unit/` or `tests/integration/`.
2. Register it in the corresponding CMake test list.
3. Use real public APIs and temporary directories for file tests.
4. Avoid global state and external services.
5. Run the test in both normal and sanitizer configurations where supported.
6. Document any platform-only skip and the reason.

## Future comprehensive validation

The planned Sakura Test World will exercise multiple meshes, materials, lights, cameras, animation, physics, audio, particles, scripts, UI, scenes, and prefabs. Automated renderer validation, asset import, script execution, packaging, runtime launch, and screenshot capture will be added only with real implementations. Hardware and software-rendering runs will be recorded separately.
