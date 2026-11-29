#include "sakura/editor/SakuraWalnutEditor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

#include "imgui.h"
#include "imgui_internal.h"
#include "imnodes.h"

namespace sakura::editor {

namespace {

void applySakuraImNodesTheme(ImNodesStyle& st) noexcept {
    ImNodes::StyleColorsDark(&st);
    st.GridSpacing = 26.0f;
    st.NodeCornerRounding = 8.5f;
    st.NodePadding = ImVec2(12.0f, 8.0f);
    st.NodeBorderThickness = 1.6f;
    st.LinkThickness = 3.2f;
    st.LinkLineSegmentsPerLength = 0.16f;
    st.LinkHoverDistance = 10.0f;
    st.PinCircleRadius = 5.2f;
    st.PinQuadSideLength = 8.5f;
    st.PinTriangleSideLength = 10.0f;
    st.PinLineThickness = 1.8f;
    st.PinHoverRadius = 10.0f;
    st.PinOffset = 0.0f;
    st.MiniMapPadding = ImVec2(8.0f, 8.0f);
    st.MiniMapOffset = ImVec2(6.0f, 6.0f);

    st.Colors[ImNodesCol_NodeBackground]         = IM_COL32(23, 21, 38, 244);
    st.Colors[ImNodesCol_NodeBackgroundHovered]  = IM_COL32(31, 28, 52, 248);
    st.Colors[ImNodesCol_NodeBackgroundSelected] = IM_COL32(38, 33, 64, 252);
    st.Colors[ImNodesCol_NodeOutline]            = IM_COL32(118, 102, 178, 195);
    st.Colors[ImNodesCol_TitleBar]               = IM_COL32(72, 42, 118, 255);
    st.Colors[ImNodesCol_TitleBarHovered]        = IM_COL32(96, 56, 152, 255);
    st.Colors[ImNodesCol_TitleBarSelected]       = IM_COL32(198, 58, 118, 255);
    st.Colors[ImNodesCol_Link]                   = IM_COL32(246, 108, 172, 235);
    st.Colors[ImNodesCol_LinkHovered]            = IM_COL32(255, 176, 214, 255);
    st.Colors[ImNodesCol_LinkSelected]           = IM_COL32(255, 218, 118, 255);
    st.Colors[ImNodesCol_Pin]                    = IM_COL32(102, 232, 248, 255);
    st.Colors[ImNodesCol_PinHovered]             = IM_COL32(255, 236, 148, 255);
    st.Colors[ImNodesCol_BoxSelector]            = IM_COL32(244, 102, 168, 52);
    st.Colors[ImNodesCol_BoxSelectorOutline]     = IM_COL32(244, 102, 168, 210);
    st.Colors[ImNodesCol_GridBackground]         = IM_COL32(13, 12, 22, 255);
    st.Colors[ImNodesCol_GridLine]               = IM_COL32(38, 35, 62, 145);
    st.Colors[ImNodesCol_GridLinePrimary]        = IM_COL32(76, 64, 122, 185);
    st.Colors[ImNodesCol_MiniMapBackground]      = IM_COL32(16, 14, 28, 215);
    st.Colors[ImNodesCol_MiniMapOutline]         = IM_COL32(132, 112, 196, 180);
    st.Colors[ImNodesCol_MiniMapNodeBackground]  = IM_COL32(228, 92, 154, 210);
    st.Colors[ImNodesCol_MiniMapLink]            = IM_COL32(118, 228, 250, 200);
}

void shaderNodeHeaderTheme(ShaderNodeType t, ImU32& hdr, ImU32& hdrHov, const char*& icon) noexcept {
    switch (t) {
    case ShaderNodeType::UV:
    case ShaderNodeType::NormalVector:
    case ShaderNodeType::ViewDirection:
    case ShaderNodeType::LightDirection:
    case ShaderNodeType::Time:
        hdr    = IM_COL32(24, 96, 148, 255);
        hdrHov = IM_COL32(34, 124, 188, 255);
        icon   = ICON_PH_COMPASS " ";
        return;
    case ShaderNodeType::FloatConst:
    case ShaderNodeType::ColorConst:
    case ShaderNodeType::VoronoiNoise:
        hdr    = IM_COL32(94, 48, 156, 255);
        hdrHov = IM_COL32(120, 64, 192, 255);
        icon   = ICON_PH_SPARKLE " ";
        return;
    case ShaderNodeType::ToonRampStep:
    case ShaderNodeType::WickedCartoonSSS:
    case ShaderNodeType::KajiyaHairSpecular:
    case ShaderNodeType::FresnelRim:
        hdr    = IM_COL32(178, 38, 98, 255);
        hdrHov = IM_COL32(214, 52, 122, 255);
        icon   = ICON_PH_SUN " ";
        return;
    case ShaderNodeType::AnimeToonMaster:
    case ShaderNodeType::PBRMaster:
        hdr    = IM_COL32(168, 108, 22, 255);
        hdrHov = IM_COL32(204, 138, 34, 255);
        icon   = ICON_PH_STAR_FOUR " ";
        return;
    default:
        hdr    = IM_COL32(26, 114, 96, 255);
        hdrHov = IM_COL32(36, 146, 124, 255);
        icon   = ICON_PH_FLOW_ARROW " ";
        return;
    }
}

void dialogueNodeHeaderTheme(DialogueNodeType t, ImU32& hdr, ImU32& hdrHov, const char*& icon) noexcept {
    switch (t) {
    case DialogueNodeType::Start:
        hdr    = IM_COL32(26, 128, 92, 255);
        hdrHov = IM_COL32(36, 162, 118, 255);
        icon   = ICON_PH_PLAY " ";
        return;
    case DialogueNodeType::Speech:
        hdr    = IM_COL32(174, 42, 102, 255);
        hdrHov = IM_COL32(208, 56, 126, 255);
        icon   = ICON_PH_CHAT_CIRCLE_DOTS " ";
        return;
    case DialogueNodeType::Choice:
        hdr    = IM_COL32(176, 112, 22, 255);
        hdrHov = IM_COL32(212, 138, 32, 255);
        icon   = ICON_PH_GIT_BRANCH " ";
        return;
    case DialogueNodeType::Condition:
        hdr    = IM_COL32(28, 104, 162, 255);
        hdrHov = IM_COL32(38, 132, 198, 255);
        icon   = ICON_PH_QUESTION " ";
        return;
    case DialogueNodeType::Action:
        hdr    = IM_COL32(102, 48, 168, 255);
        hdrHov = IM_COL32(128, 64, 204, 255);
        icon   = ICON_PH_FILE_CODE " ";
        return;
    default:
        hdr    = IM_COL32(132, 34, 58, 255);
        hdrHov = IM_COL32(168, 46, 76, 255);
        icon   = ICON_PH_POWER " ";
        return;
    }
}

ImU32 pinTypeColor(ShaderPinType t) noexcept {
    switch (t) {
    case ShaderPinType::Float: return IM_COL32(115, 225, 165, 255);
    case ShaderPinType::Vec2:  return IM_COL32(110, 195, 250, 255);
    case ShaderPinType::Vec3:  return IM_COL32(248, 185, 95, 255);
    case ShaderPinType::Vec4:  return IM_COL32(242, 112, 168, 255);
    }
    return IM_COL32(220, 220, 220, 255);
}

const char* assetKindLabel(AssetKind k) noexcept {
    switch (k) {
    case AssetKind::Mesh:           return "MESH";
    case AssetKind::Material:       return "MTOON";
    case AssetKind::Animation:      return "ANIM";
    case AssetKind::ShaderGraph:    return "SGRAPH";
    case AssetKind::LuaScript:      return "LUA";
    case AssetKind::AudioWav:       return "WAV";
    case AssetKind::VrmCharacter:   return "VRM 1.0";
    case AssetKind::PackageArchive: return "SAKUPAK";
    }
    return "ASSET";
}

std::shared_ptr<Walnut::Image> makeBadgeThumbnail(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    constexpr std::uint32_t S = 64u;
    std::vector<std::uint8_t> px(S * S * 4u, 255u);
    for (std::uint32_t y = 0; y < S; ++y) {
        for (std::uint32_t x = 0; x < S; ++x) {
            const float nx = (static_cast<float>(x) / static_cast<float>(S)) * 2.0f - 1.0f;
            const float ny = (static_cast<float>(y) / static_cast<float>(S)) * 2.0f - 1.0f;
            const float d = std::sqrt(nx * nx + ny * ny);
            const float glow = std::max(0.0f, 1.0f - d * 0.92f);
            const bool border = (x < 2u || x >= S - 2u || y < 2u || y >= S - 2u);
            const std::size_t i = (static_cast<size_t>(y) * S + x) * 4u;
            if (border) {
                px[i + 0] = r;
                px[i + 1] = g;
                px[i + 2] = b;
            } else {
                px[i + 0] = static_cast<std::uint8_t>(22.0f + static_cast<float>(r) * 0.65f * glow);
                px[i + 1] = static_cast<std::uint8_t>(24.0f + static_cast<float>(g) * 0.65f * glow);
                px[i + 2] = static_cast<std::uint8_t>(34.0f + static_cast<float>(b) * 0.65f * glow);
            }
            px[i + 3] = 255u;
        }
    }
    return std::make_shared<Walnut::Image>(S, S, Walnut::ImageFormat::RGBA, px.data());
}

} // namespace

SakuraEditorLayer::SakuraEditorLayer(EditorWorkspaceLayout initialLayout)
    : layoutMode_(initialLayout) {}

void SakuraEditorLayer::OnAttach() {
    // 1. Initialize Sculpted Wicked Anime Rig & Render Settings
    rig_ = anime::WickedAnimeRig::createShowcase();
    rig_.config.drawDebugGizmos = true;
    rig_.config.forceTalking = false;
    rig_.config.emotionWeight = 0.76f;

    viewportSettings_.width = 860u;
    viewportSettings_.height = 484u;
    viewportSettings_.supersample2x = false; // Crisp interactive viewport speed; 2x for final suite
    viewportSettings_.camera.position = {0.28f, 1.32f, 2.22f};
    viewportSettings_.camera.target = {0.0f, 1.12f, 0.0f};
    viewportSettings_.camera.verticalFovDeg = 39.0f;
    viewportSettings_.advancedAnime.sdfFaceShadowEnabled = true;
    viewportSettings_.advancedAnime.stencilSeeThroughEyes = true;
    viewportSettings_.advancedAnime.bangOverEyeOpacity = 0.42f;
    viewportSettings_.advancedAnime.screenSpaceHairShadow = true;
    viewportSettings_.advancedAnime.kajiyaDualHairSheen = true;
    viewportSettings_.advancedAnime.matcapAngelRingIntensity = 0.44f;
    viewportSettings_.advancedAnime.kuwaharaBackground = true;

    // 2. Initialize VFX Systems (EmittedParticleSystem + HairParticleSystem + ForceField)
    emitters_.push_back(EmittedParticleSystem::makeSakuraPetalPreset());
    emitters_.push_back(EmittedParticleSystem::makeSpiritSlashSparkPreset());
    emitters_.push_back(EmittedParticleSystem::makeCelestialAuraPreset());
    emitters_[0].burst(42, emitters_[0].emitterPosition);
    emitters_[1].burst(34, emitters_[1].emitterPosition);
    emitters_[2].burst(24, emitters_[2].emitterPosition);

    meadowHair_.regenerateRing(2026u);
    forceFields_.push_back(ForceFieldComponent{});

    // 3. Build Hierarchical ECS Scene Graph & Animation Clip Library
    rootStageEntity_ = ecs_.createEntity("SakuraShrineStage");
    heroineEntity_ = ecs_.createEntity("Victoria_Rubin.vrm (CC0 VRM)", rootStageEntity_);
    headEntity_ = ecs_.createEntity("Head + 256x256 SDF Face Map", heroineEntity_);
    springHairEntity_ = ecs_.createEntity("VRM SpringBone Hair & Skirt", heroineEntity_);
    katanaEntity_ = ecs_.createEntity("SpiritKatana + ArcSys Smear", heroineEntity_);
    petalEmitterEntity_ = ecs_.createEntity("SakuraPetalCanopy (Emitter)", rootStageEntity_);
    sparkEmitterEntity_ = ecs_.createEntity("SpiritSlashSparks (Emitter)", katanaEntity_);
    meadowEntity_ = ecs_.createEntity("ShrineBlossomMeadow (HairParticles)", rootStageEntity_);
    forceFieldEntity_ = ecs_.createEntity("SpiritVortexField (ForceField)", rootStageEntity_);
    voiceAudioEntity_ = ecs_.createEntity("Voice_SakuraHeroine (Sound3D)", headEntity_);
    directorScriptEntity_ = ecs_.createEntity("ShrineDirector.lua (Script)", rootStageEntity_);
    weatherSunEntity_ = ecs_.createEntity("Weather + DirectionalSun", rootStageEntity_);

    if (auto* tr = ecs_.transforms.get(heroineEntity_)) {
        tr->translationLocal = {0.0f, 0.0f, 0.0f};
    }
    if (auto* tr = ecs_.transforms.get(headEntity_)) {
        tr->translationLocal = {0.0f, 1.93f, 0.02f};
    }
    if (auto* tr = ecs_.transforms.get(katanaEntity_)) {
        tr->translationLocal = {0.26f, 1.18f, 0.24f};
    }

    animClipEntity_ = ecs_.buildDefaultAnimeClipLibrary(heroineEntity_, katanaEntity_, sparkEmitterEntity_, voiceAudioEntity_);
    ecs_.updateHierarchy();
    selectedEntity_ = heroineEntity_;

    // 4. Initialize Audio Engine + Synthesized WAV Assets + Lip-Sync Voice Playback
    const int voiceSnd = audio_.registerSound(AudioEngine::synthesizeAnimeVoiceLine());
    const int slashSnd = audio_.registerSound(AudioEngine::synthesizeKatanaSlashSfx());
    const int kotoSnd = audio_.registerSound(AudioEngine::synthesizeShrineKotoLoop());
    voiceInstId_ = audio_.createInstance(voiceSnd, AudioSubmixType::Voice, true, true);
    slashSfxInstId_ = audio_.createInstance(slashSnd, AudioSubmixType::SoundEffect, false, true);
    bgmInstId_ = audio_.createInstance(kotoSnd, AudioSubmixType::Music, true, false);
    audio_.play(voiceInstId_);
    audio_.play(bgmInstId_);
    audio_.startHardwareDevice(44100u, true);
    lua_.backlog().post(BackLogLevel::Audio,
        "miniaudio [" + audio_.hardwareBackendName() + "] + stb_vorbis Ogg streamer + 3 WAV streams online.", 0.0f);

    // 4b. Initialize Phase-4 World Terrain, Jolt Physics v5, NavMesh A* Crowd, SAH BVH & RmlUi 6.2 HUD!
    terrainWorld_.updateStreaming(viewportSettings_.camera.position, jobSystem_);
    cachedTerrainMesh_ = terrainWorld_.buildCombinedResidentMesh();
    cachedToriiMesh_ = buildVermilionToriiMesh();

    joltPhysics_.buildDefaultShrinePhysicsArena(&cachedTerrainMesh_);
    joltPhysics_.stepSimulation(1.0f / 60.0f, 1);

    navMesh_.buildFromMesh(cachedTerrainMesh_, {
        {{-2.15f, 0.0f, -2.95f}, 0.45f},
        {{ 2.15f, 0.0f, -2.95f}, 0.45f},
        {{-0.90f, 0.0f,  0.42f}, 0.35f},
        {{ 0.96f, 0.0f,  0.36f}, 0.35f}});
    aiCrowd_.addAgent({-1.85f, 0.0f, -1.95f}, {1.65f, 0.0f, 1.35f}, 2.4f, AIAgentBehavior::PatrolShrine);
    activeNavPath_ = navMesh_.findSmoothPath({-1.85f, 0.0f, -1.95f}, {0.95f, 0.0f, 1.15f});

    viewportSettings_.enableHybridRayTracing = true;
    rmlHud_.initialize(static_cast<int>(viewportSettings_.width), static_cast<int>(viewportSettings_.height));
    AnimeHudDataModel hudInit{};
    hudInit.animState = animStateName(animFsm_.currentState());
    rmlHud_.updateDataModel(hudInit, simTime_);

    // 4b. Initialize Part-1 Vulkan 1.3 RHI, PSO Cache Pre-Warmer, Meshlets, Virtual Textures & DDGI
    vk13Rhi_.probeSystemCapabilities();
    const std::uint32_t prewarmed = psoCache_.prewarmPermutations(
        vk13::PipelineStateCache::defaultSakuraEnginePermutations(), jobSystem_);
    psoCache_.saveToFile("build/cache/sakura_vk13_pso.cache");
    lua_.backlog().post(BackLogLevel::Info,
        "Vulkan 1.3 PSO Pre-Warmer compiled & cached " + std::to_string(prewarmed) + " SPIR-V pipelines.", 0.0f);

    totalBuiltMeshlets_ = 0u;
    for (const MeshData& sm : rig_.scene.meshes) {
        totalBuiltMeshlets_ += static_cast<std::uint32_t>(MeshletClusterizer::buildMeshlets(sm).meshlets.size());
    }
    totalBuiltMeshlets_ += static_cast<std::uint32_t>(MeshletClusterizer::buildMeshlets(cachedToriiMesh_).meshlets.size());

    for (int p = 0; p < 16; ++p) {
        virtualTextures_.recordFeedback(static_cast<float>(p % 4) * 0.25f + 0.1f,
                                        static_cast<float>(p / 4) * 0.25f + 0.1f, 2.0f);
    }
    virtualTextures_.updateStreaming(16u, jobSystem_);

    // 5. Initialize ShaderGraph Presets + ImNodes Contexts + YAML Assets
    shaderGraphs_.push_back(ShaderGraph::makeAnimeSkinSdfPreset());
    shaderGraphs_.push_back(ShaderGraph::makeCelestialHairAngelRingPreset());
    shaderGraphs_.push_back(ShaderGraph::makeSpiritBladeAuraPreset());
    cachedGlslSource_ = shaderGraphs_[0].compileToGLSL();
    YamlAssetSerializer::saveShaderGraphFile("assets/shaders/celestial_hair.sgraph.yaml", shaderGraphs_[1]);

    shaderImNodesCtx_ = ImNodes::CreateContext();
    ImNodes::SetCurrentContext(shaderImNodesCtx_);
    applySakuraImNodesTheme(ImNodes::GetStyle());

    dialogueImNodesCtx_ = ImNodes::CreateContext();
    ImNodes::SetCurrentContext(dialogueImNodesCtx_);
    applySakuraImNodesTheme(ImNodes::GetStyle());

    dialogueGraph_ = DialogueGraphSystem::createShrineChroniclesPreset();
    dialogueGraph_.saveToFile("assets/dialogue/shrine_chronicles.yaml");

    arcSysTimeline_ = anime::ArcSysTimelineClip::createCrimsonFinisherPreset();
    arcSysTimeline_.saveToFile("assets/timelines/arcsys_crimson_finisher.yaml");

    // Bake real 3D-mesh-topology 2D EDT SDF Face Map onto Victoria Rubin
    if (rig_.vrmCharacter != nullptr && rig_.vrmCharacter->loaded) {
        anime::TopologySdfBakeStats bakeStats{};
        rig_.vrmCharacter->sdfFaceMap = anime::TopologyFaceSdfBaker::bakeFromVrmTopology(
            *rig_.vrmCharacter, 256u, 32u, &bakeStats);
        lua_.backlog().post(BackLogLevel::Info,
            "Baked 256x256 2D EDT SDF Face Map from " + std::to_string(bakeStats.faceTrianglesRasterized) +
            " VRM FaceSkin triangles across " + std::to_string(bakeStats.angleSlices) + " light angles.", 0.0f);
    }

    rmlSuite_.initialize(static_cast<int>(viewportSettings_.width), static_cast<int>(viewportSettings_.height));

    // 6. Initialize Real UDP Localhost Multiplayer Replication Session
    if (network_.startLocalHostAndClient(0u)) {
        lua_.backlog().post(BackLogLevel::Network,
            "Bound non-blocking UDP server & client on 127.0.0.1:" + std::to_string(network_.telemetry().port), 0.0f);
    }

    // 7. Wire Lua 5.4 Scripting Engine (including Two-Way RmlUi 6.2 & Dialogue Graph Bindings!)
    LuaEngineBindings lb{};
    lb.ecs = &ecs_;
    lb.animeRig = &rig_;
    lb.audio = &audio_;
    lb.weather = &weather_;
    lb.emitters = &emitters_;
    lb.rmlSuite = &rmlSuite_;
    lb.dialogue = &dialogueGraph_;
    lb.onNetworkSend = [this](const std::string& msg) { network_.sendRpcEvent(msg); };
    lua_.setBindings(lb);
    rmlSuite_.attachSystems(&lua_, &dialogueGraph_, &rig_);

    if (layoutMode_ == EditorWorkspaceLayout::DialogueAndUiSuite) {
        useRmlGameSuiteOverlay_ = true;
        enableThreeHeroineParty_ = true;
        partyDirector_.initializeThreeHeroineParty(rig_);
        // Jump right to Choice node so branching VN choices + ImNodes active node glow are live immediately!
        for (const auto& dn : dialogueGraph_.nodes()) {
            if (dn.type == DialogueNodeType::Choice) {
                dialogueGraph_.jumpToNode(dn.id, &lua_);
                break;
            }
        }
        rmlSuite_.setScreen(GameUiScreen::DialogueVN);
    }

    ScriptComponent startupScript;
    startupScript.name = "ShrineDirector.lua";
    startupScript.flags = ScriptComponent::PLAYING | ScriptComponent::PLAY_ONCE;
    startupScript.sourceCode = LuaScriptEngine::makeDefaultSakuraStartupScript();
    scripts_.push_back(startupScript);
    lua_.updateScriptComponents(scripts_, 1.0f / 60.0f);

    // 8. Register Project Assets & Build Initial .sakupak Archive
    packager_.addTextAsset("SakuraToonSkin_SDF.sgraph", "shaders/SakuraToonSkin_SDF.glsl",
                           AssetKind::ShaderGraph, cachedGlslSource_);
    packager_.addTextAsset("CelestialHair_AngelRing.sgraph", "shaders/CelestialHair_AngelRing.glsl",
                           AssetKind::ShaderGraph, shaderGraphs_[1].compileToGLSL());
    packager_.addTextAsset("ShrineDirector.lua", "scripts/ShrineDirector.lua",
                           AssetKind::LuaScript, startupScript.sourceCode);
    packager_.addTextAsset("Victoria_Rubin.vrm", "assets/models/Victoria_Rubin.vrm",
                           AssetKind::VrmCharacter, "{\"asset\":{\"version\":\"2.0\"},\"extensions\":{\"VRM\":{\"meta\":{\"title\":\"Victoria Rubin\",\"licenseName\":\"CC0\"}}}}");
    packager_.addTextAsset("KatanaSpiritSlash.anim", "animations/KatanaSpiritSlash.anim",
                           AssetKind::Animation, "SAKURA_ANIM_CLIP_V1:KatanaSpiritSlash:2.4s");
    packager_.addTextAsset("Voice_SakuraHeroine.wav", "audio/Voice_SakuraHeroine.wav",
                           AssetKind::AudioWav, "RIFF_WAVE_PCM16_22050HZ");
    packager_.addTextAsset("PorcelainSkinSDF.mat", "materials/PorcelainSkinSDF.mat",
                           AssetKind::Material, "SHADERTYPE_CARTOON+SDF_FACE");
    packager_.addTextAsset("SpiritKatanaBlade.obj", "meshes/SpiritKatanaBlade.obj",
                           AssetKind::Mesh, "o SpiritKatana\nv 0 0 0\nv 0.04 0.85 0\nv -0.04 0.85 0\nf 1 2 3\n");

    std::filesystem::create_directories("build/packages");
    BuildStandalonePackage("build/packages/SakuraShrineChronicles.sakupak");

    // 9. Create Walnut Images & Render Initial Previews
    viewportImage_ = std::make_shared<Walnut::Image>(viewportSettings_.width, viewportSettings_.height, Walnut::ImageFormat::RGBA);
    shaderPreviewImage_ = std::make_shared<Walnut::Image>(128u, 128u, Walnut::ImageFormat::RGBA);
    game1ViewportImage_ = std::make_shared<Walnut::Image>(960u, 540u, Walnut::ImageFormat::RGBA);
    PopulateAssetThumbnails();
    RefreshShaderPreview();
    RefreshViewportRender();

    if (layoutMode_ == EditorWorkspaceLayout::PlayableGame1Arena) {
        game1Slice_.initialize(960, 540);
        game1Slice_.startNewArenaCampaign(true);
        game1Slice_.drawHitboxHurtboxGizmos = true;
        game1Slice_.drawEnemyNavPaths = true;
        for (int i = 0; i < 84; ++i) {
            game1Slice_.input().setButtonRaw(InputButton::KeyW, i < 42);
            game1Slice_.input().setButtonRaw(InputButton::KeyJ, (i == 36 || i == 54));
            game1Slice_.input().setButtonRaw(InputButton::KeyK, (i == 72));
            game1Slice_.stepFrame(1.0f / 60.0f);
        }
        game1Slice_.input().setButtonRaw(InputButton::KeyW, false);
        game1Slice_.input().setButtonRaw(InputButton::KeyJ, false);
        game1Slice_.input().setButtonRaw(InputButton::KeyK, false);
        game1Initialized_ = true;
        RefreshGame1ViewportRender();
    }
}

void SakuraEditorLayer::OnDetach() {
    if (shaderImNodesCtx_ != nullptr) {
        ImNodes::DestroyContext(shaderImNodesCtx_);
        shaderImNodesCtx_ = nullptr;
    }
    if (dialogueImNodesCtx_ != nullptr) {
        ImNodes::DestroyContext(dialogueImNodesCtx_);
        dialogueImNodesCtx_ = nullptr;
    }
    audio_.stopHardwareDevice();
    network_.stop();
}

void SakuraEditorLayer::SetWorkspaceLayout(EditorWorkspaceLayout layout) {
    layoutMode_ = layout;
    dockInitialized_ = false;
    if (layout == EditorWorkspaceLayout::DialogueAndUiSuite) {
        useRmlGameSuiteOverlay_ = true;
        rmlSuite_.setScreen(GameUiScreen::DialogueVN);
    } else if (layout == EditorWorkspaceLayout::PlayableGame1Arena) {
        if (!game1Initialized_) {
            game1Slice_.initialize(960, 540);
            game1Slice_.startNewArenaCampaign(true);
            game1Slice_.drawHitboxHurtboxGizmos = true;
            game1Slice_.drawEnemyNavPaths = true;
            for (int i = 0; i < 84; ++i) {
                game1Slice_.input().setButtonRaw(InputButton::KeyW, i < 42);
                game1Slice_.input().setButtonRaw(InputButton::KeyJ, (i == 36 || i == 54));
                game1Slice_.input().setButtonRaw(InputButton::KeyK, (i == 72));
                game1Slice_.stepFrame(1.0f / 60.0f);
            }
            game1Slice_.input().setButtonRaw(InputButton::KeyW, false);
            game1Slice_.input().setButtonRaw(InputButton::KeyJ, false);
            game1Slice_.input().setButtonRaw(InputButton::KeyK, false);
            game1Initialized_ = true;
        }
        RefreshGame1ViewportRender();
    }
}

void SakuraEditorLayer::RefreshGame1ViewportRender() {
    if (!game1Initialized_) {
        game1Slice_.initialize(960, 540);
        game1Slice_.startNewArenaCampaign(true);
        game1Slice_.drawHitboxHurtboxGizmos = true;
        game1Slice_.drawEnemyNavPaths = true;
        for (int i = 0; i < 84; ++i) {
            game1Slice_.input().setButtonRaw(InputButton::KeyW, i < 42);
            game1Slice_.input().setButtonRaw(InputButton::KeyJ, (i == 36 || i == 54));
            game1Slice_.input().setButtonRaw(InputButton::KeyK, (i == 72));
            game1Slice_.stepFrame(1.0f / 60.0f);
        }
        game1Slice_.input().setButtonRaw(InputButton::KeyW, false);
        game1Slice_.input().setButtonRaw(InputButton::KeyJ, false);
        game1Slice_.input().setButtonRaw(InputButton::KeyK, false);
        game1Initialized_ = true;
    }
    const renderer::ImageRGBA8 frame = game1Slice_.renderFrame(960u, 540u, false);
    if (game1ViewportImage_ != nullptr && frame.width > 0u && frame.height > 0u) {
        game1ViewportImage_->Resize(frame.width, frame.height);
        game1ViewportImage_->SetData(frame.pixels.data());
    }
}

bool SakuraEditorLayer::BuildStandalonePackage(const std::string& outputPakPath) {
    std::size_t written = 0u;
    if (packager_.buildPackage(projectSettings_, outputPakPath, &written)) {
        lastBuiltPakBytes_ = written;
        lastBuiltPakPath_ = outputPakPath;
        lua_.backlog().post(BackLogLevel::Packager,
            "Built compressed archive '" + outputPakPath + "' (" + std::to_string(written) + " bytes, FNV-1a verified).",
            simTime_);
        return true;
    }
    return false;
}

void SakuraEditorLayer::PopulateAssetThumbnails() {
    assetThumbnails_.clear();
    // Use live ShaderGraph spheres for the first two shader assets + vivid category badges
    const auto orb0 = shaderGraphs_[0].renderPreviewSphereRGBA(64u, 0.5f);
    const auto orb1 = shaderGraphs_[1].renderPreviewSphereRGBA(64u, 0.8f);
    assetThumbnails_.push_back(std::make_shared<Walnut::Image>(64u, 64u, Walnut::ImageFormat::RGBA, orb0.data()));
    assetThumbnails_.push_back(std::make_shared<Walnut::Image>(64u, 64u, Walnut::ImageFormat::RGBA, orb1.data()));
    assetThumbnails_.push_back(makeBadgeThumbnail(92u, 198u, 255u));  // Lua
    assetThumbnails_.push_back(makeBadgeThumbnail(245u, 112u, 172u)); // VRM 1.0
    assetThumbnails_.push_back(makeBadgeThumbnail(250u, 190u, 88u));  // Animation
    assetThumbnails_.push_back(makeBadgeThumbnail(110u, 232u, 168u)); // Audio WAV
    assetThumbnails_.push_back(makeBadgeThumbnail(210u, 130u, 250u)); // Material
    assetThumbnails_.push_back(makeBadgeThumbnail(255u, 135u, 115u)); // Mesh
}

void SakuraEditorLayer::RefreshShaderPreview() {
    const auto px = shaderGraphs_[activeGraphIdx_].renderPreviewSphereRGBA(128u, simTime_);
    shaderPreviewImage_->SetData(px.data());
    cachedGlslSource_ = shaderGraphs_[activeGraphIdx_].compileToGLSL();
}

void SakuraEditorLayer::RefreshViewportRender() {
    std::vector<MeshData> vfxMeshes;
    vfxMeshes.reserve(emitters_.size());
    for (const auto& em : emitters_) {
        vfxMeshes.push_back(em.buildBillboardMesh(viewportSettings_.camera.position));
    }
    const MeshData meadowMesh = meadowHair_.buildMesh();

    std::vector<MeshData> worldOpaqueMeshes;
    if (showTerrainAndShrine_) {
        worldOpaqueMeshes.push_back(cachedTerrainMesh_);
        worldOpaqueMeshes.push_back(cachedToriiMesh_);
        const auto& snaps = joltPhysics_.bodySnapshots();
        worldOpaqueMeshes.push_back(buildJoltRigidBodiesVisualMesh(snaps.data(), snaps.size()));
    }

    // Rebuild SAH BVH for Hybrid Ray-Traced Soft Shadows, RTAO, Glossy Floor Reflections & Mouse Ray-Picking!
    sceneBvh_.clear();
    if (showTerrainAndShrine_) {
        sceneBvh_.appendMesh(cachedToriiMesh_, Mat4::identity(), {0.88f, 0.19f, 0.22f}, 9000u);
        if (worldOpaqueMeshes.size() >= 3u) {
            sceneBvh_.appendMesh(worldOpaqueMeshes[2], Mat4::identity(), {0.82f, 0.56f, 0.34f}, 9001u);
        }
    }
    // Include character silhouette meshes in BVH so water-mirror floor reflects Victoria Rubin!
    for (std::size_t mi = 0u; mi < rig_.scene.meshes.size(); ++mi) {
        if (!rig_.scene.meshes[mi].indices.empty()) {
            sceneBvh_.appendMesh(rig_.scene.meshes[mi], rig_.lastRootMatrix, {0.92f, 0.74f, 0.84f}, static_cast<std::uint32_t>(mi));
        }
    }
    sceneBvh_.buildSAH();

    // Build 1,024-Light Clustered Forward+ Froxel Grid + Async Compute Schedule (CSM || DDGI + Meshlet Cull)
    const float aspect = static_cast<float>(viewportSettings_.width) / std::max(1.0f, static_cast<float>(viewportSettings_.height));
    const Mat4 viewMat = lookAt(viewportSettings_.camera.position, viewportSettings_.camera.target, {0.0f, 1.0f, 0.0f});
    const Mat4 projMat = perspective(radians(viewportSettings_.camera.verticalFovDeg), aspect, 0.1f, 80.0f);
    const Vec3 sunDir = normalize(Vec3{0.42f, 0.78f, 0.46f});

    asyncCompute_.resetFrame();
    const std::uint64_t tCluster = asyncCompute_.enqueueComputePass("ClusteredForwardPlus_1024", 0u, [&]() {
        auto swarm = ClusteredLightGrid::generateShrineLanternSwarm(activeLanternLightCount_, simTime_);
        swarm.push_back({{-0.58f, 1.35f, 0.68f}, 3.2f, {0.38f, 0.86f, 1.00f}, 1.25f});
        swarm.push_back({{ 0.66f, 1.48f, 0.62f}, 3.2f, {1.00f, 0.52f, 0.78f}, 1.25f});
        clusteredLights_.assignLights(swarm, viewMat, radians(viewportSettings_.camera.verticalFovDeg), aspect, 0.1f, 80.0f);
    });
    asyncCompute_.enqueueComputePass("DDGI_OctahedralProbeUpdate", tCluster, [&]() {
        if (enableDDGIBounce_) {
            ddgiVolume_.updateProbes(sceneBvh_, sunDir, {1.45f, 1.28f, 1.36f},
                                     {0.56f, 0.48f, 0.78f}, {0.36f, 0.30f, 0.44f}, frameCounter_);
        }
        const MeshletGeometry toriiM = MeshletClusterizer::buildMeshlets(cachedToriiMesh_);
        MeshletClusterizer::cullMeshletsTaskShader(toriiM, Mat4::identity(), projMat * viewMat,
                                                   viewportSettings_.camera.position, nullptr, &latestMeshletStats_);
    });
    asyncCompute_.executeQueuedPasses(jobSystem_, [&]() {
        if (enable4CascadeCSM_) {
            csmShadows_.updateCascades(viewMat, radians(viewportSettings_.camera.verticalFovDeg), aspect, 0.1f, 45.0f, sunDir);
            csmShadows_.clearDepth();
            if (showTerrainAndShrine_) {
                csmShadows_.rasterizeMesh(cachedToriiMesh_, Mat4::identity());
            }
        }
    });

    viewportSettings_.elapsedSeconds = simTime_;
    viewportSettings_.extraAdditiveVfxMeshes = &vfxMeshes;
    viewportSettings_.hairMeadowMesh = &meadowMesh;
    viewportSettings_.extraOpaqueWorldMeshes = showTerrainAndShrine_ ? &worldOpaqueMeshes : nullptr;
    viewportSettings_.hybridRayBvh = viewportSettings_.enableHybridRayTracing ? &sceneBvh_ : nullptr;
    viewportSettings_.clusteredLights = &clusteredLights_;
    viewportSettings_.cascadedShadows = enable4CascadeCSM_ ? &csmShadows_ : nullptr;
    viewportSettings_.ddgiVolume = enableDDGIBounce_ ? &ddgiVolume_ : nullptr;
    viewportSettings_.outVrsTelemetry = &latestVrsStats_;
    viewportSettings_.navPathDebug = showNavPathOverlay_ ? &activeNavPath_ : nullptr;
    if (enableThreeHeroineParty_) {
        if (!partyDirector_.isInitialized()) {
            partyDirector_.initializeThreeHeroineParty(rig_);
        }
        viewportSettings_.companionPartyRigs = &partyDirector_.companionRigPointers();
    } else {
        viewportSettings_.companionPartyRigs = nullptr;
    }

    renderer::ImageRGBA8 frame;
    {
        SAKURA_PROFILE_SCOPE("Vulkan1.3/Tile Raster + DDGI + CSM", 0xF25C93u);
        frame = swRenderer_.renderFrame(rig_, viewportSettings_);
    }

    // Draw interactive 3D Transform Gizmo on selected entity!
    if (const auto* selTr = ecs_.transforms.get(selectedEntity_)) {
        viewportGizmo_.operation = static_cast<GizmoOperation>(std::clamp(gizmoMode_, 0, 2));
        viewportGizmo_.drawOntoImage(frame, projMat * viewMat, selTr->translationLocal);
    }

    // Composite live RmlUi 6.2 HTML/CSS Overlay (Legacy Action HUD or 8-Screen Game UI Suite)!
    if (showRmlHudOverlay_) {
        SAKURA_PROFILE_SCOPE("RmlUi 6.2 HTML/CSS Compositor", 0x4ECDC4u);
        if (useRmlGameSuiteOverlay_) {
            rmlSuite_.tickAndSync(0.0f, simTime_);
            rmlSuite_.renderOnto(frame);
        } else {
            rmlHud_.renderOverlayOnto(frame);
        }
    }

    viewportImage_->Resize(frame.width, frame.height);
    viewportImage_->SetData(frame.pixels.data());

    viewportSettings_.extraAdditiveVfxMeshes = nullptr;
    viewportSettings_.hairMeadowMesh = nullptr;
    viewportSettings_.extraOpaqueWorldMeshes = nullptr;
    viewportSettings_.hybridRayBvh = nullptr;
    viewportSettings_.clusteredLights = nullptr;
    viewportSettings_.cascadedShadows = nullptr;
    viewportSettings_.ddgiVolume = nullptr;
    viewportSettings_.outVrsTelemetry = nullptr;
    viewportSettings_.navPathDebug = nullptr;
    viewportSettings_.companionPartyRigs = nullptr;
}

void SakuraEditorLayer::OnUpdate(float ts) {
    SAKURA_PROFILE_FRAME_BEGIN();
    ++frameCounter_;
    if (!isPlaying_) {
        SAKURA_PROFILE_FRAME_END();
        return;
    }

    simTime_ += ts;

    {
        SAKURA_PROFILE_SCOPE("ECS & Lua 5.4 Coroutines", 0x9B5DE5u);
        AnimationEventCallbacks cb{};
        cb.onExpressionTrack = [this](anime::ExpressionPreset p, float w) {
            rig_.expressions.setPresetWeight(p, w);
        };
        cb.onEmitterBurst = [this](Entity, int count) {
            if (emitters_.size() > 1u) emitters_[1].burst(count, emitters_[1].emitterPosition);
        };
        cb.onSoundPlay = [this](Entity, float) {
            audio_.play(slashSfxInstId_);
        };
        ecs_.runAnimationUpdateSystem(ts, cb);
        ecs_.updateHierarchy();

        lua_.update(ts);
    }

    // 3. Step 3D Audio Mixer + Real-Time Formant Lip-Sync -> ExpressionComponent
    {
        SAKURA_PROFILE_SCOPE("Miniaudio Spatial + Formant LipSync", 0x00BBF9u);
        SoundInstance3D s3d{};
        s3d.listenerPos = viewportSettings_.camera.position;
        s3d.emitterPos = rig_.headWorldPosition;
        audio_.update3D(voiceInstId_, s3d);
        audio_.mixFrame(ts, &rig_.expressions);
    }

    // 4. Step Jolt Physics v5 + SpringBone Collider Coupling + VRM Party Skinning!
    {
        SAKURA_PROFILE_SCOPE("Jolt v5 + SpringBone Coupling", 0x00F5D4u);
        joltPhysics_.stepCharacterController({0.0f, 0.0f, 0.0f}, false, ts);
        joltPhysics_.stepSimulation(ts, 1);

        AnimParameters ap{};
        ap.moveSpeed = 0.0f;
        ap.onGround = joltPhysics_.characterState().onGround;
        animFsm_.update(ts, ap);
        aiCrowd_.updateAgents(ts, navMesh_, {0.0f, 0.0f, 0.0f});
    }

    {
        SAKURA_PROFILE_SCOPE("VRM Skinning + 2D Topology SDF", 0xFEE440u);
        if (driveArcSysTimeline_) {
            arcSysTimeline_.applyToRig(rig_, simTime_);
        }
        if (enableThreeHeroineParty_) {
            partyDirector_.stepParty(rig_, &joltPhysics_, ts, simTime_, viewportSettings_.camera.position);
        } else {
            if (rig_.vrmCharacter != nullptr) {
                anime::JoltSpringBoneBridge::syncCollidersToVrm(joltPhysics_, *rig_.vrmCharacter, rig_.rootWorldPosition);
            }
            rig_.stepSimulation(ts, simTime_, viewportSettings_.camera.position);
        }
    }

    // Step GGPO Rollback Fighter Simulation + RmlUi Reactive DataModels!
    PlayerInputCommand localCmd{};
    localCmd.inputTick = frameCounter_;
    localCmd.moveX = std::sin(simTime_ * 1.5f) * 0.2f;
    rollbackNet_.stepLocalFrame(localCmd);

    AnimeHudDataModel hud{};
    hud.animState = rig_.swordSlashActionMode ? "HeavyFinisher_Smear" : animStateName(animFsm_.currentState());
    hud.bvhRaysStatus = "SAH BVH (" + std::to_string(sceneBvh_.nodeCount()) + " nodes) + RTAO + Glossy Refl";
    hud.physicsNavStatus = "Jolt v5 (" + std::to_string(joltPhysics_.telemetry().totalBodies) +
                           " bodies) + NavMesh (" + std::to_string(navMesh_.polygonCount()) + " tris)";
    hud.netRollbackStatus = "GGPO Rollback + miniaudio [" + audio_.hardwareBackendName() + "]";
    rmlHud_.updateDataModel(hud, simTime_);
    rmlSuite_.tickAndSync(ts, simTime_);

    // 5. Step VFX Emitters & Shrine Blossom HairParticles
    for (auto& em : emitters_) {
        em.updateCPU(ts, simTime_, weather_, forceFields_, viewportSettings_.camera.position);
    }
    meadowHair_.updateCPU(ts, simTime_, weather_, {0.0f, 0.0f, 0.0f});

    // 6. Broadcast & Pump UDP Multiplayer Avatar Replication
    AnimeAvatarNetState netSnap{};
    netSnap.entityId = heroineEntity_;
    if (const auto* tr = ecs_.transforms.get(heroineEntity_)) {
        netSnap.position = tr->translationLocal;
        netSnap.rotation = tr->rotationLocal;
    }
    netSnap.happyWeight = rig_.expressions.getPresetWeight(anime::ExpressionPreset::Happy);
    netSnap.blinkWeight = rig_.expressions.getPresetWeight(anime::ExpressionPreset::Blink);
    netSnap.mouthAaWeight = rig_.expressions.getPresetWeight(anime::ExpressionPreset::Aa);
    if (const auto* ac = ecs_.animations.get(animClipEntity_)) {
        netSnap.animTimer = ac->timer;
    }
    network_.broadcastAvatarState(netSnap);
    network_.pumpNetwork(ts);

    // Re-render viewport on initial startup or periodic refresh
    if (frameCounter_ == 2u) {
        RefreshShaderPreview();
        RefreshViewportRender();
    }
    SAKURA_PROFILE_FRAME_END();
}

void SakuraEditorLayer::RenderMainMenuBar() {
    if (ImGui::BeginMenu(ICON_PH_FOLDER " File")) {
        if (ImGui::MenuItem(ICON_PH_FLOPPY_DISK " Save YAML Assets & Project", "Ctrl+S")) {
            dialogueGraph_.saveToFile("assets/dialogue/shrine_chronicles.yaml");
            rmlSuite_.saveDatabaseYaml("assets/config/game_ui_suite.yaml");
            YamlAssetSerializer::saveShaderGraphFile("assets/shaders/celestial_hair.sgraph.yaml", shaderGraphs_[activeGraphIdx_]);
        }
        if (ImGui::MenuItem(ICON_PH_PACKAGE " Build Standalone .sakupak Archive", "Ctrl+B")) {
            BuildStandalonePackage("build/packages/SakuraShrineChronicles.sakupak");
        }
        ImGui::Separator();
        if (ImGui::MenuItem(ICON_PH_POWER " Exit", "Alt+F4")) {
            Walnut::Application::Get().Close();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(ICON_PH_SLIDERS_HORIZONTAL " Edit")) {
        if (ImGui::MenuItem("Undo", "Ctrl+Z", false, undoHistory_.canUndo())) {
            undoHistory_.undo();
        }
        if (ImGui::MenuItem("Redo", "Ctrl+Y", false, undoHistory_.canRedo())) {
            undoHistory_.redo();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(ICON_PH_CUBE " Workspace")) {
        if (ImGui::MenuItem(ICON_PH_CUBE " Main Scene & Anime Studio", "F5", layoutMode_ == EditorWorkspaceLayout::MainSceneStudio)) {
            SetWorkspaceLayout(EditorWorkspaceLayout::MainSceneStudio);
        }
        if (ImGui::MenuItem(ICON_PH_SHARE_NETWORK " ImNodes ShaderGraph & Tracy Profiler", "F6", layoutMode_ == EditorWorkspaceLayout::ShaderGraphAndSequencer)) {
            SetWorkspaceLayout(EditorWorkspaceLayout::ShaderGraphAndSequencer);
        }
        if (ImGui::MenuItem(ICON_PH_GIT_BRANCH " ImNodes Dialogue Graph & RmlUi Suite", "F7", layoutMode_ == EditorWorkspaceLayout::DialogueAndUiSuite)) {
            SetWorkspaceLayout(EditorWorkspaceLayout::DialogueAndUiSuite);
        }
        if (ImGui::MenuItem(ICON_PH_GAME_CONTROLLER " Playable Game #1: Shrine Arena Vertical Slice", "F8", layoutMode_ == EditorWorkspaceLayout::PlayableGame1Arena)) {
            SetWorkspaceLayout(EditorWorkspaceLayout::PlayableGame1Arena);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(ICON_PH_SPARKLE " Anime & Party")) {
        ImGui::MenuItem("Topology-Driven 2D SDF Face Shadow", nullptr, &viewportSettings_.advancedAnime.sdfFaceShadowEnabled);
        if (ImGui::MenuItem("3-Heroine VRM Party Instancing", nullptr, &enableThreeHeroineParty_)) {
            RefreshViewportRender();
        }
        ImGui::MenuItem("YAML ArcSys Finisher Track", nullptr, &driveArcSysTimeline_);
        ImGui::MenuItem("Stencil See-Through Eyes Over Bangs", nullptr, &viewportSettings_.advancedAnime.stencilSeeThroughEyes);
        ImGui::MenuItem("Screen-Space Hair Fringe Cast Shadow", nullptr, &viewportSettings_.advancedAnime.screenSpaceHairShadow);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(ICON_PH_FILE_CODE " Scripting & UI")) {
        if (ImGui::MenuItem("Switch Viewport Overlay to 8-Screen RmlUi Suite", nullptr, &useRmlGameSuiteOverlay_)) {
            RefreshViewportRender();
        }
        if (ImGui::MenuItem("Re-run ShrineDirector.lua")) {
            lua_.runText(LuaScriptEngine::makeDefaultSakuraStartupScript(), "=ShrineDirector.lua");
        }
        ImGui::EndMenu();
    }

    // Right-aligned Studio Status Badge in Menubar
    const float rightOffset = ImGui::GetWindowWidth() - 610.0f;
    if (rightOffset > 380.0f) {
        ImGui::SameLine(rightOffset);
        ImGui::TextColored(ImVec4(0.98f, 0.60f, 0.80f, 1.0f),
                           ICON_PH_FLOWER_LOTUS " SakuraEngine v0.7.0 | Game #1 Arena | RmlUi Vulkan+SW | Jolt | Lua 5.4 | :%u",
                           network_.telemetry().port);
    }
}

void SakuraEditorLayer::BuildDockLayout() {
    ImGuiWindow* hostWin = ImGui::FindWindowByName("WalnutDockSpaceHost");
    if (hostWin == nullptr) {
        return;
    }
    const ImGuiID dockspaceId = hostWin->GetID("VulkanAppDockspace");
    const ImGuiViewport* vp = ImGui::GetMainViewport();

    ImGui::DockBuilderRemoveNode(dockspaceId);
    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspaceId, vp->WorkSize);

    if (layoutMode_ == EditorWorkspaceLayout::MainSceneStudio) {
        ImGuiID dockMain = dockspaceId;
        ImGuiID dockLeft = 0, dockRight = 0, dockBottom = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Left, 0.19f, &dockLeft, &dockMain);
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.27f, &dockRight, &dockMain);
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.30f, &dockBottom, &dockMain);

        ImGuiID dockLeftBottom = 0, dockRightBottom = 0, dockBottomRight = 0;
        ImGui::DockBuilderSplitNode(dockLeft, ImGuiDir_Down, 0.44f, &dockLeftBottom, &dockLeft);
        ImGui::DockBuilderSplitNode(dockRight, ImGuiDir_Down, 0.42f, &dockRightBottom, &dockRight);
        ImGui::DockBuilderSplitNode(dockBottom, ImGuiDir_Right, 0.48f, &dockBottomRight, &dockBottom);

        ImGui::DockBuilderDockWindow("Scene Hierarchy", dockLeft);
        ImGui::DockBuilderDockWindow("Project, Packaging & Network", dockLeftBottom);
        ImGui::DockBuilderDockWindow("3D Anime Viewport", dockMain);
        ImGui::DockBuilderDockWindow("Inspector", dockRight);
        ImGui::DockBuilderDockWindow("Tracy Profiler & Telemetry", dockRightBottom);
        ImGui::DockBuilderDockWindow("Content & Asset Browser", dockBottom);
        ImGui::DockBuilderDockWindow("Console & Lua 5.4 REPL", dockBottomRight);
    } else if (layoutMode_ == EditorWorkspaceLayout::ShaderGraphAndSequencer) {
        activeGraphIdx_ = 1u; // Showcase CelestialHair_KajiyaAngelRing ShaderGraph!
        RefreshShaderPreview();

        ImGuiID dockMain = dockspaceId;
        ImGuiID dockBottom = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.31f, &dockBottom, &dockMain);

        ImGuiID dockViewportRight = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.36f, &dockViewportRight, &dockMain);

        ImGuiID dockBottomRight = 0;
        ImGui::DockBuilderSplitNode(dockBottom, ImGuiDir_Right, 0.46f, &dockBottomRight, &dockBottom);

        ImGui::DockBuilderDockWindow("ShaderGraph Node Editor", dockMain);
        ImGui::DockBuilderDockWindow("3D Anime Viewport", dockViewportRight);
        ImGui::DockBuilderDockWindow("Tracy Profiler & Telemetry", dockBottom);
        ImGui::DockBuilderDockWindow("Animation & Audio Lip-Sync", dockBottomRight);
        ImGui::DockBuilderDockWindow("Console & Lua 5.4 REPL", dockBottomRight);
    } else if (layoutMode_ == EditorWorkspaceLayout::DialogueAndUiSuite) {
        // EditorWorkspaceLayout::DialogueAndUiSuite
        ImGuiID dockMain = dockspaceId;
        ImGuiID dockBottom = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.30f, &dockBottom, &dockMain);

        ImGuiID dockViewportRight = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.41f, &dockViewportRight, &dockMain);

        ImGuiID dockBottomRight = 0;
        ImGui::DockBuilderSplitNode(dockBottom, ImGuiDir_Right, 0.50f, &dockBottomRight, &dockBottom);

        ImGui::DockBuilderDockWindow("Dialogue Graph Editor", dockMain);
        ImGui::DockBuilderDockWindow("3D Anime Viewport", dockViewportRight);
        ImGui::DockBuilderDockWindow("Tracy Profiler & Telemetry", dockBottom);
        ImGui::DockBuilderDockWindow("Console & Lua 5.4 REPL", dockBottomRight);
    } else {
        // EditorWorkspaceLayout::PlayableGame1Arena
        ImGuiID dockMain = dockspaceId;
        ImGuiID dockBottom = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.28f, &dockBottom, &dockMain);

        ImGuiID dockInspectorRight = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.35f, &dockInspectorRight, &dockMain);

        ImGuiID dockBottomRight = 0;
        ImGui::DockBuilderSplitNode(dockBottom, ImGuiDir_Right, 0.48f, &dockBottomRight, &dockBottom);

        ImGui::DockBuilderDockWindow("Playable Game #1: Shrine Arena", dockMain);
        ImGui::DockBuilderDockWindow("Game #1 Vertical Slice Inspector", dockInspectorRight);
        ImGui::DockBuilderDockWindow("Tracy Profiler & Telemetry", dockBottom);
        ImGui::DockBuilderDockWindow("Console & Lua 5.4 REPL", dockBottomRight);
    }

    ImGui::DockBuilderFinish(dockspaceId);
    dockInitialized_ = true;
}

void SakuraEditorLayer::OnUIRender() {
    const bool justBuiltDock = !dockInitialized_;
    if (!dockInitialized_) {
        BuildDockLayout();
    }

    if (layoutMode_ == EditorWorkspaceLayout::MainSceneStudio) {
        DrawHierarchyPanel();
        DrawProjectAndNetworkPanel();
        DrawViewportPanel();
        DrawInspectorPanel();
        DrawTracyProfilerPanel();
        DrawAssetBrowserPanel();
        DrawConsoleAndLuaPanel();
    } else if (layoutMode_ == EditorWorkspaceLayout::ShaderGraphAndSequencer) {
        DrawShaderGraphPanel();
        DrawViewportPanel();
        DrawTracyProfilerPanel();
        DrawTimelineAndAudioPanel();
        if (justBuiltDock) {
            ImGui::SetWindowFocus("Animation & Audio Lip-Sync");
            ImGui::SetWindowFocus("ShaderGraph Node Editor");
        }
    } else if (layoutMode_ == EditorWorkspaceLayout::DialogueAndUiSuite) {
        DrawDialogueGraphPanel();
        DrawViewportPanel();
        DrawTracyProfilerPanel();
        DrawConsoleAndLuaPanel();
        if (justBuiltDock) {
            ImGui::SetWindowFocus("Dialogue Graph Editor");
        }
    } else {
        DrawGame1ArenaViewportPanel();
        DrawGame1SystemsInspectorPanel();
        DrawTracyProfilerPanel();
        DrawConsoleAndLuaPanel();
        if (justBuiltDock) {
            ImGui::SetWindowFocus("Playable Game #1: Shrine Arena");
        }
    }
}

void SakuraEditorLayer::DrawHierarchyPanel() {
    ImGui::Begin("Scene Hierarchy");
    ImGui::SetNextItemWidth(-92.0f);
    ImGui::InputTextWithHint("##Filter", "Search entities...", hierarchyFilter_, sizeof(hierarchyFilter_));
    ImGui::SameLine();
    if (ImGui::Button("+ Entity", ImVec2(84.0f, 0.0f))) {
        const Entity prevSel = selectedEntity_;
        const Entity created = ecs_.createEntity("SakuraLanternProp", rootStageEntity_);
        undoHistory_.record(EditorAction{
            "Create Entity",
            [this, created, prevSel]() { ecs_.destroyEntity(created); selectedEntity_ = prevSel; },
            [this, created]() { selectedEntity_ = created; }});
    }
    ImGui::Separator();

    auto drawNode = [&](auto& self, Entity e) -> void {
        const NameComponent* nm = ecs_.names.get(e);
        if (nm == nullptr) return;
        if (hierarchyFilter_[0] != '\0' && nm->name.find(hierarchyFilter_) == std::string::npos) {
            for (Entity c : ecs_.getChildren(e)) self(self, c);
            return;
        }

        const auto children = ecs_.getChildren(e);
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen;
        if (children.empty()) flags |= ImGuiTreeNodeFlags_Leaf;
        if (selectedEntity_ == e) flags |= ImGuiTreeNodeFlags_Selected;

        const bool open = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<uintptr_t>(e)), flags, "%s", nm->name.c_str());
        if (ImGui::IsItemClicked()) {
            selectedEntity_ = e;
        }
        if (open) {
            for (Entity c : children) {
                self(self, c);
            }
            ImGui::TreePop();
        }
    };

    drawNode(drawNode, rootStageEntity_);

    ImGui::Separator();
    ImGui::TextDisabled("ECS Entities: %zu | Spring Links: %zu | Colliders: %zu",
                        ecs_.names.getCount(), rig_.springs.nodes.size(), rig_.springs.colliders.size());
    ImGui::End();
}

void SakuraEditorLayer::DrawViewportPanel() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
    ImGui::Begin("3D Anime Viewport");

    // Viewport Studio Toolbar with Phosphor Icons
    if (ImGui::Button(isPlaying_ ? (ICON_PH_PAUSE " Pause") : (ICON_PH_PLAY " Play"), ImVec2(76.0f, 0.0f))) {
        isPlaying_ = !isPlaying_;
    }
    ImGui::SameLine();
    if (ImGui::Button(ICON_PH_SWORD " Shockwave", ImVec2(104.0f, 0.0f))) {
        joltPhysics_.applyKatanaShockwaveImpulse({0.0f, 0.4f, 0.2f}, 3.5f, 42.0f);
        joltPhysics_.stepSimulation(1.0f / 30.0f, 2);
        emitters_[1].burst(48, emitters_[1].emitterPosition);
        RefreshViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::Checkbox(ICON_PH_USERS_THREE " 3-Party", &enableThreeHeroineParty_)) {
        RefreshViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("BVH", &viewportSettings_.enableHybridRayTracing)) {
        RefreshViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("DDGI", &enableDDGIBounce_)) {
        RefreshViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("CSM", &enable4CascadeCSM_)) {
        RefreshViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("RmlUi", &showRmlHudOverlay_)) {
        RefreshViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Suite", &useRmlGameSuiteOverlay_)) {
        RefreshViewportRender();
    }

    // Keyboard Undo/Redo shortcuts (Ctrl+Z / Ctrl+Y)
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z) && undoHistory_.canUndo()) {
        undoHistory_.undo();
        RefreshViewportRender();
    }
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y) && undoHistory_.canRedo()) {
        undoHistory_.redo();
        RefreshViewportRender();
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (avail.x > 32.0f && avail.y > 32.0f && viewportImage_ != nullptr) {
        const ImVec2 imgPos = ImGui::GetCursorScreenPos();
        ImGui::Image(viewportImage_->GetTextureID(), avail);

        // Interactive 3D Viewport Mouse Ray-Picking, RmlUi 6.2 Click Forwarding & 3D Gizmo Dragging!
        if (ImGui::IsItemHovered() || viewportGizmo_.isDragging()) {
            const ImVec2 mp = ImGui::GetMousePos();
            const Vec2 localMouse{
                (mp.x - imgPos.x) * (static_cast<float>(viewportSettings_.width) / std::max(1.0f, avail.x)),
                (mp.y - imgPos.y) * (static_cast<float>(viewportSettings_.height) / std::max(1.0f, avail.y))};
            const Vec2 vpPx{static_cast<float>(viewportSettings_.width), static_cast<float>(viewportSettings_.height)};
            const float aspect = vpPx.x / std::max(1.0f, vpPx.y);
            const Mat4 vpMat = perspective(radians(viewportSettings_.camera.verticalFovDeg), aspect, 0.1f, 80.0f) *
                               lookAt(viewportSettings_.camera.position, viewportSettings_.camera.target, {0.0f, 1.0f, 0.0f});

            const int mx = static_cast<int>(localMouse.x);
            const int my = static_cast<int>(localMouse.y);
            if (useRmlGameSuiteOverlay_) {
                rmlSuite_.processMouseMove(mx, my);
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    rmlSuite_.processMouseButtonDown(0);
                    rmlSuite_.processMouseButtonUp(0);
                    RefreshViewportRender();
                }
            } else {
                rmlHud_.processMouseMove(mx, my);
            }
            viewportGizmo_.operation = static_cast<GizmoOperation>(std::clamp(gizmoMode_, 0, 2));

            if (auto* selTr = ecs_.transforms.get(selectedEntity_)) {
                viewportGizmo_.hoveredAxis = viewportGizmo_.hitTestHandles(localMouse, vpPx, vpMat, selTr->translationLocal);

                if (!useRmlGameSuiteOverlay_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    if (viewportGizmo_.hoveredAxis != GizmoAxis::None) {
                        TransformSnapshot initSnap{selTr->translationLocal, {0.0f, 0.0f, 0.0f}, selTr->scaleLocal};
                        viewportGizmo_.beginDrag(viewportGizmo_.hoveredAxis, localMouse, initSnap);
                    } else {
                        const Ray pickRay = SceneBVH::unprojectScreenRay(localMouse.x, localMouse.y, vpPx.x, vpPx.y, inverse(vpMat));
                        const RayHit hit = sceneBvh_.raycastClosest(pickRay);
                        if (hit.hit) {
                            selectedEntity_ = (hit.entityOrInstanceId >= 9000u) ? rootStageEntity_ : heroineEntity_;
                            RefreshViewportRender();
                        }
                    }
                }

                if (viewportGizmo_.isDragging() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    const TransformSnapshot cur = viewportGizmo_.updateDrag(localMouse, vpPx, vpMat);
                    selTr->translationLocal = cur.position;
                    selTr->rotationLocal = quatFromEulerXYZ(cur.eulerRadians);
                    selTr->scaleLocal = cur.scale;
                    ecs_.updateHierarchy();
                    RefreshViewportRender();
                }

                if (viewportGizmo_.isDragging() && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                    const TransformSnapshot fin = viewportGizmo_.updateDrag(localMouse, vpPx, vpMat);
                    const Entity targetEnt = selectedEntity_;
                    const std::string entName = ecs_.names.get(targetEnt) ? ecs_.names.get(targetEnt)->name : "Entity";
                    viewportGizmo_.endDragAndCommit(entName, fin, [this, targetEnt](const TransformSnapshot& s) {
                        if (auto* t = ecs_.transforms.get(targetEnt)) {
                            t->translationLocal = s.position;
                            t->rotationLocal = quatFromEulerXYZ(s.eulerRadians);
                            t->scaleLocal = s.scale;
                            ecs_.updateHierarchy();
                        }
                    }, undoHistory_);
                    RefreshViewportRender();
                }
            }
        }
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

void SakuraEditorLayer::DrawInspectorPanel() {
    ImGui::Begin("Inspector");
    if (const NameComponent* nm = ecs_.names.get(selectedEntity_)) {
        ImGui::TextColored(ImVec4(0.98f, 0.54f, 0.76f, 1.0f), "Entity #%u: %s", selectedEntity_, nm->name.c_str());
    }
    if (rig_.vrmCharacter != nullptr) {
        std::size_t vCount = 0u;
        for (const auto& m : rig_.vrmCharacter->meshes) vCount += m.restVertices.size();
        ImGui::TextDisabled("Asset: %s (%s) | %zu Verts | %zu MorphBinds | %zu Mats",
                            rig_.vrmCharacter->title.c_str(), rig_.vrmCharacter->licenseName.c_str(),
                            vCount, rig_.vrmCharacter->morphBindings.size(),
                            rig_.vrmCharacter->materials.size());
    }
    ImGui::Separator();

    if (ImGui::CollapsingHeader("FFT / MFCC Formant Lip-Sync & VRM BlendShapes", ImGuiTreeNodeFlags_DefaultOpen)) {
        float happy = rig_.expressions.getPresetWeight(anime::ExpressionPreset::Happy);
        float angry = rig_.expressions.getPresetWeight(anime::ExpressionPreset::Angry);
        float blink = rig_.expressions.getPresetWeight(anime::ExpressionPreset::Blink);
        if (ImGui::SliderFloat("Joy / Happy", &happy, 0.0f, 1.0f)) rig_.expressions.setPresetWeight(anime::ExpressionPreset::Happy, happy);
        if (ImGui::SliderFloat("Angry", &angry, 0.0f, 1.0f)) rig_.expressions.setPresetWeight(anime::ExpressionPreset::Angry, angry);
        if (ImGui::SliderFloat("Blink", &blink, 0.0f, 1.0f)) rig_.expressions.setPresetWeight(anime::ExpressionPreset::Blink, blink);

        const auto& ls = audio_.latestLipSync();
        ImGui::Text("512-pt FFT + 13-MFCC: [%s] F1=%.0fHz F2=%.0fHz",
                    ls.dominantPhoneme, ls.estimatedF1Hz, ls.estimatedF2Hz);
        ImGui::ProgressBar(ls.weightAa, ImVec2(-1.0f, 12.0f), "Aa");
        ImGui::ProgressBar(ls.weightIh, ImVec2(-1.0f, 12.0f), "Ih");
        ImGui::ProgressBar(ls.weightUu, ImVec2(-1.0f, 12.0f), "Uu");
        ImGui::ProgressBar(ls.weightEe, ImVec2(-1.0f, 12.0f), "Ee");
        ImGui::ProgressBar(ls.weightOh, ImVec2(-1.0f, 12.0f), "Oh");
    }

    if (ImGui::CollapsingHeader("AAA Anime Shading & Smooth-Normal Outlines", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("256x256 2D SDF Face Shadow", &viewportSettings_.advancedAnime.sdfFaceShadowEnabled);
        ImGui::Checkbox("Stencil See-Through Bangs (0x01)", &viewportSettings_.advancedAnime.stencilSeeThroughEyes);
        ImGui::SliderFloat("Bang Alpha (0.35-0.55)", &viewportSettings_.advancedAnime.bangOverEyeOpacity, 0.35f, 0.55f);
        ImGui::Checkbox("Depth-Offset Hair Fringe Shadow", &viewportSettings_.advancedAnime.screenSpaceHairShadow);
        ImGui::Checkbox("Kajiya Dual-Shift + MatCap Ring", &viewportSettings_.advancedAnime.kajiyaDualHairSheen);
        ImGui::SliderFloat("Smooth-Normal Outline Width", &rig_.config.outlineThickness, 0.5f, 2.5f);
    }

    if (ImGui::CollapsingHeader("ArcSys Foreshortening, Smear & Post-FX", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (rig_.vrmCharacter != nullptr) {
            ImGui::Checkbox("Guilty-Gear Foreshortening", &rig_.vrmCharacter->arcSysModifier.enablePerspectiveForeshortening);
            ImGui::Checkbox("Motion-Vector Smear Extrude", &rig_.vrmCharacter->arcSysModifier.enableMotionSmearFrames);
        }
        ImGui::Checkbox("Sword Slash Action Pose", &rig_.swordSlashActionMode);
        ImGui::Checkbox("Kuwahara Painterly Background", &viewportSettings_.advancedAnime.kuwaharaBackground);
        ImGui::Checkbox("Manga Halftone Screentones", &viewportSettings_.advancedAnime.halftoneScreentones);
        ImGui::Checkbox("2-Frame B&W Impact Flash", &viewportSettings_.advancedAnime.impactFrameFlash);
    }

    ImGui::End();
}

void SakuraEditorLayer::DrawShaderGraphPanel() {
    ImGui::Begin("ShaderGraph Node Editor");

    // Top Material Graph Ribbon with Phosphor Icons + YAML Persistence
    ImGui::TextColored(ImVec4(0.55f, 0.88f, 1.0f, 1.0f), ICON_PH_SHARE_NETWORK " ImNodes Graph:");
    ImGui::SameLine();
    for (std::size_t i = 0; i < shaderGraphs_.size(); ++i) {
        if (i > 0) ImGui::SameLine();
        const bool sel = (activeGraphIdx_ == i);
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.84f, 0.28f, 0.54f, 1.0f));
        if (ImGui::SmallButton(shaderGraphs_[i].name.c_str())) {
            activeGraphIdx_ = i;
            positionedShaderGraphIdx_ = 999u;
            RefreshShaderPreview();
        }
        if (sel) ImGui::PopStyleColor();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_PH_FLOPPY_DISK " Save YAML")) {
        const std::string p = "assets/shaders/" + shaderGraphs_[activeGraphIdx_].name + ".sgraph.yaml";
        YamlAssetSerializer::saveShaderGraphFile(p, shaderGraphs_[activeGraphIdx_]);
        lua_.backlog().post(BackLogLevel::Info, "Saved ShaderGraph YAML: " + p, simTime_);
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float rightPaneW = 228.0f;
    const ImVec2 canvasSize(std::max(220.0f, avail.x - rightPaneW - 8.0f), std::max(180.0f, avail.y));

    ShaderGraph& graph = shaderGraphs_[activeGraphIdx_];
    ImNodes::SetCurrentContext(shaderImNodesCtx_);

    ImGui::BeginChild("ImNodesShaderCanvas", canvasSize, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
    ImNodes::BeginNodeEditor();

    const bool needInitialPos = (positionedShaderGraphIdx_ != activeGraphIdx_);
    for (ShaderNode& n : graph.nodesMut()) {
        if (needInitialPos) {
            ImNodes::SetNodeGridSpacePos(static_cast<int>(n.id), ImVec2(n.posX, n.posY));
        }

        ImU32 hdrCol = 0, hdrHov = 0;
        const char* hdrIcon = "";
        shaderNodeHeaderTheme(n.type, hdrCol, hdrHov, hdrIcon);
        ImNodes::PushColorStyle(ImNodesCol_TitleBar, hdrCol);
        ImNodes::PushColorStyle(ImNodesCol_TitleBarHovered, hdrHov);
        ImNodes::PushColorStyle(ImNodesCol_TitleBarSelected, hdrHov);

        ImNodes::BeginNode(static_cast<int>(n.id));

        ImNodes::BeginNodeTitleBar();
        ImGui::Text("%s%s", hdrIcon, n.title.c_str());
        ImNodes::EndNodeTitleBar();

        // Minimum crisp card width so input labels and output labels never collide!
        ImGui::Dummy(ImVec2(178.0f, 1.0f));

        if (n.type == ShaderNodeType::ColorConst) {
            ImGui::SetNextItemWidth(148.0f);
            float col3[3] = {n.param0.x, n.param0.y, n.param0.z};
            if (ImGui::ColorEdit3("##Col", col3, ImGuiColorEditFlags_NoInputs)) {
                n.param0.x = col3[0]; n.param0.y = col3[1]; n.param0.z = col3[2];
                RefreshShaderPreview();
            }
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.85f, 0.82f, 0.96f, 1.0f), "sRGB Tint");
        } else if (n.type == ShaderNodeType::FloatConst || n.type == ShaderNodeType::VoronoiNoise) {
            ImGui::SetNextItemWidth(145.0f);
            if (ImGui::SliderFloat("##Val", &n.param0.x, 0.0f, 12.0f, "%.2f")) {
                RefreshShaderPreview();
            }
        }

        for (const auto& inp : n.inputs) {
            const ImU32 pCol = pinTypeColor(inp.type);
            ImNodes::PushColorStyle(ImNodesCol_Pin, pCol);
            ImNodes::BeginInputAttribute(static_cast<int>(inp.id), ImNodesPinShape_CircleFilled);
            ImGui::TextColored(ImVec4(0.88f, 0.90f, 0.98f, 1.0f), "%s", inp.name.c_str());
            ImNodes::EndInputAttribute();
            ImNodes::PopColorStyle();
        }

        for (const auto& outp : n.outputs) {
            const ImU32 pCol = pinTypeColor(outp.type);
            ImNodes::PushColorStyle(ImNodesCol_Pin, pCol);
            ImNodes::BeginOutputAttribute(static_cast<int>(outp.id), ImNodesPinShape_QuadFilled);
            const float textW = ImGui::CalcTextSize(outp.name.c_str()).x;
            const float indent = std::max(4.0f, 168.0f - textW);
            ImGui::Indent(indent);
            ImGui::TextColored(ImVec4(0.98f, 0.88f, 0.96f, 1.0f), "%s", outp.name.c_str());
            ImGui::Unindent(indent);
            ImNodes::EndOutputAttribute();
            ImNodes::PopColorStyle();
        }

        ImNodes::EndNode();
        ImNodes::PopColorStyle();
        ImNodes::PopColorStyle();
        ImNodes::PopColorStyle();

        // Persist user-dragged position back into ShaderNode
        const ImVec2 curGridPos = ImNodes::GetNodeGridSpacePos(static_cast<int>(n.id));
        n.posX = curGridPos.x;
        n.posY = curGridPos.y;
    }
    positionedShaderGraphIdx_ = activeGraphIdx_;

    // Draw typed glowing Bezier links
    for (const ShaderLink& l : graph.links()) {
        ImU32 linkCol = IM_COL32(246, 112, 178, 240);
        for (const auto& n : graph.nodes()) {
            if (n.id == l.fromNode) {
                for (const auto& op : n.outputs) {
                    if (op.id == l.fromPin) linkCol = pinTypeColor(op.type);
                }
            }
        }
        ImNodes::PushColorStyle(ImNodesCol_Link, linkCol);
        ImNodes::Link(static_cast<int>(l.id), static_cast<int>(l.fromPin), static_cast<int>(l.toPin));
        ImNodes::PopColorStyle();
    }

    ImNodes::MiniMap(0.18f, ImNodesMiniMapLocation_BottomRight);
    ImNodes::EndNodeEditor();

    // Interactive wire connection & disconnection
    int startAttr = 0, endAttr = 0;
    if (ImNodes::IsLinkCreated(&startAttr, &endAttr)) {
        std::uint32_t fn = 0u, fp = 0u, tn = 0u, tp = 0u;
        for (const auto& n : graph.nodes()) {
            for (std::size_t k = 0; k < n.outputs.size(); ++k) {
                if (static_cast<int>(n.outputs[k].id) == startAttr) { fn = n.id; fp = static_cast<std::uint32_t>(k); }
            }
            for (std::size_t k = 0; k < n.inputs.size(); ++k) {
                if (static_cast<int>(n.inputs[k].id) == endAttr) { tn = n.id; tp = static_cast<std::uint32_t>(k); }
            }
        }
        if (fn != 0u && tn != 0u && graph.connect(fn, fp, tn, tp)) {
            RefreshShaderPreview();
        }
    }
    int destroyedLink = 0;
    if (ImNodes::IsLinkDestroyed(&destroyedLink)) {
        if (graph.removeLinkById(static_cast<std::uint32_t>(destroyedLink))) {
            RefreshShaderPreview();
        }
    }

    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("ShaderPreviewPane", ImVec2(rightPaneW, canvasSize.y), ImGuiChildFlags_Borders);
    ImGui::TextColored(ImVec4(0.98f, 0.60f, 0.80f, 1.0f), ICON_PH_SPARKLE " Live MToon 1.0 Orb");
    if (shaderPreviewImage_ != nullptr) {
        const float padX = std::max(0.0f, (ImGui::GetContentRegionAvail().x - 144.0f) * 0.5f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + padX);
        ImGui::Image(shaderPreviewImage_->GetTextureID(), ImVec2(144.0f, 144.0f));
    }
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.55f, 0.88f, 1.0f, 1.0f), ICON_PH_FILE_CODE " Compiled GLSL 450:");
    ImGui::BeginChild("GlslCodeScroll", ImVec2(0.0f, 0.0f));
    ImGui::TextUnformatted(cachedGlslSource_.c_str());
    ImGui::EndChild();
    ImGui::EndChild();

    ImGui::End();
}

void SakuraEditorLayer::DrawDialogueGraphPanel() {
    ImGui::Begin("Dialogue Graph Editor");

    const ActiveDialogueView view = dialogueGraph_.currentView();
    ImGui::TextColored(ImVec4(0.98f, 0.68f, 0.84f, 1.0f),
                       ICON_PH_GIT_BRANCH " %s.yaml", dialogueGraph_.graphTitle.c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_PH_PLAY " Restart")) {
        dialogueGraph_.startFromBeginning(&lua_);
        rmlSuite_.setScreen(GameUiScreen::DialogueVN);
        RefreshViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_PH_ARROW_RIGHT " Advance")) {
        dialogueGraph_.advance(&lua_);
        RefreshViewportRender();
    }
    if (view.waitingForChoice) {
        for (std::size_t c = 0u; c < view.availableChoices.size(); ++c) {
            ImGui::SameLine();
            const std::string btnLbl = "Branch #" + std::to_string(c + 1u);
            if (ImGui::SmallButton(btnLbl.c_str())) {
                dialogueGraph_.selectChoice(c, &lua_);
                RefreshViewportRender();
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_PH_FLOPPY_DISK " Save YAML")) {
        dialogueGraph_.saveToFile("assets/dialogue/shrine_chronicles.yaml");
        lua_.backlog().post(BackLogLevel::Info, "Saved Dialogue Graph YAML -> assets/dialogue/shrine_chronicles.yaml", simTime_);
    }

    ImNodes::SetCurrentContext(dialogueImNodesCtx_);
    ImNodes::BeginNodeEditor();

    for (DialogueNode& n : dialogueGraph_.nodesMut()) {
        if (!dialoguePositionsInitialized_) {
            ImNodes::SetNodeGridSpacePos(static_cast<int>(n.id), ImVec2(n.posX, n.posY));
        }

        const bool isActive = view.active && (view.currentNodeId == n.id);
        ImU32 hdrCol = 0, hdrHov = 0;
        const char* hdrIcon = "";
        dialogueNodeHeaderTheme(n.type, hdrCol, hdrHov, hdrIcon);

        ImNodes::PushColorStyle(ImNodesCol_TitleBar, hdrCol);
        ImNodes::PushColorStyle(ImNodesCol_TitleBarHovered, hdrHov);
        ImNodes::PushColorStyle(ImNodesCol_TitleBarSelected, hdrHov);
        if (isActive) {
            ImNodes::PushColorStyle(ImNodesCol_NodeOutline, IM_COL32(255, 220, 92, 255));
        }

        ImNodes::BeginNode(static_cast<int>(n.id));

        ImNodes::BeginNodeTitleBar();
        if (isActive) {
            ImGui::Text("%s%s  [ACTIVE]", hdrIcon, n.title.c_str());
        } else {
            ImGui::Text("%s%s", hdrIcon, n.title.c_str());
        }
        ImNodes::EndNodeTitleBar();

        ImGui::Dummy(ImVec2(204.0f, 1.0f));

        if (n.inPinId != 0u) {
            ImNodes::PushColorStyle(ImNodesCol_Pin, IM_COL32(130, 232, 252, 255));
            ImNodes::BeginInputAttribute(static_cast<int>(n.inPinId), ImNodesPinShape_CircleFilled);
            ImGui::TextDisabled("In");
            ImNodes::EndInputAttribute();
            ImNodes::PopColorStyle();
        }

        if (n.type == DialogueNodeType::Speech || n.type == DialogueNodeType::Choice) {
            ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.86f, 1.0f), ICON_PH_USER_CIRCLE " %s", n.speaker.c_str());
            ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 200.0f);
            ImGui::TextColored(ImVec4(0.90f, 0.88f, 0.96f, 1.0f), "%s", n.text.c_str());
            ImGui::PopTextWrapPos();
        } else if (n.type == DialogueNodeType::Condition) {
            ImGui::TextColored(ImVec4(0.55f, 0.92f, 1.0f, 1.0f),
                               "if %s >= %d", n.conditionKey.c_str(), n.conditionMinValue);
        } else if (n.type == DialogueNodeType::Action) {
            ImGui::TextColored(ImVec4(0.75f, 0.98f, 0.82f, 1.0f), "flag[%s] = %d",
                               n.setFlagKey.c_str(), n.setFlagValue);
            ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 200.0f);
            ImGui::TextColored(ImVec4(0.84f, 0.76f, 1.0f, 1.0f), "%s", n.luaScript.c_str());
            ImGui::PopTextWrapPos();
        }

        // Output pins
        if (n.type == DialogueNodeType::Choice) {
            for (std::size_t c = 0u; c < n.choices.size(); ++c) {
                const auto& ch = n.choices[c];
                ImNodes::PushColorStyle(ImNodesCol_Pin, IM_COL32(255, 214, 102, 255));
                ImNodes::BeginOutputAttribute(static_cast<int>(ch.outPinId), ImNodesPinShape_TriangleFilled);
                ImGui::TextColored(ImVec4(1.0f, 0.90f, 0.62f, 1.0f),
                                   ICON_PH_CARET_RIGHT " %s (+%d)", ch.choiceText.c_str(), ch.affectionDelta);
                ImNodes::EndOutputAttribute();
                ImNodes::PopColorStyle();
            }
        } else if (n.type == DialogueNodeType::Condition && n.outPinIds.size() >= 2u) {
            ImNodes::PushColorStyle(ImNodesCol_Pin, IM_COL32(98, 242, 178, 255));
            ImNodes::BeginOutputAttribute(static_cast<int>(n.outPinIds[0]), ImNodesPinShape_TriangleFilled);
            ImGui::Indent(120.0f);
            ImGui::TextColored(ImVec4(0.45f, 0.98f, 0.72f, 1.0f), ICON_PH_CHECK_CIRCLE " True");
            ImGui::Unindent(120.0f);
            ImNodes::EndOutputAttribute();
            ImNodes::PopColorStyle();

            ImNodes::PushColorStyle(ImNodesCol_Pin, IM_COL32(255, 108, 132, 255));
            ImNodes::BeginOutputAttribute(static_cast<int>(n.outPinIds[1]), ImNodesPinShape_TriangleFilled);
            ImGui::Indent(116.0f);
            ImGui::TextColored(ImVec4(1.0f, 0.52f, 0.62f, 1.0f), ICON_PH_X_CIRCLE " False");
            ImGui::Unindent(116.0f);
            ImNodes::EndOutputAttribute();
            ImNodes::PopColorStyle();
        } else {
            for (std::uint32_t op : n.outPinIds) {
                ImNodes::PushColorStyle(ImNodesCol_Pin, IM_COL32(248, 142, 198, 255));
                ImNodes::BeginOutputAttribute(static_cast<int>(op), ImNodesPinShape_TriangleFilled);
                ImGui::Indent(142.0f);
                ImGui::TextColored(ImVec4(0.96f, 0.82f, 0.94f, 1.0f), "Next");
                ImGui::Unindent(142.0f);
                ImNodes::EndOutputAttribute();
                ImNodes::PopColorStyle();
            }
        }

        ImNodes::EndNode();
        if (isActive) ImNodes::PopColorStyle();
        ImNodes::PopColorStyle();
        ImNodes::PopColorStyle();
        ImNodes::PopColorStyle();

        const ImVec2 gp = ImNodes::GetNodeGridSpacePos(static_cast<int>(n.id));
        n.posX = gp.x;
        n.posY = gp.y;
    }
    dialoguePositionsInitialized_ = true;

    for (const DialogueLink& l : dialogueGraph_.links()) {
        const DialogueNode* src = dialogueGraph_.findNode(l.fromNodeId);
        ImU32 wireCol = IM_COL32(246, 124, 184, 235);
        if (src != nullptr && src->type == DialogueNodeType::Choice) {
            wireCol = IM_COL32(255, 206, 96, 240);
        } else if (src != nullptr && src->type == DialogueNodeType::Condition) {
            wireCol = (!src->outPinIds.empty() && l.fromPinId == src->outPinIds[0])
                ? IM_COL32(96, 242, 178, 240)
                : IM_COL32(255, 112, 138, 240);
        }
        ImNodes::PushColorStyle(ImNodesCol_Link, wireCol);
        ImNodes::Link(static_cast<int>(l.id), static_cast<int>(l.fromPinId), static_cast<int>(l.toPinId));
        ImNodes::PopColorStyle();
    }

    ImNodes::MiniMap(0.18f, ImNodesMiniMapLocation_BottomRight);
    ImNodes::EndNodeEditor();

    int sPin = 0, ePin = 0;
    if (ImNodes::IsLinkCreated(&sPin, &ePin)) {
        dialogueGraph_.connectPins(static_cast<std::uint32_t>(sPin), static_cast<std::uint32_t>(ePin));
    }
    int deadLink = 0;
    if (ImNodes::IsLinkDestroyed(&deadLink)) {
        dialogueGraph_.removeLinkById(static_cast<std::uint32_t>(deadLink));
    }

    ImGui::End();
}

void SakuraEditorLayer::DrawTracyProfilerPanel() {
    ImGui::Begin("Tracy Profiler & Telemetry");

    auto& prof = SakuraFrameProfiler::instance();
    const ProfileFrameSnapshot snap = prof.latestCompletedFrame();
    std::size_t cursor = 0u;
    const auto hist = prof.frameTimeHistoryMs(cursor);

    ImGui::TextColored(ImVec4(0.45f, 0.96f, 0.82f, 1.0f),
                       ICON_PH_GAUGE " Tracy v0.11.1 [%s]  |  %.1f FPS (%.2f ms)",
                       prof.tracySocketCompiled() ? "TRACY_ON_DEMAND READY" : "CPU ZONES",
                       prof.smoothedFps(), snap.totalFrameMs);
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.96f, 0.72f, 0.90f, 1.0f),
                       " |  YAML: 4 Configs Synced  |  RmlUi->Lua Events: %u",
                       rmlSuite_.luaDispatchedEventsCount());

    // 120-Frame Timing Sparkline
    float ordered[SakuraFrameProfiler::kHistoryFrames]{};
    for (std::size_t i = 0u; i < SakuraFrameProfiler::kHistoryFrames; ++i) {
        ordered[i] = hist[(cursor + i) % SakuraFrameProfiler::kHistoryFrames];
    }
    ImGui::PlotHistogram("##FrameHist", ordered, static_cast<int>(SakuraFrameProfiler::kHistoryFrames),
                         0, "Frame Time History (120 Frames)", 0.0f, 25.0f, ImVec2(-1.0f, 44.0f));

    // Horizontal Multi-Zone Flamegraph
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float flameH = std::max(76.0f, avail.y - 4.0f);
    ImGui::BeginChild("TracyFlamegraphCanvas", ImVec2(0.0f, flameH), ImGuiChildFlags_Borders);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float totalW = std::max(120.0f, ImGui::GetContentRegionAvail().x);
    dl->AddRectFilled(p0, ImVec2(p0.x + totalW, p0.y + flameH - 4.0f), IM_COL32(14, 13, 24, 255), 4.0f);

    double sumDur = 0.0;
    for (const auto& z : snap.zones) sumDur += std::max(0.02, z.durationMs);
    sumDur = std::max(0.10, sumDur);

    float curX = p0.x + 4.0f;
    const float usableW = totalW - 8.0f;
    for (std::size_t i = 0u; i < snap.zones.size(); ++i) {
        const auto& z = snap.zones[i];
        const float frac = static_cast<float>(std::max(0.02, z.durationMs) / sumDur);
        const float barW = std::max(54.0f, usableW * frac - 3.0f);
        const float clampedEnd = std::min(p0.x + totalW - 4.0f, curX + barW);
        if (clampedEnd <= curX + 8.0f) break;

        const std::uint8_t r = static_cast<std::uint8_t>((z.colorRGB >> 16u) & 0xFFu);
        const std::uint8_t g = static_cast<std::uint8_t>((z.colorRGB >> 8u) & 0xFFu);
        const std::uint8_t b = static_cast<std::uint8_t>(z.colorRGB & 0xFFu);

        const float yTop = p0.y + 8.0f + static_cast<float>(z.depth % 2u) * 28.0f;
        const ImVec2 bMin(curX, yTop);
        const ImVec2 bMax(clampedEnd, yTop + 24.0f);
        dl->AddRectFilled(bMin, bMax, IM_COL32(r, g, b, 215), 4.0f);
        dl->AddRect(bMin, bMax, IM_COL32(255, 255, 255, 110), 4.0f);

        char labelBuf[128]{};
        std::snprintf(labelBuf, sizeof(labelBuf), "%s (%.2fms)", z.name.c_str(), z.durationMs);
        dl->PushClipRect(bMin, bMax, true);
        dl->AddText(ImVec2(bMin.x + 6.0f, bMin.y + 4.0f), IM_COL32(18, 14, 26, 255), labelBuf);
        dl->AddText(ImVec2(bMin.x + 5.0f, bMin.y + 3.0f), IM_COL32(255, 255, 255, 255), labelBuf);
        dl->PopClipRect();

        curX = clampedEnd + 4.0f;
    }

    // Bottom legend row inside flamegraph box
    dl->AddText(ImVec2(p0.x + 8.0f, p0.y + flameH - 22.0f), IM_COL32(196, 188, 224, 240),
                "Zones: [ECS & Lua 5.4]  [Miniaudio FFT LipSync]  [Jolt v5 + SpringBone Colliders]  [VRM Skinning + 2D EDT SDF]  [Vulkan1.3/Tile GI]");
    ImGui::EndChild();

    ImGui::End();
}

void SakuraEditorLayer::DrawAssetBrowserPanel() {
    ImGui::Begin("Content & Asset Browser");
    ImGui::TextColored(ImVec4(0.96f, 0.58f, 0.78f, 1.0f), "res://SakuraShrineChronicles/");
    ImGui::SameLine();
    ImGui::TextDisabled("| Importers: VRM 0.0/1.0, glTF/GLB, OBJ (Gapless Smooth Normals), WAV, ShaderGraph, .sakupak");
    ImGui::Separator();

    const auto& assets = packager_.assets();
    const float cellW = 104.0f;
    const int cols = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / (cellW + 8.0f)));
    if (ImGui::BeginTable("AssetGrid", cols)) {
        for (std::size_t i = 0; i < assets.size(); ++i) {
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(i));
            if (i < assetThumbnails_.size() && assetThumbnails_[i] != nullptr) {
                ImGui::Image(assetThumbnails_[i]->GetTextureID(), ImVec2(64.0f, 64.0f));
            }
            ImGui::TextColored(ImVec4(0.55f, 0.86f, 1.0f, 1.0f), "[%s]", assetKindLabel(assets[i].kind));
            ImGui::TextWrapped("%s", assets[i].name.c_str());
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

void SakuraEditorLayer::DrawConsoleAndLuaPanel() {
    ImGui::Begin("Console & Lua 5.4 REPL");
    if (ImGui::SmallButton("All")) consoleFilterLevel_ = -1;
    ImGui::SameLine();
    if (ImGui::SmallButton("Lua")) consoleFilterLevel_ = static_cast<int>(BackLogLevel::Lua);
    ImGui::SameLine();
    if (ImGui::SmallButton("Audio")) consoleFilterLevel_ = static_cast<int>(BackLogLevel::Audio);
    ImGui::SameLine();
    if (ImGui::SmallButton("Net")) consoleFilterLevel_ = static_cast<int>(BackLogLevel::Network);
    ImGui::SameLine();
    if (ImGui::SmallButton("Pak")) consoleFilterLevel_ = static_cast<int>(BackLogLevel::Packager);
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear")) lua_.backlog().clear();
    ImGui::Separator();

    ImGui::BeginChild("BacklogScroll", ImVec2(0.0f, -30.0f), ImGuiChildFlags_Borders);
    for (const BackLogEntry& e : lua_.backlog().entries()) {
        if (consoleFilterLevel_ >= 0 && static_cast<int>(e.level) != consoleFilterLevel_) continue;
        ImVec4 col(0.84f, 0.86f, 0.92f, 1.0f);
        if (e.level == BackLogLevel::Lua) col = ImVec4(0.54f, 0.90f, 1.0f, 1.0f);
        else if (e.level == BackLogLevel::Audio) col = ImVec4(0.52f, 0.95f, 0.72f, 1.0f);
        else if (e.level == BackLogLevel::Network) col = ImVec4(0.98f, 0.82f, 0.45f, 1.0f);
        else if (e.level == BackLogLevel::Packager) col = ImVec4(0.96f, 0.58f, 0.82f, 1.0f);
        else if (e.level == BackLogLevel::Error) col = ImVec4(1.0f, 0.36f, 0.38f, 1.0f);
        ImGui::TextColored(col, "[%05.2fs] %s", e.timestamp, e.message.c_str());
    }
    ImGui::EndChild();

    ImGui::SetNextItemWidth(-76.0f);
    ImGui::InputText("##LuaCmd", luaCommandBuf_, sizeof(luaCommandBuf_));
    ImGui::SameLine();
    if (ImGui::Button("Run Lua", ImVec2(68.0f, 0.0f))) {
        lua_.runText(luaCommandBuf_, "=EditorREPL");
    }
    ImGui::End();
}

void SakuraEditorLayer::DrawTimelineAndAudioPanel() {
    ImGui::Begin("Animation & Audio Lip-Sync");
    if (AnimationComponent* clip = ecs_.animations.get(animClipEntity_)) {
        ImGui::TextColored(ImVec4(0.98f, 0.62f, 0.80f, 1.0f), "Clip: %s (%.2fs / %.2fs)",
                           clip->name.c_str(), clip->timer, clip->end);
        ImGui::SameLine();
        ImGui::TextDisabled("| VRM Retargeting Ready | %zu Channels", clip->channels.size());
        ImGui::SliderFloat("Scrub Timeline (s)", &clip->timer, clip->start, clip->end);

        // Draw compact multi-track keyframe bars
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float w = std::max(200.0f, ImGui::GetContentRegionAvail().x);
        const float h = 58.0f;
        dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + h), IM_COL32(20, 22, 32, 255), 4.0f);
        const char* trackNames[4] = {"Hips Translation", "Katana Slerp Rot", "Expression Happy", "SFX & Spark Cues"};
        for (int t = 0; t < 4; ++t) {
            const float ty = p0.y + 4.0f + static_cast<float>(t) * 13.5f;
            dl->AddText(ImVec2(p0.x + 6.0f, ty - 2.0f), IM_COL32(190, 198, 220, 255), trackNames[t]);
            const float barX = p0.x + 128.0f;
            const float barW = w - 136.0f;
            dl->AddLine(ImVec2(barX, ty + 6.0f), ImVec2(barX + barW, ty + 6.0f), IM_COL32(55, 62, 88, 255));
            const float keys[4] = {0.0f, 0.34f, 0.58f, 1.0f};
            for (float kf : keys) {
                const float kx = barX + kf * barW;
                dl->AddCircleFilled(ImVec2(kx, ty + 6.0f), 3.6f, IM_COL32(246, 114, 174, 255));
            }
        }
        const float playheadX = p0.x + 128.0f + (clip->timer / std::max(clip->end, 0.01f)) * (w - 136.0f);
        dl->AddLine(ImVec2(playheadX, p0.y), ImVec2(playheadX, p0.y + h), IM_COL32(110, 235, 255, 255), 2.0f);
        ImGui::Dummy(ImVec2(w, h + 4.0f));
    }

    // Audio Waveform + FFT Spectrum Histogram
    const auto& wave = audio_.recentMixedWaveform();
    if (!wave.empty()) {
        ImGui::PlotLines("3D Mix Out", wave.data(), static_cast<int>(std::min<std::size_t>(wave.size(), 180u)),
                         0, nullptr, -0.8f, 0.8f, ImVec2(0.0f, 38.0f));
    }
    const auto& spec = audio_.latestLipSync().spectrumBins;
    ImGui::PlotHistogram("Formant FFT", spec.data(), static_cast<int>(spec.size()),
                         0, nullptr, 0.0f, 0.35f, ImVec2(0.0f, 38.0f));
    ImGui::End();
}

void SakuraEditorLayer::DrawProjectAndNetworkPanel() {
    ImGui::Begin("Project, Packaging & Network");
    ImGui::TextColored(ImVec4(0.96f, 0.58f, 0.78f, 1.0f), "Project: %s v%s",
                       projectSettings_.projectName.c_str(), projectSettings_.version.c_str());
    ImGui::Text("Startup: %s", projectSettings_.startupScript.c_str());
    ImGui::Checkbox("RLE/LZ Compress .sakupak", &projectSettings_.compressPackage);
    if (ImGui::Button("Build Standalone .sakupak", ImVec2(-1.0f, 0.0f))) {
        BuildStandalonePackage("build/packages/SakuraShrineChronicles.sakupak");
    }
    if (lastBuiltPakBytes_ > 0u) {
        ImGui::TextColored(ImVec4(0.52f, 0.95f, 0.72f, 1.0f), "Packed: %zu bytes (%zu assets)",
                           lastBuiltPakBytes_, packager_.assets().size());
    }

    ImGui::Separator();
    const auto& net = network_.telemetry();
    ImGui::TextColored(ImVec4(0.55f, 0.88f, 1.0f, 1.0f), "Multiplayer Replication (UDP)");
    ImGui::Text("Host 127.0.0.1:%u | RTT: %.2f ms", net.port, net.rttMilliseconds);
    ImGui::Text("Sent: %u pkts (%u B) | Recv: %u pkts", net.packetsSent, net.bytesSent, net.packetsReceived);
    const auto& rep = network_.latestReplicatedState();
    ImGui::TextDisabled("Rep Avatar Seq #%u | Happy %.2f | t=%.2fs",
                        rep.sequence, rep.happyWeight, rep.animTimer);
    if (!net.recentRpcLog.empty()) {
        ImGui::TextColored(ImVec4(0.98f, 0.82f, 0.48f, 1.0f), "%s", net.recentRpcLog.back().c_str());
    }
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.62f, 0.96f, 0.78f, 1.0f), "Vulkan 1.3 RHI, DDGI & Production Runtime");
    ImGui::Text("PSOs Cached: %zu | Async Timeline: #%llu",
                psoCache_.cachedPermutationCount(),
                static_cast<unsigned long long>(asyncCompute_.currentTimelineValue()));
    ImGui::Text("DDGI Probes: %d | Clustered Lights: %u (%u froxels)",
                ddgiVolume_.probeCount(),
                clusteredLights_.activeLightCount(),
                clusteredLights_.nonEmptyClusterCount());
    ImGui::Text("Meshlets: %u | VRS Saved: %.1f%% | VT Pages: %u",
                totalBuiltMeshlets_,
                latestVrsStats_.savedFragmentPercent,
                virtualTextures_.telemetry().residentPages);
    ImGui::Text("Jolt v5: %u bodies | BVH: %zu tris | RmlUi: %u draws",
                joltPhysics_.telemetry().totalBodies,
                sceneBvh_.triangleCount(),
                rmlHud_.stats().drawCalls);
    ImGui::End();
}

void SakuraEditorLayer::DrawGame1ArenaViewportPanel() {
    ImGui::Begin("Playable Game #1: Shrine Arena");
    if (!game1Initialized_) {
        RefreshGame1ViewportRender();
    }

    // Top Playable Game #1 Toolbar: Action Triggers, Language Switcher & Debug Overlays
    if (ImGui::SmallButton(ICON_PH_PLAY " Step 12f")) {
        for (int i = 0; i < 12; ++i) {
            game1Slice_.input().setButtonRaw(InputButton::KeyW, true);
            game1Slice_.input().setButtonRaw(InputButton::MouseLeft, (i == 0 || i == 6));
            game1Slice_.stepFrame(1.0f / 60.0f);
        }
        game1Slice_.input().setButtonRaw(InputButton::KeyW, false);
        game1Slice_.input().setButtonRaw(InputButton::MouseLeft, false);
        RefreshGame1ViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_PH_SWORD " Heavy Finisher")) {
        game1Slice_.input().setButtonRaw(InputButton::MouseRight, true);
        game1Slice_.stepFrame(1.0f / 60.0f);
        game1Slice_.input().setButtonRaw(InputButton::MouseRight, false);
        for (int i = 0; i < 12; ++i) game1Slice_.stepFrame(1.0f / 60.0f);
        RefreshGame1ViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_PH_LIGHTNING " Dash-Cancel")) {
        game1Slice_.input().setButtonRaw(InputButton::KeyLeftShift, true);
        game1Slice_.input().setButtonRaw(InputButton::KeyD, true);
        game1Slice_.stepFrame(1.0f / 60.0f);
        game1Slice_.input().setButtonRaw(InputButton::KeyLeftShift, false);
        game1Slice_.input().setButtonRaw(InputButton::KeyD, false);
        for (int i = 0; i < 6; ++i) game1Slice_.stepFrame(1.0f / 60.0f);
        RefreshGame1ViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_PH_PLUS_CIRCLE " Spawn Komainu")) {
        game1Slice_.spawnPrefabByName("AstralKomainuGuardian", {1.25f, 0.0f, -1.65f}, 3.14f);
        RefreshGame1ViewportRender();
    }
    ImGui::SameLine();
    auto switchLang = [this](const char* lang) {
        game1Slice_.localization().setActiveLanguage(lang);
        game1Slice_.uiSuite().applyLocalizedStrings(
            [this](const std::string& k, const std::string& fb) { return game1Slice_.localization().get(k, fb); });
        RefreshGame1ViewportRender();
    };
    if (ImGui::SmallButton("EN")) switchLang("en");
    ImGui::SameLine();
    if (ImGui::SmallButton("JA")) switchLang("ja");
    ImGui::SameLine();
    if (ImGui::SmallButton("ES")) switchLang("es");
    ImGui::SameLine();
    if (ImGui::Checkbox("Hitboxes", &game1Slice_.drawHitboxHurtboxGizmos)) {
        RefreshGame1ViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Voxel A*", &game1Slice_.drawEnemyNavPaths)) {
        RefreshGame1ViewportRender();
    }

    // Live keyboard forwarding when viewport hovered!
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        (ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_A) ||
         ImGui::IsKeyDown(ImGuiKey_S) || ImGui::IsKeyDown(ImGuiKey_D) ||
         ImGui::IsKeyPressed(ImGuiKey_J) || ImGui::IsKeyPressed(ImGuiKey_K) ||
         ImGui::IsKeyPressed(ImGuiKey_Space))) {
        game1Slice_.input().setButtonRaw(InputButton::KeyW, ImGui::IsKeyDown(ImGuiKey_W));
        game1Slice_.input().setButtonRaw(InputButton::KeyA, ImGui::IsKeyDown(ImGuiKey_A));
        game1Slice_.input().setButtonRaw(InputButton::KeyS, ImGui::IsKeyDown(ImGuiKey_S));
        game1Slice_.input().setButtonRaw(InputButton::KeyD, ImGui::IsKeyDown(ImGuiKey_D));
        game1Slice_.input().setButtonRaw(InputButton::KeySpace, ImGui::IsKeyDown(ImGuiKey_Space));
        game1Slice_.input().setButtonRaw(InputButton::KeyJ, ImGui::IsKeyDown(ImGuiKey_J));
        game1Slice_.input().setButtonRaw(InputButton::KeyK, ImGui::IsKeyDown(ImGuiKey_K));
        game1Slice_.stepFrame(1.0f / 60.0f);
        RefreshGame1ViewportRender();
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (game1ViewportImage_ != nullptr && avail.x > 32.0f && avail.y > 32.0f) {
        const float aspect = static_cast<float>(game1ViewportImage_->GetWidth()) /
                             static_cast<float>(std::max(1u, game1ViewportImage_->GetHeight()));
        ImVec2 drawSz = avail;
        if (drawSz.x / drawSz.y > aspect) {
            drawSz.x = drawSz.y * aspect;
        } else {
            drawSz.y = drawSz.x / aspect;
        }
        ImGui::Image(game1ViewportImage_->GetDescriptorSet(), drawSz);
    }
    ImGui::End();
}

void SakuraEditorLayer::DrawGame1SystemsInspectorPanel() {
    ImGui::Begin("Game #1 Vertical Slice Inspector");
    ImGui::TextColored(ImVec4(0.98f, 0.62f, 0.82f, 1.0f),
                       ICON_PH_SPARKLE " Wicked-Parity Game #1 Modules (v0.7.0)");
    ImGui::Separator();

    // 1. RenderPath State Machine + CanvasScaler + Dual-Backend RmlUi GPU Stream
    ImGui::TextColored(ImVec4(0.45f, 0.92f, 0.88f, 1.0f), "1. RenderPath, CanvasScaler & RmlUi Dual-Backend");
    ImGui::Text("Active Phase: %s | Lang: [%s]",
                renderPathPhaseName(game1Slice_.currentPhase()),
                game1Slice_.localization().activeLanguage().c_str());
    RmlGpuDrawStream rmlStream{};
    game1Slice_.uiSuite().captureGpuDrawStream(
        rmlStream, game1Slice_.canvas().physicalWidth(), game1Slice_.canvas().physicalHeight());
    vk13::RmlUiVulkan2DPassPlan vk2dPlan{};
    vk2dPlan.configure(sizeof(RmlGpuVertex));
    ImGui::Text("RmlUi GPU Stream: %zu verts (%u B) | %zu idx | %zu draws",
                rmlStream.vertices.size(), vk2dPlan.bindingDesc.stride,
                rmlStream.indices.size(), rmlStream.commands.size());
    ImGui::Text("CanvasScaler: %ux%u -> Virtual %ux%u (dpRatio %.2fx)",
                game1Slice_.canvas().physicalWidth(), game1Slice_.canvas().physicalHeight(),
                game1Slice_.canvas().virtualWidth, game1Slice_.canvas().virtualHeight,
                game1Slice_.canvas().effectiveDpRatio());
    if (ImGui::SmallButton("Title Menu")) {
        game1Slice_.activatePath(RenderPathPhase::TitleMenuPath, false);
        RefreshGame1ViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Async Load")) {
        game1Slice_.activatePath(RenderPathPhase::LoadingScreenPath, false);
        game1Slice_.stepFrame(1.0f / 60.0f);
        RefreshGame1ViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Active Arena")) {
        game1Slice_.startNewArenaCampaign(true);
        RefreshGame1ViewportRender();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Victory Screen")) {
        game1Slice_.activatePath(RenderPathPhase::VictoryResultPath, false);
        RefreshGame1ViewportRender();
    }

    ImGui::Separator();
    // 2. Combat Hitboxes/Hurtboxes, Hit-Stop & Spring-Arm Camera
    ImGui::TextColored(ImVec4(0.98f, 0.78f, 0.42f, 1.0f), "2. Capsule Hitboxes, Hit-Stop & Spring-Arm");
    const auto& sc = game1Slice_.score();
    ImGui::Text("Wave: %d/%d | Combo: %dx (Max %dx) | Defeats: %d | Score: %d",
                sc.currentWave, sc.totalWaves, sc.currentComboHits, sc.maxComboHits,
                sc.enemiesDefeated, sc.totalScore);
    ImGui::Text("Active Swings: %u | Hit-Stop: %.3fs | 2f Flash: %s",
                game1Slice_.combat().activeSwingCount(),
                game1Slice_.combat().hitStopRemaining(),
                game1Slice_.combat().isTwoFrameImpactFlashActive() ? "ON" : "Idle");
    ImGui::Text("Spring-Arm Dist: %.2fm / %.2fm (%s) | Lock-On: %s",
                game1Slice_.springCamera().currentArmLength(),
                game1Slice_.springCamera().targetArmLength,
                game1Slice_.springCamera().wasClippedLastFrame() ? "CLIPPED" : "Clear",
                game1Slice_.springCamera().isLockOnActive() ? "LOCKED" : "Free");

    ImGui::Separator();
    // 3. Prefab Registry + VoxelNavGrid 48x48 A* Enemy AI
    ImGui::TextColored(ImVec4(0.62f, 0.96f, 0.74f, 1.0f), "3. PrefabRegistry & VoxelNavGrid (%dx%d) A*",
                       game1Slice_.voxelNav().resX(), game1Slice_.voxelNav().resZ());
    ImGui::Text("Blocked Voxels: %zu | Spawned Prefab Instances: %zu",
                game1Slice_.voxelNav().blockedCellCount(),
                game1Slice_.spawnedInstances().size());
    for (const auto& inst : game1Slice_.spawnedInstances()) {
        if (!inst.active) continue;
        const HurtboxCombatant* hc = game1Slice_.combat().findCombatant(inst.rootEntity);
        const int curHp = hc ? hc->hp : 0;
        const int maxHp = hc ? hc->maxHp : 0;
        ImGui::BulletText("%s [%s]: HP %d/%d @ (%.1f, %.1f)",
                          inst.prefabName.c_str(), enemyAIStateName(inst.aiState),
                          curHp, maxHp, inst.position.x, inst.position.z);
    }
    if (ImGui::SmallButton("Save Arena YAML")) {
        PrefabRegistry::saveSceneInstancesYaml("assets/scenes/shrine_arena_wave1.yaml",
                                               "SakuraShrineArena_Wave1",
                                               game1Slice_.spawnedInstances());
    }

    ImGui::Separator();
    // 4. Engine Pub/Sub EventBus Log
    ImGui::TextColored(ImVec4(0.76f, 0.68f, 1.0f, 1.0f), "4. EventBus Pub/Sub Stream (%llu events)",
                       static_cast<unsigned long long>(game1Slice_.eventBus().totalPublishedCount()));
    const auto& hist = game1Slice_.eventBus().recentHistory();
    const std::size_t startIdx = hist.size() > 5u ? (hist.size() - 5u) : 0u;
    for (std::size_t i = startIdx; i < hist.size(); ++i) {
        ImGui::TextDisabled("[%s] %s (%d)",
                            hist[i].name.c_str(), hist[i].payload.c_str(), hist[i].intParam);
    }
    ImGui::End();
}

} // namespace sakura::editor
