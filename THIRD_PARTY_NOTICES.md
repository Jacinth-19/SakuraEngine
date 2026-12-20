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

Dependencies are fetched with CMake FetchContent. GLFW is not fetched or built when `SAKURA_ENABLE_WINDOWING=OFF`; Jolt is required by the always-present physics module, miniaudio is required by the always-present audio module, and the official Lua source is built as a private VM with only safe standard libraries opened by `SakuraScripting`. Before adding or upgrading a dependency, review its source and license and update this table.

Full license texts are available in the dependency source directories after fetching, under their respective license files.
