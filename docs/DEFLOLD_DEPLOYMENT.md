# Defold-style Platform Deployment — research and what SakuraEngine implements

The user asked for Defold's deployment model to be studied and implemented. This note records what
the Defold manuals actually say (with links), how `DefoldPlatformBundler` maps onto it, and what is
still missing. Code: `include/sakura/engine/GtaNpcCrashAndPlatform.hpp`,
`src/engine/GtaNpcCrashAndPlatform.cpp` (`DefoldPlatformBundler`), `include/sakura/engine/Sha1.hpp`.

## 1. What Defold does

**Bundles are directories first, containers second.** "A bundle is output into a folder. Depending on
platform, that folder may also be zip archived into an `.apk` or an `.ipa`." Besides the executable,
the bundler "collects the required assets for the platform (e.g. the .xml resource files for
Android)"; `bundle_resources` places files inside the bundle as-is (per platform) and
`custom_resources` puts compressed files into `game.arcd`, which stores game assets "individually
compressed using LZ4".
([Bundling an application](https://defold.com/manuals/bundling/))

**Per-platform targets** in the same dialog: Android `.apk`, iOS `.ipa`, macOS `.app`, Windows `.exe`,
Linux (plain folder), HTML5 (folder/zip), plus consoles that require vendor SDKs. ([Bundling](https://defold.com/manuals/bundling/))

**Bob is the batch/CI path.** "The editor uses our command line tool Bob to bundle the application …
Building and bundling of an application can be done outside the normal editor workflow using the Bob
command line tool, for instance batch building for all targets." ([Bundling](https://defold.com/manuals/bundling/), [Bob](https://defold.com/manuals/bob/))

**LiveUpdate = excluded resources in a downloadable archive.**
* Resources are partitioned at bundle time; the excluded set is published as a `.zip` (or uploaded to
  Amazon / served through Play Asset Delivery on Android). "A live update .zip file contains files
  that were excluded from the base game package."
* The archive carries `liveupdate.game.dmanifest`, "which contains the full resource list needed for
  remote delivery", while the bundled `game.dmanifest` has those entries **removed** — which
  "reduces bundle size and runtime memory usage".
* Resources inside the archive are addressed by **SHA-1 `hexDigest`**; `build/default/game.graph.json`
  lists every resource as `{"path", "hexDigest", "children"}`, which is the input for splitting one
  archive into level packs.
* At runtime the archive is **mounted**: `liveupdate.add_mount(name, uri, priority)`. Multiple mounts
  may be active; on a path collision "the engine will load the file from the mount with the highest
  priority". Mounts do not persist across restarts; the game must re-add them every session. An
  engine-version check is attached by default and can be disabled at the cost of the developer
  owning compatibility.
([Live update](https://defold.com/manuals/live-update/), [Live update scripting](https://defold.com/manuals/live-update-scripting/))

## 2. What SakuraEngine implements

| Defold concept | SakuraEngine equivalent | State |
| --- | --- | --- |
| Bundle directory per platform | `build/bundles/<platform slug>/` (`windows_x64`, `linux_x64`, `macos_universal2`, `html5_webgpu_wasm`, `android_arm64`, `ios_arm64`, `playstation5`, `xbox_series_xs`, `switch2`) | Done |
| `game.project` settings file | `game.project` with `[project]`, `[bootstrap]`, `[display]`, `[liveupdate]` (`mount_name`, `mount_priority`, `verify_engine_version`) | Done |
| `game.arcd`/`game.dmanifest` core archive | `game.dmanifest.sakupak` (`PackageBuilder`, per-entry hashes, compression) | Done (SFX container, not Defold's format) |
| Android `.apk` (AXML manifest, assets, JAR/v1 signature) | `AndroidApkPackager` | Done, **unsigned unless key + cert are supplied** (the report says `UNSIGNED`) |
| iOS `.ipa` (`Payload/*.app`, `Info.plist`) | `IosIpaPackager` | Done, **cannot be signed here** (no Apple toolchain) |
| macOS `.app` / Windows `.exe` / Linux folder | launcher stub + asset bundle | Partial: assets + launch script only, no linked engine binary in this container |
| HTML5 bundle | `index.html` WebGPU boot shell + `webgpu_features.json` | Partial: negotiates a device and reports limits, but `sakura.wasm` is not built here |
| Console bundles | submission descriptor (YAML) + asset payload, `executableProduced = false` | Descriptor only — vendor SDKs are NDA'd |
| LiveUpdate split archive | `game.liveupdate.livepak` from `liveUpdateExcludedPrefixes` | Done |
| `liveupdate.game.dmanifest` (published manifest) | `liveupdate.game.dmanifest` JSON: engine version, mount descriptor, excluded resources only | **Added in v0.10** |
| Published manifest prunes the core manifest | core pak is built from the non-excluded set, so excluded paths never enter `game.dmanifest.sakupak` | Done + asserted by test |
| `game.graph.json` with SHA-1 `hexDigest` per resource | `game.graph.json` written by the bundler, digests from `sakura::Sha1` | **Added in v0.10** |
| `liveupdate.add_mount(name, uri, priority)` | runtime mount API | **Open** — the descriptors exist, but the engine's resource loader has no mount table yet |
| Build report | `DefoldBundleReport` (per-target paths, byte counts, `summaryLog`, mobile installability notes) | Done |

### How to run it

```
./build/SakuraWalnutEditor            # Project settings window -> Build (per-platform export)
./build/SakuraWalnutEditor --capture-v091 docs/renders   # bundles Android/iOS artifacts
```

`DefoldBundleConfig::assetSourceRoot` (new in v0.10) lets the bundler scan any directory instead of
the repository's `assets/`; the unit test uses it to build a deterministic two-file project and assert
that

* every `hexDigest` in `game.graph.json` equals the SHA-1 of the file bytes,
* `liveupdate.game.dmanifest` lists exactly the excluded resources and never the core ones,
* the mount descriptor and `game.project` agree on name/priority/version-check.

### What is honestly missing

1. **Runtime mounts.** `liveupdate.add_mount` has no counterpart in `AssetPackaging` yet: the engine
   can *produce* mount descriptors but cannot *consume* a second archive at runtime.
2. **No SHA-1 → file name mapping inside the archive.** The digests are recorded in the graph; the
   `.sakupak` writer still names entries by project path.
3. **No LZ4-per-asset compression** (Defold's `game.arcd`); SakuraEngine compresses the whole pak.
4. **No build report UI** — the numbers exist in the report struct and the console log, not in a
   dockable panel.
5. **No Bob-style CLI subcommand** for bundling all targets in CI (`--capture-v091` bundles only the
   mobile pair as a side effect of its capture).
6. **Desktop/web bundles have no engine binary** because this container has no Emscripten toolchain and
   the editor is built against the host platform; the launcher is a stub that says so.
7. **Signing**: APK v1 (JAR) only; v2/v3 need `apksigner`. iOS provisioning is copied, never applied.
   Nothing here is Play-Store or App-Store submission-ready.
