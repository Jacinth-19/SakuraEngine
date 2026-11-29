# SakuraEngine v0.7.0 — Playable Anime 3D Action RPG Engine & Studio IDE (Game #1 "Sakura Shrine Arena" Vertical Slice + Dual-Backend Vulkan/SW RmlUi 6.2 + Capsule Hitboxes & Spring-Arm + VoxelNavGrid A* + ImNodes Studio)

![SakuraEngine Live Production Showcase](docs/renders/00_sakura_live_showcase.gif)

**SakuraEngine v0.7.0** is a C++20 / **Vulkan 1.3** stylized 3D action-RPG game engine, **Playable Game #1 Vertical Slice (*"Sakura Shrine Arena"*)**, hardware-ready global illumination & path-tracing runtime, and **StudioCherno/Walnut x Dear ImGui Docking x `imnodes` Studio IDE** (`SakuraWalnutEditor`). It unites:

- **Playable Game #1 Vertical Slice & Wicked-Parity Gameplay Core (`v0.7.0`)**:
  - **Dual-Backend RmlUi 6.2 (`VulkanRenderer` + `SoftwareRenderer`)**: Shared `RmlGpuDrawStream` (`20-byte` premultiplied `RmlGpuVertex`, `uint32_t` indices, clamped `VkRect2D` scissors, and `stb_truetype` shelf-packed RGBA8 glyph atlases) feeding both `shaders/rmlui_2d.{vert,frag}` inside `VulkanRenderer`'s post-tonemap UI subpass and `SoftwareRenderer` identically, paired with **`CanvasScaler`** (`wi::Canvas` virtual `1920x1080` DPI scaling) and **`LocalizationSystem`** (`wi::localization` multi-language YAML dictionaries in `en`, `ja`, and `es`).
  - **Unified Gameplay Input & 8-Frame Combo Buffer (`GameplayInput`)**: `down`, `press`, `release`, `hold`, 8-frame fighting/action-RPG `consumeBufferedAction`, radial stick deadzones, locked-cursor mouse orbit deltas, YAML action rebinding (`assets/config/input_bindings.yaml`), and Lua 5.4 `input.*` bindings.
  - **Capsule Hitboxes/Hurtboxes, Hit-Stop & Spring-Arm Camera (`CombatAndCamera`)**: Analytical `CapsulePrimitive` segment-segment intersections (`Startup -> Active -> Recovery`), single-hit-per-swing deduplication, hit-stop freeze frames, trauma camera shake, 2-frame B&W impact flash, world-projected enemy HP bars & outlined `FINISHER!` damage popups, and **`ThirdPersonSpringArmCamera`** with soft lock-on and Jolt + SAH BVH anti-clip wall/floor raycasts.
  - **Prefabs, VoxelNavGrid `48x48` A\*, EventBus & `RenderPath` Flow (`GameFlowAndPrefabs`)**: `PrefabRegistry` (`AstralKomainuGuardian`, `CrimsonOniWisp`, `SakuraHealCrystal`, `SpiritSlashProjectile` hierarchical ECS cloning + Lua `scene.Instantiate` + YAML level save/load), **`VoxelNavGrid`** Jolt obstacle voxelization + octile 8-way A\* + Bresenham string-pulling, pub/sub **`EventBus`** (`OnWaveSpawned`, `OnDamageDealt`, `OnEnemyDefeated`, `OnWaveCleared`), **`FadeManager`** (`SakuraCircleIrisWipe`, `DiamondSlashWipe`), and async `JobSystem` **`RenderPathPhase`** state machine (`TitleMenuPath -> LoadingScreenPath -> StageIntroPath -> ActiveArena3DPath -> PauseOverlayPath -> VictoryResultPath`).
- **Studio Tooling & Node-Graph Authoring (`v0.6.0`)**: Interactive **`imnodes`** node-graph editors for **Anime Material ShaderGraphs** and **Branching Visual-Novel / JRPG Dialogue Graphs**, **Tracy Profiler v0.11.1** (`TRACY_ON_DEMAND` + docked Frame Flamegraph), **Phosphor Vector Iconography** (`1,530` `ICON_PH_*` glyphs), and **`yaml-cpp` v0.8.0** asset persistence.
- **Deep AAA Anime Character & Multi-Heroine VRM 1.0 Pipeline (`v0.6.0`)**: **3-Heroine VRM 1.0 Squad Instancing** (`VrmPartyDirector`), **3D-Mesh-Topology 2D EDT Face SDF Baker** (`TopologyFaceSdfBaker`), **Jolt Physics v5 <-> VRM Verlet SpringBone World Collider Bridge**, and YAML-keyframed **ArcSys Foreshortening & Smear-Frame Timelines**.
- **Modern Vulkan 1.3 GPU-Driven RHI & Global Illumination (`v0.5.0`)**: Bindless Descriptor Indexing, Multi-Draw Indirect, `VK_EXT_mesh_shader` **64v/124t Meshlets**, **4-Cascade CSM**, **3-Bounce Monte Carlo Path Tracer + 3-Pass A-Trous SVGF**, **DDGI Octahedral Probes**, **4,096-Light Clustered Forward+**, **`16x16` Adaptive VRS**, **Sparse Virtual Textures**, and **HDR10 `ST.2084 PQ`**.

---

## Playable Game #1 Vertical Slice Showcase (`v0.7.0` — *"Sakura Shrine Arena"*)

### 1. Playable Game #1 Arena Combat: Capsule Hitboxes/Hurtboxes, VoxelNavGrid A\*, Damage Popups & RmlUi HUD (`1920x1080` 2x2-SSAA)
Live combat inside **`ShrineArenaVerticalSlice`**: **Victoria Rubin** executing a buffered `HeavyCrimsonFinisher` against an **Astral Komainu Guardian** construct and **Crimson Oni Wisps**, displaying analytical `CapsulePrimitive` hurtboxes (cyan/gold) & active katana swing capsule (magenta), **`VoxelNavGrid` A\*** path ribbons, world-projected enemy HP bars & outlined `FINISHER! 340` damage numbers, radial speed lines, and the dual-backend **RmlUi 6.2** Combat HUD.

![Playable Game 1 Shrine Arena Vertical Slice Combat](docs/renders/18_game1_shrine_arena_combat_vertical_slice.png)

### 2. `RenderPath` State Machine, Multi-Language Localization (`EN` / `ES` / `JA`) & Sakura Iris Wipe (`1920x1080`)
4-phase **`RenderPathPhase`** & **`LocalizationSystem`** flow: **(1)** `TitleMenuPath` (`[EN]`), **(2)** `LoadingScreenPath` (background `JobSystem` prefab & `VoxelNavGrid` warmup), **(3)** live Spanish `[ES]` localization (`CRONICAS DEL SANTUARIO SAKURA`), and **(4)** `VictoryResultPath` (`[JP-ROMAJI]`) framed by **`FadeManager::SakuraCircleIrisWipe`**.

![Game 1 RenderPath State Machine, Multi-Language Localization and Sakura Iris Wipe](docs/renders/19_game1_renderpath_multilingual_flow.png)

### 3. Walnut IDE `PlayableGame1Arena` Studio Workspace & Vertical Slice Inspector (`1920x1080`)
`SakuraWalnutEditor` in the **`PlayableGame1Arena`** (`F8`) workspace: interactive combat/language/gizmo toolbar (`Step 12f`, `Heavy Finisher`, `Dash-Cancel`, `Spawn Komainu`, `EN/JA/ES`, `Hitboxes`, `Voxel A*`), live Arena Viewport, **`Game #1 Vertical Slice Inspector`** (reporting `RmlGpuDrawStream` `20 B` vertex/index/batch telemetry, `CanvasScaler` virtual `1920x1080` DPI ratio, combo/hit-stop/spring-arm stats, `VoxelNavGrid 48x48` A\* enemy AI states, and live `EventBus` pub/sub history), **Tracy Flamegraph**, and **Lua 5.4 REPL**.

![Walnut Playable Game 1 Shrine Arena Studio and Inspector](docs/renders/20_walnut_game1_arena_studio_inspector.png)

---

## Studio IDE, Node Graphs, 8-Screen RmlUi Suite & 3-Heroine VRM 1.0 Showcase (`v0.6.0`)

### 1. Walnut x `imnodes` Visual Anime ShaderGraph IDE & Live Tracy Frame Flamegraph (`1920x1080`)
`SakuraWalnutEditor` in the **`ShaderGraphAndSequencer`** workspace: interactive **`imnodes`** node canvas (`CelestialHair_KajiyaAngelRing`) with color-coded header pins, cubic Bezier links, minimap, live MToon 1.0 preview orb & compiled GLSL 450 source, docked **3-Heroine VRM 1.0** viewport, **Tracy v0.11.1 Frame Flamegraph** (`ECS & Lua 5.4`, `Miniaudio`, `Jolt v5`, `VRM Skinning + 2D Topology SDF`), and **Audio Formant Lip-Sync Sequencer**.

![Walnut ImNodes ShaderGraph Editor and Tracy Frame Flamegraph Studio](docs/renders/13_imnodes_shadergraph_tracy_studio.png)

### 2. `imnodes` Branching Dialogue Graph Editor + Live RmlUi 6.2 Visual-Novel Choice Overlay (`1920x1080`)
`SakuraWalnutEditor` in the **`DialogueAndUiSuite`** workspace: YAML-backed **`Shrine_Chronicles_Act1_Branching.yaml`** dialogue graph paused at an active 3-way `Choice` node (`Tactical Shrine Branch [ACTIVE]`) wired through Lua `Action` and flag `Condition` nodes, synchronized live with the **RmlUi 6.2** Visual-Novel choice overlay and **Lua 5.4 Coroutine REPL**.

![Walnut ImNodes Branching Dialogue Graph Editor and RmlUi 6.2 Visual Novel Suite](docs/renders/14_imnodes_dialogue_rmlui_vn_studio.png)

### 3. 3-Heroine VRM 1.0 Squad Instancing + MToon 1.0 + Jolt SpringBone Colliders + Combat HUD (`1920x1080` 2x2-SSAA)
Three full **VRM 1.0** heroines — **Kaguya Azure** (*Frost Mirror Onmyoji*), **Victoria Rubin** (*Crimson Shrine Vanguard*), and **Homura Crimson** (*Solar Halberd Breaker*) — rendered simultaneously in Vermilion Torii Highlands with MToon 1.0 dual-rim shading, **Jolt Physics v5** wind-orb rigid bodies coupled directly into VRM Verlet SpringBone chains, sakura blossom VFX, and the **RmlUi 6.2** Combat HUD.

![3-Heroine VRM 1.0 Squad with MToon 1.0 Shading and RmlUi Combat HUD](docs/renders/15_three_heroine_vrm_party_mtoon1.png)

### 4. Complete 8-Screen RmlUi 6.2 JRPG / Action-VN UI Suite with Phosphor Vector Icons (`1920x1080`)
4-screen showcase from the 8-screen **RmlUi 6.2** game UI suite (`assets/ui/sakura_suite.rml` + `assets/config/game_ui_suite.yaml` + custom zero-FreeType `stb_truetype` ASCII + Phosphor PUA glyph atlas): **(1)** **Title & Campaign Start**, **(2)** **Character Relics & Live VRM Expression Studio**, **(3)** **Chapter Select & Tactical Boss Intel**, and **(4)** **Vulkan 1.3 Graphics & Miniaudio Spatial Bus Mixer**.

![RmlUi 6.2 8-Screen JRPG and Visual Novel Game UI Suite](docs/renders/16_rmlui_8screen_jrpg_ui_suite.png)

### 5. 3D-Mesh-Topology 2D EDT Face SDF Baker + ArcSys Foreshortening & Motion-Smear (`1920x1080` 2x2-SSAA)
Close-up sunset portrait driven by **`ArcSysTimelineClip`** (`assets/timelines/arcsys_crimson_finisher.yaml`) and **`TopologyFaceSdfBaker`**: rasterizes 1,290 real VRM `FaceSkin` triangles into UV space, sweeps 32 azimuth light directions, and integrates exact $O(W \cdot H)$ 2D Euclidean Distance Transforms into a smooth `256x256` face shadow threshold map (bottom-right inset: false-color 2D EDT isolines + 4-angle cel-shadow sweep).

![3D Topology Baked 2D EDT Face SDF Portrait and Diagnostic Inset](docs/renders/17_topology_baked_face_sdf_arcsys.png)

---

## Vulkan 1.3 RHI, Hardware GI / Path Tracer & Core Engine Gallery (`v0.5.0` Foundation)

### 6. Progressive Multi-Bounce Monte Carlo Anime Path Tracer + 3-Pass A-Trous SVGF Denoiser (`1280x720`, 12 spp)
Full **3-bounce Next-Event-Estimated (NEE) Monte Carlo Path Tracer** (`AnimePathTracer` + `shaders/pathtracer.comp` + `shaders/svgf_atrous.comp`) over the 42K-triangle SAH BVH with **per-hit barycentric bilinear VRM alpha-cutout textures**, **soft area-sun penumbra shadows**, **glossy shrine courtyard mirror reflections**, **albedo-demodulated 3-pass Edge-Stopping A-Trous Wavelet SVGF denoising**, and crisp anime ink outlines.

![Progressive Multi-Bounce Anime Path Tracer with 3-Pass A-Trous SVGF Denoising](docs/renders/12_progressive_anime_pathtracer_svgf_gi.png)

### 7. Vulkan 1.3 CSM, 64v/124t Meshlets, DDGI Octahedral Probes, 1,024 Clustered Lights, VRS & HDR10 PQ

| Vulkan 1.3 CSM, Meshlets, DDGI, Clustered Lights & VRS/HDR10 | Hybrid SAH BVH Ray-Tracing + Jolt Physics v5 + Highland Terrain |
| :---: | :---: |
| ![Vulkan 1.3 CSM, 64v/124t Meshlets, DDGI Octahedral Probes, 1024 Clustered Lights, VRS & HDR10 PQ](docs/renders/11_vulkan13_csm_ddgi_meshlets_vrs_quad.png) | ![Hybrid BVH Ray-Tracing, Jolt Physics v5, Highland Terrain, and RmlUi 6.2 HUD](docs/renders/09_hybrid_bvh_raytracing_jolt_rmlui.png) |

| Main Scene Studio Workspace (3D Gizmos + Vulkan 1.3 Telemetry) | 4-Way World, Jolt Physics v5, NavMesh Funnel A\* & 3D Gizmo |
| :---: | :---: |
| ![Walnut Editor Main Workspace](docs/renders/05_walnut_editor_main_workspace.png) | ![4-Way Production World, Jolt Physics, NavMesh A* and 3D Gizmo Breakdown](docs/renders/10_production_world_navmesh_gizmo_quad.png) |

| Real VRM Hero Showcase (`Victoria_Rubin.vrm`) | Kuwahara Painterly Filter, Screentones & 2-Frame Impact Flash |
| :---: | :---: |
| ![SakuraEngine Real VRM Hero Showcase](docs/renders/01_sakura_hero_showcase.png) | ![Anime Post-Process FX Suite and 2-Frame Impact Flash Breakdown](docs/renders/08_anime_postfx_impact_quad.png) |

---

## Architecture Overview (`v0.6.0` Complete Stack)

| Capability | Subsystem, Headers & Shaders | Key Implementation Details |
| :--- | :--- | :--- |
| **1. Walnut x `imnodes` Studio IDE, Phosphor Icons & `yaml-cpp` Assets** | `SakuraWalnutEditor.hpp`, `PhosphorIcons.hpp`, `ProfilerYaml.hpp`, `DialogueSystem.hpp` | Three dockable workspaces (**Main Scene Studio**, **ShaderGraph & Sequencer**, **Dialogue & RmlUi Suite**); **`imnodes`** node-graph editors for MToon/Kajiya ShaderGraphs and branching VN/JRPG Dialogue Graphs; 1,530 **Phosphor** icons (`Phosphor.ttf`); **`yaml-cpp` v0.8.0** serialization for `.sgraph.yaml`, dialogue `.yaml`, game database `.yaml`, and ArcSys timeline `.yaml`. |
| **2. Tracy v0.11.1 Profiler & Live Docked Frame Flamegraph** | `ProfilerYaml.hpp`, `third_party/tracy` | Real **Tracy v0.11.1** client (`TRACY_ENABLE` + `TRACY_ON_DEMAND`) paired with **`SakuraFrameProfiler`** (`SAKURA_PROFILE_SCOPE` nested zone capture, 120-frame rolling histogram, and interactive color-coded ImGui flamegraph). |
| **3. 8-Screen RmlUi 6.2 Game UI Suite <-> Lua 5.4 Bridge** | `RmlGameUiSuite.hpp`, `RmlUiSystem.hpp`, `LuaScripting.hpp`, `assets/ui/sakura_suite.rml` | Zero-FreeType `StbTrueTypeFontEngine` (`1024x512` atlas with ASCII + 55 Phosphor PUA icons); 8 full screens (`CombatHud`, `TitleStart`, `ChaptersBriefs`, `PauseSettings`, `CharacterInventory`, `DialogueVN`, `Credits`, `ExitConfirm`) with two-way `data-event-click` <-> **Lua 5.4** bindings (`OnRmlUiEvent`, `RmlSetScreen`, `RmlDispatch`, `SetEmotion`). |
| **4. Deep Anime Pipeline: Topology Face SDF Baker, Jolt<->SpringBone & 3-Heroine VRM 1.0** | `AnimeDeepPipeline.hpp`, `VrmCharacterAsset.hpp`, `WickedAnimeRig.hpp`, `shaders/vrm.frag` | **`TopologyFaceSdfBaker`** ($O(W \cdot H)$ 2D Euclidean Distance Transform across 32 light angles over real VRM `FaceSkin` mesh topology); **`JoltSpringBoneBridge`** coupling Jolt v5 dynamic rigid bodies into VRM Verlet SpringBone colliders; **`ArcSysTimelineClip`** foreshortening & smear keyframes; **`VrmPartyDirector`** 3-heroine VRM 1.0 squad instancing + MToon 1.0 shading parity. |
| **5. Vulkan 1.3 Bindless RHI, Meshlets, CSM, DDGI, Path Tracer + SVGF, VRS & HDR10** | `Vulkan13ModernRHI.hpp`, `GpuModernRendering.hpp`, `BindlessRayTracing.hpp`, `shaders/*` | `volk` Vulkan 1.3 loader, `BindlessDescriptorLayoutPlan`, timeline-semaphore `AsyncComputeScheduler`, `PipelineStateCache`, `64v/124t` `MeshletClusterizer`, 4-cascade texel-snapped `CascadedShadowMap`, 4,096-light `ClusteredLightGrid`, `DDGIVolume` octahedral probes, 3-bounce `AnimePathTracer` + 3-pass A-Trous SVGF, `16x16` `VariableRateShadingImage`, `VirtualTextureSystem`, and `HDR10OutputEncoder` (`ST.2084 PQ`). |
| **6. Jolt Physics v5, Terrain Streaming, AnimFSM, NavMesh, Audio & GGPO Netcode** | `JoltPhysicsSystem.hpp`, `WorldTerrainStreaming.hpp`, `AnimStateMachine.hpp`, `NavMeshAI.hpp`, `AudioSystem.hpp`, `Networking.hpp` | **Jolt Physics v5** (`CharacterVirtual` capsule, rigid bodies, katana shockwave), chunked splatmap terrain + `JobSystem`, cross-fading `AnimationStateMachine`, walkable NavMesh funnel A\* + crowd AI, `miniaudio` + `stb_vorbis` Ogg + 512-pt FFT/13-MFCC formant lip-sync, and GGPO rollback UDP netcode. |

---

## Build, Test & Regenerate All Showcase Media

SakuraEngine builds cleanly out-of-the-box with CMake 3.22+ and a C++20 compiler. Every dependency — **Khronos `Vulkan-Headers` 1.3**, **`volk`**, **Jolt Physics v5**, **RmlUi 6.2**, **Lua 5.4.7**, **`yaml-cpp` 0.8.0**, **Tracy Profiler v0.11.1**, **`imnodes`**, **Phosphor Icons**, **StudioCherno/Walnut**, **Dear ImGui Docking**, **`miniaudio`**, and **`stb`** — is vendored directly under `third_party/` and `assets/fonts/`:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build build --parallel
ctest --test-dir build --output-on-failure -V

# Export canonical YAML localization/input/scene configs & capture v0.7.0 Game #1 showcases (18..20):
./build/SakuraWalnutEditor --capture-game1 docs/renders

# Export canonical YAML assets & capture v0.6.0 Studio / Party / RmlUi / Face-SDF showcases (13..17):
./build/SakuraWalnutEditor --capture-suite docs/renders

# Render all Studio CLI Vulkan 1.3 / GI / Path-Tracer / Jolt / NavMesh showcases (01..04, 08..12):
./build/SakuraStudioCLI --render-suite docs/renders
```

---

## Repository Layout

```text
assets/
  config/                  YAML game database: chapters, relics/weapons, Vulkan 1.3 & audio settings (game_ui_suite.yaml)
  dialogue/                YAML branching dialogue graph (shrine_chronicles.yaml)
  fonts/                   Phosphor vector icon font (Phosphor.ttf) merged into Dear ImGui & RmlUi 6.2
  models/                  CC0 Victoria_Rubin.vrm (20.7K verts, 16 MToon mats, 28 PNGs, 41 morphs) + license
  shaders/                 YAML node-based anime shader graphs (*.sgraph.yaml)
  timelines/               YAML ArcSys perspective-foreshortening & smear-frame clip (arcsys_crimson_finisher.yaml)
  ui/                      RmlUi 6.2 8-Screen Game UI Suite (sakura_suite.rml) & combat HUD (sakura_hud.{rml,rcss})
include/sakura/
  core/                    aligned std140/std430 contracts, math/quaternions, ImageData & smooth-normal mesh types
  vulkan/                  Vulkan 1.3 + volk RHI, BindlessDescriptorLayoutPlan, BLAS/TLAS, PSO Cache, AsyncCompute
  anime/                   VRM 0.0/1.0 + MToon 1.0, TopologyFaceSdfBaker (2D EDT), JoltSpringBoneBridge,
                           ArcSysTimelineClip, VrmPartyDirector (3-Heroine Squad), WickedAnimeRig
  engine/                  ProfilerYaml (Tracy + yaml-cpp), DialogueSystem, RmlGameUiSuite (8-Screen UI <-> Lua 5.4),
                           GpuModernRendering (Meshlets, CSM, DDGI, PathTracer+SVGF, VRS, VirtualTextures, HDR10),
                           Jolt v5, Terrain+JobSystem, AnimFSM, NavMesh A*, miniaudio+Ogg+FFT/MFCC, GGPO UDP
  editor/                  Walnut x ImGui x ImNodes IDE, PhosphorIcons.hpp, 3D Ray-Picked Gizmos & UndoHistory
  renderer/                multi-threaded C++20 HDR + Multi-Rig Party + MToon 1.0 + CSM + DDGI + VRS + SAH BVH renderer
src/                       core, anime, engine, Walnut+ImNodes editor, Studio CLI, Vulkan 1.3 RHI implementations
shaders/                   GLSL 450/460 Vulkan 1.3 graphics, compute, task & mesh shaders (vrm.frag, meshlet.{task,mesh},
                           ddgi_probe_update.comp, pathtracer.comp, svgf_atrous.comp, vrs_classify.comp, post.frag)
third_party/               Vulkan-Headers 1.3, volk, JoltPhysics v5, RmlUi 6.2, yaml-cpp 0.8, tracy v0.11.1,
                           imnodes, Walnut, ImGui, Lua 5.4.7, miniaudio, stb
tests/                     automated unit & integration test suite (sakura_core_tests covering v0.1.0 through v0.6.0)
docs/renders/              animated showcase GIF (00) + 17 lossless showcase PNGs (01..17)
```
