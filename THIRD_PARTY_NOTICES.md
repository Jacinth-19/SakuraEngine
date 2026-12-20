# Third-party notices

The following dependencies are declared for the implemented core, scene, physics, animation, audio, rendering, editor, gameplay, and scripting vertical slices. Their source code remains under their respective licenses; this file records provenance and is not a substitute for the full license texts supplied by each project.

| Dependency | Pinned version | Purpose | License |
| --- | --- | --- | --- |
| spdlog | `v1.15.3` | Logging | MIT |
| nlohmann/json | `v3.12.0` | JSON configuration and scene serialization | MIT |
| EnTT | `v3.15.0` | ECS registry and entity storage | MIT |
| GLM | `1.0.1` | Transform mathematics (header-only) | MIT |
| Jolt Physics | `v5.7.0` | Rigid-body simulation, collision queries, and collision filtering | MIT |
| miniaudio | `0.11.26` | Optional callback playback device and platform backends | Public Domain or MIT No Attribution |
| Lua | `v5.4.7` (`1ab3208a1fceb12fca8f24ba57d6e13c5bff15e3`) | Restricted embeddable scripting VM and safe standard libraries | MIT |
| GLFW | `3.4` | Optional desktop window/input backend | zlib |

## Reference-only toon shader snapshots

The files under `docs/reference/toon/` are documentation/reference artifacts, not
CMake-fetched or built dependencies. They are pinned to these reviewed commits:

- AleToonURP `27c300a85fddd3692aac9a8f86c4fb7b3f00d0a4`: MIT; includes
  `Function.hlsl`, the water-plane shader/source pair, the repository license,
  and the package license. The external outline-generator dependency and
  `ProductAssets` are not included.
- Sandrone NPR Rendering `3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9`: MIT for
  original project software/docs; includes the unlit, toon-ramp, main-light,
  shadow, material-response, face-SDF, hair/eye, outline, emission/VFX, isolation,
  and overdraw-audit shader sources, repository license, and third-party scope
  notice.

The exact source URLs, blob IDs, and exclusions are recorded in
`docs/reference/toon/README.md`. No character models, textures, animation,
audio, Unity packages, AleToon `ProductAssets`, mixed-license JTRP/UTS sources,
DanbaidongRP Unity Companion License sources, or unlicensed PBR_Toon_Shading
sources are included. These HLSL/Unity files are not executed by the original
CPU renderer and do not provide GPU rendering.

## IllusionRP source reference

`docs/reference/illusionrp/` contains a pinned, source-only snapshot of
IllusionRP commit `3d20aa9e1b74447639313972fb81a01001fd41a0`, imported with the
user's confirmed permission. The repository's Unity Companion License and the
included third-party notices remain applicable to those files. The snapshot is
not a CMake dependency and does not grant rights to AIChara demo assets or
NVIDIA/Unity SDK binaries. The native CPU material, OIT, post-processing, and
path-tracing implementations are separate Sakura code with the provenance and
limitations documented in `docs/reference/illusionrp/README.md`.

Dependencies are fetched with CMake FetchContent. GLFW is not fetched or built when `SAKURA_ENABLE_WINDOWING=OFF`; Jolt is required by the always-present physics module, miniaudio is required by the always-present audio module, and the official Lua source is built as a private VM with only safe standard libraries opened by `SakuraScripting`. Before adding or upgrading a dependency, review its source and license and update this table.

Full license texts are available in the dependency source directories after fetching, under their respective license files.
