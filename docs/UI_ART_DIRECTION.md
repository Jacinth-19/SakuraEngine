# UI Art Direction — "Vermilion Slab" (v0.10)

This is the record of the game-UI redesign pass. It documents what the reference research actually
said, which of those rules made it into the shipped stylesheet, and what is still missing. The
stylesheet itself is `assets/ui/sakura_suite.rml` (its `<style>` block is generated from and kept in
sync with `assets/ui/sakura_suite_style.rcss`).

Captured proof: `docs/renders/31_ui_title_vermilion_slab.png` … `36_ui_exit_modal.png`, plus the
localised title menus `28_cjk_title_menu_ja.png`, `29_cjk_title_menu_ko.png`, `30_cjk_title_menu_zh.png`.

```
./build/SakuraWalnutEditor --capture-v010 docs/renders     # 31..37 (UI + BC7 import sheet)
./build/SakuraWalnutEditor --capture-v091 docs/renders     # 26..30 (CJK renders, restyled)
```

## 1. What the references said

| Source | Rule extracted |
| --- | --- |
| `ridwankhan.com/the-ui-and-ux-of-persona-5…` | The genre conventions stayed; only typography, layout, colour and motion changed. High-contrast HP/MP signals; dialogue boxes use a bold outline + translucent fill with an arrow tail; portraits are monochrome. |
| `jiaxinwen.wordpress.com/2017/04/27/the-ui-design-of-persona-5/` | Oblique/diagonal shapes; black + red + white core with one saturated sub-colour per submenu; thick text borders over 3D; the menu animates faster than the background so the eye is pulled to it. |
| `endlessillusoft.com/persona-5-the-essence-of-stylish-design/` | Diagonals deliberately introduce "disorder"; red is reserved so it *pops*; selections jiggle; constant motion keeps menus alive. |
| `medium.com/@kinga.olszewska/…-persona-5-ui` | One guiding colour per menu (blue medical, neon-green gun shop); decorative type only for repeated/remembered strings, clean sans for variable text; battle choices stay large and minimally styled with big button thumbnails. |
| `madegooddesigns.com/persona-5-font/` | Heavy condensed display sans for impact; neutral sans for body copy. |
| `sunstrikestudios.com/en/blog/what-is-game-ui/` | Visibility, hierarchy, consistency, one-frame feedback, accessibility; layout adapts to thumb zones (mobile) vs controller distance (console). |

## 2. What shipped

**Palette (three-colour core + per-screen accent).** Ink `#0B0B12`, vermilion `#E5263F`, cream
`#F7EDE0`, gold `#F5B93B`, teal `#2FD6C3`, muted `#8A8A99`. Vermilion is only used for the thing that
matters on a screen: the primary call to action, the selected row, the speaker tag, the combo slab,
the focus underline. Chapters/Briefs is guided by gold, the character screen by teal — the
"one guiding colour per submenu" rule.

**Oblique slabs instead of rounded panels.** `.top-nav`, `.menu-btn`, `.menu-btn-primary`,
`.section-header`, `.combo-card`, `.vn-choice-btn`, `.toast-banner`, `.modal-btn-row` children are all
`transform: skewX(-6deg … -10deg)`; their text children are counter-skewed where legibility matters
(hinge: `.top-nav > *`, `.hud-left > *`, `.combo-card > *`). There is no `border-radius` anywhere —
the sheet is cut paper, not glass.

**Hard offset shadows, no blur.** Every slab carries heavy `border-right`/`border-bottom` in pure
black. RmlUi supports `box-shadow`, but blur costs real fill rate in the software rasteriser and
Persona-5-style shadows are hard-edged anyway, so the sheet uses two-sided borders: zero extra
geometry, identical output on the CPU and Vulkan paths.

**Diagonal field on the title screen.** `.title-slash-a/b/c` are three skewed slabs (dark panel +
vermilion stripe + gold hairline) that read as a cut-paper backdrop behind the type; `.title-numeral`
prints the act marker in 110 px vermilion. This is CSS geometry, not a sprite — no new art asset, no
licence question.

**Typography.** Display type is `font-weight: bold` at 20–44 px with 1–5 px letter-spacing; body copy
stays at 15–17 px, normal weight, 1.5 line-height. The engine only had one embedded face (Roboto
Regular, from Walnut) and `StbTrueTypeFontEngine` ignored RmlUi's weight argument, so **synthetic bold**
was added: `GetFontFaceHandle()` now bakes a separate face per `(size, bold)` key and `GenerateString()`
stamps two extra offset copies of the glyph quads (+1 px x, +1 px x/y), with `GetStringWidth()`
widening the run by the same pixel. It is honestly a fake Bold cut — see "Still open".

**Motion / feedback.** `transition: background-color 0.10s ease-in` on nav tabs, menu buttons, cards
and CTA slabs; selection swaps fill *and* the left accent bar, per the "one-frame feedback" rule.
Hover/selection is a colour swap plus a hard bar shift, not a smooth scale — the Persona 5 teardowns
note that the menu moves faster than its background, and translating a slab reads better than
inflating it.

**Controller-aware command bar.** `.footer-bar` is a persistent strip with A/B/X/Y/LB/RB caps and
labels (`CONFIRM`, `BACK`, `INSPECT`, `SAVE`, `PREV TAB`, `NEXT TAB`) plus a build stamp. This is the
"big button thumbnails" rule from the battle-menu reference, applied to every menu screen, and it
advertises the real key bindings instead of hiding them in a settings page.

**Combat HUD.** Turquoise HP with a cream trailing-damage bar, vermilion SP, `12 HITS!` combo slab at
40 px bold with a vermilion-to-black offset. Numbers that change every frame are body-type; the
"remembered" strings (heroine name, rank) are display-type.

**Localisation safety.** The sheet reads every label from the DataModel, so the CJK band still works:
`28/29/30` are Japanese, Korean and Chinese title menus rendered through the same stylesheet
(61 / 112 / 162 lazily packed codepoints respectively). Two gotchas were fixed on the way: flexible
nav tabs now carry `flex-shrink: 0` so localised labels stop collapsing, and the toast banner sits at
`z-index: 20` so it is not painted under the title backdrop.

## 3. What is still open (honest lists)

* **No real Bold/Black display cut.** The display type is Roboto Regular + synthetic emboldening. A
  proper Anton/Oswald-class face needs `GetFontFaceHandle(family, …)` to keep per-family state (the
  current engine funnels every family into one baked atlas), which is the next font-engine task.
  Artwork would have to be OFL-licensed; nothing has been downloaded yet.
* **No bitmap sprites or ornaments.** Gradients and image decorators would need
  `Rml::RenderInterface::CompileShader()` and sprite textures — the software rasteriser implements
  neither, and the suite is deliberately gradient-free so the CPU and Vulkan paths cannot diverge.
* **RmlUi `@keyframes` stagger is not used.** Entry animation is a transition-based colour/offset
  change; a proper staggered slide-in would need per-screen animation classes and a frame-driven
  layout, which is scheduled but not shipped.
* **The HUD still leaves the lower right of the screen empty.** Skill wheels / sub-menu radials are
  not implemented.
* **Only the 8 suite screens are restyled.** The editor chrome (ImGui) has its own palette; matching
  the two is part of the editor-polish task, not this one.
* **Portrait art is not present.** The VN screen shows a text speaker tag and bond badge, not a
  monochrome character portrait.
