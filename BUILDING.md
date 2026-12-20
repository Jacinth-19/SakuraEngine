# Building Sakura Engine

## Prerequisites

- Git
- CMake 3.24 or newer
- A C++20 compiler and C99 compiler (GCC 12+, Clang 16+, or an equivalent supported toolchain)
- Ninja is recommended, but Makefiles also work
- Desktop windowing additionally requires the GLFW platform dependencies for your OS

On Ubuntu 24.04, the desktop GLFW build typically needs the X11 development packages, including `libx11-dev`, `libxrandr-dev`, `libxinerama-dev`, `libxcursor-dev`, `libxi-dev`, `libxext-dev`, and `libgl1-mesa-dev`. Wayland builds require the corresponding Wayland development packages. macOS and Windows use their native GLFW backends.

The current core can be built without those desktop packages by explicitly selecting a headless configuration.

## Headless core build

```sh
cmake -S . -B build -G Ninja \
  -DSAKURA_ENABLE_WINDOWING=OFF \
  -DSAKURA_BUILD_TESTS=ON \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

This configuration tests platform-independent core, scene, physics, transform-animation/CPU-skinning/skeletal-playback/graphs, audio, software rendering, editor, headless animation editing, gameplay, Lua scripting, and standalone CPU VFX code. VFX currently has no Scene/renderer integration, visual editor, or GPU particle renderer. The configuration does not test GLFW, Vulkan, OpenGL, a real window, or physical audio output. Jolt Physics is fetched and built as a pinned CPU-only dependency; its samples and GPU renderer options are disabled. Miniaudio is fetched as a pinned playback dependency, and its explicit null backend supports headless callback tests. The official Lua 5.4.7 source is built as a private VM with only safe standard libraries opened.

## Desktop build

Install the platform prerequisites, then configure with windowing enabled (the default):

```sh
cmake -S . -B build -G Ninja \
  -DSAKURA_ENABLE_WINDOWING=ON \
  -DSAKURA_BUILD_TESTS=ON \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

Run window integration tests in a graphical session. On a headless CI machine, use a real virtual display such as Xvfb when available, or leave those tests explicitly skipped. A skipped test is not a passing window test.

## Build options

| Option | Default | Meaning |
| --- | --- | --- |
| `SAKURA_BUILD_TESTS` | `ON` when this is the top-level project | Build the unit and integration test executables |
| `SAKURA_ENABLE_WINDOWING` | `ON` | Build the GLFW window backend |
| `SAKURA_BUILD_EXAMPLES` | `ON` when top-level | Build small core examples |
| `SAKURA_ENABLE_SANITIZERS` | `OFF` | Enable address/undefined-behavior sanitizers where supported |
| `CMAKE_BUILD_TYPE` | empty | Use `Debug`, `Release`, `RelWithDebInfo`, etc. for single-config generators |

Example sanitizer build:

```sh
cmake -S . -B build-sanitize -G Ninja \
  -DSAKURA_ENABLE_WINDOWING=OFF \
  -DSAKURA_ENABLE_SANITIZERS=ON \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build-sanitize
ctest --test-dir build-sanitize --output-on-failure
```

## Dependencies and offline builds

Dependencies are fetched by CMake FetchContent and pinned in `cmake/SakuraDependencies.cmake`: spdlog, nlohmann/json, EnTT, header-only GLM, Jolt Physics `v5.7.0` for the physics module, miniaudio `0.11.26` for audio playback, Lua `v5.4.7` for scripting, and optional GLFW. Jolt is built with RTTI/exceptions enabled for sanitizer compatibility and with its samples, GPU compute, and platform renderer options disabled. Miniaudio uses runtime linking where supported so a headless build does not require platform audio development headers; actual hardware backends still depend on the host system. By default, each build tree keeps its sources and subbuilds under `build/_deps`. After a successful online configure, reusing that same build tree with disconnected mode avoids network access:

```sh
cmake -S . -B build -G Ninja \
  -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
  -DFETCHCONTENT_UPDATES_DISCONNECTED=ON \
  -DSAKURA_ENABLE_WINDOWING=OFF
```

Offline mode only works when every required dependency source is already present in that build tree's FetchContent cache. It does not download missing packages. Use a separate `FETCHCONTENT_BASE_DIR` for each build configuration; sharing one base directory between Debug and sanitizer builds can reuse incompatible dependency subbuilds. Build directories and `.cache/` are ignored by Git.

## Compiler and warning checks

The top-level build enables strict warnings for Sakura targets on supported compilers. Warnings are not globally promoted to errors for third-party dependencies. CI should run both the normal build and sanitizer build on a supported compiler.

## Current platform coverage

The initial core has been developed for portability, but only the toolchain available in the development environment is actually exercised. Windows, macOS, Android, iOS, Vulkan, hardware-specific rendering, and audible audio playback remain future validation targets until their builds and tests have been run.
