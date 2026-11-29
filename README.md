# SakuraEngine

SakuraEngine is a C++20 / Vulkan 1.2 anime game engine and **StudioCherno/Walnut Dear ImGui Docking IDE** (`SakuraWalnutEditor`), integrated with **Wicked Engine's anime character, ECS, animation, VFX, visual ShaderGraph, 3D spatial audio & formant lip-sync, embedded Lua 5.4 scripting, POSIX UDP multiplayer networking, and `.sakupak` archive/packaging systems**.

---

## StudioCherno/Walnut Editor & Anime VFX Showcase

### 1. StudioCherno/Walnut Anime Studio IDE (`SakuraWalnutEditor` — `1920x1080`)
Full Dear ImGui Docking workspace built on `Walnut::Application`, `Walnut::Layer`, and `Walnut::Image` featuring **Scene Hierarchy**, **Live 3D Anime Viewport** (with Wicked SpringBone/Collider/LookAt gizmos, star sparks & sakura petals), **Inspector** (with live Audio Formant Lip-Sync `Aa/Ih/Ou` viseme meters & AAA Anime shading controls), **Content & Asset Browser** (with live rendered asset thumbnails), **Console & Lua 5.4 REPL**, and **Project, `.sakupak` Packaging & UDP Multiplayer Replication**.

![Walnut Editor Main Workspace](docs/renders/05_walnut_editor_main_workspace.png)

### 2. Visual Anime ShaderGraph Node Editor & Audio Lip-Sync Sequencer (`1920x1080`)
Dedicated ShaderGraph & Sequencer workspace featuring interactive node-based anime material authoring (`CelestialHair_KajiyaAngelRing`, `SakuraToonSkin_SDF`, `SpiritKatana_VoronoiAura`), cubic Bezier pin links, live-rendered Toon Preview Sphere, automatic **GLSL 450 fragment shader compilation**, and a multi-track **Animation & Real-Time Audio Formant FFT Sequencer**.

![Walnut ShaderGraph and Sequencer](docs/renders/06_walnut_shadergraph_and_sequencer.png)

### 3. AAA Anime Shading, VFX & Manga Speed-Lines Showcase (`1280x720` 2x2-SSAA)
Demonstrates **2D SDF Face Threshold Shadows**, **Stencil See-Through Eyes/Brows over Hair Bangs**, **Screen-Space Hair-to-Face Cast Fringe Shadows**, **Kajiya-Kay Dual-Shift Hair Sheen**, **EmittedParticleSystem** 4-point anime star sparks & sakura blossoms, **HairParticleSystem** wind-swaying shrine meadow, **RibbonTrail** spirit slash, and **Radial Manga Speed-Lines**.

![Anime VFX and Speedlines Showcase](docs/renders/07_anime_vfx_speedlines_showcase.png)

### 4. Core Wicked Anime Rendering & Frame-Graph Breakdown (`SakuraStudioCLI`)

| Hero Showcase (AgX + RibbonTrail) | Expressions & Humanoid `LookAt` |
| :---: | :---: |
| ![Hero Showcase](docs/renders/01_sakura_hero_showcase.png) | ![Expressions Portrait](docs/renders/02_wicked_expressions_portrait.png) |
| **Sunset Wind + SpringBones + Colliders** | **4-Panel Frame-Graph & Editor Gizmo Breakdown** |
| ![Sunset Wind Action](docs/renders/03_sunset_wind_springbones_action.png) | ![Engine Breakdown](docs/renders/04_engine_framegraph_breakdown.png) |

---

## Engine & Editor Architecture

### 1. StudioCherno/Walnut Editor (`include/sakura/editor/`, `third_party/walnut/`)
- Built on **[StudioCherno/Walnut](https://github.com/StudioCherno/Walnut)** (`Walnut::Application`, `Walnut::Layer`, `Walnut::Image`, `Walnut::Timer`, `Walnut::Input`, `Walnut::Random`, and embedded `Roboto-Regular` typography) paired with **Dear ImGui 1.93 Docking** (`DockBuilder`).
- **8 Dockable Panels**:
  - **Scene Hierarchy**: Entity tree with parent-child parenting, search filter, entity creation/deletion, and `UndoHistory` (`Ctrl+Z` / `Ctrl+Y`).
  - **3D Anime Viewport**: Real-time `Walnut::Image` viewport with Play/Pause/Step, Move/Rotate/Scale gizmo modes, Wicked collider/spring/lookAt overlays, and particle burst controls.
  - **Inspector**: Live editing of `TransformComponent`, VRM `ExpressionComponent`, real-time audio formant visemes (`Aa`, `Ih`, `Ou`), AAA Anime render features, and `SpringPhysics` / `WeatherComponent` / `ForceField` parameters.
  - **ShaderGraph Node Editor**: Visual node canvas with cubic Bezier wires, live toon preview sphere, and real-time **GLSL 450** code generation.
  - **Content & Asset Browser**: Live-rendered material/shader/mesh/audio/script/VRM thumbnails and asset importer diagnostics.
  - **Animation & Audio Lip-Sync Sequencer**: Keyframe diamonds across `Translation`, `Rotation (Slerp)`, `Expression`, and `SFX/Emitter` tracks, plus live 3D audio mix waveform & Formant FFT spectrum histogram.
  - **Console & Lua 5.4 REPL**: Color-coded `wi::backlog` subsystem filter (`All`, `Lua`, `Audio`, `Net`, `Pak`) and interactive Lua 5.4 execution bar.
  - **Project, Packaging & Network**: One-click `.sakupak` archive builder and live localhost UDP server/client replication telemetry.

### 2. Wicked ECS, Keyframe Animation, Armatures & VRM Retargeting (`ECSAnimation.hpp`)
- Cache-friendly sparse-set `ComponentManager<T>` (`wi::ecs` style) managing `NameComponent`, `TransformComponent`, `HierarchyComponent`, `ArmatureComponent` (LBS skinning matrices), `AnimationDataComponent`, and `AnimationComponent`.
- Multi-track keyframe evaluation (`Step`, `Linear`, `CubicSpline`, quaternion `slerp`) driving transforms, VRM expressions, particle emitter bursts, and 3D sound cues, plus **proportion-aware VRM Humanoid Animation Retargeting** and command-pattern `UndoHistory`.

### 3. VFX, Weather & AAA Anime Rendering (`VFXSystem.hpp`, `SoftwareRenderer.hpp`)
- **`EmittedParticleSystem`** (`wi::EmittedParticleSystem` port): Sakura petal canopy, 4-point star spirit sparks, and celestial aura emitters with `WeatherComponent` wind waves, `ForceFieldComponent` point/plane attractors & vortices, depth-plane bounce, and camera distance sorting.
- **`HairParticleSystem`** (`wi::HairParticleSystem` port): Procedural wind-swaying grass and blossom-meadow strands around the shrine stage.
- **AAA Anime Rendering Upgrades**:
  - **2D SDF Face Threshold Shadows**: Nose/cheek shadow transitions driven by horizontal head-local light angle `(F·L, R·L)` eliminating harsh geometric face polygon creases.
  - **Stencil See-Through Eyes & Eyebrows**: Controlled blend of anime irises, highlights, and brows through overlapping front hair bangs.
  - **Screen-Space Hair-to-Face Cast Fringe Shadows**: Depth-offset directional screen-space fringe shadow tinted onto forehead/face skin.
  - **Kajiya-Kay Dual-Shift Hair Sheen**: Primary specular angel-ring + secondary color-shifted sheen band.
  - **Manga Post-FX**: Optional radial anime action speed-lines, halftone shadow screentones, and impact frames.

### 4. Visual Anime ShaderGraph & GLSL 450 Compiler (`ShaderGraph.hpp`)
- Directed acyclic node graph supporting `Texture2D`, `ColorConstant`, `FloatParam`, `UVCoord`, `WorldNormal`, `ViewDirection`, `LightDirection`, `Time`, `VoronoiNoise`, `MathOp`, `ToonRamp2Stage`, `FresnelRim`, `SdfFaceMask`, `KajiyaHairShift`, `MatCapSample`, and `OutputAnimeMaterial`.
- Cycle-detecting topological sort, software preview sphere evaluator, and clean **Vulkan GLSL 450** shader code emitter.

### 5. 3D Spatial Audio & Real-Time Formant Lip-Sync (`AudioSystem.hpp`)
- RIFF/WAVE PCM16 & Float32 importer/exporter, procedural voice/katana-slash/shrine-koto synthesizers, submix buses (`SoundEffect`, `Music`, `Voice`, `Ambience`), 3D distance attenuation, stereo pan, Doppler pitch shift, and Schroeder 4-comb + 2-allpass reverb.
- **Real-Time Voice Formant Lip-Sync**: Sliding-window Hann DFT formant analyzer mapping `F1` (`250–950 Hz`) and `F2` (`950–2900 Hz`) energy directly onto VRM 1.0 `Aa`, `Ih`, `Ou`, `Ee`, and `Oh` mouth visemes.

### 6. Embedded Lua 5.4 Scripting & Coroutines (`LuaScripting.hpp`)
- Full **Lua 5.4.7** VM (`third_party/lua/`) integrated with Wicked Engine's `wiLua_Globals` coroutine scheduler (`runProcess`, `waitSeconds`, `signal`, `waitSignal`, `killProcesses`) and C++ engine bindings (`CreateEntity`, `SetEntityPosition`, `SetExpressionWeight`, `SetWindSpeed`, `PlayAnimation`, `BurstParticles`, `PlaySound3D`, `SendNetworkEvent`, `backlog_post`).

### 7. POSIX Non-Blocking UDP Multiplayer (`Networking.hpp`)
- Real non-blocking POSIX UDP `NetworkSocket` (`wi::network` style), binary `PacketWriter`/`PacketReader` with `SAKU` magic & CRC16 validation, ping/pong RTT telemetry, RPC event messaging, and 60 Hz avatar transform/expression/animation state replication.

### 8. Wicked `Archive`, Asset Importers & `.sakupak` Packager (`AssetPackaging.hpp`)
- Binary `Archive` serializer (`wi::Archive` port) with RLE/LZ-lite lossless compression, FNV-1a 64-bit integrity hashing, and C/C++ header embedding export.
- Dependency-free **OBJ Importer** (with automatic smooth-averaged outline normals across UV seams for gapless anime inverted-hull outlines) and **glTF 2.0 / GLB / VRM 0.0 & 1.0 Importer**.
- Standalone **`.sakupak` PackageBuilder** bundling project settings, VRM models, ShaderGraphs, Lua scripts, WAV audio, animations, and meshes into a verified single-file archive.

---

## Build & Run

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure -V

# Capture the StudioCherno/Walnut Editor workspaces + Anime VFX Speed-Lines showcase:
./build/SakuraWalnutEditor --capture-suite docs/renders

# Render the 4 core Wicked Anime Studio CLI showcase shots:
./build/SakuraStudioCLI --render-suite docs/renders
```

---

## Project Layout

```text
include/sakura/core/       aligned GPU std140 contracts, math/quaternion types, scene data
include/sakura/anime/      Wicked Engine VRM 0.0/1.0, expressions, humanoid LookAt/IK, spring physics
include/sakura/engine/     ECS/animation, VFX, ShaderGraph, 3D audio/lip-sync, Lua 5.4, UDP net, packager
include/sakura/editor/     StudioCherno/Walnut Dear ImGui Docking Anime IDE (SakuraEditorLayer)
include/sakura/renderer/   multi-threaded C++20 HDR/SDF-face/see-through-bangs/VFX/AgX renderer
src/                       core, anime, engine subsystems, Walnut editor, Studio CLI, and Vulkan 1.2 backend
third_party/               StudioCherno/Walnut, Dear ImGui 1.93 (docking), and Lua 5.4.7
shaders/                   GLSL 450 shaders (MToon/Wicked Cartoon, SDF face, capsule shadows, Sobel, AgX)
tests/                     comprehensive test suite covering all core, anime, engine, and Walnut editor systems
docs/renders/              rendered 1920x1080 Walnut Editor & 1280x720 2x2-SSAA engine showcase PNGs
```
