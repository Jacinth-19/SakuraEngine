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

Still open: CCTV/alarm sources, per-witness token noise, and an actual "hollow star" cordon state.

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
Android / iOS), LiveUpdate split archives, launcher stubs and `DefoldBundleReport` output. Still open:
producing genuinely installable `.apk`/`.ipa` payloads instead of launcher stubs.

## 6. Localization

| Item | Status |
| --- | --- |
| Language tables | **Nine** — `en`, `ja`, `es`, `fr`, `de`, `it`, `pt`, `ko`, `zh` |
| Glyph coverage | ASCII transliteration by design; the bundled atlas bakes 96 ASCII glyphs + Phosphor icons |
| YAML round-trip | `saveLanguageYaml` / `loadLanguageYaml` / `exportAllDefaultYamlFiles` |
| Editor-side switching | Game workspace language pills + `setActiveLanguage` |

Open: real Unicode CJK on the RmlUi path (needs a CJK glyph source in the atlas builder).

## 7. Systems requested that already existed

Animation (retargeting + `AnimStateMachine` + ArcSys timelines), scripting (Lua 5.4 with coroutines and
editor REPL), audio (miniaudio + Ogg + formant lip sync), networking (rollback session, client
prediction reconciler, LAN discovery), packaging (`PackageBuilder` + `Archive`), crash detection
(`CrashReporterSystem`: signal handlers, watchdog, JSON reports, RFC-5322 `.eml` outbox, `mailto:`
URI and optional SMTP socket attempt).

Open items for those subsystems: real network play against a second peer, true SMTP auth/TLS delivery
(the current path writes an `.eml` and can best-effort socket-connect), and a packaged-game runtime
that consumes `.sakupak` without the editor.

## 8. Known gaps kept honest

- The terrain "crescent" seen in render 23 is the `petalDrift` biome splat patch in
  `TerrainWorld::sampleBiomeSplatAlbedo`, not a bug.
- WebGPU/console exports are not implemented.
- Editor UI strings themselves are English-only (game/UI content is the localized part).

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
