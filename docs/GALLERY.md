# Gallery — every showcase capture in this repository

The README shows a handful of frames. This page has all of them, grouped by release, each rendered by
the code in this repository (`--capture-*` flags, or `SakuraStudioCLI --render-suite`). Captures are
rendered at 2×2 supersampling unless noted, and the PNGs in `docs/renders/` are the files referenced here.

One image on the README is not a capture and is not in this list:
`docs/media/android-phone-first-run.jpg`, a photograph of the debug APK running on a real handset on
1 December 2026. It is there because it is the first frame this project ever showed on a physical device,
and because the frame is wrong — see the Media section of the README for what that means.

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
