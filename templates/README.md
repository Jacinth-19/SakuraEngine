# The game template

A starting project for a game built on this engine, for each platform this repository targets.

Wicked Engine ships `Samples/Template_Windows`, `Template_Linux`, `Template_MacOS` and `Template_iOS`
because it has three project systems and three renderers (DX12, Vulkan, Metal) — the platform decides
which renderer you get. SakuraEngine is one CMake project with one renderer, so the template is one source
tree with per-platform presets, per-platform packaging and per-platform notes. Copying it to three
directories would only create three copies to keep in sync.

| Platform | Configure | Build | Package | Verified in CI |
| --- | --- | --- | --- | --- |
| Linux x86_64 | `cmake --preset linux` | `cmake --build --preset linux` | `cpack` → `.tar.gz` | built and **run** (renders frames, writes PNGs) |
| Windows x64 | `cmake --preset windows` | `cmake --build --preset windows` | `cpack` → `.zip` with the CRT next to the `.exe` | built and **run** |
| macOS arm64 | `cmake --preset macos` | `cmake --build --preset macos` | `cpack` → zipped `.app` | **not yet**: preset and bundle plist are written, but both CI attempts were cancelled by GitHub with zero steps (no runner allocated), so this row is unverified |
| Android | `templates/minimal-game/README.md`, "Android" | Gradle, via the NDK toolchain | `.apk` | **not built**: the template has no Android Gradle project yet |

The template is also attached to every GitHub Release as `SakuraEngine-<version>-template.zip`, so it can
be started without cloning this repository's history.

## Starting a game

```bash
cp -r templates/minimal-game ~/my-game
cd ~/my-game
cmake --preset linux && cmake --build --preset linux
./build/linux/bin/MinimalGame --frames 4 --size 960x540 --output captures
```

`SAKURA_ENGINE_DIR` (a cache variable, default `../..` relative to the template) says where the engine
lives. Concretely, that means the template builds the engine from source as a subproject: `sakura_core`,
Jolt, RmlUi, Lua, volk and the software renderer. It sets the engine's editor/demo/CLI/test/packaging
options off, because a game does not need them.

## What the template is, and is not

It is a working program: a fixed-timestep loop, a `Game` class with `update`/`render` separated, the
engine's showcase rig as the scene, the CPU reference renderer producing frames, and PNG output so a headless
machine can prove it rendered something. It builds, runs and packages on Linux and Windows in CI on every
push, including a run of the *packaged* copy from an extracted tree. macOS is written but not yet verified
there: the runner was never allocated.

It is not a game framework with an editor, an asset pipeline or a scripting layer. The engine has those
(`SakuraWalnutEditor`, `LuaScripting`, `AssetPackaging`), but a template that tried to demonstrate all of
them would be a second engine to maintain. Start here, then reach into `include/sakura/`.
