#pragma once

#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace sakura {

// ============================================================================
// 1. Multi-Threaded JobSystem (mirrors Wicked Engine wi::jobsystem)
// ============================================================================
struct JobContext {
    std::atomic<int> counter{0};
};

class JobSystem {
public:
    explicit JobSystem(std::uint32_t workerCount = 2u);
    ~JobSystem();

    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    void execute(JobContext& ctx, std::function<void()> task);
    void dispatch(JobContext& ctx, std::uint32_t jobCount, std::uint32_t groupSize,
                  std::function<void(std::uint32_t jobIndex)> kernel);
    void wait(const JobContext& ctx);
    void parallelFor(std::uint32_t jobCount, std::uint32_t groupSize,
                     std::function<void(std::uint32_t jobIndex)> kernel) {
        JobContext ctx{};
        dispatch(ctx, jobCount, groupSize, std::move(kernel));
        wait(ctx);
    }
    bool isBusy(const JobContext& ctx) const noexcept { return ctx.counter.load(std::memory_order_acquire) > 0; }
    std::uint32_t workerCount() const noexcept { return static_cast<std::uint32_t>(workers_.size()); }

private:
    void workerLoop();

    std::vector<std::thread> workers_;
    std::mutex queueMutex_;
    std::condition_variable wakeCv_;
    std::condition_variable doneCv_;
    std::deque<std::function<void()>> queue_;
    bool stop_{false};
};

// ============================================================================
// 2. Multi-Biome Chunked Highland Terrain + Distance LOD Simplification
// ============================================================================
struct TerrainChunk {
    int chunkX{0};
    int chunkZ{0};
    int currentLod{0}; // 0 = 33x33, 1 = 17x17, 2 = 9x9
    Vec3 worldCenter{};
    bool resident{false};
    MeshData mesh{};
};

struct TerrainStreamingTelemetry {
    std::uint32_t totalChunks{0};
    std::uint32_t residentChunks{0};
    std::uint32_t lod0Count{0};
    std::uint32_t lod1Count{0};
    std::uint32_t lod2Count{0};
    std::size_t streamedVertices{0};
    std::size_t streamedTriangles{0};
};

class TerrainWorld {
public:
    float chunkSizeMeters{8.0f};
    int gridHalfExtent{2}; // [-2..+1] -> 4x4 = 16 chunks (32m x 32m world)

    static float sampleHeight(float worldX, float worldZ) noexcept;
    static Vec3 sampleNormal(float worldX, float worldZ) noexcept;
    static Vec3 sampleBiomeSplatAlbedo(float worldX, float worldZ, float height, Vec3 normal) noexcept;

    // Streams chunks & rebuilds LOD meshes asynchronously using JobSystem around cameraWorldPos
    void updateStreaming(Vec3 cameraWorldPos, JobSystem& jobs);

    // Merges resident chunks into a single world-space MeshData for rendering / Jolt Physics / NavMesh
    MeshData buildCombinedResidentMesh() const;

    const std::vector<TerrainChunk>& chunks() const noexcept { return chunks_; }
    TerrainStreamingTelemetry telemetry() const noexcept { return stats_; }

private:
    static MeshData generateChunkMesh(int cx, int cz, float chunkSize, int lod);

    std::vector<TerrainChunk> chunks_;
    TerrainStreamingTelemetry stats_{};
};

// ============================================================================
// 3. Asynchronous Asset & Mip Residency Streamer
// ============================================================================
enum class AssetResidency : std::uint8_t {
    Unloaded = 0,
    Queued = 1,
    Streaming = 2,
    Resident = 3
};

struct StreamedAssetRecord {
    std::string virtualPath;
    std::size_t byteBudget{0};
    std::uint32_t activeMipBias{3}; // starts at coarse mip 3 -> streams up to mip 0!
    AssetResidency state{AssetResidency::Unloaded};
};

class AsyncAssetStreamer {
public:
    std::uint32_t registerStreamableAsset(const std::string& virtualPath, std::size_t byteSize);
    void requestHighResResidency(std::uint32_t assetHandle, JobSystem& jobs);
    void pumpCompletedUploads();

    AssetResidency residency(std::uint32_t assetHandle) const noexcept;
    std::size_t residentBytes() const noexcept { return residentBytes_; }
    const std::vector<StreamedAssetRecord>& assets() const noexcept { return assets_; }

private:
    mutable std::mutex mtx_;
    std::vector<StreamedAssetRecord> assets_;
    std::size_t residentBytes_{0};
};

} // namespace sakura
