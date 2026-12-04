#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Walnut/Application.h"
#include "Walnut/Image.h"
#include "Walnut/Layer.h"

#include "sakura/anime/AnimeDeepPipeline.hpp"
#include "sakura/anime/HairCardsAndJiggle.hpp"
#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/editor/PhosphorIcons.hpp"
#include "sakura/editor/ViewportGizmoUndo.hpp"
#include "sakura/engine/AdaptiveQuality.hpp"
#include "sakura/engine/AnimStateMachine.hpp"
#include "sakura/engine/AssetPackaging.hpp"
#include "sakura/engine/AudioSystem.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
#include "sakura/engine/DialogueSystem.hpp"
#include "sakura/engine/ECSAnimation.hpp"
#include "sakura/engine/GameFlowAndPrefabs.hpp"
#include "sakura/engine/GameplayInput.hpp"
#include "sakura/engine/GpuModernRendering.hpp"
#include "sakura/engine/GtaNpcCrashAndPlatform.hpp"
#include "sakura/engine/JoltPhysicsSystem.hpp"
#include "sakura/engine/LuaScripting.hpp"
#include "sakura/engine/NavMeshAI.hpp"
#include "sakura/engine/Networking.hpp"
#include "sakura/engine/ProfilerYaml.hpp"
#include "sakura/engine/RmlGameUiSuite.hpp"
#include "sakura/engine/RmlUiSystem.hpp"
#include "sakura/engine/ShaderGraph.hpp"
#include "sakura/engine/VFXSystem.hpp"
#include "sakura/engine/VfxSpritesAndSunFlare.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"
#include "sakura/vulkan/Vulkan13ModernRHI.hpp"

struct ImNodesContext;

namespace sakura::editor {

enum class EditorWorkspaceLayout : std::uint32_t {
    MainSceneStudio = 0,        // Clutter-free Unity x Godot-Minimal Studio (Hierarchy + Viewport + Inspector + Assets + Console)
    ShaderGraphAndSequencer = 1,// Unity URP ImNodes ShaderGraph + Blackboard + Timeline Sequencer + Live 3D Preview
    DialogueAndUiSuite = 2,     // ImNodes Branching Dialogue Graph + Live RmlUi 6.2 Portrait Lip-Sync VN Suite
    PlayableGame1Arena = 3,     // Playable Game #1 Shrine Arena + Lock-On + Input Retargeting + Wave/Boss Loop
    HairAndAdaptiveQuality = 4  // Hair-card + jiggle-bone lab next to the Adaptive Quality governor
};

struct StudioAssetItem {
    std::string uid;
    std::string displayName;
    std::string virtualPath;
    std::string diskPath;
    AssetKind kind = AssetKind::LuaScript;
    bool hasImagePreview = false;
    int previewImageIdx = -1;
    std::size_t sizeBytes = 0u;
    std::string metadataSummary; // e.g. "256x256 RGBA8 4x4 Flipbook" or "Lua 5.4 Script (68 lines)"
};

class SakuraEditorLayer : public Walnut::Layer {
public:
    explicit SakuraEditorLayer(EditorWorkspaceLayout initialLayout = EditorWorkspaceLayout::MainSceneStudio);
    ~SakuraEditorLayer() override = default;

    void OnAttach() override;
    void OnDetach() override;
    void OnUpdate(float ts) override;
    void OnUIRender() override;

    void RenderMainMenuBar();
    void SetWorkspaceLayout(EditorWorkspaceLayout layout);
    bool BuildStandalonePackage(const std::string& outputPakPath);
    void FocusCameraOnEntity(Entity targetEntity);
    void SelectEntity(Entity e);
    void RefreshViewportRender();
    void RefreshShaderPreview();
    void RefreshGame1ViewportRender();
    void RefreshHairLabRender();
    void AdvanceAdaptiveQualityDemo(float simulatedSeconds, double frameMs);
    // Switches the game-facing localization table + the CJK Han-shape hint and
    // re-applies the strings to the RmlUi HUD. Editor chrome itself stays English.
    void SetGameLocalizationLanguage(const std::string& langCode);
    // Blows a gust through the jiggle chains and settles the pose (scripted capture helper).
    void GustHairLab(float strength = 1.0f) {
        hairLabGust_ = strength;
        for (int i = 0; i < 24; ++i) RefreshHairLabRender();
    }

    // Direct subsystem access for CLI / automated tests
    ShrineArenaVerticalSlice& game1Arena() noexcept { return game1Slice_; }
    GtaViNpcSystem& livingWorld() noexcept { return gtaNpcs_; }
    ECSWorld& ecs() noexcept { return ecs_; }
    anime::WickedAnimeRig& rig() noexcept { return rig_; }
    AudioEngine& audio() noexcept { return audio_; }
    LuaScriptEngine& lua() noexcept { return lua_; }
    MultiplayerSession& network() noexcept { return network_; }
    JoltPhysicsWorld& physics() noexcept { return joltPhysics_; }
    RmlUiSystem& rmlHud() noexcept { return rmlHud_; }
    RmlGameUiSuite& rmlSuite() noexcept { return rmlSuite_; }
    DialogueGraphSystem& dialogueGraph() noexcept { return dialogueGraph_; }
    anime::VrmPartyDirector& partyDirector() noexcept { return partyDirector_; }
    anime::ArcSysTimelineClip& arcSysTimeline() noexcept { return arcSysTimeline_; }
    void setEnableThreeHeroineParty(bool enabled) { enableThreeHeroineParty_ = enabled; }
    void setUseRmlGameSuiteOverlay(bool enabled) { useRmlGameSuiteOverlay_ = enabled; }
    SceneBVH& sceneBvh() noexcept { return sceneBvh_; }
    NavMesh& navMesh() noexcept { return navMesh_; }
    TerrainWorld& terrain() noexcept { return terrainWorld_; }
    ShaderGraph& activeShaderGraph() noexcept { return shaderGraphs_[activeGraphIdx_]; }
    std::vector<ShaderGraph>& shaderGraphs() noexcept { return shaderGraphs_; }
    MaterialRegistry& materialRegistry() noexcept { return materialRegistry_; }
    VfxSpriteAtlasLibrary& vfxSpriteLibrary() noexcept { return vfxSprites_; }
    SunFlareSystem& sunFlare() noexcept { return sunFlare_; }
    GtaViNpcSystem& livingNpcs() noexcept { return gtaNpcs_; }
    CrashReporterSystem& crashReporter() noexcept { return crashReporter_; }
    TimelineSequencer& timelineSequencer() noexcept { return timelineSeq_; }
    InputRetargeter& inputRetargeter() noexcept { return inputRetargeter_; }
    ScenePresetManager& scenePresets() noexcept { return scenePresets_; }
    EditorPreferences& preferences() noexcept { return editorPrefs_; }
    PackageBuilder& packager() noexcept { return packager_; }
    AdaptiveQualityGovernor& adaptiveQuality() noexcept { return qualityGovernor_; }
    const std::vector<anime::JiggleBoneChain>& hairChains() const noexcept { return hairChains_; }
    ProjectSettings& projectSettings() noexcept { return projectSettings_; }
    Entity shaderOrbEntity() const noexcept { return shaderOrbEntity_; }

    void setActiveGraphIndex(std::size_t idx) {
        if (idx < shaderGraphs_.size()) {
            activeGraphIdx_ = idx;
            positionedShaderGraphIdx_ = 999u;
            RefreshShaderPreview();
        }
    }

private:
    void ApplyMinimalStudioTheme(int themeIndex);
    void BuildDockLayout();
    void RebuildStudioAssetCatalog();
    void PopulateAssetThumbnails();

    // Clutter-Free Studio Dock Panels & Modals
    void DrawHierarchyPanel();
    void DrawViewportPanel();
    void DrawInspectorPanel();
    void DrawAssetBrowserPanel();
    void DrawConsoleAndLuaPanel();
    void DrawShaderGraphPanel();
    void DrawDialogueGraphPanel();
    void DrawTracyProfilerPanel();
    void DrawTimelineAndAudioPanel();
    void DrawProjectAndNetworkPanel();
    void DrawGame1ArenaViewportPanel();
    void DrawGame1SystemsInspectorPanel();
    void DrawHairCardsLabPanel();
    void DrawAdaptiveQualityPanel();
    void DrawModalsAndSettingsWindows();

private:
    EditorWorkspaceLayout layoutMode_ = EditorWorkspaceLayout::MainSceneStudio;
    bool dockInitialized_ = false;
    bool isPlaying_ = true;
    int gizmoMode_ = 0; // 0=Move, 1=Rotate, 2=Scale
    float simTime_ = 1.65f;
    std::uint32_t frameCounter_ = 0u;

    // Core Engine Subsystems
    ECSWorld ecs_;
    UndoHistory undoHistory_;
    anime::WickedAnimeRig rig_;
    renderer::SoftwareRenderer swRenderer_;
    renderer::RenderFrameSettings viewportSettings_;

    WeatherComponent weather_;
    std::vector<EmittedParticleSystem> emitters_;
    HairParticleSystem meadowHair_;
    std::vector<ForceFieldComponent> forceFields_;

    // v0.8.0 Studio & AAA Systems
    MaterialRegistry materialRegistry_;
    VfxSpriteAtlasLibrary vfxSprites_;
    std::vector<FlipbookVfxEmitter> flipbookEmitters_;
    SunFlareSystem sunFlare_;
    GtaViNpcSystem gtaNpcs_;
    CrashReporterSystem crashReporter_;
    TimelineSequencer timelineSeq_{TimelineSequencer::makeShrineBossIntroPreset()};
    InputRetargeter inputRetargeter_;
    std::vector<HumanoidRigProfile> retargetProfiles_;
    int activeRetargetTargetIdx_ = 1; // Boss 235cm
    ScenePresetManager scenePresets_;
    int activeSceneIdx_ = 0;
    EditorPreferences editorPrefs_;
    DefoldBundleConfig defoldBundleCfg_{};
    DefoldBundleReport lastDefoldReport_{};
    EmailDispatchResult lastCrashEmailResult_{};
    std::string lastIdeStatusToast_;

    // Modal / Window visibility flags
    bool showProjectSettingsWindow_ = false;
    bool showPreferencesWindow_ = false;
    bool showCrashReporterWindow_ = false;
    bool showSelectionOutline_ = true;
    bool renderLivingNpcProxies_ = false;

    AudioEngine audio_;
    int voiceInstId_ = -1;
    int slashSfxInstId_ = -1;
    int bgmInstId_ = -1;

    LuaScriptEngine lua_;
    std::vector<ScriptComponent> scripts_;
    char luaCommandBuf_[256] = "BurstParticles(1, 28); backlog_post('Triggered spirit sparks!')";
    char hierarchyFilter_[128] = "";
    char consoleSearchBuf_[128] = "";
    char nodeSearchBuf_[128] = "";
    char newSceneNameBuf_[64] = "CustomShrineStage";
    char crashEmailBuf_[128] = "crash-reports@sakuraengine.dev";
    char crashNotesBuf_[256] = "ShaderGraph + VFX stress test diagnostic snapshot.";

    MultiplayerSession network_;
    RollbackFighterSession rollbackNet_;
    ClientPredictionReconciler netPredictor_;

    JobSystem jobSystem_{2u};
    vk13::Vulkan13RHI vk13Rhi_;
    vk13::PipelineStateCache psoCache_;
    vk13::AsyncComputeScheduler asyncCompute_;
    CascadedShadowMap csmShadows_{512u};
    DDGIVolume ddgiVolume_;
    VirtualTextureSystem virtualTextures_{96u};
    VrsTelemetry latestVrsStats_{};
    MeshletCullStats latestMeshletStats_{};
    std::uint32_t totalBuiltMeshlets_{0};
    bool enableDDGIBounce_{true};
    bool enable4CascadeCSM_{true};
    std::uint32_t activeLanternLightCount_{1024u};

    TerrainWorld terrainWorld_;
    MeshData cachedTerrainMesh_;
    MeshData cachedToriiMesh_;
    MeshData cachedShaderSphereMesh_;
    JoltPhysicsWorld joltPhysics_;
    AnimStateMachine animFsm_;
    NavMesh navMesh_;
    AICrowdSystem aiCrowd_;
    std::vector<Vec3> activeNavPath_;
    SceneBVH sceneBvh_;
    GpuDrivenCuller hizCuller_;
    ClusteredLightGrid clusteredLights_;
    RmlUiSystem rmlHud_;
    ViewportTransformGizmo viewportGizmo_;
    bool showRmlHudOverlay_ = false; // Default clutter-free clean 3D viewport! Toggleable anytime!
    bool showTerrainAndShrine_ = true;
    bool showNavPathOverlay_ = false;

    std::vector<ShaderGraph> shaderGraphs_;
    std::size_t activeGraphIdx_ = 0u;
    std::size_t positionedShaderGraphIdx_ = 999u;
    std::string cachedGlslSource_;

    ImNodesContext* shaderImNodesCtx_ = nullptr;
    ImNodesContext* dialogueImNodesCtx_ = nullptr;
    bool dialoguePositionsInitialized_ = false;
    DialogueGraphSystem dialogueGraph_;
    RmlGameUiSuite rmlSuite_;
    bool useRmlGameSuiteOverlay_ = false;
    anime::VrmPartyDirector partyDirector_;
    bool enableThreeHeroineParty_ = false;
    anime::ArcSysTimelineClip arcSysTimeline_;
    bool driveArcSysTimeline_ = false;

    ProjectSettings projectSettings_;
    PackageBuilder packager_;
    std::size_t lastBuiltPakBytes_ = 0u;
    std::string lastBuiltPakPath_;

    // Scene Entities
    Entity rootStageEntity_ = INVALID_ENTITY;
    Entity heroineEntity_ = INVALID_ENTITY;
    Entity shaderOrbEntity_ = INVALID_ENTITY;
    Entity campfireVfxEntity_ = INVALID_ENTITY;
    Entity plasmaVfxEntity_ = INVALID_ENTITY;
    Entity headEntity_ = INVALID_ENTITY;
    Entity springHairEntity_ = INVALID_ENTITY;
    Entity katanaEntity_ = INVALID_ENTITY;
    Entity petalEmitterEntity_ = INVALID_ENTITY;
    Entity sparkEmitterEntity_ = INVALID_ENTITY;
    Entity meadowEntity_ = INVALID_ENTITY;
    Entity forceFieldEntity_ = INVALID_ENTITY;
    Entity voiceAudioEntity_ = INVALID_ENTITY;
    Entity directorScriptEntity_ = INVALID_ENTITY;
    Entity weatherSunEntity_ = INVALID_ENTITY;
    Entity animClipEntity_ = INVALID_ENTITY;
    Entity selectedEntity_ = INVALID_ENTITY;

    // Walnut GPU/Software Images & Complete Asset Catalog
    std::shared_ptr<Walnut::Image> viewportImage_;
    std::shared_ptr<Walnut::Image> shaderPreviewImage_;
    std::shared_ptr<Walnut::Image> game1ViewportImage_;
    std::vector<std::shared_ptr<Walnut::Image>> assetThumbnails_;
    std::vector<StudioAssetItem> studioAssets_;
    int assetCategoryFilter_ = -1; // -1 = All
    ShrineArenaVerticalSlice game1Slice_;
    bool game1Initialized_ = false;
    int selectedAssetIdx_ = 0;
    int consoleFilterLevel_ = -1; // -1 = All

    // v0.9.0 Hair Cards + Jiggle Bones + Adaptive Quality lab
    std::vector<anime::JiggleBoneChain> hairChains_;
    std::vector<Vec3> hairChainRoots_;
    std::vector<Vec3> hairChainDirections_;
    bool hairLabInitialized_ = false;
    bool hairLabSprings_ = true;
    int hairLabLod_ = 0;
    float hairLabTime_ = 0.0f;
    float hairLabGust_ = 0.0f;
    int hairLabShadedPixels_ = 0;
    std::shared_ptr<Walnut::Image> hairLabImage_;
    AdaptiveQualityGovernor qualityGovernor_{};
    std::vector<float> qualityFrameHistoryMs_;
    int qualityDemoHeatSeconds_ = 0;
};

} // namespace sakura::editor
