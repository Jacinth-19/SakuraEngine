# Architecture — subsystems, headers and where the code lives

## Subsystem map

## Architecture Overview (`v0.8.0` Complete Stack)

| Capability | Subsystem, Headers & Shaders | Key Implementation Details |
| :--- | :--- | :--- |
| **0d. Hair Cards, Jiggle Bones & Adaptive Thermal Quality** | `HairCardsAndJiggle.hpp`, `AdaptiveQuality.hpp`, `HairAndQualityLabPanels.cpp` | `HairCardMesh` scalp-tiled alpha-clipped cards (14×6 hero, 7×4 rigid, 2×2 shell) with a Kajiya-Kay 140/16 dual-lobe highlight and 0.45 wrap; `JiggleBoneChain` spring-damper chains (2–4 joints, inextensible, swing-clamped, idle-sleeping); `AdaptiveQualityGovernor` with `FrameTimeProbe` p95 over 120 frames, proactive thermal trend stepping, asymmetric 2-sample/5 s degrade vs 3-sample/10 s recover hysteresis, bottleneck-aware reasons, and a monotonic five-tier scaler ladder. |
| **0a. Unity URP ShaderGraph, Blackboard & `MaterialRegistry`** | `ShaderGraph.hpp`, `MaterialRegistry`, `SakuraWalnutEditor` Shader Graph tab | 72-node / 10-category URP catalog with `ShaderBlackboardProperty` Blackboard, per-node inline previews, cubic Bezier `imnodes` canvas, 8 Sci-Fi & Stylized presets, GLSL 450 Master-Stack codegen and URP-style material/entity assignment. |
| **0b. 4x4 Flipbook Sprite VFX & Optical Sun Flare** | `VfxSpritesAndSunFlare.hpp`, `assets/textures/vfx/*.png` | Procedural `256x256` 16-frame RGBA8 atlases (fire / smoke / plasma / sakura / shockwave), `VfxSpriteAtlasLibrary::sampleFlipbookFrame` sub-UV blending, six `AaaVfxPreset` emitters, and a `SunFlareSystem` 12-ray starburst + anamorphic streak + 5 hexagonal aperture ghosts. |
| **0c. Living-World NPC AI, Retargeting, Timeline, Crash & Platform Bundles** | `GtaNpcCrashAndPlatform.hpp` | `GtaViNpcSystem` (24h schedules, perception, panic contagion, Utility/GOAP, RVO + humanoid proxy crowds), `HumanoidAnimRetargeter` + `InputRetargeter`, multi-track `TimelineSequencer`, `CrashReporterSystem` (stacktrace JSON + RFC-5322 `.eml` outbox) and `DefoldPlatformBundler` + `ExternalIdeLauncher` + `ScenePresetManager`. |
| **1. Walnut x `imnodes` Studio IDE, Phosphor Icons & `yaml-cpp` Assets** | `SakuraWalnutEditor.hpp`, `PhosphorIcons.hpp`, `ProfilerYaml.hpp`, `DialogueSystem.hpp` | Four dockable workspaces (**Main Scene Studio**, **ShaderGraph & Sequencer**, **Dialogue & RmlUi Suite**, **Quality**); **`imnodes`** node-graph editors for MToon/Kajiya ShaderGraphs and branching VN/JRPG Dialogue Graphs; 1,530 **Phosphor** icons (`Phosphor.ttf`); **`yaml-cpp` v0.8.0** serialization for `.sgraph.yaml`, dialogue `.yaml`, game database `.yaml`, and ArcSys timeline `.yaml`. |
| **2. Tracy v0.11.1 Profiler & Live Docked Frame Flamegraph** | `ProfilerYaml.hpp`, `third_party/tracy` | Real **Tracy v0.11.1** client (`TRACY_ENABLE` + `TRACY_ON_DEMAND`) paired with **`SakuraFrameProfiler`** (`SAKURA_PROFILE_SCOPE` nested zone capture, 120-frame rolling histogram, and interactive color-coded ImGui flamegraph). |
| **3. 8-Screen RmlUi 6.2 Game UI Suite <-> Lua 5.4 Bridge** | `RmlGameUiSuite.hpp`, `RmlUiSystem.hpp`, `LuaScripting.hpp`, `assets/ui/sakura_suite.rml` | Zero-FreeType `StbTrueTypeFontEngine` (`1024x1024` atlas with ASCII + 55 Phosphor PUA icons + a lazily packed Noto Sans JP/SC/KR CJK band); 8 full screens (`CombatHud`, `TitleStart`, `ChaptersBriefs`, `PauseSettings`, `CharacterInventory`, `DialogueVN`, `Credits`, `ExitConfirm`) with two-way `data-event-click` <-> **Lua 5.4** bindings (`OnRmlUiEvent`, `RmlSetScreen`, `RmlDispatch`, `SetEmotion`). |
| **4. Deep Anime Pipeline: Topology Face SDF Baker, Jolt<->SpringBone & 3-Heroine VRM 1.0** | `AnimeDeepPipeline.hpp`, `VrmCharacterAsset.hpp`, `WickedAnimeRig.hpp`, `shaders/vrm.frag` | **`TopologyFaceSdfBaker`** ($O(W \cdot H)$ 2D Euclidean Distance Transform across 32 light angles over real VRM `FaceSkin` mesh topology); **`JoltSpringBoneBridge`** coupling Jolt v5 dynamic rigid bodies into VRM Verlet SpringBone colliders; **`ArcSysTimelineClip`** foreshortening & smear keyframes; **`VrmPartyDirector`** 3-heroine VRM 1.0 squad instancing + MToon 1.0 shading parity. |
| **5. Vulkan 1.3 Bindless RHI, Meshlets, CSM, DDGI, Path Tracer + SVGF, VRS & HDR10** | `Vulkan13ModernRHI.hpp`, `GpuModernRendering.hpp`, `BindlessRayTracing.hpp`, `shaders/*` | `volk` Vulkan 1.3 loader, `BindlessDescriptorLayoutPlan`, timeline-semaphore `AsyncComputeScheduler`, `PipelineStateCache`, `64v/124t` `MeshletClusterizer`, 4-cascade texel-snapped `CascadedShadowMap`, 4,096-light `ClusteredLightGrid`, `DDGIVolume` octahedral probes, 3-bounce `AnimePathTracer` + 3-pass A-Trous SVGF, `16x16` `VariableRateShadingImage`, `VirtualTextureSystem`, and `HDR10OutputEncoder` (`ST.2084 PQ`). |
| **6. Jolt Physics v5, Terrain Streaming, AnimFSM, NavMesh, Audio & GGPO Netcode** | `JoltPhysicsSystem.hpp`, `WorldTerrainStreaming.hpp`, `AnimStateMachine.hpp`, `NavMeshAI.hpp`, `AudioSystem.hpp`, `Networking.hpp` | **Jolt Physics v5** (`CharacterVirtual` capsule, rigid bodies, katana shockwave), chunked splatmap terrain + `JobSystem`, cross-fading `AnimationStateMachine`, walkable NavMesh funnel A\* + crowd AI, `miniaudio` + `stb_vorbis` Ogg + 512-pt FFT/13-MFCC formant lip-sync, and GGPO rollback UDP netcode. |

## Repository layout

## Repository Layout

```text
assets/
  config/                  YAML game database: chapters, relics/weapons, Vulkan 1.3 & audio settings (game_ui_suite.yaml)
  dialogue/                YAML branching dialogue graph (shrine_chronicles.yaml)
  fonts/                   Phosphor vector icon font (Phosphor.ttf) + Noto Sans JP/SC/KR CJK subsets (SIL OFL 1.1),
                           both merged into the RmlUi 6.2 stb_truetype atlas
  models/                  CC0 Victoria_Rubin.vrm (20.7K verts, 16 MToon mats, 28 PNGs, 41 morphs) + license
  shaders/                 YAML node-based anime shader graphs (*.sgraph.yaml)
  timelines/               YAML ArcSys perspective-foreshortening & smear-frame clip (arcsys_crimson_finisher.yaml)
  textures/vfx/            generated 4x4 16-frame flipbook sprite atlases (fire, smoke, plasma, sakura, shockwave)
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
tests/                     automated unit & integration test suite (sakura_core_tests covering v0.1.0 through v0.9.0)
docs/renders/              animated showcase GIF (00) + 23 lossless showcase PNGs (01..23)
```
