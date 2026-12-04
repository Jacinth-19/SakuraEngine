# Editor Parity & Completeness Map

This document tracks the "make the studio feel finished" pass: what each requested feature maps to in
the codebase, what was actually added in this round, and what is still open. Paths are relative to the
repository root.

## 1. Shader Graph (Unity URP parity)

| Request | Where it lives | Status |
| --- | --- | --- |
| ImNodes node graph, Unity-style | `src/editor/SakuraWalnutEditor.cpp` (`DrawShaderGraphPanel`), `third_party/imnodes` | Done |
| Full URP node library | `ShaderNodeType` (73 types) + `ShaderGraph::allUrpNodeCatalog()` | Done |
| Searchable node creation | Docked **Node Library** tab (categories + search) *and* the `+ Add URP Node` popup | **Added** |
| "Add Input" on master stacks | `ShaderGraph::addMasterInput()` + orange `+ Add Input` button inside every master node | **Added** |
| Link retargeting (drag onto an occupied input) | `ShaderGraph::retargetInput()`, used by the `IsLinkCreated` handler | **Added** |
| Real GLSL for every node | `ShaderGraph::compileToGLSL()` | **Fixed** — was 23/72 nodes, now 73/73 (tests fail on regressions) |
| Sun flare as a graph node | `ShaderNodeType::SunFlareGlare` (core + 6-point starburst + anamorphic streak) | **Added** |
| Shader → Material → GameObject | `MaterialRegistry::createMaterial` / `assignMaterialToEntity`, `+ Create Material & Apply to Selected` | Done |
| Sci-fi and non-sci-fi presets | `makeSciFiCyberHologramPreset`, `makeSciFiPlasmaForcefieldPreset`, `makeSciFiPhaseDissolvePreset`, `makeAnimeSkinSdfPreset`, `makeCelestialHairAngelRingPreset`, `makeSpiritBladeAuraPreset`, `makeNatureFireEmberFlipbookPreset`, `makeStylizedWaterCausticsPreset` | Done |

## 2. VFX

| Request | Where it lives | Status |
| --- | --- | --- |
| AAA sprite-sheet VFX, generated not downloaded | `VfxSpriteAtlasLibrary::generateAllAtlases()` (256x256, 4x4, RGBA8) | Done |
| All basic effects | 13 kinds: fire, smoke, plasma, sakura, shockwave, **fireball explosion, electric arc, dust puff, water crown splash, ember mote, katana slash arc, heal sparkles, lens glint** | **Expanded 5 → 13** |
| Emitter presets | 13 `AaaVfxPreset` values (6 existing + 7 new) | **Expanded 6 → 13** |
| Optical sun flare | `SunFlareSystem::renderOnto()` (12-ray starburst, chromatic ghosts, anamorphic streak, SceneBVH occlusion) | Done |
| Shipped PNGs | `assets/textures/vfx/*.png`, exported by the editor on start and by `--capture-v08` | Done |
| Visual proof | `docs/renders/24_vfx_flipbook_library.png` | **Added** |

## 3. Living-world NPCs (GTA VI research)

Researched witness-based policing before implementing:

- Rockstar's public statements describe more than 600,000 NPC animations, NPCs that notice being
  followed/eavesdropped, and a crime loop where **witnesses report you and the police respond to a
  description** rather than the engine knowing about the crime automatically
  ([GTA 6 AI open world fact-check](https://wilson.com.np/gta-6-ai-open-world/),
  [witness/police breakdown](https://yelzkizi.org/gta-6-npc-behavior-random-chaos/)).
- Community technical analyses describe a **five-token suspect profile** (silhouette, wardrobe colours,
  CCTV, plates, companions) and a **"hollow star"** investigation phase where officers secure a
  perimeter before escalating to pursuit
  ([RAGE 9 architecture analysis](https://www.theaitechpulse.com/gta-6-ai-architecture-rage-9-engine)).

Implemented in `GtaViNpcSystem`:

- `CrimeReport` records the witness id/name, severity, the crime scene, a suspect-description token
  string, and whether the witness actually called it in.
- Citizens only report what they can **see** (vision-cone + personal bubble test); guards/ronin respond
  in person instead of phoning.
- `wantedLevel()` is a 0-5 ladder driven by continuous `wantedHeat_`; each report raises it and
  dispatch time, and it decays back to zero when nobody keeps calling.
- Guards switch to `RespondToReportedCrime` and converge on `lastCrimeScene()` while responders are up.

CCTV and alarm sources landed in v0.9.1: `SurveillanceNetwork` owns `CctvCamera` (vision cone +
range + `CctvState` online/recording/degraded/offline) and `AlarmPanel` (armed radius, dispatch
stars, siren countdown then automatic re-arm). `GtaViNpcSystem::reportSurveilledCrime()` files their
sightings and trips through the same `CrimeReport` ledger as a living witness, so a camera can put
stars on the player with no NPC in the street — see render 27.

Still open: per-witness token noise and an actual "hollow star" cordon state.

## 4. Editor UX

| Request | Status |
| --- | --- |
| Unity-style orange `#FF8C1A` selection outline | Done (`MeleeCombatSystem::drawMeshSelectionSilhouetteOnto`, per-character draw calls) |
| `[F]` focus camera | Done (`FocusCameraOnEntity`, toolbar + shortcut) |
| Hierarchy / Inspector / Console / Assets completeness | Done — hierarchy search + add + presets, inspector per-system sections, console levels + Lua REPL, asset grid with real previews |
| Phosphor icons for assets without preview | Done (`phosphorIconForAssetKind`) |
| Scroll-wheel asset scale | Done (Ctrl/Alt + wheel, plus a size slider) |
| Asset details | Done (hover tooltip + persistent details footer) |
| Double-click script → external IDE | Done (`ExternalIdeLauncher::openScriptInIde`) |
| Scenes: create/delete/presets | Done (`ScenePresetManager`, hierarchy scene combo) |
| Project settings / Preferences | Done (`showProjectSettingsWindow_`, `showPreferencesWindow_`) |
| Clutter-free, low-jargon layout | Done — 6 workspace pills, single toolbar, docked panels |

Editor UX research note: the "unofficial Godot editor" referenced in the request is **GDStudio**, a
custom Godot build that reworks editor clarity
([video](https://www.youtube.com/watch?v=jVSgaqk01yc)). The takeaway applied here is the same one our
layout already follows: one toolbar, no duplicated panels, and every panel reachable from a workspace
pill rather than nested menus.

## 5. Platform builds (Defold research)

Defold ships one bundle per target — Android `.aab`, iOS `.ipa`, macOS `.app`, Windows/Linux zipped
engine + game archive, HTML5 zipped wasm/asm.js shell
([Defold bundle size project](https://github.com/defold/build-size),
[platform overview](https://grokipedia.com/page/Defold)).
`DefoldPlatformBundler` mirrors that with `TargetBuildPlatform` (Windows / macOS / Linux / HTML5 /
Android / iOS / PS5 / Xbox Series / Switch 2), LiveUpdate split archives and `DefoldBundleReport`
output.

Mobile targets no longer ship a launcher stub (v0.9.1):

| Target | Artifact | Provenance |
| --- | --- | --- |
| Android arm64 | `<Title>.apk` | `AndroidManifest.xml` as real **AXML** (`AndroidBinaryXml`), stored-ZIP container, `assets/*.sakupak` + `assets/*.livepak`, optional `lib/arm64-v8a/lib<name>.so`, and a JAR/v1 signature (`MANIFEST.MF` → `CERT.SF` → `CERT.RSA` PKCS#7 via the `openssl` CLI) |
| iOS arm64 | `<Title>.ipa` | `Payload/<Title>.app/` with a generated `Info.plist`, the pak assets, optional `embedded.mobileprovision` and an optional Mach-O |

Verified in `CoreTests`: the AXML round-trips through an independent structural validator, and an
independently written Android parser (`pyaxmlparser`, androguard lineage) reads back package name
`com.sakuraengine.shrinearena`, versionName, versionCode, label, minSdk 24 / targetSdk 28, the
`android.app.NativeActivity` activity and `signed v1: True`.

Honest limits, stated in `MobilePackagingResult::installabilityNote` rather than implied: no
`libmain.so` is produced here (needs the NDK), signing requires a PEM key/certificate pair (without
one the APK is written **unsigned** and says so), there is no APK Signature Scheme v2/v3 (that needs
`apksigner`, so installs target `targetSdk <= 30`), and an IPA still needs `codesign` on macOS over
a real Mach-O.

## 6. Localization

| Item | Status |
| --- | --- |
| Language tables | **Nine** — `en`, `ja`, `es`, `fr`, `de`, `it`, `pt`, `ko`, `zh` |
| Glyph coverage | 96 ASCII (rows 0-255) + Phosphor icons (rows 256-511) + a **lazily packed CJK band** (rows 512-1023) over Noto Sans JP/SC/KR subsets |
| YAML round-trip | `saveLanguageYaml` / `loadLanguageYaml` / `exportAllDefaultYamlFiles` |
| Editor-side switching | Game workspace language pills + `setActiveLanguage` + `RmlUiSystem::setUnicodeLanguageHint` (regional Han shape preference) |

Japanese, Korean and Chinese tables now hold real kana/kanji/Hangul/hanzi; `StbTrueTypeFontEngine`
packs an unseen codepoint into the CJK band on first use (1 px gutters, shelf allocator, texture
refreshed only when something new was packed), and `GetStringWidth` measures with the same metrics so
layout stays correct. Glyph source: `assets/fonts/NotoSans{JP,SC,KR}-CJK.ttf`, regenerated by
`tools/subset_cjk_fonts.py`; licence in `assets/fonts/NotoSans-CJK-LICENSE.txt` (SIL OFL 1.1).

Editor chrome itself (ImGui) remains English-only by design: the ImGui atlas carries no CJK, so the
editor reports localized titles by UTF-8 size and lets RmlUi draw the actual glyphs (renders 26-30).

## 7. Systems requested that already existed

Animation (retargeting + `AnimStateMachine` + ArcSys timelines), scripting (Lua 5.4 with coroutines and
editor REPL), audio (miniaudio + Ogg + formant lip sync), networking (rollback session, client
prediction reconciler, LAN discovery), packaging (`PackageBuilder` + `Archive`), crash detection
(`CrashReporterSystem`: signal handlers, watchdog, JSON reports, RFC-5322 `.eml` outbox, `mailto:`
URI and optional SMTP socket attempt).

`CrashReporterSystem` now also performs **real SMTP submission over TLS** (`SmtpMailTransport`): the
dialogue is EHLO → AUTH PLAIN (falling back to AUTH LOGIN) → MAIL FROM → RCPT TO → DATA (with RFC 5321
4.5.2 dot-stuffing) → QUIT, and the transport is `openssl s_client` in a child process (implicit TLS
for 465, `-starttls smtp` for 587) because this build image has `libssl.so.3` and the CLI but no
OpenSSL headers. The `.eml` outbox and `mailto:` URI are still written first, so an offline crash is
never lost; the result records which transport actually carried the message.

Open items for those subsystems: real network play against a second peer, and a packaged-game runtime
that consumes `.sakupak` without the editor.

## 8. Known gaps kept honest

- The terrain "crescent" seen in render 23 is the `petalDrift` biome splat patch in
  `TerrainWorld::sampleBiomeSplatAlbedo`, not a bug.
- WebGPU export writes a real boot shell (`index.html` negotiating `navigator.gpu`, reporting adapter
  features/limits, configuring the canvas and instantiating `sakura.wasm` when present) plus
  `webgpu_features.json`. The engine binary itself needs Emscripten, which is not in this build image,
  so a bundle without `sakura.wasm` reports `engineWasmPresent: false` and the page stops at device
  creation instead of faking a game.
- Console targets (PS5 / Xbox Series / Switch 2) write a submission descriptor with the real asset
  sizes plus `executable.produced: false` and the vendor SDK that would be required. They do not
  fabricate an executable, and `ConsoleExportInfo::executableProduced` is false in every build.
- Editor UI strings themselves are English-only by design; game content is localized, and CJK glyphs
  are drawn by RmlUi (the ImGui atlas has no CJK coverage).

---

## `v0.9.0` — Hair Cards & Adaptive Quality

- **New `Quality` workspace** (`EditorWorkspaceLayout::HairAndAdaptiveQuality`): two live
  docked panels, *Hair Cards & Jiggle* and *Adaptive Quality*, plus a fifth workspace pill
  in the menu bar.
- **Hair lab**: three simulated masses (long back hair, two side locks, bangs), live swing
  / stiffness / card-count / sleep telemetry, Gust + Reset Pose buttons and a LOD selector
  that swaps the 14×6 hero mesh for the 7×4 rigid or 2×2 shell fallback.
- **Governor panel**: full MAX→CRITICAL ladder table with the active row highlighted, the
  live p95 frame graph, three scripted scenarios (heat spike, rising thermal trend, 14 s
  cool down), the transition log with reasons, and the policy notes.
- **Engine wiring**: `ShrineArenaVerticalSlice` now steps its own `AdaptiveQualityGovernor`
  every frame and gates the companion party rig with `shouldStepAnimation(frameIndex())`.
- **Version strings** bumped to `v0.9.0` (CMake project version, studio menu bar, test
  banner), and the shader-graph count in the banner corrected to 73.

See `docs/HAIR_AND_ADAPTIVE_QUALITY.md` for the documented-vs-inferred research split.

---

## `v0.9.1` — CJK Glyphs, Mobile Containers, SMTP TLS, CCTV Sources

The v0.9.0 gap list named six things. This release closes four, states the boundary of a fifth, and
confirms the sixth was already the intended behaviour.

| # | Item | Result |
| --- | --- | --- |
| 1 | Real CJK glyphs | Bundled Noto Sans JP/SC/KR subsets + a lazily packed 1024×1024 atlas band; `ja`/`ko`/`zh` tables rewritten in real scripts; `availableLanguages()` now returns all nine; language-aware Han shapes. Renders 26, 28, 29, 30. |
| 2 | Installable `.apk`/`.ipa` | `BinaryContainerWriter` (stored ZIP, AXML encoder, JAR v1 signing) wired into `DefoldPlatformBundler`; launcher stubs no longer produced for mobile. Verified against `pyaxmlparser`. |
| 3 | SMTP auth/TLS | `SmtpMailTransport`: channel-agnostic SMTP state machine, TLS through `openssl s_client`, plaintext TCP channel for trusted relays and tests. Verified: scripted dialogue, loopback socket round trip, live TLS read against `openssl s_server`. |
| 4 | Console/WebGPU exports | HTML5 export emits a real WebGPU boot shell + feature manifest; console targets emit submission descriptors with `executableProduced: false`. |
| 5 | English-only editor chrome | Unchanged by design, now documented: chrome stays English, game content is localized, localized strings are no longer echoed into ImGui (which would render tofu). |
| 6 | CCTV/alarm crime sources | `SurveillanceNetwork` + `reportSurveilledCrime()`; new *CCTV & Alarm Crime Sources* section in the Game workspace (render 27). |

Everything above is exercised by `testV091CjkSurveillanceSmtpTlsAndMobilePackaging` in
`tests/CoreTests.cpp`; nothing in this section is claimed without a call site or a test behind it.

## `v0.10.0` — Vermilion Slab UI, VMA, BC7 Import

| Request | Where it lives | Status |
| --- | --- | --- |
| Real VMA sub-allocator instead of hand-rolled memory | `include/sakura/vulkan/GpuMemoryAllocator.hpp`, `src/vulkan/GpuMemoryAllocator.cpp`, `src/vulkan/VmaImplementation.cpp`; `VulkanRenderer` now has zero `vkAllocateMemory`/`vkFreeMemory`/`findMemoryType` call sites | **Added** (runtime unverified: no Vulkan ICD here) |
| Stats the editor/tests can format without Vulkan | `include/sakura/vulkan/GpuMemoryModel.hpp`, `src/core/GpuMemoryModel.cpp` (`computeBlockFragmentation`, `describeGpuMemory`) | **Added** + unit-tested |
| Compressed texture import (BC7/BC4/BC5 family, RDO) | `include/sakura/engine/TextureImport.hpp`, `src/engine/TextureImport.cpp`, `third_party/bc7enc_rdo` | **Added**, tested (PSNR, mip layout, `.sakutex` round trip) |
| Feed `.sakutex` to the GPU | `include/sakura/engine/TextureUpload.hpp`, `src/engine/TextureUpload.cpp`, `VulkanRenderer` BC image creation + `assets/**` scan + teardown | **Added & tested** (plan/layout unit-tested; runtime upload unverified — no Vulkan ICD here) |
| Stop the UI looking generic | `assets/ui/sakura_suite.rml` (`<style>`), `assets/ui/sakura_suite_style.rcss`, `docs/UI_ART_DIRECTION.md` | **Added** (renders 31–36) |
| Real display weight for headers | `assets/fonts/Anton-Regular.ttf` (SIL OFL 1.1) baked for every `font-weight: bold` request (`RmlUiSystem::initDisplayFont`); decorative `assets/ui/sprites/*` baked by `UiSpriteBakery` | **Added — real Bold cut**, no synthetic stamping (render 31) |
| Controller-aware command bar | `.footer-bar` in the suite + `z-index`ed toast | **Added** |
| Localised labels survive the restyle | `flex-shrink: 0` on nav tabs; CJK renders 28–30 regenerated | **Added** |
| Dependency surface shrinks | `third_party/` contains no Slang, SPIRV-Cross, EnTT, ImGuizmo, Aftermath, GLM, spdlog, assimp or nlohmann/json — nothing in the tree references them | **Verified** (audit only; nothing to delete) |
| Editor UI matches the new game art direction | `ApplyMinimalStudioTheme(3)` applies the Vermilion Slab palette (`editor::vermilionSlabPalette`) | **Added** (selectable theme; not the default) |
| Phosphor icons across the editor | every dock panel title now carries its Phosphor glyph (`ImGui::Begin(ICON_PH_… " Scene")`), including the dock-builder ids and `SetWindowFocus` calls | **Added** |
| Defold-parity deployment descriptors | `game.graph.json` (SHA-1 hexDigest), `liveupdate.game.dmanifest`, `[liveupdate]` mount keys | **Added** + tested (`docs/DEFLOLD_DEPLOYMENT.md`) |
| Runtime LiveUpdate mounts | `include/sakura/engine/LiveUpdateMounts.hpp`, `src/engine/LiveUpdateMounts.cpp` + `PackageReader` | **Added & tested** (priority, session-only, engine-version and digest gates) |

## `v0.10.1` — Parity Stack (post/VFX/simulation/editor)

| Request | Where it lives | Status |
| --- | --- | --- |
| SSAO/GTAO, bokeh DOF, motion blur, TAA, volumetric height fog, water, tiled decals, VT sampling, lightmap bake, soft particles | `include/sakura/renderer/PostProcessStack.hpp`, `src/renderer/PostProcessStack.cpp` | **Added** — CPU reference + `--capture-postfx` proof (render 38); **not yet wired into the Vulkan frame** |
| Soft body, ragdoll, SPH fluid, vehicle dynamics | `include/sakura/engine/SimulationSystems.hpp`, `src/engine/SimulationSystems.cpp` | **Added & tested** (standalone solvers, not yet bound to Jolt/scene nodes) |
| Paint/scatter tool, scene-wide undo/redo, Vermilion studio theme | `include/sakura/editor/ScatterAndHistory.hpp`, `src/editor/ScatterAndHistory.cpp`, theme index 3 | **Added & tested** |
| Backend breadth (DX12 / Metal / consoles) | — | **Open** — see `docs/WICKED_PARITY.md` |

## `v0.10.2` — Vulkan post-fx parity + shader verification

| Request | Where it lives | Status |
| --- | --- | --- |
| GTAO, bokeh DOF, TAA on the **Vulkan** path | `shaders/post_velocity.comp`, `post_gtao.comp`, `post_bokeh_dof.comp`, `taa_resolve.comp`; chain in `VulkanRenderer::recordPostFx` | **Wired** — compile-verified + contract-tested; never executed here (no Vulkan ICD). `SAKURA_VULKAN_POSTFX=0` falls back |
| Motion vectors for TAA | `shaders/post_velocity.comp` (camera reprojection through the previous view-projection) | **Added** — camera-only; per-object motion still missing |
| In-game DOF matching the capture | `shaders/post.frag` (`thinLensCocPixels`, golden-angle gather) | **Added** — same formula as `renderer::circleOfConfusion` / `bokehDof` |
| Shader compilation without a Vulkan SDK | `tools/validate_shaders.cjs` (glslang WASM) + `testV0102VulkanPostFxChainContract` | **Added** — 24 compiled / 4 skipped / 0 failed of 28 shader files |
| Latent shader defects | `shaders/vrm.frag` (`pc.toonParams`, `scene.sunDirection`) | **Fixed** — `vrm.frag` did not compile before this round |
| Stylized water plane on the Vulkan path | `shaders/water.vert`, `water.frag` + `waterPipeline_` | **Wired** — 3 Gerstner waves, Fresnel sky reflection, glint, Jacobian foam; constants locked to `renderer::waterHeight` by test |
| Simulation bindings (ragdoll → skin, soft body → mesh, vehicle rig, mesh emission) | `include/sakura/engine/SimulationBinding.hpp`, `src/engine/SimulationBinding.cpp` | **Added (CPU)** — palette/lattice/rig/emitter are unit-tested and rendered in `docs/renders/41_simulation_bindings.png`; not yet driven by the Vulkan frame loop |
| Soft particles, second billboard pass | `shaders/softBillboard.*`, `softRenderPass_`, `SoftParticle` (software) | **Wired, compile-verified** — colour-only pass after the scene pass samples the g-buffer depth; the CPU path is the same fade. Capture `docs/renders/43_car_sky_softparticles.png` |
| Anime sky model + clock | `renderer::animeSky`, `shaders/sky.frag` | **Wired** — palette/key light from sun altitude, moon phase, stars, Milky Way; K/J move the clock. Unit-tested |
| Procedural sports car | `renderer::makeSportsCar` | **Wired** — watertight 1332-triangle shell, drawn/shadowed/outlined in the Vulkan demo scene and rendered in `43` |
| FXAA, contact shadows, general SSR | `renderer::fxaaFilter`, `renderer::screenSpaceContactShadows`, `renderer::screenSpaceReflection`, `post.frag` | **Wired in the shader, CPU-tested** — FXAA replaces nothing (it is the existing pass, now mirrored by a tested port), contact shadows 12×1.25 m, SSR is Fresnel-weighted on every surface with the env map as fallback; MSAA rejected on structural grounds. Capture `docs/renders/42_screen_space_effects.png` |
| Material surface maps + environment IBL | `renderer::makeSurfaceSet`, `renderer::makeSkyRadiance`, `VulkanRenderer::ensureContentLayer` | **Wired** — per-material albedo/normal/roughness+AO at material 1/3/8, radiance (8 prefiltered mips) + irradiance at scene 5/6, read by sky/floor/water/VRM. Capture `docs/renders/40_pbr_materials_ibl.png` |
| Baked lightmap into materials | `renderer::bakeLightmapIrradiance` + `encodeLightmapRgba8` + `planTextureUpload`, `vrm.frag` binding 7 | **Wired** — 32x32 stage bake, sRGB RGBA8 with coverage in alpha, uploaded through the TextureUpload plan, sampled as ambient. Capture `docs/renders/39_lightmap_bake.png` |
| GPU virtual-texture sampling | `VirtualTextureTable::buildFlatPageTable`, `renderer::vtResolveSample`, `shaders/vt_sample.comp`, `VulkanRenderer::ensureVirtualTexture` | **Wired** — flat page table + ancestor walk + feedback readback; the water material samples the resolve. Parity with the CPU resolver is unit-tested |
| Height fog + sun in-scatter (light shafts) | `shaders/post.frag::applyHeightFog`, `shaftLitFraction` | **Added** — replaces the per-object fog in `vrm.frag`; matches `renderer::fogOpticalDepth` / `henyeyGreenstein` and attenuates the sun by an 8-tap shadow march |
| Tiled decals on the Vulkan path | `shaders/post.frag::applyDecals` + per-frame `PostDecalGpu` buffer | **Wired** — 6 SDF stickers projected onto the depth-reconstructed world position, clipped by a unit-cube volume (wraps geometry, not just the floor) |

Full audit against Wicked Engine's `features.txt`: [`WICKED_PARITY.md`](WICKED_PARITY.md).
