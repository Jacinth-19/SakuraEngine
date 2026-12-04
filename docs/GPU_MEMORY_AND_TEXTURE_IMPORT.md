# GPU Memory (VMA) & Compressed Texture Import (BC7 / BC4 / BC5)

v0.10 replaces the hand-rolled Vulkan memory code with a real sub-allocator and adds a block-compressed
texture import path. This note records the API, the measured numbers, and — importantly — what could
and could not be verified in this checkout (there is no GPU and no Vulkan ICD here).

## 1. Sub-allocator: VulkanMemoryAllocator 3.2.1

* Vendored at `third_party/VulkanMemoryAllocator/include/vk_mem_alloc.h`, compiled exactly once in
  `src/vulkan/VmaImplementation.cpp`
  (`VMA_STATIC_VULKAN_FUNCTIONS 0`, `VMA_DYNAMIC_VULKAN_FUNCTIONS 1`, `VMA_IMPLEMENTATION`) and loaded
  through `volk`.
* Wrapper: `include/sakura/vulkan/GpuMemoryAllocator.hpp` + `src/vulkan/GpuMemoryAllocator.cpp`.
  * `initialize(instance, physicalDevice, device, apiVersion, config)` sets up
    `VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT` and prefers device-local/auto memory usage.
  * `createBuffer(size, usage, hostVisible, name)` / `createImage(VkImageCreateInfo, deviceLocal, name)`
    throw `std::runtime_error` on VMA failure; `writeBuffer()` maps, copies, `vmaFlushAllocation`,
    unmaps; allocations are named via `vmaSetAllocationName` so RenderDoc/Nsight label them.
  * `stats()` returns blocks (sorted by size), per-heap usage, peak bytes and the driver budget when
    `VK_EXT_memory_budget` (core in Vulkan 1.1+) reports one.
* `src/vulkan/VulkanRenderer.cpp` now has **no** `vkAllocateMemory` / `vkFreeMemory` /
  `vkGetPhysicalDeviceMemoryProperties` / `findMemoryType` call sites; `BufferResource` and
  `ImageResource` hold a `VmaAllocation` and every buffer/image goes through `gpuMemory_`.
* Pure statistics helpers live in `include/sakura/vulkan/GpuMemoryModel.hpp` +
  `src/core/GpuMemoryModel.cpp` (no Vulkan include), so the editor and unit tests can format
  numbers without volk:
  `describeGpuMemory(GpuMemoryStats)` → `VulkanMemoryAllocator 3.2.1 | blocks N (X MiB) | in use … |
  peak … | frag N% | budget used/total` (or `budget n/a (VK_EXT_memory_budget off)`).

**Verified:** the code compiles and links in the engine target and both Vulkan target branches, the
statistics model is unit-tested (`computeBlockFragmentation`, `describeGpuMemory`, budget arithmetic),
and the renderer prints the status line right after `volkLoadDevice`. **Not verified:** an actual
`vmaCreateAllocator` run, real block counts and real budget numbers — this container has no Vulkan
ICD, so the runtime path is compile-checked only. `VulkanRenderer.cpp` itself is not linked here
(no GLFW / glslc), exactly as before.

## 2. Compressed texture import: bc7enc_rdo

* Vendored at `third_party/bc7enc_rdo/` (MIT, Rich Geldreich): `bc7enc`, `bc7decomp` (+ the
  reference decoder `bc7decomp_ref` which `rdo_bc_encoder` links against), `rgbcx`, `rdo_bc_encoder`,
  `utils`, `ert`, `lodepng`. Built as the `sakura_bc7enc` static library with `BC7ENC_RDO_ENABLED=1`.
* API: `include/sakura/engine/TextureImport.hpp` + `src/engine/TextureImport.cpp`.

| Surface | Format support |
| --- | --- |
| Import (encode) | BC7 (fast `bc7enc_compress_block`, or **RDO** through `rdo_bc_encoder` with `m_rdo_lambda`), BC1 (`rgbcx::encode_bc1`, optional punch-through alpha), BC3 (`rgbcx::encode_bc3`), BC5 layout (16 B/block), plus RGBA8 pass-through |
| Mip chain | box-filtered half-resolution chain down to 1×1, optional |
| Container | `.sakutex` (`S AKUTEX 1` magic, 5-word header, per-mip table, payload) — save + load |
| Decode | BC7 → RGBA8 through `bc7decomp::unpack_bc7` (BC1/BC3/BC5 are import-only, and the header says so) |
| Metrics | PSNR between two equal-size images, payload/source byte ratio, encode milliseconds |

Measured in this checkout (`sakura_core_tests` and the `37_bc7_texture_import.png` capture, 512×256
RGBA8 source, uber level 3, 10 mips):

| Path | Payload | Ratio vs RGBA8 | PSNR | Encode time |
| --- | --- | --- | --- | --- |
| BC7 fast (`bc7enc_compress_block`) | 85 KiB (256×256, 9 mips) | 3.0 : 1 | 52.06 dB | ~102 ms |
| BC7 + RDO (`m_rdo_lambda`, uber 4) | 85 KiB (same) | 3.0 : 1 | 51.65 dB | ~271 ms |
| BC1 (no mips) | 8 B/block | ≈ 8 : 1 | n/a (no decoder shipped) | ~35 ms |

RDO is slightly *lower* PSNR at the same byte budget on this synthetic sheet — that is expected: RDO
trades raw distortion for the rate term and block-to-block stability. Its payoff shows on real
photographic/detail textures where neighbouring blocks agree; that comparison is not in this repo.

**API gotcha worth remembering:** `bc7enc_compress_block()` returns `true` when it used an *alpha*
path and `false` for a perfectly good opaque block. It is not a success flag; the first implementation
treated it as one and rejected all-opaque textures.

## 3. Not wired yet (honest list)

* The asset pipeline does not call `TextureImporter` yet. `VulkanRenderer` still uploads RAW RGBA8
  images (`createImage` + staging buffer); feeding `.sakutex` payloads into `vkCmdCopyBufferToImage`
  with `VK_IMAGE_TILING_OPTIMAL` and a `VK_FORMAT_BC7_UNORM_BLOCK` image is the next step, and it must
  also add `VK_FORMAT_BC7_UNORM_BLOCK` to the device feature check (`textureCompressionBC`).
* No `.sakutex` reader on the GPU side, no editor importer panel (the panel currently only reports the
  numbers), no texture-compression setting in the export config.
* BC1/BC3/BC5 have no decoder in-tree, so they cannot be round-trip tested; only their block layout is
  asserted.
* The device-side memory budget path is untested without a GPU (see §1).
