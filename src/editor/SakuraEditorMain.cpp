#include <algorithm>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "Walnut/Application.h"
#include "Walnut/EntryPoint.h"
#include "sakura/anime/AnimeDeepPipeline.hpp"
#include "sakura/editor/SakuraWalnutEditor.hpp"
#include "sakura/engine/DialogueSystem.hpp"
#include "sakura/engine/ProfilerYaml.hpp"
#include "sakura/engine/RmlGameUiSuite.hpp"
#include "sakura/engine/ShaderGraph.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"

namespace {
struct EditorLaunchArgs {
    std::string captureSuiteDir;
    std::string singleCapturePath;
    sakura::editor::EditorWorkspaceLayout layout = sakura::editor::EditorWorkspaceLayout::MainSceneStudio;
    std::uint32_t frames = 20u;
    std::uint32_t width = 1920u;
    std::uint32_t height = 1080u;
};

EditorLaunchArgs g_Args;
} // namespace

Walnut::Application* Walnut::CreateApplication(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--capture-suite") == 0 && i + 1 < argc) {
            g_Args.captureSuiteDir = argv[++i];
        } else if (std::strcmp(argv[i], "--capture") == 0 && i + 1 < argc) {
            g_Args.singleCapturePath = argv[++i];
        } else if (std::strcmp(argv[i], "--layout") == 0 && i + 1 < argc) {
            const std::string m = argv[++i];
            if (m == "shadergraph") {
                g_Args.layout = sakura::editor::EditorWorkspaceLayout::ShaderGraphAndSequencer;
            }
        } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            g_Args.frames = static_cast<std::uint32_t>(std::stoi(argv[++i]));
        }
    }

    Walnut::ApplicationSpecification spec;
    spec.Name = "SakuraEngine - StudioCherno/Walnut Anime Editor";
    spec.Width = g_Args.width;
    spec.Height = g_Args.height;
    spec.HeadlessFrames = g_Args.frames;
    spec.CaptureOutputPath = g_Args.singleCapturePath;

    auto* app = new Walnut::Application(spec);
    auto editorLayer = std::make_shared<sakura::editor::SakuraEditorLayer>(g_Args.layout);
    app->PushLayer(editorLayer);
    app->SetMenubarCallback([editorLayer]() {
        editorLayer->RenderMainMenuBar();
    });
    return app;
}

int main(int argc, char** argv) {
    // Check if "--capture-suite <dir>" was requested to generate all Editor & VFX showcase media
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--capture-suite") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);

            Walnut::ApplicationSpecification spec;
            spec.Name = "SakuraEngine - StudioCherno/Walnut Anime Editor";
            spec.Width = 1920u;
            spec.Height = 1080u;

            Walnut::Application app(spec);
            auto layer = std::make_shared<sakura::editor::SakuraEditorLayer>(
                sakura::editor::EditorWorkspaceLayout::MainSceneStudio);
            app.PushLayer(layer);
            app.SetMenubarCallback([layer]() { layer->RenderMainMenuBar(); });

            // Advance 32 frames (0.53s) so Lua 0.25s waitSeconds coroutine wakes, 0.45s Voice SFX fires & lip-sync peaks!
            for (int f = 0; f < 32; ++f) {
                app.StepOneFrame(1.0f / 60.0f);
            }
            // Refresh viewport after simulation steps so captured editor screenshots show animated lip-sync & VRM pose!
            layer->RefreshViewportRender();
            app.StepOneFrame(1.0f / 60.0f);
            const std::string shotMain = outDir + "/05_walnut_editor_main_workspace.png";
            app.SaveFramebufferPNG(shotMain);
            std::cout << "[SakuraWalnutEditor] Captured " << shotMain << " (1920x1080)\n";

            // Switch to ShaderGraph + Animation/Audio Lip-Sync Sequencer + Packager layout
            layer->SetWorkspaceLayout(sakura::editor::EditorWorkspaceLayout::ShaderGraphAndSequencer);
            for (int f = 0; f < 6; ++f) {
                app.StepOneFrame(1.0f / 60.0f);
            }
            const std::string shotGraph = outDir + "/06_walnut_shadergraph_and_sequencer.png";
            app.SaveFramebufferPNG(shotGraph);
            std::cout << "[SakuraWalnutEditor] Captured " << shotGraph << " (1920x1080)\n";

            // Also render a high-res 1280x720 2x2-SSAA Action VFX + SDF Face + See-Through Bangs + Speed-Lines Showcase!
            sakura::renderer::SoftwareRenderer sw;
            sakura::renderer::RenderFrameSettings vfxShot;
            vfxShot.width = 1280u;
            vfxShot.height = 720u;
            vfxShot.supersample2x = true;
            vfxShot.elapsedSeconds = 2.85f;
            vfxShot.skyMood = 2; // Moonlit Cyber Shrine Stage
            vfxShot.camera.position = {-0.26f, 1.32f, 2.05f};
            vfxShot.camera.target = {0.02f, 1.16f, 0.0f};
            vfxShot.camera.verticalFovDeg = 40.0f;
            vfxShot.advancedAnime.sdfFaceShadowEnabled = true;
            vfxShot.advancedAnime.stencilSeeThroughEyes = true;
            vfxShot.advancedAnime.bangOverEyeOpacity = 0.42f;
            vfxShot.advancedAnime.screenSpaceHairShadow = true;
            vfxShot.advancedAnime.kajiyaDualHairSheen = true;
            vfxShot.advancedAnime.kuwaharaBackground = true;
            vfxShot.advancedAnime.halftoneScreentones = true;
            vfxShot.advancedAnime.radialSpeedLines = true;
            vfxShot.advancedAnime.speedLineIntensity = 0.58f;

            sakura::WeatherComponent weather;
            weather.windSpeed = 2.1f;
            std::vector<sakura::ForceFieldComponent> fields{{}};
            auto petals = sakura::EmittedParticleSystem::makeSakuraPetalPreset();
            auto sparks = sakura::EmittedParticleSystem::makeSpiritSlashSparkPreset();
            auto wisps = sakura::EmittedParticleSystem::makeCelestialAuraPreset();
            petals.burst(55, petals.emitterPosition);
            sparks.burst(65, {0.18f, 1.32f, 0.35f});
            wisps.burst(42, wisps.emitterPosition);
            for (int step = 0; step < 18; ++step) {
                petals.updateCPU(1.0f / 60.0f, 1.0f + step * 0.016f, weather, fields, vfxShot.camera.position);
                sparks.updateCPU(1.0f / 60.0f, 1.0f + step * 0.016f, weather, fields, vfxShot.camera.position);
                wisps.updateCPU(1.0f / 60.0f, 1.0f + step * 0.016f, weather, fields, vfxShot.camera.position);
            }
            sakura::HairParticleSystem meadow;
            meadow.regenerateRing(777u);
            meadow.updateCPU(0.1f, 2.85f, weather, {0.0f, 0.0f, 0.0f});

            std::vector<sakura::MeshData> vfxMeshes{
                petals.buildBillboardMesh(vfxShot.camera.position),
                sparks.buildBillboardMesh(vfxShot.camera.position),
                wisps.buildBillboardMesh(vfxShot.camera.position)};
            const sakura::MeshData meadowMesh = meadow.buildMesh();
            vfxShot.extraAdditiveVfxMeshes = &vfxMeshes;
            vfxShot.hairMeadowMesh = &meadowMesh;

            layer->rig().config.drawDebugGizmos = false;
            layer->rig().config.toneMapMode = 1; // AgX Punchy
            const auto actionImg = sw.renderFrame(layer->rig(), vfxShot);
            const std::string shotVfx = outDir + "/07_anime_vfx_speedlines_showcase.png";
            sakura::renderer::SoftwareRenderer::savePng(shotVfx, actionImg);
            std::cout << "[SakuraWalnutEditor] Captured " << shotVfx << " (1280x720 2x2-SSAA)\n";
            return 0;
        }

        if (std::strcmp(argv[i], "--capture-v060") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);
            std::filesystem::create_directories("assets/dialogue");
            std::filesystem::create_directories("assets/config");
            std::filesystem::create_directories("assets/shaders");
            std::filesystem::create_directories("assets/timelines");

            // 0. Export canonical YAML assets (yaml-cpp)
            {
                const auto dlg = sakura::DialogueGraphSystem::createShrineChroniclesPreset();
                dlg.saveToFile("assets/dialogue/shrine_chronicles.yaml");
                const auto db = sakura::GameSuiteDatabase::createDefault();
                sakura::YamlAssetSerializer::saveGameDatabaseFile("assets/config/game_ui_suite.yaml", db);
                sakura::YamlAssetSerializer::saveShaderGraphFile(
                    "assets/shaders/anime_skin_sdf.sgraph.yaml", sakura::ShaderGraph::makeAnimeSkinSdfPreset());
                sakura::YamlAssetSerializer::saveShaderGraphFile(
                    "assets/shaders/kajiya_hair_ring.sgraph.yaml", sakura::ShaderGraph::makeCelestialHairAngelRingPreset());
                sakura::YamlAssetSerializer::saveShaderGraphFile(
                    "assets/shaders/spirit_blade_aura.sgraph.yaml", sakura::ShaderGraph::makeSpiritBladeAuraPreset());
                const auto clip = sakura::anime::ArcSysTimelineClip::createCrimsonFinisherPreset();
                clip.saveToFile("assets/timelines/arcsys_crimson_finisher.yaml");
                std::cout << "[SakuraStudio v0.6.0] Exported canonical YAML assets into assets/{dialogue,config,shaders,timelines}/\n";
            }

            // 1. Capture 13_imnodes_shadergraph_tracy_studio.png (1920x1080)
            //    and 14_imnodes_dialogue_rmlui_vn_studio.png (1920x1080)
            {
                Walnut::ApplicationSpecification spec;
                spec.Name = "SakuraEngine v0.6.0 - Walnut x ImNodes x Tracy Anime Studio";
                spec.Width = 1920u;
                spec.Height = 1080u;

                Walnut::Application app(spec);
                auto layer = std::make_shared<sakura::editor::SakuraEditorLayer>(
                    sakura::editor::EditorWorkspaceLayout::ShaderGraphAndSequencer);
                app.PushLayer(layer);
                app.SetMenubarCallback([layer]() { layer->RenderMainMenuBar(); });

                layer->setEnableThreeHeroineParty(true);
                layer->setUseRmlGameSuiteOverlay(true);
                layer->rig().config.drawDebugGizmos = false;
                layer->rmlSuite().setScreen(sakura::GameUiScreen::CombatHud);

                // Step 18 frames so ImNodes initializes node grid positions, 3-Heroine Party settles, and Tracy Flamegraph populates!
                for (int f = 0; f < 18; ++f) {
                    app.StepOneFrame(1.0f / 60.0f);
                }
                layer->RefreshShaderPreview();
                layer->RefreshViewportRender();
                app.StepOneFrame(1.0f / 60.0f);

                const std::string shot13 = outDir + "/13_imnodes_shadergraph_tracy_studio.png";
                app.SaveFramebufferPNG(shot13);
                std::cout << "[SakuraStudio v0.6.0] Captured " << shot13 << " (1920x1080)\n";

                // Switch to Dialogue & RmlUi Suite workspace, advance dialogue right onto the branching Choice node!
                layer->SetWorkspaceLayout(sakura::editor::EditorWorkspaceLayout::DialogueAndUiSuite);
                layer->rmlSuite().setScreen(sakura::GameUiScreen::DialogueVN);
                layer->dialogueGraph().startFromBeginning(&layer->lua());
                for (int step = 0; step < 5 && !layer->dialogueGraph().currentView().waitingForChoice; ++step) {
                    layer->dialogueGraph().tickTypewriter(10.0f);
                    layer->dialogueGraph().advance(&layer->lua());
                }
                layer->dialogueGraph().tickTypewriter(10.0f);
                for (int f = 0; f < 8; ++f) {
                    app.StepOneFrame(1.0f / 60.0f);
                }
                layer->RefreshViewportRender();
                app.StepOneFrame(1.0f / 60.0f);

                const std::string shot14 = outDir + "/14_imnodes_dialogue_rmlui_vn_studio.png";
                app.SaveFramebufferPNG(shot14);
                std::cout << "[SakuraStudio v0.6.0] Captured " << shot14 << " (1920x1080)\n";
            }

            // Shared stage setup for 15, 16, and 17
            sakura::renderer::SoftwareRenderer sw;
            sakura::anime::WickedAnimeRig leader = sakura::anime::WickedAnimeRig::createShowcase();
            leader.config.drawDebugGizmos = false;
            leader.config.toneMapMode = 1; // AgX Punchy
            leader.config.activeEmotion = sakura::anime::ExpressionPreset::Happy;
            leader.config.emotionWeight = 0.78f;
            leader.applyConfig(leader.config);

            // Bake high-res 256x256 3D-topology Face SDF onto Victoria + initialize 3-Heroine VRM 1.0 Party!
            sakura::anime::TopologySdfBakeStats sdfStats{};
            const auto highResFaceSdf = sakura::anime::TopologyFaceSdfBaker::bakeFromVrmTopology(
                *leader.vrmCharacter, 256u, 32u, &sdfStats);
            leader.vrmCharacter->sdfFaceMap = highResFaceSdf;

            sakura::JobSystem jobs(4u);
            sakura::JoltPhysicsWorld jolt{};
            sakura::TerrainWorld terrain{};
            terrain.updateStreaming({0.0f, 1.35f, 3.65f}, jobs);
            const sakura::MeshData terrainMesh = terrain.buildCombinedResidentMesh();
            jolt.buildDefaultShrinePhysicsArena(&terrainMesh);
            jolt.addDynamicSphere("SpiritWindOrbL", {-0.38f, 1.42f, 0.22f}, 0.16f, 2.0f);
            jolt.addDynamicSphere("SpiritWindOrbR", {0.42f, 1.38f, 0.20f}, 0.16f, 2.0f);

            sakura::anime::VrmPartyDirector party{};
            party.initializeThreeHeroineParty(leader);

            const sakura::Vec3 squadCamPos{0.0f, 1.34f, 3.65f};
            for (int s = 0; s < 36; ++s) {
                jolt.stepSimulation(1.0f / 60.0f);
                party.stepParty(leader, &jolt, 1.0f / 60.0f, 1.8f + static_cast<float>(s) * (1.0f / 60.0f), squadCamPos);
            }

            // Sakura petals + celestial aura VFX
            sakura::WeatherComponent weather{};
            weather.windSpeed = 1.95f;
            std::vector<sakura::ForceFieldComponent> fields{{}};
            auto petals = sakura::EmittedParticleSystem::makeSakuraPetalPreset();
            auto wisps  = sakura::EmittedParticleSystem::makeCelestialAuraPreset();
            petals.burst(72, {0.0f, 2.1f, 0.2f});
            wisps.burst(48, {0.0f, 0.9f, 0.0f});
            for (int step = 0; step < 24; ++step) {
                petals.updateCPU(1.0f / 60.0f, 1.5f + step * 0.016f, weather, fields, squadCamPos);
                wisps.updateCPU(1.0f / 60.0f, 1.5f + step * 0.016f, weather, fields, squadCamPos);
            }
            std::vector<sakura::MeshData> vfxMeshes{
                petals.buildBillboardMesh(squadCamPos),
                wisps.buildBillboardMesh(squadCamPos)};

            std::vector<sakura::MeshData> worldMeshes{terrainMesh};

            // 2. Capture 15_three_heroine_vrm_party_mtoon1.png (1920x1080 2x2-SSAA + RmlUi Combat HUD)
            {
                sakura::renderer::RenderFrameSettings partySettings{};
                partySettings.width = 1920u;
                partySettings.height = 1080u;
                partySettings.supersample2x = true;
                partySettings.elapsedSeconds = 2.40f;
                partySettings.skyMood = 0; // Sakura Twilight
                partySettings.camera = {squadCamPos, {0.0f, 1.04f, -0.10f}, 42.0f};
                partySettings.companionPartyRigs = &party.companionRigPointers();
                partySettings.extraOpaqueWorldMeshes = &worldMeshes;
                partySettings.extraAdditiveVfxMeshes = &vfxMeshes;
                partySettings.advancedAnime.sdfFaceShadowEnabled = true;
                partySettings.advancedAnime.stencilSeeThroughEyes = true;
                partySettings.advancedAnime.screenSpaceHairShadow = true;
                partySettings.advancedAnime.kajiyaDualHairSheen = true;

                auto partyImg = sw.renderFrame(leader, partySettings);

                sakura::RmlGameUiSuite hudSuite{};
                hudSuite.initialize(1920, 1080);
                hudSuite.setScreen(sakura::GameUiScreen::CombatHud);
                hudSuite.setCombatStats(2540, 2850, 92, 34, "SSS // CRIMSON RESONANCE");
                hudSuite.setToastNotification("3-Heroine VRM 1.0 Party Active: Victoria + Kaguya Azure + Homura Crimson");
                hudSuite.tickAndSync(1.0f / 60.0f, 2.40f);
                hudSuite.renderOnto(partyImg);

                const std::string shot15 = outDir + "/15_three_heroine_vrm_party_mtoon1.png";
                sakura::renderer::SoftwareRenderer::savePng(shot15, partyImg);
                std::cout << "[SakuraStudio v0.6.0] Captured " << shot15 << " (1920x1080 2x2-SSAA)\n";
            }

            // 3. Capture 16_rmlui_8screen_jrpg_ui_suite.png (1920x1080 2x2 Quad of 4 RmlUi 6.2 Screens)
            {
                auto downsampleTo960x540 = [](const sakura::renderer::ImageRGBA8& src) {
                    sakura::renderer::ImageRGBA8 dst{};
                    dst.width = 960u;
                    dst.height = 540u;
                    dst.pixels.resize(960u * 540u * 4u, 255u);
                    for (std::uint32_t y = 0u; y < dst.height; ++y) {
                        for (std::uint32_t x = 0u; x < dst.width; ++x) {
                            // 2x2 box filter from 1440x810
                            const float sx0 = (static_cast<float>(x) + 0.25f) * (static_cast<float>(src.width) / 960.0f);
                            const float sx1 = (static_cast<float>(x) + 0.75f) * (static_cast<float>(src.width) / 960.0f);
                            const float sy0 = (static_cast<float>(y) + 0.25f) * (static_cast<float>(src.height) / 540.0f);
                            const float sy1 = (static_cast<float>(y) + 0.75f) * (static_cast<float>(src.height) / 540.0f);
                            const int ix0 = std::clamp(static_cast<int>(sx0), 0, static_cast<int>(src.width) - 1);
                            const int ix1 = std::clamp(static_cast<int>(sx1), 0, static_cast<int>(src.width) - 1);
                            const int iy0 = std::clamp(static_cast<int>(sy0), 0, static_cast<int>(src.height) - 1);
                            const int iy1 = std::clamp(static_cast<int>(sy1), 0, static_cast<int>(src.height) - 1);
                            const std::size_t p00 = (static_cast<std::size_t>(iy0) * src.width + ix0) * 4u;
                            const std::size_t p10 = (static_cast<std::size_t>(iy0) * src.width + ix1) * 4u;
                            const std::size_t p01 = (static_cast<std::size_t>(iy1) * src.width + ix0) * 4u;
                            const std::size_t p11 = (static_cast<std::size_t>(iy1) * src.width + ix1) * 4u;
                            const std::size_t d = (static_cast<std::size_t>(y) * dst.width + x) * 4u;
                            for (std::size_t c = 0u; c < 3u; ++c) {
                                dst.pixels[d + c] = static_cast<std::uint8_t>(
                                    (static_cast<int>(src.pixels[p00 + c]) + src.pixels[p10 + c] +
                                     src.pixels[p01 + c] + src.pixels[p11 + c] + 2) / 4);
                            }
                            dst.pixels[d + 3u] = 255u;
                        }
                    }
                    return dst;
                };

                sakura::renderer::RenderFrameSettings uiBg{};
                uiBg.width = 1440u;
                uiBg.height = 810u;
                uiBg.supersample2x = false;
                uiBg.elapsedSeconds = 2.40f;
                uiBg.companionPartyRigs = &party.companionRigPointers();
                uiBg.extraOpaqueWorldMeshes = &worldMeshes;
                uiBg.extraAdditiveVfxMeshes = &vfxMeshes;
                uiBg.advancedAnime.sdfFaceShadowEnabled = true;
                uiBg.advancedAnime.stencilSeeThroughEyes = true;

                uiBg.skyMood = 0;
                uiBg.camera = {{0.22f, 1.36f, 3.35f}, {0.0f, 1.08f, 0.0f}, 42.0f};
                auto bgTL = sw.renderFrame(leader, uiBg);
                auto bgBR = bgTL;

                uiBg.skyMood = 1;
                uiBg.companionPartyRigs = nullptr;
                uiBg.camera = {{-0.32f, 1.34f, 2.15f}, {0.06f, 1.22f, 0.0f}, 38.0f};
                auto bgTR = sw.renderFrame(leader, uiBg);

                uiBg.skyMood = 2;
                uiBg.companionPartyRigs = &party.companionRigPointers();
                uiBg.camera = {{-0.45f, 1.45f, 3.60f}, {0.0f, 1.05f, -0.35f}, 44.0f};
                auto bgBL = sw.renderFrame(leader, uiBg);

                sakura::RmlGameUiSuite quadSuite{};
                quadSuite.initialize(1440, 810);
                quadSuite.attachSystems(nullptr, nullptr, &leader);

                quadSuite.setScreen(sakura::GameUiScreen::TitleStart);
                quadSuite.tickAndSync(1.0f / 60.0f, 1.0f);
                quadSuite.renderOnto(bgTL);

                quadSuite.setScreen(sakura::GameUiScreen::CharacterInventory);
                quadSuite.tickAndSync(1.0f / 60.0f, 1.2f);
                quadSuite.renderOnto(bgTR);

                quadSuite.setScreen(sakura::GameUiScreen::ChaptersBriefs);
                quadSuite.selectChapter(1u);
                quadSuite.tickAndSync(1.0f / 60.0f, 1.4f);
                quadSuite.renderOnto(bgBL);

                quadSuite.setScreen(sakura::GameUiScreen::PauseSettings);
                quadSuite.tickAndSync(1.0f / 60.0f, 1.6f);
                quadSuite.renderOnto(bgBR);

                const auto quadImg = sakura::renderer::SoftwareRenderer::composeQuadBreakdown(
                    downsampleTo960x540(bgTL), downsampleTo960x540(bgTR),
                    downsampleTo960x540(bgBL), downsampleTo960x540(bgBR),
                    "1: RMLUI 6.2 TITLE + CAMPAIGN START",
                    "2: CHARACTER RELICS + EXPRESSION STUDIO",
                    "3: CHAPTER SELECT + BOSS INTEL YAML",
                    "4: VULKAN 1.3 GRAPHICS + AUDIO MIXER");
                const std::string shot16 = outDir + "/16_rmlui_8screen_jrpg_ui_suite.png";
                sakura::renderer::SoftwareRenderer::savePng(shot16, quadImg);
                std::cout << "[SakuraStudio v0.6.0] Captured " << shot16 << " (1920x1080 4-Screen RmlUi Quad)\n";
            }

            // 4. Capture 17_topology_baked_face_sdf_arcsys.png (1920x1080 Close-Up + 2D EDT SDF Diagnostic Inset)
            {
                const auto arcClip = sakura::anime::ArcSysTimelineClip::createCrimsonFinisherPreset();
                arcClip.applyToRig(leader, 0.78f); // Dramatic foreshortened close-up slash & Kajiya rim lift!
                const sakura::Vec3 closeCam{-0.22f, 1.47f, 1.32f};
                leader.config.lookAtTarget = closeCam;
                leader.applyConfig(leader.config);
                for (int s = 0; s < 16; ++s) {
                    leader.stepSimulation(1.0f / 60.0f, 2.75f + s * 0.016f, closeCam);
                }

                sakura::renderer::RenderFrameSettings sdfShot{};
                sdfShot.width = 1920u;
                sdfShot.height = 1080u;
                sdfShot.supersample2x = true;
                sdfShot.elapsedSeconds = 2.95f;
                sdfShot.skyMood = 1; // Warm Golden Sunset key light to accentuate smooth cheek-to-nose SDF terminator!
                sdfShot.camera = {closeCam, {-0.05f, 1.43f, 0.0f}, 34.0f};
                sdfShot.extraOpaqueWorldMeshes = &worldMeshes;
                sdfShot.extraAdditiveVfxMeshes = &vfxMeshes;
                sdfShot.advancedAnime.sdfFaceShadowEnabled = true;
                sdfShot.advancedAnime.stencilSeeThroughEyes = true;
                sdfShot.advancedAnime.bangOverEyeOpacity = 0.45f;
                sdfShot.advancedAnime.screenSpaceHairShadow = true;
                sdfShot.advancedAnime.kajiyaDualHairSheen = true;
                sdfShot.advancedAnime.radialSpeedLines = true;
                sdfShot.advancedAnime.speedLineIntensity = 0.36f;

                auto portraitImg = sw.renderFrame(leader, sdfShot);

                // Composite 512x256 TopologyFaceSdfBaker diagnostic card cleanly into bottom-right (with sakura border)
                const auto diagPreview = sakura::anime::TopologyFaceSdfBaker::renderDiagnosticPreview(highResFaceSdf);
                const std::uint32_t pad = 28u;
                const std::uint32_t border = 3u;
                const std::uint32_t dstX0 = portraitImg.width - diagPreview.width - pad;
                const std::uint32_t dstY0 = portraitImg.height - diagPreview.height - pad;
                for (std::uint32_t by = dstY0 - border; by < dstY0 + diagPreview.height + border; ++by) {
                    for (std::uint32_t bx = dstX0 - border; bx < dstX0 + diagPreview.width + border; ++bx) {
                        const std::size_t idx = (static_cast<std::size_t>(by) * portraitImg.width + bx) * 4u;
                        portraitImg.pixels[idx + 0u] = 244u;
                        portraitImg.pixels[idx + 1u] = 114u;
                        portraitImg.pixels[idx + 2u] = 168u;
                        portraitImg.pixels[idx + 3u] = 255u;
                    }
                }
                for (std::uint32_t y = 0u; y < diagPreview.height; ++y) {
                    for (std::uint32_t x = 0u; x < diagPreview.width; ++x) {
                        const std::size_t sIdx = (static_cast<std::size_t>(y) * diagPreview.width + x) * 4u;
                        const std::size_t dIdx = (static_cast<std::size_t>(dstY0 + y) * portraitImg.width + (dstX0 + x)) * 4u;
                        portraitImg.pixels[dIdx + 0u] = diagPreview.pixels[sIdx + 0u];
                        portraitImg.pixels[dIdx + 1u] = diagPreview.pixels[sIdx + 1u];
                        portraitImg.pixels[dIdx + 2u] = diagPreview.pixels[sIdx + 2u];
                        portraitImg.pixels[dIdx + 3u] = 255u;
                    }
                }

                const std::string shot17 = outDir + "/17_topology_baked_face_sdf_arcsys.png";
                sakura::renderer::SoftwareRenderer::savePng(shot17, portraitImg);
                std::cout << "[SakuraStudio v0.6.0] Captured " << shot17
                          << " (1920x1080 2x2-SSAA + 512x256 Topology 2D-EDT Face SDF Diagnostic)\n";
            }
            return 0;
        }
    }

    return Walnut::Main(argc, argv);
}
