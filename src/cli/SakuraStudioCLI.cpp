#include "sakura/platform/Platform.hpp"
#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/editor/ViewportGizmoUndo.hpp"
#include "sakura/engine/AnimStateMachine.hpp"
#include "sakura/engine/AudioSystem.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
#include "sakura/engine/GpuModernRendering.hpp"
#include "sakura/engine/JoltPhysicsSystem.hpp"
#include "sakura/engine/NavMeshAI.hpp"
#include "sakura/engine/RmlUiSystem.hpp"
#include "sakura/engine/VFXSystem.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"
#include "sakura/vulkan/Vulkan13ModernRHI.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace sakura;
using namespace sakura::anime;
using namespace sakura::renderer;

ExpressionPreset parseEmotion(const std::string& name) {
    if (name == "happy") return ExpressionPreset::Happy;
    if (name == "angry") return ExpressionPreset::Angry;
    if (name == "sad") return ExpressionPreset::Sad;
    if (name == "relaxed") return ExpressionPreset::Relaxed;
    if (name == "surprised") return ExpressionPreset::Surprised;
    if (name == "blink") return ExpressionPreset::Blink;
    if (name == "aa") return ExpressionPreset::Aa;
    return ExpressionPreset::Neutral;
}

int runRenderSuite(const std::string& outDir, std::uint32_t width, std::uint32_t height) {
    std::filesystem::create_directories(outDir);
    SoftwareRenderer renderer;

    const auto t0 = std::chrono::steady_clock::now();

    // Shot 1: Hero VRM Full-Stage Showcase (Victoria Rubin VRM + Kuwahara Sky/Shrine + SDF Face + Stencil Bangs + Kajiya-Kay/MatCap Angel Ring + Smooth Outlines + Spirit Katana + Sakura VFX)
    {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = ExpressionPreset::Happy;
        cfg.emotionWeight = 0.62f;
        cfg.springWindMultiplier = 1.20f;
        cfg.lookAtEnabled = true;
        cfg.lookAtTarget = {0.32f, 1.48f, 2.45f};
        cfg.cartoonSobelOutline = true;
        cfg.capsuleShadowsEnabled = true;
        cfg.ribbonTrailsEnabled = true;
        cfg.blushEnabled = true;
        cfg.toneMapMode = 1; // AgX Punchy
        rig.applyConfig(cfg);

        WeatherComponent weather{};
        weather.windSpeed = 1.35f;
        std::vector<ForceFieldComponent> fields(1);
        std::vector<EmittedParticleSystem> emitters{
            EmittedParticleSystem::makeSakuraPetalPreset(),
            EmittedParticleSystem::makeSpiritSlashSparkPreset(),
            EmittedParticleSystem::makeCelestialAuraPreset()};
        emitters[0].burst(52, emitters[0].emitterPosition);
        emitters[1].burst(36, {0.42f, 1.05f, 0.25f});
        emitters[2].burst(26, {0.0f, 1.05f, 0.0f});
        HairParticleSystem meadow{};
        meadow.regenerateRing(2026u);

        const Vec3 camPos{0.32f, 1.34f, 2.42f};
        for (int i = 0; i < 45; ++i) {
            const float t = 1.5f + static_cast<float>(i) * (1.0f / 60.0f);
            rig.stepSimulation(1.0f / 60.0f, t, camPos);
            for (auto& em : emitters) em.updateCPU(1.0f / 60.0f, t, weather, fields, camPos);
            meadow.updateCPU(1.0f / 60.0f, t, weather, {0.0f, 0.0f, 0.0f});
        }

        std::vector<MeshData> vfxMeshes;
        for (const auto& em : emitters) vfxMeshes.push_back(em.buildBillboardMesh(camPos));
        const MeshData meadowMesh = meadow.buildMesh();

        RenderFrameSettings frame{};
        frame.width = width;
        frame.height = height;
        frame.supersample2x = true;
        frame.elapsedSeconds = 2.25f;
        frame.skyMood = 0;
        frame.camera = {camPos, {0.02f, 1.08f, 0.0f}, 40.0f};
        frame.advancedAnime.sdfFaceShadowEnabled = true;
        frame.advancedAnime.stencilSeeThroughEyes = true;
        frame.advancedAnime.bangOverEyeOpacity = 0.44f;
        frame.advancedAnime.screenSpaceHairShadow = true;
        frame.advancedAnime.kajiyaDualHairSheen = true;
        frame.advancedAnime.matcapAngelRingIntensity = 0.44f;
        frame.advancedAnime.kuwaharaBackground = true;
        frame.advancedAnime.kuwaharaRadius = 3;
        frame.extraAdditiveVfxMeshes = &vfxMeshes;
        frame.hairMeadowMesh = &meadowMesh;

        const ImageRGBA8 img = renderer.renderFrame(rig, frame);
        const std::string path = outDir + "/01_sakura_hero_showcase.png";
        if (!SoftwareRenderer::savePng(path, img)) {
            std::cerr << "Failed to write " << path << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << path << " (" << img.width << "x" << img.height << ")\n";
    }

    // Shot 2: Close-Up VRM Portrait (2D SDF Face Threshold Shadow + Stencil See-Through Eyes/Brows [alpha=0.42] + Screen-Space Hair Fringe Shadow + Kajiya-Kay/MatCap Angel Ring + FFT/MFCC Lip-Sync Vowel!)
    {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = ExpressionPreset::Happy;
        cfg.emotionWeight = 0.48f;
        cfg.forceTalking = false;
        cfg.springWindMultiplier = 0.70f;
        cfg.lookAtEnabled = true;
        cfg.lookAtTarget = {0.14f, 1.56f, 0.92f};
        cfg.cartoonSobelOutline = true;
        cfg.outlineThickness = 1.15f;
        cfg.ribbonTrailsEnabled = false;
        cfg.blushEnabled = true;
        cfg.dofEnabled = true;
        cfg.toneMapMode = 1; // AgX
        rig.applyConfig(cfg);

        // Drive real 512-pt Radix-2 FFT + 13-coeff MFCC + F1/F2 Formant Lip-Sync directly into ExpressionComponent!
        AudioEngine audio{};
        const int voiceSnd = audio.registerSound(AudioEngine::synthesizeAnimeVoiceLine());
        const int voiceInst = audio.createInstance(voiceSnd, AudioSubmixType::Voice, true, false);
        audio.play(voiceInst);

        const Vec3 camPos{0.24f, 1.56f, 0.85f};
        for (int i = 0; i < 34; ++i) {
            audio.mixFrame(1.0f / 60.0f, &rig.expressions);
            rig.stepSimulation(1.0f / 60.0f, 3.1f + static_cast<float>(i) * (1.0f / 60.0f), camPos);
        }

        RenderFrameSettings frame{};
        frame.width = width;
        frame.height = height;
        frame.supersample2x = true;
        frame.elapsedSeconds = 3.66f;
        frame.skyMood = 1; // Warm lateral Golden-Hour key light showcases smooth 2D SDF cheek/nose shadow + fringe cast shadow!
        frame.camera = {camPos, {0.0f, 1.525f, 0.02f}, 27.0f};
        frame.advancedAnime.sdfFaceShadowEnabled = true;
        frame.advancedAnime.stencilSeeThroughEyes = true;
        frame.advancedAnime.bangOverEyeOpacity = 0.42f;
        frame.advancedAnime.screenSpaceHairShadow = true;
        frame.advancedAnime.hairShadowPixelOffset = 9.0f;
        frame.advancedAnime.hairShadowTint = {0.72f, 0.62f, 0.74f};
        frame.advancedAnime.kajiyaDualHairSheen = true;
        frame.advancedAnime.secondarySpecTint = {0.98f, 0.58f, 0.86f};
        frame.advancedAnime.matcapAngelRingIntensity = 0.58f;
        frame.advancedAnime.kuwaharaBackground = true;

        const ImageRGBA8 img = renderer.renderFrame(rig, frame);
        const std::string path = outDir + "/02_wicked_expressions_portrait.png";
        if (!SoftwareRenderer::savePng(path, img)) {
            std::cerr << "Failed to write " << path << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << path << " (" << img.width << "x" << img.height
                  << ") | FFT/MFCC Phoneme=" << audio.latestLipSync().dominantPhoneme
                  << " F1=" << audio.latestLipSync().estimatedF1Hz << "Hz F2=" << audio.latestLipSync().estimatedF2Hz << "Hz\n";
    }

    // Shot 3: Golden Sunset Action Slash (Guilty-Gear Perspective Foreshortening & Motion-Smear Bone Modifiers + High-Wind VRM SpringBones + Halftone Screentones + Radial Speed-Lines!)
    {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = ExpressionPreset::Angry;
        cfg.emotionWeight = 0.76f;
        cfg.springWindMultiplier = 2.25f;
        cfg.lookAtEnabled = true;
        cfg.lookAtTarget = {-0.38f, 1.44f, 2.05f};
        cfg.cartoonSobelOutline = true;
        cfg.capsuleShadowsEnabled = true;
        cfg.lightShaftsEnabled = true;
        cfg.lightShaftsDensity = 0.62f;
        cfg.ribbonTrailsEnabled = true;
        cfg.blushEnabled = false;
        cfg.toneMapMode = 0; // ACES Filmic Sunset
        rig.applyConfig(cfg);
        rig.swordSlashActionMode = true;
        rig.actionSlashPhase = 0.72f;
        if (rig.vrmCharacter != nullptr) {
            rig.vrmCharacter->arcSysModifier.enablePerspectiveForeshortening = true;
            rig.vrmCharacter->arcSysModifier.foregroundLimbScale = 1.52f;
            rig.vrmCharacter->arcSysModifier.perpendicularExpand = 1.24f;
            rig.vrmCharacter->arcSysModifier.enableMotionSmearFrames = true;
            rig.vrmCharacter->arcSysModifier.smearVelocityScale = 0.65f;
            rig.vrmCharacter->arcSysModifier.smearMaxStretchMeters = 0.16f;
        }
        rig.springs.wind.direction = {0.94f, 0.22f, 0.30f};
        rig.springs.wind.speed = 5.4f;

        WeatherComponent weather{};
        weather.windSpeed = 3.2f;
        std::vector<ForceFieldComponent> fields(1);
        EmittedParticleSystem sparks = EmittedParticleSystem::makeSpiritSlashSparkPreset();
        sparks.burst(64, {0.28f, 1.25f, 0.55f});

        const Vec3 camPos{-0.38f, 1.32f, 2.05f};
        for (int i = 0; i < 48; ++i) {
            const float t = 4.2f + static_cast<float>(i) * (1.0f / 60.0f);
            rig.stepSimulation(1.0f / 60.0f, t, camPos);
            sparks.updateCPU(1.0f / 60.0f, t, weather, fields, camPos);
        }
        std::vector<MeshData> vfxMeshes{sparks.buildBillboardMesh(camPos)};

        RenderFrameSettings frame{};
        frame.width = width;
        frame.height = height;
        frame.supersample2x = true;
        frame.elapsedSeconds = 5.0f;
        frame.skyMood = 1; // Golden Sunset Shrine
        frame.camera = {camPos, {0.06f, 1.18f, 0.12f}, 43.0f};
        frame.advancedAnime.sdfFaceShadowEnabled = true;
        frame.advancedAnime.stencilSeeThroughEyes = true;
        frame.advancedAnime.screenSpaceHairShadow = true;
        frame.advancedAnime.kajiyaDualHairSheen = true;
        frame.advancedAnime.kuwaharaBackground = true;
        frame.advancedAnime.halftoneScreentones = true;
        frame.advancedAnime.screentoneScale = 155.0f;
        frame.advancedAnime.radialSpeedLines = true;
        frame.advancedAnime.speedLineIntensity = 0.62f;
        frame.extraAdditiveVfxMeshes = &vfxMeshes;

        const ImageRGBA8 img = renderer.renderFrame(rig, frame);
        const std::string path = outDir + "/03_sunset_wind_springbones_action.png";
        if (!SoftwareRenderer::savePng(path, img)) {
            std::cerr << "Failed to write " << path << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << path << " (" << img.width << "x" << img.height << ")\n";
    }

    // Shot 4: Anime Post-Process FX Suite 4-Up Comparison (Kuwahara Painterly + Screentones | Radial Speed-Lines +Cyber Hologram | Impact Frame #1 B&W | Impact Frame #2 Inverted Flash!)
    {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = ExpressionPreset::Surprised;
        cfg.emotionWeight = 0.72f;
        cfg.springWindMultiplier = 1.65f;
        cfg.lookAtEnabled = true;
        cfg.lookAtTarget = {0.30f, 1.44f, 2.15f};
        cfg.cartoonSobelOutline = true;
        cfg.capsuleShadowsEnabled = true;
        cfg.ribbonTrailsEnabled = true;
        rig.applyConfig(cfg);
        rig.swordSlashActionMode = true;
        rig.actionSlashPhase = 0.64f;
        if (rig.vrmCharacter != nullptr) {
            rig.vrmCharacter->arcSysModifier.enablePerspectiveForeshortening = true;
            rig.vrmCharacter->arcSysModifier.enableMotionSmearFrames = true;
        }

        const Vec3 camPos{0.30f, 1.32f, 2.12f};
        for (int i = 0; i < 40; ++i) {
            rig.stepSimulation(1.0f / 60.0f, 2.2f + static_cast<float>(i) * (1.0f / 60.0f), camPos);
        }

        RenderFrameSettings sub{};
        sub.width = width / 2u;
        sub.height = height / 2u;
        sub.supersample2x = true;
        sub.elapsedSeconds = 2.86f;
        sub.skyMood = 2; // Moonlit Cyber Stage
        sub.camera = {camPos, {0.02f, 1.15f, 0.04f}, 40.0f};
        sub.advancedAnime.kuwaharaBackground = true;
        sub.advancedAnime.kuwaharaRadius = 4;
        sub.advancedAnime.halftoneScreentones = true;
        sub.advancedAnime.screentoneScale = 140.0f;

        // Top-Left: Kuwahara Painterly Sky + Rotated Manga Halftone Screentones
        const ImageRGBA8 tl = renderer.renderFrame(rig, sub);

        // Top-Right: Moonlit Prismatic VFX + Radial Manga Speed-Lines
        rig.config.vfxMode = 6;
        sub.advancedAnime.radialSpeedLines = true;
        sub.advancedAnime.speedLineIntensity = 0.72f;
        const ImageRGBA8 tr = renderer.renderFrame(rig, sub);

        // Bottom-Left: Critical-Hit Impact Frame #1 (Stark Threshold Black & White + Slash Burst)
        rig.config.vfxMode = 0;
        sub.advancedAnime.impactFrameFlash = true;
        sub.advancedAnime.impactFrameInverted = false;
        const ImageRGBA8 bl = renderer.renderFrame(rig, sub);

        // Bottom-Right: Critical-Hit Impact Frame #2 (2nd-Frame Inverted White-to-Black Polarity!)
        sub.advancedAnime.impactFrameInverted = true;
        const ImageRGBA8 br = renderer.renderFrame(rig, sub);

        const ImageRGBA8 quad = SoftwareRenderer::composeQuadBreakdown(
            tl, tr, bl, br,
            "1: KUWAHARA PAINTERLY + SCREENTONES",
            "2: RADIAL MANGA SPEED-LINES + AURA",
            "3: IMPACT FRAME 1 (STARK THRESHOLD)",
            "4: IMPACT FRAME 2 (INVERTED FLASH)");
        const std::string path = outDir + "/08_anime_postfx_impact_quad.png";
        if (!SoftwareRenderer::savePng(path, quad)) {
            std::cerr << "Failed to write " << path << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << path << " (" << quad.width << "x" << quad.height << ")\n";
    }

    // Shot 5: 4-Up Technical Frame-Graph & Wicked Debug Visualizer Breakdown
    {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = ExpressionPreset::Happy;
        cfg.emotionWeight = 0.65f;
        cfg.springWindMultiplier = 1.45f;
        cfg.lookAtEnabled = true;
        cfg.lookAtTarget = {0.34f, 1.46f, 2.28f};
        cfg.cartoonSobelOutline = true;
        cfg.capsuleShadowsEnabled = true;
        cfg.ribbonTrailsEnabled = true;
        rig.applyConfig(cfg);
        if (rig.vrmCharacter != nullptr) {
            rig.vrmCharacter->arcSysModifier = ArcSysBoneSmearModifier{};
        }
        const Vec3 camPos{0.34f, 1.32f, 2.28f};
        for (int i = 0; i < 42; ++i) {
            rig.stepSimulation(1.0f / 60.0f, 2.0f + static_cast<float>(i) * (1.0f / 60.0f), camPos);
        }

        RenderFrameSettings sub{};
        sub.width = width / 2u;
        sub.height = height / 2u;
        sub.supersample2x = true;
        sub.elapsedSeconds = 2.7f;
        sub.skyMood = 0;
        sub.camera = {camPos, {0.0f, 1.12f, 0.0f}, 40.0f};
        sub.advancedAnime.kuwaharaBackground = true;

        sub.debugView = RenderDebugView::FinalLit;
        const ImageRGBA8 tl = renderer.renderFrame(rig, sub);

        sub.debugView = RenderDebugView::ToonAndCapsuleShadow;
        const ImageRGBA8 tr = renderer.renderFrame(rig, sub);

        sub.debugView = RenderDebugView::WorldNormalsAndSobel;
        const ImageRGBA8 bl = renderer.renderFrame(rig, sub);

        sub.debugView = RenderDebugView::WickedGizmoOverlay;
        const ImageRGBA8 br = renderer.renderFrame(rig, sub);

        const ImageRGBA8 quad = SoftwareRenderer::composeQuadBreakdown(tl, tr, bl, br);
        const std::string path = outDir + "/04_engine_framegraph_breakdown.png";
        if (!SoftwareRenderer::savePng(path, quad)) {
            std::cerr << "Failed to write " << path << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << path << " (" << quad.width << "x" << quad.height << ")\n";
    }

    // Shot 6 (09): Full Game-Ready Production In-Game Showcase!
    // (Hybrid SAH BVH Water-Mirror Floor Reflections + RTAO + Soft Sun Shadows + Multi-Biome Highland Terrain +
    //  Vermilion Torii Gate + Jolt Physics v5 Dynamic Crates/Orbs + Live RmlUi 6.2 HTML/CSS Anime Action HUD!)
    {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = ExpressionPreset::Happy;
        cfg.emotionWeight = 0.68f;
        cfg.springWindMultiplier = 1.45f;
        cfg.lookAtEnabled = true;
        cfg.lookAtTarget = {0.36f, 1.44f, 2.75f};
        cfg.cartoonSobelOutline = true;
        cfg.capsuleShadowsEnabled = true;
        cfg.ribbonTrailsEnabled = true;
        cfg.blushEnabled = true;
        cfg.toneMapMode = 1; // AgX Punchy
        rig.applyConfig(cfg);
        if (rig.vrmCharacter != nullptr) {
            rig.vrmCharacter->arcSysModifier = ArcSysBoneSmearModifier{};
        }

        JobSystem jobs(2u);
        TerrainWorld terrain{};
        const Vec3 camPos{0.36f, 1.38f, 2.78f};
        terrain.updateStreaming(camPos, jobs);
        const MeshData terrainMesh = terrain.buildCombinedResidentMesh();
        const MeshData toriiMesh = buildVermilionToriiMesh();

        JoltPhysicsWorld jolt{};
        jolt.buildDefaultShrinePhysicsArena(&terrainMesh);
        jolt.applyKatanaShockwaveImpulse({0.0f, 0.25f, 0.2f}, 3.2f, 24.0f);
        for (int s = 0; s < 22; ++s) {
            jolt.stepCharacterController({0.0f, 0.0f, 0.0f}, false, 1.0f / 60.0f);
            jolt.stepSimulation(1.0f / 60.0f, 1);
            rig.stepSimulation(1.0f / 60.0f, 2.0f + static_cast<float>(s) * (1.0f / 60.0f), camPos);
        }
        const MeshData joltPropsMesh = buildJoltRigidBodiesVisualMesh(
            jolt.bodySnapshots().data(), jolt.bodySnapshots().size());

        WeatherComponent weather{};
        weather.windSpeed = 1.65f;
        std::vector<ForceFieldComponent> fields(1);
        EmittedParticleSystem petals = EmittedParticleSystem::makeSakuraPetalPreset();
        EmittedParticleSystem sparks = EmittedParticleSystem::makeSpiritSlashSparkPreset();
        petals.burst(46, petals.emitterPosition);
        sparks.burst(38, {0.32f, 1.08f, 0.30f});
        for (int s = 0; s < 16; ++s) {
            petals.updateCPU(1.0f / 60.0f, 2.2f + s * 0.016f, weather, fields, camPos);
            sparks.updateCPU(1.0f / 60.0f, 2.2f + s * 0.016f, weather, fields, camPos);
        }
        std::vector<MeshData> vfxMeshes{petals.buildBillboardMesh(camPos), sparks.buildBillboardMesh(camPos)};
        std::vector<MeshData> worldMeshes{terrainMesh, toriiMesh, joltPropsMesh};

        SceneBVH bvh{};
        bvh.appendMesh(toriiMesh, Mat4::identity(), {0.88f, 0.19f, 0.22f}, 9000u);
        bvh.appendMesh(joltPropsMesh, Mat4::identity(), {0.82f, 0.56f, 0.34f}, 9001u);
        for (std::size_t mi = 0u; mi < rig.scene.meshes.size(); ++mi) {
            if (!rig.scene.meshes[mi].indices.empty()) {
                bvh.appendMesh(rig.scene.meshes[mi], rig.lastRootMatrix, {0.92f, 0.74f, 0.84f}, static_cast<std::uint32_t>(mi));
            }
        }
        bvh.buildSAH();

        ClusteredLightGrid lightGrid{};
        const float aspect = static_cast<float>(width) / static_cast<float>(height);
        const Mat4 viewM = lookAt(camPos, {0.0f, 1.10f, -0.15f}, {0.0f, 1.0f, 0.0f});
        std::vector<DynamicPointLight> ptLights{
            {{-0.58f, 1.15f, 0.68f}, 3.4f, {0.38f, 0.88f, 1.0f}, 1.45f},
            {{ 0.66f, 1.25f, 0.62f}, 3.4f, {1.0f, 0.52f, 0.80f}, 1.45f}};
        lightGrid.assignLights(ptLights, viewM, radians(42.0f), aspect, 0.1f, 80.0f);

        RenderFrameSettings frame{};
        frame.width = width;
        frame.height = height;
        frame.supersample2x = true;
        frame.elapsedSeconds = 2.45f;
        frame.skyMood = 0;
        frame.camera = {camPos, {0.0f, 1.10f, -0.15f}, 42.0f};
        frame.advancedAnime.sdfFaceShadowEnabled = true;
        frame.advancedAnime.stencilSeeThroughEyes = true;
        frame.advancedAnime.screenSpaceHairShadow = true;
        frame.advancedAnime.kajiyaDualHairSheen = true;
        frame.advancedAnime.kuwaharaBackground = true;
        frame.extraAdditiveVfxMeshes = &vfxMeshes;
        frame.extraOpaqueWorldMeshes = &worldMeshes;
        frame.hybridRayBvh = &bvh;
        frame.enableHybridRayTracing = true;
        frame.reflectionRoughness = 0.03f;
        frame.clusteredLights = &lightGrid;

        ImageRGBA8 img = renderer.renderFrame(rig, frame);

        RmlUiSystem rml{};
        rml.initialize(static_cast<int>(width), static_cast<int>(height));
        AnimeHudDataModel hud{};
        hud.hp = 945;
        hud.maxHp = 1000;
        hud.spirit = 88;
        hud.comboHits = 17;
        hud.comboRank = "SSS // CELESTIAL SAKURA";
        hud.animState = "HeavyFinisher_Smear";
        hud.bvhRaysStatus = "SAH BVH (" + std::to_string(bvh.triangleCount()) + " tris) // RTAO + Floor Mirror";
        hud.physicsNavStatus = "Jolt Physics v5 (" + std::to_string(jolt.telemetry().totalBodies) + " bodies) + Highland LODs";
        hud.netRollbackStatus = "GGPO Rollback Netcode // miniaudio + Ogg Vorbis";
        rml.updateDataModel(hud, 2.45f);
        rml.renderOverlayOnto(img);

        const std::string path = outDir + "/09_hybrid_bvh_raytracing_jolt_rmlui.png";
        if (!SoftwareRenderer::savePng(path, img)) {
            std::cerr << "Failed to write " << path << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << path << " (" << img.width << "x" << img.height << ")\n";

        // Shot 7 (10): 4-Up Phase-4 Production Engine Architecture Breakdown!
        NavMesh nav{};
        nav.buildFromMesh(terrainMesh, {
            {{-2.15f, 0.0f, -2.95f}, 0.48f},
            {{ 2.15f, 0.0f, -2.95f}, 0.48f},
            {{-0.90f, 0.0f,  0.42f}, 0.40f}});
        const std::vector<Vec3> navPath = nav.findSmoothPath({-2.05f, 0.0f, -2.10f}, {0.85f, 0.0f, 1.35f});

        RenderFrameSettings qf = frame;
        qf.width = width / 2u;
        qf.height = height / 2u;
        qf.supersample2x = true;

        // Top-Left: Hybrid BVH Water-Mirror Reflections + Soft Sun Shadows + RTAO (angled down to showcase full mirror reflection!)
        qf.camera = {{0.24f, 0.72f, 2.35f}, {0.0f, 0.54f, -0.25f}, 46.0f};
        const ImageRGBA8 qTL = renderer.renderFrame(rig, qf);

        // Top-Right: Jolt Physics v5 Shockwave Dynamic Crates & Spirit Orbs
        jolt.applyKatanaShockwaveImpulse({0.0f, 0.20f, 0.35f}, 3.6f, 38.0f);
        for (int k = 0; k < 14; ++k) jolt.stepSimulation(1.0f / 60.0f, 1);
        worldMeshes[2] = buildJoltRigidBodiesVisualMesh(jolt.bodySnapshots().data(), jolt.bodySnapshots().size());
        qf.camera = {{-0.55f, 1.42f, 2.55f}, {0.0f, 0.95f, 0.15f}, 42.0f};
        const ImageRGBA8 qTR = renderer.renderFrame(rig, qf);

        // Bottom-Left: Multi-Biome Highland Terrain LODs + Funnel-Smoothed NavMesh A* Path
        qf.camera = {{1.55f, 2.35f, 3.35f}, {-0.25f, 0.55f, -0.85f}, 46.0f};
        qf.navPathDebug = &navPath;
        const ImageRGBA8 qBL = renderer.renderFrame(rig, qf);
        qf.navPathDebug = nullptr;

        // Bottom-Right: Interactive 3D Viewport Ray-Picked Transform Gizmo + RmlUi Combo/Dialogue HUD
        qf.camera = {camPos, {0.0f, 1.05f, -0.15f}, 42.0f};
        ImageRGBA8 qBR = renderer.renderFrame(rig, qf);
        ViewportTransformGizmo gizmo{};
        gizmo.operation = GizmoOperation::Translate;
        gizmo.hoveredAxis = GizmoAxis::X;
        const Mat4 subVP = perspective(radians(42.0f), aspect, 0.1f, 80.0f) *
                           lookAt(camPos, {0.0f, 1.05f, -0.15f}, {0.0f, 1.0f, 0.0f});
        gizmo.drawOntoImage(qBR, subVP, {0.0f, 0.92f, 0.0f});

        const ImageRGBA8 prodQuad = SoftwareRenderer::composeQuadBreakdown(
            qTL, qTR, qBL, qBR,
            "1: SAH BVH MIRROR + RTAO + SOFT SHADOWS",
            "2: JOLT PHYSICS V5 SHOCKWAVE RIGID BODIES",
            "3: HIGHLAND TERRAIN LODS + NAVMESH A*",
            "4: 3D RAY-PICKED GIZMO + RMLUI 6.2 HUD");
        const std::string pathQuad = outDir + "/10_production_world_navmesh_gizmo_quad.png";
        if (!SoftwareRenderer::savePng(pathQuad, prodQuad)) {
            std::cerr << "Failed to write " << pathQuad << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << pathQuad << " (" << prodQuad.width << "x" << prodQuad.height << ")\n";

        // ====================================================================
        // Shot 8 (11): Part-1 Vulkan 1.3 RHI & Hardware Rendering Breadth 4-Up Breakdown!
        //   (1) 4-Cascade Texel-Snapped CSM Splits | (2) 64v/124t GPU Meshlets + Cone Culling
        //   (3) DDGI Octahedral Irradiance Probes + 1024 Clustered Lanterns | (4) VRS Heatmap + HDR10 PQ Nit Scope
        // ====================================================================
        const Vec3 sunDir = normalize(Vec3{0.42f, 0.78f, 0.46f});
        CascadedShadowMap csm(640u);
        const Mat4 csmCamView = lookAt({0.55f, 1.55f, 3.15f}, {0.0f, 0.95f, -0.45f}, {0.0f, 1.0f, 0.0f});
        csm.updateCascades(csmCamView, radians(46.0f), aspect, 0.1f, 32.0f, sunDir, 0.68f);
        csm.clearDepth();
        csm.rasterizeMesh(toriiMesh, Mat4::identity());
        csm.rasterizeMesh(worldMeshes[2], Mat4::identity());
        for (const auto& dc : rig.buildDrawCalls(2.45f)) {
            if (!dc.isAdditiveTrail && dc.castsShadow && dc.meshIndex < rig.scene.meshes.size()) {
                csm.rasterizeMesh(rig.scene.meshes[dc.meshIndex], dc.worldMatrix);
            }
        }

        // Build textured SceneBVH for DDGI & Progressive Monte Carlo Path Tracer!
        SceneBVH fullGiBvh{};
        std::vector<ImageData> convertedVrmImgs;
        if (rig.vrmCharacter != nullptr) {
            convertedVrmImgs.resize(rig.vrmCharacter->textures.size());
            for (std::size_t ti = 0u; ti < rig.vrmCharacter->textures.size(); ++ti) {
                const auto& vt = rig.vrmCharacter->textures[ti];
                convertedVrmImgs[ti].width = vt.width;
                convertedVrmImgs[ti].height = vt.height;
                convertedVrmImgs[ti].srgb = vt.srgb;
                convertedVrmImgs[ti].pixels = vt.pixels;
            }
        }
        // Glossy courtyard water-mirror disc + multi-biome highland terrain + vermilion Torii + Jolt props
        {
            MeshData mirrorDisc{};
            constexpr int kSegs = 48;
            Vertex centerV{};
            centerV.position[0] = 0.0f; centerV.position[1] = 0.015f; centerV.position[2] = -0.15f;
            centerV.normal[1] = 1.0f;
            centerV.color[0] = 0.34f; centerV.color[1] = 0.30f; centerV.color[2] = 0.44f; centerV.color[3] = 1.0f;
            mirrorDisc.vertices.push_back(centerV);
            for (int s = 0; s <= kSegs; ++s) {
                const float a = static_cast<float>(s) * (6.2831853f / static_cast<float>(kSegs));
                Vertex rv = centerV;
                rv.position[0] = std::cos(a) * 3.85f;
                rv.position[2] = -0.15f + std::sin(a) * 3.85f;
                mirrorDisc.vertices.push_back(rv);
            }
            for (int s = 0; s < kSegs; ++s) {
                mirrorDisc.indices.push_back(0u);
                mirrorDisc.indices.push_back(static_cast<std::uint32_t>(s + 2));
                mirrorDisc.indices.push_back(static_cast<std::uint32_t>(s + 1));
            }
            fullGiBvh.appendMesh(mirrorDisc, Mat4::identity(), {1.0f, 1.0f, 1.0f}, 9100u,
                                 {0.0f, 0.0f, 0.0f}, 0.07f, 0.15f, nullptr, true);
        }
        fullGiBvh.appendMesh(terrainMesh, Mat4::identity(), {1.0f, 1.0f, 1.0f}, 9002u,
                             {0.0f, 0.0f, 0.0f}, 0.85f, 0.0f, nullptr, true);
        fullGiBvh.appendMesh(toriiMesh, Mat4::identity(), {1.0f, 1.0f, 1.0f}, 9000u,
                             {0.06f, 0.01f, 0.01f}, 0.42f, 0.0f, nullptr, true);
        fullGiBvh.appendMesh(worldMeshes[2], Mat4::identity(), {1.0f, 1.0f, 1.0f}, 9001u,
                             {0.0f, 0.0f, 0.0f}, 0.55f, 0.0f, nullptr, true);

        for (const auto& dc : rig.buildDrawCalls(2.45f)) {
            if (dc.isAdditiveTrail || dc.meshIndex >= rig.scene.meshes.size()) continue;
            if (dc.vrmMaterialIndex < 0 && !dc.castsShadow) continue;
            const MeshData& m = rig.scene.meshes[dc.meshIndex];
            if (m.indices.empty()) continue;
            const ImageData* baseTex = nullptr;
            Vec3 tint{1.0f, 1.0f, 1.0f};
            Vec3 emis{0.0f, 0.0f, 0.0f};
            float rough = 0.62f;
            float alphaCutoff = 0.0f;
            if (dc.vrmMaterialIndex >= 0 && rig.vrmCharacter != nullptr &&
                static_cast<std::size_t>(dc.vrmMaterialIndex) < rig.vrmCharacter->materials.size()) {
                const auto& vm = rig.vrmCharacter->materials[static_cast<std::size_t>(dc.vrmMaterialIndex)];
                tint = {vm.baseColor.x, vm.baseColor.y, vm.baseColor.z};
                if (vm.baseTextureIndex >= 0 && static_cast<std::size_t>(vm.baseTextureIndex) < convertedVrmImgs.size()) {
                    baseTex = &convertedVrmImgs[static_cast<std::size_t>(vm.baseTextureIndex)];
                }
                if (vm.alphaMode == VrmAlphaMode::Mask) {
                    alphaCutoff = std::max(0.50f, vm.alphaCutoff);
                } else if (vm.alphaMode == VrmAlphaMode::Blend) {
                    alphaCutoff = 0.62f;
                }
                if (vm.category == VrmSurfaceCategory::EyeHighlight) {
                    emis = {0.95f, 0.95f, 1.0f};
                } else if (vm.category == VrmSurfaceCategory::EyeWhite || vm.category == VrmSurfaceCategory::EyeIris) {
                    emis = tint * 0.48f;
                } else if (vm.category == VrmSurfaceCategory::FaceSkin || vm.category == VrmSurfaceCategory::FaceMouth) {
                    emis = tint * 0.20f;
                }
            } else if (dc.materialIndex < rig.scene.materials.size()) {
                const auto& mu = rig.scene.materials[dc.materialIndex].uniform;
                tint = {mu.baseColorFactor.x, mu.baseColorFactor.y, mu.baseColorFactor.z};
                emis = {
                    std::max(mu.emissiveFactor.x * 1.8f, tint.x > 0.7f && tint.y < 0.4f ? 1.45f : 0.0f),
                    mu.emissiveFactor.y * 1.8f,
                    std::max(mu.emissiveFactor.z * 1.8f, tint.x > 0.7f && tint.y < 0.4f ? 0.58f : 0.0f)};
                rough = 0.18f;
            }
            fullGiBvh.appendMesh(m, dc.worldMatrix, tint, static_cast<std::uint32_t>(dc.meshIndex + 1u),
                                 emis, rough, 0.0f, baseTex, false, alphaCutoff);
        }
        fullGiBvh.buildSAH();

        DDGIVolume ddgi{};
        ddgi.updateProbes(fullGiBvh, sunDir, {1.55f, 1.32f, 1.40f},
                          {0.58f, 0.48f, 0.80f}, {0.38f, 0.32f, 0.46f}, 1u, &jobs);

        ClusteredLightGrid swarmGrid{};
        const auto lanternSwarm = ClusteredLightGrid::generateShrineLanternSwarm(1024u, 2.45f);
        swarmGrid.assignLights(lanternSwarm, csmCamView, radians(46.0f), aspect, 0.1f, 60.0f);

        // Quadrant 1: 4-Cascade Texel-Snapped CSM Split Visualization
        RenderFrameSettings p1f = qf;
        p1f.camera = {{0.55f, 1.55f, 3.15f}, {0.0f, 0.95f, -0.45f}, 46.0f};
        p1f.cascadedShadows = &csm;
        p1f.visualizeCSMCascades = true;
        const ImageRGBA8 rhiTL = renderer.renderFrame(rig, p1f);
        p1f.visualizeCSMCascades = false;

        // Quadrant 2: 64v/124t GPU Meshlets + Normal Cone Culling Visualization
        std::vector<MeshData> meshletWorldMeshes;
        for (const MeshData& wm : worldMeshes) {
            const MeshletGeometry mg = MeshletClusterizer::buildMeshlets(wm);
            meshletWorldMeshes.push_back(MeshletClusterizer::buildMeshletDebugMesh(wm, mg));
        }
        p1f.extraOpaqueWorldMeshes = &meshletWorldMeshes;
        p1f.visualizeMeshletClusters = true;
        p1f.camera = {{0.28f, 1.36f, 2.42f}, {0.0f, 1.05f, -0.10f}, 42.0f};
        const ImageRGBA8 rhiTR = renderer.renderFrame(rig, p1f);
        p1f.visualizeMeshletClusters = false;
        p1f.extraOpaqueWorldMeshes = &worldMeshes;

        // Quadrant 3: DDGI Octahedral Irradiance Probes + 1,024 Clustered Forward+ Lanterns
        p1f.ddgiVolume = &ddgi;
        p1f.ddgiBounceIntensity = 0.85f;
        p1f.drawDDGIProbeGizmos = true;
        p1f.clusteredLights = &swarmGrid;
        p1f.camera = {{-0.48f, 1.48f, 2.85f}, {0.0f, 1.02f, -0.20f}, 44.0f};
        const ImageRGBA8 rhiBL = renderer.renderFrame(rig, p1f);
        p1f.drawDDGIProbeGizmos = false;

        // Quadrant 4: VK_KHR_fragment_shading_rate Adaptive VRS Heatmap (Left) + HDR10 ST.2084 PQ Nit Scope (Right)
        VrsTelemetry vrsStats{};
        p1f.visualizeVRSHeatmap = true;
        p1f.visualizeHDR10NitScope = true;
        p1f.outVrsTelemetry = &vrsStats;
        p1f.camera = {camPos, {0.0f, 1.08f, -0.15f}, 42.0f};
        const ImageRGBA8 rhiBR = renderer.renderFrame(rig, p1f);

        const ImageRGBA8 rhiQuad = SoftwareRenderer::composeQuadBreakdown(
            rhiTL, rhiTR, rhiBL, rhiBR,
            "1: 4-CASCADE TEXEL-SNAPPED CSM SPLITS",
            "2: 64V/124T MESHLETS + CONE CULLING",
            "3: DDGI PROBES + 1024 CLUSTERED LIGHTS",
            "4: VRS 1X1-4X4 | HDR10 ST.2084 PQ NITS");
        const std::string pathRhiQuad = outDir + "/11_vulkan13_csm_ddgi_meshlets_vrs_quad.png";
        if (!SoftwareRenderer::savePng(pathRhiQuad, rhiQuad)) {
            std::cerr << "Failed to write " << pathRhiQuad << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << pathRhiQuad << " (" << rhiQuad.width << "x" << rhiQuad.height
                  << ") | VRS Saved=" << vrsStats.savedFragmentPercent << "%\n";

        // ====================================================================
        // Shot 9 (12): Full 1280x720 Progressive Multi-Bounce Monte Carlo Path Tracer + A-Trous SVGF Denoiser!
        // ====================================================================
        AnimePathTracer pathTracer{};
        PathTracerSettings ptSettings{};
        ptSettings.width = width;
        ptSettings.height = height;
        ptSettings.samplesPerPixel = 12;
        ptSettings.maxBounces = 3;
        ptSettings.svfgAtrousIterations = 3;
        ptSettings.sunAngularRadius = 0.042f;
        ptSettings.enableGlossyFloorMirror = true;
        ptSettings.stylizedAnimeOutline = true;

        std::vector<DynamicPointLight> ptLanterns;
        ptLanterns.push_back({{-0.75f, 1.25f, 0.75f}, 3.6f, {0.32f, 0.82f, 1.0f}, 0.85f});
        ptLanterns.push_back({{ 0.82f, 1.35f, 0.65f}, 3.8f, {1.0f, 0.42f, 0.68f}, 0.95f});
        ptLanterns.push_back({{-1.85f, 1.80f,-0.80f}, 4.5f, {1.0f, 0.58f, 0.26f}, 1.15f});
        ptLanterns.push_back({{ 1.85f, 1.80f,-0.80f}, 4.5f, {1.0f, 0.58f, 0.26f}, 1.15f});

        const Vec3 ptSunDir = normalize(Vec3{-0.46f, 0.72f, 0.52f});
        pathTracer.traceProgressiveSamples(
            fullGiBvh,
            {0.34f, 1.32f, 2.72f}, {0.0f, 0.96f, -0.10f}, 42.0f,
            ptSunDir, {1.32f, 1.12f, 1.02f},
            {0.08f, 0.12f, 0.32f}, {0.88f, 0.50f, 0.64f}, {0.085f, 0.11f, 0.19f},
            ptLanterns, ptSettings, &jobs);

        ImageRGBA8 ptImg{};
        ptImg.width = width;
        ptImg.height = height;
        ptImg.pixels = pathTracer.resolveDenoisedRGBA8(ptSettings);

        RmlUiSystem ptHud{};
        ptHud.initialize(static_cast<int>(width), static_cast<int>(height));
        AnimeHudDataModel ptData{};
        ptData.hp = 1000;
        ptData.maxHp = 1000;
        ptData.spirit = 100;
        ptData.comboHits = 24;
        ptData.comboRank = "PATH TRACED GI // 3-BOUNCE SVGF";
        ptData.animState = "VK_KHR_ray_query";
        ptData.stageTitle = "MONTE CARLO PATH TRACER + DDGI";
        ptData.bvhRaysStatus = "3-Bounce NEE + Glossy Mirror // 3-Pass A-Trous SVGF";
        ptData.physicsNavStatus = "4-Cascade CSM + 64v/124t Meshlets + 1024 Clustered Lights";
        ptData.netRollbackStatus = "Vulkan 1.3 Bindless + Async Compute + HDR10 ST.2084 PQ";
        ptData.dialogueSpeaker = "SAKURA ENGINE v0.5.0 // PART-1 VULKAN 1.3 RHI & HARDWARE GI";
        ptData.dialogueLine = "Multi-bounce Monte Carlo path tracing, DDGI octahedral probes, 4-cascade CSM, meshlets, VRS & HDR10 online!";
        ptHud.updateDataModel(ptData, 2.45f);
        ptHud.renderOverlayOnto(ptImg);

        const std::string pathPt = outDir + "/12_progressive_anime_pathtracer_svgf_gi.png";
        if (!SoftwareRenderer::savePng(pathPt, ptImg)) {
            std::cerr << "Failed to write " << pathPt << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << pathPt << " (" << ptImg.width << "x" << ptImg.height
                  << " | " << pathTracer.accumulatedSamples() << " spp + 3-Pass A-Trous SVGF)\n";
    }

    const auto t1 = std::chrono::steady_clock::now();
    const double secs = std::chrono::duration<double>(t1 - t0).count();
    std::cout << "[SakuraEngine] Suite complete in " << secs << "s (9 multi-sampled VRM, Phase-4 & Part-1 GI renders).\n";
    return 0;
}

int renderGifSequence(const std::string& outDir) {
    std::filesystem::create_directories(outDir);
    SoftwareRenderer renderer;
    WickedAnimeRig rig = WickedAnimeRig::createShowcase();
    WickedEditorConfig cfg{};
    cfg.activeEmotion = ExpressionPreset::Happy;
    cfg.emotionWeight = 0.68f;
    cfg.springWindMultiplier = 1.55f;
    cfg.lookAtEnabled = true;
    cfg.cartoonSobelOutline = true;
    cfg.capsuleShadowsEnabled = true;
    cfg.ribbonTrailsEnabled = true;
    cfg.toneMapMode = 1;
    rig.applyConfig(cfg);
    rig.swordSlashActionMode = true;

    JobSystem jobs(2u);
    TerrainWorld terrain{};
    terrain.updateStreaming({0.0f, 1.35f, 2.65f}, jobs);
    const MeshData terrainMesh = terrain.buildCombinedResidentMesh();
    const MeshData toriiMesh = buildVermilionToriiMesh();

    JoltPhysicsWorld jolt{};
    jolt.buildDefaultShrinePhysicsArena(&terrainMesh);
    jolt.applyKatanaShockwaveImpulse({0.0f, 0.22f, 0.25f}, 3.4f, 28.0f);

    WeatherComponent weather{};
    weather.windSpeed = 1.85f;
    std::vector<ForceFieldComponent> fields(1);
    EmittedParticleSystem petals = EmittedParticleSystem::makeSakuraPetalPreset();
    EmittedParticleSystem sparks = EmittedParticleSystem::makeSpiritSlashSparkPreset();
    petals.burst(42, petals.emitterPosition);
    sparks.burst(44, {0.28f, 1.15f, 0.32f});

    RmlUiSystem rml{};
    rml.initialize(768, 432);

    constexpr int kFrames = 14;
    for (int f = 0; f < kFrames; ++f) {
        const float u = static_cast<float>(f) / static_cast<float>(kFrames);
        const float angle = (u - 0.5f) * 0.52f;
        const Vec3 camPos{std::sin(angle) * 2.68f, 1.34f + 0.06f * std::sin(u * 6.28318f), std::cos(angle) * 2.68f};
        rig.humanoid.lookAtTarget = camPos;
        rig.actionSlashPhase = 0.25f + 0.65f * std::sin(u * 3.14159f);

        for (int s = 0; s < 3; ++s) {
            const float t = 1.8f + (f * 3 + s) * (1.0f / 60.0f);
            jolt.stepSimulation(1.0f / 60.0f, 1);
            rig.stepSimulation(1.0f / 60.0f, t, camPos);
            petals.updateCPU(1.0f / 60.0f, t, weather, fields, camPos);
            sparks.updateCPU(1.0f / 60.0f, t, weather, fields, camPos);
        }

        const MeshData joltMesh = buildJoltRigidBodiesVisualMesh(
            jolt.bodySnapshots().data(), jolt.bodySnapshots().size());
        std::vector<MeshData> worldMeshes{terrainMesh, toriiMesh, joltMesh};
        std::vector<MeshData> vfxMeshes{petals.buildBillboardMesh(camPos), sparks.buildBillboardMesh(camPos)};

        SceneBVH bvh{};
        bvh.appendMesh(toriiMesh, Mat4::identity(), {0.88f, 0.19f, 0.22f}, 9000u);
        bvh.appendMesh(joltMesh, Mat4::identity(), {0.82f, 0.56f, 0.34f}, 9001u);
        for (std::size_t mi = 0u; mi < rig.scene.meshes.size(); ++mi) {
            if (!rig.scene.meshes[mi].indices.empty()) {
                bvh.appendMesh(rig.scene.meshes[mi], rig.lastRootMatrix, {0.92f, 0.74f, 0.84f}, static_cast<std::uint32_t>(mi));
            }
        }
        bvh.buildSAH();

        RenderFrameSettings fs{};
        fs.width = 768u;
        fs.height = 432u;
        fs.supersample2x = false;
        fs.elapsedSeconds = 1.8f + f * 0.05f;
        fs.camera = {camPos, {0.0f, 1.08f, -0.10f}, 42.0f};
        fs.advancedAnime.sdfFaceShadowEnabled = true;
        fs.advancedAnime.stencilSeeThroughEyes = true;
        fs.advancedAnime.screenSpaceHairShadow = true;
        fs.advancedAnime.kajiyaDualHairSheen = true;
        fs.advancedAnime.kuwaharaBackground = true;
        fs.extraAdditiveVfxMeshes = &vfxMeshes;
        fs.extraOpaqueWorldMeshes = &worldMeshes;
        fs.hybridRayBvh = &bvh;
        fs.enableHybridRayTracing = true;

        ImageRGBA8 img = renderer.renderFrame(rig, fs);
        AnimeHudDataModel hud{};
        hud.hp = 960 - f * 3;
        hud.spirit = std::min(100, 68 + f * 2);
        hud.comboHits = 10 + f;
        hud.comboRank = (hud.comboHits >= 18) ? "SSS // SAKURA TEMPEST" : "S+ // SPIRIT CLEAVE";
        hud.showDialogue = false;
        rml.updateDataModel(hud, fs.elapsedSeconds);
        rml.renderOverlayOnto(img);

        char fname[128];
        std::snprintf(fname, sizeof(fname), "%s/frame_%02d.png", outDir.c_str(), f);
        SoftwareRenderer::savePng(fname, img);
        std::cout << "[SakuraEngine] GIF frame " << fname << "\n";
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    std::string outDir = "docs/renders";
    std::string gifDir;
    std::string singleOut;
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    std::string emotion = "happy";
    float wind = 1.2f;
    int mood = 0;
    int toneMap = 1;
    bool gizmos = false;
    bool sobel = true;
    bool capsules = true;
    bool trails = true;
    float yaw = 0.14f;
    float pitch = 0.08f;
    float dist = 2.42f;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--platform-report") {
            // What a support ticket needs: which OS and architecture this binary is, which renderer it
            // will use, whether a Vulkan loader exists, where it looks for assets, and the deployment
            // items for this platform. Prints the same data the unit test asserts on.
            namespace pf = sakura::platform;
            std::cout << pf::platformSummary() << "\n\n";
            const auto info = pf::platformInfo();
            std::cout << "os:            " << info.osName << "\n"
                      << "arch:          " << info.archName << "\n"
                      << "triple:        " << info.targetTriple << "\n"
                      << "renderer:      " << info.defaultRenderer << "\n"
                      << "executable:    " << pf::executablePath().string() << "\n"
                      << "user data:     " << pf::userDataDirectory().string() << "\n\n"
                      << "asset search order:\n";
            for (const auto& path : pf::assetSearchPaths()) std::cout << "  " << path.string() << "\n";
            std::cout << "\nvulkan loader candidates:\n";
            for (const auto& loader : pf::vulkanLoaderCandidates()) std::cout << "  " << loader << "\n";
            const auto required = pf::requiredVulkanInstanceExtensions();
            std::cout << "\nrequired instance extensions: "
                      << (required.empty() ? std::string{"none (native Vulkan)"} : std::string{}) << "\n";
            for (const auto& extension : required) std::cout << "  " << extension << "\n";
            std::cout << "\ndeployment checklist for " << info.osName << ":\n";
            for (const auto& item : pf::deploymentChecklist()) {
                std::cout << "  [" << (item.required ? "required" : "recommended") << "] " << item.area
                          << ": " << item.detail << "\n";
            }
            return 0;
        }
        if (arg == "--render-suite" && i + 1 < argc) outDir = argv[++i];
        else if (arg == "--render-gif-frames" && i + 1 < argc) gifDir = argv[++i];
        else if (arg == "--single" && i + 1 < argc) singleOut = argv[++i];
        else if (arg == "--width" && i + 1 < argc) width = static_cast<std::uint32_t>(std::atoi(argv[++i]));
        else if (arg == "--height" && i + 1 < argc) height = static_cast<std::uint32_t>(std::atoi(argv[++i]));
        else if (arg == "--emotion" && i + 1 < argc) emotion = argv[++i];
        else if (arg == "--wind" && i + 1 < argc) wind = static_cast<float>(std::atof(argv[++i]));
        else if (arg == "--mood" && i + 1 < argc) mood = std::atoi(argv[++i]);
        else if (arg == "--tonemap" && i + 1 < argc) toneMap = static_cast<int>(std::atoi(argv[++i]));
        else if (arg == "--yaw" && i + 1 < argc) yaw = static_cast<float>(std::atof(argv[++i]));
        else if (arg == "--pitch" && i + 1 < argc) pitch = static_cast<float>(std::atof(argv[++i]));
        else if (arg == "--dist" && i + 1 < argc) dist = static_cast<float>(std::atof(argv[++i]));
        else if (arg == "--gizmos") gizmos = true;
        else if (arg == "--no-sobel") sobel = false;
        else if (arg == "--no-capsules") capsules = false;
        else if (arg == "--no-trails") trails = false;
    }

    if (!gifDir.empty()) {
        return renderGifSequence(gifDir);
    }

    if (!singleOut.empty()) {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = parseEmotion(emotion);
        cfg.emotionWeight = 0.72f;
        cfg.springWindMultiplier = wind;
        cfg.cartoonSobelOutline = sobel;
        cfg.capsuleShadowsEnabled = capsules;
        cfg.ribbonTrailsEnabled = trails;
        cfg.toneMapMode = toneMap;
        cfg.drawDebugGizmos = gizmos;
        const Vec3 target{0.0f, 1.12f, 0.0f};
        const Vec3 camPos{
            target.x + std::sin(yaw) * std::cos(pitch) * dist,
            target.y + std::sin(pitch) * dist,
            target.z + std::cos(yaw) * std::cos(pitch) * dist};
        cfg.lookAtTarget = camPos;
        rig.applyConfig(cfg);
        for (int s = 0; s < 40; ++s) {
            rig.stepSimulation(1.0f / 60.0f, 2.0f + static_cast<float>(s) * (1.0f / 60.0f), camPos);
        }
        RenderFrameSettings settings{};
        settings.width = width;
        settings.height = height;
        settings.supersample2x = (width <= 1280);
        settings.elapsedSeconds = 2.66f;
        settings.skyMood = mood;
        settings.camera = {camPos, target, 40.0f};
        SoftwareRenderer renderer;
        const ImageRGBA8 img = renderer.renderFrame(rig, settings);
        if (const auto parent = std::filesystem::path(singleOut).parent_path(); !parent.empty()) {
            std::filesystem::create_directories(parent);
        }
        if (!SoftwareRenderer::savePng(singleOut, img)) {
            std::cerr << "Failed to save PNG: " << singleOut << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Saved " << singleOut << "\n";
        return 0;
    }

    return runRenderSuite(outDir, width, height);
}
