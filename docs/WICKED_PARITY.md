# Wicked Engine Parity — Audit & What This Round Added

Reference: Wicked Engine's own [`features.txt`](https://github.com/turanszkij/WickedEngine/blob/master/features.txt)
(120 lines, fetched from `turanszkij/WickedEngine@master`). Every row below was checked against
this repository, not against older docs. Statuses mean:

- **Have** — implemented and exercised by tests or captures.
- **Added** — implemented in this round (v0.10.1 / v0.10.2).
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
| Virtual textures | page table, ancestor-mip fallback, one-shot feedback queue, occupancy mip bias, flat GPU table + `vt_sample.comp` resolve + feedback readback | `renderer::VirtualTextureTable`, `vt_sample.comp` |
| Material textures | procedural albedo / normal / roughness+AO per material, wired to the material samplers | `renderer::makeSurfaceSet`, material bindings 1/3/8 |
| Lightmap baking | deterministic cosine-hemisphere gather with AABB occlusion, sRGB encode, `TextureUpload` plan, material sampling | `renderer::bakeLightmapIrradiance`, `vrm.frag` binding 7 |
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
| DX12 and Metal renderers | **Open** | No D3D12/Metal device in this environment. macOS runs on MoltenVK (Vulkan on Metal) since v0.10.8, which is not a Metal backend: a native one would mean a second RHI and an MSL shader variant set |
| Console platforms (Xbox Series, PS5) | **Open** | Requires vendor SDKs and NDAs — cannot be built or verified here; Wicked has the same limitation |
| GPU integration of the new passes | **Partial** | The four compute passes (motion vectors, GTAO, bokeh DOF, TAA resolve) exist, compile to SPIR-V and are dispatched by `VulkanRenderer` between the scene pass and the composite; the water plain, the decal stickers and the height-fog shaft term are drawn in the scene/composite too. None of it has been executed here (no Vulkan ICD in this image), and each piece has an env kill-switch |
| Reversed-Z, MSAA, FXAA | **Open** | Depth buffer and pipeline state changes; not attempted |
| Environment reflections (probe/IBL) | **Added** | one lat-long radiance map with 8 prefiltered mip levels + an irradiance convolution, read by the sky quad, the floor, the water and every material; planar reflections arrived in v0.10.7 (exact ray about a single plane, plus a screen-space version in `post.frag`), but there is still no per-scene probe array |
| Parallax occlusion, displacement, tessellation | **Open** | Material/shader features not present |
| Volumetric clouds | **Added (v0.10.7)** | a height-field cumulus deck marched with self-shadowing, HG phase and Beer–Lambert extinction — CPU reference plus a `post.frag` march; still no 3D volume, no temporal reprojection and no half-res compute pass |
| FFT ocean, SPH/fluid in-engine, caustics | **Partial** | Analytic water and a tested SPH solver exist, but neither is driven by scene nodes; caustics (v0.10.7) are a stylised ridge pattern gated by the floor's wet mask, not a refracted photon map |
| Decals in the renderer | **Partial** | Projection + tile binning only; no decal draw pass or atlas |
| Lightmap bake integration | **Partial** | bake -> encode -> upload plan -> material sampler is wired; no GPU path-traced bounce, no per-vertex UV2, no `.sakutex` for atlases |
| Soft body / ragdoll in the scene | **Added (CPU)** | `RagdollSkinBinding` produces a skinning palette, `LatticeDeform` embeds mesh vertices in the soft body, `VehicleRig` drives body/wheel transforms and `emitFromMeshSurface` emits area-weighted particles; none of it is yet driven by the renderer's demo frame |
| Impostors, mesh-emitted GPU particles, texture atlas packing | **Partial** | area-weighted CPU mesh emission exists and is tested; the GPU particle path and impostors do not |
| Texture streaming for materials | **Partial** | `AssetResidency` + VT page table exist; no async material upload |
| Video decoding (H.264), Gaussian splats | **Open** | Out of scope for this pass |
| Multithreaded command recording | **Partial** | `JobSystem` is used for terrain/VT streaming only |

The honest summary: the *simulation and post-process* half of the gap list is now implemented and
tested; the *backend* half (DX12/Metal/consoles) and the *GPU wiring* of these passes are not.
Claiming otherwise would be the same "done because it compiles" mistake this pass exists to fix.

## v0.10.2 — the Vulkan path stops diverging from the captures

The v0.10.1 round added the reference implementations but left the shipping Vulkan frame untouched,
so a capture could look better than the game. This round closes that gap as far as a machine with no
GPU can honestly close it.

**Shader compilation is now part of the loop.** This image has no `glslc`, `glslangValidator`, no
Vulkan ICD, and `CMakeLists.txt` silently skips `shaders/*.comp` when it cannot find a compiler. So
`tools/validate_shaders.cjs` drives the glslang WASM build (`npm install @webgpu/glslang`) and
compiles every shader to SPIR-V:

```
node tools/validate_shaders.cjs        # 27 compiled, 4 skipped, 0 failed (31 shader files)
```

Skipped: `meshlet.mesh`/`meshlet.task` (WASM glslang has no mesh/task stages) and
`hybrid_raytrace.comp`/`pathtracer.comp` (need `GL_EXT_ray_query`). Both need a real Vulkan SDK.

**Two latent shader bugs fell out of that immediately** — `vrm.frag` could not compile *at all*:

| Bug | Effect | Fix |
| --- | --- | --- |
| `pc.toonParams.w` | the push-constant block had no `toonParams` member, so the VRM pipeline's fragment module failed `vkCreateShaderModule` | the unused `pad1` slot is now `toonParams` (same offset, `Scene.hpp` renamed to match) gating the 2D SDF face shadow |
| `scene.sunDirection` | the scene UBO field is `lightDir`; the name did not exist | face-SDF horizon direction now uses `scene.lightDir` |

**The default composite now matches the capture.** `post.frag` previously blurred with a
focus-range box (`(|d - focus| - range*0.35) / range`); it now uses the same signed thin-lens CoC as
`renderer::circleOfConfusion` and the same golden-angle gather (`2.39996323`) as
`renderer::bokehDof`, with the same 50 mm / f2.0 lens as `DofSettings`. Toggling between capture and
game no longer changes the depth-of-field response.

**The compute chain is wired.** `post_velocity.comp` → `post_gtao.comp` → `post_bokeh_dof.comp`
(which also multiplies the occlusion into the frame) → `taa_resolve.comp`, dispatched from
`VulkanRenderer::recordPostFx` between the scene pass and the tone-mapped composite, with the
composite sampling the chain's resolved RGBA16F image. Details:

- Push-constant layouts, descriptor bindings and the std430 block sizes are asserted by
  `tests/CoreTests.cpp::testV0102VulkanPostFxChainContract`, which parses the GLSL — so a shader edit
  that moves a field fails `sakura_core_tests` instead of corrupting uniforms on a device.
- The three passes read the engine's real G-buffer (`rgb` = view normal, `a` = linear view
  distance) rather than a synthetic depth/normal prepass, so no extra geometry pass is needed.
- `SAKURA_VULKAN_POSTFX=0` keeps the in-shader approximations, and a missing `.spv` or a failed
  pipeline create logs a warning and falls back instead of taking the frame down.

**What is still not true:** none of this has been executed on hardware. There is no Vulkan ICD in
the build image, no window, and no driver, so the chain is compile-verified and contract-tested but
not frame-tested. Motion vectors are camera-only (skinned and instanced draws do not supply a
previous-frame matrix yet), and the pass ordering assumes the G-buffer and scene colour are in
`SHADER_READ_ONLY_OPTIMAL` when the chain starts — true for the current scene render pass, but not
guarded if the attachment layouts change.

### Environment: water, decals and light shafts

| Feature | Where | State |
| --- | --- | --- |
| Stylized water plane | `shaders/water.vert`, `water.frag`, drawn by `VulkanRenderer` as one 128×128 procedural grid | **Wired**. Three Gerstner waves, analytic normals, Fresnel sky reflection, tight Blinn glint and Jacobian foam — constants asserted against `renderer::waterHeight`/`WaterSettings` by `testV0102EnvironmentPassesContract`. The stage stays dry (fragments inside the 14 m pedestal are discarded), so the plane reads as a flooded plain around the set |
| Height fog + light shafts | `post.frag`: `applyHeightFog`, `henyeyGreenstein`, `sunShadowVisibility`, `shaftLitFraction` | **Moved into the composite and shadow-marched.** The per-object exponential in `vrm.frag` and the distance-haze mix are gone; every surface is fogged once with `renderer::fogOpticalDepth`'s analytic height integral plus a Henyey-Greenstein sun term attenuated by an 8-tap march through the sun's shadow map (`kShaftSteps`), which is what turns the in-scatter into visible beams. Densities/falloff/anisotropy are asserted against `FogSettings` |
| Tiled decals | `post.frag::applyDecals` + the per-frame decal buffer (`PostDecalGpu`, 96 B stride) | **Wired as projected decals.** Six stickers (ring / burst / chevron SDF masks) are projected onto the reconstructed world position from the depth buffer, clipped by their unit-cube volume, so a sticker wraps whatever geometry it intersects instead of only the flat floor. `SAKURA_VULKAN_DECALS=0` empties the buffer. The CPU `binDecals` tile lists remain the reference for a tiled forward variant; the GPU path loops the decal buffer per pixel |

Honest caveat, unchanged: no frame of this has been rendered. The water plane is a stylized surface, not an
FFT ocean — no caustics, no refraction of the objects beneath it, no planar reflection probe. The decal
buffer holds a fixed demo set; there is no decal authoring UI and no atlas upload path yet, and the decal
loop is per-pixel (16 decals maximum) rather than tile-binned. The shaft march stops at the shadow map's
resolution — it has no blue-noise or temporal filter, so a moving light will shimmer.

### Virtual texturing: CPU residency, GPU sampling

The gap was never the page table — it was that nothing could *sample* it. The pipeline now is:

1. `renderer::VirtualTextureTable` keeps residency on the CPU (unchanged).
2. `VirtualTextureTable::buildFlatPageTable(texture, mipCount)` flattens it into one block per mip
   (`vtFlatPageAxis(mip)^2` entries, `kVtMissingSlot` = 0xFFFFFFFF for absent pages) — the layout the
   shader indexes, with `vtFlatMipOffset`/`vtFlatTableSize` shared by both sides.
3. `shaders/vt_sample.comp` resolves a uv/mip against that table, walks up to the finest resident
   ancestor exactly like `renderer::vtResolveSample`, computes the physical atlas address
   (`vtAtlasPageOrigin`), samples the atlas and writes the result.
4. Misses are appended to a feedback buffer with `atomicAdd`; `VulkanRenderer::drainVtFeedback()`
   reads the list back through `GpuMemoryAllocator::readBuffer` (new), marks those pages resident and
   re-uploads the table. That is the GPU→CPU half that did not exist before: one frame of latency,
   stated rather than hidden.
5. The resolved image is bound into the scene descriptor set (binding 4) and the water material
   samples it for its fine surface detail, so the path ends in pixels rather than in a debug buffer.

`testV0102VirtualTextureGpuSampling` checks the flat table's layout and sentinel, compares
`vtResolveSample` against `VirtualTextureTable::sample` across mips and uvs (including the ancestor
walk and the true-miss case), verifies the atlas page address, and parses `vt_sample.comp` for the
same axis/offset helpers, the sentinel and the feedback key packing
(`mip << 20 | y << 10 | x`).

**Not done:** the residency pattern is seeded in code (mip 0 full, part of mip 1) instead of streaming
from disk; the atlas is a procedurally baked page grid, not imported textures; there is no
`TextureUpload`-driven page uploader, and no per-material VT binding — one virtual texture feeds one
material. The lightmap half is described in the next section.

### Lightmap: the bake reaches the material

A deterministic bake existed; nothing consumed it. Now:

1. `renderer::makeLightmapGrid()` lays a texel-centre grid over the stage plane and
   `renderer::stageBakeLights()`/`stageBakeOccluders()` describe the demo rig (key light, a warm
   practical near one corner, a box proxy for the figure). Both the Vulkan renderer and the capture
   tool call those, so the bake they produce cannot drift apart.
2. `bakeLightmapIrradiance()` gathers a cosine hemisphere per texel against the occluder boxes.
3. `encodeLightmapRgba8()` sRGB-encodes the irradiance and puts the **coverage mask in alpha**, so a
   shader can tell an unlit texel from an unbaked one.
4. The encoded texels are wrapped in an `ImportedTexture` and validated by `planTextureUpload()` —
   the same plan a `.sakutex` asset goes through. The plan supplies the extent and format
   (`VK_FORMAT_R8G8B8A8_SRGB`) that `createTexture()` uploads with.
5. `vrm.frag` binds it at material binding 7 and folds it into the ambient term
   (`ambient = mix(ambient, ambient * 0.45 + bakedGi, bakeWeight * 0.75)`), with the stage bounds and
   plane height duplicated as `kLightmapHalfExtent` / `kLightmapPlaneHeight` and asserted by the test.

`--capture-postfx` also writes `docs/renders/39_lightmap_bake.png` (the 32x32 bake upscaled, 4096 B
RGBA8) so the bake is visible rather than described: peak 1.02 / mean 0.55 linear irradiance, the warm
practical in one corner and a dark contact ring where the figure proxy stands.

`testV0102LightmapBakeUploadContract` checks the grid layout and `uvOf`, that an open floor under a key
light receives light, determinism (bake twice, identical), that a slab overhead darkens the bake, the
sRGB endpoints/monotonicity/clamp, the coverage alpha, the upload plan (Rgba8Unorm, one level, exact
byte count) and the shader's binding 7 + coverage-alpha usage.

**Not done:** no path-traced bounce (the bake is direct + ambient only), no per-vertex lightmap UV2 —
the material projects the stage bake from above — and the atlas is not written as a `.sakutex` asset.
The shader fade keeps a tall mesh from being lit by the texel under its feet, but that is an
approximation, not a UV unwrap.

## v0.10.3 — the content layer (why the studio read as a test scene)

The previous rounds made the *pipeline* real. This one fixes the thing that actually made the frame
look like a test: **the surfaces were placeholders.** Every material sampler was bound to a 1×1 white
texel (or a 1×1 flat normal), every "reflection" was an analytic gradient, and the sun in the sky sat
at a hard-coded screen UV that had nothing to do with the light.

**What is now wired**

1. `renderer::makeSurfaceSet(size, seed, ...)` builds a deterministic albedo / tangent-space normal /
   roughness+AO map per material. `VulkanRenderer::ensureContentLayer()` uploads three 128×128 maps per
   material and binds them at material bindings 1 (base colour), 3 (normal) and 8 (roughness in r,
   AO in g). The samplers already existed — they were just being fed white.
2. `renderer::makeSkyRadiance()` builds a 256×128 lat-long radiance map from the studio sky plus a sun
   disc, with 8 prefiltered mip levels; `irradianceEquirect()` cosine-convolves a small copy into a
   32×16 irradiance map. Both are uploaded through a real mip chain (`createMippedTexture`, one
   `VkBufferImageCopy` per level at its own extent) and bound at scene bindings 5 and 6.
3. One environment serves everything: `sky.frag` reconstructs the view ray and draws the radiance map
   itself (and takes the sun disc from `scene.lightDir`), `floor.frag` reflects it through the
   roughness mip chain and takes its ambient from the irradiance map, `water.frag` samples it, and
   `vrm.frag` replaces the flat analytic ambient with `environmentIrradiance(envIrradianceTex, N)`
   modulated by the material AO, while its specular reflection is the same map at `roughness * maxLod`.

**Why the mip chain matters:** `textureLod(envRadianceTex, dirToEquirect(R), roughness * 7)` is a
roughness convolution only if the levels are genuinely blurred. Each level is a 4×4 box blur of the
previous level followed by a 2×2 reduction, so level 7 is a wide, low-resolution lobe. The unit test
measures the luminance variance falling from level 0 to level 7 and fails if it does not.

**The bug the tests caught:** the irradiance convolution weighted each equirect row by
`sin(theta)` where `theta` is measured from the equator, which overweights the poles and inflated every
irradiance value by ~1.57×. A uniform environment must integrate back to itself (`E/π = L`); that check
now exists and the convolution uses `cos(theta)`.

**Proof frame:** `--capture-pbr docs/renders/40_pbr_materials_ibl.png` renders five materials with their
procedural albedo/normal/roughness maps, IBL diffuse + prefiltered specular, 2×2 supersampling, traced
mirror reflections of the spheres in the floor, analytic contact darkening and aerial perspective into
the horizon. It is a real frame of this content layer, not a mock-up.

**What is still not true**

- The maps are **procedural, not authored**. There is still no imported art in a material slot; the
  `.sakutex` path exists and the descriptor set now reads per-material textures, but nothing ships a
  painted albedo/normal set.
- The environment is **LDR** (RGBA8 sRGB). A sun requiring values above 1.0 is clipped; an HDR target
  with an RGBA16F upload is the next step, and bloom currently hides the difference.
- **One** environment: no probe array, no capture-time probe baking, no SSR. Reflections are of the
  environment plus, in the capture only, traced spheres — the Vulkan frame does not ray-trace props.
- Normal mapping in `vrm.frag` is derivative-based (no tangent attribute), and the maps are 128×128:
  enough to break up a highlight, not a substitute for authored 2K art.
- Nothing here has been executed on a GPU in this image; the shaders compile to SPIR-V and the wiring
  is asserted by `testV0103ContentLayerShaderContract`.

## v0.10.4 — the solvers move geometry

`SoftBodyLattice`, `RagdollChain`, `VehicleDynamics` and the SPH solver were tested references with no
consumer. `include/sakura/engine/SimulationBinding.hpp` is the bridge, and every claim below is a unit
test:

1. **Ragdoll → skinning palette.** `RagdollSkinBinding::paletteFromJoints()` turns ragdoll joint
   positions into `world * inverseBind` matrices — the exact palette the GPU skinning shader eats. Each
   driven bone is rotated so its rest axis aims down its segment and translated onto the joint; bones a
   segment does not drive follow their nearest driven ancestor rigidly, so the mesh does not shear.
   Tested: the rest palette is identity, a fallen ragdoll's skinned joint lands within 2 mm of the
   ragdoll joint driving it, and the pose moves at least 0.25 m from rest.
   *The first version of this test read `palette * translate(0)` and "failed" — a palette maps bind
   space, so the joint has to be transformed at its bind-space position. The test was wrong, not the
   code, and the comment in `CoreTests.cpp` records that.*
2. **Soft body → vertices.** `LatticeDeform` embeds every vertex in a `resolution³` cage with trilinear
   weights; `deform()` moves them from the lattice's particles. Tested: an undeformed lattice reproduces
   the rest mesh to 1e-4 m, a settled soft body moves it, and the displacement stays bounded by the cage.
3. **Vehicle → transforms.** `VehicleRig` produces the body transform (position + yaw + suspension pitch)
   and four wheel transforms carrying compression, front-only steering and accumulated spin. Tested: the
   body sits on the reported position, the front axle leads along forward, only the front wheels steer,
   and spin accumulates frame over frame.
4. **Mesh emission.** `emitFromMeshSurface()` samples triangles by area (CDF), with a deterministic
   xorshift RNG. Tested: every particle lies on the surface, normals are unit length, a 1:9 area mesh
   yields a ~9:1 particle split (measured 9.75), and the same seed emits the same particles.

`--capture-simulation docs/renders/41_simulation_bindings.png` renders all four: the skinned ragdoll
joints with palette-transformed probe points, the soft-body cage with its deformed mesh ring, the
vehicle chassis with four suspension/steer/spin wheels, and 700 particles emitted from a sphere mesh.

**What is still not true**

- The bindings are **not yet called by `VulkanRenderer`**: the demo scene is a sphere assembly with no
  skeleton and no vehicle, so wiring them into its frame loop would be theatre. A skinned character
  (VRM) plus a scene-graph rig is the prerequisite, and `VrmSkin`/`VrmNode` already carry what it needs.
- No Jolt body coupling — the ragdoll is its own verlet chain, not a rigid-body simulation.
- **Soft particles are still CPU-only**: `softParticleFade()` is tested, but the billboard pass has no
  scene-depth sampler (billboards draw inside the scene pass, where the depth attachment cannot be
  sampled). Fixing that needs a second colour-only pass that samples the g-buffer depth — the next
  round's job, and it is stated here rather than implied by the function's existence.
- Emission is CPU-side; there is no GPU particle update, and no impostor path.

## v0.10.5 — the aliasing, the seam and the reflection that was only on the floor

The flatness critique had three names in it: stair-stepped silhouettes, props that float because nothing
darkens the floor under them, and reflections that existed on exactly one horizontal plane. All three are
implemented in the CPU reference (`renderer::fxaaFilter`, `renderer::screenSpaceContactShadows`,
`renderer::screenSpaceReflection`, `renderer::projectToScreen` in `src/renderer/PostProcessStack.cpp`),
ported to `shaders/post.frag`, and pinned by `testV0105ScreenSpaceEffects`.

**Why there is no MSAA.** This was the first question the critique implied, and the answer is structural:

1. The cartoon outline is not geometry. `computeWickedCartoonOutline()` runs in `post.frag` as a 3×3
   Sobel over the g-buffer's depth and normals, after the scene has already been resolved. MSAA cannot
   soften a mask that is computed from a resolved depth buffer — and it does not need to: the outline's
   width is already `thickness` in *pixels*, and its transition is an analytic `smoothstep`.
2. The outer silhouette is an inverted hull (`outline.frag`) drawn over the scene. What aliases there is
   the HDR colour buffer, which is exactly what FXAA filters.
3. The frame owns roughly seventeen attachments (HDR scene, g-buffer, velocity, TAA history, VT atlas,
   shadow map, radiance, irradiance, decals, …). Multisampling them all and resolving them all costs
   bandwidth, not samples, and this renderer is already bandwidth-bound at 1080p.

So the AA of record is **FXAA** (the existing 8-tap `sampleHybridAA8`, now mirrored *exactly* by the CPU
reference so a test can pin its behaviour), applied to the linear HDR buffer before the tonemap.

**Contact shadows.** A jittered march toward `scene.lightDir`: 12 steps over 1.25 m, a 0.40 m occluder
thickness, 0.015 m bias, multiplying the surface colour before the fog. It replaces the old 4/8-step
0.045 m march buried in `applyAnimeRtx`, which could not reach past a prop's own silhouette. In the
capture it reaches **41% occlusion** at a prop's base and returns 1.0 on open floor.

**SSR on every surface.** Fresnel-weighted (`0.05 + 0.95·F`), 28 steps × 0.20 m at tier 2 and 14 steps at
tier 1, with confidence = screen-edge fade × step falloff, and the environment radiance map as the
fallback on a miss (the post descriptor set grew to six bindings, 0–5, for it). The old gate
(`N.y > 0.88 && skyGroundColor.a > 0.02`) is deleted: a sphere reflects now, not just the studio floor.
Tested: a floor with a wall in front of it produces a hit inside the view; the same floor with no wall
reports a miss so the fallback runs; `projectToScreen` puts the view axis at (0.5, 0.5) and refuses
points behind the camera.

`--capture-screenspace docs/renders/42_screen_space_effects.png` renders one raytraced scene three ways —
1 spp, 4×4 spp, and 1 spp + FXAA — with an 8× inset on the sphere's silhouette against the lit floor, and
with the contact-shadow and SSR terms applied by the tested CPU functions in the same order `post.frag`
applies them. Hard steps (neighbouring-luma jumps over 0.18): **776** at 1 spp, **542** after FXAA. The
4×4 reference shows 689, which is not a contradiction: supersampling keeps a crisp edge inside each
pixel, while FXAA deliberately blurs along it.

**What is still not true**

- **TAA does not antialias.** The resolve pass (`taa_resolve.comp`) is real and runs when AA is enabled,
  but the Vulkan path never jitters the projection — `haltonJitter()` is only called by the editor capture.
  A temporal pass without jitter stabilises an image; it does not add samples. That is the second reason
  FXAA is the AA of record, and the reason TAA is not claimed as fixed here.
- FXAA is a filter, not a renderer: it cannot invent detail the g-buffer never had, and because it runs on
  linear HDR a 40:1 specular edge gets a wider blend than a tonemapped edge would.
- SSR is screen-space. Anything off-screen, behind a backface or occluded past the thickness test falls
  back to a **single static environment map** — there is no probe capture, no ray-traced reflection.
- Roughness for SSR is a **constant 0.25** in the CPU reference; the shader gates on `scene.lightCounts.z`
  and jitters the ray. The g-buffer carries no roughness channel, so there is no prefiltered roughness
  cone, only a fuzz.
- Contact shadows fade out past their 1.25 m ray. They are the seam under a prop, not a shadow solution.
- Soft particles are still deferred again: `softParticleFade()` is tested, but billboards draw inside the
  scene pass where the depth attachment cannot be sampled. A second colour-only pass is the fix.
- No GPU execution in this image: the `post.frag` claims are compile-verified
  (`tools/validate_shaders.cjs`, 27 compiled / 4 skipped / 0 failed) and mirrored by a unit-tested CPU
  port — not run on a device.

## v0.10.6 — soft particles get their pass, the sky gets a clock, the studio gets a car

### 1. Soft particles: the second billboard pass

`softParticleFade()` has existed and been tested since v0.10.1 while being *unreachable*: billboards draw
inside the scene render pass, and a pass cannot sample the depth attachment it is writing. Fading a
particle needs the distance to the geometry behind it, so the fade had nowhere to live.

The renderer now has a **second billboard pass**:

- `softRenderPass_` — one colour attachment (`hdrScene_`, `LOAD`), **no depth attachment**, final layout
  `SHADER_READ_ONLY_OPTIMAL`.
- It is recorded *after* `vkCmdEndRenderPass` of the scene pass and before the composite. That ordering
  is the whole trick: `hdrGBuffer_`'s `finalLayout` from the scene pass is already
  `SHADER_READ_ONLY_OPTIMAL`, so at that point it is a sampled image and not an attachment.
- `shaders/softBillboard.vert/.frag` — the same camera-facing quad, plus the world position, so the
  fragment stage can compute `length(world - cameraPos)` and ask the g-buffer how far the floor is.
  `softParticleFade()` is ported line for line; a particle past the surface gets alpha 0 and is
  discarded, so no depth attachment is needed for correctness.
- 20 puffs are drawn per frame — a drifting ring of stage mist and a steam column off the car.

`SoftwareRenderer::renderFrame` gained the same pass in CPU form (`RenderFrameSettings::softParticles`):
after the opaque scene, sorted back to front, each pixel fading by `softParticleFade(gBuffer.w,
particleDistance, softRange)` against the same function.

`--capture-car-sky docs/renders/43_car_sky_softparticles.png` is four 640×360 frames rendered through
that path: **MIST DEPTH FADE** (0.55 m range), **HARD BILLBOARDS** (the identical frame with
`softRange = 0`, i.e. the old hard cut), **MOON + STARS** (a 20.2 h clock aimed along the moon's own
azimuth, so the disc is in frame) and **GOLDEN HOUR** (18.12 h). The night panel is the weakest of the
four — stage mist in front of a moonlit sky washes the contrast out — and it is left in rather than
dropped, because it is the only frame that shows a night the sky model actually computed.

### 2. The anime sky has a model, a clock and a moon

Before this round the sky was three hard-coded colours in `makeSceneUniform` and a cloud band in
`sky.frag`; the software renderer had its own `MoodPalette`, tuned by hand. Neither could answer "what
time is it", so "sunset" was a preset someone liked.

`include/sakura/renderer/AnimeSky.hpp` is now the single source of truth:

- `animeSkySunElevation(hours)` — 0 at 06:00 and 18:00, +1 at noon, -1 at midnight; the sun's altitude
  peaks at 62°.
- `animeSkySunDirection` / `animeSkyMoonDirection` (the moon is anti-solar with a 14° tilt, which is
  where a full moon actually is) and `animeMoonIlluminatedFraction(phase)`.
- `animeSkyPalette` — six keyframes between deep night and noon, interpolated **by sun elevation**, so
  the palette is continuous through sunset instead of stepping at an hour boundary. Turbidity warms the
  horizon and lifts the ambient.
- `animeSkyLighting` — key direction/colour/intensity, fill and ambient. Below the horizon the **moon
  becomes the key light**, which is why a night scene still has a directional shadow.
- `animeSkyRadiance` — gradient, horizon glow, two-octave cumulus with a sun-side silver lining, stars,
  a Milky Way band, the sun disc with corona and a **phased moon** whose disc is deliberately kept under
  the bloom threshold.

The Vulkan UBO is filled from the palette every frame; `sky.frag` never looks at the clock — it is told
the night factor in `skyHorizonColor.a`, the cloud cover/sun scale/star intensity in `envParams` and the
moon phase in `lightCounts.w`. `K` advances the clock half an hour, `J` rewinds it. `SoftwareRenderer`
calls `animeSkyRadiance()` directly (its three moods are now three clocks: 17.55, 18.05, 22.5), so the
capture and the game cannot disagree about where the sun is.

Tested in `testV0106SkyAndCar`: sunrise/sunset at exactly 06:00/18:00, the midnight sun below the
horizon and the moon above it, night factor 0 at noon and 1 at midnight, the night zenith darker than the
day zenith, a warm horizon at golden hour and a cool one at noon, `sunUp` following altitude, moonlight
dimmer than sunlight, cloud cover 0 producing no clouds, phase 0.5 a full moon and 0 a new moon, the
night sky far darker than the day sky, the sun disc dominating its own sky, **no seam at the horizon**,
linear exposure and never-negative radiance.

### 3. A sports car that can be measured

`include/sakura/renderer/ProceduralMeshes.hpp` / `makeSportsCar()`: a lofted body (eight rounded-rectangle
cross-sections swept along the length, squashed underneath), a glass greenhouse, four wheels with a tyre
barrel, rim disc and annulus, a rear wing with supports, a splitter, sills and four lamp clusters. Each
part is a closed shell, so a scan of the mesh says whether it is watertight: **840 vertices, 1332
triangles, 0 open edges by position, signed volume +5.51 m³**, 4.40 m long, 1.95 m wide, 1.20 m tall,
wheels on the ground at the stated 2.65 m wheelbase / 1.62 m track. Deterministic, and a 90° yaw swaps
the footprint as it should. It renders through the software renderer's prop toon material (vertex colour
is the paint) and is appended to the Vulkan demo scene with its own material, casting shadows and drawing
an outline like any other prop.

### What is still not true

- **Nothing here ran on a GPU.** The second pass, the new sky shader and the car draw are compile-verified
  (`tools/validate_shaders.cjs`: 29 compiled / 4 skipped / 0 failed) and their maths is unit-tested on the
  CPU, but no Vulkan device exists in this image. The soft-billboard pass in particular is a *record*
  path: barriers and layout transitions are reasoned, not observed.
- The GPU soft pass draws 20 fixed puffs driven by `elapsedSeconds`, not the simulation's particle system:
  there is still no GPU particle emitter feeding it.
- The moon phase reaches the shader through `lightCounts.w` as a byte. That is a packing decision, not a
  UBO field, because adding one field would touch fifteen shader declarations.
- The car is a **procedural** mesh: it has no interior, no suspension animation and no wheel spin yet
  (the vehicle rig from v0.10.4 is not wired to it). Its Vulkan material uses the demo material path with
  vertex-colour paint rather than an authored paint shader with clearcoat.
- Sky time is manual (K/J). There is no day-night *cycle* driving it, and the environment radiance map is
  rebuilt only when the content layer is created, so the IBL lags a big clock change.

## v0.10.7 — cloud decks you can stand under, caustics that move, a mirror that is exact

Wicked's `features.txt` lists volumetric cloud / atmospheric scattering, caustics on water and planar
reflections. This round adds all three — with the CPU reference as the definition and the shaders as the
port, not the other way around.

### 1. Volumetric clouds: a height field, not a slab

`renderer::CloudLayerSettings` + `cloudDensityAt` + `marchCloudLayer` (`include/sakura/renderer/Volumetrics.hpp`,
`src/renderer/Volumetrics.cpp`):

- **Density is a height field.** Each noise column owns its own top (`columnTop = thickness · (0.05 + 0.95 ·
  field)`), so a ray crosses real gaps between puffs. The first version was a uniform slab with 3D-ish
  noise, and it integrated to overcast: 500 m of path averages any horizontal detail away, which is exactly
  what the first capture of this round looked like — a milky wash with no cloud in it.
- **The march** is 32 steps with a dithered start, a 3-tap sun march (60 m reach) for self-shadowing,
  Beer–Lambert extinction and energy-conserving in-scatter (`lighting · (1 − extinction) · transmittance`).
- **Lighting has shape**: the undersides get `0.30 + 0.70 · height`, the tops get `0.55 + 0.45 · height`,
  so a grazing ray that only ever sees the base of a deck does not come out as bright as one that crosses a
  sunlit summit.
- **The sun belongs to the caller** (`CloudLayerSettings::sunDirection`). A deck lit from a sun the sky
  disagrees with is the one thing that always reads as fake, so `--capture-atmosphere` feeds it
  `animeSkySunDirection()` and `animeSkyPalette().keyColour`.
- **The hash is integer, and that mattered.** The first version used `fract(sin(dot(p, …)) · 43758.5)`. That
  hash is chaotic in the last bits: building the library with `-mfma` and building the same file with plain
  `-O2` produced *different cloud fields* (mean transmittance 0.918 vs 0.886, min 0.657 vs 0.455) from the
  same source, and a GPU's `sin` would disagree with both. It is now `hashUint()` (an xorshift-multiply
  integer hash) on quantised cell coordinates, mirrored bit-for-bit in `post.frag`, so the CPU reference and
  the shader describe the same sky.
- A `maxMarchMeters` clip keeps a grazing ray from integrating tens of kilometres of field through 32
  samples, which aliases into static rather than haze.

### 2. Where it is wired

- **Software renderer (real path, produces the capture):** a quarter-resolution march (`CloudImage`), a
  separable 5-tap blur to kill the per-ray dither, then a bilinear lookup per sky pixel composited as
  `sky · transmittance + inscatter`, faded out at the horizon. When a cloud layer is set,
  `skyMood.sky.cloudCover` is forced to 0: two cloud models in one sky is a bug, not a feature.
- **GLSL:** `post.frag` carries the same density/march (`cloudDensity`, `marchClouds`), the same integer
  hash and the same 0.22 contrast window, and composites over sky pixels using the reconstructed view ray.
  `sky.frag`'s analytic band now reads `renderParams0.z` instead of `envParams.y`, and `VulkanRenderer` zeroes
  it when the volumetric deck is on, so the sky can never carry both.

### 3. Caustics

`renderer::CausticsSettings` / `causticAt`: two warp-displaced ridge fields, raised to a `sharpness` and
**centred on their own mean** (`0.5 / (1 + 0.35 · sharpness)`) before being applied, because caustics
redistribute light rather than add it. The first version was not centred, and the unit test caught it
immediately: mean 0.193, i.e. switching the effect on dimmed the floor by 60%. Depth falloff is
`exp(−depth · falloff)`.

Wired in `SoftwareRenderer` (puddle noise gates it, so the dry concrete keeps its texture) and in
`floor.frag` (`causticPattern`, gated by the floor's own `reflStrength` wet zone, doubled so the mean stays
1.0).

### 4. Planar reflections

`planarReflectionMatrix(h)` (`y' = 2h − y`, verified to be its own inverse), `mirrorRayAboutPlane`,
`isReflectableFrom` and `mirrorCameraAboutPlane` (which flips forward.y and *negates* up.x/up.z — a double
mirror, so the image is not left-right swapped). In `SoftwareRenderer` a `planarReflection` frame traces the
mirrored ray through the scene BVH and shades the nearest hit, darkened water underneath so the reflected car
reads against it; `post.frag` gained a screen-space `planarReflection()` for horizontal glossy surfaces.

### Proof

`--capture-atmosphere docs/renders/44_volumetrics_caustics_reflections.png` — four 640×360 frames through
`SoftwareRenderer::renderFrame`: **CLOUD SLAB FROM BELOW** (cover 66%, sky transmittance 45%, min 0.4%),
**SUNWARD: FORWARD LOBE**, **CAUSTICS ON THE WET FLOOR** (mean 54%, peak 100%) and **PLANAR MIRROR OF THE
CAR** (mirrored ray traced against the car's 1332 triangles). `testV0107Volumetrics` pins the march (density
in the slab and *not* below or above it, a broken deck that still has gaps, a deep deck that blocks light,
step-count convergence, the sun above the deck shadowing it, the far clip), the caustics (range, filaments,
mean ≈ 0.5, flat at contrast 0, depth falloff, time variation) and the mirror algebra (flip about the plane,
double reflection is identity, camera handedness, ray/origin signs).

### What is not true here

- **None of the GLSL ran on a GPU.** `post.frag`, `floor.frag` and `sky.frag` compile through glslang
  (29 of 31 shaders compile; the two that do not are `hybrid_raytrace.comp` and `pathtracer.comp`, which the
  validator cannot parse because it has no `GL_EXT_ray_query` — both predate this round) and their maths is
  mirrored by the unit-tested CPU functions — nothing more.
- The GPU deck has **no temporal reprojection, no half-res compute pass and no blue-noise offset**: it is a
  full-resolution march in the composite with a hash-jittered start, which is why the CPU path marches at a
  quarter of the resolution instead. A `clouds.comp` half-res pass with a depth-aware upsample is the next
  step, not a shipped one.
- The cloud field is **2.5D**: a 2D noise height field, not a 3D volume. There is no vertical wind shear, no
  multiple scattering, no powder term and no cloud shadow cast onto the ground.
- Cloud lighting has no shadow-map coupling: the deck does not darken when a cloud is between the sun and the
  camera except through its own sun march.
- Planar reflection in the software path is **one plane at y = 0**, traced against the car's BVH only (the
  stage, the torii and the character are not in that BVH in the capture); the GPU path is a screen-space
  march that shows nothing that is off-screen, exactly like the SSR it sits next to.
- Caustics are a **stylised ridge pattern**, not a refracted photon map: there is no water surface mesh
  coupling, no chromatic split and no per-light caustic.
- The CPU cloud pass costs ~1.4 s per 1280×720 frame at quarter resolution in this sandbox, so it is a
  capture path; it is not something to run at 60 fps.

## v0.10.8 — three platforms, one project, and what "shipping" means on each

Wicked Engine's answer to Windows/Linux/macOS is three project systems and three renderers (DX12 on
Windows, Vulkan on Linux, Metal on Apple). This engine made the opposite bet: **one CMake project and one
renderer**, with every platform difference expressed as data. This round makes that bet real instead of
implied.

### 1. The platform layer is code, not documentation

`include/sakura/platform/Platform.hpp` + `src/platform/Platform.cpp`:

- `platformInfo()` — OS, architecture, target triple, executable/library suffixes, default renderer,
  decided at compile time so a binary cannot misreport itself.
- `executablePath()` / `executableDirectory()` — `GetModuleFileNameW` on Windows, `_NSGetExecutablePath`
  on macOS, `/proc/self/exe` with a filesystem fallback on Linux.
- `assetSearchPaths()` / `findAssetDirectory()` — an ordered contract (env override → portable `<exe>/assets`
  → macOS `Contents/Resources/assets` → Linux `../share/sakura/assets` → cwd → ancestors of the exe and
  the cwd). **A directory called `assets` only counts if it carries the marker directories `fonts/` and
  `ui/`** — that rule exists because the first CI-preset run failed: an empty `build/ci/assets` left behind
  by a tool shadowed the real tree, and the test suite said "the game UI sheet is missing".
- `userDataDirectory()` — `%APPDATA%`, `~/Library/Application Support`, `$XDG_DATA_HOME`.
- `vulkanLoaderCandidates()` — `vulkan-1.dll`, `libvulkan.so.1`, and on macOS `libvulkan.1.dylib` /
  `libMoltenVK.dylib` including the Homebrew and `@executable_path/../Frameworks` locations.
- `requiredVulkanInstanceExtensions()` — on Apple, `VK_KHR_portability_enumeration` and
  `VK_KHR_get_physical_device_properties2`, consumed by `VulkanRenderer::createInstance()` which also sets
  `VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR`. Without that pair MoltenVK enumerates zero devices.
- `deploymentChecklist()` — per-platform, unit-tested items (loader, runtime, bundle, signing,
  distribution), and `--platform-report` prints them next to the resolved paths so a bug report carries the
  machine's real deployment state.
- `SharedLibrary` — one `dlopen`/`LoadLibrary` wrapper; the tests open libc / libSystem / kernel32 and
  resolve a symbol, so the wrapper is exercised rather than compiled.

### 2. The build system carries the platform

- `CMakePresets.json`: `linux-release`, `linux-debug`, `linux-ubsan`, `ci`, `windows-msvc`,
  `windows-ninja-clang`, `macos-arm64`, `macos-x64` (universal), `macos-xcode`, with matching build and
  test presets.
- `cmake/SakuraPlatform.cmake`: platform detection and target triple, a macOS deployment target of 11.0
  (MoltenVK's floor), Windows `/utf-8` and the UTF-16 build, Linux `$ORIGIN` RPATH, `.app` bundle properties
  from `cmake/MacOSXBundleInfo.plist.in`, an install layout shared by all three, and CPack output (ZIP /
  TGZ / DragNDrop).
- `-DSAKURA_STATIC_RUNTIME=ON` for a Windows build that does not need the MSVC redistributable.

### 3. Proof and honest status

Verified here: `cmake --preset linux-release` → build → 33/33 tests; `cmake --preset ci` → build →
`100% tests passed out of 1`; `--platform-report` output above. Configured but **not** verified: the
Windows and macOS presets, both of which need a machine this repository has never had.

What is not true:

- **No Windows or macOS build has been run.** The presets are written, the platform code is unit-tested on
  Linux, and the MoltenVK instance flags are reasoned from the extension's specification — not observed.
- **DX12 and native Metal do not exist.** Wicked ships them; this engine has one Vulkan backend plus
  MoltenVK. That is a real gap, not a packaging difference.
- **No signing automation.** The checklist names codesign/notarytool and Authenticode; no CI job runs them.
- **The Linux glibc baseline is a recommendation, not a test.** Nothing here builds in an old container to
  prove the ABI claim.
- **No GPU execution**, unchanged from previous rounds: the platform layer runs, the renderer does not.
- Console targets remain out of reach for the same reason as Wicked's: vendor SDKs and NDAs.

## v0.10.9 — the platform rows stop being claims

v0.10.8 wrote down how three platforms *would* build. That is the kind of sentence a repository can keep
telling itself for years, so this round replaced it with three jobs that either pass or fail on a machine
nobody here has touched.

### 1. What runs now

`.github/workflows/ci.yml`, three independent jobs, no `concurrency: cancel-in-progress` (a push and the
`pull_request` it opens are two runs of the same ref; cancelling one made macOS report "cancelled" instead
of anything useful):

| Job | Runner | Configure | Build | Test | Platform report |
| --- | --- | --- | --- | --- | --- |
| Linux x86_64 | `ubuntu-24.04`, GCC 13 | `linux-release` | full tree | 33/33 | `--platform-report` |
| Windows x64 | `windows-2022`, MSVC 2022 | `windows-msvc` | full tree | 33/33 | `--platform-report` |
| macOS arm64 | `macos-latest`, AppleClang / Xcode 26 | `macos-arm64` | full tree | 33/33 | `--platform-report` |

All three went green on `v0.10.9` — run
[`46579387336`](https://github.com/Jacinth-19/SakuraEngine/actions/runs/46579387336). The interesting part is not the green tick; it is
that crossing the line found nine things a Linux-only build structurally cannot see. They are tabulated in
[`docs/PLATFORM_DEPLOYMENT.md`](PLATFORM_DEPLOYMENT.md#what-crossing-the-platform-line-actually-cost-v0109):
Jolt's `dxc` dependency, the static-vs-dynamic MSVC runtime clash, Jolt pulling Metal headers into a C++
unity build, Apple defining `htonl`/`ntohs` as macros, a vendored header that relied on transitive
includes, CRLF-vs-LF turning a digest fixture into a mismatch, a Windows teardown crash reached through
RmlUi's process-global state, and two tests that assumed loopback sockets deliver instantly and that
elapsed wall-clock time is never zero.

### 2. The workflow reports its own failures

Run logs live behind `results-receiver.actions.githubusercontent.com`. From some environments that host is
unreachable, and `gh run view --log-failed` returns `EOF` rather than a compiler error — which is exactly
the situation this round started in. So every job ends with a `Report failure` step that posts the tail of
the failing log to the commit as a comment via `api.github.com`. All nine faults above were found that way.
A diagnostic path that only works when the network cooperates is not a diagnostic path.

### 3. Parks and honest edges

Two bugs found by CI were not portability bugs but *wrong tests*, which is worth saying out loud: an
assertion that compared a 300-step fluid against a 60-step one and passed on tolerance, and a UDP test that
assumed a datagram is already queued when `send()` returns. Making them correct made them stricter, not
weaker.

What is not true here:

- **Green does not mean the editor runs on Windows or macOS.** The runners have no GPU. Both platforms
  compile, link and pass the suite; nobody has opened a window, drawn a frame or measured a frame time there.
- **The GPU path is still unexecuted everywhere.** No Vulkan ICD here, and the Linux runner has no `glslc`,
  so CI builds `sakura_vulkan13_rhi_obj` — the object-library path — and compiles no shader.
- **Nothing is signed or notarised in CI — but a bundle now is built.** `macos-latest` runs the full suite
  and `cpack -DSAKURA_ENABLE_PACKAGING=ON`, which emits `Sakura Studio.app` inside `Darwin.zip`. What CI
  still cannot do is codesign or notarise it, so Gatekeeper warns on any other Mac.
- **DX12 and native Metal still do not exist**, unchanged from v0.10.8: MoltenVK is a Vulkan-on-Metal
  translation layer, not a Metal backend.
- **Console targets** remain out of reach for the same reason as Wicked's: vendor SDKs and NDAs.

## v0.10.9 (continued) — distribution, and the one mobile target that actually builds

Wicked Engine's answer to "how do I get a build" is: clone it, open the solution or Xcode project, build.
There is no release pipeline and no published artefacts; the console SDKs are private and the mobile
templates target Defold. This round closes the desktop half of that gap and opens one mobile target
honestly.

### 1. Every push ships archives, every tag ships a release

`cpack` produces one tree per platform and the three workflows upload it:

| Artefact | Built on | Verified how |
| --- | --- | --- |
| `SakuraEngine-0.10.9-Linux.tar.gz` | `ubuntu-24.04` | unpacked elsewhere in the same job, `--platform-report` run from inside it |
| `SakuraEngine-0.10.9-win64.zip` | `windows-2022` | built + 33/33 on the runner; CRT DLLs pulled in by `InstallRequiredSystemLibraries` |
| `SakuraEngine-0.10.9-Darwin.zip` | `macos-latest` | contains `Sakura Studio.app`; unsigned |
| `SakuraEngine-v0.10.9-android-debug.apk` | `ubuntu-24.04` + NDK 26 | `aapt2 dump badging` parses the manifest, `unzip -l` proves the library and assets are inside |

`.github/workflows/release.yml` triggers on a `v*` tag, rebuilds all four, writes `SHA256SUMS.txt` and
attaches them to a GitHub Release. `v0.10.9` itself was cut by that workflow.

### 1b. Per-platform game templates

Wicked Engine ships `Samples/Template_Windows`, `Template_Linux`, `Template_MacOS` and `Template_iOS`: four
starting projects, because it has three project systems and three renderers and the platform decides which
renderer you get.

`templates/minimal-game` is the equivalent starting point here, and it is deliberately **one** tree rather
than four: this engine is one CMake project with one renderer, so the platform differences are a preset, an
install layout and a package format — `CMakePresets.json` (`linux`, `windows`, `macos`), the install rules in
the template's `CMakeLists.txt`, and CPack's generator choice. The template builds the engine as a subproject,
runs a fixed-timestep loop, renders the showcase scene with the CPU reference renderer, writes PNGs, and
packages itself (`tar.gz` / zip-with-CRT / zipped `.app`). Verified in CI on all three platforms, including a run of
the packaged copy from an extracted archive.

What is honestly not equivalent: the template has no Android Gradle project, so there is no
`Template_Android` here — `templates/minimal-game/README.md` states what converting it to an APK requires and
points at the engine's own `android/` project. Wicked's iOS template has no counterpart at all.

### 2. Android: a real APK, from the same CMake project

Not a stub and not a Gradle-only demo: with `CMAKE_SYSTEM_NAME=Android` the top-level CMakeLists builds
`sakura_android` — the whole engine core (ECS, Jolt, RmlUi, Lua, audio, the software renderer) plus the
NDK's `native_app_glue` — and the manifest is `android.app.NativeActivity` with `hasCode="false"`. The
activity extracts the APK's `assets/` into `internalDataPath` on first launch because the engine's asset
discovery is filesystem-based, then renders the showcase rig on the CPU into the `ANativeWindow`.

Finding the first three faults took one CI run each: bionic does not declare `backtrace()` before API 33,
`SakuraPlatform.cmake` was reporting Android as "Linux" (wrong name, wrong triple), and the POSIX crash
handler had to be excluded. The APK then built and packaged on the first try after those.

What is not true here:

- **The APK runs on an emulator, not a handset.** CI boots an API 30 x86_64 AVD with KVM and SwiftShader,
  installs the APK, starts the native activity and asserts that `android_main` ran, the platform line was
  logged and a present path was recorded; the app's own boot log, logcat, exit reasons and screenshots are
  posted as a commit comment. A software GPU is not a phone.
- **The Android Vulkan surface exists; the upload does not work on SwiftShader.** `src/android/
  AndroidVulkanPresenter.cpp` creates a `VkSurfaceKHR` from the `ANativeWindow` (`VK_KHR_android_surface`),
  selects a device and queue family by present support and builds a swapchain — the CI emulator logs
  `presenting through Vulkan: SwiftShader Device (Subzero)`. The staging upload then fails because the driver
  returns a mapping whose first page is not mapped (`0x810000` for 8 294 400 bytes); the presenter probes the
  mapping, logs the failure and falls back to the window-buffer blit for the rest of the run instead of
  dying. Opt-in, and unverified on a real driver. What has *not* changed: the GPU/GLSL renderer is not ported
  to Android, so the phone still shows the software frame.
- **No iOS build at all.** The IPA writer is a container writer; iOS needs `CMAKE_SYSTEM_NAME=iOS`, an
  Xcode toolchain, provisioning profiles and a signing identity.
- **Nothing is signed for distribution**, on any platform: debug keystore on Android, unsigned `.app` on
  macOS, no Authenticode on Windows, and no notarisation anywhere.
- **The desktop archives are `RelWithDebInfo`-sized trees, not installers.** No MSI, no DMG, no
  AppImage, no auto-update.
