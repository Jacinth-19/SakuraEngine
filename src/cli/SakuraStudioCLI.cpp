#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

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

    // Shot 1: Hero Full-Stage Showcase (Sakura Twilight + AgX + SpringBones + Capsule Shadows + Ribbon Trail)
    {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = ExpressionPreset::Happy;
        cfg.emotionWeight = 0.72f;
        cfg.springWindMultiplier = 1.15f;
        cfg.lookAtEnabled = true;
        cfg.lookAtTarget = {0.48f, 1.88f, 3.65f};
        cfg.cartoonSobelOutline = true;
        cfg.capsuleShadowsEnabled = true;
        cfg.ribbonTrailsEnabled = true;
        cfg.blushEnabled = true;
        cfg.toneMapMode = 1; // AgX
        rig.applyConfig(cfg);
        for (int i = 0; i < 45; ++i) {
            rig.stepSimulation(1.0f / 60.0f, 1.5f + static_cast<float>(i) * (1.0f / 60.0f), {0.48f, 1.58f, 3.65f});
        }

        RenderFrameSettings frame{};
        frame.width = width;
        frame.height = height;
        frame.supersample2x = true;
        frame.elapsedSeconds = 2.25f;
        frame.skyMood = 0;
        frame.camera = {{0.48f, 1.56f, 3.65f}, {0.02f, 1.32f, 0.0f}, 44.0f};

        const ImageRGBA8 img = renderer.renderFrame(rig, frame);
        const std::string path = outDir + "/01_sakura_hero_showcase.png";
        if (!SoftwareRenderer::savePng(path, img)) {
            std::cerr << "Failed to write " << path << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << path << " (" << img.width << "x" << img.height << ")\n";
    }

    // Shot 2: Portrait Close-Up (Expressions + Humanoid Eye/Head LookAt + Hair Angel-Ring Anisotropy + Cheek Blush + Bokeh DoF)
    {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = ExpressionPreset::Happy;
        cfg.emotionWeight = 0.82f;
        cfg.forceTalking = true;
        cfg.springWindMultiplier = 0.85f;
        cfg.lookAtEnabled = true;
        cfg.lookAtTarget = {0.26f, 1.98f, 1.55f};
        cfg.cartoonSobelOutline = true;
        cfg.outlineThickness = 1.25f;
        cfg.ribbonTrailsEnabled = false;
        cfg.blushEnabled = true;
        cfg.dofEnabled = true;
        cfg.toneMapMode = 1; // AgX
        rig.applyConfig(cfg);
        for (int i = 0; i < 38; ++i) {
            rig.stepSimulation(1.0f / 60.0f, 3.1f + static_cast<float>(i) * (1.0f / 60.0f), {0.24f, 1.94f, 1.48f});
        }

        RenderFrameSettings frame{};
        frame.width = width;
        frame.height = height;
        frame.supersample2x = true;
        frame.elapsedSeconds = 3.73f;
        frame.skyMood = 0;
        frame.camera = {{0.22f, 1.95f, 1.42f}, {0.0f, 1.91f, 0.04f}, 34.0f};

        const ImageRGBA8 img = renderer.renderFrame(rig, frame);
        const std::string path = outDir + "/02_wicked_expressions_portrait.png";
        if (!SoftwareRenderer::savePng(path, img)) {
            std::cerr << "Failed to write " << path << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << path << " (" << img.width << "x" << img.height << ")\n";
    }

    // Shot 3: Golden Sunset Action Shot (High Wind SpringBone Twin-Tails + Colliders + Surprised Expression + Sun Shafts + Spirit Slash)
    {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = ExpressionPreset::Surprised;
        cfg.emotionWeight = 0.78f;
        cfg.springWindMultiplier = 2.15f;
        cfg.lookAtEnabled = true;
        cfg.lookAtTarget = {-0.85f, 1.72f, 3.25f};
        cfg.cartoonSobelOutline = true;
        cfg.capsuleShadowsEnabled = true;
        cfg.lightShaftsEnabled = true;
        cfg.lightShaftsDensity = 0.58f;
        cfg.ribbonTrailsEnabled = true;
        cfg.blushEnabled = true;
        cfg.toneMapMode = 0; // ACES Filmic for dramatic sunset warmth
        rig.applyConfig(cfg);
        rig.springs.wind.direction = {0.94f, 0.22f, 0.30f};
        rig.springs.wind.speed = 5.2f;
        for (int i = 0; i < 52; ++i) {
            rig.stepSimulation(1.0f / 60.0f, 4.2f + static_cast<float>(i) * (1.0f / 60.0f), {-0.85f, 1.48f, 3.35f});
        }

        RenderFrameSettings frame{};
        frame.width = width;
        frame.height = height;
        frame.supersample2x = true;
        frame.elapsedSeconds = 5.06f;
        frame.skyMood = 1; // Golden Sunset Shrine
        frame.camera = {{-0.82f, 1.46f, 3.32f}, {0.04f, 1.36f, 0.0f}, 45.0f};

        const ImageRGBA8 img = renderer.renderFrame(rig, frame);
        const std::string path = outDir + "/03_sunset_wind_springbones_action.png";
        if (!SoftwareRenderer::savePng(path, img)) {
            std::cerr << "Failed to write " << path << "\n";
            return 1;
        }
        std::cout << "[SakuraEngine] Rendered " << path << " (" << img.width << "x" << img.height << ")\n";
    }

    // Shot 4: 4-Up Engine Frame-Graph & Wicked Debug Visualizer Breakdown
    {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = ExpressionPreset::Happy;
        cfg.emotionWeight = 0.70f;
        cfg.springWindMultiplier = 1.45f;
        cfg.lookAtEnabled = true;
        cfg.lookAtTarget = {0.55f, 1.85f, 3.4f};
        cfg.cartoonSobelOutline = true;
        cfg.capsuleShadowsEnabled = true;
        cfg.ribbonTrailsEnabled = true;
        rig.applyConfig(cfg);
        for (int i = 0; i < 42; ++i) {
            rig.stepSimulation(1.0f / 60.0f, 2.0f + static_cast<float>(i) * (1.0f / 60.0f), {0.52f, 1.54f, 3.55f});
        }

        RenderFrameSettings sub{};
        sub.width = width / 2u;
        sub.height = height / 2u;
        sub.supersample2x = true;
        sub.elapsedSeconds = 2.7f;
        sub.skyMood = 2; // Moonlit Cyber Stage
        sub.camera = {{0.52f, 1.54f, 3.55f}, {0.0f, 1.30f, 0.0f}, 44.0f};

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

    const auto t1 = std::chrono::steady_clock::now();
    const double secs = std::chrono::duration<double>(t1 - t0).count();
    std::cout << "[SakuraEngine] Suite complete in " << secs << "s (4 multi-sampled engine renders).\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    std::string outDir = "renders";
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
    float dist = 3.65f;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--render-suite" && i + 1 < argc) outDir = argv[++i];
        else if (arg == "--single" && i + 1 < argc) singleOut = argv[++i];
        else if (arg == "--width" && i + 1 < argc) width = static_cast<std::uint32_t>(std::atoi(argv[++i]));
        else if (arg == "--height" && i + 1 < argc) height = static_cast<std::uint32_t>(std::atoi(argv[++i]));
        else if (arg == "--emotion" && i + 1 < argc) emotion = argv[++i];
        else if (arg == "--wind" && i + 1 < argc) wind = static_cast<float>(std::atof(argv[++i]));
        else if (arg == "--mood" && i + 1 < argc) mood = std::atoi(argv[++i]);
        else if (arg == "--tonemap" && i + 1 < argc) toneMap = std::atoi(argv[++i]);
        else if (arg == "--yaw" && i + 1 < argc) yaw = static_cast<float>(std::atof(argv[++i]));
        else if (arg == "--pitch" && i + 1 < argc) pitch = static_cast<float>(std::atof(argv[++i]));
        else if (arg == "--dist" && i + 1 < argc) dist = static_cast<float>(std::atof(argv[++i]));
        else if (arg == "--gizmos") gizmos = true;
        else if (arg == "--no-sobel") sobel = false;
        else if (arg == "--no-capsules") capsules = false;
        else if (arg == "--no-trails") trails = false;
    }

    if (!singleOut.empty()) {
        WickedAnimeRig rig = WickedAnimeRig::createShowcase();
        WickedEditorConfig cfg{};
        cfg.activeEmotion = parseEmotion(emotion);
        cfg.emotionWeight = 0.80f;
        cfg.springWindMultiplier = wind;
        cfg.cartoonSobelOutline = sobel;
        cfg.capsuleShadowsEnabled = capsules;
        cfg.ribbonTrailsEnabled = trails;
        cfg.toneMapMode = toneMap;
        cfg.drawDebugGizmos = gizmos;
        const Vec3 target{0.0f, 1.35f, 0.0f};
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
        settings.camera = {camPos, target, 42.0f};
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
