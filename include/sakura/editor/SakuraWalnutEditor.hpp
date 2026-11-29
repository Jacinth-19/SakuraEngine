#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Walnut/Application.h"
#include "Walnut/Image.h"
#include "Walnut/Layer.h"

#include "sakura/anime/AnimeDeepPipeline.hpp"
#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/editor/PhosphorIcons.hpp"
#include "sakura/editor/ViewportGizmoUndo.hpp"
#include "sakura/engine/AnimStateMachine.hpp"
#include "sakura/engine/AssetPackaging.hpp"
#include "sakura/engine/AudioSystem.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
#include "sakura/engine/DialogueSystem.hpp"
#include "sakura/engine/ECSAnimation.hpp"
#include "sakura/engine/GameFlowAndPrefabs.hpp"
#include "sakura/engine/GameplayInput.hpp"
#include "sakura/engine/GpuModernRendering.hpp"
#include "sakura/engine/JoltPhysicsSystem.hpp"
#include "sakura/engine/LuaScripting.hpp"
#include "sakura/engine/NavMeshAI.hpp"
#include "sakura/engine/Networking.hpp"
#include "sakura/engine/ProfilerYaml.hpp"
#include "sakura/engine/RmlGameUiSuite.hpp"
#include "sakura/engine/RmlUiSystem.hpp"
#include "sakura/engine/ShaderGraph.hpp"
#include "sakura/engine/VFXSystem.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"
#include "sakura/vulkan/Vulkan13ModernRHI.hpp"

struct ImNodesContext;

namespace sakura::editor {

enum class EditorWorkspaceLayout : std::uint32_t {
    MainSceneStudio = 0,        // Hierarchy + 3D Viewport + Inspector + Asset Browser + Console/Lua REPL
    ShaderGraphAndSequencer = 1,// ImNodes ShaderGraph + Tracy Profiler + YAML Timeline + 3D Preview
    DialogueAndUiSuite = 2,     // ImNodes Branching Dialogue Graph + Live RmlUi 6.2 VN/Menu Suite + Lua Inspector
    PlayableGame1Arena = 3      // Playable Game #1 Shrine Arena + Input/Combo Buffer + Prefab/VoxelNav + EventBus/Loc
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
    void RefreshViewportRender();
    void RefreshShaderPreview();
    void RefreshGame1ViewportRender();

    // Direct subsystem access for CLI / automated tests
    ShrineArenaVerticalSlice& game1Arena() noexcept { return game1Slice_; }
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
    PackageBuilder& packager() noexcept { return packager_; }
    ProjectSettings& projectSettings() noexcept { return projectSettings_; }

private:
    void BuildDockLayout();
    void PopulateAssetThumbnails();

    // Docked Walnut Editor Panels
    void DrawToolbarPanel();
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

private:
    EditorWorkspaceLayout layoutMode_ = EditorWorkspaceLayout::MainSceneStudio;
    bool dockInitialized_ = false;
    bool isPlaying_ = true;
    int gizmoMode_ = 0; // 0=Translate, 1=Rotate, 2=Scale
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

    AudioEngine audio_;
    int voiceInstId_ = -1;
    int slashSfxInstId_ = -1;
    int bgmInstId_ = -1;

    LuaScriptEngine lua_;
    std::vector<ScriptComponent> scripts_;
    char luaCommandBuf_[256] = "BurstParticles(1, 28); backlog_post('Triggered spirit sparks!')";
    char hierarchyFilter_[128] = "";

    MultiplayerSession network_;
    RollbackFighterSession rollbackNet_;
    ClientPredictionReconciler netPredictor_;

    // Phase-4 & Part-1 Vulkan 1.3 GPU-Driven Rendering, CSM, DDGI, Meshlets, VRS, VT & HDR10 Subsystems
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
    bool showRmlHudOverlay_ = true;
    bool showTerrainAndShrine_ = true;
    bool showNavPathOverlay_ = true;

    std::vector<ShaderGraph> shaderGraphs_;
    std::size_t activeGraphIdx_ = 0u;
    std::size_t positionedShaderGraphIdx_ = 999u;
    std::string cachedGlslSource_;

    // v0.6.0 ImNodes Contexts, Branching Dialogue Graph, RmlUi 6.2 Suite, 3-Party VRM & YAML ArcSys Timeline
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

    // Walnut GPU/Software Images for Viewport, ShaderGraph Preview & Asset Browser Cards
    std::shared_ptr<Walnut::Image> viewportImage_;
    std::shared_ptr<Walnut::Image> shaderPreviewImage_;
    std::shared_ptr<Walnut::Image> game1ViewportImage_;
    std::vector<std::shared_ptr<Walnut::Image>> assetThumbnails_;
    ShrineArenaVerticalSlice game1Slice_;
    bool game1Initialized_ = false;
    int selectedAssetIdx_ = 0;
    int consoleFilterLevel_ = -1; // -1 = All
};

} // namespace sakura::editor
