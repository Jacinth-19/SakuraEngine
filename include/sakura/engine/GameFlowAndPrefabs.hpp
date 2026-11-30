#pragma once

#include "sakura/anime/AnimeDeepPipeline.hpp"
#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"
#include "sakura/engine/AdaptiveQuality.hpp"
#include "sakura/engine/AnimStateMachine.hpp"
#include "sakura/engine/AudioSystem.hpp"
#include "sakura/engine/CombatAndCamera.hpp"
#include "sakura/engine/ECSAnimation.hpp"
#include "sakura/engine/GameplayInput.hpp"
#include "sakura/engine/JoltPhysicsSystem.hpp"
#include "sakura/engine/LuaScripting.hpp"
#include "sakura/engine/RmlGameUiSuite.hpp"
#include "sakura/engine/VFXSystem.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace sakura {

// ============================================================================
// 1. CanvasScaler — DPI-Aware Virtual Resolution Scaling (mirrors wi::Canvas)
// ============================================================================
enum class CanvasScaleMode : std::uint8_t {
    FitAspectRatio = 0,
    MatchHeight = 1,
    MatchWidth = 2
};

class CanvasScaler {
public:
    std::uint32_t virtualWidth{1920u};
    std::uint32_t virtualHeight{1080u};
    CanvasScaleMode scaleMode{CanvasScaleMode::FitAspectRatio};

    void updatePhysicalViewport(std::uint32_t physW, std::uint32_t physH, float osDpiScale = 1.0f) noexcept;

    float effectiveDpRatio() const noexcept { return effectiveDpRatio_; }
    std::uint32_t physicalWidth() const noexcept { return physWidth_; }
    std::uint32_t physicalHeight() const noexcept { return physHeight_; }
    float osDpiScale() const noexcept { return dpiScale_; }

    Vec2 physicalToVirtualPos(float physX, float physY) const noexcept;
    Vec2 virtualToPhysicalPos(float virtX, float virtY) const noexcept;

private:
    std::uint32_t physWidth_{1920u};
    std::uint32_t physHeight_{1080u};
    float dpiScale_{1.0f};
    float effectiveDpRatio_{1.0f};
};

// ============================================================================
// 2. LocalizationSystem — Multi-Language String Tables (mirrors wi::localization)
// ============================================================================
class LocalizationSystem {
public:
    LocalizationSystem();

    void registerBuiltInTables();

    bool setActiveLanguage(const std::string& langCode) noexcept;
    const std::string& activeLanguage() const noexcept { return activeLang_; }
    std::vector<std::string> availableLanguages() const;

    std::string get(const std::string& key, const std::string& fallback = {}) const;
    void setEntry(const std::string& langCode, const std::string& key, const std::string& value);

    bool saveLanguageYaml(const std::string& langCode, const std::string& path) const;
    bool loadLanguageYaml(const std::string& langCode, const std::string& path);
    bool exportAllDefaultYamlFiles(const std::string& dir = "assets/localization") const;

private:
    std::string activeLang_{"en"};
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> tables_;
};

// ============================================================================
// 3. EventBus — Engine-Wide Pub/Sub Dispatcher (mirrors wi::eventhandler)
// ============================================================================
struct GameEvent {
    std::string name;       // e.g. "OnDamageDealt", "OnEnemyDefeated", "OnWaveCleared", "OnStageVictory"
    std::string payload;    // human-readable or entity/prefab tag
    int intParam{0};
    float floatParam{0.0f};
    Vec3 worldPos{0.0f, 0.0f, 0.0f};
};

class EventBus {
public:
    using ListenerFn = std::function<void(const GameEvent&)>;

    std::uint32_t subscribe(const std::string& eventName, ListenerFn listener);
    void setGlobalLuaBridge(ListenerFn luaForwarder) { luaForwarder_ = std::move(luaForwarder); }

    void publish(const GameEvent& ev);
    void clearHistory() { recentHistory_.clear(); }

    const std::vector<GameEvent>& recentHistory() const noexcept { return recentHistory_; }
    std::uint64_t totalPublishedCount() const noexcept { return totalPublished_; }

private:
    struct SubEntry {
        std::uint32_t id{0};
        ListenerFn fn;
    };
    std::uint32_t nextSubId_{1u};
    std::uint64_t totalPublished_{0u};
    std::unordered_map<std::string, std::vector<SubEntry>> subscribers_;
    ListenerFn luaForwarder_;
    std::vector<GameEvent> recentHistory_;
};

// ============================================================================
// 4. VoxelNavGrid & VoxelPathQuery — Compact Arena A* (wiVoxelGrid + wiPathQuery)
// ============================================================================
class VoxelNavGrid {
public:
    VoxelNavGrid(int gridResX = 48, int gridResZ = 48,
                 Vec2 worldMinXZ = {-12.0f, -12.0f},
                 Vec2 worldMaxXZ = { 12.0f,  12.0f});

    void clearObstacles();
    void markCircleObstacle(Vec3 worldCenter, float radiusMeters, float agentInflation = 0.34f);
    void markBoxObstacle(Vec3 worldCenter, Vec3 halfExtents, float agentInflation = 0.34f);
    void voxelizeFromJoltStaticObstacles(const JoltPhysicsWorld& jolt, float agentRadius = 0.34f);

    bool isWorldPosWalkable(Vec3 worldPos) const noexcept;

    // Octile-heuristic 8-way A* + Bresenham line-of-sight string pulling!
    bool findSmoothPath(Vec3 startWorld, Vec3 goalWorld, std::vector<Vec3>& outWaypoints) const;

    int resX() const noexcept { return resX_; }
    int resZ() const noexcept { return resZ_; }
    std::size_t blockedCellCount() const noexcept;

    MeshData buildDebugPathRibbonMesh(const std::vector<Vec3>& waypoints, Vec3 colorRGB = {0.22f, 0.92f, 1.0f}) const;

private:
    bool worldToCell(float wx, float wz, int& outCx, int& outCz) const noexcept;
    Vec3 cellToWorld(int cx, int cz, float y = 0.05f) const noexcept;
    bool hasLineOfSightCells(int x0, int z0, int x1, int z1) const noexcept;

    int resX_{48};
    int resZ_{48};
    Vec2 minXZ_{-12.0f, -12.0f};
    Vec2 maxXZ_{ 12.0f,  12.0f};
    std::vector<std::uint8_t> blocked_; // 0 = walkable, 1 = obstacle
};

// ============================================================================
// 5. ScenePrefab Registry & Level Serialization (wi::scene::Scene::Merge)
// ============================================================================
enum class PrefabArchetype : std::uint8_t {
    AstralKomainuBoss = 0,
    CrimsonOniWisp = 1,
    SakuraHealCrystal = 2,
    SpiritSlashProjectile = 3
};

struct PrefabTemplate {
    std::string prefabName;
    PrefabArchetype archetype{PrefabArchetype::CrimsonOniWisp};
    int maxHp{360};
    int attackDamage{95};
    float moveSpeed{2.85f};
    float capsuleRadius{0.34f};
    float capsuleHeight{1.35f};
    Vec3 primaryColor{0.25f, 0.85f, 1.0f};
    Vec3 accentEmissive{1.0f, 0.32f, 0.58f};
    std::vector<std::string> childSubNodeNames; // e.g. {"CoreBody", "LeftHorn", "RightHorn", "HaloRing"}
};

enum class EnemyAIState : std::uint8_t {
    SpawnIntro = 0,
    ApproachPath = 1,
    StrafeOrbit = 2,
    TelegraphWindup = 3,
    MeleeLunge = 4,
    HitStagger = 5,
    Defeated = 6
};

const char* enemyAIStateName(EnemyAIState s) noexcept;

struct SpawnedPrefabInstance {
    std::string prefabName;
    PrefabArchetype archetype{PrefabArchetype::CrimsonOniWisp};
    Entity rootEntity{INVALID_ENTITY};
    std::vector<Entity> childEntities;
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    float yawRadians{0.0f};
    EnemyAIState aiState{EnemyAIState::SpawnIntro};
    float stateTimer{0.0f};
    float pathRefreshTimer{0.0f};
    float strafeSign{1.0f};
    std::vector<Vec3> activePath;
    bool active{true};
};

class PrefabRegistry {
public:
    PrefabRegistry();

    void registerDefaults();
    const PrefabTemplate* findTemplate(const std::string& prefabName) const noexcept;
    std::vector<std::string> registeredPrefabNames() const;

    // Clones a PrefabTemplate into ECSWorld (creating hierarchical root + child entities) & MeleeCombatSystem!
    Entity instantiate(const std::string& prefabName,
                       Vec3 worldPos,
                       float yawRadians,
                       ECSWorld& ecs,
                       MeleeCombatSystem& combat,
                       std::vector<SpawnedPrefabInstance>& outInstances) const;

    // Builds procedural stylized anime construct/crystal/projectile meshes for all active SpawnedPrefabInstances
    static void buildActiveInstanceMeshes(const std::vector<SpawnedPrefabInstance>& instances,
                                          const MeleeCombatSystem& combat,
                                          float elapsedSeconds,
                                          std::vector<MeshData>& outOpaqueMeshes);

    static bool saveSceneInstancesYaml(const std::string& path,
                                       const std::string& stageName,
                                       const std::vector<SpawnedPrefabInstance>& instances);
    static bool loadSceneInstancesYaml(const std::string& path,
                                       ECSWorld& ecs,
                                       MeleeCombatSystem& combat,
                                       const PrefabRegistry& registry,
                                       std::vector<SpawnedPrefabInstance>& outInstances);

private:
    std::unordered_map<std::string, PrefabTemplate> templates_;
};

// ============================================================================
// 6. RenderPath State Machine, FadeManager & Async LoadingScreen
//    (mirrors wi::Application::ActivatePath, wi::FadeManager & wi::LoadingScreen)
// ============================================================================
enum class FadeStyle : std::uint8_t {
    SmoothColorFade = 0,
    SakuraCircleIrisWipe = 1,
    DiamondSlashWipe = 2
};

class FadeManager {
public:
    void startTransition(float totalDurationSec,
                         FadeStyle style = FadeStyle::SakuraCircleIrisWipe,
                         Vec3 colorRGB = {0.06f, 0.04f, 0.10f},
                         std::function<void()> onMidpointReached = {});

    void update(float dtSeconds);
    bool isActive() const noexcept { return active_; }
    float opacity() const noexcept { return currentAlpha_; } // 0 = clear, 1 = fully closed/black
    FadeStyle style() const noexcept { return style_; }

    // Composites color fade or sharp/feathered Anime Iris Wipe onto RGBA8 target
    void compositeOnto(renderer::ImageRGBA8& targetImage, Vec2 irisFocusUV = {0.5f, 0.46f}) const;

private:
    bool active_{false};
    bool firedMidpoint_{false};
    float elapsed_{0.0f};
    float duration_{0.70f};
    float currentAlpha_{0.0f};
    FadeStyle style_{FadeStyle::SakuraCircleIrisWipe};
    Vec3 fadeColor_{0.06f, 0.04f, 0.10f};
    std::function<void()> onMidpoint_;
};

enum class RenderPathPhase : std::uint8_t {
    TitleMenuPath = 0,
    LoadingScreenPath = 1,
    StageIntroPath = 2,
    ActiveArena3DPath = 3,
    PauseOverlayPath = 4,
    VictoryResultPath = 5
};

const char* renderPathPhaseName(RenderPathPhase phase) noexcept;

// ============================================================================
// 7. Complete Playable Game #1 Vertical Slice — "Sakura Shrine Arena"
// ============================================================================
struct ArenaScoreStats {
    int currentWave{1};
    int totalWaves{3};
    int enemiesDefeated{0};
    int maxComboHits{0};
    int currentComboHits{0};
    float comboDecayTimer{0.0f};
    int burstGauge{72};
    int totalScore{0};
    float stageClearTimeSec{0.0f};
    std::string finalRank{"S++ // DRAGON-VEIN SOVEREIGN"};
};

class ShrineArenaVerticalSlice {
public:
    ShrineArenaVerticalSlice();

    bool initialize(int viewportW = 1280, int viewportH = 720);

    // State flow transitions (with optional Iris Wipe / Color Fade!)
    void activatePath(RenderPathPhase nextPhase, bool withFadeTransition = true,
                      FadeStyle style = FadeStyle::SakuraCircleIrisWipe);

    void startNewArenaCampaign(bool skipLoadingFade = false);
    void spawnArenaWave(int waveIndex);
    Entity spawnPrefabByName(const std::string& prefabName, Vec3 worldPos, float yawRad = 0.0f);

    // Steps input, RenderPath state machine, Jolt character controller, AnimStateMachine,
    // VoxelNavGrid enemy AI steering, MeleeCombatSystem hit-stop/hitboxes, VFX, Audio & RmlUi!
    void stepFrame(float dtSeconds);

    // Renders the active RenderPath (3D Arena + Enemy Constructs + Debug Hitboxes + RmlUi + Iris Wipe)
    renderer::ImageRGBA8 renderFrame(std::uint32_t width, std::uint32_t height, bool supersample2x = false);

    // Subsystem accessors for Walnut IDE, Lua 5.4, and automated unit tests
    RenderPathPhase currentPhase() const noexcept { return phase_; }
    GameplayInputSystem& input() noexcept { return input_; }
    const GameplayInputSystem& input() const noexcept { return input_; }
    AnimStateMachine& playerAnimFsm() noexcept { return animFsm_; }
    MeleeCombatSystem& combat() noexcept { return combat_; }
    const MeleeCombatSystem& combat() const noexcept { return combat_; }
    ThirdPersonSpringArmCamera& springCamera() noexcept { return springCam_; }
    VoxelNavGrid& voxelNav() noexcept { return voxelNav_; }
    const VoxelNavGrid& voxelNav() const noexcept { return voxelNav_; }
    PrefabRegistry& prefabs() noexcept { return prefabs_; }
    FadeManager& fadeManager() noexcept { return fade_; }
    LocalizationSystem& localization() noexcept { return localization_; }
    CanvasScaler& canvas() noexcept { return canvas_; }
    EventBus& eventBus() noexcept { return eventBus_; }
    ECSWorld& ecs() noexcept { return ecs_; }
    JoltPhysicsWorld& physics() noexcept { return jolt_; }
    anime::WickedAnimeRig& playerRig() noexcept { return playerRig_; }
    anime::VrmPartyDirector& party() noexcept { return party_; }
    RmlGameUiSuite& uiSuite() noexcept { return uiSuite_; }
    AdaptiveQualityGovernor& adaptiveQuality() noexcept { return quality_; }
    const AdaptiveQualityGovernor& adaptiveQuality() const noexcept { return quality_; }
    LuaScriptEngine& lua() noexcept { return lua_; }
    const std::vector<SpawnedPrefabInstance>& spawnedInstances() const noexcept { return instances_; }
    const ArenaScoreStats& score() const noexcept { return score_; }
    Entity lockedEnemyEntity() const noexcept { return lockedEnemyEntity_; }

    bool drawHitboxHurtboxGizmos{false};
    bool drawEnemyNavPaths{false};
    bool enablePartyCompanions{false};
    float loadingProgress() const noexcept { return loadingProgress_.load(std::memory_order_relaxed); }

private:
    void stepActiveArenaGameplay(float dtSeconds);
    void stepEnemyAISteering(float simDt);
    CapsulePrimitive computePlayerKatanaCapsule() const noexcept;

    bool initialized_{false};
    RenderPathPhase phase_{RenderPathPhase::TitleMenuPath};
    float elapsedSeconds_{0.0f};
    float phaseTimer_{0.0f};

    CanvasScaler canvas_{};
    LocalizationSystem localization_{};
    EventBus eventBus_{};
    GameplayInputSystem input_{};
    FadeManager fade_{};

    JobSystem jobs_{2u};
    std::atomic<float> loadingProgress_{0.0f};
    JobContext loadingJobCtx_{};
    bool loadingTaskDispatched_{false};

    ECSWorld ecs_{};
    Entity playerEntity_{INVALID_ENTITY};
    JoltPhysicsWorld jolt_{};
    TerrainWorld terrain_{};
    MeshData cachedTerrainMesh_{};

    anime::WickedAnimeRig playerRig_;
    anime::VrmPartyDirector party_{};
    AnimStateMachine animFsm_{};
    AdaptiveQualityGovernor quality_{};
    float playerFacingYaw_{0.0f};
    float dashTimer_{0.0f};
    Vec3 dashDir_{0.0f, 0.0f, 1.0f};
    std::uint32_t currentPlayerSwingId_{0u};
    Entity lockedEnemyEntity_{INVALID_ENTITY};

    MeleeCombatSystem combat_{};
    ThirdPersonSpringArmCamera springCam_{};
    VoxelNavGrid voxelNav_{48, 48, {-12.0f, -12.0f}, {12.0f, 12.0f}};
    PrefabRegistry prefabs_{};
    std::vector<SpawnedPrefabInstance> instances_;

    WeatherComponent weather_{};
    std::vector<EmittedParticleSystem> emitters_;
    AudioEngine audio_{};
    DialogueGraphSystem dialogue_{DialogueGraphSystem::createShrineChroniclesPreset()};
    RmlGameUiSuite uiSuite_{};
    LuaScriptEngine lua_{};
    renderer::SoftwareRenderer softwareRenderer_{};

    ArenaScoreStats score_{};
};

} // namespace sakura
