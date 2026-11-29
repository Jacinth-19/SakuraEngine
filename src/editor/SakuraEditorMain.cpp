#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

#include "Walnut/Application.h"
#include "Walnut/EntryPoint.h"
#include "sakura/editor/SakuraWalnutEditor.hpp"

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
    }

    return Walnut::Main(argc, argv);
}
