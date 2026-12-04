# Hair Cards, Jiggle Bones & Adaptive Quality (`v0.9.0`)

Two systems that came out of a study of *Call of Duty: Mobile* (TiMi / Tencent) and its
mobile rendering stack, re-implemented natively in SakuraEngine's C++20 runtime:

| Part | New code | Editor surface |
| :--- | :--- | :--- |
| 1. Hair cards + jiggle bones + anisotropic hair shading | `include/sakura/anime/HairCardsAndJiggle.hpp`, `src/anime/HairCardsAndJiggle.cpp` | **Quality** workspace → *Hair Cards & Jiggle* panel |
| 2. Adaptive thermal quality governor | `include/sakura/engine/AdaptiveQuality.hpp`, `src/engine/AdaptiveQuality.cpp` | **Quality** workspace → *Adaptive Quality* panel |

Showcase render: [`docs/renders/25_hair_cards_adaptive_quality.png`](renders/25_hair_cards_adaptive_quality.png)
(`./build/SakuraWalnutEditor --capture-v09 docs/renders`).

---

## 0. What is documented, what is inferred

The public material on CoD Mobile covers the *scalable pipeline* in some detail and the
*hair* much less. This document keeps that line visible instead of presenting one
technique as the other.

### Documented (talks, vendor articles, store listings, shipping binaries)

- **Scalable quality ladder.** TiMi's Unite / GDC material and the Samsung
  *Adaptive Performance* case study describe a fixed set of quality levels where the
  engine moves resolution, shadow distance, cascade count, foliage LOD bias, animation
  LOD and particle density — while character rendering stays on the full path. The
  Samsung article's headline numbers (58 vs 54 FPS, GPU utilisation 80% vs 88%) are the
  reason the governor here acts on a *trend*, not on a single missed frame.
- **Shadow distance 80 m → 50 m**, foliage LOD `1.0 → 0.8`, animation LOD `0 → 2`,
  target frame rate `60 → 57` as the device heats up.
- **~80 / 20 shader split.** About 80% of drawn entities use a standard PBR path; the
  remaining ~20% — hair, skin, water, vegetation — use custom shaders, because those are
  the surfaces where the standard model reads wrong.
- **Skin uses SSSS** (screen-space subsurface scattering); the packed map convention is
  `albedo` / `normal + roughness` / `metallic + AO`.
- **Mobile hair is cards.** Alpha-tested hair cards with an anisotropic highlight are
  standard mobile practice, and the Unity URP hair shaders that implement this recipe in
  the open (`itsFulcrum/Unity-URP-Hair-Shader`,
  `cathyhlshih/UnityURPAnisoHighlightHairShader`) use the same Kajiya-Kay dual lobe.

### Inferred (our reconstruction — plausible, not published)

- **The exact hair rig.** "2–4 bone spring chain per hair mass" is our design choice
  from mobile budgets and typical anime-FPS rigs; TiMi has not published their hair
  skeleton.
- **The specific per-tier table values** beyond the ones listed above (render scale
  percentages, cascade counts before/after, particle density numbers) are our
  extrapolation, tuned to the documented 80→50 m / 0→2 / 60→30 shape.
- **Proactive thermal trend thresholds** (`0.05 °C/s`, 70% headroom floor) are ours. The
  *behaviour* is documented (act before the platform throttles); the constants are not.
- The CPU card rasteriser in this repo is a **preview path** so the systems can be
  demonstrated and unit-tested headlessly; the shipping path is the
  `shaders/vrm.frag` / MToon hair card pipeline in the Vulkan renderer.

---

## 1. Hair cards + jiggle bones

### 1.1 Card mesh (`buildHairCardMesh`)

`HairCardMesh` is a plain vertex/index soup (`HairCardVertex`: position, uv, **tangent
along the strand**, normal, taper). Cards are built from a `JiggleBoneChain` so they bend
with the simulation:

- `cardsAcross` ribbons tile a scalp-wide strip (`lateralSpreadMeters`) instead of
  fanning out of a single spine — that is what a real card cap looks like from the front.
- Each card is rolled by `u * 0.5 * fanSpreadRadians` (`u ∈ [-1, 1]`), so cards keep a
  stable camera-facing normal instead of turning edge-on.
- Roots ride a shallow **dome** (`-0.030 · u²` on Y) and the edges wrap forward around
  the skull (`0.022 · u²` on the toward axis), so the mass has a curved silhouette.
- Outer cards are shortened (`0.62 … 0.98` of the chain length) and narrowed
  (`1 − 0.45·|u|`), so the bottom edge is a fringe, not a ruled line.
- Every third card is lifted by `layerLift` to avoid z-fighting between overlapping
  ribbons, and the ribbon width tapers `(1 − 0.72·t)` toward the tip.

At LOD0 a 14-card × 6-segment mass is 168 triangles; four masses are ~670 triangles,
which is the order of magnitude a 900-triangle hair budget buys on a phone.

### 1.2 Shading (`HairShadeParams`, `hairAnisotropicSpecular`)

Kajiya-Kay, exactly as the URP reference shaders do it:

- `T` = strand tangent, `H = normalize(V + L)`, `sin(T,H)^exponent`.
- **Dual lobe:** tight primary at exponent **140** (shift `+0.02`) plus a broad secondary
  at **16** (shift `−0.18`) — the two-band anime highlight that stops hair looking like
  metal.
- **Wrap diffuse** (`0.45`) fakes light bleeding through thin cards; back faces are
  flipped for the two-sided cards.
- **Alpha clip** (`0.34`, never blended): the strand mask only carves the deep valleys,
  so the ribbon stays a solid cutout and the strand pattern reads through shading.
- Root→tip colour ramp plus a rim term for edge separation.

### 1.3 Jiggle bones (`JiggleBoneChain`)

- 2–4 joints per mass (clamped), Verlet-style spring–damper integration, stiffness scaled
  along the chain (`0.65 + 0.35·t`), gravity per-joint, and head-motion inheritance.
- **Inextensible constraint:** a forward pass clamps each segment to
  `segment + maxStretch/joints`, so hair stretches by millimetres, not by centimetres.
- **Swing clamp:** if the tip leaves the animated rest direction by more than
  `maxSwingDegrees`, the chain is rotated back onto the cone and the deeper joints are
  lerped — bangs (12°) barely move, a long back mass (42°) sweeps.
- **Velocity is re-derived from solved positions**, otherwise a constrained chain keeps
  accumulating gravity velocity and can never sleep.
- **Idle sleep:** a still head plus a settled chain stops integrating entirely
  ("zero cost when idle"). Disabling springs (`CRITICAL` tier) makes the chain rigid.

| Mass | Stiffness | Damping | Max swing | Rest length |
| :--- | ---: | ---: | ---: | ---: |
| Bangs | 120 | 8.0 | 12° | 0.14 m |
| Side lock | 80 | 7.0 | 22° | 0.26 m |
| Ponytail | 46 | 5.0 | 38° | 0.46 m |
| Twin tail | 54 | 5.4 | 34° | 0.38 m |
| Long back hair | 40 | 4.8 | 42° | 0.55 m |

### 1.4 LOD ladder

| LOD | Cards × segments | Springs | Triangles | Use |
| :-- | :-- | :-- | ---: | :-- |
| 0 | 14 × 6 | yes | ~900 budget | hero characters, close camera |
| 1 | 7 × 4 | no (rigid) | ~360 | mid distance |
| 2 | 2 × 2 | no | ~40 | painted shell / far |

### 1.5 What this deliberately does *not* do

- **No strand simulation** (no per-strand curves, no hair-dynamics grids) — cards only.
- **No blended transparency**: cutout only, so there is no depth-sorting hair.
- **No GPU skinning of cards in this preview path**: `renderHairCardsOnto` is a CPU
  rasteriser used for the editor panel and the unit tests.

---

## 2. Adaptive thermal quality

### 2.1 Tier table (`scalersForTier`)

| Tier | Render scale | SSAA | Shadow | Cascades | Foliage bias | Anim LOD | Particles | Post | Hair springs | Target |
| :--- | ---: | :--: | ---: | ---: | ---: | ---: | ---: | :-- | :--: | ---: |
| MAX | 1.00 | 2× | 80 m | 3 | 0.0 | 0 | 100% | full | yes | 60 |
| HIGH | 0.90 | — | 65 m | 2 | 0.4 | 0 | 100% | full | yes | 60 |
| MEDIUM | 0.80 | — | **50 m** | 2 | 0.8 | 1 | 70% | full | yes | 60 |
| LOW | 0.75 | — | 50 m | 1 | 1.4 | 2 | 50% | tonemap only | yes | 45 |
| CRITICAL | 0.66 | — | 30 m | 0 | 2.0 | 2 | 30% | none | no (rigid) | 30 |

The ladder is **monotonic by construction** and unit-tested: every value moves in one
direction only. Characters keep the full character path at every tier — only
environment-side knobs move, and **nothing ever reloads an asset**.

### 2.2 Frame-time probe

`FrameTimeProbe` keeps the last 120 frame times and reports **p95**, not the mean: one
hitch must not move the tier. Mean and max are exposed for the HUD.

### 2.3 Policy (`AdaptiveQualityGovernor`)

- **Proactive thermal action** — the documented behaviour: a trend steeper than
  **+0.05 °C/s** with headroom under **70%** costs a tier *before* the platform's
  throttle warning; `Serious` clamps to `LOW`, `Critical` clamps to `CRITICAL`.
- **Asymmetric hysteresis** — degrade after **2** consecutive evaluations with
  `p95 > 1.15 × budget` and a **5 s** minimum dwell; recover after **3** evaluations with
  `p95 < 0.70 × budget` and a **10 s** calm window measured from the last change *or
  boot*. Fast down, slow up.
- **Bottleneck aware** — `CpuBound` spends the animation-LOD / particle budget first,
  `GpuBound` spends render scale / shadows / foliage; the chosen reason is recorded in
  the transition log.
- **Evaluation cadence** 0.5 s, so the ladder reacts at human timescales and not to a
  single frame.
- `forceTier()` exists for device farms, the debug console and cinematic capture.

### 2.4 Integration

- `ShrineArenaVerticalSlice::stepFrame` calls `beginFrame / endFrame / update` on every
  stepped frame (including menus, so the probe never has holes) and gates the companion
  party rig with `shouldStepAnimation(frameIndex())` — animation LOD 1 skips every second
  frame, LOD 2 every third.
- `SakuraEditorLayer` owns its own governor; the *Adaptive Quality* panel drives it with
  real frame times and the three scripted scenarios (heat spike, rising trend, 14 s cool
  down).

---

## 3. Research → code map

| Research statement | Implementation |
| :--- | :--- |
| ~20% of entities use custom shaders for hair/skin/water/vegetation | `HairShadeParams` + the MToon hair path stays resident at every tier |
| Hair = alpha-tested cards + anisotropic highlight | `HairCardMesh`, `hairAnisotropicSpecular` (140 / 16 dual lobe) |
| Character rigs keep full quality; environment scalers move | `QualityScalers` touches only scale/shadow/foliage/anim/particles |
| Shadow 80 m → 50 m, foliage 1.0 → 0.8, anim LOD 0 → 2, 60 → 57 fps | `kTierScalers` MAX→MEDIUM row, `targetFps` ladder |
| Act on thermal trend, not on the throttle warning | `notifyThermal(state, headroom, trendCelsiusPerSecond)` + proactive branch |
| 58 vs 54 FPS / 80% vs 88% GPU (Samsung) | p95 probe + asymmetric dwell windows |
| Springs cost nothing when idle | `JiggleBoneChain::isSleeping()` early-out |

## 4. Tests (`testV090HairCardsJiggleAndAdaptiveQuality`)

Covers: tuning stratification, LOD monotonicity, mesh counts/bounds/unit tangents, swing
clamp under a 6.5 m/s head motion, sleep after a still head, rigid fallback, anisotropic
lobe peaking perpendicular to the tangent, the CPU rasteriser covering a real pixel
region, the monotonic tier ladder (including the documented 80 m / 50 m / 30 fps
values), p95 ignoring a single spike, degrade-fast with a named CPU bottleneck,
dwell-gated slow recovery, proactive thermal steps, `Serious`/`Critical` clamps,
animation-LOD gating, and the vertical slice advancing the governor every frame.

## 5. Known gaps

- No GPU hair path in this preview (cards are rasterised on the CPU for the panel/tests).
- Hair/hair-collision against the head is a swing clamp, not a capsule solve.
- `hairCardLodFor` is driven manually; there is no automatic screen-size LOD selection yet.
- Thermal sensors are synthetic on desktop (`notifyThermal` is called by the platform
  layer; the demo drives it from the panel).
