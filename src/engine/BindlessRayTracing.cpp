#include "sakura/engine/BindlessRayTracing.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sakura {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;

std::uint32_t pcgHash(std::uint32_t input) noexcept {
    const std::uint32_t state = input * 747796405u + 2891336453u;
    const std::uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float hashFloat01(std::uint32_t& seed) noexcept {
    seed = pcgHash(seed);
    return static_cast<float>(seed & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

bool intersectRayAABB(const Ray& ray, const Vec3& invDir, const AABB& box, float maxT) noexcept {
    const float tx1 = (box.min.x - ray.origin.x) * invDir.x;
    const float tx2 = (box.max.x - ray.origin.x) * invDir.x;
    float tmin = std::min(tx1, tx2);
    float tmax = std::max(tx1, tx2);

    const float ty1 = (box.min.y - ray.origin.y) * invDir.y;
    const float ty2 = (box.max.y - ray.origin.y) * invDir.y;
    tmin = std::max(tmin, std::min(ty1, ty2));
    tmax = std::min(tmax, std::max(ty1, ty2));

    const float tz1 = (box.min.z - ray.origin.z) * invDir.z;
    const float tz2 = (box.max.z - ray.origin.z) * invDir.z;
    tmin = std::max(tmin, std::min(tz1, tz2));
    tmax = std::min(tmax, std::max(tz1, tz2));

    return tmax >= std::max(ray.tMin, tmin) && tmin < maxT;
}

bool intersectMöllerTrumbore(const Ray& ray, const BVHTriangle& tri, float maxT,
                             float& outT, float& outU, float& outV) noexcept {
    const Vec3 e1 = tri.v1 - tri.v0;
    const Vec3 e2 = tri.v2 - tri.v0;
    const Vec3 h = cross(ray.direction, e2);
    const float a = dot(e1, h);
    if (std::abs(a) < 1.0e-11f) return false;
    const float f = 1.0f / a;
    const Vec3 s = ray.origin - tri.v0;
    const float u = f * dot(s, h);
    if (u < 0.0f || u > 1.0f) return false;
    const Vec3 q = cross(s, e1);
    const float v = f * dot(ray.direction, q);
    if (v < 0.0f || u + v > 1.0f) return false;
    const float t = f * dot(e2, q);
    if (t >= ray.tMin && t < maxT) {
        outT = t;
        outU = u;
        outV = v;
        return true;
    }
    return false;
}

void buildOrthonormalBasis(Vec3 n, Vec3& b1, Vec3& b2) noexcept {
    if (std::abs(n.y) < 0.92f) {
        b1 = normalize(cross(n, Vec3{0.0f, 1.0f, 0.0f}));
    } else {
        b1 = normalize(cross(n, Vec3{1.0f, 0.0f, 0.0f}));
    }
    b2 = cross(n, b1);
}

Vec4 sampleImageBilinearLinear(const ImageData* img, float u, float v) noexcept {
    if (img == nullptr || img->width == 0u || img->height == 0u ||
        img->pixels.size() < static_cast<std::size_t>(img->width) * img->height * 4u) {
        return {1.0f, 1.0f, 1.0f, 1.0f};
    }
    const float uw = u - std::floor(u);
    const float vw = v - std::floor(v);
    const float fx = uw * static_cast<float>(img->width) - 0.5f;
    const float fy = vw * static_cast<float>(img->height) - 0.5f;
    const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, static_cast<int>(img->width) - 1);
    const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, static_cast<int>(img->height) - 1);
    const int x1 = std::min(x0 + 1, static_cast<int>(img->width) - 1);
    const int y1 = std::min(y0 + 1, static_cast<int>(img->height) - 1);
    const float tx = std::clamp(fx - static_cast<float>(x0), 0.0f, 1.0f);
    const float ty = std::clamp(fy - static_cast<float>(y0), 0.0f, 1.0f);

    const auto fetch = [&](int px, int py) noexcept -> Vec4 {
        const std::size_t off = (static_cast<std::size_t>(py) * img->width + static_cast<std::size_t>(px)) * 4u;
        const float a = static_cast<float>(img->pixels[off + 3u]) * (1.0f / 255.0f);
        if (!img->srgb) {
            return {
                static_cast<float>(img->pixels[off + 0u]) * (1.0f / 255.0f),
                static_cast<float>(img->pixels[off + 1u]) * (1.0f / 255.0f),
                static_cast<float>(img->pixels[off + 2u]) * (1.0f / 255.0f),
                a};
        }
        const auto toLin = [](std::uint8_t c) noexcept -> float {
            const float s = static_cast<float>(c) * (1.0f / 255.0f);
            return (s <= 0.04045f) ? (s / 12.92f) : std::pow((s + 0.055f) / 1.055f, 2.4f);
        };
        return {toLin(img->pixels[off + 0u]), toLin(img->pixels[off + 1u]), toLin(img->pixels[off + 2u]), a};
    };

    const Vec4 c00 = fetch(x0, y0);
    const Vec4 c10 = fetch(x1, y0);
    const Vec4 c01 = fetch(x0, y1);
    const Vec4 c11 = fetch(x1, y1);
    return lerp(lerp(c00, c10, tx), lerp(c01, c11, tx), ty);
}

} // namespace

// ============================================================================
// BindlessResourceTable
// ============================================================================
BindlessResourceTable::BindlessResourceTable() {
    textureSlots_.resize(kMaxTextures);
    bufferSlots_.resize(kMaxBuffers);
    freeTextureSlots_.reserve(kMaxTextures);
    freeBufferSlots_.reserve(kMaxBuffers);
    for (std::uint32_t i = kMaxTextures; i > 0u; --i) freeTextureSlots_.push_back(i - 1u);
    for (std::uint32_t i = kMaxBuffers; i > 0u; --i) freeBufferSlots_.push_back(i - 1u);
}

BindlessHandle BindlessResourceTable::registerTexture(const std::string& debugName, std::uint32_t width, std::uint32_t height) {
    if (freeTextureSlots_.empty()) return {};
    const std::uint32_t slot = freeTextureSlots_.back();
    freeTextureSlots_.pop_back();
    SlotEntry& e = textureSlots_[slot];
    e.occupied = true;
    e.name = debugName;
    e.metaSize = static_cast<std::size_t>(width) * height * 4u;
    ++activeTextures_;
    return {slot, e.generation};
}

void BindlessResourceTable::releaseTexture(BindlessHandle handle) {
    if (!isTextureValid(handle)) return;
    SlotEntry& e = textureSlots_[handle.slot];
    e.occupied = false;
    ++e.generation;
    freeTextureSlots_.push_back(handle.slot);
    if (activeTextures_ > 0u) --activeTextures_;
}

bool BindlessResourceTable::isTextureValid(BindlessHandle handle) const noexcept {
    if (handle.slot >= textureSlots_.size()) return false;
    const SlotEntry& e = textureSlots_[handle.slot];
    return e.occupied && e.generation == handle.generation;
}

BindlessHandle BindlessResourceTable::registerBuffer(const std::string& debugName, std::size_t byteSize) {
    if (freeBufferSlots_.empty()) return {};
    const std::uint32_t slot = freeBufferSlots_.back();
    freeBufferSlots_.pop_back();
    SlotEntry& e = bufferSlots_[slot];
    e.occupied = true;
    e.name = debugName;
    e.metaSize = byteSize;
    ++activeBuffers_;
    return {slot, e.generation};
}

bool BindlessResourceTable::isBufferValid(BindlessHandle handle) const noexcept {
    if (handle.slot >= bufferSlots_.size()) return false;
    const SlotEntry& e = bufferSlots_[handle.slot];
    return e.occupied && e.generation == handle.generation;
}

// ============================================================================
// GpuDrivenCuller (Frustum + Hi-Z Depth Pyramid)
// ============================================================================
void GpuDrivenCuller::buildHiZPyramid(const float* depthBuffer, std::uint32_t width, std::uint32_t height) {
    mips_.clear();
    if (depthBuffer == nullptr || width == 0u || height == 0u) return;

    HiZMip mip0{};
    mip0.width = width;
    mip0.height = height;
    mip0.maxDepth.assign(depthBuffer, depthBuffer + static_cast<std::size_t>(width) * height);
    mips_.push_back(std::move(mip0));

    while (mips_.back().width > 1u || mips_.back().height > 1u) {
        const HiZMip& prev = mips_.back();
        HiZMip next{};
        next.width = std::max(1u, prev.width / 2u);
        next.height = std::max(1u, prev.height / 2u);
        next.maxDepth.resize(static_cast<std::size_t>(next.width) * next.height, 0.0f);
        for (std::uint32_t y = 0u; y < next.height; ++y) {
            for (std::uint32_t x = 0u; x < next.width; ++x) {
                const std::uint32_t sx0 = std::min(prev.width - 1u, x * 2u);
                const std::uint32_t sx1 = std::min(prev.width - 1u, x * 2u + 1u);
                const std::uint32_t sy0 = std::min(prev.height - 1u, y * 2u);
                const std::uint32_t sy1 = std::min(prev.height - 1u, y * 2u + 1u);
                const float d00 = prev.maxDepth[static_cast<std::size_t>(sy0) * prev.width + sx0];
                const float d10 = prev.maxDepth[static_cast<std::size_t>(sy0) * prev.width + sx1];
                const float d01 = prev.maxDepth[static_cast<std::size_t>(sy1) * prev.width + sx0];
                const float d11 = prev.maxDepth[static_cast<std::size_t>(sy1) * prev.width + sx1];
                next.maxDepth[static_cast<std::size_t>(y) * next.width + x] = std::max({d00, d10, d01, d11});
            }
        }
        mips_.push_back(std::move(next));
    }
}

float GpuDrivenCuller::sampleMaxDepth(std::uint32_t mip, int x, int y) const noexcept {
    if (mips_.empty()) return 1.0f;
    const HiZMip& m = mips_[std::min<std::size_t>(mip, mips_.size() - 1u)];
    const int cx = std::clamp(x, 0, static_cast<int>(m.width) - 1);
    const int cy = std::clamp(y, 0, static_cast<int>(m.height) - 1);
    return m.maxDepth[static_cast<std::size_t>(cy) * m.width + static_cast<std::size_t>(cx)];
}

std::vector<DrawIndexedIndirectCommand> GpuDrivenCuller::cullAndBuildMDI(
    const std::vector<CullableInstance>& instances,
    const Mat4& viewProj,
    GpuCullTelemetry* outStats) const {

    GpuCullTelemetry stats{};
    stats.totalSubmitted = static_cast<std::uint32_t>(instances.size());
    stats.hizMipLevels = mipCount();

    auto row = [&](int r) -> Vec4 {
        return {viewProj(r, 0), viewProj(r, 1), viewProj(r, 2), viewProj(r, 3)};
    };
    const Vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
    const std::array<Vec4, 6> planes{{
        r3 + r0,
        r3 - r0,
        r3 + r1,
        r3 - r1,
        r2,
        r3 - r2
    }};

    std::vector<DrawIndexedIndirectCommand> cmds;
    cmds.reserve(instances.size());

    for (const CullableInstance& inst : instances) {
        bool inside = true;
        for (const Vec4& pl : planes) {
            const Vec3 pVert{
                (pl.x >= 0.0f) ? inst.worldBounds.max.x : inst.worldBounds.min.x,
                (pl.y >= 0.0f) ? inst.worldBounds.max.y : inst.worldBounds.min.y,
                (pl.z >= 0.0f) ? inst.worldBounds.max.z : inst.worldBounds.min.z};
            if (pl.x * pVert.x + pl.y * pVert.y + pl.z * pVert.z + pl.w < 0.0f) {
                inside = false;
                break;
            }
        }
        if (!inside) continue;
        ++stats.frustumPassed;

        if (!mips_.empty()) {
            float minU = 1.0f, minV = 1.0f, maxU = 0.0f, maxV = 0.0f, minZ = 1.0f;
            bool crossesNear = false;
            for (int c = 0; c < 8; ++c) {
                const Vec3 corner{
                    (c & 1) ? inst.worldBounds.max.x : inst.worldBounds.min.x,
                    (c & 2) ? inst.worldBounds.max.y : inst.worldBounds.min.y,
                    (c & 4) ? inst.worldBounds.max.z : inst.worldBounds.min.z};
                const Vec4 clip = viewProj * Vec4{corner.x, corner.y, corner.z, 1.0f};
                if (clip.w <= 0.05f) {
                    crossesNear = true;
                    break;
                }
                const float invW = 1.0f / clip.w;
                const float u = clip.x * invW * 0.5f + 0.5f;
                const float v = clip.y * invW * 0.5f + 0.5f;
                const float z = clip.z * invW;
                minU = std::min(minU, u); maxU = std::max(maxU, u);
                minV = std::min(minV, v); maxV = std::max(maxV, v);
                minZ = std::min(minZ, z);
            }
            if (!crossesNear && maxU > 0.0f && minU < 1.0f && maxV > 0.0f && minV < 1.0f) {
                const float fW = static_cast<float>(mips_[0].width);
                const float fH = static_cast<float>(mips_[0].height);
                const float boxPx = std::max({1.0f, (maxU - minU) * fW, (maxV - minV) * fH});
                const std::uint32_t mip = std::min<std::uint32_t>(
                    static_cast<std::uint32_t>(std::ceil(std::log2(boxPx))),
                    static_cast<std::uint32_t>(mips_.size() - 1u));
                const HiZMip& m = mips_[mip];
                const int x0 = static_cast<int>(std::floor(saturate(minU) * static_cast<float>(m.width)));
                const int x1 = static_cast<int>(std::floor(saturate(maxU) * static_cast<float>(m.width)));
                const int y0 = static_cast<int>(std::floor(saturate(minV) * static_cast<float>(m.height)));
                const int y1 = static_cast<int>(std::floor(saturate(maxV) * static_cast<float>(m.height)));
                const float occluderMaxZ = std::max({
                    sampleMaxDepth(mip, x0, y0), sampleMaxDepth(mip, x1, y0),
                    sampleMaxDepth(mip, x0, y1), sampleMaxDepth(mip, x1, y1)});
                if (minZ > occluderMaxZ + 0.002f) {
                    ++stats.hizOccluded;
                    continue;
                }
            }
        }

        DrawIndexedIndirectCommand cmd{};
        cmd.indexCount = inst.indexCount;
        cmd.instanceCount = 1u;
        cmd.firstIndex = inst.firstIndex;
        cmd.vertexOffset = inst.vertexOffset;
        cmd.firstInstance = inst.userInstanceId;
        cmds.push_back(cmd);
    }

    stats.visibleDrawCount = static_cast<std::uint32_t>(cmds.size());
    if (outStats != nullptr) *outStats = stats;
    return cmds;
}

// ============================================================================
// ClusteredLightGrid (4,096+ Dynamic Point & Spot Lights, std430 Froxel Pool)
// ============================================================================
void ClusteredLightGrid::assignLights(const std::vector<DynamicPointLight>& lights,
                                      const Mat4& view, float verticalFovRad, float aspect,
                                      float zNear, float zFar) {
    const std::size_t capped = std::min<std::size_t>(lights.size(), kMaxDynamicLights);
    lights_.assign(lights.begin(), lights.begin() + static_cast<std::ptrdiff_t>(capped));
    headers_.fill(ClusterFroxelHeader{0u, 0u});
    compactLightIndices_.clear();
    nonEmptyClusters_ = 0u;
    if (lights_.empty()) return;

    std::array<std::vector<std::uint32_t>, kTotalClusters> tempLists{};
    const float tanHalfFovY = std::tan(verticalFovRad * 0.5f);
    const float tanHalfFovX = tanHalfFovY * aspect;
    const float safeNear = std::max(zNear, 0.05f);
    const float logRatio = std::log(std::max(zFar, safeNear + 0.1f) / safeNear);

    for (std::uint32_t li = 0u; li < static_cast<std::uint32_t>(lights_.size()); ++li) {
        const DynamicPointLight& L = lights_[li];
        const Vec3 vPos = transformPoint(view, L.position);
        const float depth = -vPos.z;
        if (depth + L.radius < safeNear || depth - L.radius > zFar) continue;

        const float zMin = std::max(safeNear, depth - L.radius);
        const float zMax = std::min(zFar, depth + L.radius);
        const int sz0 = std::clamp(static_cast<int>(std::floor(std::log(zMin / safeNear) / logRatio * kGridZ)), 0, static_cast<int>(kGridZ) - 1);
        const int sz1 = std::clamp(static_cast<int>(std::floor(std::log(zMax / safeNear) / logRatio * kGridZ)), 0, static_cast<int>(kGridZ) - 1);

        // Conservative perspective bound across [zMin, zMax]
        const float projD = std::max(zMin, safeNear);
        const float halfW = projD * tanHalfFovX;
        const float halfH = projD * tanHalfFovY;
        const int sx0 = std::clamp(static_cast<int>(std::floor(((vPos.x - L.radius) / halfW * 0.5f + 0.5f) * kGridX)), 0, static_cast<int>(kGridX) - 1);
        const int sx1 = std::clamp(static_cast<int>(std::floor(((vPos.x + L.radius) / halfW * 0.5f + 0.5f) * kGridX)), 0, static_cast<int>(kGridX) - 1);
        const int sy0 = std::clamp(static_cast<int>(std::floor(((0.5f - (vPos.y + L.radius) / halfH * 0.5f)) * kGridY)), 0, static_cast<int>(kGridY) - 1);
        const int sy1 = std::clamp(static_cast<int>(std::floor(((0.5f - (vPos.y - L.radius) / halfH * 0.5f)) * kGridY)), 0, static_cast<int>(kGridY) - 1);

        for (int z = sz0; z <= sz1; ++z) {
            for (int y = sy0; y <= sy1; ++y) {
                for (int x = sx0; x <= sx1; ++x) {
                    auto& bucket = tempLists[(static_cast<std::size_t>(z) * kGridY + static_cast<std::size_t>(y)) * kGridX + static_cast<std::size_t>(x)];
                    if (bucket.size() < kMaxLightsPerCluster) {
                        bucket.push_back(li);
                    }
                }
            }
        }
    }

    // Flatten into contiguous GPU std430 index pool + (offset, count) froxel table
    std::size_t totalRefs = 0u;
    for (const auto& b : tempLists) totalRefs += b.size();
    compactLightIndices_.reserve(totalRefs);

    for (std::size_t c = 0u; c < kTotalClusters; ++c) {
        const auto& b = tempLists[c];
        headers_[c].offset = static_cast<std::uint32_t>(compactLightIndices_.size());
        headers_[c].count = static_cast<std::uint32_t>(b.size());
        if (!b.empty()) {
            ++nonEmptyClusters_;
            compactLightIndices_.insert(compactLightIndices_.end(), b.begin(), b.end());
        }
    }
}

Vec3 ClusteredLightGrid::evaluateClusterLights(Vec3 worldPos, Vec3 worldNormal, const Mat4& view,
                                               std::uint32_t screenX, std::uint32_t screenY,
                                               std::uint32_t viewportW, std::uint32_t viewportH,
                                               float zNear, float zFar) const noexcept {
    if (lights_.empty() || viewportW == 0u || viewportH == 0u) return {};
    const float safeNear = std::max(zNear, 0.05f);
    const Vec3 vPos = transformPoint(view, worldPos);
    const float depth = std::clamp(-vPos.z, safeNear, zFar);
    const float logRatio = std::log(std::max(zFar, safeNear + 0.1f) / safeNear);

    const std::uint32_t cx = std::min(kGridX - 1u, (screenX * kGridX) / viewportW);
    const std::uint32_t cy = std::min(kGridY - 1u, (screenY * kGridY) / viewportH);
    const std::uint32_t cz = std::min(kGridZ - 1u, static_cast<std::uint32_t>(
        std::max(0.0f, std::floor(std::log(depth / safeNear) / logRatio * static_cast<float>(kGridZ)))));

    const ClusterFroxelHeader hdr = headers_[(static_cast<std::size_t>(cz) * kGridY + cy) * kGridX + cx];
    Vec3 sum{0.0f, 0.0f, 0.0f};
    for (std::uint32_t k = 0u; k < hdr.count; ++k) {
        const DynamicPointLight& L = lights_[compactLightIndices_[hdr.offset + k]];
        const Vec3 toL = L.position - worldPos;
        const float dist = length(toL);
        if (dist >= L.radius || dist < 1.0e-4f) continue;
        const Vec3 lDir = toL * (1.0f / dist);

        float coneAtt = 1.0f;
        if (L.spotCosOuter > -0.999f) {
            const float cosTheta = dot(L.spotDirection * -1.0f, lDir);
            coneAtt = smoothstep(L.spotCosOuter, L.spotCosInner, cosTheta);
            if (coneAtt <= 0.0f) continue;
        }

        const float att = std::pow(1.0f - dist / L.radius, 2.0f) * coneAtt;
        const float ndl = smoothstep(-0.15f, 0.35f, dot(worldNormal, lDir));
        sum += L.color * (L.intensity * att * ndl);
    }
    return sum;
}

std::vector<DynamicPointLight> ClusteredLightGrid::generateShrineLanternSwarm(
    std::uint32_t lightCount, float elapsedSeconds) {
    const std::uint32_t count = std::min(lightCount, kMaxDynamicLights);
    std::vector<DynamicPointLight> swarm;
    swarm.reserve(count);

    for (std::uint32_t i = 0u; i < count; ++i) {
        const float fi = static_cast<float>(i);
        const float golden = fi * 2.39996323f;
        const float ringR = 1.35f + 12.5f * std::sqrt((fi + 0.5f) / std::max(1.0f, static_cast<float>(count)));
        const float angle = golden + elapsedSeconds * (0.14f / (1.0f + 0.15f * ringR));
        const float px = std::cos(angle) * ringR;
        const float pz = std::sin(angle) * ringR - 1.5f;
        const float bob = 0.35f + 0.55f * (0.5f + 0.5f * std::sin(fi * 1.73f + elapsedSeconds * 1.9f));

        DynamicPointLight L{};
        L.position = {px, bob + (ringR > 4.2f ? (ringR - 4.2f) * 0.14f : 0.0f), pz};
        L.radius = (i < 16u) ? 2.45f : 1.35f;
        const int palette = static_cast<int>(i % 4u);
        if (palette == 0) L.color = {1.0f, 0.52f, 0.76f};      // Sakura blossom lantern
        else if (palette == 1) L.color = {1.0f, 0.76f, 0.42f}; // Warm shrine paper lantern
        else if (palette == 2) L.color = {0.42f, 0.86f, 1.0f}; // Cyan spirit firefly
        else L.color = {0.78f, 0.58f, 1.0f};                   // Twilight wisteria orb
        L.intensity = (i < 16u) ? 0.52f : 0.24f;
        swarm.push_back(L);
    }
    return swarm;
}

// ============================================================================
// SceneBVH & HybridRayTracer
// ============================================================================
void SceneBVH::clear() {
    tris_.clear();
    triIndices_.clear();
    nodes_.clear();
}

void SceneBVH::appendMesh(const MeshData& mesh, const Mat4& worldMatrix, Vec3 albedoTint, std::uint32_t instanceId,
                          Vec3 emission, float roughness, float metallic, const ImageData* baseTexture,
                          bool useVertexColorAlbedo, float alphaCutoff) {
    for (std::size_t i = 0u; i + 2u < mesh.indices.size(); i += 3u) {
        const Vertex& a = mesh.vertices[mesh.indices[i + 0u]];
        const Vertex& b = mesh.vertices[mesh.indices[i + 1u]];
        const Vertex& c = mesh.vertices[mesh.indices[i + 2u]];
        BVHTriangle t{};
        t.v0 = transformPoint(worldMatrix, {a.position[0], a.position[1], a.position[2]});
        t.v1 = transformPoint(worldMatrix, {b.position[0], b.position[1], b.position[2]});
        t.v2 = transformPoint(worldMatrix, {c.position[0], c.position[1], c.position[2]});
        const Vec3 fn = cross(t.v1 - t.v0, t.v2 - t.v0);
        const float len2 = dot(fn, fn);
        if (len2 < 1.0e-20f) continue;
        t.normal = fn * (1.0f / std::sqrt(len2));
        t.n0 = normalize(transformDirection(worldMatrix, {a.normal[0], a.normal[1], a.normal[2]}));
        t.n1 = normalize(transformDirection(worldMatrix, {b.normal[0], b.normal[1], b.normal[2]}));
        t.n2 = normalize(transformDirection(worldMatrix, {c.normal[0], c.normal[1], c.normal[2]}));
        if (dot(t.n0, t.n0) < 0.2f) t.n0 = t.normal;
        if (dot(t.n1, t.n1) < 0.2f) t.n1 = t.normal;
        if (dot(t.n2, t.n2) < 0.2f) t.n2 = t.normal;

        t.uv0 = {a.uv[0], a.uv[1]};
        t.uv1 = {b.uv[0], b.uv[1]};
        t.uv2 = {c.uv[0], c.uv[1]};
        t.baseTexture = baseTexture;
        t.alphaCutoff = alphaCutoff;

        Vec3 vtxTint{1.0f, 1.0f, 1.0f};
        if (useVertexColorAlbedo && baseTexture == nullptr) {
            vtxTint = {
                (a.color[0] + b.color[0] + c.color[0]) * (1.0f / 3.0f),
                (a.color[1] + b.color[1] + c.color[1]) * (1.0f / 3.0f),
                (a.color[2] + b.color[2] + c.color[2]) * (1.0f / 3.0f)};
        }
        t.albedo = {albedoTint.x * vtxTint.x, albedoTint.y * vtxTint.y, albedoTint.z * vtxTint.z};
        t.emission = emission;
        t.roughness = roughness;
        t.metallic = metallic;
        t.instanceId = instanceId;
        tris_.push_back(t);
    }
}

void SceneBVH::buildSAH() {
    nodes_.clear();
    triIndices_.resize(tris_.size());
    for (std::size_t i = 0u; i < tris_.size(); ++i) triIndices_[i] = static_cast<std::uint32_t>(i);
    if (tris_.empty()) return;

    nodes_.reserve(tris_.size() * 2u);
    BVHNode root{};
    root.leftFirst = 0u;
    root.triCount = static_cast<std::uint32_t>(tris_.size());
    for (const BVHTriangle& t : tris_) {
        root.bounds.expand(t.v0);
        root.bounds.expand(t.v1);
        root.bounds.expand(t.v2);
    }
    root.bounds.min = root.bounds.min - Vec3{1.0e-4f, 1.0e-4f, 1.0e-4f};
    root.bounds.max = root.bounds.max + Vec3{1.0e-4f, 1.0e-4f, 1.0e-4f};
    nodes_.push_back(root);
    subdivideNode(0u, 0);
}

void SceneBVH::subdivideNode(std::uint32_t nodeIdx, int depth) {
    BVHNode node = nodes_[nodeIdx];
    if (node.triCount <= 4u || depth >= 22) return;

    int bestAxis = -1;
    float bestSplitPos = 0.0f;
    float bestCost = static_cast<float>(node.triCount) * node.bounds.surfaceArea();

    AABB centroidBounds{};
    for (std::uint32_t i = 0u; i < node.triCount; ++i) {
        const BVHTriangle& t = tris_[triIndices_[node.leftFirst + i]];
        centroidBounds.expand((t.v0 + t.v1 + t.v2) * (1.0f / 3.0f));
    }

    constexpr int kBins = 12;
    struct Bin { AABB bounds{}; std::uint32_t count{0}; };

    for (int axis = 0; axis < 3; ++axis) {
        const float cMin = (axis == 0) ? centroidBounds.min.x : (axis == 1 ? centroidBounds.min.y : centroidBounds.min.z);
        const float cMax = (axis == 0) ? centroidBounds.max.x : (axis == 1 ? centroidBounds.max.y : centroidBounds.max.z);
        if (cMax - cMin < 1.0e-5f) continue;

        std::array<Bin, kBins> bins{};
        const float scale = static_cast<float>(kBins) / (cMax - cMin);
        for (std::uint32_t i = 0u; i < node.triCount; ++i) {
            const BVHTriangle& t = tris_[triIndices_[node.leftFirst + i]];
            const Vec3 c = (t.v0 + t.v1 + t.v2) * (1.0f / 3.0f);
            const float cv = (axis == 0) ? c.x : (axis == 1 ? c.y : c.z);
            const int b = std::clamp(static_cast<int>((cv - cMin) * scale), 0, kBins - 1);
            ++bins[static_cast<std::size_t>(b)].count;
            bins[static_cast<std::size_t>(b)].bounds.expand(t.v0);
            bins[static_cast<std::size_t>(b)].bounds.expand(t.v1);
            bins[static_cast<std::size_t>(b)].bounds.expand(t.v2);
        }

        std::array<float, kBins - 1> leftArea{}, rightArea{};
        std::array<std::uint32_t, kBins - 1> leftCount{}, rightCount{};
        AABB lBox{}, rBox{};
        std::uint32_t lSum = 0u, rSum = 0u;
        for (int i = 0; i < kBins - 1; ++i) {
            lSum += bins[static_cast<std::size_t>(i)].count;
            leftCount[static_cast<std::size_t>(i)] = lSum;
            if (bins[static_cast<std::size_t>(i)].count > 0u) lBox.expand(bins[static_cast<std::size_t>(i)].bounds);
            leftArea[static_cast<std::size_t>(i)] = lBox.surfaceArea();

            const int ri = kBins - 1 - i;
            rSum += bins[static_cast<std::size_t>(ri)].count;
            rightCount[static_cast<std::size_t>(kBins - 2 - i)] = rSum;
            if (bins[static_cast<std::size_t>(ri)].count > 0u) rBox.expand(bins[static_cast<std::size_t>(ri)].bounds);
            rightArea[static_cast<std::size_t>(kBins - 2 - i)] = rBox.surfaceArea();
        }

        const float step = (cMax - cMin) / static_cast<float>(kBins);
        for (int i = 0; i < kBins - 1; ++i) {
            if (leftCount[static_cast<std::size_t>(i)] == 0u || rightCount[static_cast<std::size_t>(i)] == 0u) continue;
            const float cost = static_cast<float>(leftCount[static_cast<std::size_t>(i)]) * leftArea[static_cast<std::size_t>(i)] +
                               static_cast<float>(rightCount[static_cast<std::size_t>(i)]) * rightArea[static_cast<std::size_t>(i)];
            if (cost < bestCost) {
                bestCost = cost;
                bestAxis = axis;
                bestSplitPos = cMin + step * static_cast<float>(i + 1);
            }
        }
    }

    if (bestAxis == -1) return;

    int i = static_cast<int>(node.leftFirst);
    int j = i + static_cast<int>(node.triCount) - 1;
    while (i <= j) {
        const BVHTriangle& t = tris_[triIndices_[static_cast<std::size_t>(i)]];
        const Vec3 c = (t.v0 + t.v1 + t.v2) * (1.0f / 3.0f);
        const float cv = (bestAxis == 0) ? c.x : (bestAxis == 1 ? c.y : c.z);
        if (cv < bestSplitPos) {
            ++i;
        } else {
            std::swap(triIndices_[static_cast<std::size_t>(i)], triIndices_[static_cast<std::size_t>(j)]);
            --j;
        }
    }

    const std::uint32_t leftCnt = static_cast<std::uint32_t>(i) - node.leftFirst;
    if (leftCnt == 0u || leftCnt == node.triCount) return;

    const std::uint32_t leftChildIdx = static_cast<std::uint32_t>(nodes_.size());
    BVHNode leftChild{}, rightChild{};
    leftChild.leftFirst = node.leftFirst;
    leftChild.triCount = leftCnt;
    rightChild.leftFirst = static_cast<std::uint32_t>(i);
    rightChild.triCount = node.triCount - leftCnt;

    for (std::uint32_t k = 0u; k < leftChild.triCount; ++k) {
        const BVHTriangle& t = tris_[triIndices_[leftChild.leftFirst + k]];
        leftChild.bounds.expand(t.v0); leftChild.bounds.expand(t.v1); leftChild.bounds.expand(t.v2);
    }
    leftChild.bounds.min = leftChild.bounds.min - Vec3{1.0e-4f, 1.0e-4f, 1.0e-4f};
    leftChild.bounds.max = leftChild.bounds.max + Vec3{1.0e-4f, 1.0e-4f, 1.0e-4f};
    for (std::uint32_t k = 0u; k < rightChild.triCount; ++k) {
        const BVHTriangle& t = tris_[triIndices_[rightChild.leftFirst + k]];
        rightChild.bounds.expand(t.v0); rightChild.bounds.expand(t.v1); rightChild.bounds.expand(t.v2);
    }
    rightChild.bounds.min = rightChild.bounds.min - Vec3{1.0e-4f, 1.0e-4f, 1.0e-4f};
    rightChild.bounds.max = rightChild.bounds.max + Vec3{1.0e-4f, 1.0e-4f, 1.0e-4f};

    nodes_[nodeIdx].leftFirst = leftChildIdx;
    nodes_[nodeIdx].triCount = 0u;
    nodes_.push_back(leftChild);
    nodes_.push_back(rightChild);

    subdivideNode(leftChildIdx, depth + 1);
    subdivideNode(leftChildIdx + 1u, depth + 1);
}

RayHit SceneBVH::raycastClosest(const Ray& ray) const noexcept {
    RayHit best{};
    best.t = ray.tMax;
    if (nodes_.empty()) return best;

    const Vec3 invDir{
        1.0f / (std::abs(ray.direction.x) > 1.0e-8f ? ray.direction.x : (ray.direction.x >= 0.0f ? 1.0e-8f : -1.0e-8f)),
        1.0f / (std::abs(ray.direction.y) > 1.0e-8f ? ray.direction.y : (ray.direction.y >= 0.0f ? 1.0e-8f : -1.0e-8f)),
        1.0f / (std::abs(ray.direction.z) > 1.0e-8f ? ray.direction.z : (ray.direction.z >= 0.0f ? 1.0e-8f : -1.0e-8f))};

    std::array<std::uint32_t, 64> stack{};
    int sp = 0;
    stack[static_cast<std::size_t>(sp++)] = 0u;

    while (sp > 0) {
        const BVHNode& nd = nodes_[stack[static_cast<std::size_t>(--sp)]];
        if (!intersectRayAABB(ray, invDir, nd.bounds, best.t)) continue;
        if (nd.triCount > 0u) {
            for (std::uint32_t i = 0u; i < nd.triCount; ++i) {
                const std::uint32_t tIdx = triIndices_[nd.leftFirst + i];
                float hitT = best.t, hitU = 0.0f, hitV = 0.0f;
                if (intersectMöllerTrumbore(ray, tris_[tIdx], best.t, hitT, hitU, hitV)) {
                    const BVHTriangle& tri = tris_[tIdx];
                    const float w0 = 1.0f - hitU - hitV;
                    Vec3 sampledAlbedo = tri.albedo;
                    if (tri.baseTexture != nullptr) {
                        const float u = tri.uv0.x * w0 + tri.uv1.x * hitU + tri.uv2.x * hitV;
                        const float v = tri.uv0.y * w0 + tri.uv1.y * hitU + tri.uv2.y * hitV;
                        const Vec4 tex = sampleImageBilinearLinear(tri.baseTexture, u, v);
                        if (tri.alphaCutoff > 0.0f && tex.w < tri.alphaCutoff) {
                            continue;
                        }
                        sampledAlbedo = {tri.albedo.x * tex.x, tri.albedo.y * tex.y, tri.albedo.z * tex.z};
                    }
                    best.hit = true;
                    best.t = hitT;
                    best.position = ray.origin + ray.direction * hitT;
                    best.normal = normalize(tri.n0 * w0 + tri.n1 * hitU + tri.n2 * hitV);
                    if (dot(best.normal, ray.direction) > 0.0f) {
                        best.normal = best.normal * -1.0f;
                    }
                    best.baseColor = sampledAlbedo;
                    best.emission = tri.emission;
                    best.roughness = tri.roughness;
                    best.metallic = tri.metallic;
                    best.entityOrInstanceId = tri.instanceId;
                    best.triangleIndex = tIdx;
                }
            }
        } else if (sp + 2 <= static_cast<int>(stack.size())) {
            stack[static_cast<std::size_t>(sp++)] = nd.leftFirst + 1u;
            stack[static_cast<std::size_t>(sp++)] = nd.leftFirst;
        }
    }
    return best;
}

bool SceneBVH::raycastAny(const Ray& ray) const noexcept {
    if (nodes_.empty()) return false;
    const Vec3 invDir{
        1.0f / (std::abs(ray.direction.x) > 1.0e-8f ? ray.direction.x : 1.0e-8f),
        1.0f / (std::abs(ray.direction.y) > 1.0e-8f ? ray.direction.y : 1.0e-8f),
        1.0f / (std::abs(ray.direction.z) > 1.0e-8f ? ray.direction.z : 1.0e-8f)};

    std::array<std::uint32_t, 64> stack{};
    int sp = 0;
    stack[static_cast<std::size_t>(sp++)] = 0u;

    while (sp > 0) {
        const BVHNode& nd = nodes_[stack[static_cast<std::size_t>(--sp)]];
        if (!intersectRayAABB(ray, invDir, nd.bounds, ray.tMax)) continue;
        if (nd.triCount > 0u) {
            for (std::uint32_t i = 0u; i < nd.triCount; ++i) {
                float hitT = ray.tMax, u = 0.0f, v = 0.0f;
                const BVHTriangle& tri = tris_[triIndices_[nd.leftFirst + i]];
                if (intersectMöllerTrumbore(ray, tri, ray.tMax, hitT, u, v)) {
                    if (tri.baseTexture != nullptr && tri.alphaCutoff > 0.0f) {
                        const float w0 = 1.0f - u - v;
                        const float tu = tri.uv0.x * w0 + tri.uv1.x * u + tri.uv2.x * v;
                        const float tv = tri.uv0.y * w0 + tri.uv1.y * u + tri.uv2.y * v;
                        if (sampleImageBilinearLinear(tri.baseTexture, tu, tv).w < tri.alphaCutoff) {
                            continue;
                        }
                    }
                    return true;
                }
            }
        } else if (sp + 2 <= static_cast<int>(stack.size())) {
            stack[static_cast<std::size_t>(sp++)] = nd.leftFirst + 1u;
            stack[static_cast<std::size_t>(sp++)] = nd.leftFirst;
        }
    }
    return false;
}

float SceneBVH::traceSoftSunShadow(Vec3 worldPos, Vec3 worldNormal, Vec3 sunDirUnit,
                                   float sunAngularRadius, std::uint32_t sampleSeed, int rays) const noexcept {
    if (empty() || rays <= 0) return 1.0f;
    Vec3 t1{}, t2{};
    buildOrthonormalBasis(sunDirUnit, t1, t2);
    const Vec3 origin = worldPos + worldNormal * 0.012f;
    int unoccluded = 0;
    std::uint32_t rng = sampleSeed;
    for (int r = 0; r < rays; ++r) {
        const float u1 = hashFloat01(rng);
        const float u2 = hashFloat01(rng);
        const float rad = std::sqrt(u1) * sunAngularRadius;
        const float phi = 2.0f * kPi * u2;
        const Vec3 dir = normalize(sunDirUnit + t1 * (std::cos(phi) * rad) + t2 * (std::sin(phi) * rad));
        Ray shadowRay{origin, dir, 0.01f, 35.0f};
        if (!raycastAny(shadowRay)) ++unoccluded;
    }
    return static_cast<float>(unoccluded) / static_cast<float>(rays);
}

float SceneBVH::traceAmbientOcclusion(Vec3 worldPos, Vec3 worldNormal, float radiusMeters,
                                      std::uint32_t sampleSeed, int rays) const noexcept {
    if (empty() || rays <= 0) return 1.0f;
    Vec3 t1{}, t2{};
    buildOrthonormalBasis(worldNormal, t1, t2);
    const Vec3 origin = worldPos + worldNormal * 0.015f;
    int clearRays = 0;
    std::uint32_t rng = sampleSeed ^ 0x9E3779B9u;
    for (int r = 0; r < rays; ++r) {
        const float u1 = hashFloat01(rng);
        const float u2 = hashFloat01(rng);
        const float rDisk = std::sqrt(u1);
        const float phi = 2.0f * kPi * u2;
        const float z = std::sqrt(std::max(0.0f, 1.0f - u1));
        const Vec3 dir = normalize(t1 * (rDisk * std::cos(phi)) + t2 * (rDisk * std::sin(phi)) + worldNormal * z);
        Ray aoRay{origin, dir, 0.01f, radiusMeters};
        if (!raycastAny(aoRay)) ++clearRays;
    }
    return static_cast<float>(clearRays) / static_cast<float>(rays);
}

bool SceneBVH::traceGlossyReflection(Vec3 worldPos, Vec3 reflectDir, float maxDist,
                                     Vec3& outReflectedColor, float& outHitDist) const noexcept {
    if (empty()) return false;
    Ray reflRay{worldPos + Vec3{0.0f, 0.015f, 0.0f}, reflectDir, 0.02f, maxDist};
    const RayHit h = raycastClosest(reflRay);
    if (!h.hit) return false;
    outReflectedColor = h.baseColor + h.emission;
    outHitDist = h.t;
    return true;
}

Ray SceneBVH::unprojectScreenRay(float mouseX, float mouseY, float viewportW, float viewportH,
                                 const Mat4& invViewProj) noexcept {
    const float ndcX = (mouseX / std::max(viewportW, 1.0f)) * 2.0f - 1.0f;
    const float ndcY = (mouseY / std::max(viewportH, 1.0f)) * 2.0f - 1.0f;

    const Vec4 nearClip = invViewProj * Vec4{ndcX, ndcY, 0.0f, 1.0f};
    const Vec4 farClip  = invViewProj * Vec4{ndcX, ndcY, 1.0f, 1.0f};
    const Vec3 nearW = Vec3{nearClip.x, nearClip.y, nearClip.z} * (1.0f / std::max(std::abs(nearClip.w), 1.0e-7f));
    const Vec3 farW  = Vec3{farClip.x, farClip.y, farClip.z} * (1.0f / std::max(std::abs(farClip.w), 1.0e-7f));

    Ray r{};
    r.origin = nearW;
    r.direction = normalize(farW - nearW);
    r.tMin = 0.01f;
    r.tMax = 500.0f;
    return r;
}

} // namespace sakura
