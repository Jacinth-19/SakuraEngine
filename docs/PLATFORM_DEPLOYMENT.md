# Platform deployment — Linux, Windows, macOS and Android

How this engine ships on four targets, what each one needs, and how that compares with how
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

## Windows (built and tested in CI, not on a developer machine)

No Windows machine or MSVC in this environment, so everything below was proven by the Windows job in
`.github/workflows/ci.yml` — `windows-2022`, MSVC 2022, Ninja-free Visual Studio generator, full test
suite — rather than by a person sitting at a Windows box. The commands are the same either way.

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

## macOS (built and tested in CI, bundling not exercised)

The `macos-latest` job in CI configures, builds and tests the `macos-arm64` preset with AppleClang and
Xcode 26. What has *not* been exercised is the bundle: CI builds the CLI and the test binary, not a
`MACOSX_BUNDLE` target, and nobody has signed or notarised anything. The layout below is therefore the
target shape, not a verified artifact.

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

`platform::assetSearchPaths()` looks in `Contents/Resources/assets` (second entry, after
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


## Android (APK built in CI, installed and launched on an emulator in CI)

Android is not a desktop build with a flag: there is no editor, no CLI, no ctest and no installer. The
deliverable is one shared library inside an APK, and `CMakeLists.txt` says so explicitly — when
`CMAKE_SYSTEM_NAME` is `Android` it turns those targets off and builds `sakura_android` instead.

```bash
# What CI does (the NDK and SDK are preinstalled on the ubuntu runner):
cd android && gradle assembleDebug
# -> android/app/build/outputs/apk/debug/app-debug.apk

# Or without Gradle at all, straight from the NDK toolchain file:
cmake -B build/android-arm64 -S . \
      -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-android.cmake \
      -DSAKURA_ANDROID_ABI=arm64-v8a
cmake --build build/android-arm64
```

What is in the APK: `lib/arm64-v8a/libsakura_android.so` (plus `x86_64`), the whole `assets/` tree, and a
manifest naming `android.app.NativeActivity` with `android:hasCode="false"` — no DEX, no Java. On first
launch the native activity extracts `assets/` into `internalDataPath` and points `SAKURA_ASSET_DIR` at it,
because the engine's asset discovery is filesystem-based and an APK is not a filesystem.

What the app does: runs `android_main` from `src/android/AndroidApp.cpp`, which renders the showcase rig
with the **CPU reference renderer** at a reduced resolution and presents the frame. There are two present
paths:

| Path | What it is | Status |
| --- | --- | --- |
| Window buffer (**default**) | `ANativeWindow_lock` on the native window, rows copied in, scaled by a hand-written resample | runs; alive for the whole 25 s smoke run on the emulator |
| Vulkan swapchain (`debug.sakura.present=vulkan`) | `VkSurfaceKHR` from the `ANativeWindow` via `VK_KHR_android_surface`, device chosen by present support, swapchain in the surface's own format, per-frame acquire → staging upload → `vkCmdCopyBufferToImage` → present, recreate on resize (`src/android/AndroidVulkanPresenter.cpp`) | surface and swapchain are created — the emulator logs `presenting through Vulkan: SwiftShader Device (Subzero)` — and the staging upload then fails because SwiftShader returns a mapping whose first page is not mapped (`0x810000` for 8 294 400 bytes). The mapping is probed before it is written, the failure is logged (`Vulkan present failed at frame 0: the driver's staging mapping at 8454144 is not writable`), and the app falls back to the window-buffer blit and survives the run |

The Vulkan path is therefore **opt-in**, and this document does not claim it is stable. The crash is
recorded in CI on every run (fault address, symbolized frame, tombstone) rather than hidden or retried
away; it faults at `VulkanPresenter::present` in a four-byte `memmove`, at the same address every time,
and it is a defect in that presenter — not a missing driver. What the Vulkan work does prove is the part
that had never existed here: a real `VkSurfaceKHR` from an `ANativeWindow`, a device selected by present
support, and a swapchain whose images are written from the renderer's output.

Either way the pixels come from the CPU reference renderer: **the GPU/GLSL pipeline is not ported to
Android**, so a phone frame cannot look better than the captures, and the captures come from the same code.

What CI now does, and what it still does not prove:

- **The APK is installed and launched.** The `android-emulator` job boots an API 30 x86_64 AVD with KVM and
  SwiftShader, installs `app-debug.apk`, starts the native activity twice (default, then Vulkan) and
  asserts three things: `android_main` was entered, the engine logged its platform line, and a present path
  was recorded. The evidence — the app's own boot log, logcat, ActivityManager's exit reason for any dead
  process, and both screenshots — is posted as a commit comment and uploaded as an artifact on every run.
- **The CI emulator is a software GPU.** SwiftShader is a software Vulkan implementation; the default path
  is what runs on a phone, and the Vulkan path is unproven on real drivers.
- **A physical device has now run it, and drew the frame wrong.** A debug APK installed on a handset on
  1 December 2026 launched, logged its platform line and presented — a corrupted frame of horizontal bands
  with shifted hues (`docs/media/android-phone-first-run.jpg`). Since the same renderer's output is correct
  in the emulator screenshot and in every capture, the fault is in the window-buffer blit, and the most
  likely cause is the surface format: the blit copied four bytes per pixel unconditionally, which shears
  every row if the device handed back a 16-bit `RGB_565` buffer. It now calls
  `ANativeWindow_setBuffersGeometry(..., WINDOW_FORMAT_RGBA_8888)`, converts to 565 when the locked buffer
  still reports that format, refuses formats it does not understand rather than writing into them, and logs
  `window buffer WxH format= stride=` once per run, into logcat and into `sakura-boot.log`.
  The CI emulator answers `window buffer 1920x1080 format=1 stride=1920` — `format=1` is `WINDOW_FORMAT_RGBA_8888`
  with `stride == width`, the one case the old unconditional four-byte copy was right for, which is why the
  emulator never showed the fault. **Unverified on hardware**: the fix needs the same line from the handset
  (`adb shell run-as dev.sakura.engine cat files/sakura-boot.log | grep "window buffer"`), and nobody here
  has a device.
- **Not a store build, and not distributed through one.** A release APK needs a signing config; CI
  produces a debug-signed APK only.
- **No iOS.** The IPA writer in `BinaryContainerWriter` is a container writer, not an Xcode build. iOS
  needs `CMAKE_SYSTEM_NAME=iOS`, a bundle, provisioning profiles and a Mac with Xcode — none of which
  exist here.

## Game templates

`templates/minimal-game` is a complete game on this engine, not a scaffold: a fixed-timestep loop, a
`Game` class with `update`/`render` split, the showcase scene, PNG output and per-platform packaging.
It builds the engine as a subproject (`add_subdirectory`), so a copy of the directory plus a checkout of
this repository is a buildable game.

| Platform | Preset | Package | Verified in CI |
| --- | --- | --- | --- |
| Linux x86_64 | `cmake --preset linux` | `cpack` → `MinimalGame-0.1.0-Linux.tar.gz` | built, **run** (2 frames + 2 PNGs), packaged, and the packaged copy run from an extracted tree |
| Windows x64 | `cmake --preset windows` (VS 2022, x64) | `cpack -C Release` → `.zip` with the CRT beside the `.exe` | built, **run**, packaged, packaged copy run |
| macOS arm64 | `cmake --preset macos` (Ninja, `arm64`) | `cpack` → zipped `MinimalGame.app` | built, **run**, packaged, packaged copy run |
| Android | — | — | **not built**: the template ships no Android Gradle project; `templates/minimal-game/README.md` says what converting it to an APK takes, and the engine's own `android/` project is the reference |

Why one template instead of a directory per platform: Wicked Engine needs three project systems because it
picks a different renderer per platform (DX12 / Vulkan / Metal), so the platform decides which sample you
build. This engine is one CMake project with one renderer; the differences are a preset, an install layout
and a package format, and those live in the template's `CMakeLists.txt` and `CMakePresets.json`.

The template is attached to every release as `SakuraEngine-<version>-template.zip`, with a
`HOW_TO_USE.txt` that names the engine checkout it needs.

## Verification matrix

Status of the three desktop targets plus the GPU path, as of `v0.10.9`. "CI" means the job in
`.github/workflows/ci.yml` did it on a clean runner; "developer machine" means it has only ever been
done interactively on Linux.

| Platform | Configure | Build | Tests | Interactive demo | Capture | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| Linux x86_64 (GCC 13) | **yes** (CI + local) | **yes** (CI + local) | **yes**, 33/33 (CI + local) | **yes** (local, GLFW demo) | **yes**, 44 frames (local, software renderer) | the development target |
| Windows x64 (MSVC 2022) | **yes** (CI) | **yes** (CI) | **yes**, 33/33 (CI) | not run | not run | no GPU on the runner: builds the headless object-library path |
| macOS arm64 (AppleClang, Xcode 26) | **yes** (CI) | **yes** (CI) | **yes**, 33/33 (CI) | not run | not run | MoltenVK instance flags and the Apple loader list are unit-tested; no Metal device available |
| Android arm64 + x86_64 (NDK 26) | **yes** (CI, via Gradle) | **yes** (CI) | not run | **yes**, emulator (CI) | **yes**, screenshot artifact | the APK installs, launches and presents through the window buffer for 25 s; the opt-in Vulkan swapchain presents too, then crashes — recorded each run |
| Game template (Linux / Windows / macOS) | **yes** (CI) | **yes** (CI) | n/a | **yes**, runs headless (CI) | **yes**, template PNGs | the `template` matrix job builds, runs and packages it on all three platforms; Android template is not built |
| GPU (any platform) | — | — | — | — | — | there is no Vulkan ICD in this environment: every GPU pass is compile-verified, not executed |

What CI does **not** prove, stated plainly: the runners have no GPU, and the Linux runner has no
`glslc`, so the workflow builds the object-library path (`sakura_vulkan13_rhi_obj`) rather than the
GLFW demo, and no shader is compiled to SPIR-V there. A green Windows or macOS job means "this tree
configures, compiles, links and passes the suite on that OS with that compiler" — not "the editor
window opened and drew a frame".

### What crossing the platform line actually cost (v0.10.9)

Every item below failed on a real runner and was fixed in the tree; this is the list of things a
Linux-only build cannot discover:

| Symptom on the runner | Cause | Fix |
| --- | --- | --- |
| Linux: `/bin/dxc: not found` | Jolt's `JPH_USE_VK=ON` compiles its HLSL compute with the DX Compiler whenever Vulkan is found | `JPH_USE_VK OFF`: the engine's physics is CPU-side |
| Windows: `LNK2038 RuntimeLibrary 'MT_StaticRelease' vs 'MD_DynamicRelease'` | Jolt defaults to the static MSVC runtime, so its objects demand `libcpmt.lib` next to our `/MD` objects | pin `CMAKE_MSVC_RUNTIME_LIBRARY` before any `add_subdirectory`, `USE_STATIC_MSVC_RUNTIME_LIBRARY OFF` |
| macOS: `Foundation.h … unknown type name 'NSString'` | `JPH_USE_MTL=ON` pulls Jolt's Metal driver into the unity build, where Objective-C headers are parsed as C++ | `JPH_USE_MTL OFF` |
| macOS: `htonl: expected unqualified-id` | Apple `#define`s the byte-order helpers, so `::htonl(…)` is a syntax error there | call them unqualified |
| Linux: `'uint8_t' does not name a type` in `bc7enc_rdo/ert.h` | upstream header relied on transitive includes | include `<cstdint>` |
| Windows tests: digest mismatch on the Defold bundle | text-mode `ofstream` rewrote LF to CRLF, so the hash of the bytes on disk differed | write the fixture in binary mode |
| Windows tests: `0xC0000409` after every test passed | the process died inside static teardown, with RmlUi's process-global state being torn down around our wrapper | the RmlUi runtime singleton is intentionally leaked |
| macOS tests: "the sender must measure an RTT from acks" | 60 update()s with no sleep finished inside one millisecond on a fast runner, so the RTT rounded to 0 | poll with a millisecond per frame |
| macOS tests: "the same seed must produce the same simulation" | the assertion compared a 300-step fluid against a 60-step one and only passed by tolerance | compare two identically seeded runs |

The first three were invisible from logs this environment could not download, so the workflow now
posts the compiler tail to the commit as a comment when a job fails — a run log is only useful if it
can be read.

## What is still missing

- **DX12 and Metal backends.** Wicked ships three renderers; this ships one plus MoltenVK. A native
  Metal path would mean a second RHI and a second shader variant set (MSL instead of SPIR-V).
- **Consoles.** Same answer as Wicked: vendor SDKs and NDAs, nothing to build here.
- **Code signing automation.** The checklist names the steps; no CI job signs anything yet.
- **Play-testing on Windows and macOS.** CI builds and tests both, but no GPU-backed runner has opened
  the editor there, so interaction, frame pacing and driver behaviour on those platforms are unknown.
- **The interactive demo in CI.** Neither runner has `glslc`/GLFW in the workflow's install step, so the
  GLFW demo target and the shader compile are still developer-machine-only.
- **A signed or store-ready mobile build.** Android is debug-signed and unpackaged for Play; iOS does not
  build at all (no Xcode project, no provisioning).
- **A stable Vulkan path on Android.** The swapchain presents and then crashes inside its upload; the
  shipped default is the window-buffer blit. See the Android section above.

## Shipping: what a tag produces

```bash
git tag v0.10.10 && git push origin v0.10.10   # -> .github/workflows/release.yml
```

| Artifact | Built by | Contents |
| --- | --- | --- |
| `SakuraEngine-<ver>-Linux.tar.gz` | `cpack` (TGZ) on the Linux job | studio, CLI, `assets/`, `shaders/` when glslc ran, `$ORIGIN` RPATH |
| `SakuraEngine-<ver>-win64.zip` | `cpack` (ZIP) on the Windows job | studio, CLI, `assets/`, the C++ runtime DLLs (`InstallRequiredSystemLibraries`) |
| `SakuraEngine-<ver>-Darwin.zip` | `cpack` (ZIP) on the macOS job | `Sakura Studio.app`, CLI, `assets/` — **unsigned**, Gatekeeper will warn |
| `SakuraEngine-v<ver>-android-debug.apk` | Gradle + NDK on the Android job | native activity library, assets, debug signature |
| `SakuraEngine-<ver>-template.zip` | the `template` job | the game template source plus `HOW_TO_USE.txt`; no binaries, because the point is `cmake --preset` on your machine |
| `SHA256SUMS.txt` | the `publish` job | checksums of everything above |

`v0.10.10` published exactly that set, measured on the re-cut release (run `46731768412`):
`Linux.tar.gz` 53 343 854 B · `win64.zip` 23 738 135 B · `Darwin.zip` 24 292 507 B ·
`android-debug.apk` 28 351 317 B · `template.zip` 12 495 B · `SHA256SUMS.txt` 501 B.

Every push to a branch also uploads the same archives as workflow artifacts with 7-day retention, so a
build can be downloaded without cutting a release. The Linux job unpacks its own archive elsewhere and
runs `--platform-report` from it, which is the only way "the package works" stops being an assumption. The
template job does the same for a game: it packages the template, extracts the archive into `/tmp`, runs the
extracted binary there, and requires the PNG it writes to exist.
