# Platform deployment — Windows, Linux and macOS

How this engine ships on the three desktop targets, what each one needs, and how that compares with how
Wicked Engine does it. The code half of this document lives in `cmake/SakuraPlatform.cmake`,
`CMakePresets.json`, `src/platform/Platform.cpp` and `src/vulkan/VulkanRenderer.cpp`; the checklist that
ships (`platform::deploymentChecklist()`) is unit-tested, so this page and the build cannot drift apart
without a test failure.

## How Wicked Engine does it (fetched from `turanszkij/WickedEngine@master`)

| Platform | Build system | Default renderer | Distribution |
| --- | --- | --- | --- |
| Windows | `WickedEngine.sln` (VS 2022) **and** CMake | DirectX 12 (Vulkan is opt-in) | Build tree / installer of your own |
| Linux | CMake (needs SDL2, g++ C++17) | Vulkan | Build tree |
| macOS | Xcode projects (`WickedEngine.xcodeproj`, `Editor.xcodeproj`) | Metal | `.app` |
| iOS | Xcode template project | Metal | `.ipa` |
| Xbox Series X\|S, PS5 | Private vendor projects | DX12 | Not public |

Their model is *three backends and three project files*: the platform determines the renderer, so each
platform has its own integration surface. That works when you have three rendering backends to maintain;
it means the macOS path and the Windows path are genuinely different code.

## How SakuraEngine does it

One CMake project, one renderer (**Vulkan 1.3**) on all three platforms, one deployment tree shape:

```text
<root>/SakuraWalnutEditor[.exe]     the studio
<root>/SakuraStudioCLI[.exe]        reference renderer / capture tool
<root>/assets/                      fonts, models, UI, textures
<root>/shaders/*.spv                compiled at build time by glslc or glslangValidator
```

The differences are data, not branches:

- `cmake/SakuraPlatform.cmake` detects the platform, sets the deployment target, applies compile and
  link policy, decides bundle layout and packaging format.
- `src/platform/Platform.cpp` answers the runtime questions: where the executable is, where assets are,
  where user data goes, which Vulkan loader to try, which instance extensions the platform requires.
- `CMakePresets.json` gives every platform a named, reproducible configure/build/test command.

macOS is the one platform that changes the *renderer's* behaviour rather than just its packaging: there
is no native Vulkan, so the engine runs on **MoltenVK**, and the instance must request
`VK_KHR_portability_enumeration` with `VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR` or the loader
reports zero devices. That is wired in `VulkanRenderer::createInstance()` through
`platform::requiredVulkanInstanceExtensions()`, so the shader set and the frame code stay identical to
Linux and Windows — MoltenVK translates SPIR-V to Metal Shading Language at pipeline creation.

## Linux (verified in this repository)

Verified here: configure, build, all 33 tests, and every capture in `docs/renders/`.

```bash
sudo apt install build-essential cmake ninja-build libvulkan1 mesa-vulkan-drivers
# optional, for the Vulkan demo + shader compilation:
sudo apt install libglfw3-dev glslc          # or a LunarG Vulkan SDK

cmake --preset linux-release
cmake --build --preset linux-release
ctest --test-dir build/linux-release --output-on-failure
```

Shipping:

- `libvulkan.so.1` (package `libvulkan1`) plus an ICD (Mesa or a vendor driver) is a **runtime
  dependency**, not a bundled file.
- Build against an older glibc than the target machine (an Ubuntu 22.04 container is a sane baseline).
- The binaries are installed with an `$ORIGIN`-relative RPATH (`sakura_set_rpath`), so the tree works
  from any working directory.
- `cmake --install build/linux-release --prefix dist` produces the tree; `-DSAKURA_ENABLE_PACKAGING=ON`
  adds a CPack `TGZ`. An AppImage is the same tree plus an `AppRun`; nothing in the engine assumes FHS
  paths.

## Windows (configured, not verified here)

No Windows machine or MSVC in this environment, so the Windows half of this section is *what the build
system does*, and the honest status is "preset written, CI not run".

```powershell
# Visual Studio 2022 generator (produces build\windows-msvc\SakuraEngine.sln)
cmake --preset windows-msvc
cmake --build --preset windows-msvc-release
ctest --preset windows-msvc-release

# or Ninja + clang-cl
cmake --preset windows-ninja-clang
cmake --build --preset windows-ninja-clang
```

Prerequisites: Visual Studio 2022 (or clang-cl), the Vulkan SDK for `glslc`, and a GPU driver. The Vulkan
**loader** (`vulkan-1.dll`) is installed by every current GPU driver, so it is a dependency rather than
something to vendor; `-DSAKURA_STATIC_RUNTIME=ON` links the C++ runtime statically (`/MT`) if you would
rather not ship the MSVC redistributable.

Shipping: a ZIP of the tree above. Authenticode-sign the `.exe` before distributing or SmartScreen will
warn on first launch.

## macOS (configured, not verified here)

```bash
brew install molten-vk vulkan-headers vulkan-loader shaderc
cmake --preset macos-arm64          # Apple Silicon; macos-x64 builds universal
cmake --build --preset macos-arm64
ctest --preset macos-arm64
```

The bundle layout the build produces for a `MACOSX_BUNDLE` target:

```text
SakuraEngine.app/Contents/MacOS/SakuraWalnutEditor
SakuraEngine.app/Contents/Resources/assets/...
SakuraEngine.app/Contents/Frameworks/libMoltenVK.dylib
SakuraEngine.app/Contents/Info.plist      (generated from cmake/MacOSXBundleInfo.plist.in)
```

`platform::assetSearchPaths()` already looks in `Contents/Resources/assets` (second entry, after
`$SAKURA_ASSET_DIR` and the portable `<exe>/assets`), and `platform::vulkanLoaderCandidates()` tries
`libvulkan.1.dylib`, `libMoltenVK.dylib`, the Homebrew paths and `@executable_path/../Frameworks`.
Bundling the dylib and pointing `VK_ICD_FILENAMES` at nothing is the normal distribution shape; shipping
`libMoltenVK.dylib` inside `Contents/Frameworks` avoids requiring Homebrew on the target machine.

Signing and notarisation are not optional for distribution:

```bash
codesign --force --deep --options runtime --sign "Developer ID Application: …" SakuraEngine.app
xcrun notarytool submit SakuraEngine.app.zip --keychain-profile sakura --wait
xcrun stapler staple SakuraEngine.app
```

Without the hardened runtime plus notarisation, Gatekeeper blocks the app on any other Mac — which is
listed as a required item in `platform::deploymentChecklist()` on Apple builds.

## Verification matrix

| Platform | Configure | Build | Tests | Capture | Notes |
| --- | --- | --- | --- | --- | --- |
| Linux x86_64 (GCC 12) | **yes** (preset) | **yes** | **yes** (33/33) | **yes** (45 frames) | the verified target |
| Windows x64 | preset written | not run | not run | not run | needs MSVC + Vulkan SDK on a Windows machine |
| macOS arm64 / x64 | preset written | not run | not run | not run | needs MoltenVK; instance flags wired, unexecuted |
| GPU (any platform) | — | — | — | — | there is no Vulkan ICD in this environment: every GPU pass is compile-verified, not executed |

That last row is the important one. The platform layer is real code that runs (Linux builds exercise it
on every test run), but the Vulkan device path on Windows and macOS has never been executed by anyone in
this repository, and neither has the GPU path on Linux.

## What is still missing

- **DX12 and Metal backends.** Wicked ships three renderers; this ships one plus MoltenVK. A native
  Metal path would mean a second RHI and a second shader variant set (MSL instead of SPIR-V).
- **Consoles.** Same answer as Wicked: vendor SDKs and NDAs, nothing to build here.
- **Code signing automation.** The checklist names the steps; no CI job signs anything yet.
- **Windows/macOS CI.** The presets exist and the platform code is unit-tested, but no runner has built
  those configurations.
- **iOS/Android packaging** is a separate path (`DefoldPlatformBundler`, APK/IPA writers) and is not the
  desktop story described here.
