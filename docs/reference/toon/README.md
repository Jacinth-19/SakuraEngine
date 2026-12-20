# Toon reference sources

These files are **reference-only source snapshots**, not a Sakura GPU backend and
not a claim that the Unity shaders can be compiled by the CPU renderer. They were
reviewed at the pinned commits below. The original CPU toon implementation in
`SakuraRenderer` is written independently; it does not compile or execute these
HLSL files.

## AleToonURP

- Repository: https://github.com/AleFeng/AleToonURP
- Reviewed commit: `27c300a85fddd3692aac9a8f86c4fb7b3f00d0a4`
- Source: `Assets/PluginsDeveloper/AleToonURP/Runtime/Shaders/Function.hlsl`
- Blob: `103011b2887d7343feceeda76016eb2a8b047d63`
- Source URL: https://github.com/AleFeng/AleToonURP/blob/27c300a85fddd3692aac9a8f86c4fb7b3f00d0a4/Assets/PluginsDeveloper/AleToonURP/Runtime/Shaders/Function.hlsl
- License: MIT; both the repository `LICENSE` and the package
  `Assets/PluginsDeveloper/AleToonURP/LICENSE.md` were reviewed and are included
  beside the source.

`Function.hlsl` contains UV/noise utility functions. The full AleToonURP Lit and
outline pipeline has additional Unity/URP and OutlineSmoothNormalsGenerator
dependencies; those dependencies and the rest of the package are deliberately
not vendored here.

## Sandrone NPR Rendering

- Repository: https://github.com/SWzei/Sandrone-NPR-Rendering
- Reviewed commit: `3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9`
- Sources:
  - `Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneUnlitM0.shader`
    (blob `c891de7ec980c0308e25fdb8bc46d4cce8e96314`)
  - `Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneToonRampM2.shader`
    (blob `50577950499c3f1427e01f42f75028eb82f22950`)
- Source URLs:
  - https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneUnlitM0.shader
  - https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneToonRampM2.shader
- License: MIT for the project contributors' original software and documentation;
  the repository license and `THIRD_PARTY_NOTICES.md` are included beside the
  sources.

Sandrone's notices explicitly exclude third-party character models, textures,
animation, audio, and other third-party rights. **No character assets, model
meshes, textures, or third-party software packages are included in this
reference directory.** The shader sources require Unity URP and, for the full
ramp material, an externally supplied ramp texture; they are retained only as
license-reviewed reference material.

## Excluded references

JTRP, DanbaidongRP, and PBR_Toon_Shading were not copied because their license
status was not sufficiently clear in the repository/license-endpoint review.
No shader from those projects is included. Unity `.shader`/HLSL files are not
drop-in CPU or Vulkan implementations.

## Provenance and license texts

The adjacent `LICENSE`, `LICENSE.package.md`, and `THIRD_PARTY_NOTICES.md` files
are unmodified snapshots from the pinned commits. They are included so reuse of
these reference files retains the required copyright and permission notices.
The Sakura engine's own original CPU toon code remains under the repository's
MIT license; third-party reference files retain their own licenses.
