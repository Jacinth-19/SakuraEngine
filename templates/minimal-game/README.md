# MinimalGame

A game built on SakuraEngine: fixed-timestep loop, a scene, an update/render split, PNG output, and a
package for each desktop platform. Copy this directory to start your own game.

```bash
cp -r templates/minimal-game ~/my-game && cd ~/my-game
cmake --preset linux && cmake --build --preset linux
./build/linux/MinimalGame --frames 4 --size 960x540 --output captures
```

```
MinimalGame 0.1 -- SakuraEngine | Linux x86_64 (x86_64-linux-gnu) | Vulkan 1.3 | no Vulkan loader: ...
platform: Linux x86_64 (x86_64-linux-gnu), renderer Vulkan 1.3
assets: /home/you/my-game/../SakuraEngine/assets
frame 0: 960x540 in 298.4 ms -> captures/frame_00.png
rendered 4 frame(s) at 960x540 in 1.19 s
```

## Per platform

| | Configure | Build | Package | Run |
| --- | --- | --- | --- | --- |
| Linux x86_64 | `cmake --preset linux` | `cmake --build --preset linux` | `cd build/linux && cpack` → `MinimalGame-0.1.0-Linux.tar.gz` | `./build/linux/MinimalGame` |
| Windows x64 | `cmake --preset windows` | `cmake --build --preset windows` | `cd build/windows && cpack -C Release` → `.zip` with the CRT beside the `.exe` | `build\windows\Release\MinimalGame.exe` |
| macOS arm64 | `cmake --preset macos` | `cmake --build --preset macos` | `cd build/macos && cpack` → zipped `MinimalGame.app` | `open build/macos/MinimalGame.app` |
| Android | see below | | | |

The Windows preset uses Visual Studio 17 2022 (x64); the macOS preset is `arm64` explicitly, so an Apple
Silicon runner and an Intel one produce the same binary. On Windows, `WIN32_EXECUTABLE` is `FALSE` on
purpose while you are developing — stdout is your log — and there is a comment in `CMakeLists.txt` about
flipping it for a windowed build.

Each package contains the binary (or bundle), the engine's `assets/` tree beside it, and — on Windows — the
C++ runtime. `sakura::platform::findAssetDirectory()` looks in `<exe>/assets` first, which is exactly that
layout, so an extracted archive runs from any working directory. CI proves it: after building the package
it extracts the archive elsewhere and runs the binary out of the extracted tree.

## Android

The engine builds an APK from the same CMake project (see `docs/PLATFORM_DEPLOYMENT.md`, and the
`sakura_android` target), and `android/` in the engine repository is a working two-file Gradle project that
produces one. Turning this template into an APK means:

1. Add `CMakeLists.txt` to your game with an `add_library(<name> SHARED src/AndroidMain.cpp)` target
   (the APK ships a shared library, not an executable), with `android_main` exported as C.
2. Point a Gradle project at it through `externalNativeBuild`, as `android/app/build.gradle` does.
3. Present: `ANativeWindow_lock` (simple) or a Vulkan swapchain (`VK_KHR_android_surface`, as
   `src/android/AndroidVulkanPresenter.cpp` does).

This template does not ship that Android project yet, and says so rather than shipping one nobody built.
The engine's own Android app is the reference; a template copy is the next step.

## What to change first

- `src/main.cpp`: `Game` is yours — scenes, systems, save state. The loop is the part worth keeping as it
  is (fixed `1/60` step, render once per frame, two steps per frame in a headless run).
- `CMakeLists.txt`: `project(MinimalGame VERSION 0.1.0 …)`, the bundle identifier, and the package name.
- `cmake/MacOSXBundleInfo.plist.in`: the bundle metadata macOS shows in Finder.
- `SAKURA_ENGINE_DIR`: defaults to the engine two directories up. For a game living elsewhere, pass
  `-DSAKURA_ENGINE_DIR=/path/to/SakuraEngine`, or set it once in the presets.

## Why the renderer is the CPU one

The template renders with `sakura::renderer::SoftwareRenderer` because that is what runs on a CI runner
with no GPU — which is what makes "the template builds and runs on all three platforms" something CI
checks on every push rather than a claim. When you have a device, the Vulkan path
(`sakura::renderer::VulkanRenderer`, `sakura/rhi/…`) is the one to move to; the scene setup does not
change.
