#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/editor/ViewportGizmoUndo.hpp"
#include "sakura/engine/AnimStateMachine.hpp"
#include "sakura/engine/AudioSystem.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
#include "sakura/engine/JoltPhysicsSystem.hpp"
#include "sakura/engine/NavMeshAI.hpp"
#include "sakura/engine/RmlUiSystem.hpp"
#include "sakura/engine/VFXSystem.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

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
    }

    const auto t1 = std::chrono::steady_clock::now();
    const double secs = std::chrono::duration<double>(t1 - t0).count();
    std::cout << "[SakuraEngine] Suite complete in " << secs << "s (7 multi-sampled VRM & Phase-4 production renders).\n";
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
