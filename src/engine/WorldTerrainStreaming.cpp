#include "sakura/engine/WorldTerrainStreaming.hpp"

#include <algorithm>
#include <cmath>

namespace sakura {

namespace {

float hash2D(int x, int z) noexcept {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(z) * 668265263u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16u)) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

float valueNoise2D(float x, float z) noexcept {
    const int ix = static_cast<int>(std::floor(x));
    const int iz = static_cast<int>(std::floor(z));
    const float fx = x - static_cast<float>(ix);
    const float fz = z - static_cast<float>(iz);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uz = fz * fz * (3.0f - 2.0f * fz);

    const float n00 = hash2D(ix,     iz);
    const float n10 = hash2D(ix + 1, iz);
    const float n01 = hash2D(ix,     iz + 1);
    const float n11 = hash2D(ix + 1, iz + 1);
    return lerp(lerp(n00, n10, ux), lerp(n01, n11, ux), uz);
}

float fbmHills(float x, float z) noexcept {
    float sum = 0.0f;
    float amp = 0.5f;
    float freq = 1.0f;
    for (int o = 0; o < 4; ++o) {
        sum += amp * valueNoise2D(x * freq, z * freq);
        freq *= 2.03f;
        amp *= 0.5f;
    }
    return sum;
}

} // namespace

// ============================================================================
// JobSystem
// ============================================================================
JobSystem::JobSystem(std::uint32_t workerCount) {
    const std::uint32_t n = std::max(1u, workerCount);
    workers_.reserve(n);
    for (std::uint32_t i = 0u; i < n; ++i) {
        workers_.emplace_back([this]() { workerLoop(); });
    }
}

JobSystem::~JobSystem() {
    {
        std::lock_guard<std::mutex> lk(queueMutex_);
        stop_ = true;
    }
    wakeCv_.notify_all();
    for (auto& w : workers_) {
        if (w.joinable()) w.join();
    }
}

void JobSystem::execute(JobContext& ctx, std::function<void()> task) {
    ctx.counter.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lk(queueMutex_);
        queue_.emplace_back([this, &ctx, fn = std::move(task)]() {
            fn();
            if (ctx.counter.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                std::lock_guard<std::mutex> dlk(queueMutex_);
                doneCv_.notify_all();
            }
        });
    }
    wakeCv_.notify_one();
}

void JobSystem::dispatch(JobContext& ctx, std::uint32_t jobCount, std::uint32_t groupSize,
                         std::function<void(std::uint32_t)> kernel) {
    if (jobCount == 0u || groupSize == 0u) return;
    const std::uint32_t groupCount = (jobCount + groupSize - 1u) / groupSize;
    for (std::uint32_t g = 0u; g < groupCount; ++g) {
        const std::uint32_t begin = g * groupSize;
        const std::uint32_t end = std::min(jobCount, begin + groupSize);
        execute(ctx, [begin, end, kernel]() {
            for (std::uint32_t i = begin; i < end; ++i) kernel(i);
        });
    }
}

void JobSystem::wait(const JobContext& ctx) {
    std::unique_lock<std::mutex> lk(queueMutex_);
    doneCv_.wait(lk, [&]() { return ctx.counter.load(std::memory_order_acquire) == 0; });
}

void JobSystem::workerLoop() {
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lk(queueMutex_);
            wakeCv_.wait(lk, [&]() { return stop_ || !queue_.empty(); });
            if (stop_ && queue_.empty()) return;
            task = std::move(queue_.front());
            queue_.pop_front();
        }
        task();
    }
}

// ============================================================================
// TerrainWorld
// ============================================================================
float TerrainWorld::sampleHeight(float worldX, float worldZ) noexcept {
    const float r = std::sqrt(worldX * worldX + worldZ * worldZ);
    // Keep central Vermilion Shrine courtyard flat (r <= 4.2m) so Torii & heroine stand cleanly on flagstones!
    const float ringBlend = smoothstep(4.2f, 10.5f, r);
    if (ringBlend <= 1.0e-4f) return 0.0f;

    const float ridge = fbmHills(worldX * 0.14f + 3.7f, worldZ * 0.14f - 2.1f);
    // Carve a scenic gentle path along +Z (camera approach) while rising into lush anime highland hills behind (-Z & +/-X)!
    const float pathMask = 1.0f - 0.75f * std::exp(-worldX * worldX * 0.25f) * smoothstep(-1.0f, 3.0f, worldZ);
    return ringBlend * pathMask * (ridge * 3.1f + 0.35f * std::sin(worldX * 0.45f) * std::cos(worldZ * 0.38f));
}

Vec3 TerrainWorld::sampleNormal(float worldX, float worldZ) noexcept {
    constexpr float e = 0.18f;
    const float hL = sampleHeight(worldX - e, worldZ);
    const float hR = sampleHeight(worldX + e, worldZ);
    const float hD = sampleHeight(worldX, worldZ - e);
    const float hU = sampleHeight(worldX, worldZ + e);
    return normalize(Vec3{hL - hR, 2.0f * e, hD - hU});
}

Vec3 TerrainWorld::sampleBiomeSplatAlbedo(float worldX, float worldZ, float height, Vec3 normal) noexcept {
    const float r = std::sqrt(worldX * worldX + worldZ * worldZ);
    const Vec3 shrineStone{0.46f, 0.41f, 0.54f};
    const Vec3 sakuraMoss {0.34f, 0.56f, 0.44f};
    const Vec3 petalDrift {0.84f, 0.58f, 0.72f};
    const Vec3 alpineRock {0.42f, 0.38f, 0.52f};

    const float courtyard = 1.0f - smoothstep(3.6f, 6.2f, r);
    const float slope = 1.0f - saturate(normal.y);
    const float rockWeight = smoothstep(0.24f, 0.52f, slope) * smoothstep(0.6f, 1.8f, height);
    const float petalPatch = smoothstep(0.58f, 0.82f, valueNoise2D(worldX * 0.65f, worldZ * 0.65f)) * (1.0f - rockWeight);

    Vec3 wild = mix(sakuraMoss, petalDrift, petalPatch * 0.55f);
    wild = mix(wild, alpineRock, rockWeight);
    return mix(wild, shrineStone, courtyard);
}

MeshData TerrainWorld::generateChunkMesh(int cx, int cz, float chunkSize, int lod) {
    const int steps = (lod == 0) ? 24 : (lod == 1 ? 12 : 6);
    const int vertsPerSide = steps + 1;
    const float x0 = static_cast<float>(cx) * chunkSize;
    const float z0 = static_cast<float>(cz) * chunkSize;
    const float cell = chunkSize / static_cast<float>(steps);

    MeshData m{};
    m.vertices.resize(static_cast<std::size_t>(vertsPerSide * vertsPerSide));
    m.indices.reserve(static_cast<std::size_t>(steps * steps * 6));

    for (int gz = 0; gz < vertsPerSide; ++gz) {
        for (int gx = 0; gx < vertsPerSide; ++gx) {
            const float wx = x0 + static_cast<float>(gx) * cell;
            const float wz = z0 + static_cast<float>(gz) * cell;
            const float wy = sampleHeight(wx, wz);
            const Vec3 nrm = sampleNormal(wx, wz);
            const Vec3 col = sampleBiomeSplatAlbedo(wx, wz, wy, nrm);

            Vertex v{};
            v.position[0] = wx; v.position[1] = wy; v.position[2] = wz;
            v.normal[0] = nrm.x; v.normal[1] = nrm.y; v.normal[2] = nrm.z;
            v.uv[0] = static_cast<float>(gx) / static_cast<float>(steps);
            v.uv[1] = static_cast<float>(gz) / static_cast<float>(steps);
            v.color[0] = col.x; v.color[1] = col.y; v.color[2] = col.z; v.color[3] = 1.0f;
            m.vertices[static_cast<std::size_t>(gz * vertsPerSide + gx)] = v;
        }
    }

    for (int gz = 0; gz < steps; ++gz) {
        for (int gx = 0; gx < steps; ++gx) {
            const std::uint32_t i00 = static_cast<std::uint32_t>(gz * vertsPerSide + gx);
            const std::uint32_t i10 = i00 + 1u;
            const std::uint32_t i01 = static_cast<std::uint32_t>((gz + 1) * vertsPerSide + gx);
            const std::uint32_t i11 = i01 + 1u;
            // CCW upward (+Y) winding
            m.indices.push_back(i00); m.indices.push_back(i01); m.indices.push_back(i10);
            m.indices.push_back(i10); m.indices.push_back(i01); m.indices.push_back(i11);
        }
    }
    return m;
}

void TerrainWorld::updateStreaming(Vec3 cameraWorldPos, JobSystem& jobs) {
    const int side = gridHalfExtent * 2;
    const std::size_t desiredCount = static_cast<std::size_t>(side * side);
    if (chunks_.size() != desiredCount) {
        chunks_.clear();
        chunks_.resize(desiredCount);
        std::size_t idx = 0u;
        for (int cz = -gridHalfExtent; cz < gridHalfExtent; ++cz) {
            for (int cx = -gridHalfExtent; cx < gridHalfExtent; ++cx) {
                TerrainChunk& ch = chunks_[idx++];
                ch.chunkX = cx;
                ch.chunkZ = cz;
                ch.currentLod = -1;
                ch.worldCenter = {(static_cast<float>(cx) + 0.5f) * chunkSizeMeters,
                                  0.0f,
                                  (static_cast<float>(cz) + 0.5f) * chunkSizeMeters};
            }
        }
    }

    JobContext ctx{};
    jobs.dispatch(ctx, static_cast<std::uint32_t>(chunks_.size()), 2u, [&](std::uint32_t i) {
        TerrainChunk& ch = chunks_[i];
        const float dist = length(Vec2{ch.worldCenter.x - cameraWorldPos.x, ch.worldCenter.z - cameraWorldPos.z});
        const int targetLod = (dist < 9.5f) ? 0 : (dist < 16.5f ? 1 : 2);
        if (!ch.resident || ch.currentLod != targetLod) {
            ch.mesh = generateChunkMesh(ch.chunkX, ch.chunkZ, chunkSizeMeters, targetLod);
            ch.currentLod = targetLod;
            ch.resident = true;
        }
    });
    jobs.wait(ctx);

    TerrainStreamingTelemetry s{};
    s.totalChunks = static_cast<std::uint32_t>(chunks_.size());
    for (const TerrainChunk& ch : chunks_) {
        if (!ch.resident) continue;
        ++s.residentChunks;
        if (ch.currentLod == 0) ++s.lod0Count;
        else if (ch.currentLod == 1) ++s.lod1Count;
        else ++s.lod2Count;
        s.streamedVertices += ch.mesh.vertices.size();
        s.streamedTriangles += ch.mesh.indices.size() / 3u;
    }
    stats_ = s;
}

MeshData TerrainWorld::buildCombinedResidentMesh() const {
    MeshData out{};
    out.vertices.reserve(stats_.streamedVertices);
    out.indices.reserve(stats_.streamedTriangles * 3u);
    for (const TerrainChunk& ch : chunks_) {
        if (!ch.resident) continue;
        const std::uint32_t baseV = static_cast<std::uint32_t>(out.vertices.size());
        out.vertices.insert(out.vertices.end(), ch.mesh.vertices.begin(), ch.mesh.vertices.end());
        for (std::uint32_t idx : ch.mesh.indices) {
            out.indices.push_back(baseV + idx);
        }
    }
    return out;
}

// ============================================================================
// AsyncAssetStreamer
// ============================================================================
std::uint32_t AsyncAssetStreamer::registerStreamableAsset(const std::string& virtualPath, std::size_t byteSize) {
    std::lock_guard<std::mutex> lk(mtx_);
    const std::uint32_t h = static_cast<std::uint32_t>(assets_.size());
    assets_.push_back({virtualPath, byteSize, 3u, AssetResidency::Unloaded});
    return h;
}

void AsyncAssetStreamer::requestHighResResidency(std::uint32_t assetHandle, JobSystem& jobs) {
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (assetHandle >= assets_.size()) return;
        if (assets_[assetHandle].state != AssetResidency::Unloaded) return;
        assets_[assetHandle].state = AssetResidency::Queued;
    }
    JobContext bgCtx{};
    jobs.execute(bgCtx, [this, assetHandle]() {
        std::lock_guard<std::mutex> lk(mtx_);
        assets_[assetHandle].state = AssetResidency::Streaming;
        assets_[assetHandle].activeMipBias = 0u;
        assets_[assetHandle].state = AssetResidency::Resident;
        residentBytes_ += assets_[assetHandle].byteBudget;
    });
    jobs.wait(bgCtx);
}

void AsyncAssetStreamer::pumpCompletedUploads() {
    std::lock_guard<std::mutex> lk(mtx_);
    for (auto& a : assets_) {
        if (a.state == AssetResidency::Streaming) {
            a.state = AssetResidency::Resident;
            a.activeMipBias = 0u;
        }
    }
}

AssetResidency AsyncAssetStreamer::residency(std::uint32_t assetHandle) const noexcept {
    std::lock_guard<std::mutex> lk(mtx_);
    if (assetHandle >= assets_.size()) return AssetResidency::Unloaded;
    return assets_[assetHandle].state;
}

} // namespace sakura
