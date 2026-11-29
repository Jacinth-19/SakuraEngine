# SakuraEngine v0.5.0 — Vulkan 1.3 GPU-Driven Anime 3D Engine (Hardware RT / Path Tracer + DDGI + Meshlets + CSM + VRS + Jolt v5 + RmlUi 6.2 + Walnut IDE)

![SakuraEngine Live Production Showcase](docs/renders/00_sakura_live_showcase.gif)

**SakuraEngine v0.5.0** is a C++20 / **Vulkan 1.3** stylized 3D action game engine, hardware-ready global illumination & path-tracing runtime, and **StudioCherno/Walnut Dear ImGui Docking IDE** (`SakuraWalnutEditor`). It unites **Wicked Engine**-class modern GPU RHI breadth (**Vulkan 1.3 Bindless Descriptor Indexing, Multi-Draw Indirect `vkCmdDrawIndexedIndirectCount`, `VK_EXT_mesh_shader` 64v/124t Meshlets + Normal-Cone Culling, 4-Cascade Texel-Snapped CSM, `VK_KHR_acceleration_structure` / `VK_KHR_ray_query` Hardware RT + Progressive Monte Carlo Path Tracer with 3-Pass A-Trous SVGF Denoising, DDGI Octahedral Irradiance Probes, 4,096-Light Clustered Forward+, `VK_KHR_fragment_shading_rate` Adaptive VRS, Sparse Virtual Textures, Timeline-Semaphore Async Compute, Binary PSO/SPIR-V Cache Pre-Warming, and HDR10 `ST.2084 PQ` / `Rec.2020`**) with **Jolt Physics v5**, **RmlUi 6.2** HTML/CSS UI, **NavMesh Funnel A\***, **GGPO Rollback Netcode**, and AAA anime rendering (*Genshin Impact* / *Honkai: Star Rail* **256x256 2D SDF Face Shadows**, **Stencil See-Through Bangs**, **Kajiya-Kay + MatCap Angel Ring**, *Guilty Gear* **Foreshortening & Motion-Smear**).

It loads and drives a real CC0 **VRM** anime heroine (**Victoria Rubin**, `assets/models/Victoria_Rubin.vrm` — 20,721 unique vertices, 28,928 triangles, 16 MToon materials, 28 embedded PNG textures, 55 humanoid bones, 41 facial morph targets, and 16 Verlet spring-bone groups) across both its multi-threaded C++20 HDR + Hybrid BVH + Path-Tracing frame-graph (`SakuraStudioCLI` / `SakuraWalnutEditor`) and its synchronized **Vulkan 1.3 + `volk` RHI** & GLSL 460 compute/task/mesh/graphics shader pipeline (`src/vulkan/`, `shaders/`).

---

## Visual Showcase (`v0.5.0` Vulkan 1.3 RHI, Hardware GI / Path Tracer & Production Engine)

### 1. Progressive Multi-Bounce Monte Carlo Anime Path Tracer + 3-Pass A-Trous SVGF Denoiser (`1280x720`, 12 spp)
Full **3-bounce Next-Event-Estimated (NEE) Monte Carlo Path Tracer** (`AnimePathTracer` + `shaders/pathtracer.comp` + `shaders/svgf_atrous.comp`) over the 42K-triangle SAH BVH with **per-hit barycentric bilinear VRM alpha-cutout textures**, **soft area-sun penumbra shadows**, **glossy shrine courtyard mirror reflections**, **multi-bounce color bleeding**, **albedo-demodulated 3-pass Edge-Stopping A-Trous Wavelet SVGF denoising**, crisp anime silhouette ink outlines, and live **RmlUi 6.2** HUD.

![Progressive Multi-Bounce Anime Path Tracer with 3-Pass A-Trous SVGF Denoising](docs/renders/12_progressive_anime_pathtracer_svgf_gi.png)

### 2. Vulkan 1.3 RHI & Modern GPU Feature Breadth 4-Way Breakdown (`1280x720` 2x2-SSAA)
Quadrant showcase of the Part-1 GPU-driven pipeline: **(1)** **4-Cascade Practical-Split Texel-Snapped CSM** (`CascadedShadowMap`, 5-tap Vogel-disk PCF + cascade blend bands), **(2)** **`VK_EXT_mesh_shader` 64v/124t Meshlets** (`MeshletClusterizer` Morton + normal-cone clusterizer & task-shader backface culling), **(3)** **DDGI Octahedral Irradiance + Chebyshev Visibility Probes** (`8x8` irradiance + `16x16` depth moments + **1,024 Clustered Forward+ Shrine Lanterns**), and **(4)** **`VK_KHR_fragment_shading_rate` `16x16` Adaptive VRS Heatmap** (locking `1x1` onto anime outlines/face while saving `>52%` fragment invocations on sky/ground) + **ITU-R BT.2408 HDR10 `ST.2084 PQ` Nit Scope**.

![Vulkan 1.3 CSM, 64v/124t Meshlets, DDGI Octahedral Probes, 1024 Clustered Lights, VRS & HDR10 PQ](docs/renders/11_vulkan13_csm_ddgi_meshlets_vrs_quad.png)

### 3. Hybrid SAH BVH Ray-Tracing + Jolt Physics v5 + Highland Terrain + RmlUi 6.2 HTML/CSS HUD (`1280x720` 2x2-SSAA)
Full game-ready stage (`Vermilion Torii Highlands`) uniting **SAH BVH Ray-Traced Soft Sun Shadows, Ambient Occlusion (RTAO) & Glossy Water-Mirror Shrine Reflections**, **Jolt Physics v5** dynamic rigid bodies blasted by a katana shockwave impulse, **Multi-Biome Chunked Splatmap Terrain LODs**, and a live **RmlUi 6.2** HTML/CSS data-bound anime combat HUD.

![Hybrid BVH Ray-Tracing, Jolt Physics v5, Highland Terrain, and RmlUi 6.2 HUD](docs/renders/09_hybrid_bvh_raytracing_jolt_rmlui.png)

### 4. StudioCherno/Walnut Dear ImGui Docking Anime Game IDE (`1920x1080`)
Live `SakuraWalnutEditor` workspace featuring **`Vulkan 1.3 RHI, DDGI & Production Runtime`** telemetry (`13` pre-warmed SPIR-V PSOs cached on disk, timeline-semaphore `AsyncComputeScheduler`, `256` DDGI probes, `1,026` clustered lights across `2,594` active froxels, `3,041` meshlets, `56.7%` VRS fragment savings, `VirtualTextureSystem` LRU page streamer), viewport toolbar toggles (`BVH RT`, `DDGI`, `CSM`, `RmlUi`, `Gizmos`), interactive **3D Ray-Picked Gizmos + `UndoHistory`**, **Jolt Physics v5**, and **Lua 5.4 Coroutine REPL**.

![Walnut Editor Main Workspace with Vulkan 1.3 RHI, DDGI, CSM, RmlUi HUD, Jolt Physics and 3D Gizmos](docs/renders/05_walnut_editor_main_workspace.png)

### 5. 4-Way Phase-4 World, Physics, NavMesh A\* & Gizmo Breakdown + Visual ShaderGraph IDE

| 4-Way World, Jolt Physics v5, NavMesh Funnel A\* & 3D Gizmo | Visual Anime ShaderGraph & Audio FFT Lip-Sync Sequencer |
| :---: | :---: |
| ![4-Way Production World, Jolt Physics, NavMesh A* and 3D Gizmo Breakdown](docs/renders/10_production_world_navmesh_gizmo_quad.png) | ![Walnut ShaderGraph and Sequencer](docs/renders/06_walnut_shadergraph_and_sequencer.png) |

### 6. Real VRM Hero, 2D SDF Face Map, Stencil Bangs & *Guilty Gear* Smear / Post-FX Suite

| Real VRM Hero Showcase (`Victoria_Rubin.vrm`) | 2D SDF Face Shadow + Stencil Bangs (`0x01`) + MFCC Lip-Sync |
| :---: | :---: |
| ![SakuraEngine Real VRM Hero Showcase](docs/renders/01_sakura_hero_showcase.png) | ![Close-Up VRM Portrait with SDF Face Shadow and Stencil Bangs](docs/renders/02_wicked_expressions_portrait.png) |

| Camera-Axis Bone Foreshortening + Motion-Smear + Speed-Lines | Kuwahara Painterly Filter, Screentones & 2-Frame Impact Flash |
| :---: | :---: |
| ![Guilty Gear Foreshortening, Smear Bone Modifiers and Speed-Lines](docs/renders/03_sunset_wind_springbones_action.png) | ![Anime Post-Process FX Suite and 2-Frame Impact Flash Breakdown](docs/renders/08_anime_postfx_impact_quad.png) |

| Moonlit Shrine VFX + Screentones + Speed-Lines | 4-Pass Frame-Graph & VRM SpringBone/Collider Gizmos |
| :---: | :---: |
| ![Moonlit VFX and Speedlines](docs/renders/07_anime_vfx_speedlines_showcase.png) | ![4-Pass Frame-Graph Breakdown](docs/renders/04_engine_framegraph_breakdown.png) |

---

## Architecture Overview: Part-1 Vulkan 1.3 GPU-Driven RHI & Full Engine Subsystems

| Capability | Subsystem, Headers & Shaders | Key Implementation Details |
| :--- | :--- | :--- |
| **1. Vulkan 1.3 RHI, Bindless Indexing, Async Compute & PSO Cache** | `Vulkan13ModernRHI.hpp`, `VulkanRenderer.cpp`, `volk` + `Vulkan-Headers` | Dynamic Vulkan 1.3 loader (`VK_API_VERSION_1_3` via `volk`), `BindlessDescriptorLayoutPlan` (`UPDATE_AFTER_BIND` + `PARTIALLY_BOUND` global set for 16,384 textures & 4,096 SSBOs), dedicated async compute queue + `VK_KHR_timeline_semaphore` **`AsyncComputeScheduler`**, disk-persisted `VkPipelineCache` + binary **`PipelineStateCache`** (`SKPSO13\0` header + FNV-1a SPIR-V validation + multi-threaded `JobSystem` pre-warmer), and `VK_KHR_acceleration_structure` **`HardwareBLASBuildPlan`**. |
| **2. `VK_EXT_mesh_shader` 64v/124t Meshlets & Hi-Z MDI** | `GpuModernRendering.hpp`, `shaders/meshlet.task`, `shaders/meshlet.mesh`, `shaders/gpu_cull_hiz.comp` | **`MeshletClusterizer`** partitioning meshes into localized, Morton-sorted, angularly coherent `<= 64`-vertex / `<= 124`-triangle meshlets with bounding spheres + `sin(halfAngle)` normal cones; task-shader frustum + normal-cone backface + Hi-Z occlusion culling emitting mesh workgroups (`EmitMeshTasksEXT`) alongside `vkCmdDrawIndexedIndirectCount` MDI. |
| **3. 4-Cascade Shadow Maps (CSM) & 4,096-Light Clustered Forward+** | `GpuModernRendering.hpp`, `BindlessRayTracing.hpp` | **`CascadedShadowMap`** with logarithmic-uniform practical split scheme ($\lambda = 0.72$), world-space texel-grid snapping (zero shimmer under camera panning), 5-tap rotated Vogel-disk PCF, and 15% cascade seam blending; `16x9x24` **`ClusteredLightGrid`** scaling to **4,096 dynamic point & spot lights** (`generateShrineLanternSwarm`) with flat `std430` GPU froxel headers. |
| **4. DDGI Octahedral Probes & Progressive Path Tracer + SVGF** | `GpuModernRendering.hpp`, `shaders/ddgi_probe_update.comp`, `shaders/pathtracer.comp`, `shaders/svgf_atrous.comp` | **`DDGIVolume`** (`8x6x6` world-space probe grid, `8x8` octahedral irradiance + `16x16` Chebyshev visibility moments with 1px octahedral border wrapping & normal/view bias) + **`AnimePathTracer`** (3-bounce NEE soft-sun & lantern sampling, glossy mirror lobe, Russian Roulette, per-hit bilinear VRM alpha-cutout UV sampling, and 3-pass albedo-demodulated Edge-Stopping **A-Trous Wavelet SVGF** denoiser). |
| **5. Adaptive VRS, Sparse Virtual Textures & HDR10 `ST.2084 PQ`** | `GpuModernRendering.hpp`, `shaders/vrs_classify.comp`, `shaders/post.frag` | **`VariableRateShadingImage`** (`16x16` tile classifier locking `1x1` onto Sobel ink outlines, character silhouette/face, and HUD while dropping low-variance sky/terrain to `2x2`/`4x4`, saving `>50%` fragment shader invocations); **`VirtualTextureSystem`** (`16K x 16K` virtual UV space, `128x128` pages, GPU feedback pass & LRU physical tile streamer); **`HDR10OutputEncoder`** (`Rec.709 -> Rec.2020` + SMPTE `ST.2084 PQ` 10,000-nit EOTF + `A2B10G10R10_UNORM_PACK32` + `VK_COLOR_SPACE_HDR10_ST2084_EXT` swapchain negotiation). |
| **6. Jolt Physics v5, Terrain Streaming, AnimFSM, NavMesh, Audio, GGPO & RmlUi** | `JoltPhysicsSystem.hpp`, `WorldTerrainStreaming.hpp`, `AnimStateMachine.hpp`, `NavMeshAI.hpp`, `Networking.hpp`, `RmlUiSystem.hpp` | Full **Jolt Physics v5** (`CharacterVirtual` capsule, rigid bodies, ragdoll, katana shockwave), multi-biome chunked splatmap terrain + `JobSystem`, compute skinning + cross-fading `AnimationStateMachine`, walkable NavMesh funnel A\* + crowd AI, `miniaudio` + `stb_vorbis` Ogg + 512-pt FFT/13-MFCC formant lip-sync, GGPO rollback netcode over reliable UDP, 3D ray-picked gizmos + `UndoHistory`, and **RmlUi 6.2** HTML/CSS HUD. |

---

## Build, Test & Regenerate All Showcase Media

SakuraEngine builds cleanly out-of-the-box with CMake 3.20+ and a C++20 compiler (all dependencies — **Khronos `Vulkan-Headers` 1.3**, **`volk`**, **Jolt Physics v5**, **RmlUi 6.2**, **Lua 5.4.7**, **StudioCherno/Walnut**, **Dear ImGui Docking**, **`miniaudio`**, and **`stb`** — are vendored directly under `third_party/`):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure -V

# Render all 9 Studio CLI showcase shots (01..04, 08, 09, 10, 11, 12) at 1280x720:
./build/SakuraStudioCLI --render-suite docs/renders

# Capture the Walnut 1920x1080 IDE workspace (05):
./build/SakuraWalnutEditor --capture docs/renders/05_walnut_editor_main_workspace.png --frames 6
```

---

## Repository Layout

```text
assets/
  models/                  CC0 Victoria_Rubin.vrm (20.7K verts, 16 MToon mats, 28 PNGs, 41 morphs) + license
  ui/                      RmlUi 6.2 HTML/CSS Anime Combat HUD (sakura_hud.rml, sakura_hud.rcss)
include/sakura/
  core/                    aligned std140/std430 contracts, math/quaternions, ImageData & smooth-normal mesh types
  vulkan/                  Vulkan 1.3 + volk RHI, BindlessDescriptorLayoutPlan, BLAS/TLAS, PSO Cache, AsyncCompute
  anime/                   VRM 0.0/1.0 loader, 256x256 SDF face map, smooth-normal baker, ArcSys smear, rig
  engine/                  GpuModernRendering (Meshlets, CSM, DDGI, PathTracer+SVGF, VRS, VirtualTextures, HDR10),
                           Bindless/Hi-Z/4096-Light Clustered/SAH-BVH, Jolt v5, Terrain+JobSystem, AnimFSM,
                           NavMesh A*+Crowd AI, miniaudio+Ogg+FFT/MFCC, GGPO Rollback UDP, RmlUi 6.2, Lua 5.4
  editor/                  StudioCherno/Walnut Docking IDE + 3D Viewport Ray-Picked Gizmos & UndoHistory
  renderer/                multi-threaded C++20 HDR + CSM + DDGI + VRS + Hybrid SAH BVH renderer
src/                       core, anime, Part-1 & Phase 1–4 subsystems, Walnut editor, Studio CLI, Vulkan 1.3 RHI
shaders/                   GLSL 450/460 Vulkan 1.3 graphics, compute, task & mesh shaders (meshlet.{task,mesh},
                           ddgi_probe_update.comp, pathtracer.comp, svgf_atrous.comp, vrs_classify.comp, post.frag)
third_party/               Vulkan-Headers 1.3, volk, JoltPhysics v5, RmlUi 6.2 Core, Walnut, ImGui, Lua 5.4, miniaudio, stb
tests/                     automated unit & integration test suite (sakura_core_tests covering Phases 1–4 + Part 1)
docs/renders/              animated showcase GIF (00) + 12 lossless showcase PNGs (01..12)
```
