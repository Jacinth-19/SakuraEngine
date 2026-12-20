# Sakura Engine

Sakura Engine is an original, modular C++20 game-engine project. Its goal is a complete, extensible 3D game-development platform with a professional editor, Vulkan rendering, gameplay systems, asset tools, and automation—not a collection of disconnected demos.

## Current milestone

This repository is at the **Phase 1 foundations plus initial scene, physics, transform-animation, and audio vertical slices** milestone. The implementation provides the core application lifecycle, logging, type-safe events, input state, configuration persistence, platform utilities, an optional GLFW window/input backend, EnTT-backed scene entities with `Name`/`Transform`/`Parent` components, versioned JSON serialization, parent hierarchies, in-memory nested prefabs, a Jolt-backed rigid-body world with shapes, collision masks, fixed stepping, forces, and raycasts, keyframed Transform animation with Scene write-back, and an initial WAV/mixer/spatialization module with an optional miniaudio playback device. The build and CTest pipeline are part of the foundation. Headless core, scene, physics, scene integration, animation, audio, and sanitizer tests are verified; desktop GLFW execution requires a graphical session and platform development packages. Audio hardware playback has not been validated.

The renderer, editor, prefab asset serialization/full component codecs, skeletal animation/animation graphs, audio streaming and scene/editor integration, scripting, UI, VFX, AI, networking, agent protocol, and packaging pipeline are **not implemented yet**. The initial physics module does not yet include constraints, character controllers, physics serialization, or automatic scene synchronization. See [ROADMAP.md](ROADMAP.md) for the ordered plan and [ARCHITECTURE.md](ARCHITECTURE.md) for module boundaries.

No claim in this repository should be read as validation of an unimplemented subsystem or of hardware that was not tested.

## Quick start

Requirements: Git, a C++20 compiler, and CMake 3.24 or newer.

```sh
cmake -S . -B build -G Ninja \
  -DSAKURA_ENABLE_WINDOWING=OFF \
  -DSAKURA_BUILD_TESTS=ON \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

The headless option builds and tests the platform-independent core, scene, physics, transform-animation, and audio code without GLFW. Audio's null backend is testable headlessly; default hardware playback requires platform audio support. For a desktop build with window support, install the platform dependencies listed in [BUILDING.md](BUILDING.md) and omit that option.

## Architecture at a glance

| Module | Purpose | Current status |
| --- | --- | --- |
| SakuraCore | Lifecycle, logging, events, input, configuration, platform and window abstraction | Foundation implemented; tests in `tests/` |
| SakuraRenderer | Vulkan/OpenGL rendering and render graph | Planned |
| SakuraScene | EnTT entities, Name/Transform/Parent, JSON scenes, hierarchies and in-memory prefabs | Vertical slice implemented; prefab asset serialization planned |
| SakuraEditor | Docked visual editor and runtime data editing | Planned |
| SakuraPhysics | Jolt rigid bodies, collision masks, fixed stepping and raycasts | Initial implementation and tests; advanced features planned |
| SakuraAnimation | Keyframed Transform clips, interpolation and Scene playback | Initial implementation and tests; skeletal animation/graphs planned |
| SakuraAudio | WAV I/O, spatial mixing, and miniaudio playback | Initial slice and tests; hardware playback unverified |
| SakuraScripting | Lua gameplay API and script lifecycle | Planned |
| SakuraAssetPipeline | Import, GUIDs, caching and dependencies | Planned |
| SakuraUI / SakuraVFX | Runtime UI and visual effects | Planned |
| SakuraAI / SakuraNetworking | Gameplay AI and multiplayer foundations | Planned |
| SakuraBuild | Project packaging and deployment | Planned |

Dependencies flow inward toward SakuraCore. Higher-level systems must not include editor or renderer internals to implement basic scene or gameplay behavior. See [ARCHITECTURE.md](ARCHITECTURE.md).

## Documentation

- [AGENTS.md](AGENTS.md) — repository and agent development rules
- [CONTRIBUTING.md](CONTRIBUTING.md) — contribution workflow
- [ARCHITECTURE.md](ARCHITECTURE.md) — architecture and design decisions
- [BUILDING.md](BUILDING.md) — builds, dependencies and offline operation
- [TESTING.md](TESTING.md) — test commands and validation policy
- [ROADMAP.md](ROADMAP.md) — phases, completion criteria and known limitations
- [docs/core-guidelines.md](docs/core-guidelines.md) — core API and lifecycle rules
- [docs/scene-guidelines.md](docs/scene-guidelines.md) — scene format and ECS rules
- [docs/physics-guidelines.md](docs/physics-guidelines.md) — physics API, units and limitations
- [docs/animation-guidelines.md](docs/animation-guidelines.md) — animation clips, playback and limitations
- [docs/audio-guidelines.md](docs/audio-guidelines.md) — audio buffers, WAV I/O, mixing and device limits
- [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) — dependency provenance and licenses

## License

Original project code is available under the MIT License; see [LICENSE](LICENSE). Third-party dependencies retain their own licenses.
