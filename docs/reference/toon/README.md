# Toon reference sources

These files are **reference-only source snapshots**, not a Sakura GPU backend and
not a claim that the Unity shaders can be compiled by the CPU renderer. They were
reviewed at the pinned commits below. The original CPU toon implementation in
`SakuraRenderer` is written independently; it does not compile or execute these
HLSL files.

## AleToonURP

- Repository: https://github.com/AleFeng/AleToonURP
- Reviewed commit: `27c300a85fddd3692aac9a8f86c4fb7b3f00d0a4`
- License: MIT; both the repository `LICENSE` and the package
  `Assets/PluginsDeveloper/AleToonURP/LICENSE.md` were reviewed and are included
  beside the source.

| Local file | Blob | Pinned source |
| --- | --- | --- |
| `Function.hlsl` | `103011b2887d7343feceeda76016eb2a8b047d63` | [Function.hlsl](https://github.com/AleFeng/AleToonURP/blob/27c300a85fddd3692aac9a8f86c4fb7b3f00d0a4/Assets/PluginsDeveloper/AleToonURP/Runtime/Shaders/Function.hlsl) |
| `WaterPlane.shader` | `269ca858a7d29b22c1f5395c4e4128dd013bfcaa` | [WaterPlane.shader](https://github.com/AleFeng/AleToonURP/blob/27c300a85fddd3692aac9a8f86c4fb7b3f00d0a4/Assets/PluginsDeveloper/AleToonURP/Runtime/Shaders/WaterPlane.shader) |
| `WaterPlaneMain.hlsl` | `56c584aa5c8cc7832f9812fe55c5d9c8b037dce6` | [WaterPlaneMain.hlsl](https://github.com/AleFeng/AleToonURP/blob/27c300a85fddd3692aac9a8f86c4fb7b3f00d0a4/Assets/PluginsDeveloper/AleToonURP/Runtime/Shaders/WaterPlaneMain.hlsl) |

`Function.hlsl` contains UV/noise utility functions. The water-plane pair adds a
separate URP rendering reference. The AleToon Lit/outline pipeline is not
included: `Lit.shader` includes the external
`com.alefeng.outlinesmoothnormalsgenerator` package, and `LitOutline.hlsl`
depends on that package's smooth-normal data. Those dependencies and the rest of
the package are deliberately not vendored here.

`Assets/ProductAssets` was reviewed and contains character FBX/PMX models,
textures, animations, materials, and other product assets. **None of those
assets are copied.** The MIT repository license is not treated as permission to
redistribute third-party character rights.

## Sandrone NPR Rendering

- Repository: https://github.com/SWzei/Sandrone-NPR-Rendering
- Reviewed commit: `3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9`
- License: MIT for the project contributors' original software and documentation;
  the repository license and `THIRD_PARTY_NOTICES.md` are included beside the
  sources.

The following original project shader sources are included. Their external
includes are Unity URP package headers; the shaders still require Unity URP and,
where declared, externally supplied textures or other assets.

| Local file | Blob | Pinned source |
| --- | --- | --- |
| `SandroneUnlitM0.shader` | `c891de7ec980c0308e25fdb8bc46d4cce8e96314` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneUnlitM0.shader) |
| `SandroneToonRampM2.shader` | `50577950499c3f1427e01f42f75028eb82f22950` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneToonRampM2.shader) |
| `SandroneMainLightM1.shader` | `5bc2abe22ebab9215a8733440c3e69d9fb14569b` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneMainLightM1.shader) |
| `SandroneShadowReceiverM3.shader` | `10c559eb8d0dc9e1b005e58494c24bf180829534` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneShadowReceiverM3.shader) |
| `SandroneToonShadowM3.shader` | `ee8671fcb0c4ab3e015f7145e0f480bdc859aa09` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneToonShadowM3.shader) |
| `SandroneM4Isolation.shader` | `0ec7e8a6561b1ec9472ff004b8a35e35c2a052f2` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneM4Isolation.shader) |
| `SandroneMaterialResponseM4.shader` | `99708b2bbbff32c5deb14df72ac1dd15ece04290` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneMaterialResponseM4.shader) |
| `SandroneFaceSDFM5.shader` | `a62d75568a71a41dadff945916c6fc390b76682f` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneFaceSDFM5.shader) |
| `SandroneHairEyeM6.shader` | `eefa205a69570f86fb984caf84240d1b3e9bb980` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneHairEyeM6.shader) |
| `SandroneOutlineM7.shader` | `9157857281248e2d098d0f4912f02b6b0838ee41` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneOutlineM7.shader) |
| `SandroneHairEyeEmissionM8.shader` | `54b33678d6611f9e43491966a45c4459a7558d93` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneHairEyeEmissionM8.shader) |
| `SandroneVfxEmissionM8.shader` | `8770febd471ad3bcae915ae1cc760b0e3c1c0a62` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneVfxEmissionM8.shader) |
| `SandroneOverdrawAuditM9.shader` | `193c538738ea4319d2e1c3660eb729adf46d6090` | [source](https://github.com/SWzei/Sandrone-NPR-Rendering/blob/3d7fac5ea00a1d1d319856ea5c7dc74e44b6d7f9/Unity/SandroneToon/Assets/Sandrone/Shaders/SandroneOverdrawAuditM9.shader) |

Sandrone's notices explicitly exclude third-party character models, textures,
animation, audio, and other third-party rights. **No character assets, model
meshes, textures, or third-party software packages are included in this
reference directory.** The collection provides source references for unlit,
ramp, shadow, material-response, face-SDF, hair/eye, outline, emission/VFX, and
overdraw-audit styles; it is not a set of executable Sakura shaders.

## Excluded references

- **JTRP:** its root `LICENSE` is MIT (copyright 2020 JasonMa), but the bundled
  `UnityChanToonShaderVer2_Project-hdrp-2.2.0-preview1/LICENSE.md` uses the Unity
  Companion License. The README also identifies UTS as a base. No JTRP files are
  copied until the individual files' provenance and license terms are clear.
- **DanbaidongRP:** its `LICENSE.md` uses the Unity Companion License and its
  `Third Party Notices.md` includes NVIDIA FXAA terms. It is not included under
  this MIT-only reference policy.
- **PBR_Toon_Shading:** no repository license file was found. No files are copied;
  its character models and other assets are also outside the reference scope.
- **AleToonURP `ProductAssets` and Sandrone third-party assets:** excluded as
  described above. No model, PMX, FBX, texture, animation, audio, or Unity package
  assets are included.

Unity `.shader`/HLSL files are not drop-in CPU or Vulkan implementations.

## Provenance and license texts

The adjacent `LICENSE`, `LICENSE.package.md`, and `THIRD_PARTY_NOTICES.md` files
are unmodified snapshots from the pinned commits. They are included so reuse of
these reference files retains the required copyright and permission notices.
The Sakura engine's own original CPU toon code remains under the repository's
MIT license; third-party reference files retain their own licenses.
