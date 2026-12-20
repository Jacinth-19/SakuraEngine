# Renderer guidelines

## Current scope

`SakuraRenderer` contains a deterministic, single-threaded CPU software renderer
and backend-independent mesh, material, camera, draw, and render-target types.
`SakuraRendererScene` is an explicit consumer bridge from in-memory Scene render
components to that renderer. This is a real rasterization path, not a placeholder
GPU backend.

The renderer currently supports indexed triangles, model/view/projection
transforms, perspective clipping, a depth buffer, back-face culling (with an
explicit double-sided option), nearest/linear texture sampling with repeat or
clamp wrapping, emissive materials, simple multi-light Lambert/specular shading,
roughness/metallic parameters, optional Reinhard/ACES tone mapping, exposure,
and optional sRGB output. An opt-in original CPU toon path provides 2/3/4-band
quantized diffuse ramps, shadow/highlight tints, hard specular highlights, and
view-dependent rim lighting. The opt-in advanced path adds skin transmission and
dual-lobe specular, Kajiya-Kay-style hair highlights, anisotropic/Oren-Nayar
fabric response, sheen, ordered alpha blending, weighted blended OIT, automatic
exposure, bloom, screen-space volumetric scattering, Gran-Turismo/Filmic ACES,
and deterministic CPU path tracing with stochastic alpha. The original
`render()` path retains the legacy
single directional light when a Scene has no active lights; `render_with_options()`
enables explicit directional/point lights and post-processing. Scene materials
carry the backend-independent emissive/roughness/metallic and toon values, and
Scene `LightComponent` values, through `SceneRenderer`.

It does **not** implement Vulkan or OpenGL device/swapchain management, GPU
command buffers, descriptors, shader compilation/caching, GPU memory, a render
graph, cast shadows, IBL, outline passes, advanced atmosphere/Nishita passes,
asset-backed texture resolution, quality presets, or hardware presentation.
Those remain later roadmap work. Alpha is stored without blending only in the
default `DepthWrite` mode; `AlphaBlend` and `WeightedBlendedOIT` are opt-in.

## Public data and ownership

- `Vertex` contains position, normal, and UV attributes. `Mesh` owns vertex and
  index vectors and validates non-empty triangle index lists and bounds.
- `Material` owns base color, emissive color, roughness/metallic values,
  double-sided/unlit flags, and an optional texture ID. Alpha is validated in
  `[0, 1]`. The default `DepthWrite` mode preserves the legacy alpha-stored
  behavior; `AlphaBlend` and `WeightedBlendedOIT` enable translucent
  compositing as described below. Texture IDs are validated when a draw is
  prepared; a referenced texture cannot be removed while a material uses it.
  `Material::toon` is opt-in and contains `enabled`, a `TwoStep`/`ThreeStep`/
  `FourStep` ramp, non-negative `shadow_color` and `highlight_color` multipliers,
  hard-cutoff `specular_strength`/`specular_color`, and `rim_strength`/`rim_color`/
  `rim_power`. Toon shading is bypassed by `unlit`; existing materials default to
  the unchanged PBR/Lambert path. `Material::advanced` is disabled by default and
  enables the native skin/hair/fabric models with tangent, subsurface, anisotropy,
  sheen, and hair-highlight controls. Advanced shading uses sampled texture color.
- `Texture` owns a float RGBA pixel buffer and nearest/linear filtering with
  repeat/clamp wrapping. Pixels use linear color and may contain HDR values.
- `RenderOptions` owns explicit lights, transparency, and post-processing
  settings. Directional lights use a direction toward the light; point lights use
  position, range, and linear attenuation. An empty light list selects the legacy
  light. `DepthWrite` preserves the original behavior, `AlphaBlend` composites in
  command order without transparent depth writes, and `WeightedBlendedOIT`
  accumulates translucent fragments after the opaque pass. Tone mapping/exposure,
  optional automatic exposure/bloom/volumetric scattering, and sRGB encoding are
  applied after rasterization or path tracing.
- Scene `LightComponent` values are world-space directional/point light data
  with an `active` flag. The bridge ignores inactive lights and appends active
  lights after explicitly supplied `RenderOptions::lights`; plain `render()`
  uses them with default render options. No Transform conversion is implicit.
- `Camera` validates finite, non-parallel forward/up vectors and a usable
  perspective projection. Positions and directions use right-handed world space;
  the camera looks along its forward vector.
- `RenderTarget` owns color and depth vectors. Resizing allocates both buffers
  before publishing the new dimensions. Pixel coordinates have their origin at
  the top-left and pixel centers are sampled at half-integer coordinates.
- `SoftwareRenderer` copies resources into its own maps. Resource IDs are not
  reused after removal. Draw commands are evaluated in vector order, with depth
  determining the final visible fragment for opaque geometry. `path_trace()` uses
  the same resources for deterministic CPU triangle intersection, direct
  lighting/emission, stochastic alpha pass-through, cosine-weighted bounces,
  and expectation-preserving Russian roulette. `max_bounces` counts scattering
  events after the camera intersection; primary camera rays respect the far
  plane while secondary bounces remain unclipped. It does not evaluate the
  advanced skin/hair/fabric BRDFs.
- `SceneRenderer` borrows a `SoftwareRenderer`; the renderer must outlive the
  bridge. The bridge owns only resources it created and removes them on entity
  removal, replacement, or `clear()`. It is not thread-safe.

## Scene bridge

`MeshComponent`, `MaterialComponent`, optional `AdvancedMaterialComponent`,
`CameraComponent`, and `LightComponent` are in-memory Scene components.
`animation::SkeletalMeshComponent` is the explicit skeletal counterpart: the
bridge converts its current evaluated vertices and UVs into a renderer `Mesh`
on every update, then reconciles the existing resource bindings. A visible mesh
entity requires a `Transform`; an active camera also requires one. An entity
cannot have both static and skeletal mesh components. The bridge uses full
versioned EnTT identifiers internally so a recycled entity cannot accidentally
reuse an old binding. Only one active camera is supported. A camera aspect ratio
of zero selects the target aspect ratio; otherwise the component value is used.

Scene JSON has strict version-1 codecs for static mesh vertices/indices/visibility,
material color/PBR and declarative toon fields, optional `advanced_material`
component data, camera projection/active settings, and world-space light
components. These codecs round-trip real render data and reject malformed indices
or invalid values. `AdvancedMaterialComponent` is copied by in-memory prefabs and
is forwarded by `SceneRenderer`; omitting it preserves the original material path.
`SceneRenderer` explicitly converts toon, advanced-material, and active-light
settings into renderer data and also exposes Scene-driven `path_trace()`. It does
not compile HLSL or invoke a GPU shader.
Mesh/material asset files and texture GUID references remain separate future
work. `SkeletalMeshComponent` currently has no Scene JSON
or prefab codec; scenes containing it throw `SceneError` instead of silently
losing skeletal data. Its CPU render bridge does not imply GPU skinning or a
visual animation editor.

## Software render example

Build with examples enabled, then run:

```sh
./build/examples/sakura_renderer_demo /tmp/renderer_demo.ppm
```

The example creates a Scene and camera in memory, renders one triangle through
`SceneRenderer`, and writes a binary PPM using an sRGB transfer function for the
capture. It needs no GLFW window, Vulkan loader, or audio device. The PPM is a
software-render capture, not a hardware screenshot, editor capture, or
hardware-validation result.

The IllusionRP-inspired example additionally writes real raster and path-traced
captures:

```sh
./build/examples/sakura_illusion_renderer_demo /tmp/illusion-raster.ppm /tmp/illusion-path.ppm
```

Its PNG previews and provenance are documented in `docs/media/README.md`. The
pinned Unity source snapshot and its license/notices are under
`docs/reference/illusionrp/`; those HLSL/C# files are not executed by this demo.

## Validation and limitations

The renderer unit tests exercise validation, resource/texture lifecycle, actual
pixels, clear/depth behavior, draw order, nearest/linear texture sampling,
unknown-resource errors, numeric directional/point lighting, original CPU toon
ramp bands/tints/specular/rim output and invalid toon/PBR/light/options values,
Reinhard/sRGB output. Advanced renderer tests exercise skin/hair/fabric response
and validation, OIT order independence, alpha blending, bloom/exposure/volumetric
and advanced tone mapping, path-traced emission/determinism/backgrounds, stochastic
alpha, scattering-bounce budgeting, compensated Russian roulette, camera far-plane
clipping, and error handling. The Scene bridge integration tests exercise real Scene
rendering, transform/material/camera updates, visibility, active-camera fallback,
recycled entity IDs, cleanup, PBR/light and toon options crossing the bridge,
Scene directional/point lights, inactive-light filtering, attenuation, and
render-component JSON round trips (including toon and lights), and
animation-driven skinned triangle rendering with visibility/resource and
invalid-input coverage. The
example capture was inspected locally and showed the expected triangle.

No Vulkan/OpenGL renderer or hardware rendering test exists yet. No editor
viewport, editor screenshot, GIF, or hardware presentation claim is made by this
slice. Cross-platform and hardware rendering remain unverified. The renderer is
deterministic for a fixed input and target, but it is not intended as a
performance or visual-parity reference for a future GPU backend. Simple PBR and
post-processing are CPU reference features, not a claim of complete physically
based rendering or a full post-processing stack. The initial toon slice does not
provide an outline pass, cast shadows, GPU shader compilation, or visual parity
with the reference-only Unity/HLSL sources in `docs/reference/toon/`.
The IllusionRP-inspired CPU models are approximations, not complete IllusionRP
feature parity: area lights/LTC, cast/contact/PCSS shadows, SSR/SSGI/PRTGI/RTGI,
water/wet surfaces, VRS, DLSS/neural rendering, and Unity editor/build integration
remain unimplemented. The pinned source snapshot in `docs/reference/illusionrp/`
is review material only and does not provide those GPU or Unity backends.
