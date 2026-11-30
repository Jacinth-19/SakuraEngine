# Feature audit — what is actually done, what is only tested, what is not there

The question this document answers is blunt: *"is animation, audio, networking and the rest of Wicked
Engine all implemented and tested here?"* The answer is **no, not all of it, and "tested" needs a
definition.** This page is the honest ledger. It is written from the code in this repository, not from
the previous round's notes.

## How to read the states

| State | Meaning |
| --- | --- |
| **Runtime** | Implemented, and driven by something that runs: the editor, the studio CLI, the Vulkan demo, or the software renderer. |
| **Library + test** | Implemented as a real module with unit tests, but no runtime path calls it yet. It is not a stub, and it is not shipped behaviour either. |
| **Capture** | Rendered proof exists (`docs/renders/*.png`), generated through the same code the engine runs. |
| **Compile-only** | Present as GLSL/pipeline/descriptor code that has never been executed, because no GPU is available in this environment. |
| **Open** | Not implemented. |

Counts at this commit (`v0.10.8`): **56 headers, 61 implementation files, ~57 000 lines of engine code,
33 test functions (5 300 lines), 44 captures, 33 shaders.**

## Animation

| Feature | State | Evidence | What is actually missing |
| --- | --- | --- | --- |
| Skeletal skinning & pose evaluation | **Runtime** | `WickedAnimeRig`, editor viewport, captures 05–14 | Data-driven *clip* evaluation exists in the ECS layer but the demo rig poses procedurally, so the renderer never plays an authored `.glb` clip yet |
| Animation state machine (params, transitions, notifies) | **Runtime** | `AnimStateMachine` driven by the studio CLI | No blend-tree authoring UI; transitions are code-defined |
| Retargeting between humanoid rigs | **Library + test** | `testECSAnimationAndRetargeting` | Tested mapping, no UI |
| Two-bone IK | **Runtime** | `solveTwoBoneIk`, used by the rig arm chain | No foot-planting/physics IK |
| Hair cards + jiggle chains | **Runtime** | `HairCardsAndJiggle`, capture 30 | Single-LOD cards, no strand simulation |
| Morph targets / blend shapes | **Library + test** | `MorphTarget` in the VRM/expression path | Not driven by an authored clip in the demo scene |
| Expressions (VRM-style) | **Runtime** | Expression component + FFT lip-sync driving it | — |
| Ragdoll | **Library + test** | `RagdollChain`, `RagdollSkinBinding` in `testV0104SimulationBindings` | Not attached to a live character in the demo |

## Audio

| Feature | State | Evidence | What is actually missing |
| --- | --- | --- | --- |
| Hardware output device | **Runtime** | `AudioEngine::startHardwareDevice()` on miniaudio (ALSA/Pulse/WASAPI/CoreAudio, null fallback), started by the editor | No separate mixing thread: `mixFrame()` runs on the frame loop |
| Mixer: master/submixes/ducking/crossfade/limiter | **Runtime** | `AudioSystem`, used by the editor | No snapshot system (Wwise-style states) |
| 3D positional playback | **Runtime** | `update3D` + panning in `mixFrame` | No ray-traced occlusion or obstruction |
| Reverb | **Runtime** | Schroeder comb/allpass presets (shrine courtyard, etc.) | Presets only; no zone geometry |
| WAV + Ogg Vorbis import | **Runtime** | `AudioDeviceOgg.cpp` (stb_vorbis) | No streaming decode from disk for long tracks |
| Procedural voice/SFX synthesis | **Runtime** | `synthesizeAnimeVoiceLine/KatanaSlashSFX/ShrineKotoLoop` | — |
| Lip-sync | **Runtime** | FFT formant analysis feeding the expression component | — |

## Networking

| Feature | State | Evidence | What is actually missing |
| --- | --- | --- | --- |
| Reliable UDP (per-lane ordering, acks, fragmentation, RTT/jitter) | **Library + test** | `testV010ReliableUdpAndSnapshots` runs real loopback sockets | **Nothing in the engine opens a session yet** — there is no lobby, no connect flow, no netcode in a game mode |
| Snapshot replication (delta vs baseline, interest radius) | **Library + test** | 1216 B full vs 46 B delta for 40 entities | No client prediction or rollback |
| Lag compensation / reconciliation | **Open** | — | — |

The netcode is the clearest case of "implemented and tested" ≠ "shipped": it is a correct protocol
library with a green test that binds two sockets on localhost, and no game uses it.

## Rendering

| Feature | State | Evidence |
| --- | --- | --- |
| Vulkan 1.3 RHI, VMA sub-allocation, bindless-ish resource set | **Compile-only** | `VulkanRenderer.cpp` compiles; no GPU in this environment |
| Anime sky model, volumetric clouds, caustics, planar reflections | **Runtime (CPU) + Compile-only (GPU)** | captures 43, 44; `post.frag`, `floor.frag` |
| Post stack: GTAO, bokeh DOF, motion blur, TAA, FXAA, SSR, height fog | **Runtime (CPU) + Compile-only (GPU)** | capture 38, 42 |
| PBR materials, IBL, lightmap bake, virtual texturing | **Runtime (CPU) + Compile-only (GPU)** | captures 39, 40 |
| Path tracer / ray query | **Library + test + Compile-only** | `pathtracer.comp`, `hybrid_raytrace.comp` |
| MSAA | **Open, by decision** | 3×3 Sobel outline is a post pass; ~17 attachments would need to be resolved (see `WICKED_PARITY.md`) |
| DX12 / Metal backends | **Open** | One Vulkan backend, plus MoltenVK on macOS (see `PLATFORM_DEPLOYMENT.md`) |

## Simulation, gameplay, tools

| Feature | State | Evidence |
| --- | --- | --- |
| Rigid body physics (Jolt) | **Runtime** | `JoltPhysicsSystem` used by the editor and provenance suite |
| Soft body (PBD), SPH fluid, vehicle dynamics | **Library + test** | `testV0104SimulationBindings` |
| Navmesh pathfinding, AI perception | **Runtime** | editor NPC layer, capture 32 |
| Lua scripting (5.4.7 VM) | **Runtime** | behaviour coroutines in the editor |
| ECS | **Runtime** | `ComponentManager` in the editor and CLI |
| Terrain streaming, live-update mounts, asset packaging | **Runtime** | `testV010WorldTerrain...`, `testV010DefoldContentAddressing` |
| Dialogue/VN director with backlog & flags | **Runtime** | editor panel + `DialogueSystem` |
| RmlUi UI suite, Vermilion Slab theme | **Runtime** | captures 31–36 |
| Shader graph → GLSL codegen | **Runtime** | editor node tab, `testV080UrpShaderGraph...` |
| Profiler (Tracy zones), adaptive quality governor | **Runtime** | editor status bar |
| Editor: paint/scatter, undo/redo, gizmos | **Runtime** | `ScatterAndHistory`, `ViewportGizmoUndo` |
| Video decoding (H.264) | **Open** | — |
| Gaussian splats | **Open** | — |
| Impostors | **Open** | — |
| FFT ocean | **Open** | Analytic Gerstner water instead |
| Voxel GI, surfel GI | **Open** | DDGI volume exists as data + shader, not as a runtime GI solution |

## The summary

- **Implemented and driven by the engine:** the anime renderer's CPU path, the editor, the UI suite,
  animation posing and IK, hair/jiggle, audio (including a real hardware device), physics, navmesh, Lua,
  terrain streaming, packaging, the dialogue system, the profiler.
- **Implemented and tested but not yet driven:** netcode, SPH/soft body/vehicle, retargeting, morph
  targets, the path tracer's GPU half.
- **Written but never executed:** every GPU pass. There is no Vulkan ICD in the build environment, so
  the shaders are compile-verified (glslang) and the maths is mirrored by tested CPU functions — and
  nothing more is claimed.
- **Not implemented at all:** DX12/Metal backends, MSAA, video decode, Gaussian splats, impostors, FFT
  ocean, voxel/surfel GI, client-side prediction.

Anyone reading a feature list — including ours — should ask which of those four buckets a line is in.
This table is the answer for this repository at this commit.
