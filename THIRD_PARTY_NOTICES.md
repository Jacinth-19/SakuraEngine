# Third-party notices

The following dependencies are declared for the initial core and scene vertical slice. Their source code remains under their respective licenses; this file records provenance and is not a substitute for the full license texts supplied by each project.

| Dependency | Pinned version | Purpose | License |
| --- | --- | --- | --- |
| spdlog | `v1.15.3` | Logging | MIT |
| nlohmann/json | `v3.12.0` | JSON configuration and scene serialization | MIT |
| EnTT | `v3.15.0` | ECS registry and entity storage | MIT |
| GLM | `1.0.1` | Transform mathematics (header-only) | MIT |
| GLFW | `3.4` | Optional desktop window/input backend | zlib |

Dependencies are fetched with CMake FetchContent. GLFW is not fetched or built when `SAKURA_ENABLE_WINDOWING=OFF`. Before adding or upgrading a dependency, review its source and license and update this table.

Full license texts are available in the dependency source directories after fetching, under their respective license files.
