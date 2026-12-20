# Renderer guidelines

## Current scope

`SakuraRenderer` contains a deterministic, single-threaded CPU software renderer
and backend-independent mesh, material, camera, draw, and render-target types.
`SakuraRendererScene` is an explicit consumer bridge from in-memory Scene render
components to that renderer. This is a real rasterization path, not a placeholder
GPU backend.

The renderer currently supports indexed triangles, model/view/projection
transforms, perspective clipping, a depth buffer, back-face culling (with an
explicit double-sided option), unlit or simple diffuse lighting, and linear-color
pixel output. It does **not** implement Vulkan or OpenGL device/swapchain
management, GPU command buffers, descriptors, shader compilation/caching, GPU
memory, a render graph, textures, PBR, shadows, post-processing, or hardware
presentation. Those remain later roadmap work.

## Public data and ownership

- `Vertex` contains position, normal, and UV attributes. `Mesh` owns vertex and
  index vectors and validates non-empty triangle index lists and bounds.
- `Material` owns base color and double-sided/unlit flags. Alpha is validated in
  `[0, 1]` and stored in the output, but **alpha blending is not implemented**;
  current draws are opaque/depth-writing.
- `Camera` validates finite, non-parallel forward/up vectors and a usable
  perspective projection. Positions and directions use right-handed world space;
  the camera looks along its forward vector.
- `RenderTarget` owns color and depth vectors. Resizing allocates both buffers
  before publishing the new dimensions. Pixel coordinates have their origin at
  the top-left and pixel centers are sampled at half-integer coordinates.
- `SoftwareRenderer` copies resources into its own maps. Resource IDs are not
  reused after removal. Draw commands are evaluated in vector order, with depth
  determining the final visible fragment for opaque geometry.
- `SceneRenderer` borrows a `SoftwareRenderer`; the renderer must outlive the
  bridge. The bridge owns only resources it created and removes them on entity
  removal, replacement, or `clear()`. It is not thread-safe.

## Scene bridge

`MeshComponent`, `MaterialComponent`, and `CameraComponent` are in-memory Scene
components. A visible mesh entity requires a `Transform`; an active camera also
requires one. The bridge uses full versioned EnTT identifiers internally so a
recycled entity cannot accidentally reuse an old binding. Only one active camera
is supported. A camera aspect ratio of zero selects the target aspect ratio;
otherwise the component value is used.

Scene JSON currently has no codecs for these render components. As with other
unsupported component types, `Scene::to_json()` fails explicitly instead of
silently dropping them. Mesh/material asset files, GUID references, and render
component serialization are separate future work.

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

## Validation and limitations

The renderer unit tests exercise validation, resource lifecycle, actual pixels,
clear/depth behavior, draw order, and unknown-resource errors. The Scene bridge
integration tests exercise real Scene rendering, transform/material/camera
updates, visibility, active-camera fallback, recycled entity IDs, cleanup, and
unsupported JSON serialization. The example capture was inspected locally and
showed the expected triangle.

No Vulkan/OpenGL renderer or hardware rendering test exists yet. No editor
viewport, editor screenshot, GIF, or hardware presentation claim is made by this
slice. Cross-platform and hardware rendering remain unverified. The renderer is
deterministic for a fixed input and target, but it is not intended as a
performance or visual-parity reference for a future GPU backend.
