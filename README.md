# SakuraEngine v0.4.0 — Game-Ready Anime 3D Engine (Vulkan 1.2 + Jolt Physics v5 + RmlUi 6.2 + Walnut IDE)

![SakuraEngine Live Production Showcase](docs/renders/00_sakura_live_showcase.gif)

**SakuraEngine v0.4.0** is a C++20 / Vulkan 1.2 stylized 3D action game engine, character simulation runtime, and **StudioCherno/Walnut Dear ImGui Docking IDE** (`SakuraWalnutEditor`) combining **Wicked Engine**-inspired production architecture (**Bindless GPU-Driven Culling, SAH BVH Ray-Tracing, Jolt Physics v5, Chunked Splatmap Terrain + JobSystem Streaming, Compute Skinning + Animation State Machines, NavMesh Funnel A* + Crowd AI, `miniaudio` + Ogg Vorbis Streaming, and GGPO Rollback Netcode**) with AAA anime rendering (*Genshin Impact* / *Honkai: Star Rail* **256x256 2D SDF Face Shadows**, **Stencil See-Through Bangs**, **Kajiya-Kay + MatCap Angel Ring**, *Guilty Gear* **Foreshortening & Motion-Smear**) and an HTML/CSS reactive anime HUD powered by **RmlUi 6.2**.

It loads and drives a real CC0 **VRM** anime heroine (**Victoria Rubin**, `assets/models/Victoria_Rubin.vrm` — 20,721 unique vertices, 28,928 triangles, 16 MToon materials, 28 embedded PNG textures, 55 humanoid bones, 41 facial morph targets, and 16 Verlet spring-bone groups) across both its multi-threaded C++20 HDR + Hybrid BVH frame-graph (`SakuraStudioCLI` / `SakuraWalnutEditor`) and synchronized GLSL 450 Vulkan graphics + compute shader pipeline (`shaders/`).

---

## Visual Showcase (`v0.4.0` Production Engine + AAA Anime Rendering + Walnut IDE)

### 1. Hybrid SAH BVH Ray-Tracing + Jolt Physics v5 + Highland Terrain + RmlUi 6.2 HTML/CSS HUD (`1280x720` 2x2-SSAA)
Full **Phase-4 game-ready stage** (`Vermilion Torii Highlands`) uniting **SAH BVH Ray-Traced Soft Sun Shadows, Ambient Occlusion (RTAO) & Glossy Water-Mirror Shrine Reflections**, **Jolt Physics v5** dynamic wooden crates, tumbling sakura pillars & spirit orbs blasted by a katana shockwave impulse, **Multi-Biome Chunked Splatmap Terrain LODs**, and a live **RmlUi 6.2** HTML/CSS data-bound anime combat HUD (`assets/ui/sakura_hud.rml` + `sakura_hud.rcss` with reactive HP/Spirit gauges, `17 HITS! SSS` combo badge, and dialogue banner).

![Hybrid BVH Ray-Tracing, Jolt Physics v5, Highland Terrain, and RmlUi 6.2 HUD](docs/renders/09_hybrid_bvh_raytracing_jolt_rmlui.png)

### 2. 4-Way Production Engine Subsystem Breakdown (`1280x720` 2x2-SSAA)
Quadrant breakdown of the Phase-4 runtime: **(1)** **SAH BVH Glossy Water-Mirror Floor + RTAO + Ray-Traced Soft Shadows**, **(2)** **Jolt Physics v5** rigid-body shockwave simulation (`CharacterVirtual` capsule + convex/box/sphere bodies), **(3)** **Multi-Biome Highland Terrain LODs + Walkable NavMesh Funnel-Smoothed A\* Path**, and **(4)** **Interactive 3D Viewport Ray-Picked Transform Gizmo (`X`/`Y`/`Z` axis hover/drag + `UndoHistory`)**.

![4-Way Production World, Jolt Physics, NavMesh A* and 3D Gizmo Breakdown](docs/renders/10_production_world_navmesh_gizmo_quad.png)

### 3. StudioCherno/Walnut Dear ImGui Docking Anime Game IDE (`1920x1080`)
Live `SakuraWalnutEditor` workspace featuring interactive **3D Viewport Ray-Picked Translate/Rotate/Scale Gizmos** + `Ctrl+Z` / `Ctrl+Y` **`UndoHistory`**, one-click **`Katana Shockwave!`** Jolt Physics impulse testing, live **RmlUi 6.2 HTML/CSS HUD** toggle, **512-pt FFT + 13-MFCC `F1`/`F2` Formant Lip-Sync** vowel meters, **Lua 5.4 Coroutine REPL**, **`.sakupak` Archive Builder**, and **GGPO Rollback / Reliable UDP** telemetry.

![Walnut Editor Main Workspace with RmlUi HUD, Jolt Physics, BVH RT and 3D Gizmos](docs/renders/05_walnut_editor_main_workspace.png)

### 4. Visual Anime ShaderGraph Node Editor & Audio FFT Lip-Sync Sequencer (`1920x1080`)
Node-based anime shader authoring (`SakuraToonSkin_SDF`, `CelestialHair_KajiyaAngelRing`, `SpiritKatana_VoronoiAura`) with live GLSL 450 compilation, keyframe animation & audio lip-sync sequencer, and Formant FFT spectrum histogram alongside the live BVH + RmlUi 3D viewport.

![Walnut ShaderGraph and Sequencer](docs/renders/06_walnut_shadergraph_and_sequencer.png)

### 5. Real VRM Hero & Close-Up Portrait: 256x256 2D SDF Face Map, Stencil Bangs & MFCC Lip-Sync (`1280x720` 2x2-SSAA)

| Real VRM Hero Showcase (`Victoria_Rubin.vrm`) | 2D SDF Face Shadow + Stencil Bangs (`0x01`) + MFCC Lip-Sync |
| :---: | :---: |
| ![SakuraEngine Real VRM Hero Showcase](docs/renders/01_sakura_hero_showcase.png) | ![Close-Up VRM Portrait with SDF Face Shadow and Stencil Bangs](docs/renders/02_wicked_expressions_portrait.png) |

### 6. *Guilty Gear* Foreshortening/Smear, Manga Screentones, Speed-Lines & 2-Frame Impact Flash (`1280x720` 2x2-SSAA)

| Camera-Axis Bone Foreshortening + Motion-Smear + Speed-Lines | Kuwahara Painterly Filter, Screentones & 2-Frame Impact Flash |
| :---: | :---: |
| ![Guilty Gear Foreshortening, Smear Bone Modifiers and Speed-Lines](docs/renders/03_sunset_wind_springbones_action.png) | ![Anime Post-Process FX Suite and 2-Frame Impact Flash Breakdown](docs/renders/08_anime_postfx_impact_quad.png) |

| Moonlit Shrine VFX + Screentones + Speed-Lines | 4-Pass Frame-Graph & VRM SpringBone/Collider Gizmos |
| :---: | :---: |
| ![Moonlit VFX and Speedlines](docs/renders/07_anime_vfx_speedlines_showcase.png) | ![4-Pass Frame-Graph Breakdown](docs/renders/04_engine_framegraph_breakdown.png) |

---

## Architecture Overview: Closing the Production Engine Gaps

SakuraEngine v0.4.0 upgrades every subsystem from prototype vertical slice into a cohesive game-ready C++20 architecture:

| Capability | Subsystem & Headers | Key Implementation Details |
| :--- | :--- | :--- |
| **1. Bindless RHI, Hi-Z Culling & Hybrid BVH Ray-Tracing** | `BindlessRayTracing.hpp`, `shaders/gpu_cull_hiz.comp`, `shaders/hybrid_raytrace.comp` | `BindlessDescriptorTable` (`VK_EXT_descriptor_indexing` slot registry), GPU frustum + hierarchical-Z (`HiZPyramid`) occlusion culling generating `DrawIndexedIndirectCommand` streams, `16x9x24` **Clustered Forward+ Light Grid** (up to 256 dynamic point/spot lights), and 12-bin **Surface-Area-Heuristic (`SceneBVH`)** ray-traced soft shadows, ambient occlusion (RTAO), and glossy water-mirror reflections. |
| **2. Real Rigid-Body, Character & Ragdoll Physics** | `JoltPhysicsSystem.hpp` (`third_party/JoltPhysics`) | Full **Jolt Physics v5** integration: static shrine/terrain colliders, dynamic convex/box/sphere rigid bodies, **`JPH::CharacterVirtual`** anime capsule controller (walkable slope limits, step-up stairs, gravity, jump), 5-part articulated ragdoll (`SwingTwistConstraint`), world raycasts (`castRayClosest`), and katana shockwave radial impulses. |
| **3. Multi-Biome Terrain LODs & JobSystem Streaming** | `WorldTerrainStreaming.hpp` | Work-stealing multi-threaded **`JobSystem`** (`dispatch` / `parallelFor` / `wait`), async chunk streamer, and **`ChunkedTerrainWorld`** with 4-layer splatmap blending (shrine stone, sakura grass, mossy cliff, blossom snow), bilinear height/normal queries, and distance-driven `LOD0`/`LOD1`/`LOD2` grid simplification + edge skirts. |
| **4. Compute Skinning & Animation State Machines** | `AnimStateMachine.hpp`, `shaders/skinning.comp` | Parallel **`GpuComputeSkinningDispatcher`** (morph targets + 4-joint LBS + ArcSys foreshortening/motion-smear extrusion) + cross-fading **`AnimationStateMachine`** with 1D locomotion blend-spaces (`Idle` -> `Run`), upper-body combat bone-mask layering, root-motion delta extraction, and frame notify callbacks (katana hitbox / VFX / SFX cues). |
| **5. Walkable NavMesh, Funnel A\* & Crowd AI** | `NavMeshAI.hpp` | **`NavMeshBuilder`** extracting walkable polygons (`slope <= maxWalkableSlopeDeg`) with shared-edge portals, **`NavMeshQuery::findSmoothPath`** (heuristic A\* + Simple Stupid Funnel string-pulling + Laplacian corner smoothing), and **`AICrowdSystem`** steering/separation agents. |
| **6. Native OS Audio (`miniaudio`) & Ogg Vorbis** | `AudioSystem.hpp`, `AudioDeviceOgg.cpp` | Vendored **`miniaudio.h`** hardware playback backend (PulseAudio / PipeWire / ALSA / WASAPI / CoreAudio with automatic headless Null-backend fallback in CI), **`stb_vorbis.c`** compressed `.ogg` Vorbis decoder/streamer, Schroeder reverb, and real-time **512-pt Radix-2 FFT + 13-MFCC `F1`/`F2` formant lip-sync**. |
| **7. GGPO Rollback Netcode & Reliable UDP** | `Networking.hpp`, `Networking.cpp` | **`ReliableUdpEndpoint`** (sequence/ACK/32-bit `ackBitfield`, RTT EWMA, MTU slicing/reassembly), client-side input ring prediction + authoritative server reconciliation, **`RollbackSession<FightingSimState>`** (GGPO-style state ring buffer, remote input misprediction detection, deterministic rollback & fast-forward resimulation), and **`SnapshotInterpolationBuffer`**. |
| **8. 3D Viewport Ray-Picked Gizmos & Undo** | `ViewportGizmoUndo.hpp`, `SakuraWalnutEditor.cpp` | Screen-to-world camera ray generation, SAH BVH entity ray-picking, interactive 3D **`Translate` / `Rotate` / `Scale`** handle hit-testing & plane-projected dragging inside `SakuraWalnutEditor`, plus reversible **`UndoHistory`** (`Ctrl+Z` / `Ctrl+Y`). |
| **9. In-Game HTML/CSS Reactive UI (`RmlUi 6.2`)** | `RmlUiSystem.hpp`, `assets/ui/sakura_hud.{rml,rcss}` | Full **RmlUi 6.2 Core** integration with custom `stb_truetype` embedded OpenType font engine (`Roboto-Regular`, zero external font file dependency), custom RGBA8 software/texture `RenderInterface`, and reactive **`combat_hud`** data model (`{{hero_name}}`, `{{hp_pct}}`, `{{spirit_pct}}`, `{{combo_hits}}`, `{{dialogue_line}}`). |

---

## Core AAA Anime Rendering Techniques Retained & Integrated

1. **Binary glTF 2.0 / VRM 0.0 & 1.0 Loader + `256x256` 2D SDF Face Threshold Shadow Maps** (`VrmCharacterAsset.hpp`) — Smooth, artifact-free cheek/nose cel transitions mirrored across `(dot(headForward, L), dot(headRight, L))`.
2. **Stencil-Masked "See-Through" Eyes & Brows Over Hair Bangs (`0x01`)** —Deterministic submesh pass blends front hair bangs at configurable `alpha = 0.35–0.55` over stenciled eye/lash/brow pixels.
3. **Depth-Offset Screen-Space Hair-to-Face Cast Fringe Shadows** — Projects crisp view-space light-offset bang shadows onto the forehead and upper cheeks.
4. **Kajiya-Kay Dual-Shift Specular + View-Space `Matcap_RimHair` Angel Ring** — Dual tangent-shifted anisotropic strand highlights + VRM sphere-add MatCap ring.
5. **Spatial-Hash Gapless Smooth-Normal Baking & Channel-Packed Outline Masks** — Eliminates split-edge cracks on hard bevels and UV seams for inverted-hull outlines.
6. ***Guilty Gear* Camera-Axis Perspective Foreshortening & Motion-Vector Smear Extrusion** (`ArcSysBoneSmearModifier`).
7. **Anime Post-Process FX Suite** (`SoftwareRenderer.cpp`, `shaders/post.frag`) — Depth-gated 4-quadrant **Kuwahara Painterly Filter**, **45°-Rotated Manga Halftone Screentones**, **Radial Speed-Lines**, **2-Frame Stark/Inverted Impact Frames**, and **AgX HDR Tone-Mapping**.

---

## Build, Test & Regenerate All Showcase Media

SakuraEngine builds cleanly out-of-the-box with CMake 3.20+ and a C++20 compiler (all dependencies — **Jolt Physics v5**, **RmlUi 6.2**, **Lua 5.4.7**, **StudioCherno/Walnut**, **Dear ImGui Docking**, **`miniaudio`**, and **`stb`** — are vendored directly under `third_party/`):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure -V

# Render all 7 Studio CLI showcase shots (01..04, 08, 09, 10) at 1280x720 2x2-SSAA:
./build/SakuraStudioCLI --render-suite docs/renders

# Capture the 2 Walnut 1920x1080 IDE workspaces (05, 06) + Moonlit VFX shot (07):
./build/SakuraWalnutEditor --capture-suite docs/renders

# Render the multi-frame animated sequence for 00_sakura_live_showcase.gif:
./build/SakuraStudioCLI --render-gif-frames /tmp/sakura_gif_frames
```

---

## Repository Layout

```text
assets/
  models/                  CC0 Victoria_Rubin.vrm (20.7K verts, 16 MToon mats, 28 PNGs, 41 morphs) + license
  ui/                      RmlUi 6.2 HTML/CSS Anime Combat HUD (sakura_hud.rml, sakura_hud.rcss)
include/sakura/
  core/                    aligned std140 contracts, math/quaternions, scene & smooth-normal mesh types
  anime/                   VRM 0.0/1.0 loader, 256x256 SDF face map, smooth-normal baker, ArcSys smear, rig
  engine/                  Bindless/Hi-Z/BVH-RT, Jolt Physics v5, Terrain+JobSystem, Compute Skinning+AnimFSM,
                           NavMesh A*+Crowd AI, miniaudio+Ogg+FFT/MFCC, GGPO Rollback UDP, RmlUi 6.2, Lua 5.4
  editor/                  StudioCherno/Walnut Docking IDE + 3D Viewport Ray-Picked Gizmos & UndoHistory
  renderer/                multi-threaded C++20 HDR + Hybrid SAH BVH renderer & Vulkan 1.2 backend
src/                       core, anime, Phase 1–4 engine subsystems, Walnut editor, Studio CLI, Vulkan RHI
shaders/                   GLSL 450 graphics + compute shaders (gpu_cull_hiz.comp, hybrid_raytrace.comp, skinning.comp)
third_party/               JoltPhysics v5, RmlUi 6.2 Core, Walnut, Dear ImGui, Lua 5.4.7, miniaudio, stb
tests/                     automated unit & integration test suite (sakura_core_tests covering Phases 1–4)
docs/renders/              animated showcase GIF (00) + 10 lossless showcase PNGs (01..10)
```
