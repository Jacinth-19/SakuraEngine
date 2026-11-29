# SakuraEngine

SakuraEngine is a C++20 / Vulkan 1.2 anime-rendering game-engine foundation built around the GLSL you supplied. It is a self-contained interactive demo: it creates a small stylized character and stage procedurally, then runs the real Vulkan render graph, shadowing, material, VFX, and post-processing shaders without downloading assets.

## What is included

- Vulkan instance/device selection, GLFW window and swapchain, resize handling, per-frame fences/semaphores, and optional validation-layer diagnostics.
- HDR forward scene target plus a normal / linear-view-distance G-buffer; depth shadow map; full-screen post pass.
- Your VRM/MToon-oriented shader family: normal/morph/skin vertex inputs, alpha-tested shadow pass, toon and PBR response, outlines, point and rectangular area lights, matcaps, atmosphere, and six character VFX modes.
- Your anime floor, billboard, and post-process shader families, including hybrid AA, SSGI/SSAO, screen-space floor reflections/contact shadows, depth-of-field, bloom/halation, lens flare, six tone mappers, film grain, split toning, and color grading.
- Procedural textures for neutral material maps, studio matcaps, and VFX noise; no external texture/model assets are required to launch the demo.
- A small reusable mesh/material/instance scene layer and dependency-free math/core tests. The example character uses UV spheres so the rendering project boots immediately; a VRM/glTF asset importer and gameplay/editor systems are not included yet.

The supplied GLSL had several descending-edge `smoothstep` calls, whose result is undefined by GLSL. Those edges are written as `1.0 - smoothstep(low, high, x)` in the checked-in shaders. A small procedural sky shader was added so the provided sky color uniforms are visible in the demo.

## Build

Install:

- CMake 3.22+
- A C++20 compiler
- Vulkan 1.2 SDK / loader and headers
- GLFW 3.3+
- `glslc` or `glslangValidator` on `PATH` (normally included in the Vulkan SDK)

Then:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/SakuraEngine
```

On Windows, launch `build/Release/SakuraEngine.exe` after building with Visual Studio or Ninja. CMake compiles every `shaders/*.vert` and `shaders/*.frag` file to SPIR-V in `build/shaders/` as part of the normal build.

You can build and test the CPU-only core without Vulkan or GLFW:

```sh
cmake -S . -B build-core -DSAKURA_BUILD_VULKAN_DEMO=OFF
cmake --build build-core --parallel
ctest --test-dir build-core --output-on-failure
```

If Vulkan or GLFW is missing, CMake warns and leaves the core library/tests buildable. If the Vulkan dependencies are present but no GLSL compiler is found, install the Vulkan SDK or disable the demo explicitly.

## Controls

- **Arrow keys** — orbit camera
- **W / S** — zoom in / out
- **F1** — cycle shader debug views
- **F2** — cycle Mobile / Laptop / High-end screen-space quality tier
- **0–6** or **V** — disable / choose / cycle character VFX
- **T** — cycle tone mapper
- **A** — toggle hybrid AA
- **M** — studio matcap override
- **B** — anime cheek blush
- **G** — depth of field
- **H** — shadows
- **P** — beat pulse
- **Esc** — quit

## Project layout

```text
include/sakura/core/       aligned GPU contracts, math, demo scene types
include/sakura/vulkan/     application entry point
src/core/                  math, procedural mesh and demo scene
src/vulkan/                Vulkan renderer and frame graph
shaders/                   supplied and supporting GLSL shaders
tests/                     CPU-only contract and math tests
```

The set/binding layout and CPU-side block sizes are documented in [`docs/SHADER_PIPELINE.md`](docs/SHADER_PIPELINE.md). For a model importer, preserve the vertex locations and the `SceneUniform`, `MaterialUniform`, and push-constant layouts there; the sample currently binds small valid skin/morph storage buffers while drawing its unskinned built-in figure.
