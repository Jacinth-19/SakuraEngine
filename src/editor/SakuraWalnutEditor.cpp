#include "sakura/editor/SakuraWalnutEditor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

#include "imgui.h"
#include "imgui_internal.h"

namespace sakura::editor {

namespace {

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

    // 5. Initialize ShaderGraph Presets + Compile GLSL 450
    shaderGraphs_.push_back(ShaderGraph::makeAnimeSkinSdfPreset());
    shaderGraphs_.push_back(ShaderGraph::makeCelestialHairAngelRingPreset());
    shaderGraphs_.push_back(ShaderGraph::makeSpiritBladeAuraPreset());
    cachedGlslSource_ = shaderGraphs_[0].compileToGLSL();

    // 6. Initialize Real UDP Localhost Multiplayer Replication Session
    if (network_.startLocalHostAndClient(0u)) {
        lua_.backlog().post(BackLogLevel::Network,
            "Bound non-blocking UDP server & client on 127.0.0.1:" + std::to_string(network_.telemetry().port), 0.0f);
    }

    // 7. Wire Lua 5.4 Scripting Engine & Execute Startup Coroutine Script
    LuaEngineBindings lb{};
    lb.ecs = &ecs_;
    lb.animeRig = &rig_;
    lb.audio = &audio_;
    lb.weather = &weather_;
    lb.emitters = &emitters_;
    lb.onNetworkSend = [this](const std::string& msg) { network_.sendRpcEvent(msg); };
    lua_.setBindings(lb);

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
    PopulateAssetThumbnails();
    RefreshShaderPreview();
    RefreshViewportRender();
}

void SakuraEditorLayer::OnDetach() {
    audio_.stopHardwareDevice();
    network_.stop();
}

void SakuraEditorLayer::SetWorkspaceLayout(EditorWorkspaceLayout layout) {
    layoutMode_ = layout;
    dockInitialized_ = false;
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

    renderer::ImageRGBA8 frame = swRenderer_.renderFrame(rig_, viewportSettings_);

    // Draw interactive 3D Transform Gizmo on selected entity!
    if (const auto* selTr = ecs_.transforms.get(selectedEntity_)) {
        viewportGizmo_.operation = static_cast<GizmoOperation>(std::clamp(gizmoMode_, 0, 2));
        viewportGizmo_.drawOntoImage(frame, projMat * viewMat, selTr->translationLocal);
    }

    // Composite live RmlUi 6.2 HTML/CSS Anime Action HUD!
    if (showRmlHudOverlay_) {
        rmlHud_.renderOverlayOnto(frame);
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
}

void SakuraEditorLayer::OnUpdate(float ts) {
    ++frameCounter_;
    if (!isPlaying_) {
        return;
    }

    simTime_ += ts;

    // 1. Step ECS Animation Channels + Trigger Callbacks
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

    // 2. Step Lua 5.4 Coroutines (waitSeconds / wakeUpWaitingThreads)
    lua_.update(ts);

    // 3. Step 3D Audio Mixer + Real-Time Formant Lip-Sync -> ExpressionComponent
    SoundInstance3D s3d{};
    s3d.listenerPos = viewportSettings_.camera.position;
    s3d.emitterPos = rig_.headWorldPosition;
    audio_.update3D(voiceInstId_, s3d);
    audio_.mixFrame(ts, &rig_.expressions);

    // 4. Step Jolt Physics v5, AnimStateMachine, NavMesh AI Crowd & Wicked Anime Rig!
    joltPhysics_.stepCharacterController({0.0f, 0.0f, 0.0f}, false, ts);
    joltPhysics_.stepSimulation(ts, 1);

    AnimParameters ap{};
    ap.moveSpeed = 0.0f;
    ap.onGround = joltPhysics_.characterState().onGround;
    animFsm_.update(ts, ap);
    aiCrowd_.updateAgents(ts, navMesh_, {0.0f, 0.0f, 0.0f});

    rig_.stepSimulation(ts, simTime_, viewportSettings_.camera.position);

    // Step GGPO Rollback Fighter Simulation + RmlUi Reactive DataModel!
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
}

void SakuraEditorLayer::RenderMainMenuBar() {
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("Save Project (.sakuproj)", "Ctrl+S")) {}
        if (ImGui::MenuItem("Build Standalone .sakupak Archive", "Ctrl+B")) {
            BuildStandalonePackage("build/packages/SakuraShrineChronicles.sakupak");
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exit", "Alt+F4")) {
            Walnut::Application::Get().Close();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit")) {
        if (ImGui::MenuItem("Undo", "Ctrl+Z", false, undoHistory_.canUndo())) {
            undoHistory_.undo();
        }
        if (ImGui::MenuItem("Redo", "Ctrl+Y", false, undoHistory_.canRedo())) {
            undoHistory_.redo();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Workspace")) {
        if (ImGui::MenuItem("Main Scene & Anime Studio", "F5", layoutMode_ == EditorWorkspaceLayout::MainSceneStudio)) {
            SetWorkspaceLayout(EditorWorkspaceLayout::MainSceneStudio);
        }
        if (ImGui::MenuItem("ShaderGraph, Timeline & Packager", "F6", layoutMode_ == EditorWorkspaceLayout::ShaderGraphAndSequencer)) {
            SetWorkspaceLayout(EditorWorkspaceLayout::ShaderGraphAndSequencer);
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Anime")) {
        ImGui::MenuItem("2D SDF Face Shadow", nullptr, &viewportSettings_.advancedAnime.sdfFaceShadowEnabled);
        ImGui::MenuItem("Stencil See-Through Eyes Over Bangs", nullptr, &viewportSettings_.advancedAnime.stencilSeeThroughEyes);
        ImGui::MenuItem("Screen-Space Hair Fringe Cast Shadow", nullptr, &viewportSettings_.advancedAnime.screenSpaceHairShadow);
        ImGui::MenuItem("Radial Manga Speed Lines", nullptr, &viewportSettings_.advancedAnime.radialSpeedLines);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Scripting")) {
        if (ImGui::MenuItem("Re-run ShrineDirector.lua")) {
            lua_.runText(LuaScriptEngine::makeDefaultSakuraStartupScript(), "=ShrineDirector.lua");
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Network")) {
        ImGui::Text("UDP Host 127.0.0.1:%u (Online)", network_.telemetry().port);
        ImGui::EndMenu();
    }

    // Right-aligned Studio Status Badge in Menubar
    const float rightOffset = ImGui::GetWindowWidth() - 515.0f;
    if (rightOffset > 380.0f) {
        ImGui::SameLine(rightOffset);
        ImGui::TextColored(ImVec4(0.96f, 0.56f, 0.76f, 1.0f),
                           "SakuraEngine x Walnut | Lua 5.4 | UDP :%u | VRM 1.0 + Wicked Toon",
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

    ImGuiID dockMain = dockspaceId;
    ImGuiID dockLeft = 0, dockRight = 0, dockBottom = 0;

    ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Left, 0.20f, &dockLeft, &dockMain);
    ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.27f, &dockRight, &dockMain);
    ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, 0.31f, &dockBottom, &dockMain);

    ImGuiID dockLeftBottom = 0;
    ImGui::DockBuilderSplitNode(dockLeft, ImGuiDir_Down, 0.44f, &dockLeftBottom, &dockLeft);

    ImGuiID dockBottomRight = 0;
    ImGui::DockBuilderSplitNode(dockBottom, ImGuiDir_Right, 0.48f, &dockBottomRight, &dockBottom);

    if (layoutMode_ == EditorWorkspaceLayout::MainSceneStudio) {
        ImGui::DockBuilderDockWindow("Scene Hierarchy", dockLeft);
        ImGui::DockBuilderDockWindow("Project, Packaging & Network", dockLeftBottom);
        ImGui::DockBuilderDockWindow("3D Anime Viewport", dockMain);
        ImGui::DockBuilderDockWindow("Inspector", dockRight);
        ImGui::DockBuilderDockWindow("Content & Asset Browser", dockBottom);
        ImGui::DockBuilderDockWindow("Console & Lua 5.4 REPL", dockBottomRight);
    } else {
        activeGraphIdx_ = 1; // Showcase CelestialHair_KajiyaAngelRing ShaderGraph in ShaderGraph workspace!
        RefreshShaderPreview();
        ImGuiID dockCenterRight = 0;
        ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, 0.44f, &dockCenterRight, &dockMain);
        ImGui::DockBuilderDockWindow("Scene Hierarchy", dockLeft);
        ImGui::DockBuilderDockWindow("Content & Asset Browser", dockLeftBottom);
        ImGui::DockBuilderDockWindow("ShaderGraph Node Editor", dockMain);
        ImGui::DockBuilderDockWindow("3D Anime Viewport", dockCenterRight);
        ImGui::DockBuilderDockWindow("Inspector", dockRight);
        ImGui::DockBuilderDockWindow("Project, Packaging & Network", dockRight);
        ImGui::DockBuilderDockWindow("Animation & Audio Lip-Sync", dockBottom);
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

    DrawHierarchyPanel();
    DrawProjectAndNetworkPanel();
    if (layoutMode_ == EditorWorkspaceLayout::MainSceneStudio) {
        DrawViewportPanel();
        DrawConsoleAndLuaPanel();
    } else {
        DrawViewportPanel();
        DrawShaderGraphPanel();
        DrawConsoleAndLuaPanel();
        DrawTimelineAndAudioPanel();
        if (justBuiltDock) {
            ImGui::SetWindowFocus("Project, Packaging & Network");
            ImGui::SetWindowFocus("ShaderGraph Node Editor");
        }
    }
    DrawInspectorPanel();
    DrawAssetBrowserPanel();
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

    // Viewport Studio Toolbar
    if (ImGui::Button(isPlaying_ ? "|| Pause" : "> Play", ImVec2(72.0f, 0.0f))) {
        isPlaying_ = !isPlaying_;
    }
    ImGui::SameLine();
    if (ImGui::Button("Step", ImVec2(48.0f, 0.0f))) {
        const bool was = isPlaying_;
        isPlaying_ = true;
        OnUpdate(1.0f / 60.0f);
        RefreshViewportRender();
        isPlaying_ = was;
    }
    ImGui::SameLine();
    if (ImGui::Button("Katana Shockwave!", ImVec2(126.0f, 0.0f))) {
        joltPhysics_.applyKatanaShockwaveImpulse({0.0f, 0.4f, 0.2f}, 3.5f, 42.0f);
        joltPhysics_.stepSimulation(1.0f / 30.0f, 2);
        emitters_[1].burst(48, emitters_[1].emitterPosition);
        RefreshViewportRender();
    }
    ImGui::SameLine();
    ImGui::RadioButton("Move", &gizmoMode_, 0); ImGui::SameLine();
    ImGui::RadioButton("Rotate", &gizmoMode_, 1); ImGui::SameLine();
    ImGui::RadioButton("Scale", &gizmoMode_, 2); ImGui::SameLine();
    if (ImGui::Checkbox("BVH RT", &viewportSettings_.enableHybridRayTracing)) {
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
    if (ImGui::Checkbox("Gizmos", &rig_.config.drawDebugGizmos)) {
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

        // Interactive 3D Viewport Mouse Ray-Picking & 3D Axis Handle Dragging + UndoHistory!
        if (ImGui::IsItemHovered() || viewportGizmo_.isDragging()) {
            const ImVec2 mp = ImGui::GetMousePos();
            const Vec2 localMouse{
                (mp.x - imgPos.x) * (static_cast<float>(viewportSettings_.width) / std::max(1.0f, avail.x)),
                (mp.y - imgPos.y) * (static_cast<float>(viewportSettings_.height) / std::max(1.0f, avail.y))};
            const Vec2 vpPx{static_cast<float>(viewportSettings_.width), static_cast<float>(viewportSettings_.height)};
            const float aspect = vpPx.x / std::max(1.0f, vpPx.y);
            const Mat4 vpMat = perspective(radians(viewportSettings_.camera.verticalFovDeg), aspect, 0.1f, 80.0f) *
                               lookAt(viewportSettings_.camera.position, viewportSettings_.camera.target, {0.0f, 1.0f, 0.0f});

            rmlHud_.processMouseMove(static_cast<int>(localMouse.x), static_cast<int>(localMouse.y));
            viewportGizmo_.operation = static_cast<GizmoOperation>(std::clamp(gizmoMode_, 0, 2));

            if (auto* selTr = ecs_.transforms.get(selectedEntity_)) {
                viewportGizmo_.hoveredAxis = viewportGizmo_.hitTestHandles(localMouse, vpPx, vpMat, selTr->translationLocal);

                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    if (viewportGizmo_.hoveredAxis != GizmoAxis::None) {
                        TransformSnapshot initSnap{selTr->translationLocal, {0.0f, 0.0f, 0.0f}, selTr->scaleLocal};
                        viewportGizmo_.beginDrag(viewportGizmo_.hoveredAxis, localMouse, initSnap);
                    } else {
                        // Unproject 3D picking ray against SAH SceneBVH!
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

    // Graph selector + live preview orb
    ImGui::TextColored(ImVec4(0.55f, 0.88f, 1.0f, 1.0f), "Active Graph:");
    ImGui::SameLine();
    for (std::size_t i = 0; i < shaderGraphs_.size(); ++i) {
        if (i > 0) ImGui::SameLine();
        const bool sel = (activeGraphIdx_ == i);
        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.82f, 0.30f, 0.52f, 1.0f));
        if (ImGui::SmallButton(shaderGraphs_[i].name.c_str())) {
            activeGraphIdx_ = i;
            RefreshShaderPreview();
        }
        if (sel) ImGui::PopStyleColor();
    }

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float rightPaneW = 210.0f;
    const ImVec2 canvasSize(std::max(180.0f, avail.x - rightPaneW - 8.0f), std::max(160.0f, avail.y));

    ImGui::BeginChild("NodeCanvas", canvasSize, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 cMax(origin.x + canvasSize.x, origin.y + canvasSize.y);

    // Subtle dark blueprint grid
    dl->AddRectFilled(origin, cMax, IM_COL32(17, 19, 27, 255));
    for (float gx = 0.0f; gx < canvasSize.x; gx += 28.0f) {
        dl->AddLine(ImVec2(origin.x + gx, origin.y), ImVec2(origin.x + gx, cMax.y), IM_COL32(36, 40, 56, 160));
    }
    for (float gy = 0.0f; gy < canvasSize.y; gy += 28.0f) {
        dl->AddLine(ImVec2(origin.x, origin.y + gy), ImVec2(cMax.x, origin.y + gy), IM_COL32(36, 40, 56, 160));
    }

    const ShaderGraph& graph = shaderGraphs_[activeGraphIdx_];
    constexpr float kNodeW = 168.0f;
    constexpr float kHeaderH = 22.0f;
    constexpr float kPinRowH = 18.0f;

    auto pinScreenPos = [&](const ShaderNode& n, std::uint32_t pinId, bool isOut) -> ImVec2 {
        const auto& vec = isOut ? n.outputs : n.inputs;
        for (std::size_t k = 0; k < vec.size(); ++k) {
            if (vec[k].id == pinId) {
                return ImVec2(origin.x + n.posX + (isOut ? kNodeW : 0.0f),
                              origin.y + n.posY + kHeaderH + 10.0f + static_cast<float>(k) * kPinRowH);
            }
        }
        return ImVec2(origin.x + n.posX, origin.y + n.posY);
    };

    // Draw Cubic Bezier Links
    for (const ShaderLink& l : graph.links()) {
        const ShaderNode* src = nullptr;
        const ShaderNode* dst = nullptr;
        for (const auto& n : graph.nodes()) {
            if (n.id == l.fromNode) src = &n;
            if (n.id == l.toNode) dst = &n;
        }
        if (src != nullptr && dst != nullptr) {
            const ImVec2 p1 = pinScreenPos(*src, l.fromPin, true);
            const ImVec2 p2 = pinScreenPos(*dst, l.toPin, false);
            dl->AddBezierCubic(p1, ImVec2(p1.x + 54.0f, p1.y), ImVec2(p2.x - 54.0f, p2.y), p2,
                               IM_COL32(244, 114, 174, 235), 2.4f);
        }
    }

    // Draw Nodes
    for (const ShaderNode& n : graph.nodes()) {
        const std::size_t rows = std::max<std::size_t>(std::max(n.inputs.size(), n.outputs.size()), 1u);
        const float nodeH = kHeaderH + 10.0f + static_cast<float>(rows) * kPinRowH;
        const ImVec2 nMin(origin.x + n.posX, origin.y + n.posY);
        const ImVec2 nMax(nMin.x + kNodeW, nMin.y + nodeH);

        dl->AddRectFilled(nMin, nMax, IM_COL32(31, 34, 48, 242), 5.0f);
        const bool isMaster = (n.type == ShaderNodeType::AnimeToonMaster || n.type == ShaderNodeType::PBRMaster);
        const ImU32 hdrCol = isMaster ? IM_COL32(198, 62, 118, 255) : IM_COL32(58, 72, 128, 255);
        dl->AddRectFilled(nMin, ImVec2(nMax.x, nMin.y + kHeaderH), hdrCol, 5.0f, ImDrawFlags_RoundCornersTop);
        dl->AddRect(nMin, nMax, IM_COL32(110, 122, 168, 200), 5.0f);
        dl->AddText(ImVec2(nMin.x + 7.0f, nMin.y + 3.0f), IM_COL32(255, 255, 255, 255), n.title.c_str());

        for (std::size_t k = 0; k < n.inputs.size(); ++k) {
            const ImVec2 p(nMin.x, nMin.y + kHeaderH + 10.0f + static_cast<float>(k) * kPinRowH);
            dl->AddCircleFilled(p, 4.5f, pinTypeColor(n.inputs[k].type));
            dl->AddText(ImVec2(p.x + 8.0f, p.y - 7.0f), IM_COL32(215, 222, 240, 255), n.inputs[k].name.c_str());
        }
        for (std::size_t k = 0; k < n.outputs.size(); ++k) {
            const ImVec2 p(nMax.x, nMin.y + kHeaderH + 10.0f + static_cast<float>(k) * kPinRowH);
            dl->AddCircleFilled(p, 4.5f, pinTypeColor(n.outputs[k].type));
            const ImVec2 tsz = ImGui::CalcTextSize(n.outputs[k].name.c_str());
            dl->AddText(ImVec2(p.x - tsz.x - 8.0f, p.y - 7.0f), IM_COL32(245, 225, 240, 255), n.outputs[k].name.c_str());
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("ShaderPreviewPane", ImVec2(rightPaneW, canvasSize.y), ImGuiChildFlags_Borders);
    ImGui::TextColored(ImVec4(0.96f, 0.58f, 0.78f, 1.0f), "Live Toon Sphere");
    if (shaderPreviewImage_ != nullptr) {
        ImGui::Image(shaderPreviewImage_->GetTextureID(), ImVec2(128.0f, 128.0f));
    }
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.55f, 0.88f, 1.0f, 1.0f), "Compiled GLSL 450:");
    ImGui::BeginChild("GlslCodeScroll", ImVec2(0.0f, 0.0f));
    ImGui::TextUnformatted(cachedGlslSource_.c_str());
    ImGui::EndChild();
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

} // namespace sakura::editor
