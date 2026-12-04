# Shader and GPU interface

## Frame graph

Each frame is recorded on the graphics queue in this order:

1. **Shadow depth** — `shadow.vert` + `shadow.frag`, using the light view-projection matrix and alpha cutout material data.
2. **HDR scene** — `sky.frag` fills the gradient sky, `floor.vert` / `floor.frag` draws the procedural reflective stage, `vrm.vert` / `vrm.frag` shades the anime figure, `outline.vert` / `outline.frag` adds hull outlines, and `billboard.vert` / `billboard.frag` draws alpha-blended petals.
3. **Post** — `post.vert` / `post.frag` reads the HDR color and G-buffer and applies AA, screen-space effects, bloom, tone mapping, and color grading before presenting to the swapchain.

The scene color and G-buffer are `R16G16B16A16_SFLOAT` where supported (with a 32-bit float fallback). The depth shadow map uses a sampled depth format. All offscreen attachments are explicitly transitioned between attachment and shader-read layouts.

## Descriptor sets

| Set | Binding | Contents | Stages |
| --- | ---: | --- | --- |
| 0 (scene) | 0 | `SceneUniform` UBO | vertex + fragment |
| 0 (scene) | 1 | shadow depth sampler | fragment |
| 0 (scene) | 2 | studio matcap sampler | fragment |
| 0 (scene) | 3 | VFX noise sampler | fragment |
| 1 (model) | 0 | joint matrices SSBO | vertex |
| 1 (model) | 1 | morph deltas SSBO | vertex |
| 1 (model) | 2 | active morph pairs SSBO | vertex |
| 1 (billboard variant) | 1 | sprite sampler | fragment |
| 2 (material) | 0 | `MaterialUniform` UBO | vertex + fragment |
| 2 (material) | 1–6 | base, shade, normal, emissive, rim, matcap samplers | fragment |
| 0 (post variant) | 0–1 | HDR scene and G-buffer samplers | fragment |
| 0 (post variant) | 2 | `SceneUniform` UBO | fragment |

The post and billboard variants deliberately have their own set-0 / set-1 layouts: Vulkan set numbers are local to each pipeline layout, and the supplied post shader uses bindings 0–2 differently from the model shaders. Shared `SceneUBO` declarations are structurally identical across linked vertex/fragment stages; the shorter supplied vertex blocks are padded with their matching trailing light declarations so the GLSL stages link cleanly.

## CPU / GLSL layout contract

`include/sakura/core/Scene.hpp` defines the matching 16-byte-aligned C++ blocks and has `static_assert`s for their sizes:

- `SceneUniform`: **1040 bytes**. Four `mat4`s; 17 `vec4`s; `uvec4 debugParams`; `vec4 envParams`; `vec4 selectionOutline`; `uvec4 lightCounts`; six 32-byte point lights; four 64-byte area lights.
- `MaterialUniform`: **128 bytes** (seven `vec4`s followed by one `uvec4`).
- `DrawPushConstants`: **128 bytes** (`mat4`, eight 32-bit integers, then two `vec4`s).
- `PostParams`: **96 bytes** (six 16-byte vectors).
- `BillboardPushConstants`: **48 bytes** (three `vec4`s).

Model vertex attributes are `position: vec3` at location 0, `normal: vec3` at 1, `uv: vec2` at 2, `color: vec4` at 3, `joints: uvec4` at 4, and `weights: vec4` at 5. The built-in mesh sets weights to joint zero but the sample draw uses `hasSkin = 0`; the shader-side skinning and morph paths are present for an importer/animation system to populate.
