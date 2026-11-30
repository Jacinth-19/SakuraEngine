# SakuraEngine v0.10.7 — Anime 3D Game Engine & Studio IDE (Persona-5-Grade "Vermilion Slab" UI Art Direction + VulkanMemoryAllocator Sub-Allocator + BC7/RDO Compressed Texture Import + Real CJK Glyphs in 9 Languages + Hair Cards & 2-4 Bone Jiggle Chains + Adaptive Thermal Quality Governor + 73-Node Unity URP ShaderGraph + 4x4 Flipbook Sprite VFX & Sun Flare + GTA VI Living-World NPCs with CCTV & Alarm Crime Sources + Installable APK/IPA Containers + SMTP-over-TLS Crash Delivery + WebGPU/Console Export Descriptors)

![SakuraEngine Live Production Showcase](docs/renders/00_sakura_live_showcase.gif)

**SakuraEngine v0.10.0** is a C++20 / **Vulkan 1.3** stylized 3D action-RPG game engine, **Playable Game #1 Vertical Slice (*"Sakura Shrine Arena"*)**, hardware-ready global illumination & path-tracing runtime, and **StudioCherno/Walnut x Dear ImGui Docking x `imnodes` Studio IDE** (`SakuraWalnutEditor`). It unites:

- **"Vermilion Slab" Anime UI Art Direction (`v0.10.0`)**: the 8-screen RmlUi suite was rebuilt against the Persona 5 / anime-action UI teardowns — oblique `skewX` slabs instead of rounded glass, an ink `#0B0B12` / vermilion `#E5263F` / cream `#F7EDE0` core with **one guiding accent per submenu** (gold chapters, teal character), hard two-sided black shadows with no blur, a cut-paper diagonal title field, 100 ms hover transitions, a controller-aware **A/B/X/Y/LB/RB command bar**, and a real `z-index`ed toast. **Bold is a genuine display cut**: `assets/fonts/Anton-Regular.ttf` (SIL OFL 1.1) is baked for every `font-weight: bold` request instead of stamping the regular face, and the title/VN frames are dressed with five procedurally baked ornament sprites (`assets/ui/sprites`, `UiSpriteBakery`) rather than flat slabs. Rendered proof and the full reference→rule mapping: `docs/UI_ART_DIRECTION.md`, `docs/renders/31..36`.
- **Real GPU Sub-Allocator & Block-Compressed Textures (`v0.10.0`)**: **VulkanMemoryAllocator 3.2.1** now backs every buffer and image in `VulkanRenderer` (no `vkAllocateMemory`/`vkFreeMemory`/`findMemoryType` call sites remain; `vmaSetAllocationName` labels, `VMA_EXT_MEMORY_BUDGET` stats, `describeGpuMemory()` status line), and `TextureImporter` encodes **BC7 (fast `bc7enc` + `rdo_bc_encoder` rate-distortion path), BC1, BC3, BC5** with box-filtered mip chains, a `.sakutex` container, `unpack_bc7` decode and PSNR metrics — 512×256 RGBA8 → BC7 measures **3.0:1 at 51.7–52.1 dB in 102–271 ms**. Design + limitations: `docs/GPU_MEMORY_AND_TEXTURE_IMPORT.md`, proof sheet `docs/renders/37`.
- **Defold-Parity Deployment (`v0.10.0`)**: the bundler now writes `game.graph.json` (per-resource **SHA-1** `hexDigest`, computed by `sakura::Sha1`), a published `liveupdate.game.dmanifest` that lists excluded resources only, and a `[liveupdate]` mount triple (`mount_name` / `mount_priority` / `verify_engine_version`) in `game.project`, matching Defold's documented `liveupdate.add_mount(name, uri, priority)` model. Research + shipped-vs-open table: `docs/DEFLOLD_DEPLOYMENT.md`.
- **Vulkan Post-FX Parity (`v0.10.2`)**: GTAO, thin-lens bokeh DOF and TAA now exist as real compute passes (`post_velocity`, `post_gtao`, `post_bokeh_dof`, `taa_resolve`) dispatched by `VulkanRenderer` between the scene pass and the composite, fed by the engine's own G-buffer, with `SAKURA_VULKAN_POSTFX=0` as the escape hatch. The in-game DOF in `post.frag` is now the same thin-lens circle of confusion the captures use, so a capture can no longer look better than the game. Because this image has no Vulkan SDK, `tools/validate_shaders.cjs` compiles every shader through glslang (24 compiled / 4 skipped / 0 failed) and `testV0102VulkanPostFxChainContract` re-derives the push-constant layouts from the GLSL — which is how two real bugs surfaced: `vrm.frag` referenced `pc.toonParams.w` and `scene.sunDirection`, neither of which exists, so the VRM fragment shader could not compile at all. Alongside it the Vulkan scene now draws a stylized **Gerstner water plain** (Fresnel sky reflection, crest glint, Jacobian foam) and projects **decal stickers through the depth buffer** — clipped by a unit-cube volume, so they wrap geometry rather than only the floor — and the composite gained the analytic **height fog with Henyey-Greenstein sun in-scatter**, shadow-marched against the sun's shadow map so the in-scatter actually breaks into **light shafts**. The simulation solvers now move geometry instead of sitting in a header: `RagdollSkinBinding` turns ragdoll joints into a skinning palette, `LatticeDeform` embeds mesh vertices in the soft-body cage and deforms them trilinearly, `VehicleRig` produces body and per-wheel transforms (suspension, front-only steering, accumulating spin), and `emitFromMeshSurface` samples triangles by area for deterministic mesh emission — all four unit-tested, all four in `docs/renders/41_simulation_bindings.png`. The content layer that made the studio read as a test scene is now real: `makeSurfaceSet()` generates deterministic albedo/normal/roughness+AO maps per material (bound at material 1/3/8 instead of 1×1 white), and `makeSkyRadiance()` builds one lat-long environment with 8 prefiltered mip levels plus a cosine-convolved irradiance map (scene bindings 5/6) that the sky quad, the floor reflections, the water and every material read — so roughness becomes a mip lookup and the sun's disc finally comes from `scene.lightDir`. `--capture-pbr docs/renders/40_pbr_materials_ibl.png` renders it: five materials with their maps, IBL, traced mirror reflections and aerial perspective. The lightmap bake reaches the material: the irradiance bake is sRGB-encoded with a coverage mask in alpha, validated by the same `TextureUpload` plan a `.sakutex` uses, uploaded, bound at material binding 7 and folded into the material's ambient term (`docs/renders/39_lightmap_bake.png`). Virtual texturing closes its own loop: `VirtualTextureTable` flattens into a `kVtMissingSlot` page table that `vt_sample.comp` indexes on the GPU, misses come back through a feedback buffer and become resident pages for the next frame, and the resolved atlas feeds the water material. The chain, the environment passes and the VT path are compile-verified and contract-tested — constants and table layouts are read back out of the GLSL and compared against the CPU reference — but none of it has run on a GPU here: see the honest status in `docs/WICKED_PARITY.md`.
- **Wicked-Parity Post & Simulation Stack (`v0.10.1`)**: the effects and solvers Wicked Engine ships that this renderer lacked are now implemented and unit-tested — horizon-based **GTAO**, thin-lens **bokeh DOF**, per-pixel **motion blur**, **TAA** (Halton jitter, neighbourhood clamp, disocclusion rejection), analytic **volumetric height fog with light shafts**, **Gerstner water** with Jacobian foam, **tiled decal binning**, **virtual-texture page table + feedback** driving a GPU resolve, a deterministic **lightmap bake** that reaches the material sampler, **soft particles**, plus **soft-body PBD**, a **ragdoll** with hinge limits, **SPH fluid** with auto-calibrated mass and a **raycast-load vehicle**. The capture `docs/renders/38_postfx_parity_stack.png` is rendered through those passes end-to-end (`--capture-postfx`), and the studio gained a paint/scatter tool, a scene-wide undo/redo stack and the Vermilion Slab theme. Honest status (the GPU passes are **not** wired into the Vulkan frame yet, and DX12/Metal remain out of reach): `docs/WICKED_PARITY.md`.
- **Top-End Anti-Aliasing & Screen-Space Effects (`v0.10.5`)**: the critique was that the frame was flat, and three of the reasons were mechanical. **MSAA is rejected with an argument instead of a flag**: the cartoon outline is a 3×3 Sobel over the resolved g-buffer in `post.frag`, so multisampling cannot touch it, its width is already pixels and its transition is an analytic `smoothstep`; the outer silhouette is an inverted hull whose aliasing lives in the HDR colour buffer; and ~17 attachments would each become multisampled and resolved, costing bandwidth this renderer does not have at 1080p. The AA of record is therefore **FXAA** — the 8-tap `sampleHybridAA8` on the linear HDR buffer, now mirrored *exactly* by `renderer::fxaaFilter` so a unit test pins it. **Contact shadows** march 12 jittered steps over 1.25 m with a 0.40 m thickness test and ground props with a 41% occlusion seam at their base (1.0 on open floor), replacing the 4/8-step 0.045 m march that could not escape a prop's own silhouette. **SSR became general**: Fresnel-weighted (0.05 + 0.95·F), 28 steps at tier 2, confidence from screen-edge fade × step falloff, and the environment radiance map as the miss fallback (post set binding 5) — the `N.y > 0.88` floor-only gate is gone, so a sphere reflects. `--capture-screenspace docs/renders/42_screen_space_effects.png` renders one raytraced scene at 1 spp, 4×4 spp and 1 spp + FXAA with an 8× silhouette inset: hard steps go **776 → 542**. Honest status — TAA runs but is never fed a jittered projection, SSR falls back to a single static environment, and nothing has touched a GPU here — in `docs/WICKED_PARITY.md`.
- **Soft-Particle Second Pass, a Clocked Anime Sky, and a Real Car (`v0.10.6`)**: `softParticleFade()` had been tested since v0.10.1 and *unreachable* — billboards draw inside the scene pass, which cannot sample the depth attachment it is writing. The renderer now records a **second billboard pass** after the scene pass ends, into a colour-only render pass (`hdrScene_` loaded, no depth), where `hdrGBuffer_`'s `SHADER_READ_ONLY_OPTIMAL` final layout makes the depth a sampled image: `softBillboard.frag` computes each fragment's distance from the camera, asks the g-buffer how far the geometry behind it is, and dissolves the puff with the ported `softParticleFade()` (a particle past the surface is discarded, so no depth attachment is needed). `SoftwareRenderer` gained the same pass in CPU form and `--capture-car-sky docs/renders/43_car_sky_softparticles.png` renders the identical frame with a 0.55 m fade and with the old hard cut, side by side. The **anime sky is now a model** (`renderer::animeSky`): sun altitude from the clock (0 at 06:00 and 18:00, 62° at noon), a six-keyframe palette interpolated *by elevation* so sunset is continuous, sun and anti-solar phased **moon** directions, moon-as-key-light at night, and `animeSkyRadiance()` with cumulus + silver lining, stars, a Milky Way band and a moon kept under the bloom threshold — mirrored in `sky.frag` (told the night factor and moon phase through the UBO, never the clock; `K`/`J` advance and rewind it) and called directly by the software renderer, so a capture and the game cannot disagree about where the sun is. And the studio finally has a **sports car**: `makeSportsCar()` lofts eight cross-sections into a body, adds a glass greenhouse, four wheels, a wing, a splitter and lamps — **840 vertices / 1332 triangles, watertight (0 open edges), signed volume 5.51 m³**, 4.40 × 1.95 × 1.20 m on a 2.65 m wheelbase, deterministic, and drawn, shadowed and outlined by the Vulkan demo scene. GPU status is honest in `docs/WICKED_PARITY.md`: compile-verified, never executed here.
- **Volumetric Clouds, Caustics and Exact Planar Reflections (`v0.10.7`)**: the sky finally has *volume*. `renderer::CloudLayerSettings` / `cloudDensityAt` / `marchCloudLayer` describe a cumulus deck as a **height field** — each noise column owns its own top, so a ray crosses real gaps — marched in 32 dithered steps with a 3-tap sun march (60 m reach) for self-shadowing, Beer–Lambert extinction and energy-conserving in-scatter, with underside/top lighting so a grazing ray does not come out as bright as a sunlit summit. The sun is a *caller* parameter (a deck lit from a sun the sky disagrees with always reads as fake), and the noise hash is an **integer** hash because the old `fract(sin(dot(p,…))·43758.5)` is chaotic in its last bits: the same source built with `-mfma` and without produced different cloud fields (mean transmittance 0.918 vs 0.886), and a GPU's `sin` would disagree with both — `post.frag` now mirrors `hashUint` bit for bit. `causticAt()` is two warp-displaced ridge fields **centred on their own mean** (the first version was not, and switching it on dimmed the floor by 60% — the unit test caught it), wired into the wet zone of the floor in both `SoftwareRenderer` and `floor.frag`. And `planarReflectionMatrix` / `mirrorRayAboutPlane` / `mirrorCameraAboutPlane` give an **exact** mirror (`y' = 2h − y`, its own inverse; the camera is a double mirror so the image is not left-right swapped), traced against the car through the scene BVH. `--capture-atmosphere docs/renders/44_volumetrics_caustics_reflections.png` renders cloud slab, sunward forward lobe, caustics and the mirrored car through `SoftwareRenderer::renderFrame`; honest gaps (the GPU deck is a full-res composite march with no temporal reprojection, and nothing here has run on a device) in `docs/WICKED_PARITY.md`.
- **Gameplay Deepening Pass (`v0.10.0`)**: networking, VFX, animation, audio, AI and dialogue were taken past "compiled" into measured runtime systems — a socket-owning reliable-UDP session (per-lane ordered release, fragmentation, ack windows, standalone ack packets so a purely listening peer still acks, RTT/jitter), snapshot replication that deltas against a retained baseline with interest-radius filtering (**1216 B full vs 46 B delta for 40 entities, 26×**), a wall-clock-aged oriented blade ribbon (sample rejection, arc-length taper, alpha fade, 46 triangles over 2.78 m), one analytic two-bone IK solver now shared by the rig chain, an audio bus mixer with ducking/equal-power crossfade/soft limiter, decaying AI perception memory with velocity prediction and cover scoring, and a visual-novel dialogue director with backlog, rewind, flag/affection-gated choices and a codepoint-safe typewriter. Design + honest gaps: `docs/DEEPENING_PASS.md`.
- **Real CJK Text, Installable Mobile Containers & True SMTP TLS (`v0.9.1`)**: bundled **Noto Sans JP/SC/KR** subsets (SIL OFL 1.1, `tools/subset_cjk_fonts.py`) feed a **lazily packed CJK band** in the existing 1024×1024 `stb_truetype` atlas, so the `ja` / `ko` / `zh` localization tables now render actual kana, kanji, Hangul and hanzi (with a per-language Han-shape preference); the **Android export writes a real `.apk`** — genuine AXML `AndroidManifest.xml`, stored-ZIP container, `assets/*.sakupak` + LiveUpdate shard, optional `lib/arm64-v8a/*.so` and a JAR/v1 PKCS#7 signature — while iOS writes a `Payload/*.app` **`.ipa`** with a generated `Info.plist`; `SmtpMailTransport` performs **SMTP submission over TLS** (EHLO → AUTH PLAIN/LOGIN → MAIL → RCPT → DATA → QUIT, dot-stuffed, via `openssl s_client`); and **CCTV cameras + alarm panels** (`SurveillanceNetwork`) file crime reports with no NPC witness at all.
- **Mobile-Class Hair & Adaptive Quality (`v0.9.0`)**: alpha-clipped **hair cards** (no strand simulation, no blended transparency) built from 2–4 bone **jiggle chains** with stiffness/damping/swing clamping and idle sleep, shaded by a **Kajiya-Kay dual-lobe anisotropic highlight** (140 primary / 16 secondary, 0.45 wrap, 0.34 alpha clip); plus a **proactive, asymmetric Adaptive Quality governor** driven by a 120-frame **p95** probe that walks a monotonic MAX → HIGH → MEDIUM → LOW → CRITICAL ladder (render scale, SSAA, shadow distance 80→30 m, cascades, foliage bias, animation LOD 0→2, particle density) and never reloads an asset.
- **Unity-URP Material Authoring & AAA Sprite VFX (`v0.8.0`)**:
  - **73-Node Unity URP ShaderGraph (`ShaderGraph` / `MaterialRegistry`)**: 10 category catalog (Input, Math, Procedural, Anime Stylized, Utility/Logic, URP Master Stacks), `ShaderBlackboardProperty` Blackboard (Color / Float / Texture with reference names, exposed ranges & material overrides), per-node inline previews, 8 Sci-Fi & Stylized presets (`SciFi_CyberHologramScanline`, `SciFi_PlasmaForcefieldHex`, `SciFi_PhaseDissolveTeleport`, `Nature_FireEmberFlipbook`, ...), real GLSL 450 Master-Stack code generation for **every** catalog node (no placeholder fallbacks), Unity-parity **input retargeting** + **"+ Add Input" master-stack slots**, a docked searchable **Node Library** tab, the new **`Sun Flare Glare`** node, and URP-style `MaterialAsset` entity assignment.
  - **13x 4x4 RGBA8 Flipbook Sprite Atlases, `FlipbookVfxEmitter` & `SunFlareSystem` (`VfxSpritesAndSunFlare`)**: procedurally baked `256x256` 16-frame atlases for fire / volumetric smoke / Sci-Fi plasma / sakura magic / shockwave sparks / fireball explosion / electric arc / dust puff / water crown splash / ember mote / katana slash arc / heal sparkles / lens glint with bilinear sub-UV frame blending, six `AaaVfxPreset` emitters (`CampfireFlameAndSmoke`, `ExplosionFireballShockwave`, `SakuraMysticVortex`, `SciFiPlasmaCoreAnomaly`, ...), and a Unity-URP-style optical lens flare (12-ray starburst, anamorphic streak, 5 chromatic hexagonal aperture ghosts, optional SceneBVH sun occlusion).
  - **Clutter-Free Studio UX (`SakuraWalnutEditor`)**: Unity x Godot-minimal dock layout, Unity **`#FF8C1A`** selection silhouette outline (per-draw-call part-accurate, character-body only), `[F]` Focus camera framing, `Sun Flare` toggle, and an embedded `imnodes` URP ShaderGraph tab with Blackboard + Main Preview + live GLSL.
  - **Animation, Timeline & Living World AI (`GtaNpcCrashAndPlatform`)**: `HumanoidAnimRetargeter` (Mixamo / Unity-Mecanim / VRM canonical bone aliasing + hip/root-motion scaling), `InputRetargeter` (Xbox / DualSense / Switch prompt glyphs, JP confirm-cancel swap), multi-track `TimelineSequencer` (Camera / Animation / Dialogue / VFX / Lip-Sync tracks), **GTA VI-inspired `GtaViNpcSystem`** (24h schedules, perception, panic contagion, Utility/GOAP goals, RVO avoidance with color-coded humanoid proxy crowds, plus **witness-based policing**: only *observed* crimes are called in, producing suspect-description tokens, a 0-5 wanted ladder and dispatched guards), `CrashReporterSystem` (signal + watchdog capture, stacktrace JSON and RFC-5322 / `mailto:` email outbox), `DefoldPlatformBundler` (Windows / macOS / Linux / HTML5 / Android / iOS + LiveUpdate split archives) and `ExternalIdeLauncher` / `ScenePresetManager`.
- **Playable Game #1 Vertical Slice & Wicked-Parity Gameplay Core (`v0.7.0`)**:
  - **Dual-Backend RmlUi 6.2 (`VulkanRenderer` + `SoftwareRenderer`)**: Shared `RmlGpuDrawStream` (`20-byte` premultiplied `RmlGpuVertex`, `uint32_t` indices, clamped `VkRect2D` scissors, and `stb_truetype` shelf-packed RGBA8 glyph atlases) feeding both `shaders/rmlui_2d.{vert,frag}` inside `VulkanRenderer`'s post-tonemap UI subpass and `SoftwareRenderer` identically, paired with **`CanvasScaler`** (`wi::Canvas` virtual `1920x1080` DPI scaling) and **`LocalizationSystem`** (`wi::localization` multi-language YAML dictionaries in **nine** languages: `en`, `ja`, `es`, `fr`, `de`, `it`, `pt`, `ko`, `zh`).
  - **Unified Gameplay Input & 8-Frame Combo Buffer (`GameplayInput`)**: `down`, `press`, `release`, `hold`, 8-frame fighting/action-RPG `consumeBufferedAction`, radial stick deadzones, locked-cursor mouse orbit deltas, YAML action rebinding (`assets/config/input_bindings.yaml`), and Lua 5.4 `input.*` bindings.
  - **Capsule Hitboxes/Hurtboxes, Hit-Stop & Spring-Arm Camera (`CombatAndCamera`)**: Analytical `CapsulePrimitive` segment-segment intersections (`Startup -> Active -> Recovery`), single-hit-per-swing deduplication, hit-stop freeze frames, trauma camera shake, 2-frame B&W impact flash, world-projected enemy HP bars & outlined `FINISHER!` damage popups, and **`ThirdPersonSpringArmCamera`** with soft lock-on and Jolt + SAH BVH anti-clip wall/floor raycasts.
  - **Prefabs, VoxelNavGrid `48x48` A\*, EventBus & `RenderPath` Flow (`GameFlowAndPrefabs`)**: `PrefabRegistry` (`AstralKomainuGuardian`, `CrimsonOniWisp`, `SakuraHealCrystal`, `SpiritSlashProjectile` hierarchical ECS cloning + Lua `scene.Instantiate` + YAML level save/load), **`VoxelNavGrid`** Jolt obstacle voxelization + octile 8-way A\* + Bresenham string-pulling, pub/sub **`EventBus`** (`OnWaveSpawned`, `OnDamageDealt`, `OnEnemyDefeated`, `OnWaveCleared`), **`FadeManager`** (`SakuraCircleIrisWipe`, `DiamondSlashWipe`), and async `JobSystem` **`RenderPathPhase`** state machine (`TitleMenuPath -> LoadingScreenPath -> StageIntroPath -> ActiveArena3DPath -> PauseOverlayPath -> VictoryResultPath`).
- **Studio Tooling & Node-Graph Authoring (`v0.6.0`)**: Interactive **`imnodes`** node-graph editors for **Anime Material ShaderGraphs** and **Branching Visual-Novel / JRPG Dialogue Graphs**, **Tracy Profiler v0.11.1** (`TRACY_ON_DEMAND` + docked Frame Flamegraph), **Phosphor Vector Iconography** (`1,530` `ICON_PH_*` glyphs), and **`yaml-cpp` v0.8.0** asset persistence.
- **Deep AAA Anime Character & Multi-Heroine VRM 1.0 Pipeline (`v0.6.0`)**: **3-Heroine VRM 1.0 Squad Instancing** (`VrmPartyDirector`), **3D-Mesh-Topology 2D EDT Face SDF Baker** (`TopologyFaceSdfBaker`), **Jolt Physics v5 <-> VRM Verlet SpringBone World Collider Bridge**, and YAML-keyframed **ArcSys Foreshortening & Smear-Frame Timelines**.
- **Modern Vulkan 1.3 GPU-Driven RHI & Global Illumination (`v0.5.0`)**: Bindless Descriptor Indexing, Multi-Draw Indirect, `VK_EXT_mesh_shader` **64v/124t Meshlets**, **4-Cascade CSM**, **3-Bounce Monte Carlo Path Tracer + 3-Pass A-Trous SVGF**, **DDGI Octahedral Probes**, **4,096-Light Clustered Forward+**, **`16x16` Adaptive VRS**, **Sparse Virtual Textures**, and **HDR10 `ST.2084 PQ`**.

---

## `v0.8.0` Showcase — URP ShaderGraph, AAA Sprite VFX, Living-World NPCs & Clutter-Free Studio

### 21. Clutter-Free Studio UX: Unity `#FF8C1A` Selection Silhouette, Sun Flare & Sprite VFX (`1920x1080`)

`SakuraWalnutEditor` **`MainSceneStudio`** workspace in its Godot-minimal, clutter-free form: six-tab workspace pills (Scene / Game / Shader Graph / Dialogue / Settings / Preferences), a single clean toolbar (`Pause`, `Move`, `Rotate`, `Scale`, `[F] Focus`, `Outline`, `Sun Flare`, `NPC Crowd`, `Game UI`), scene hierarchy, the live viewport with the real **`#FF8C1A`** Unity selection silhouette hugging Victoria Rubin's body and held katana, the embedded ground-level campfire flipbook, and the Inspector (`Surface Material & Shader Graph`, `AAA VFX Sprites & Sun Flare`, `Animation Retargeting & Lip-Sync`, `Living World NPCs (GTA-AI)`, Lua script with `Open in External IDE`) above the **Materials & VFX** asset grid of generated 4x4 sprite sheets.

![Walnut Clutter-Free Studio with Unity Orange Selection Outline, Sun Flare and 4x4 Sprite VFX](docs/renders/21_walnut_minimal_studio_v08.png)

### 22. Unity URP 72-Node ShaderGraph, Blackboard, Master Stack & Multi-Track Timeline (`1920x1080`)

`ShaderGraphAndSequencer` workspace: the `SciFi_CyberHologramScanline` graph authored on the `imnodes` canvas (`Screen Position -> Scanline Frequency -> Scanline Sawtooth`, `Normal Vector` + `View Direction -> Glitch Rim`, Blackboard property nodes) feeding the **`Sci-Fi Hologram Master`** stack (`Holo Tint`, `Scanline / Grid`, `Rim Glow`, `Alpha`), the **Blackboard** column (`Hologram Cyan`, `Edge Glitch Magenta`), the **Main Preview** orb with generated **GLSL 450** source, and the video-game **`TimelineSequencer`** multi-track sequencer (Director Camera / Heroine Animation / AAA VFX Bursts / Voice & Lip Sync / Shader Rim & Dissolve).

![Unity URP 72-Node ShaderGraph, Blackboard, Master Stack and Multi-Track Timeline](docs/renders/22_urp_shadergraph_scifi_and_timeline.png)

### 23. AAA 4x4 Flipbook Sprite VFX, Optical Sun Flare & GTA VI Living-World NPCs (`1920x1080` 2x2-SSAA)

Foreground-verified 3D compositing: a ground-seated **campfire** (`CampfireFlameAndSmoke`), a rising **sakura mystic vortex** (`SakuraMysticVortex`) and a floating **Sci-Fi plasma core anomaly** (`SciFiPlasmaCoreAnomaly`), all sampled from the generated `assets/textures/vfx/*.png` 16-frame atlases; a **12-ray optical sun flare** with anamorphic streak and chromatic hexagonal ghosts anchored to the real sun direction; and five **GTA VI-inspired Living World NPCs** (Shrine Maiden, Street Merchant, Town Guard, Curious Tourist, Wandering Ronin) rendered from `GtaViNpcSystem::buildDebugCrowdMeshes()` crowd proxies reacting to the VFX spectacle with raised arms, gaze targets and archetype-colored attire.

![AAA 4x4 Flipbook Sprite VFX, Optical Sun Flare and GTA VI Living World NPC Crowd](docs/renders/23_aaa_sprite_vfx_sunflare_and_gta_npcs.png)

### 24. Procedural 4x4 Flipbook VFX Library — 13 AAA Sprite-Sheet Effects (`1920x1080`)

Every VFX sprite in the engine is **generated in code** (no downloaded textures): `VfxSpriteAtlasLibrary::generateAllAtlases()` bakes `256x256` RGBA8 4x4 flipbooks and exports them to `assets/textures/vfx/*.png`. This contact sheet samples four animation frames from each of the thirteen flipbooks — fire, volumetric smoke, Sci-Fi plasma core, sakura magic seal, shockwave & sparks, fireball explosion, electric arc, dust puff, water crown splash, ember mote, katana slash crescent, healing sparkles and lens glint — with Sci-Fi effects marked by a cyan accent and natural ones by sakura pink. Regenerate everything with `--capture-v08`.

![Procedural 4x4 Flipbook VFX Library](docs/renders/24_vfx_flipbook_library.png)

---

## `v0.9.1` Showcase — CJK Glyphs, CCTV/Alarm Crime Sources

### 26. Japanese HUD in the Playable Arena Workspace (`1920x1080`)

The **Game** workspace with the localization table switched to `ja`: the RmlUi HUD, the
companion party board and the wave banner are drawn from the Japanese table, and the inspector
now reports `ui.game_title = 26 UTF-8 bytes (drawn by RmlUi, not ImGui)` — the editor chrome stays
English by design, so the glyphs are judged where they actually render. The same dock also hosts the
new **4b. CCTV & Alarm Crime Sources** section with four cameras, two alarm panels and the buttons
that file an incident.

![Japanese HUD in the playable arena workspace](docs/renders/26_cjk_localization_ja_hud.png)

### 27. CCTV Cameras & Alarm Panels as Crime Sources (`1920x1080`)

`SurveillanceNetwork` installed its default shrine-town grid (torii gate, vault door, market lane and
plaza mast cameras, plus vault and stall alarm panels). The capture files a crime in front of the
gate and trips both panels: the ledger's last report is `Cam_Plaza_Mast left a description
('Pink kimono, drawn katana (CCTV)')`, no living NPC is involved, both panels show `SIREN`, the
wanted ladder sits at 5 stars after eight reports, and the police state flips to `RESPONDING`.

![CCTV and alarm crime sources in the Game workspace](docs/renders/27_cctv_alarm_crime_sources.png)

### 28-30. RmlUi Title Menu in Japanese, Korean and Simplified Chinese (`1280x720`)

The same `RmlGameUiSuite::TitleStart` screen rendered straight out of the suite in three scripts —
kana + kanji (61 codepoints packed), Hangul (112) and hanzi (162). Each codepoint was rasterised on
demand from the matching Noto Sans subset into the atlas' 512+ band, measured by `GetStringWidth` with
the same metrics, so the nav bar and every button label stay correctly laid out.

![Japanese RmlUi title menu](docs/renders/28_cjk_title_menu_ja.png)

![Korean RmlUi title menu](docs/renders/29_cjk_title_menu_ko.png)

![Simplified Chinese RmlUi title menu](docs/renders/30_cjk_title_menu_zh.png)

---

## `v0.9.0` Showcase — Hair Cards, Jiggle Bones & Adaptive Thermal Quality

### 25. Hair-Card Lab beside the Adaptive Quality Governor (`1920x1080`)

The new **Quality** workspace is two live panels. On the left the **Hair Cards & Jiggle**
lab rasterises three simulated masses (a 4-joint long back mass, two 3-joint side locks and
a 2-joint bang fringe) through `anime::buildHairCardMesh` + `anime::renderHairCardsOnto`:
alpha-clipped cards with a procedural strand mask, a root→tip colour ramp, and the
Kajiya-Kay dual-lobe highlight. The table underneath reports each mass's joint count, live
swing angle (6.8° / 3.7° / 4.6° / 2.5° after a scripted gust), stiffness, card count and
sleep state, and the LOD selector swaps the 14×6 card hero mesh for the 7×4 rigid or 2×2
shell fallback. On the right the **Adaptive Quality** governor shows its full ladder
(MAX→CRITICAL, with the documented 80 m → 50 m shadow distance), the live p95 frame graph,
the three scripted scenarios and the transition log from the capture run —
`MAX → HIGH` on sustained p95 misses, `HIGH → MEDIUM` pre-emptively on a rising thermal
trend with thin headroom, and `MEDIUM → HIGH` only after the 10 s calm window.

![Hair cards, jiggle bones and the Adaptive Quality governor](docs/renders/25_hair_cards_adaptive_quality.png)

The research split (what TiMi has published vs what this implementation infers) is written
out in [`docs/HAIR_AND_ADAPTIVE_QUALITY.md`](docs/HAIR_AND_ADAPTIVE_QUALITY.md).

---

## Editor Parity & Completeness Update

A pass over the whole IDE closed the gaps between "present" and "actually finished":

- **ShaderGraph codegen is complete.** Previously 23 of 72 node types emitted real GLSL and the rest fell back to a constant placeholder, so graphs looked fine in the preview but compiled to flat colours. All 73 catalog nodes now emit real GLSL (with injected `sk_hash` / `sk_noise` / `sk_fbm` / `sk_rgb2hsv` / `sk_hsv2rgb` / `sk_polar` helpers) and a regression test fails the build if any node type regresses to a placeholder.
- **Unity-parity node editing.** Dragging a wire onto an already-connected input now **retargets** that input (`ShaderGraph::retargetInput`) instead of leaving a stale duplicate; master stacks expose a **"+ Add Input"** button (`ShaderGraph::addMasterInput`); the left pane is a tabbed **Blackboard / Node Library** with search across all categories; the new **`Sun Flare Glare`** node reproduces the optical flare core, 6-point starburst and anamorphic streak inside the graph.
- **VFX library grew from 5 to 13 flipbooks** and from 6 to 13 presets (`DustKickUp`, `WaterSplashBurst`, `SwordSlashTrail`, `EmberRiseDrift`, `HealSparkleAura`, `ElectricArcDischarge`, `ExplosionFireballBurst`), each covered by a test that asserts the atlas actually contains visible pixels and that the preset spawns particles.
- **GTA VI-style witness policing.** `GtaViNpcSystem` now only escalates when a citizen *sees* the crime (vision-cone test), files a `CrimeReport` with a suspect description, climbs a 0-5 wanted ladder, dispatches shrine guards to the crime scene and cools back to zero when nobody keeps calling it in.
- **Localization grew to nine languages** (`en`, `ja`, `es`, `fr`, `de`, `it`, `pt`, `ko`, `zh`), all ASCII-transliterated so they render in the bundled Phosphor/ASCII glyph atlas.
- `ctest` no longer writes the shipped 256 px flipbooks: the VFX test exports into `build/test_out/vfx` instead of overwriting `assets/textures/vfx`.

See `docs/EDITOR_PARITY.md` for the feature-by-feature status map, the research notes (Unity Shader Graph, GTA VI witness systems, Godot / Defold platform bundling) and the remaining known gaps.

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

---

## Build, Test & Regenerate All Showcase Media

SakuraEngine builds cleanly out-of-the-box with CMake 3.22+ and a C++20 compiler. Every dependency — **Khronos `Vulkan-Headers` 1.3**, **`volk`**, **Jolt Physics v5**, **RmlUi 6.2**, **Lua 5.4.7**, **`yaml-cpp` 0.8.0**, **Tracy Profiler v0.11.1**, **`imnodes`**, **Phosphor Icons**, **StudioCherno/Walnut**, **Dear ImGui Docking**, **`miniaudio`**, **`stb`**, **VulkanMemoryAllocator 3.2.1**, and **`bc7enc_rdo`** — is vendored directly under `third_party/` and `assets/fonts/`. v0.10 also **pruned**: Slang, SPIRV-Cross, EnTT, ImGuizmo, Aftermath, GLM, spdlog, assimp and nlohmann/json are not in the tree and are not needed by any translation unit:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build build --parallel
ctest --test-dir build --output-on-failure -V

# Capture the v0.10.0 UI art-direction + BC7 import showcases (31..37):
./build/SakuraWalnutEditor --capture-v010 docs/renders

# Capture the v0.9.1 CJK / CCTV showcases (26..30, restyled by v0.10):
./build/SakuraWalnutEditor --capture-v091 docs/renders

# Capture the v0.9.0 hair-card + adaptive-quality lab (25):
./build/SakuraWalnutEditor --capture-v09 docs/renders

# Export canonical YAML localization/input/scene configs & capture v0.8.0 Studio / URP ShaderGraph / Sprite-VFX showcases (21..24):
./build/SakuraWalnutEditor --capture-v08 docs/renders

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
