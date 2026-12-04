# SakuraEngine

**A stylized 3D game engine, its studio IDE, and a reference renderer that can draw the same frame
without a GPU.** C++20 · Vulkan 1.3 · Windows, Linux, macOS.

[![CI](https://github.com/Jacinth-19/SakuraEngine/actions/workflows/ci.yml/badge.svg)](https://github.com/Jacinth-19/SakuraEngine/actions/workflows/ci.yml)
— built and tested on `ubuntu-24.04` (GCC), `windows-2022` (MSVC) and `macos-latest` (AppleClang).

![SakuraEngine hero frame](docs/renders/00_sakura_live_showcase.gif)

| | |
| --- | --- |
| **Version** | `0.10.10` |
| **Build** | Linux x86_64 (GCC 13) · Windows x64 (MSVC 2022) · macOS arm64 (AppleClang) — built and tested in [GitHub Actions](https://github.com/Jacinth-19/SakuraEngine/actions) · Android APK built, installed and launched on an emulator there · the **game template** built, run and packaged on all three desktop platforms |
| **Tests** | 33 test functions, 5 300 lines, `SakuraEngine v0.10.10 ALL tests passed` on all three desktop platforms |
| **GPU** | No Vulkan ICD in the build environment: every shader is *compile-verified* (glslang) and mirrored by a tested CPU implementation. Nothing here has run on a device. |
| **Code** | 56 headers · 63 implementation files · ~58 000 lines · 31 shaders · 44 rendered captures + a showcase GIF · one game template |

## Media

| | |
| :---: | :---: |
| ![Volumetrics, caustics and planar reflections](docs/renders/44_volumetrics_caustics_reflections.png) | ![The Vermilion Slab title screen](docs/renders/31_ui_title_vermilion_slab.png) |
| **The game**, drawn by the CPU reference renderer at 1280×720: cloud deck, caustics, planar reflection | **The studio**, Vermilion Slab theme: RmlUi screens inside the engine's own UI layer |

And the one that is not a capture:

![The debug APK on a real handset, 1 December 2026](docs/media/android-phone-first-run.jpg)

**The APK on a handset** (1 December 2026). It launches: the native library loads, the activity starts and
the window presents — the torii posts are there as vertical strips. The frame is wrong: horizontal banding,
shifted hues, a picture that reads as garbage. The renderer is not the suspect, because every capture above
comes from the same code and is correct; the suspect is the window-buffer blit, which assumed a 32-bit
surface. It now asks for `RGBA_8888`, converts when a device hands back `RGB_565` anyway, refuses formats it
does not understand, and logs `window buffer WxH format= stride=` once per run, into logcat *and* into the
app's own `sakura-boot.log`.

The emulator answers `window buffer 1920x1080 format=1 stride=1920` — format 1 is `RGBA_8888`, the one case a
four-byte copy was always right for, which is why this only ever broke on hardware. Waiting on a phone to
answer the same question:

```sh
adb shell run-as dev.sakura.engine cat files/sakura-boot.log | grep "window buffer"
```

Until that line comes back, the honest Android row is *launches and presents, does not draw correctly on this
handset*.

## Get a build

**[Download the latest release](https://github.com/Jacinth-19/SakuraEngine/releases/latest)** — every tag
publishes Linux, Windows, macOS and Android builds with `SHA256SUMS.txt`; every push publishes the same
archives as workflow artifacts (7-day retention):

| Platform | Artifact | Notes |
| --- | --- | --- |
| Linux x86_64 | `.tar.gz` | unpack anywhere, run `SakuraWalnutEditor`; assets travel with the binary |
| Windows x64 | `.zip` | includes the C++ runtime DLLs; no installer, no registry keys |
| macOS arm64 | `.zip` | `Sakura Studio.app`, unsigned — Gatekeeper warns until you codesign it |
| Android | `.apk` (debug-signed) | installs and runs on an emulator in CI: CPU reference renderer presented through the native window; the opt-in Vulkan swapchain creates a real `VkSurfaceKHR` and presents, then crashes (see below) |
| Any platform | `-template.zip` | the game template source: copy `minimal-game/`, run `cmake --preset linux\|windows\|macos`, build, `cpack` |

```bash
git tag v0.10.10 && git push origin v0.10.10   # rebuilds everything and attaches it to a release
```

## Start a game

`templates/minimal-game` is a working game, not a scaffold: a fixed-timestep loop, a `Game` class with
update and render separated, the showcase scene, PNG output, and per-platform presets and packaging.

```bash
cp -r templates/minimal-game ~/my-game && cd ~/my-game
cmake --preset linux && cmake --build --preset linux
./build/linux/MinimalGame --frames 4 --size 960x540 --output captures
cd build/linux && cpack           # -> MinimalGame-0.1.0-Linux.tar.gz, assets beside the binary
```

`windows` and `macos` are the same three commands; macOS produces a `.app` inside a zip, Windows a zip with
the C++ runtime next to the `.exe`. CI builds, **runs** and packages the template on all three desktop platforms on every
push, and runs the *packaged* copy from an extracted tree while it is at it — a template that compiles but does
not run would be a dead link with extra steps. See `templates/README.md` for what it is and is not.

## What it is

- **An anime renderer** with two implementations of the same maths: a Vulkan 1.3 path (`shaders/`,
  `src/vulkan/`) and a multithreaded C++ path (`SoftwareRenderer`) that produces the captures in
  `docs/renders/`. The CPU path is the reference; the shaders are its port. That is why a capture can
  be trusted to show what the engine computes — and why "one model, CPU + GLSL" is a testable claim
  rather than a slogan.
- **A studio** (`SakuraWalnutEditor`): ImGui/Walnut docking, node graphs for shaders and dialogue, an
  8-screen RmlUi game-UI suite, paint/scatter, undo/redo, Tracy profiling, an adaptive-quality governor.
- **An engine core** with the systems a vertical slice needs: ECS, Jolt physics, skeletal animation and
  IK, hair/jiggle, audio with a real hardware device, navmesh AI, Lua 5.4 scripting, terrain streaming,
  packaging (`.sakupak`, APK/IPA, LiveUpdate), and a tested RUDP netcode library.

## Quick start

Everything is vendored in `third_party/` — no package manager, no submodules.

### Linux (the verified target)

```bash
sudo apt install build-essential cmake ninja-build libvulkan1 mesa-vulkan-drivers
# optional: Vulkan demo + SPIR-V shader compilation
sudo apt install libglfw3-dev glslc

cmake --preset linux-release
cmake --build --preset linux-release -j
ctest --test-dir build/linux-release --output-on-failure
./build/linux-release/SakuraWalnutEditor            # the studio
./build/linux-release/sakura_core_tests             # the suite, directly
```

### Windows

```powershell
cmake --preset windows-msvc            # Visual Studio 2022, x64 -> build\windows-msvc\SakuraEngine.sln
cmake --build --preset windows-msvc-release
ctest --preset windows-msvc-release
```

### macOS (Apple Silicon or universal)

```bash
brew install molten-vk vulkan-headers vulkan-loader shaderc
cmake --preset macos-arm64
cmake --build --preset macos-arm64 -j
ctest --preset macos-arm64
```

Vulkan on macOS runs on Metal through MoltenVK; the instance requests the portability extensions the
platform layer declares, so the same SPIR-V shaders work unchanged. Full per-platform detail, packaging,
signing and notarisation: **[`docs/PLATFORM_DEPLOYMENT.md`](docs/PLATFORM_DEPLOYMENT.md)**.

Without `libglfw3-dev` + `glslc` the build still succeeds: `SakuraEngine`, the shader target and the
Vulkan demo are skipped, and the studio, CLI, tests and software renderer are built — which is exactly
what this repository's CI does (`cmake --preset ci`).

## What works today

| Area | State | Proof |
| --- | --- | --- |
| Anime shader stack: cel shading, SDF face shadows, hair cards, outlines | **Runs** | [gallery](docs/GALLERY.md), captures 05–14, 25, 30 |
| Sky model: clocked sun/moon, stars, volumetric clouds, caustics, planar reflections | **Runs (CPU) / compiles (GPU)** | captures 43, 44 |
| Post stack: GTAO, bokeh DOF, motion blur, TAA, FXAA, SSR, height fog + light shafts | **Runs (CPU) / compiles (GPU)** | captures 38, 42 |
| Content: PBR materials, IBL, lightmap bake, virtual textures, decals, Gerstner water | **Runs (CPU) / compiles (GPU)** | captures 39–41 |
| Studio IDE: workspaces, node graphs, RmlUi suite, gizmos, undo/redo, profiling | **Runs** | captures 13–17, 21–24, 31–36 |
| Animation: posing, IK, jiggle chains, state machine, retargeting, expressions | **Runs** (retargeting: tested) | captures 05–14, 30 |
| Audio: hardware device (miniaudio), mixer/submixes/reverb, 3D panning, WAV/Ogg, FFT lip-sync | **Runs** | editor runtime, `AudioSystem` |
| Physics: Jolt rigid bodies, character controller, soft body, SPH, vehicle | **Runs** (solvers: tested) | capture 41 |
| Gameplay: ECS, navmesh A*, Lua scripting, dialogue/VN director, living-world NPCs | **Runs** | captures 18–20, 23 |
| Tooling: shader-graph codegen, asset packaging, LiveUpdate mounts, APK/IPA writers | **Runs** | `testV080…`, `testV010Defold…` |
| Netcode: reliable UDP, delta snapshots | **Tested, not wired into a game mode** | `testV010ReliableUdpAndSnapshots` |
| Platform layer: OS/arch, asset discovery, user data, loader probing, deployment checklist | **Runs** | `testV0108Platforms` |

The full, unflattering version — including what is only *tested* and what is not implemented at all — is
**[`docs/FEATURE_AUDIT.md`](docs/FEATURE_AUDIT.md)**.

## What is not true yet

- **No GPU execution.** There is no Vulkan ICD in this environment. Shaders compile through glslang and
  the maths is mirrored by unit-tested CPU functions; the `VulkanRenderer` is compile-verified only.
- **One renderer, not three.** Wicked Engine ships DX12, Vulkan and Metal. This ships Vulkan 1.3 (plus
  MoltenVK on macOS). DX12 and native Metal are open.
- **No MSAA**, by decision: the outline is a 3×3 Sobel post-pass, so multisampling cannot reach it, and
  ~17 attachments would each have to be resolved.
- **Netcode is a library.** The protocol is tested on loopback; no game mode opens a session, and there
  is no client prediction.
- **Animation clips are evaluated in the ECS layer, but the demo rig poses procedurally.** No authored
  `.glb` clip is played in the viewport yet.
- **CI reaches the headless build, not the interactive demo.** The runners have no GPU, and the Linux
  runner has no `glslc`, so CI builds the object-library path and runs the full suite; the GLFW demo
  window and the SPIR-V shader compile are exercised only on a developer machine with the Vulkan SDK.
- **Android runs on an emulator, not a phone.** The `android-emulator` job boots an API 30 x86_64 AVD,
  installs the APK, starts the native activity and asserts that `android_main` ran, that the engine logged
  its platform line and that a present path was recorded; it posts the evidence (the app's boot log,
  logcat, ActivityManager's exit reason and screenshots) as a commit comment. That is a software GPU
  (SwiftShader), not a handset. A handset ran it on 1 December 2026: it launched and presented, and the
  frame was wrong — see [Media](#media). The window-buffer blit now requests `RGBA_8888`, converts if the
  device hands back `RGB_565`, and logs the format it received; that fix is unverified until a device
  reports the line.
- **The template has no Android project.** `templates/minimal-game` builds and runs on Linux, Windows and
  macOS in CI; turning it into an APK still means adding a shared-library target, a Gradle project and a
  present path of your own — `templates/minimal-game/README.md` says what that takes and points at the
  engine's own `android/` project as the reference.
- **The Android Vulkan path creates a real surface and swapchain, and cannot yet put a pixel through it.**
  `src/android/AndroidVulkanPresenter.cpp` gets a `VkSurfaceKHR` from the `ANativeWindow`
  (`VK_KHR_android_surface`), picks a device by present support and builds a swapchain — the emulator logs
  `presenting through Vulkan: SwiftShader Device (Subzero)`. The upload then fails on that driver: it hands
  back a staging mapping (`0x810000` for 8 294 400 bytes) whose first page is not mapped, so writing the
  frame through it was a SIGSEGV. It is now probed first, the failure is logged, and the app falls back to
  the window-buffer blit and keeps drawing instead of dying. It remains opt-in
  (`adb shell setprop debug.sakura.present vulkan`) and unverified on a real driver. The GPU/GLSL renderer is
  still not ported to Android at all.
- **The Windows and macOS rows are build-and-test facts, not play-tests.** Both platforms compile the
  engine, link the binaries and pass all 33 suites in CI. Nobody has launched the editor on either,
  because there is no GPU behind those runners.

## How it is built

```
include/sakura/          core · platform · anime · renderer · engine · editor · vulkan
src/                     the same tree, plus cli/ (SakuraStudioCLI) and main.cpp (Vulkan demo)
shaders/                 GLSL 450/460 -> SPIR-V at build time
tests/CoreTests.cpp      33 test functions, one per feature round
docs/                    parity audits, deployment, gallery, architecture, per-system design notes
cmake/, CMakePresets.json platform detection, presets, bundles, packaging
```

Two ideas hold the codebase together:

1. **The CPU path is the reference.** Every visual feature is a pure function in `include/sakura/renderer/`
   (`animeSkyRadiance`, `marchCloudLayer`, `causticAt`, `gtaoOcclusion`, `fxaaFilter`, …) with a unit
   test, and the shader is its port — so a capture and the game cannot disagree about the maths.
2. **Platform differences are data.** `src/platform/Platform.cpp` answers where assets are, which Vulkan
   loader to try and what a shipped build needs per OS; `cmake/SakuraPlatform.cmake` applies build and
   packaging policy. No `#ifdef` soup in the renderer.

Subsystem map and repository layout: [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md).

## Studio and captures

```bash
# the studio
./build/linux-release/SakuraWalnutEditor

# the reference renderer / image suite
./build/linux-release/SakuraStudioCLI --render-suite docs/renders

# regenerate the per-round captures
./build/linux-release/SakuraWalnutEditor --capture-atmosphere docs/renders   # clouds, caustics, mirrors
./build/linux-release/SakuraWalnutEditor --capture-car-sky    docs/renders   # soft particles, sky, car
./build/linux-release/SakuraWalnutEditor --capture-screenspace docs/renders  # FXAA, contact shadows, SSR
./build/linux-release/SakuraWalnutEditor --capture-pbr        docs/renders   # materials, IBL, mirror
```

| | | |
| :---: | :---: | :---: |
| ![Volumetrics, caustics and planar reflections](docs/renders/44_volumetrics_caustics_reflections.png) | ![Car, sky and soft particles](docs/renders/43_car_sky_softparticles.png) | ![Screen-space effects](docs/renders/42_screen_space_effects.png) |

Every frame ever rendered by this repository (44 captures): [`docs/GALLERY.md`](docs/GALLERY.md).

## Documentation

| Document | What is in it |
| --- | --- |
| [`docs/FEATURE_AUDIT.md`](docs/FEATURE_AUDIT.md) | Every feature against four states: runs, tested-but-unwired, compile-only, open |
| [`docs/WICKED_PARITY.md`](docs/WICKED_PARITY.md) | Per-round parity audit against Wicked Engine's `features.txt`, with what is not true |
| [`docs/PLATFORM_DEPLOYMENT.md`](docs/PLATFORM_DEPLOYMENT.md) | Windows / Linux / macOS build, packaging, signing; how Wicked does it |
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | Subsystem map, headers, repository layout |
| [`docs/GALLERY.md`](docs/GALLERY.md) | All 44 captures, grouped by release |
| [`docs/RELEASES.md`](docs/RELEASES.md) | Feature history, one section per round |
| [`docs/SHADER_PIPELINE.md`](docs/SHADER_PIPELINE.md) · [`docs/GPU_MEMORY_AND_TEXTURE_IMPORT.md`](docs/GPU_MEMORY_AND_TEXTURE_IMPORT.md) · [`docs/UI_ART_DIRECTION.md`](docs/UI_ART_DIRECTION.md) · [`docs/HAIR_AND_ADAPTIVE_QUALITY.md`](docs/HAIR_AND_ADAPTIVE_QUALITY.md) · [`docs/DEEPENING_PASS.md`](docs/DEEPENING_PASS.md) · [`docs/EDITOR_PARITY.md`](docs/EDITOR_PARITY.md) · [`docs/DEFLOLD_DEPLOYMENT.md`](docs/DEFLOLD_DEPLOYMENT.md) | System design notes |

## Release history

| Version | What landed |
| --- | --- |
| `0.10.10` | A **game template** that is built, run and packaged on Linux, Windows and macOS in CI and shipped in the release; the APK installed and launched on an emulator (window-buffer default, opt-in Vulkan swapchain); desktop archives and checksums attached to the release |
| `0.10.9` | Three platforms built and tested in CI, a first Android APK, and a release pipeline: CPack archives for Linux/Windows/macOS on every push, a GitHub Release on a `v*` tag, checksums included |
| `0.10.8` | Platform layer: Windows/Linux/macOS presets, asset discovery, loader probing, deployment checklist, MoltenVK portability instance flags, bundles and packaging |
| `0.10.7` | Volumetric clouds as a height-field march, caustics centred on their own mean, exact planar reflections |
| `0.10.6` | Soft-particle second pass, a clocked anime sky (`animeSky`), a watertight 840-vertex sports car |
| `0.10.5` | FXAA pinned by a CPU port, contact shadows, general SSR; MSAA rejected with an argument |
| `0.10.4` | Solvers move geometry: ragdoll skinning, lattice soft body, vehicle rig, mesh-surface emission |
| `0.10.3` | The content layer: procedural material maps, one environment map, lightmap bake reaching the shader |
| `0.10.2` | GPU post-fx chain (GTAO, bokeh DOF, TAA), water plain, projected decals, light shafts |
| `0.10.1` | Parity post + simulation stack: fog, water, decals, VT page table, soft body, ragdoll, SPH, vehicle |
| `0.10.0` | Vermilion Slab UI art direction, VMA sub-allocation, BC7/RDO texture import, Defold-parity deployment |
| `0.9.x` | Hair cards and adaptive quality, CJK glyphs, APK/IPA containers, SMTP-over-TLS crash delivery |
| `0.8.0` | 73-node URP shader graph, 13 flipbook VFX atlases, sun flare, living-world NPCs |
| `0.7.0` | First playable slice: “Sakura Shrine Arena” (combat, HUD, localization, cutscenes) |
| `0.6.0` | Studio IDE, `imnodes` graph editors, 8-screen RmlUi suite, 3-heroine VRM party |
| `0.5.0` | Vulkan 1.3 RHI, meshlets, CSM, DDGI, clustered lights, path tracer + SVGF, VRS, HDR10 |

Details per round: [`docs/RELEASES.md`](docs/RELEASES.md).

## Third-party

Vendored under `third_party/` (all permissively licensed, see each directory): Vulkan-Headers 1.3,
volk, VulkanMemoryAllocator 3.2.1, Jolt Physics v5, RmlUi 6.2, Lua 5.4.7, yaml-cpp 0.8.0, Tracy
Profiler v0.11.1, Dear ImGui, imnodes, StudioCherno/Walnut, miniaudio, stb, bc7enc_rdo, Noto Sans
subsets and Phosphor Icons (SIL OFL 1.1). No license file for the engine itself has been chosen yet;
the third-party licenses in `assets/` and `third_party/` are the ones that currently apply.
