# Wicked Engine Parity — Audit & What This Round Added

Reference: Wicked Engine's own [`features.txt`](https://github.com/turanszkij/WickedEngine/blob/master/features.txt)
(120 lines, fetched from `turanszkij/WickedEngine@master`). Every row below was checked against
this repository, not against older docs. Statuses mean:

- **Have** — implemented and exercised by tests or captures.
- **Added** — implemented in this round (v0.10.1).
- **Partial** — a real implementation exists but does not cover the whole feature.
- **Open** — no implementation.

## Added this round

| Area | What shipped | Where |
| --- | --- | --- |
| SSAO/GTAO | horizon-style occlusion over a linear-depth + view-normal buffer, applied to colour | `renderer::gtaoOcclusion`, `applyOcclusion` |
| Bokeh DOF | thin-lens CoC + golden-angle scatter-as-gather | `renderer::circleOfConfusion`, `bokehDof` |
| Motion blur | per-pixel velocity gather | `renderer::motionBlur` |
| TAA | Halton jitter, neighbourhood clamp, depth/velocity disocclusion rejection | `renderer::haltonJitter`, `taaResolve` |
| Volumetric fog + light shafts | analytic exponential height integral, Henyey-Greenstein in-scatter | `renderer::fogOpticalDepth`, `applyFog` |
| Interactive water | Gerstner sum, analytic normals, Jacobian crest foam, Fresnel shading | `renderer::waterHeight/Normal/Foam/shadeWater` |
| Tiled decals | projector UV + screen-tile binning (the lists a tiled forward pass uploads) | `renderer::projectIntoDecal`, `binDecals` |
| Virtual textures | page table, ancestor-mip fallback, one-shot feedback queue, occupancy mip bias | `renderer::VirtualTextureTable` |
| Lightmap baking | deterministic cosine-hemisphere gather with AABB occlusion | `renderer::bakeLightmapIrradiance` |
| Soft particles | depth fade + depth-buffer collision response | `renderer::softParticleFade`, `collideParticleWithDepth` |
| Soft body | PBD lattice (structural + shear constraints, ground friction) | `SoftBodyLattice` |
| Ragdoll | verlet chain with hinge limits, pinning, ground contact | `RagdollChain` |
| SPH fluid | poly6/spiky/viscosity kernels, spatial hash, auto-calibrated mass | `SphFluid` |
| Vehicle | raycast-style load transfer, bicycle yaw, friction circle, grip limits | `VehicleDynamics` |
| Editor history | undo/redo stack with coalescing and capacity | `editor::CommandStack` |
| Paint/scatter | deterministic seeded brush, slope mask, stroke-level undo | `editor::ScatterTool` |
| Studio palette | Vermilion Slab ImGui theme (`themeIndex == 3`) | `ApplyMinimalStudioTheme` |

Proof: `docs/renders/38_postfx_parity_stack.png` is rendered **through these passes**
(`--capture-postfx`) — analytic ray-cast scene → GTAO → bokeh DOF → height fog → water shading →
4-frame TAA → ACES tonemap. Reported on capture: GTAO mean 0.875 / min 0.352, CoC 1.70 px at
20 m, fog optical depth 0.371 at 30 m, water height 0.184 m.

## Already at or above parity

ECS (sparse-set), Lua 5.4 + coroutine scheduler, `wi::Archive`-style serialization, skeletal and
morph-target animation, VRM 0.0/1.0 + glTF extensions, springs/colliders, IK, capsule shadows,
trail renderer, emitted + hair/grass particles, 3D audio with submix/reverb presets, weather and
force-field components, 4-cascade CSM, clustered forward+ (superset of tiled forward), GPU
culling + meshlets, VRS, DDGI, SVGF path tracing, HDR10, Jolt rigid bodies, navmesh pathfinding,
terrain streaming, virtual-texture *page management*, RmlUi + ImGui UI. Networking (`RudpSession`
with lanes/fragments/acks/RTT, `SnapshotReplicator` deltas) now exceeds `wi::network`.

## Still open

| Feature | State | Why / what is missing |
| --- | --- | --- |
| DX12 and Metal renderers | **Open** | No D3D12/Metal SDK or device in this environment; a Metal path would mean MoltenVK or a Metal RHI plus a second shader variant set |
| Console platforms (Xbox Series, PS5) | **Open** | Requires vendor SDKs and NDAs — cannot be built or verified here |
| GPU integration of the new passes | **Open** | `PostProcessStack` is the reference implementation plus the capture path; no `*.comp` shader or `VulkanRenderer` pass consumes it yet, so the shipping Vulkan frame is unchanged |
| Reversed-Z, MSAA, FXAA | **Open** | Depth buffer and pipeline state changes; not attempted |
| Planar & cubemap reflections, refractions | **Open** | No reflection pass; hybrid ray tracing covers some cases but not these |
| Parallax occlusion, displacement, tessellation | **Open** | Material/shader features not present |
| Volumetric clouds | **Open** | Height fog + HG in-scatter only |
| FFT ocean, SPH/fluid in-engine, caustics | **Partial** | Analytic water and a tested SPH solver exist, but neither is driven by scene nodes |
| Decals in the renderer | **Partial** | Projection + tile binning only; no decal draw pass or atlas |
| Lightmap bake integration | **Partial** | CPU bake exists; no GPU path-traced bounce and no asset format for the atlas |
| Soft body / ragdoll in the scene | **Partial** | Solvers are standalone; not yet bound to Jolt bodies or skinned meshes |
| Impostors, mesh-emitted GPU particles, texture atlas packing | **Open** | — |
| Texture streaming for materials | **Partial** | `AssetResidency` + VT page table exist; no async material upload |
| Video decoding (H.264), Gaussian splats | **Open** | Out of scope for this pass |
| Multithreaded command recording | **Partial** | `JobSystem` is used for terrain/VT streaming only |

The honest summary: the *simulation and post-process* half of the gap list is now implemented and
tested; the *backend* half (DX12/Metal/consoles) and the *GPU wiring* of these passes are not.
Claiming otherwise would be the same "done because it compiles" mistake this pass exists to fix.
