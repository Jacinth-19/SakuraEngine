#pragma once

#include "sakura/engine/ShaderGraph.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#ifdef TRACY_ENABLE
#include <tracy/Tracy.hpp>
#endif

namespace sakura {

// ============================================================================
// 1. Real Tracy Profiler + In-Editor Flamegraph & Frame-Time Ring Buffer
// ============================================================================
struct ProfileZoneEvent {
    std::string name;
    std::uint32_t colorRGB{0xF25C93u};
    std::uint32_t depth{0u};
    double startOffsetMs{0.0};
    double durationMs{0.0};
};

struct ProfileFrameSnapshot {
    std::uint64_t frameIndex{0u};
    double totalFrameMs{0.0};
    std::vector<ProfileZoneEvent> zones;
};

class SakuraFrameProfiler {
public:
    static constexpr std::size_t kHistoryFrames = 120u;

    static SakuraFrameProfiler& instance() noexcept;

    void beginFrame() noexcept;
    void endFrame() noexcept;

    std::uint32_t pushZone(const char* name, std::uint32_t colorRGB) noexcept;
    void popZone(std::uint32_t slotIndex, std::chrono::steady_clock::time_point t0) noexcept;

    void recordPlot(const char* plotName, double value) noexcept;

    ProfileFrameSnapshot latestCompletedFrame() const;
    std::array<float, kHistoryFrames> frameTimeHistoryMs(std::size_t& outCursor) const noexcept;
    double smoothedFps() const noexcept;
    bool tracySocketCompiled() const noexcept {
#ifdef TRACY_ENABLE
        return true;
#else
        return false;
#endif
    }

private:
    SakuraFrameProfiler() = default;

    mutable std::mutex mutex_;
    std::uint64_t frameCounter_{0u};
    std::chrono::steady_clock::time_point frameStart_{std::chrono::steady_clock::now()};
    std::uint32_t currentDepth_{0u};
    std::vector<ProfileZoneEvent> activeZones_;
    ProfileFrameSnapshot lastCompleted_{};
    std::array<float, kHistoryFrames> historyMs_{};
    std::size_t historyWrite_{0u};
    double emaFrameMs_{16.67};
};

class SakuraScopedZone {
public:
    SakuraScopedZone(const char* name, std::uint32_t colorRGB) noexcept
        : t0_(std::chrono::steady_clock::now()),
          slot_(SakuraFrameProfiler::instance().pushZone(name, colorRGB)) {}

    ~SakuraScopedZone() noexcept {
        SakuraFrameProfiler::instance().popZone(slot_, t0_);
    }

    SakuraScopedZone(const SakuraScopedZone&) = delete;
    SakuraScopedZone& operator=(const SakuraScopedZone&) = delete;

private:
    std::chrono::steady_clock::time_point t0_;
    std::uint32_t slot_{0u};
};

#define SAKURA_CONCAT_INNER(a, b) a##b
#define SAKURA_CONCAT(a, b) SAKURA_CONCAT_INNER(a, b)

#ifdef TRACY_ENABLE
#define SAKURA_PROFILE_SCOPE(nameLiteral, colorHex) \
    ZoneScopedNC(nameLiteral, colorHex);            \
    ::sakura::SakuraScopedZone SAKURA_CONCAT(_sakuraZone_, __LINE__)(nameLiteral, colorHex)
#define SAKURA_PROFILE_FRAME_BEGIN() ::sakura::SakuraFrameProfiler::instance().beginFrame()
#define SAKURA_PROFILE_FRAME_END()                  \
    do {                                            \
        ::sakura::SakuraFrameProfiler::instance().endFrame(); \
        FrameMark;                                  \
    } while (0)
#define SAKURA_PROFILE_PLOT(nameLiteral, valDouble) \
    do {                                            \
        TracyPlot(nameLiteral, static_cast<double>(valDouble)); \
        ::sakura::SakuraFrameProfiler::instance().recordPlot(nameLiteral, static_cast<double>(valDouble)); \
    } while (0)
#else
#define SAKURA_PROFILE_SCOPE(nameLiteral, colorHex) \
    ::sakura::SakuraScopedZone SAKURA_CONCAT(_sakuraZone_, __LINE__)(nameLiteral, colorHex)
#define SAKURA_PROFILE_FRAME_BEGIN() ::sakura::SakuraFrameProfiler::instance().beginFrame()
#define SAKURA_PROFILE_FRAME_END()   ::sakura::SakuraFrameProfiler::instance().endFrame()
#define SAKURA_PROFILE_PLOT(nameLiteral, valDouble) \
    ::sakura::SakuraFrameProfiler::instance().recordPlot(nameLiteral, static_cast<double>(valDouble))
#endif

// ============================================================================
// 2. YAML-CPP Serialization for ShaderGraph & Game Chapters / Inventory / Settings
// ============================================================================
struct ChapterBriefInfo {
    std::string chapterCode{"ACT I // CH.01"};
    std::string title{"Vermilion Torii Highlands"};
    std::string subtitle{"Awakening of the Crimson Spirit Blade"};
    std::string bossIntel{"Guardian Construct: Astral Komainu (Lv.48)"};
    std::string weatherTime{"Sakura Twilight // Wind 1.8 m/s"};
    std::string objectiveBrief{"Purify the three Torii wards, intercept the Astral Komainu vanguard, and stabilize the Dragon Vein leyline."};
    std::string clearReward{"+1,800 Spirit Crysts  |  Relic: Celestial Hairpin"};
    int recommendedLevel{45};
    bool unlocked{true};
    bool cleared{true};
};

struct InventoryItemEntry {
    std::string id{"katana_sakura"};
    std::string name{"Sakura Spirit Katana"};
    std::string category{"Weapon"};
    std::string rarity{"SSR // Mythic"};
    std::string description{"Forged in Dragon-Vein blossom fire; amplifies ArcSys slash aura and Kajiya sheen."};
    int attackBonus{185};
    int defenseBonus{20};
    int spiritBonus{35};
    int quantity{1};
    bool equipped{true};
};

struct GameSettingsConfig {
    bool vulkan13Bindless{true};
    bool fourCascadeCSM{true};
    bool ddgiIrradianceProbes{true};
    bool adaptiveVRS{true};
    bool hdr10ST2084PQ{false};
    int toneMapperIndex{1}; // 0=ACES, 1=AgX, 2=HDR10 PQ
    int masterVolume{92};
    int bgmVolume{78};
    int voiceVolume{96};
    int sfxVolume{85};
};

struct GameSuiteDatabase {
    std::string gameTitle{"SAKURA SHRINE CHRONICLES"};
    std::string versionBadge{"SakuraEngine v0.6.0 // Vulkan 1.3 + RmlUi 6.2 + Lua 5.4"};
    std::vector<ChapterBriefInfo> chapters;
    std::vector<InventoryItemEntry> inventory;
    GameSettingsConfig settings{};
    std::vector<std::string> creditsLines;

    static GameSuiteDatabase createDefault();
};

class YamlAssetSerializer {
public:
    static std::string shaderGraphToYaml(const ShaderGraph& graph);
    static bool shaderGraphFromYaml(const std::string& yamlText, ShaderGraph& outGraph);
    static bool saveShaderGraphFile(const std::string& path, const ShaderGraph& graph);
    static bool loadShaderGraphFile(const std::string& path, ShaderGraph& outGraph);

    static std::string gameDatabaseToYaml(const GameSuiteDatabase& db);
    static bool gameDatabaseFromYaml(const std::string& yamlText, GameSuiteDatabase& outDb);
    static bool saveGameDatabaseFile(const std::string& path, const GameSuiteDatabase& db);
    static bool loadGameDatabaseFile(const std::string& path, GameSuiteDatabase& outDb);
};

} // namespace sakura
