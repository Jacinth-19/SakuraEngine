# IllusionRP source reference

This directory is a **source-only, pinned reference snapshot** of IllusionRP. It is
not a Unity package, a CMake-fetched dependency, or an executable Sakura renderer.
The native C++ implementation is in `SakuraRenderer` and `SakuraRendererScene`;
the Unity C#/HLSL files are retained for review and algorithm provenance.

## Provenance

- Repository mirror: https://github.com/AkiKurisu/IllusionRP
- Verified commit: `3d20aa9e1b74447639313972fb81a01001fd41a0` (`master`)
- Render-pipeline package version: `1.4.6`
- Package manifest: Unity `6000.3`, URP `17.3.0`
- Access: the user authorized the source import and native implementation work
  after reviewing the mirror and confirmed that the relevant rights-holder had
  permitted copying. This does not relicense third-party code or assets under
  Sakura Engine's MIT license.

`upstream/` contains the text source and notice files from
`Packages/com.kurisu.illusion-render-pipelines` (Runtime, Editor, ShaderLibrary,
and Shaders), plus the repository license, readme, changelog, package manifest,
and third-party import specification. `upstream/MANIFEST.tsv` records each copied
file's relative source path, SHA-256, and byte length. Unity `.meta` files,
binary packages, models, textures, animations, audio, and other demo assets are
not included. In particular, the AIChara demo assets are not redistributed here.

The root `LICENSE` invokes the Unity Companion License for Unity-dependent
projects. `Editor/Plugins/ShaderTools/ThirdPartyNotices.txt`, the Keijiro
skybox license, and other notices in the snapshot remain with their source files.
RTXDI/NRD/SHaRC and other third-party SDK terms remain separate; their presence
in a reference tree does not grant permission to redistribute an SDK binary.

## Native mapping

The following executable CPU counterparts are implemented and tested:

| IllusionRP concept | Sakura Engine implementation |
| --- | --- |
| Skin, Kajiya-Kay hair, anisotropic/Oren-Nayar fabric | `AdvancedMaterialSettings` and optional Scene `AdvancedMaterialComponent` |
| Weighted blended order-independent transparency | `TransparencyMode::WeightedBlendedOIT` |
| Ordered alpha blending | `TransparencyMode::AlphaBlend` |
| Automatic exposure, bloom, volumetric scattering, Gran-Turismo and Filmic ACES | `RenderOptions` post-processing fields |
| Reference/realtime path-tracing role | Deterministic CPU `SoftwareRenderer::path_trace` with stochastic alpha and cosine-weighted bounces |
| Declarative material editing/persistence | Strict Scene JSON and deep-copy prefab support for `AdvancedMaterialComponent` |

These are original/native CPU approximations, not compiled IllusionRP shaders and
not a claim of visual or physical parity with Unity URP.

## Not implemented by this reference import

The snapshot does not make Unity/URP, Direct3D 12, Vulkan, NVIDIA RTXDI, NRD,
SHaRC, DLSS, or UnityRHI available to Sakura Engine. Area-light LTC evaluation,
shadow/PCSS/contact-shadow passes, screen-space/precomputed/ray-traced GI, SSR,
water, wet surfaces, VRS, neural rendering, and the complete Unity editor/build
pipeline remain separate native roadmap items. The source files for those
systems are retained only where included in the pinned text snapshot; they are
not built or executed by the C++ tests.

## Verification

From the repository root, verify that every manifest entry still matches its
copied bytes:

```sh
python3 - <<'PY'
import hashlib
from pathlib import Path
root = Path('docs/reference/illusionrp/upstream')
for line in (root / 'MANIFEST.tsv').read_text().splitlines()[1:]:
    name, expected, size = line.split('\t')
    data = (root / name).read_bytes()
    assert len(data) == int(size), name
    assert hashlib.sha256(data).hexdigest() == expected, name
print('IllusionRP reference manifest verified')
PY
```

The snapshot's 685 manifest entries were checked against the extracted
`refs/heads/master` archive; `master` resolved to the commit above at verification
time. Every copied file matched the archive bytes and its recorded SHA-256 and
length. This verifies the reference snapshot's provenance, not third-party
redistribution or license permission.

The native demo writes real CPU captures; see `docs/media/README.md` and the
`illusion-renderer` example. Those captures are not Unity screenshots, editor
screenshots, GPU validation, or hardware-performance results.
