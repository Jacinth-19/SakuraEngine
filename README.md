# SakuraEngine

SakuraEngine is an experimental C++20 / Vulkan 1.2 anime rendering, character simulation, and **StudioCherno/Walnut Dear ImGui Docking IDE** (`SakuraWalnutEditor`) inspired by **Wicked Engine**, *Genshin Impact* / *Honkai: Star Rail* character shading, and *Guilty Gear* stylized action animation.

It loads and drives a real CC0 **VRM** anime heroine (**Victoria Rubin**, `assets/models/Victoria_Rubin.vrm` — 20,721 unique vertices, 28,928 triangles, 16 MToon materials, 28 embedded PNG textures, 55 humanoid bones, 41 facial morph targets, and 16 Verlet spring-bone groups) across both its multi-threaded C++20 HDR reference frame-graph (`SakuraStudioCLI` / `SakuraWalnutEditor`) and synchronized GLSL 450 Vulkan shader pipeline (`shaders/`).

---

## Real VRM Character, AAA Anime Rendering & Walnut IDE Showcase

### 1. Real VRM Hero Showcase (`1280x720` 2x2-SSAA)
Real **Victoria Rubin VRM** rendered with **256x256 2D SDF Face Threshold Shadows**, **Stencil-Masked See-Through Bangs (`alpha = 0.44`)**, **Kajiya-Kay Dual-Shift + View-Space `Matcap_RimHair` Angel Ring**, **Gapless Smooth-Normal Inverted-Hull Outlines**, **Kuwahara Painterly Sky/Shrine Filtering**, **Capsule Ground Shadows**, **Wicked `RibbonTrail` Spirit Katana**, and **EmittedParticleSystem** sakura blossoms.

![SakuraEngine Real VRM Hero Showcase](docs/renders/01_sakura_hero_showcase.png)

### 2. Close-Up Portrait: 2D SDF Face Map, Stencil See-Through Brows/Eyes & FFT/MFCC Lip-Sync (`1280x720` 2x2-SSAA)
Demonstrates **#1 2D SDF Face Threshold Shadowing** (smooth cheek/nose shadow transition interpolated by `(dot(headForward, lightDir), dot(headRight, lightDir))`), **#2 Stencil-Masked See-Through Eyes & Brows (`0x01`, `alpha = 0.42`)** clearly revealing Victoria's eyebrows and upper eyelashes through overlapping front hair bangs, **#3 Depth-Offset Screen-Space Hair-to-Face Cast Fringe Shadows** (`L_view.xy * offset`), **#4 Kajiya-Kay Dual-Shift + `Matcap_RimHair` Angel Ring**, and **#7 Real-Time 512-pt Radix-2 FFT / 13-MFCC Formant Lip-Sync** (`[Uu] F1=346Hz F2=1169Hz`).

![Close-Up VRM Portrait with SDF Face Shadow, Stencil Bangs, Fringe Shadow and MFCC Lip-Sync](docs/renders/02_wicked_expressions_portrait.png)

### 3. *Guilty Gear*-Style Perspective-Foreshortening, Motion-Smear & Manga Speed-Lines (`1280x720` 2x2-SSAA)
Demonstrates **#6 Camera-Axis Non-Uniform Perspective-Foreshortening Bone Modifiers** (enlarging the foreground sword hand and katana along the camera ray for punchy anime visual impact) + **Trailing-Edge Motion-Vector Smear-Frame Vertex Extrusion**, paired with high-wind VRM `secondaryAnimation` Verlet spring-bone chains, **45°-Rotated Manga Halftone Shadow Screentones**, and **Radial Manga Speed-Lines**.

![Guilty Gear Foreshortening, Smear Bone Modifiers, SpringBones and Speed-Lines](docs/renders/03_sunset_wind_springbones_action.png)

### 4. Anime Post-Process FX Suite & 2-Frame Critical-Hit "Impact Frames" (`1280x720` 2x2-SSAA)
4-way comparison of **#8 Anime Post-Process FX Suite**: **(1)** Variance-minimizing 4-quadrant **Kuwahara Painterly Filter** on distant sky/shrine + rotated **Halftone Shadow Screentones**, **(2)** **Radial Manga Speed-Lines** + prismatic aura, **(3)** **Impact Frame #1** (stark luminance-threshold black-and-white slash burst), and **(4)** **Impact Frame #2** (2nd-frame inverted black-to-white polarity flash).

![Anime Post-Process FX Suite and 2-Frame Impact Flash Breakdown](docs/renders/08_anime_postfx_impact_quad.png)

### 5. StudioCherno/Walnut Dear ImGui Docking Anime IDE (`1920x1080`)
Live `SakuraWalnutEditor` workspace inspecting `Victoria_Rubin.vrm`, real-time **512-pt FFT + 13-MFCC `F1`/`F2` Formant Lip-Sync** vowel meters (`Aa`, `Ih`, `Uu`, `Ee`, `Oh`), **256x256 SDF Face / Stencil Bang / Hair Fringe Shadow / Kajiya-Kay + MatCap Ring / Smooth-Normal Outline** controls, **ArcSys Foreshortening & Motion-Smear** toggles, **Lua 5.4 Coroutine REPL**, **`.sakupak` Archive Builder**, and **POSIX UDP Multiplayer Replication**.

![Walnut Editor Main Workspace](docs/renders/05_walnut_editor_main_workspace.png)

### 6. Visual Anime ShaderGraph Node Editor & Audio FFT Lip-Sync Sequencer (`1920x1080`)
Node-based anime shader authoring (`SakuraToonSkin_SDF`, `CelestialHair_KajiyaAngelRing`, `SpiritKatana_VoronoiAura`) with live GLSL 450 code generation, 3D audio mix waveform, and real-time Formant FFT spectrum histogram alongside the live VRM viewport.

![Walnut ShaderGraph and Sequencer](docs/renders/06_walnut_shadergraph_and_sequencer.png)

### 7. Additional Technical Breakdowns (`1280x720` 2x2-SSAA)

| Moonlit Shrine VFX + Screentones + Speed-Lines | 4-Pass Frame-Graph & VRM SpringBone/Collider Gizmos |
| :---: | :---: |
| ![Moonlit VFX and Speedlines](docs/renders/07_anime_vfx_speedlines_showcase.png) | ![4-Pass Frame-Graph Breakdown](docs/renders/04_engine_framegraph_breakdown.png) |

---

## Core AAA Anime Systems Implemented

1. **Real Binary glTF 2.0 / VRM Character Pipeline + 2D SDF Face Threshold Shadow Maps (`VrmCharacterAsset.hpp`)**
   - Dependency-light binary GLB / VRM 0.0 & 1.0 loader with `stb_image` embedded PNG texture decoding, 162-joint linear blend skinning, 41 facial morph targets, 55 mapped humanoid bones, and 16 Verlet `secondaryAnimation` spring-bone groups (`Victoria_Rubin.vrm`, CC0).
   - Replaces raw face triangle normals on `FaceSkin` with a **`256x256` 2D Signed-Distance-Field (SDF) Face Threshold Map** (`SdfFaceThresholdMap::evaluateShadow`), mirrored across the sagittal plane from `dot(headRight, L_horiz)` and thresholded by `0.5 - 0.5 * dot(headForward, L_horiz)` (*Genshin Impact* / *Honkai: Star Rail* technique) for smooth, crease-free cheek and nose cel shadows at every light angle.
2. **Stencil-Masked "See-Through" Eyes & Brows Over Hair Bangs (`SoftwareRenderer.cpp`)**
   -Deterministic submesh priority draws `FaceSkin` -> `EyeWhite` / `EyeIris` / `FaceLashLine` / `FaceBrow` / `EyeHighlight` (writing stencil bit `0x01` and caching eye/brow radiance) -> `HairFrontBang`, which blends over stenciled eye/lash/brow pixels at configurable `alpha = 0.35–0.55` without full order-independent transparency overhead.
3. **Depth-Offset Screen-Space Hair-to-Face Cast Fringe Shadows (`SoftwareRenderer.cpp`)**
   - Writes `HairFrontBang` and `HairBack` depths into a dedicated `hairDepthMask` + linear distance buffer and samples `hairDepthMask` offset along view-space light direction `(L_view.xy * pixelOffset)` on `FaceSkin` (`stencil & 0x02`) to cast crisp, non-swimming fringe shadows onto the forehead and upper cheeks.
4. **Kajiya-Kay Dual-Shift Specular + View-Dependent MatCap "Angel Ring" (`SoftwareRenderer.cpp`, `shaders/vrm.frag`)**
   - Combines a tight primary white Kajiya-Kay tangent-shifted highlight (`shift1`) with a wider secondary rose-violet shifted highlight (`shift2` modulated by VRM's embedded root-to-tip strand specular noise map `F00_000_Hair_00_spe`) plus view-space normal lookup `(N_view.xy * 0.5 + 0.5)` into VRM's embedded `Matcap_RimHair` sphere-add texture.
5. **Per-Vertex Smooth-Normal Baking & Vertex-Color Channel Masks for Gapless Inverted-Hull Outlines (`bakeSmoothOutlineNormalsAndMasks`)**
   - Spatial-hash welds coincident positions (`1e-4m` grid) at load time to average area-weighted face normals across UV seams and hard bevel edges (both on VRM meshes and the hard-edged katana blade), paired with baked per-vertex channel masks (`R` = outline width scale from `_OutlineWidthTexture` + silhouette taper, `G` = clip-space Z-bias for inner linework, `B` = shadow threshold bias).
6. **Perspective-Foreshortening & Smear-Frame Bone Modifiers (`ArcSysBoneSmearModifier`)**
   - *Guilty Gear*-inspired non-uniform camera-axis scale matrix `I + (s - 1) d d^T + (p - 1)(I - d d^T)` applied around active foreground limb pivots (`rightLowerArm`, `rightHand`, and attached weapon), paired with trailing-edge vertex extrusion along per-vertex frame-to-frame velocity (`dot(n, -vHat) > 0`) during fast slashes.
7. **Real-Time Audio 512-Point Radix-2 FFT / 13-MFCC & `F1`–`F2` Formant Phoneme Classifier (`AudioSystem.cpp`)**
   - Pre-emphasis (`1 - 0.97 z^-1`) + 512-sample Hann window + in-place Cooley-Tukey Radix-2 FFT + 20-band triangular Mel filterbank (`80–7600 Hz`) + 13-coefficient DCT-II MFCC vector + `F1` (`220–980 Hz`) / `F2` (`900–2950 Hz`) formant peak/centroid tracker classifying Japanese vowels (`Aa`, `Ih`, `Uu`, `Ee`, `Oh`) with coarticulation smoothing directly into `ExpressionComponent` (zero random phoneme cycling).
8. **Anime Post-Process FX Suite (`SoftwareRenderer.cpp`, `shaders/post.frag`)**
   - Depth-gated 4-quadrant variance-minimizing **Kuwahara Painterly Filter** on distant sky/architecture (`depth > 3.6m`, Makoto Shinkai gouache aesthetic), **45°-Rotated Manga Halftone Shadow Screentones**, **Radial Manga Action Speed-Lines**, and **2-Frame Stark/Inverted Threshold "Impact Frames"**.

---

## Honest Production-Readiness Gap Analysis: What SakuraEngine Still Lacks Compared to Wicked Engine

While SakuraEngine implements authentic algorithms for stylized VRM character rendering, Verlet spring-bones, node-based shader compilation, FFT/MFCC lip-sync, Lua 5.4 coroutines, localhost UDP packets, and a docked Walnut/ImGui toolset, **it is an educational/research vertical-slice prototype — NOT yet a battle-tested commercial game engine on par with Turánszki János's [Wicked Engine](https://github.com/Turanszkij/WickedEngine)**. Building and shipping a full commercial 3D game on SakuraEngine today would immediately hit the following concrete engineering gaps:

### 1. GPU-Driven RHI, Bindless Rendering & Hardware Feature Breadth
- **What Wicked Engine has**: Production DirectX 12 and Vulkan 1.3 backends with bindless descriptors (`Shader Model 6.6`), GPU-driven frustum + Hi-Z occlusion culling, mesh shaders, async compute queues, PSO caching/pre-warming, variable-rate shading, hardware ray-tracing (`VK_KHR_acceleration_structure` / DXR shadows, reflections, ambient occlusion, path tracer), DDGI (Dynamic Diffuse Global Illumination), clustered forward+ / tiled light culling for thousands of dynamic lights, virtual textures, and console/swapchain HDR10 output.
- **What SakuraEngine currently lacks**: SakuraEngine's showcase media and headless Walnut viewport rely on a CPU multi-threaded tile rasterizer (`SoftwareRenderer.cpp`) with a single directional shadow map (`1024x1024`) and fixed mood lights, while its `VulkanRenderer.cpp` path is a traditional single-queue forward/post pipeline without bindless descriptors, GPU occlusion culling, cascaded shadow maps (CSM), clustered lighting, hardware ray-tracing, or SPIR-V pipeline cache management. Complex scenes with 500k+ triangles or dozens of shadow-casting lights will bottleneck immediately on CPU skinning and draw submission.

### 2. Real Rigid-Body, Character Controller & Ragdoll Physics (`Jolt Physics`)
- **What Wicked Engine has**: Full integration of **Jolt Physics** supporting convex hulls, triangle-mesh static collision, character controllers (`Capsule` step-up, slope limits, moving platforms), ragdoll articulated constraints, vehicles, buoyancy, soft-body cloth, raycasts/shape-casts, and deterministic fixed-timestep stepping.
- **What SakuraEngine currently lacks**: SakuraEngine has **zero rigid-body or world collision physics engine**. It only implements custom Verlet `SpringBone` hair/skirt chains against analytic sphere/capsule/plane character colliders and simple two-bone analytic foot IK. You cannot walk a character across arbitrary level geometry, resolve wall/stairs collisions, shoot physics raycasts against world meshes, or simulate rigid bodies.

### 3. World Scale: Terrain, Foliage, Volumetric Clouds, Water & Streaming
- **What Wicked Engine has**: Multi-biome clipmap/chunked terrain with virtual splatmaps, ocean/water FFT simulation with refraction, volumetric ray-marched clouds + atmospheric sky scattering, lightmap baking, planar reflections, decals, impostors, automatic LOD generation (`meshoptimizer`), and asynchronous background asset/level streaming via a lock-free fiber/job system.
- **What SakuraEngine currently lacks**: SakuraEngine's stage is a small, in-memory courtyard scene loaded synchronously on startup. There is no terrain system, no HLOD/mesh simplification pipeline, no texture mip-streaming or BCn/ASTC block-compressed GPU texture pipeline (textures are decoded via `stb_image` into uncompressed RGBA8), no decals, and no asynchronous scene streaming.

### 4. Animation State Machines, Root Motion & Full-Body Rigging
- **What Wicked Engine has**: Full glTF skinning on GPU compute shaders (morph targets + 8-bone LBS + tangent recomputation), animation blend trees, cross-fading state machines, layered upper/lower-body masks, root motion extraction, and constraint solvers (`Aim`, `CopyTransform`, `FABRIK`).
- **What SakuraEngine currently lacks**: Skinning and VRM morph target blending currently execute on the CPU (`VrmCharacterAsset::updateAndSkinToScene`). There is no visual Animation State Machine / Blend-Space 2D locomotion graph, no root-motion extractor, no upper/lower body bone masking, and no inertialization blending between gameplay states.

### 5. Navigation Meshes, AI Pathfinding & Gameplay Framework
- **What Wicked Engine has**: Recast/Detour-grade navigation mesh generation, pathfinding queries, crowd avoidance, spatial octree/BVH scene queries (frustum, box, raypicking), and rich camera/input controllers (gamepad, XInput/SDL, touch, deadzones, action remapping).
- **What SakuraEngine currently lacks**: Zero NavMesh baking or A* pathfinding, no spatial acceleration structure (BVH/Octree) for fast world ray-picking or entity queries, and no cross-platform gamepad/action-mapping input layer.

### 6. Production Audio Hardware Backend & Compressed Streaming
- **What Wicked Engine has**: Low-latency native OS audio output (`XAudio2` on Windows, `SDL2`/`FAudio` on Linux) with lock-free ring buffers, Ogg Vorbis / Opus streaming for long music tracks, HRTF spatialization, and submix effect chains.
- **What SakuraEngine currently lacks**: `AudioEngine` mixes PCM buffers, Schroeder reverb, and 512-point FFT/MFCC formant lip-sync in memory and serializes `.wav` files, **but does not open a hardware OS audio device (`ALSA`/`PulseAudio`/`PipeWire`/`WASAPI`)** for real-time speaker output or microphone capture, nor does it stream compressed `.ogg`/`.opus` music from disk.

### 7. Production Multiplayer Netcode & Security
- **What Wicked Engine / commercial engines require**: Client-side prediction, server reconciliation, entity snapshot interpolation/extrapolation buffers, delta-compressed bitstreams, packet fragmentation/reliability channels (ENet / GameNetworkingSockets), lag compensation, and NAT traversal / DTLS encryption.
- **What SakuraEngine currently lacks**: `Networking.cpp` is a minimal raw non-blocking POSIX UDP socket sending fixed unencrypted avatar structs on localhost without reliability channels, congestion control, client-side prediction, rollback, or snapshot jitter buffering.

### 8. Production Editor Workflows (`Wicked Editor` vs `SakuraWalnutEditor`)
- **What Wicked Editor has**: Interactive 3D viewport ray-picked translate/rotate/scale gizmos (`ImGuizmo`-class manipulation), multi-selection, scene serialization/deserialization of every component to disk, prefab instancing, shader hot-reload, GPU timestamp profiler flamegraphs, terrain sculpting brushes, and multi-platform standalone game export.
- **What SakuraEngine currently lacks**: `SakuraWalnutEditor` provides genuine Dear ImGui Docking panels, inspector sliders, live Lua 5.4 execution, ShaderGraph GLSL generation, and `.sakupak` archive building, **but lacks interactive 3D mouse ray-picking/dragging of gizmos inside the viewport**, multi-entity prefab workflows, asset hot-reloading, and one-click standalone game executable bundling.

---

## Build, Test & Regenerate All Showcase Media

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure -V

# Render all 5 Studio CLI showcase shots (01..04, 08) at 1280x720 2x2-SSAA:
./build/SakuraStudioCLI --render-suite docs/renders

# Capture the 2 Walnut 1920x1080 IDE workspaces (05, 06) + Moonlit VFX shot (07):
./build/SakuraWalnutEditor --capture-suite docs/renders
```

---

## Repository Layout

```text
assets/models/             CC0 Victoria_Rubin.vrm (20.7K verts, 16 MToon mats, 28 PNGs, 41 morphs) + license
include/sakura/core/       aligned GPU std140 contracts, math/quaternion types, scene & smooth-normal mesh data
include/sakura/anime/      VRM 0.0/1.0 binary loader, 256x256 SDF face map, smooth-normal baker, ArcSys smear, rig
include/sakura/engine/     ECS/animation, VFX, ShaderGraph, 512-pt FFT/MFCC audio lip-sync, Lua 5.4, UDP, packager
include/sakura/editor/     StudioCherno/Walnut Dear ImGui Docking Anime IDE (SakuraEditorLayer)
include/sakura/renderer/   multi-threaded C++20 HDR renderer (SDF face, stencil bangs, fringe shadow, Kuwahara, AgX)
src/                       core, anime, engine subsystems, Walnut editor, Studio CLI, and Vulkan 1.2 backend
third_party/               StudioCherno/Walnut, Dear ImGui 1.93 (docking), Lua 5.4.7, and stb_image.h
shaders/                   GLSL 450 shaders (smooth-normal outline, SDF face, MatCap angel ring, Kuwahara, impact FX)
tests/                     automated unit & integration tests (VRM, SDF face, smooth normals, FFT/MFCC, Walnut IDE)
docs/renders/              8 lossless showcase PNGs (01..08) generated directly by the engine & Walnut IDE
```
