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
#include "sakura/engine/TextureImport.hpp"
#include "sakura/renderer/PostProcessStack.hpp"
#include "sakura/renderer/AnimeSky.hpp"
#include "sakura/renderer/ProceduralMeshes.hpp"
#include "sakura/renderer/SurfaceLibrary.hpp"
#include "sakura/engine/SimulationBinding.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"
#include "sakura/renderer/Volumetrics.hpp"
#include "sakura/platform/Platform.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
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
            } else if (m == "dialogue") {
                g_Args.layout = sakura::editor::EditorWorkspaceLayout::DialogueAndUiSuite;
            } else if (m == "game1") {
                g_Args.layout = sakura::editor::EditorWorkspaceLayout::PlayableGame1Arena;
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


namespace {

// Bilinear RGBA8 fetch with horizontal wrap / vertical clamp, used by the PBR capture for the
// procedural material surfaces (the same maps the Vulkan path uploads).
sakura::Vec3 sampleSurface(const sakura::renderer::SurfaceSet& set, const std::vector<std::uint8_t>& map,
                           float u, float v) {
    if (!set.valid() || map.empty()) return sakura::Vec3{1.0f, 1.0f, 1.0f};
    const int size = static_cast<int>(set.size);
    float fu = u * static_cast<float>(size) - 0.5f;
    float fv = v * static_cast<float>(size) - 0.5f;
    const int x0 = static_cast<int>(std::floor(fu));
    const int y0 = static_cast<int>(std::floor(fv));
    const float tx = fu - std::floor(fu);
    const float ty = fv - std::floor(fv);
    const auto at = [&](int x, int y) {
        const int wx = ((x % size) + size) % size;
        const int cy = std::clamp(y, 0, size - 1);
        const std::size_t index = (static_cast<std::size_t>(cy) * static_cast<std::size_t>(size) +
                                   static_cast<std::size_t>(wx)) * 4u;
        return sakura::Vec3{static_cast<float>(map[index]) / 255.0f, static_cast<float>(map[index + 1u]) / 255.0f,
                            static_cast<float>(map[index + 2u]) / 255.0f};
    };
    const sakura::Vec3 a = at(x0, y0);
    const sakura::Vec3 b = at(x0 + 1, y0);
    const sakura::Vec3 c = at(x0, y0 + 1);
    const sakura::Vec3 d = at(x0 + 1, y0 + 1);
    const sakura::Vec3 top = a + (b - a) * tx;
    const sakura::Vec3 bottom = c + (d - c) * tx;
    return top + (bottom - top) * ty;
}

// GGX specular for the direct key light (a compact fit -- the capture needs a believable highlight,
// not a second renderer).
float ggxSpecular(float NdotL, float NdotV, float roughness) {
    const float a = std::max(roughness * roughness, 1.0e-3f);
    const float a2 = a * a;
    const float d = (NdotL * a2 - NdotL) * NdotL + 1.0f;
    const float distribution = a2 / (3.14159265f * d * d);
    const float k = a * 0.5f;
    const float geometry = (NdotL / (NdotL * (1.0f - k) + k)) * (NdotV / (NdotV * (1.0f - k) + k));
    return std::min(distribution * geometry * 0.25f / std::max(NdotL * NdotV, 1.0e-4f), 8.0f);
}

sakura::Vec3 fresnelSchlick(float cosTheta, sakura::Vec3 f0) {
    const float f = std::pow(1.0f - std::clamp(cosTheta, 0.0f, 1.0f), 5.0f);
    return f0 + (sakura::Vec3{1.0f, 1.0f, 1.0f} - f0) * f;
}
} // namespace


namespace {

// Minimal depth-sorted point/line painter: enough to show that the simulation bindings produce
// geometry, without dragging a second renderer into the capture tool.
struct PaintCamera {
    sakura::Vec3 position{0.0f, 2.4f, -6.5f};
    sakura::Vec3 target{0.0f, 0.8f, 0.4f};
    float tanHalfFovY = 0.42f;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct PaintPoint {
    float depth = 0.0f;
    float x = 0.0f;
    float y = 0.0f;
    float radius = 3.0f;
    sakura::Vec3 colour{};
    float alpha = 1.0f;
};

// Projects a world point to pixels; returns false when behind the camera.
bool paintProject(const PaintCamera& camera, const sakura::Vec3& world, PaintPoint& out) {
    const sakura::Vec3 forward = sakura::normalize(camera.target - camera.position);
    const sakura::Vec3 right = sakura::normalize(sakura::cross(forward, sakura::Vec3{0.0f, 1.0f, 0.0f}));
    const sakura::Vec3 up = sakura::cross(right, forward);
    const sakura::Vec3 relative = world - camera.position;
    const float depth = sakura::dot(relative, forward);
    if (depth <= 0.05f) return false;
    const float aspect = static_cast<float>(camera.width) / static_cast<float>(camera.height);
    const float ndcX = sakura::dot(relative, right) / (depth * camera.tanHalfFovY * aspect);
    const float ndcY = sakura::dot(relative, up) / (depth * camera.tanHalfFovY);
    out.x = (ndcX * 0.5f + 0.5f) * static_cast<float>(camera.width);
    out.y = (0.5f - ndcY * 0.5f) * static_cast<float>(camera.height);
    out.depth = depth;
    return out.x > -64.0f && out.x < static_cast<float>(camera.width) + 64.0f &&
           out.y > -64.0f && out.y < static_cast<float>(camera.height) + 64.0f;
}

void paintDisc(sakura::renderer::ImageRGBA8& image, float cx, float cy, float radius, sakura::Vec3 colour,
               float alpha) {
    const int minX = std::max(0, static_cast<int>(cx - radius));
    const int maxX = std::min(static_cast<int>(image.width) - 1, static_cast<int>(cx + radius));
    const int minY = std::max(0, static_cast<int>(cy - radius));
    const int maxY = std::min(static_cast<int>(image.height) - 1, static_cast<int>(cy + radius));
    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - cx;
            const float dy = static_cast<float>(y) + 0.5f - cy;
            const float distance = std::sqrt(dx * dx + dy * dy);
            if (distance > radius) continue;
            const float coverage = std::clamp(radius - distance, 0.0f, 1.0f) * alpha;
            const std::size_t index = (static_cast<std::size_t>(y) * image.width + static_cast<std::size_t>(x)) * 4u;
            const float channels[3] = {colour.x, colour.y, colour.z};
            for (int c = 0; c < 3; ++c) {
                const float base = static_cast<float>(image.pixels[index + static_cast<std::size_t>(c)]);
                const float tinted = channels[c] * 255.0f;
                image.pixels[index + static_cast<std::size_t>(c)] =
                    static_cast<std::uint8_t>(std::clamp(base * (1.0f - coverage) + tinted * coverage, 0.0f, 255.0f));
            }
        }
    }
}

void paintLine(sakura::renderer::ImageRGBA8& image, const PaintPoint& a, const PaintPoint& b,
               sakura::Vec3 colour, float alpha, float thickness) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const int steps = std::max(1, static_cast<int>(std::sqrt(dx * dx + dy * dy)));
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        paintDisc(image, a.x + dx * t, a.y + dy * t, thickness, colour, alpha);
    }
}


// A 5x7 bitmap font: just enough to label a capture plate, no font dependency. Named arrays, so a
// wrong glyph index cannot silently swap letters (the first version of this table dropped R/S/T).
const std::uint8_t* glyphFor(char c) {
    static const std::uint8_t A[7]{0x0E,0x11,0x11,0x1F,0x11,0x11,0x11};
    static const std::uint8_t B[7]{0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E};
    static const std::uint8_t C[7]{0x0E,0x11,0x10,0x10,0x10,0x11,0x0E};
    static const std::uint8_t D[7]{0x1C,0x12,0x11,0x11,0x11,0x12,0x1C};
    static const std::uint8_t E[7]{0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F};
    static const std::uint8_t F[7]{0x1F,0x10,0x10,0x1E,0x10,0x10,0x10};
    static const std::uint8_t G[7]{0x0E,0x11,0x10,0x17,0x11,0x11,0x0F};
    static const std::uint8_t H[7]{0x11,0x11,0x11,0x1F,0x11,0x11,0x11};
    static const std::uint8_t I[7]{0x0E,0x04,0x04,0x04,0x04,0x04,0x0E};
    static const std::uint8_t J[7]{0x07,0x02,0x02,0x02,0x02,0x12,0x0C};
    static const std::uint8_t K[7]{0x11,0x12,0x14,0x18,0x14,0x12,0x11};
    static const std::uint8_t L[7]{0x10,0x10,0x10,0x10,0x10,0x10,0x1F};
    static const std::uint8_t M[7]{0x11,0x1B,0x15,0x15,0x11,0x11,0x11};
    static const std::uint8_t N[7]{0x11,0x19,0x19,0x15,0x13,0x13,0x11};
    static const std::uint8_t O[7]{0x0E,0x11,0x11,0x11,0x11,0x11,0x0E};
    static const std::uint8_t P[7]{0x1E,0x11,0x11,0x1E,0x10,0x10,0x10};
    static const std::uint8_t R[7]{0x1E,0x11,0x11,0x1E,0x14,0x12,0x11};
    static const std::uint8_t S[7]{0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E};
    static const std::uint8_t T[7]{0x1F,0x04,0x04,0x04,0x04,0x04,0x04};
    static const std::uint8_t U[7]{0x11,0x11,0x11,0x11,0x11,0x11,0x0E};
    static const std::uint8_t V[7]{0x11,0x11,0x11,0x11,0x11,0x0A,0x04};
    static const std::uint8_t W[7]{0x11,0x11,0x11,0x15,0x15,0x15,0x0A};
    static const std::uint8_t X[7]{0x11,0x11,0x0A,0x04,0x0A,0x11,0x11};
    static const std::uint8_t Y[7]{0x11,0x11,0x0A,0x04,0x04,0x04,0x04};
    static const std::uint8_t Z[7]{0x1F,0x01,0x02,0x04,0x08,0x10,0x1F};
    static const std::uint8_t d0[7]{0x0E,0x11,0x13,0x15,0x19,0x11,0x0E};
    static const std::uint8_t d1[7]{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E};
    static const std::uint8_t d2[7]{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F};
    static const std::uint8_t d3[7]{0x0E,0x11,0x01,0x06,0x01,0x11,0x0E};
    static const std::uint8_t d4[7]{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02};
    static const std::uint8_t d5[7]{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E};
    static const std::uint8_t d6[7]{0x06,0x08,0x10,0x1E,0x11,0x11,0x0E};
    static const std::uint8_t d7[7]{0x1F,0x01,0x02,0x04,0x04,0x04,0x04};
    static const std::uint8_t d8[7]{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E};
    static const std::uint8_t d9[7]{0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C};
    static const std::uint8_t dot[7]{0x00,0x00,0x00,0x00,0x00,0x0C,0x0C};
    static const std::uint8_t plus[7]{0x00,0x04,0x04,0x1F,0x04,0x04,0x00};
    switch (c) {
    case 'A': return A; case 'B': return B; case 'C': return C; case 'D': return D;
    case 'E': return E; case 'F': return F; case 'G': return G; case 'H': return H;
    case 'I': return I; case 'J': return J; case 'K': return K; case 'L': return L;
    case 'M': return M; case 'N': return N; case 'O': return O; case 'P': return P;
    case 'R': return R; case 'S': return S; case 'T': return T; case 'U': return U;
    case 'V': return V; case 'W': return W; case 'X': return X; case 'Y': return Y;
    case 'Z': return Z;
    case '0': return d0; case '1': return d1; case '2': return d2; case '3': return d3;
    case '4': return d4; case '5': return d5; case '6': return d6; case '7': return d7;
    case '8': return d8; case '9': return d9;
    case '.': return dot; case '+': return plus;
    default: return nullptr;
    }
}

void paintText(sakura::renderer::ImageRGBA8& image, float x, float y, const std::string& text,
               sakura::Vec3 colour, float scale, float alpha) {
    float cursor = x;
    for (char raw : text) {
        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
        const std::uint8_t* glyph = glyphFor(c);
        if (glyph == nullptr) {
            cursor += 4.0f * scale;
            continue;
        }
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if ((glyph[row] & (0x10 >> col)) == 0) continue;
                paintDisc(image, cursor + static_cast<float>(col) * scale + scale * 0.5f,
                          y + static_cast<float>(row) * scale + scale * 0.5f, scale * 0.62f, colour, alpha);
            }
        }
        cursor += 6.0f * scale;
    }
}
} // namespace

namespace {

// The studio writes its generated content (dialogue graphs, shader graphs, timelines, localization) next
// to the assets it reads. Resolving that root through the platform layer means the same binary works from
// the repository, from a zip deployment next to the .exe, and from inside a macOS .app.
std::string assetRoot() {
    static const std::string root = [] {
        const auto resolved = sakura::platform::findAssetDirectory();
        if (!resolved.empty()) return resolved.string();
        return std::string{"assets"};
    }();
    return root;
}

} // namespace

int main(int argc, char** argv) {
    std::cout << sakura::platform::platformSummary() << std::endl;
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
            std::filesystem::create_directories(assetRoot() + "/dialogue");
            std::filesystem::create_directories(assetRoot() + "/config");
            std::filesystem::create_directories(assetRoot() + "/shaders");
            std::filesystem::create_directories(assetRoot() + "/timelines");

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
        } else if (std::strcmp(argv[i], "--capture-game1") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);

            // 1. Capture 18_game1_shrine_arena_combat_vertical_slice.png (1920x1080 2x2-SSAA Playable Game #1 Arena)
            {
                sakura::ShrineArenaVerticalSlice arena;
                arena.initialize(1920, 1080);
                arena.startNewArenaCampaign(true);
                arena.drawHitboxHurtboxGizmos = true;
                arena.drawEnemyNavPaths = true;
                arena.spawnPrefabByName("AstralKomainuGuardian", {0.25f, 0.0f, -1.35f}, 0.0f);
                for (int i = 0; i < 76; ++i) {
                    arena.input().setButtonRaw(sakura::InputButton::KeyW, i < 38);
                    arena.input().setButtonRaw(sakura::InputButton::MouseLeft, (i == 28 || i == 48));
                    arena.input().setButtonRaw(sakura::InputButton::MouseRight, (i == 68));
                    arena.stepFrame(1.0f / 60.0f);
                }
                arena.input().setButtonRaw(sakura::InputButton::KeyW, false);
                arena.input().setButtonRaw(sakura::InputButton::MouseLeft, false);
                arena.input().setButtonRaw(sakura::InputButton::MouseRight, false);
                const auto combatImg = arena.renderFrame(1920u, 1080u, true);
                const std::string shot18 = outDir + "/18_game1_shrine_arena_combat_vertical_slice.png";
                sakura::renderer::SoftwareRenderer::savePng(shot18, combatImg);
                std::cout << "[SakuraEngine v0.7.0] Captured " << shot18 << " (1920x1080 2x2-SSAA Game #1 Arena)\n";
            }

            // 2. Capture 19_game1_renderpath_multilingual_flow.png (1920x1080 4-Phase Game #1 Flow: Title[EN] -> Loading -> Menu/Pause[ES] -> Victory+Iris[JA])
            {
                auto downsample960 = [](const sakura::renderer::ImageRGBA8& src) {
                    sakura::renderer::ImageRGBA8 dst{};
                    dst.width = 960u;
                    dst.height = 540u;
                    dst.pixels.resize(960u * 540u * 4u, 255u);
                    for (std::uint32_t y = 0u; y < 540u; ++y) {
                        for (std::uint32_t x = 0u; x < 960u; ++x) {
                            const std::uint32_t sx = std::min(src.width - 1u, x * 2u);
                            const std::uint32_t sy = std::min(src.height - 1u, y * 2u);
                            std::uint32_t r = 0u, g = 0u, b = 0u;
                            for (std::uint32_t oy = 0u; oy < 2u; ++oy) {
                                for (std::uint32_t ox = 0u; ox < 2u; ++ox) {
                                    const std::size_t si = (static_cast<std::size_t>(std::min(src.height - 1u, sy + oy)) * src.width +
                                                            std::min(src.width - 1u, sx + ox)) * 4u;
                                    r += src.pixels[si + 0u];
                                    g += src.pixels[si + 1u];
                                    b += src.pixels[si + 2u];
                                }
                            }
                            const std::size_t di = (static_cast<std::size_t>(y) * 960u + x) * 4u;
                            dst.pixels[di + 0u] = static_cast<std::uint8_t>(r >> 2u);
                            dst.pixels[di + 1u] = static_cast<std::uint8_t>(g >> 2u);
                            dst.pixels[di + 2u] = static_cast<std::uint8_t>(b >> 2u);
                            dst.pixels[di + 3u] = 255u;
                        }
                    }
                    return dst;
                };

                sakura::ShrineArenaVerticalSlice flowSlice;
                flowSlice.initialize(1920, 1080);
                // Export default localization & input & scene YAML files to assets/
                flowSlice.localization().exportAllDefaultYamlFiles("assets/localization");
                flowSlice.input().saveBindingsFile("assets/config/input_bindings.yaml");

                const auto pTitle = downsample960(flowSlice.renderFrame(1920u, 1080u, false));

                flowSlice.activatePath(sakura::RenderPathPhase::LoadingScreenPath, false);
                flowSlice.stepFrame(1.0f / 60.0f);
                const auto pLoad = downsample960(flowSlice.renderFrame(1920u, 1080u, false));

                // Show Spanish [ES] live localized Title / Combat UI on bottom-left!
                flowSlice.localization().setActiveLanguage("es");
                flowSlice.uiSuite().applyLocalizedStrings(
                    [&](const std::string& k, const std::string& fb) { return flowSlice.localization().get(k, fb); });
                flowSlice.activatePath(sakura::RenderPathPhase::TitleMenuPath, false);
                flowSlice.uiSuite().setToastNotification(std::string(ICON_PH_SWORD " ") + flowSlice.localization().get("arena.wave_start"));
                flowSlice.uiSuite().tickAndSync(0.016f, 1.0f);
                const auto pEsCombat = downsample960(flowSlice.renderFrame(1920u, 1080u, false));

                // Show Japanese [JP-ROMAJI] + Sakura Circle Iris Wipe on Victory Result screen on bottom-right!
                flowSlice.localization().setActiveLanguage("ja");
                flowSlice.uiSuite().applyLocalizedStrings(
                    [&](const std::string& k, const std::string& fb) { return flowSlice.localization().get(k, fb); });
                flowSlice.activatePath(sakura::RenderPathPhase::VictoryResultPath, false);
                flowSlice.uiSuite().tickAndSync(0.016f, 1.5f);
                flowSlice.fadeManager().startTransition(0.80f, sakura::FadeStyle::SakuraCircleIrisWipe);
                flowSlice.fadeManager().update(0.60f); // Settle iris ring right around frame border!
                const auto pVictory = downsample960(flowSlice.renderFrame(1920u, 1080u, false));

                flowSlice.startNewArenaCampaign(true);
                sakura::PrefabRegistry::saveSceneInstancesYaml(
                    "assets/scenes/shrine_arena_wave1.yaml", "SakuraShrineArena_Wave1", flowSlice.spawnedInstances());

                sakura::renderer::ImageRGBA8 quad{};
                quad.width = 1920u;
                quad.height = 1080u;
                quad.pixels.resize(1920u * 1080u * 4u, 255u);
                auto blitPanel = [&](const sakura::renderer::ImageRGBA8& sub, std::uint32_t ox, std::uint32_t oy) {
                    for (std::uint32_t y = 0u; y < sub.height; ++y) {
                        for (std::uint32_t x = 0u; x < sub.width; ++x) {
                            const std::size_t si = (static_cast<std::size_t>(y) * sub.width + x) * 4u;
                            const std::size_t di = (static_cast<std::size_t>(oy + y) * quad.width + (ox + x)) * 4u;
                            quad.pixels[di + 0u] = sub.pixels[si + 0u];
                            quad.pixels[di + 1u] = sub.pixels[si + 1u];
                            quad.pixels[di + 2u] = sub.pixels[si + 2u];
                            quad.pixels[di + 3u] = 255u;
                        }
                    }
                };
                blitPanel(pTitle, 0u, 0u);
                blitPanel(pLoad, 960u, 0u);
                blitPanel(pEsCombat, 0u, 540u);
                blitPanel(pVictory, 960u, 540u);
                // Crisp sakura divider cross
                for (std::uint32_t x = 0u; x < 1920u; ++x) {
                    for (int dy = -1; dy <= 1; ++dy) {
                        const std::size_t di = (static_cast<std::size_t>(540 + dy) * 1920u + x) * 4u;
                        quad.pixels[di + 0u] = 244u; quad.pixels[di + 1u] = 114u; quad.pixels[di + 2u] = 168u;
                    }
                }
                for (std::uint32_t y = 0u; y < 1080u; ++y) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const std::size_t di = (static_cast<std::size_t>(y) * 1920u + static_cast<std::uint32_t>(960 + dx)) * 4u;
                        quad.pixels[di + 0u] = 244u; quad.pixels[di + 1u] = 114u; quad.pixels[di + 2u] = 168u;
                    }
                }
                const std::string shot19 = outDir + "/19_game1_renderpath_multilingual_flow.png";
                sakura::renderer::SoftwareRenderer::savePng(shot19, quad);
                std::cout << "[SakuraEngine v0.7.0] Captured " << shot19 << " (1920x1080 4-Phase RenderPath & Localization Quad)\n";
            }

            // 3. Capture 20_walnut_game1_arena_studio_inspector.png (1920x1080 Walnut IDE PlayableGame1Arena Workspace)
            {
                Walnut::ApplicationSpecification spec;
                spec.Name = "SakuraEngine v0.7.0 - Playable Game #1 Studio";
                spec.Width = 1920u;
                spec.Height = 1080u;
                Walnut::Application app(spec);
                auto layer = std::make_shared<sakura::editor::SakuraEditorLayer>(
                    sakura::editor::EditorWorkspaceLayout::PlayableGame1Arena);
                app.PushLayer(layer);
                app.SetMenubarCallback([layer]() { layer->RenderMainMenuBar(); });
                for (int f = 0; f < 16; ++f) {
                    app.StepOneFrame(1.0f / 60.0f);
                }
                layer->RefreshGame1ViewportRender();
                app.StepOneFrame(1.0f / 60.0f);
                const std::string shot20 = outDir + "/20_walnut_game1_arena_studio_inspector.png";
                app.SaveFramebufferPNG(shot20);
                std::cout << "[SakuraEngine v0.7.0] Captured " << shot20 << " (1920x1080 Walnut Game #1 Studio)\n";
            }
            return 0;
        }

        if (std::strcmp(argv[i], "--capture-v09") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);

            // 25_hair_cards_adaptive_quality.png -- hair-card + jiggle-bone lab beside the
            // Adaptive Quality governor, mid-recovery after a scripted heat spike.
            {
                Walnut::ApplicationSpecification spec;
                spec.Name = "Sakura Studio v0.9.0";
                spec.Width = 1920u;
                spec.Height = 1080u;
                Walnut::Application app(spec);
                auto layer = std::make_shared<sakura::editor::SakuraEditorLayer>(
                    sakura::editor::EditorWorkspaceLayout::HairAndAdaptiveQuality);
                app.PushLayer(layer);
                app.SetMenubarCallback([layer]() { layer->RenderMainMenuBar(); });
                for (int f = 0; f < 18; ++f) {
                    app.StepOneFrame(1.0f / 60.0f);
                }

                auto& gov = layer->adaptiveQuality();
                gov.setBottleneck(sakura::PerformanceBottleneck::GpuBound);
                gov.notifyThermal(sakura::ThermalState::Fair, 0.62f, 0.02f);
                layer->AdvanceAdaptiveQualityDemo(4.5f, 21.5);   // sustained p95 miss -> degrade
                gov.notifyThermal(sakura::ThermalState::Fair, 0.55f, 0.09f);
                layer->AdvanceAdaptiveQualityDemo(3.0f, 18.0);   // rising trend, pre-emptive step
                gov.notifyThermal(sakura::ThermalState::Nominal, 0.92f, -0.03f);
                layer->AdvanceAdaptiveQualityDemo(13.0f, 8.6);    // calm window -> one recovery

                layer->GustHairLab(1.0f);
                for (int f = 0; f < 6; ++f) {
                    app.StepOneFrame(1.0f / 60.0f);
                }
                const std::string shot25 = outDir + "/25_hair_cards_adaptive_quality.png";
                app.SaveFramebufferPNG(shot25);
                std::cout << "[SakuraEngine v0.9.0] Captured " << shot25
                          << " (1920x1080 Hair Cards + Jiggle Bones + Adaptive Quality)\n";
                std::cout << "[SakuraEngine v0.9.0] Governor: " << gov.statusLine() << "\n";
            }
            return 0;
        }

        if (std::strcmp(argv[i], "--capture-v091") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);

            // 26_cjk_localization_ja.png -- the playable arena workspace with the game HUD
            // driven by the Japanese table (real kana/kanji baked from NotoSansJP-CJK.ttf).
            {
                Walnut::ApplicationSpecification spec;
                spec.Name = "Sakura Studio v0.9.1";
                spec.Width = 1920u;
                spec.Height = 1080u;
                Walnut::Application app(spec);
                auto layer = std::make_shared<sakura::editor::SakuraEditorLayer>(
                    sakura::editor::EditorWorkspaceLayout::PlayableGame1Arena);
                app.PushLayer(layer);
                app.SetMenubarCallback([layer]() { layer->RenderMainMenuBar(); });
                for (int f = 0; f < 14; ++f) {
                    app.StepOneFrame(1.0f / 60.0f);
                }
                layer->SetGameLocalizationLanguage("ja");
                for (int f = 0; f < 4; ++f) {
                    app.StepOneFrame(1.0f / 60.0f);
                }
                layer->RefreshGame1ViewportRender();
                app.StepOneFrame(1.0f / 60.0f);
                const std::string shot26 = outDir + "/26_cjk_localization_ja_hud.png";
                app.SaveFramebufferPNG(shot26);
                std::cout << "[SakuraEngine v0.9.1] Captured " << shot26
                          << " (Japanese kana/kanji HUD, Noto Sans JP atlas band)\n";

                // 27_cctv_alarm_sources.png -- the same workspace after a CCTV sighting and a
                // tripped vault alarm have filed crime reports with no NPC witness at all.
                auto& world = layer->livingWorld();
                world.reportSurveilledCrime(sakura::Vec3{0.0f, 1.0f, 0.0f}, 0.9f);
                world.surveillance().tripAlarmsNear(sakura::Vec3{2.4f, 0.0f, -3.0f});
                world.reportSurveilledCrime(sakura::Vec3{2.4f, 1.0f, -3.0f}, 0.95f);
                layer->SetGameLocalizationLanguage("ko");
                for (int f = 0; f < 4; ++f) {
                    app.StepOneFrame(1.0f / 60.0f);
                }
                layer->RefreshGame1ViewportRender();
                app.StepOneFrame(1.0f / 60.0f);
                const std::string shot27 = outDir + "/27_cctv_alarm_crime_sources.png";
                app.SaveFramebufferPNG(shot27);
                std::cout << "[SakuraEngine v0.9.1] Captured " << shot27
                          << " (CCTV + alarm crime sources, Korean HUD)\n";

                // 28/29 -- the RmlUi title menu itself, rendered straight from the suite in
                // Japanese and Korean so the ideographs/kana/Hangul are judged at 1:1 scale.
                for (const auto& [lang, file] : std::vector<std::pair<std::string, std::string>>{
                         {"ja", "28_cjk_title_menu_ja.png"}, {"ko", "29_cjk_title_menu_ko.png"},
                         {"zh", "30_cjk_title_menu_zh.png"}}) {
                    layer->SetGameLocalizationLanguage(lang);
                    auto& suite = layer->game1Arena().uiSuite();
                    suite.setScreen(sakura::GameUiScreen::TitleStart);
                    suite.tickAndSync(1.0f / 60.0f, 0.5f);
                    sakura::renderer::ImageRGBA8 uiCanvas{};
                    uiCanvas.width = 1280u;
                    uiCanvas.height = 720u;
                    uiCanvas.pixels.assign(1280u * 720u * 4u, 0u);
                    suite.renderOnto(uiCanvas);
                    const std::string uiShot = outDir + "/" + file;
                    sakura::renderer::SoftwareRenderer::savePng(uiShot, uiCanvas);
                    const auto uiStats = suite.stats();
                    std::cout << "[SakuraEngine v0.9.1] Captured " << uiShot << " (" << lang
                              << " title menu, " << uiStats.trianglesSubmitted << " tris, "
                              << uiStats.unicodeGlyphsPacked << " CJK codepoints packed)\n";
                }
                std::cout << "[SakuraEngine v0.9.1] Wanted level: " << world.wantedLevel()
                          << " | witness reports: " << world.witnessCount() << "\n";
            }
            return 0;
        }


        if (std::strcmp(argv[i], "--capture-v010") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);

            // ---- v0.10 "Vermilion Slab" UI art-direction renders -------------------
            // The suite is a pure RmlUi overlay, so it is rendered headless straight
            // through the software rasteriser -- no GLFW window, no Vulkan device.
            sakura::RmlGameUiSuite suite;
            if (!suite.initialize(1280, 720)) {
                std::cout << "[SakuraEngine v0.10] UI suite failed to initialise\n";
                return 1;
            }
            suite.setCombatStats(742, 1000, 63, 12, "ASTRAL CASCADE");
            struct UiShot {
                sakura::GameUiScreen screen;
                const char* file;
                const char* note;
            };
            const UiShot shots[] = {
                {sakura::GameUiScreen::TitleStart, "31_ui_title_vermilion_slab.png",
                 "title screen: skewed nav ribbon, crimson CTA slab, diagonal field"},
                {sakura::GameUiScreen::CombatHud, "32_ui_combat_hud.png",
                 "combat HUD: turquoise HP / crimson SP, trailing damage bar, combo slab"},
                {sakura::GameUiScreen::ChaptersBriefs, "33_ui_chapters_briefs.png",
                 "chapter select: gold guiding accent, hard offset slab shadows"},
                {sakura::GameUiScreen::CharacterInventory, "34_ui_character_loadout.png",
                 "character loadout: teal guiding accent, relic rows, expression picker"},
                {sakura::GameUiScreen::DialogueVN, "35_ui_dialogue_visual_novel.png",
                 "visual novel: cream rule, crimson speaker tag, controller command bar"},
                {sakura::GameUiScreen::ExitConfirm, "36_ui_exit_modal.png",
                 "exit confirmation slab modal"},
            };
            for (const UiShot& shot : shots) {
                suite.setScreen(shot.screen);
                suite.tickAndSync(1.0f / 60.0f, 0.5f);
                sakura::renderer::ImageRGBA8 canvas{};
                canvas.width = 1280u;
                canvas.height = 720u;
                canvas.pixels.assign(1280u * 720u * 4u, 0u);
                suite.renderOnto(canvas);
                const std::string path = outDir + "/" + shot.file;
                sakura::renderer::SoftwareRenderer::savePng(path, canvas);
                const auto uiStats = suite.stats();
                std::cout << "[SakuraEngine v0.10] Captured " << path << " (" << uiStats.trianglesSubmitted
                          << " tris, " << uiStats.drawCalls << " draws) -- " << shot.note << "\n";
            }

            // ---- BC7 texture import proof sheet ------------------------------------
            // Left: RGBA8 source. Middle: BC7 -> unpack_bc7 round trip. Right: the
            // per-channel error amplified 32x so the block artefacts are visible.
            {
                const std::uint32_t w = 512u;
                const std::uint32_t h = 256u;
                sakura::renderer::ImageRGBA8 source{};
                source.width = w;
                source.height = h;
                source.pixels.assign(static_cast<std::size_t>(w) * h * 4u, 0u);
                for (std::uint32_t y = 0; y < h; ++y) {
                    for (std::uint32_t x = 0; x < w; ++x) {
                        const std::size_t i = (static_cast<std::size_t>(y) * w + x) * 4u;
                        const float fx = static_cast<float>(x) / static_cast<float>(w);
                        const float fy = static_cast<float>(y) / static_cast<float>(h);
                        // Vermilion gradient + ink chevrons + a soft highlight falloff,
                        // i.e. the kind of hard-edged palette the UI sheet uses.
                        float r = 0.90f * fx + 0.10f;
                        float g = 0.16f + 0.62f * fy * (0.5f + 0.5f * fx);
                        float b = 0.24f + 0.30f * (1.0f - fy);
                        if (((x / 32u) + (y / 32u)) % 2u == 0u) { r *= 0.72f; g *= 0.72f; b *= 0.78f; }
                        const float radial = 1.0f - std::min(1.0f, std::sqrt((fx - 0.5f) * (fx - 0.5f) +
                                                                            (fy - 0.5f) * (fy - 0.5f)) *
                                                                2.0f);
                        r = std::min(1.0f, r + 0.18f * radial);
                        g = std::min(1.0f, g + 0.18f * radial);
                        b = std::min(1.0f, b + 0.18f * radial);
                        source.pixels[i + 0] = static_cast<std::uint8_t>(r * 255.0f);
                        source.pixels[i + 1] = static_cast<std::uint8_t>(g * 255.0f);
                        source.pixels[i + 2] = static_cast<std::uint8_t>(b * 255.0f);
                        source.pixels[i + 3] = 255u;
                    }
                }

                sakura::TextureImportSettings settings{};
                settings.format = sakura::TextureFormat::Bc7;
                settings.generateMips = true;
                settings.uberLevel = 3;
                sakura::ImportedTexture texture{};
                std::string error;
                if (!sakura::TextureImporter::importFromRgba8(source, settings, texture, error)) {
                    std::cout << "[SakuraEngine v0.10] BC7 import failed: " << error << '\n';
                } else {
                    sakura::renderer::ImageRGBA8 decoded{};
                    sakura::TextureImporter::decodeMip(texture, 0u, decoded, error);
                    const double psnr = sakura::TextureImporter::computePsnr(source, decoded);

                    sakura::renderer::ImageRGBA8 sheet{};
                    sheet.width = w * 3u;
                    sheet.height = h;
                    sheet.pixels.assign(static_cast<std::size_t>(sheet.width) * sheet.height * 4u, 0u);
                    for (std::uint32_t y = 0; y < h; ++y) {
                        for (std::uint32_t x = 0; x < w; ++x) {
                            const std::size_t src = (static_cast<std::size_t>(y) * w + x) * 4u;
                            for (std::uint32_t panel = 0; panel < 3u; ++panel) {
                                const std::size_t dst =
                                    (static_cast<std::size_t>(y) * sheet.width + panel * w + x) * 4u;
                                for (int c = 0; c < 4; ++c) {
                                    std::uint8_t value = source.pixels[src + static_cast<std::size_t>(c)];
                                    if (panel == 1) value = decoded.pixels[src + static_cast<std::size_t>(c)];
                                    if (panel == 2) {
                                        const int delta = std::abs(static_cast<int>(source.pixels[src + c]) -
                                                                   static_cast<int>(decoded.pixels[src + c]));
                                        value = static_cast<std::uint8_t>(std::min(255, delta * 32));
                                    }
                                    sheet.pixels[dst + static_cast<std::size_t>(c)] = value;
                                }
                            }
                        }
                    }
                    const std::string path = outDir + "/37_bc7_texture_import.png";
                    sakura::renderer::SoftwareRenderer::savePng(path, sheet);
                    std::cout << "[SakuraEngine v0.10] Captured " << path << " (source | BC7 round trip | 32x error amplification)"
                              << " -- " << sakura::TextureImporter::report(texture)
                              << " -- PSNR " << psnr << " dB\n";
                    std::string saveError;
                    const std::string sakutex = "build/artifacts/vermilion_sheet_rgba8_to_bc7.sakutex";
                    std::filesystem::create_directories("build/artifacts");
                    if (sakura::TextureImporter::saveToFile(texture, sakutex, saveError)) {
                        std::cout << "[SakuraEngine v0.10] Wrote " << sakutex << '\n';
                    }
                }
            }
            return 0;
        }

        if (std::strcmp(argv[i], "--capture-simulation") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);

            // Four panels, one scene: the ragdoll's skinned joints, the soft body's deformed mesh, the
            // vehicle's rigged wheels and particles emitted from a mesh surface. Every polygon here comes
            // out of src/engine/SimulationBinding.cpp -- the same code a game frame would call.
            using namespace sakura;
            constexpr std::uint32_t W = 1280u;
            constexpr std::uint32_t H = 720u;

            renderer::ImageRGBA8 image{};
            image.width = W;
            image.height = H;
            image.pixels.assign(static_cast<std::size_t>(W) * H * 4u, 0u);
            for (std::size_t p = 0; p < static_cast<std::size_t>(W) * H; ++p) {
                const float v = static_cast<float>(p / W) / static_cast<float>(H);
                image.pixels[p * 4u + 0u] = static_cast<std::uint8_t>(16.0f + 22.0f * (1.0f - v));
                image.pixels[p * 4u + 1u] = static_cast<std::uint8_t>(15.0f + 20.0f * (1.0f - v));
                image.pixels[p * 4u + 2u] = static_cast<std::uint8_t>(30.0f + 34.0f * (1.0f - v));
                image.pixels[p * 4u + 3u] = 255u;
            }

            PaintCamera camera{};
            camera.position = {0.0f, 2.55f, -8.4f};
            camera.target = {0.05f, 1.25f, 0.4f};
            camera.tanHalfFovY = 0.52f;
            camera.width = W;
            camera.height = H;

            std::vector<PaintPoint> discs;
            discs.reserve(4096);

            const Vec3 inkCrimson{0.90f, 0.15f, 0.25f};
            const Vec3 inkTeal{0.18f, 0.84f, 0.76f};
            const Vec3 inkGold{0.96f, 0.73f, 0.23f};
            const Vec3 inkLavender{0.66f, 0.62f, 0.96f};
            const Vec3 inkCream{0.97f, 0.93f, 0.88f};

            // ---- panel 1: ragdoll, skinned through the palette ----
            SkinningSkeleton skeleton{};
            constexpr int kBones = 5;
            for (int b = 0; b < kBones; ++b) {
                skeleton.restWorld.push_back(translation(Vec3{-2.9f, 1.9f + 0.34f * static_cast<float>(b), 0.0f}));
                skeleton.joints.push_back(b);
                skeleton.inverseBind.push_back(inverse(skeleton.restWorld.back()));
            }
            RagdollSkinBinding binder;
            binder.bind(skeleton, {0, 1, 2, 3, 4});
            RagdollChain chain(kBones, 0.34f, Vec3{-2.9f, 1.9f, 0.0f});
            chain.pinRoot(false);
            RagdollSettings ragdoll{};
            ragdoll.maxBendDegrees = 78.0f;
            ragdoll.groundY = 0.0f;
            for (int step = 0; step < 90; ++step) chain.step(1.0f / 60.0f, ragdoll);
            const std::vector<Mat4> palette = binder.paletteFromJoints(chain.joints());

            PaintPoint previous{};
            bool hasPrevious = false;
            for (std::size_t b = 0; b < chain.joints().size(); ++b) {
                PaintPoint joint{};
                if (!paintProject(camera, chain.joints()[b], joint)) continue;
                joint.radius = 7.0f;
                joint.colour = inkCrimson;
                discs.push_back(joint);
                if (hasPrevious) {
                    const int steps = 6;
                    for (int k = 1; k < steps; ++k) {
                        const float t = static_cast<float>(k) / static_cast<float>(steps);
                        PaintPoint along = previous;
                        along.x = previous.x + (joint.x - previous.x) * t;
                        along.y = previous.y + (joint.y - previous.y) * t;
                        along.radius = 2.0f;
                        along.colour = Vec3{0.62f, 0.14f, 0.22f};
                        discs.push_back(along);
                    }
                }
                previous = joint;
                hasPrevious = true;
            }
            // Bone-space probe points skinned through the palette: these are the "vertices".
            for (std::size_t b = 1; b < skeleton.restWorld.size(); ++b) {
                for (int probe = 0; probe < 5; ++probe) {
                    const float angle = static_cast<float>(probe) * 1.2566f + static_cast<float>(b);
                    const Vec3 bindSpace = transformPoint(skeleton.restWorld[b], Vec3{}) +
                                           Vec3{std::cos(angle) * 0.16f, 0.17f, std::sin(angle) * 0.16f};
                    const Vec3 skinned = transformPoint(palette[b], bindSpace);
                    PaintPoint dot{};
                    if (!paintProject(camera, skinned, dot)) continue;
                    dot.radius = 3.2f;
                    dot.colour = Vec3{0.98f, 0.55f, 0.60f};
                    discs.push_back(dot);
                }
            }

            // ---- panel 2: soft body lattice + the mesh it deforms ----
            SoftBodyLattice soft(3, 1.15f, Vec3{0.0f, 1.35f, 0.0f});
            LatticeDeform deform;
            std::vector<Vec3> ring;
            for (int v = 0; v < 40; ++v) {
                const float angle = static_cast<float>(v) * 0.1570796f;
                ring.push_back(Vec3{std::cos(angle) * 0.52f, 1.35f + std::sin(angle * 2.0f) * 0.22f,
                                    std::sin(angle) * 0.52f});
            }
            deform.bind(Vec3{0.0f, 1.35f, 0.0f}, 1.15f, 3, ring);
            SoftBodySettings softSettings{};
            softSettings.groundY = 0.12f;
            for (int step = 0; step < 50; ++step) soft.step(1.0f / 60.0f, softSettings);
            const std::vector<Vec3> deformed = deform.deform(soft.positions());
            for (const Vec3& particle : soft.positions()) {
                PaintPoint dot{};
                if (!paintProject(camera, particle, dot)) continue;
                dot.radius = 2.6f;
                dot.colour = Vec3{0.12f, 0.45f, 0.44f};
                discs.push_back(dot);
            }
            for (const Vec3& vertex : deformed) {
                PaintPoint dot{};
                if (!paintProject(camera, vertex, dot)) continue;
                dot.radius = 4.0f;
                dot.colour = inkTeal;
                discs.push_back(dot);
            }

            // ---- panel 3: vehicle rig ----
            VehicleSettings car{};
            VehicleRig rig;
            rig.bind(car);
            VehicleDynamics dynamics(car);
            dynamics.reset(Vec3{2.35f, 0.0f, -3.1f}, 0.35f);
            for (int step = 0; step < 42; ++step) dynamics.step(1.0f / 60.0f, 1.0f, 0.0f, step > 26 ? 0.8f : 0.1f);
            rig.update(dynamics.state(), 1.0f / 60.0f, 0.45f);
            const Mat4 body = rig.bodyTransform();
            const Vec3 corners[4] = {{-0.78f, 0.55f, 1.31f}, {0.78f, 0.55f, 1.31f},
                                     {0.78f, 0.55f, -1.31f}, {-0.78f, 0.55f, -1.31f}};
            PaintPoint outline[4];
            bool outlineOk = true;
            for (int c = 0; c < 4; ++c) {
                if (!paintProject(camera, transformPoint(body, corners[c]), outline[c])) outlineOk = false;
            }
            if (outlineOk) {
                for (int c = 0; c < 4; ++c) {
                    paintLine(image, outline[c], outline[(c + 1) % 4], inkGold, 0.55f, 2.0f);
                }
            }
            for (const WheelTransform& wheel : rig.wheels()) {
                PaintPoint hub{};
                if (!paintProject(camera, wheel.position, hub)) continue;
                hub.radius = 8.0f - wheel.compression * 6.0f;
                hub.colour = inkGold;
                discs.push_back(hub);
                PaintPoint marker{};
                const Vec3 spinOffset = Vec3{std::cos(wheel.spinRadians) * 0.22f, std::sin(wheel.spinRadians) * 0.22f, 0.0f};
                if (paintProject(camera, wheel.position + spinOffset, marker)) {
                    paintLine(image, hub, marker, Vec3{0.98f, 0.9f, 0.62f}, 0.8f, 1.6f);
                }
            }

            // ---- panel 4: particles emitted from a mesh surface ----
            std::vector<Vec3> sphereVertices;
            std::vector<std::uint32_t> sphereIndices;
            constexpr int kRings = 10;
            constexpr int kSegments = 16;
            for (int r = 0; r <= kRings; ++r) {
                const float phi = 3.14159265f * static_cast<float>(r) / static_cast<float>(kRings);
                for (int sgm = 0; sgm < kSegments; ++sgm) {
                    const float theta = 6.2831853f * static_cast<float>(sgm) / static_cast<float>(kSegments);
                    sphereVertices.push_back(Vec3{std::sin(phi) * std::cos(theta), std::cos(phi),
                                                  std::sin(phi) * std::sin(theta)} * 0.55f +
                                             Vec3{-1.35f, 2.35f, 0.9f});
                }
            }
            for (int r = 0; r < kRings; ++r) {
                for (int sgm = 0; sgm < kSegments; ++sgm) {
                    const std::uint32_t a = static_cast<std::uint32_t>(r * kSegments + sgm);
                    const std::uint32_t b = static_cast<std::uint32_t>(r * kSegments + (sgm + 1) % kSegments);
                    const std::uint32_t c = static_cast<std::uint32_t>((r + 1) * kSegments + sgm);
                    const std::uint32_t d = static_cast<std::uint32_t>((r + 1) * kSegments + (sgm + 1) % kSegments);
                    sphereIndices.insert(sphereIndices.end(), {a, c, b, b, c, d});
                }
            }
            const std::vector<MeshParticle> emitted =
                emitFromMeshSurface(sphereVertices, sphereIndices, 700, 90210u, Vec3{0.0f, 0.35f, 0.0f}, 0.5f, 1.4f);
            for (const MeshParticle& particle : emitted) {
                // Advance each particle along its velocity so the burst reads as motion, not a shell.
                const Vec3 drifted = particle.position + particle.velocity * 0.55f;
                PaintPoint dot{};
                if (!paintProject(camera, drifted, dot)) continue;
                dot.radius = 1.8f;
                dot.colour = inkLavender;
                dot.alpha = 0.8f;
                discs.push_back(dot);
            }
            for (const Vec3& vertex : sphereVertices) {
                PaintPoint dot{};
                if (!paintProject(camera, vertex, dot)) continue;
                dot.radius = 1.2f;
                dot.colour = Vec3{0.32f, 0.30f, 0.48f};
                discs.push_back(dot);
            }

            // Painter's algorithm: far to near, so the panels read in depth.
            std::sort(discs.begin(), discs.end(),
                      [](const PaintPoint& a, const PaintPoint& b) { return a.depth > b.depth; });
            for (const PaintPoint& disc : discs) paintDisc(image, disc.x, disc.y, disc.radius, disc.colour, disc.alpha);

            // Labels: each panel says what is being proven.
            paintText(image, 118.0f, 586.0f, "VEHICLE RIG", inkGold, 3.0f, 0.95f);
            paintText(image, 118.0f, 614.0f, "4 WHEELS + SPIN", Vec3{0.72f, 0.55f, 0.30f}, 2.0f, 0.9f);
            paintText(image, 556.0f, 586.0f, "SOFT BODY", inkTeal, 3.0f, 0.95f);
            paintText(image, 556.0f, 614.0f, "27 CAGE + 40 VERTS", Vec3{0.14f, 0.52f, 0.50f}, 2.0f, 0.9f);
            paintText(image, 838.0f, 586.0f, "RAGDOLL SKIN", inkCrimson, 3.0f, 0.95f);
            paintText(image, 838.0f, 614.0f, "5 JOINTS SKINNED", Vec3{0.62f, 0.18f, 0.26f}, 2.0f, 0.9f);
            paintText(image, 610.0f, 62.0f, "MESH EMIT 700", inkLavender, 2.0f, 0.85f);
            paintText(image, 40.0f, 30.0f, "SIMULATION BINDINGS V0.10.4", inkCream, 3.0f, 0.9f);

            const std::string path = outDir + "/41_simulation_bindings.png";
            renderer::SoftwareRenderer::savePng(path, image);
            std::cout << "[SakuraEngine v0.10.4] Captured " << path << " -- ragdoll " << chain.joints().size()
                      << " joints skinned (max pose delta " << binder.maxPoseDelta() << " m), lattice "
                      << soft.positions().size() << " particles deforming " << deform.vertexCount()
                      << " vertices, vehicle at " << dynamics.state().speedMps << " m/s with wheel spin "
                      << rig.spinRadians() << " rad, " << emitted.size() << " mesh-emitted particles\n";
            return 0;
        }

        if (std::strcmp(argv[i], "--capture-screenspace") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);
            using namespace sakura;
            using namespace sakura::renderer;

            constexpr std::uint32_t W = 1280u;
            constexpr std::uint32_t H = 720u;
            ImageRGBA8 image{};
            image.width = W;
            image.height = H;
            image.pixels.assign(static_cast<std::size_t>(W) * H * 4u, 0u);
            for (std::uint32_t y = 0; y < H; ++y) {
                const float v = static_cast<float>(y) / static_cast<float>(H);
                for (std::uint32_t x = 0; x < W; ++x) {
                    const std::size_t index = (static_cast<std::size_t>(y) * W + x) * 4u;
                    image.pixels[index + 0u] = static_cast<std::uint8_t>(14.0f + 20.0f * (1.0f - v));
                    image.pixels[index + 1u] = static_cast<std::uint8_t>(13.0f + 18.0f * (1.0f - v));
                    image.pixels[index + 2u] = static_cast<std::uint8_t>(27.0f + 32.0f * (1.0f - v));
                    image.pixels[index + 3u] = 255u;
                }
            }

            // ---- the scene: a glossy floor, two props, a pillar and a wall behind it ----
            // The wall is only there so the floor and the props have something to reflect.
            PostCamera camera{};
            camera.position = {0.0f, 1.42f, -3.55f};
            const Vec3 lookTarget{0.12f, 0.60f, 2.10f};
            camera.forward = normalize(lookTarget - camera.position);
            camera.right = normalize(cross(camera.forward, Vec3{0.0f, 1.0f, 0.0f}));
            camera.up = cross(camera.right, camera.forward);
            camera.tanHalfFovY = 0.44f;
            camera.aspect = 1.0f;
            camera.nearPlane = 0.05f;
            camera.farPlane = 120.0f;

            const Vec3 sphereCentre{-0.92f, 0.55f, 1.55f};
            const float sphereRadius = 0.55f;
            const Vec3 boxCentre{0.80f, 0.40f, 2.05f};
            const Vec3 boxHalf{0.40f, 0.40f, 0.40f};
            const Vec3 pillarCentre{1.92f, 1.10f, 3.45f};
            const Vec3 pillarHalf{0.26f, 1.10f, 0.26f};
            const float wallZ = 6.0f;
            const Vec3 lightDirection = normalize(Vec3{-0.45f, 0.80f, -0.40f});

            const Vec3 floorAlbedo{0.50f, 0.45f, 0.39f};   // the studio's lit floor, kept glossy for SSR
            const Vec3 sphereAlbedo{0.72f, 0.14f, 0.22f};
            const Vec3 boxAlbedo{0.14f, 0.55f, 0.52f};
            const Vec3 wallAlbedo{0.36f, 0.34f, 0.50f};

            struct Hit {
                float distance = 1.0e30f;
                Vec3 normal{0.0f, 1.0f, 0.0f};
                Vec3 albedo{0.0f, 0.0f, 0.0f};
                bool valid = false;
            };

            const auto boxHit = [](Vec3 origin, Vec3 dir, Vec3 centre, Vec3 half, Vec3& normal, float& distance) {
                const Vec3 lo = centre - half;
                const Vec3 hi = centre + half;
                float tMin = -1.0e30f;
                float tMax = 1.0e30f;
                int axis = -1;
                for (int a = 0; a < 3; ++a) {
                    const float o = a == 0 ? origin.x : (a == 1 ? origin.y : origin.z);
                    const float d = a == 0 ? dir.x : (a == 1 ? dir.y : dir.z);
                    const float l = a == 0 ? lo.x : (a == 1 ? lo.y : lo.z);
                    const float h = a == 0 ? hi.x : (a == 1 ? hi.y : hi.z);
                    if (std::abs(d) < 1.0e-6f) {
                        if (o < l || o > h) return false;
                        continue;
                    }
                    float t0 = (l - o) / d;
                    float t1 = (h - o) / d;
                    if (t0 > t1) std::swap(t0, t1);
                    if (t0 > tMin) { tMin = t0; axis = a; }
                    tMax = std::min(tMax, t1);
                    if (tMin > tMax) return false;
                }
                if (axis < 0 || tMin <= 0.0f) return false;
                normal = axis == 0 ? Vec3{dir.x > 0.0f ? -1.0f : 1.0f, 0.0f, 0.0f}
                                   : (axis == 1 ? Vec3{0.0f, dir.y > 0.0f ? -1.0f : 1.0f, 0.0f}
                                                : Vec3{0.0f, 0.0f, dir.z > 0.0f ? -1.0f : 1.0f});
                distance = tMin;
                return true;
            };

            const auto trace = [&](Vec3 dir) {
                Hit hit{};
                if (dir.y < -1.0e-4f) {
                    const float t = -camera.position.y / dir.y;
                    if (t > 0.0f) { hit.distance = t; hit.normal = {0.0f, 1.0f, 0.0f}; hit.albedo = floorAlbedo; hit.valid = true; }
                }
                const Vec3 oc = camera.position - sphereCentre;
                const float b = dot(oc, dir);
                const float c = dot(oc, oc) - sphereRadius * sphereRadius;
                const float disc = b * b - c;
                if (disc > 0.0f) {
                    const float t = -b - std::sqrt(disc);
                    if (t > 0.0f && t < hit.distance) {
                        hit.distance = t;
                        hit.normal = normalize(camera.position + dir * t - sphereCentre);
                        hit.albedo = sphereAlbedo;
                        hit.valid = true;
                    }
                }
                Vec3 normal{};
                float distance = 0.0f;
                if (boxHit(camera.position, dir, boxCentre, boxHalf, normal, distance) && distance < hit.distance) {
                    hit.distance = distance; hit.normal = normal; hit.albedo = boxAlbedo; hit.valid = true;
                }
                if (boxHit(camera.position, dir, pillarCentre, pillarHalf, normal, distance) && distance < hit.distance) {
                    hit.distance = distance; hit.normal = normal; hit.albedo = wallAlbedo * 1.15f; hit.valid = true;
                }
                if (dir.z > 1.0e-4f) {
                    const float t = (wallZ - camera.position.z) / dir.z;
                    if (t > 0.0f && t < hit.distance) {
                        hit.distance = t; hit.normal = {0.0f, 0.0f, -1.0f}; hit.albedo = wallAlbedo; hit.valid = true;
                    }
                }
                return hit;
            };

            const auto skyColour = [](Vec3 dir) {
                const float h = std::clamp(dir.y * 0.5f + 0.5f, 0.0f, 1.0f);
                const Vec3 horizon{0.52f, 0.40f, 0.42f};
                const Vec3 zenith{0.06f, 0.08f, 0.16f};
                return mix(zenith, horizon, std::pow(1.0f - h, 2.2f));
            };

            const auto shade = [&](const Hit& hit, Vec3 dir) {
                if (!hit.valid) return skyColour(dir);
                const Vec3 point = camera.position + dir * hit.distance;
                const float ndl = std::max(dot(hit.normal, lightDirection), 0.0f);
                const Vec3 ambient = mix(Vec3{0.16f, 0.17f, 0.26f}, Vec3{0.38f, 0.40f, 0.50f},
                                         std::clamp(hit.normal.y, 0.0f, 1.0f));
                Vec3 colour = hit.albedo * (ambient + Vec3{0.92f, 0.86f, 0.72f} * ndl);
                // One GGX highlight so the materials read as glossy, which is what makes SSR matter.
                const Vec3 viewDir = normalize(camera.position - point);
                const float ndv = std::max(dot(hit.normal, viewDir), 1.0e-3f);
                const Vec3 halfVector = normalize(lightDirection + viewDir);
                const float ndh = std::max(dot(hit.normal, halfVector), 0.0f);
                colour = colour + Vec3{1.0f, 0.94f, 0.84f} * (std::pow(ndh, 90.0f) * ndl * 0.85f);
                return colour;
            };

            constexpr std::uint32_t kPanel = 380u;
            const Vec3 inkCream{0.97f, 0.93f, 0.88f};
            const Vec3 inkTeal{0.18f, 0.84f, 0.76f};
            const Vec3 inkGold{0.96f, 0.73f, 0.23f};
            const Vec3 inkCrimson{0.90f, 0.15f, 0.25f};
            const Vec3 inkLavender{0.66f, 0.62f, 0.96f};

            // Renders one panel and applies the tested CPU references in exactly the order post.frag does:
            // base shading -> contact shadow multiply -> additive SSR -> (optional) FXAA.
            struct PanelResult {
                std::vector<Vec3> colour;
                int ssrHits = 0;
                float maxConfidence = 0.0f;
                float minContact = 1.0f;
            };
            const auto renderPanel = [&](std::uint32_t samples) {
                PanelResult result;
                result.colour.assign(static_cast<std::size_t>(kPanel) * kPanel, Vec3{0.0f, 0.0f, 0.0f});
                DepthNormalFrame frame{};
                frame.width = kPanel;
                frame.height = kPanel;
                frame.linearDepth.assign(static_cast<std::size_t>(kPanel) * kPanel, 0.0f);
                frame.normal.assign(static_cast<std::size_t>(kPanel) * kPanel, Vec3{0.0f, 1.0f, 0.0f});

                const float sampleStep = 1.0f / static_cast<float>(samples);
                for (std::uint32_t y = 0; y < kPanel; ++y) {
                    for (std::uint32_t x = 0; x < kPanel; ++x) {
                        Vec3 accum{0.0f, 0.0f, 0.0f};
                        for (std::uint32_t sy = 0; sy < samples; ++sy) {
                            for (std::uint32_t sx = 0; sx < samples; ++sx) {
                                const float px = (static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) * sampleStep) /
                                                 static_cast<float>(kPanel);
                                const float py = (static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) * sampleStep) /
                                                 static_cast<float>(kPanel);
                                const float ndcX = (px * 2.0f - 1.0f) * camera.tanHalfFovY * camera.aspect;
                                const float ndcY = (1.0f - py * 2.0f) * camera.tanHalfFovY;
                                const Vec3 dir = normalize(camera.right * ndcX + camera.up * ndcY + camera.forward);
                                accum = accum + shade(trace(dir), dir);
                            }
                        }
                        const float inverse = 1.0f / static_cast<float>(samples * samples);
                        result.colour[static_cast<std::size_t>(y) * kPanel + x] = accum * inverse;

                        // The depth/normal buffer for contact shadows and SSR comes from a single primary
                        // ray per pixel, the way the g-buffer does.
                        const float px = (static_cast<float>(x) + 0.5f) / static_cast<float>(kPanel);
                        const float py = (static_cast<float>(y) + 0.5f) / static_cast<float>(kPanel);
                        const float ndcX = (px * 2.0f - 1.0f) * camera.tanHalfFovY * camera.aspect;
                        const float ndcY = (1.0f - py * 2.0f) * camera.tanHalfFovY;
                        const Vec3 dir = normalize(camera.right * ndcX + camera.up * ndcY + camera.forward);
                        const Hit hit = trace(dir);
                        const std::size_t index = static_cast<std::size_t>(y) * kPanel + x;
                        if (!hit.valid) continue;
                        const Vec3 point = camera.position + dir * hit.distance;
                        frame.linearDepth[index] = length(point - camera.position);
                        frame.normal[index] = hit.normal;
                    }
                }

                // Contact shadow + SSR pass, reading the buffer the way post.frag reads hdrSceneTex.
                std::vector<Vec3> shaded = result.colour;
                for (std::uint32_t y = 0; y < kPanel; ++y) {
                    for (std::uint32_t x = 0; x < kPanel; ++x) {
                        const std::size_t index = static_cast<std::size_t>(y) * kPanel + x;
                        if (frame.linearDepth[index] <= 0.0f) continue;
                        const Vec3 normal = frame.normal[index];
                        const Vec3 point = camera.position + normalize(
                            camera.right * ((static_cast<float>(x) + 0.5f) / static_cast<float>(kPanel) * 2.0f - 1.0f) *
                                camera.tanHalfFovY * camera.aspect +
                            camera.up * (1.0f - (static_cast<float>(y) + 0.5f) / static_cast<float>(kPanel) * 2.0f) *
                                camera.tanHalfFovY + camera.forward) * frame.linearDepth[index];

                        ContactShadowSettings shadow{};
                        const float visibility = screenSpaceContactShadows(frame, camera, x, y, point, normal,
                                                                          lightDirection, shadow);
                        result.minContact = std::min(result.minContact, visibility);
                        Vec3 colour = shaded[index] * visibility;

                        ScreenSpaceReflectionSettings reflection{};
                        const ScreenSpaceReflectionHit hit =
                            screenSpaceReflection(frame, camera, point, normal, reflection);
                        if (hit.hit) {
                            ++result.ssrHits;
                            result.maxConfidence = std::max(result.maxConfidence, hit.confidence);
                            const int hx = std::min(static_cast<int>(hit.u * static_cast<float>(kPanel)),
                                                    static_cast<int>(kPanel) - 1);
                            const int hy = std::min(static_cast<int>(hit.v * static_cast<float>(kPanel)),
                                                    static_cast<int>(kPanel) - 1);
                            const Vec3 reflected = shaded[static_cast<std::size_t>(hy) * kPanel + hx];
                            const float viewCos = std::max(dot(normal, normalize(camera.position - point)), 0.0f);
                            const float fresnel = std::pow(1.0f - viewCos, 5.0f);
                            colour = colour + reflected * ((0.05f + fresnel * 0.95f) * 0.55f * hit.confidence);
                        }
                        shaded[index] = colour;
                    }
                }
                result.colour = shaded;
                return result;
            };

            const PanelResult aliased = renderPanel(1u);
            const PanelResult supersampled = renderPanel(4u);
            const std::vector<Vec3> fxaa = fxaaFilter(aliased.colour, kPanel, kPanel, FxaaSettings{});

            int fxaaChanged = 0;
            for (std::size_t i = 0; i < fxaa.size(); ++i) {
                if (length(fxaa[i] - aliased.colour[i]) > 1.0e-4f) ++fxaaChanged;
            }
            // Hard steps: neighbouring pixels whose luma jumps by more than 0.18. A supersampled frame
            // has few, an aliased one has many, and FXAA should pull the aliased count down.
            const auto hardSteps = [](const std::vector<Vec3>& pixels) {
                const auto luma = [](const Vec3& c) { return dot(c, Vec3{0.2126f, 0.7152f, 0.0722f}); };
                int count = 0;
                for (std::uint32_t y = 0; y < kPanel; ++y) {
                    for (std::uint32_t x = 0; x + 1u < kPanel; ++x) {
                        const std::size_t index = static_cast<std::size_t>(y) * kPanel + x;
                        if (std::abs(luma(pixels[index + 1u]) - luma(pixels[index])) > 0.18f) ++count;
                    }
                }
                for (std::uint32_t y = 0; y + 1u < kPanel; ++y) {
                    for (std::uint32_t x = 0; x < kPanel; ++x) {
                        const std::size_t index = static_cast<std::size_t>(y) * kPanel + x;
                        if (std::abs(luma(pixels[index + kPanel]) - luma(pixels[index])) > 0.18f) ++count;
                    }
                }
                return count;
            };

            // Projected point on the sphere's silhouette; the inset crops here.
            float silhouetteU = 0.5f;
            float silhouetteV = 0.5f;
            float silhouetteDepth = 0.0f;
            if (!projectToScreen(camera, sphereCentre + Vec3{sphereRadius * 0.80f, -sphereRadius * 0.62f, 0.0f},
                                 silhouetteU, silhouetteV, silhouetteDepth)) {
                silhouetteU = 0.5f;
                silhouetteV = 0.5f;
            }

            const auto blit = [&](const std::vector<Vec3>& pixels, std::uint32_t originX, std::uint32_t originY) {
                for (std::uint32_t y = 0; y < kPanel; ++y) {
                    for (std::uint32_t x = 0; x < kPanel; ++x) {
                        const Vec3 c = pixels[static_cast<std::size_t>(y) * kPanel + x];
                        const std::size_t index = (static_cast<std::size_t>(originY + y) * W + originX + x) * 4u;
                        image.pixels[index + 0u] = static_cast<std::uint8_t>(std::clamp(c.x, 0.0f, 1.0f) * 255.0f);
                        image.pixels[index + 1u] = static_cast<std::uint8_t>(std::clamp(c.y, 0.0f, 1.0f) * 255.0f);
                        image.pixels[index + 2u] = static_cast<std::uint8_t>(std::clamp(c.z, 0.0f, 1.0f) * 255.0f);
                        image.pixels[index + 3u] = 255u;
                    }
                }

                // 112x112 inset, the 14x14 crop around the silhouette blown up 8x -- at this scale the
                // stair-steps and what FXAA does to them are visible without a magnifying glass.
                const int cx = std::clamp(static_cast<int>(silhouetteU * static_cast<float>(kPanel)), 8,
                                          static_cast<int>(kPanel) - 8);
                const int cy = std::clamp(static_cast<int>(silhouetteV * static_cast<float>(kPanel)), 8,
                                          static_cast<int>(kPanel) - 8);
                constexpr int kCrop = 14;
                constexpr int kZoom = 8;
                const std::uint32_t insetX = originX + 12u;
                const std::uint32_t insetY = originY + kPanel - 12u - static_cast<std::uint32_t>(kCrop * kZoom);
                for (int y = 0; y < kCrop * kZoom; ++y) {
                    for (int x = 0; x < kCrop * kZoom; ++x) {
                        const int sx = std::clamp(cx - kCrop / 2 + x / kZoom, 0, static_cast<int>(kPanel) - 1);
                        const int sy = std::clamp(cy - kCrop / 2 + y / kZoom, 0, static_cast<int>(kPanel) - 1);
                        const Vec3 c = pixels[static_cast<std::size_t>(sy) * kPanel + sx];
                        const std::size_t index = (static_cast<std::size_t>(insetY + y) * W + insetX + x) * 4u;
                        image.pixels[index + 0u] = static_cast<std::uint8_t>(std::clamp(c.x, 0.0f, 1.0f) * 255.0f);
                        image.pixels[index + 1u] = static_cast<std::uint8_t>(std::clamp(c.y, 0.0f, 1.0f) * 255.0f);
                        image.pixels[index + 2u] = static_cast<std::uint8_t>(std::clamp(c.z, 0.0f, 1.0f) * 255.0f);
                        image.pixels[index + 3u] = 255u;
                    }
                }
                for (int y = 0; y < kCrop * kZoom; ++y) {
                    for (int edge = 0; edge < 2; ++edge) {
                        const std::size_t a = (static_cast<std::size_t>(insetY + y) * W + insetX +
                                               static_cast<std::uint32_t>(edge == 0 ? 0 : kCrop * kZoom - 1)) * 4u;
                        image.pixels[a + 0u] = 235u; image.pixels[a + 1u] = 180u; image.pixels[a + 2u] = 60u;
                        const std::size_t b = (static_cast<std::size_t>(insetY + static_cast<std::uint32_t>(edge == 0 ? 0 : kCrop * kZoom - 1)) * W +
                                               insetX + static_cast<std::uint32_t>(y)) * 4u;
                        image.pixels[b + 0u] = 235u; image.pixels[b + 1u] = 180u; image.pixels[b + 2u] = 60u;
                    }
                }
            };

            constexpr std::uint32_t kPanelY = 112u;
            const std::uint32_t panelX[3] = {26u, 450u, 874u};
            blit(aliased.colour, panelX[0], kPanelY);
            blit(supersampled.colour, panelX[1], kPanelY);
            blit(fxaa, panelX[2], kPanelY);

            // Panel frames.
            for (int p = 0; p < 3; ++p) {
                for (std::uint32_t x = 0; x < kPanel; ++x) {
                    for (std::uint32_t edge : {0u, 1u}) {
                        const std::uint32_t y = edge == 0u ? kPanelY : kPanelY + kPanel - 1u;
                        const std::size_t index = (static_cast<std::size_t>(y) * W + panelX[p] + x) * 4u;
                        image.pixels[index + 0u] = 46u; image.pixels[index + 1u] = 46u; image.pixels[index + 2u] = 62u;
                    }
                }
                for (std::uint32_t y = 0; y < kPanel; ++y) {
                    for (std::uint32_t edge : {0u, 1u}) {
                        const std::uint32_t x = panelX[p] + (edge == 0u ? 0u : kPanel - 1u);
                        const std::size_t index = (static_cast<std::size_t>(kPanelY + y) * W + x) * 4u;
                        image.pixels[index + 0u] = 46u; image.pixels[index + 1u] = 46u; image.pixels[index + 2u] = 62u;
                    }
                }
            }

            const std::string stepsAliased = std::to_string(hardSteps(aliased.colour));
            const std::string stepsTruth = std::to_string(hardSteps(supersampled.colour));
            const std::string stepsFxaa = std::to_string(hardSteps(fxaa));
            const std::string contactText = std::to_string(static_cast<int>((1.0f - aliased.minContact) * 100.0f));
            const std::string ssrText = std::to_string(aliased.ssrHits);
            const std::string confText = std::to_string(static_cast<int>(aliased.maxConfidence * 100.0f));

            paintText(image, 40.0f, 40.0f, "SCREEN-SPACE EFFECTS V0.10.5", inkCream, 4.0f, 0.95f);
            paintText(image, 40.0f, 74.0f, "FXAA FROM DEPTH + CONTACT SHADOWS + SSR ON EVERY SURFACE", inkLavender, 2.0f, 0.85f);
            paintText(image, 26.0f, 530.0f, "1 SPP", inkCream, 3.0f, 0.95f);
            paintText(image, 26.0f, 558.0f, "STAIRS + CRAWL", inkCrimson, 2.0f, 0.9f);
            paintText(image, 450.0f, 530.0f, "4X4 SUPERSAMPLED", inkCream, 3.0f, 0.95f);
            paintText(image, 450.0f, 558.0f, "GEOMETRY TRUTH", inkTeal, 2.0f, 0.9f);
            paintText(image, 874.0f, 530.0f, "FXAA 8 TAP", inkCream, 3.0f, 0.95f);
            paintText(image, 874.0f, 558.0f, "CHANGED " + std::to_string(fxaaChanged) + " PX", inkGold, 2.0f, 0.9f);
            paintText(image, 26.0f, 600.0f, "HARD STEPS " + stepsAliased + " TRUTH " + stepsTruth, inkCream, 2.0f, 0.9f);
            paintText(image, 26.0f, 628.0f, "FXAA " + stepsFxaa + " STEPS / CONTACT " + contactText + " PCT", inkTeal, 2.0f, 0.9f);
            paintText(image, 26.0f, 656.0f, "SSR " + ssrText + " HITS CONF " + confText + " PCT", inkGold, 2.0f, 0.9f);
            paintText(image, 600.0f, 600.0f, "NO MSAA: OUTLINE IS A POST PASS", inkCream, 2.0f, 0.9f);
            paintText(image, 600.0f, 628.0f, "FXAA PLUS DERIVATIVE WIDTH", Vec3{0.72f, 0.70f, 0.66f}, 2.0f, 0.85f);
            paintText(image, 600.0f, 656.0f, "SSR ENV FALLBACK OFF SCREEN", Vec3{0.72f, 0.70f, 0.66f}, 2.0f, 0.85f);

            const std::string path = outDir + "/42_screen_space_effects.png";
            renderer::SoftwareRenderer::savePng(path, image);
            std::cout << "[SakuraEngine v0.10.5] Captured " << path << " -- FXAA changed " << fxaaChanged
                      << " px (hard steps " << stepsAliased << " -> " << stepsFxaa << ", ground truth " << stepsTruth
                      << "), contact shadow max occlusion " << (1.0f - aliased.minContact) << ", SSR "
                      << aliased.ssrHits << " hits (max confidence " << aliased.maxConfidence << ")" << std::endl;
            return 0;
        }

        if (std::strcmp(argv[i], "--capture-car-sky") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);
            using namespace sakura;
            using sakura::renderer::SoftParticle;

            // One shot, four truths: the sports car on the shrine stage, the same frame with the mist
            // as hard billboards, the same car at night under the moon, and the golden-hour pass.
            // Every pixel is SoftwareRenderer::renderFrame -- the car is the procedural mesh, the sky
            // is renderer::animeSkyRadiance, the mist is the second billboard pass.
            auto rig = anime::WickedAnimeRig::createShowcase();
            renderer::SoftwareRenderer sw;

            renderer::SportsCarSpec carSpec = renderer::makeSportsCarSpec();
            carSpec.origin = {1.85f, 0.0f, -0.35f};
            carSpec.yawDegrees = -22.0f;
            const renderer::SportsCarParts car = renderer::makeSportsCar(carSpec);
            std::vector<MeshData> worldMeshes{car.mesh};

            // Mist: tyre smoke off the rear wheels plus low steam along the stage floor. The positions
            // straddle the bodywork on purpose -- a particle that intersects the car is the only way to
            // show what the depth fade does.
            std::vector<SoftParticle> mist;
            const Vec3 rearLeft = car.wheelCentres[2];
            const Vec3 rearRight = car.wheelCentres[3];
            for (int i = 0; i < 16; ++i) {
                const float t = static_cast<float>(i) / 15.0f;
                const float side = (i % 2 == 0) ? -1.0f : 1.0f;
                const Vec3 base = (side < 0.0f ? rearLeft : rearRight);
                SoftParticle p{};
                p.position = base + Vec3{0.16f * side, 0.16f + t * 0.62f, -0.18f - t * 1.05f};
                p.size = 0.34f + 0.30f * t;
                p.colour = Vec3{0.95f, 0.93f, 0.96f};
                p.alpha = 0.38f * (1.0f - 0.40f * t);
                p.softRange = 0.55f;
                mist.push_back(p);
            }
            for (int i = 0; i < 10; ++i) {
                const float angle = 6.2831853f * static_cast<float>(i) / 10.0f;
                SoftParticle p{};
                p.position = Vec3{1.85f + std::cos(angle) * 1.15f, 0.14f + 0.05f * std::cos(angle * 2.0f),
                                  -0.35f + std::sin(angle) * 1.35f};
                p.size = 0.50f;
                p.colour = Vec3{0.88f, 0.90f, 0.99f};
                p.alpha = 0.22f;
                p.softRange = 0.75f;
                mist.push_back(p);
            }
            // Three large puffs sitting *on* the bodywork. This is the frame that shows the fade: with
            // a soft range they dissolve against the paint, without one they are discs pasted over it.
            const Vec3 bodyPuffs[2] = {
                {1.28f, 0.66f, 0.10f},
                {2.42f, 0.62f, -0.95f},
            };
            for (int i = 0; i < 2; ++i) {
                SoftParticle p{};
                p.position = bodyPuffs[i];
                p.size = 0.46f;
                p.colour = Vec3{1.0f, 0.98f, 1.0f};
                p.alpha = 0.34f;
                p.softRange = 0.55f;
                mist.push_back(p);
            }

            std::vector<SoftParticle> hardBillboards = mist;
            for (SoftParticle& p : hardBillboards) p.softRange = 0.0f; // the old behaviour: a hard cut

            // The night shot keeps only the tyre smoke: a ring of bright mist in front of the moon is a
            // good soft-particle demo and a bad sky demo, and that panel is about the sky.
            std::vector<SoftParticle> nightMist(mist.begin(), mist.begin() + 16);
            for (SoftParticle& p : nightMist) p.alpha *= 0.55f;

            const renderer::CameraSetup heroCamera{{5.90f, 0.86f, 4.30f}, {1.50f, 1.52f, -0.80f}, 44.0f};
            // The night panel is aimed along the moon's own azimuth, so the disc is guaranteed to be in
            // frame instead of being behind the camera (which is where an anti-solar moon always is).
            renderer::AnimeSkySettings nightSkyAim{};
            nightSkyAim.timeOfDayHours = 20.2f;
            const Vec3 moonAhead = renderer::animeSkyMoonDirection(nightSkyAim);
            const Vec3 moonFlat = normalize(Vec3{moonAhead.x, 0.0f, moonAhead.z});
            const renderer::CameraSetup nightCamera{
                Vec3{1.85f, 1.32f, -0.35f} - moonFlat * 4.8f,
                Vec3{1.85f, 1.55f, -0.35f},
                52.0f};

            renderer::AnimeSkySettings nightSettings = nightSkyAim;
            nightSettings.cloudCover = 0.22f;
            nightSettings.turbidity = 0.12f;
            nightSettings.starIntensity = 1.0f;
            nightSettings.moonPhase = 0.46f;
            nightSettings.exposure = 0.78f;

            renderer::AnimeSkySettings twilightSky{};
            twilightSky.timeOfDayHours = 17.70f;
            twilightSky.cloudCover = 0.42f;
            twilightSky.turbidity = 0.25f;
            renderer::AnimeSkySettings goldenSky{};
            goldenSky.timeOfDayHours = 18.12f;
            goldenSky.cloudCover = 0.48f;
            goldenSky.turbidity = 0.55f;

            const auto shoot = [&](int mood, const std::vector<SoftParticle>& particles, float seconds,
                                   const renderer::CameraSetup& camera, const renderer::AnimeSkySettings* overrideSky) {
                renderer::RenderFrameSettings shot{};
                shot.width = 640u;
                shot.height = 360u;
                shot.supersample2x = true;
                shot.elapsedSeconds = seconds;
                shot.skyMood = mood;
                shot.skyOverride = overrideSky;
                shot.camera = camera;
                shot.extraOpaqueWorldMeshes = &worldMeshes;
                shot.softParticles = &particles;
                shot.advancedAnime.sdfFaceShadowEnabled = true;
                return sw.renderFrame(rig, shot);
            };

            const renderer::ImageRGBA8 twilight = shoot(0, mist, 2.40f, heroCamera, &twilightSky);
            const renderer::ImageRGBA8 hard = shoot(0, hardBillboards, 2.40f, heroCamera, &twilightSky);
            const renderer::ImageRGBA8 night = shoot(2, nightMist, 2.40f, nightCamera, &nightSettings);
            const renderer::ImageRGBA8 golden = shoot(1, mist, 2.40f, heroCamera, &goldenSky);

            renderer::ImageRGBA8 image = renderer::SoftwareRenderer::composeQuadBreakdown(
                twilight, hard, night, golden,
                "MIST DEPTH FADE", "HARD BILLBOARDS", "MOON + STARS", "GOLDEN HOUR");

            // The numbers under the frames are the reference's own, not a claim.
            const renderer::AnimeSkySettings dusk{};
            const renderer::AnimeSkySettings nightSky{[] {
                renderer::AnimeSkySettings s{};
                s.timeOfDayHours = 22.5f;
                return s;
            }()};
            const Vec3 inkCream{0.97f, 0.93f, 0.88f};
            const Vec3 inkGold{0.96f, 0.73f, 0.23f};
            const Vec3 inkTeal{0.18f, 0.84f, 0.76f};
            const std::string carLine = "CAR " + std::to_string(car.mesh.indices.size() / 3u) + " TRIS / " +
                                        std::to_string(car.wheelTriangleCount) + " IN WHEELS";
            const std::string skyLine = "SUN ALT " + std::to_string(static_cast<int>(renderer::animeSkySunDirection(dusk).y * 100.0f)) +
                                        " PCT, MOON ALT " + std::to_string(static_cast<int>(renderer::animeSkyMoonDirection(nightSky).y * 100.0f)) + " PCT";
            const std::string mistLine = "MIST " + std::to_string(mist.size()) + " SPRITES, SOFT FADE 0.55 M";
            paintText(image, 22.0f, 660.0f, carLine, inkCream, 2.0f, 0.92f);
            paintText(image, 22.0f, 684.0f, skyLine, inkGold, 2.0f, 0.92f);
            paintText(image, 470.0f, 660.0f, mistLine, inkTeal, 2.0f, 0.92f);
            paintText(image, 470.0f, 684.0f, "ONE SKY MODEL, CPU + GLSL", inkCream, 2.0f, 0.9f);

            const std::string path = outDir + "/43_car_sky_softparticles.png";
            renderer::SoftwareRenderer::savePng(path, image);
            std::cout << "[SakuraEngine v0.10.6] Captured " << path << " -- car " << car.mesh.vertices.size()
                      << " verts / " << car.mesh.indices.size() / 3u << " tris (watertight), mist " << mist.size()
                      << " soft sprites, sun altitude " << renderer::animeSkySunDirection(dusk).y
                      << ", moon altitude " << renderer::animeSkyMoonDirection(nightSky).y
                      << ", night factor " << renderer::animeSkyPalette(nightSky).nightFactor << std::endl;
            return 0;
        }

        if (std::strcmp(argv[i], "--capture-atmosphere") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);
            using namespace sakura;
            using namespace sakura::renderer;

            // One shot, four truths about the volume: the cloud slab from below, the same slab seen
            // sunward (where the forward lobe is), caustics on the wet floor, and the car mirrored in
            // that floor. Every pixel is SoftwareRenderer::renderFrame -- the clouds are
            // renderer::marchCloudLayer, the caustics are renderer::causticAt, the mirror ray is
            // renderer::mirrorRayAboutPlane, the same three functions shift.frag/post.frag port.
            auto rig = anime::WickedAnimeRig::createShowcase();
            SoftwareRenderer sw;

            SportsCarSpec carSpec = makeSportsCarSpec();
            carSpec.origin = {0.55f, 0.0f, -0.75f};
            carSpec.yawDegrees = 24.0f;
            const SportsCarParts car = makeSportsCar(carSpec);
            std::vector<MeshData> worldMeshes{car.mesh};

            // The floor reflection is traced against the car through the same SAH BVH the editor uses.
            SceneBVH bvh;
            bvh.appendMesh(car.mesh, Mat4::identity(), Vec3{0.86f, 0.16f, 0.22f}, 9100u, Vec3{0.0f, 0.0f, 0.0f},
                           0.24f, 0.35f);
            bvh.buildSAH();

            CloudLayerSettings clouds{};
            clouds.coverage = 0.66f;
            clouds.baseAltitudeMeters = 780.0f;
            clouds.thicknessMeters = 820.0f;
            clouds.density = 0.055f;
            clouds.steps = 32;
            clouds.ambient = 0.46f;
            clouds.noiseScale = 0.0009f;   // puffs a kilometre across, so they read as cumulus
            clouds.detailScale = 0.0042f;
            clouds.windX = 0.06f;
            clouds.windZ = 0.02f;

            CausticsSettings caustics{};
            caustics.scale = 2.4f;
            caustics.contrast = 0.85f;

            AnimeSkySettings daySky{};
            daySky.timeOfDayHours = 14.4f;
            daySky.cloudCover = 0.34f;
            daySky.turbidity = 0.35f;
            daySky.starIntensity = 0.0f;

            AnimeSkySettings goldenSky{};
            goldenSky.timeOfDayHours = 18.08f;
            goldenSky.cloudCover = 0.42f;
            goldenSky.turbidity = 0.62f;

            // Look straight into the sun for the forward-scattering panel: an anti-solar camera would
            // show the back lobe and look like a hole in the sky.
            const Vec3 sunAhead = normalize(Vec3{animeSkySunDirection(goldenSky).x, 0.0f, animeSkySunDirection(goldenSky).z});
            const CameraSetup sunwardCamera{Vec3{0.55f, 1.05f, -0.75f} + sunAhead * 5.4f + Vec3{0.0f, 0.55f, 0.0f},
                                            Vec3{0.55f, 4.90f, -0.75f}, 64.0f};

            const CameraSetup cloudCamera{{5.50f, 1.05f, 5.10f}, {1.30f, 4.60f, -1.30f}, 62.0f};
            // Down at the wet floor: the caustic filaments have to be readable, so the camera is high
            // and steep rather than grazing.
            const CameraSetup causticCamera{{0.30f, 3.10f, 3.30f}, {0.30f, 0.0f, -0.60f}, 52.0f};
            // Low across the floor for the mirror: the car's reflection needs the plane to be seen almost
            // edge-on, the way a wet street reads at night.
            const CameraSetup mirrorCamera{{4.60f, 0.95f, 4.40f}, {0.25f, 0.45f, -0.45f}, 50.0f};

            const auto shoot = [&](const CameraSetup& camera, const AnimeSkySettings& skyIn, int mood,
                                   const CloudLayerSettings* layer, const CausticsSettings* caus, bool planar,
                                   float seconds) {
                // A cloud deck lit from a sun the sky disagrees with is the one thing that always reads as
                // fake, so the layer takes the palette's own sun.
                CloudLayerSettings lit = clouds;
                const AnimeSkyPalette palette = animeSkyPalette(skyIn);
                lit.sunDirection = animeSkySunDirection(skyIn);
                lit.sunColour = palette.keyColour * (0.55f + 0.45f * (1.0f - palette.nightFactor));
                lit.skyColour = mix(palette.zenith, palette.horizon, 0.45f) * 1.15f;
                const CloudLayerSettings* layerSettings = (layer != nullptr) ? &lit : nullptr;
                RenderFrameSettings shot{};
                shot.width = 640u;
                shot.height = 360u;
                shot.supersample2x = true;
                shot.elapsedSeconds = seconds;
                shot.skyMood = mood;
                shot.skyOverride = &skyIn;
                shot.camera = camera;
                shot.extraOpaqueWorldMeshes = &worldMeshes;
                shot.advancedAnime.sdfFaceShadowEnabled = true;
                shot.advancedAnime.kuwaharaBackground = false;
                shot.cloudLayer = layerSettings;
                shot.caustics = caus;
                shot.planarReflection = planar;
                shot.hybridRayBvh = &bvh;
                shot.enableHybridRayTracing = planar;
                shot.reflectionRoughness = 0.03f;
                return sw.renderFrame(rig, shot);
            };

            const ImageRGBA8 cloudDay = shoot(cloudCamera, daySky, 0, &clouds, nullptr, false, 2.40f);
            const ImageRGBA8 cloudSunward = shoot(sunwardCamera, goldenSky, 1, &clouds, nullptr, false, 5.10f);
            const ImageRGBA8 causticFloor = shoot(causticCamera, daySky, 1, &clouds, &caustics, false, 3.30f);
            const ImageRGBA8 mirrorFloor = shoot(mirrorCamera, daySky, 1, &clouds, &caustics, true, 3.30f);

            ImageRGBA8 image = SoftwareRenderer::composeQuadBreakdown(
                cloudDay, cloudSunward, causticFloor, mirrorFloor,
                "CLOUD SLAB FROM BELOW", "SUNWARD: FORWARD LOBE", "CAUSTICS ON THE WET FLOOR", "PLANAR MIRROR OF THE CAR");

            const Vec3 inkCream{0.97f, 0.93f, 0.88f};
            const Vec3 inkGold{0.96f, 0.73f, 0.23f};
            const Vec3 inkTeal{0.18f, 0.84f, 0.76f};
            const Vec3 inkLav{0.66f, 0.62f, 0.96f};

            // The numbers are the reference's own, measured on the same frame the panels were drawn from.
            float minTransmittance = 1.0f;
            float meanTransmittance = 0.0f;
            constexpr int kFan = 48;
            for (int k = 0; k < kFan; ++k) {
                const float azimuth = 6.2831853f * static_cast<float>(k) / static_cast<float>(kFan);
                const Vec3 dir = normalize(Vec3{std::cos(azimuth) * 0.6f, 1.0f, std::sin(azimuth) * 0.6f});
                const CloudMarchResult m = marchCloudLayer(Vec3{0.0f, 1.7f, 0.0f}, dir, clouds, 2.40f);
                minTransmittance = std::min(minTransmittance, m.transmittance);
                meanTransmittance += m.transmittance / static_cast<float>(kFan);
            }
            double causticSum = 0.0;
            float causticMax = 0.0f;
            for (int y = 0; y < 32; ++y) {
                for (int x = 0; x < 32; ++x) {
                    const float v = causticAt(Vec2{static_cast<float>(x) * 0.19f, static_cast<float>(y) * 0.19f}, 3.30f,
                                              0.25f, caustics);
                    causticSum += static_cast<double>(v);
                    causticMax = std::max(causticMax, v);
                }
            }
            const float causticMean = static_cast<float>(causticSum / 1024.0);

            const std::string cloudLine = "COVER " + std::to_string(static_cast<int>(clouds.coverage * 100.0f)) +
                                          " PCT, SKY T " +
                                          std::to_string(static_cast<int>(meanTransmittance * 100.0f)) + " PCT";
            const std::string slabLine = "SLAB " + std::to_string(static_cast<int>(clouds.baseAltitudeMeters)) + "-" +
                                         std::to_string(static_cast<int>(clouds.baseAltitudeMeters + clouds.thicknessMeters)) +
                                         " M, " + std::to_string(clouds.steps) + " STEPS, 3-TAP SUN";
            const std::string causticLine = "CAUSTICS MEAN " + std::to_string(static_cast<int>(causticMean * 100.0f)) +
                                            " PCT, PEAK " + std::to_string(static_cast<int>(causticMax * 100.0f)) + " PCT";
            const std::string mirrorLine = "MIRROR y = 2h - y, " + std::to_string(bvh.triangleCount()) + " TRIS";
            paintText(image, 22.0f, 658.0f, cloudLine, inkCream, 2.0f, 0.92f);
            paintText(image, 22.0f, 684.0f, slabLine, inkGold, 2.0f, 0.9f);
            paintText(image, 668.0f, 658.0f, causticLine, inkTeal, 2.0f, 0.9f);
            paintText(image, 668.0f, 684.0f, mirrorLine, inkLav, 2.0f, 0.9f);

            const std::string path = outDir + "/44_volumetrics_caustics_reflections.png";
            SoftwareRenderer::savePng(path, image);
            std::cout << "[SakuraEngine v0.10.7] Captured " << path << " -- cloud transmittance mean "
                      << meanTransmittance << " min " << minTransmittance << ", caustics mean " << causticMean
                      << " peak " << causticMax << ", mirror traced against " << bvh.triangleCount() << " tris"
                      << std::endl;
            return 0;
        }

        if (std::strcmp(argv[i], "--capture-pbr") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);

            // The content layer, rendered: procedural material surfaces + one environment map serving
            // reflections and IBL, with 2x2 supersampling so the result is not judged through aliasing.
            using namespace sakura;
            using namespace sakura::renderer;
            constexpr std::uint32_t W = 1280u;
            constexpr std::uint32_t H = 720u;

            PostCamera cam{};
            cam.position = {0.0f, 1.45f, -3.9f};
            cam.forward = normalize(Vec3{0.0f, -0.085f, 1.0f});
            cam.right = normalize(cross(cam.forward, Vec3{0.0f, 1.0f, 0.0f}));
            cam.up = cross(cam.right, cam.forward);
            cam.tanHalfFovY = std::tan(0.3927f); // 22.5 degrees
            cam.aspect = static_cast<float>(W) / static_cast<float>(H);

            const Vec3 skyTop{0.075f, 0.11f, 0.28f};
            const Vec3 skyHorizon{0.82f, 0.46f, 0.57f};
            const Vec3 skyGround{0.085f, 0.11f, 0.19f};
            const Vec3 keyDir = normalize(Vec3{-4.8f, 7.0f, 5.5f} - Vec3{0.0f, 1.0f, 0.0f});
            const Vec3 keyColor = Vec3{1.0f, 0.82f, 0.68f} * 1.22f;

            const EnvironmentMap envRadiance = makeSkyRadiance(256u, 128u, skyTop, skyHorizon, skyGround, keyDir,
                                                               Vec3{1.0f, 0.82f, 0.68f}, 8u, 4.0f, 600.0f);
            const EnvironmentMap small = makeSkyRadiance(48u, 24u, skyTop, skyHorizon, skyGround, keyDir,
                                                         Vec3{1.0f, 0.82f, 0.68f}, 1u, 4.0f, 600.0f);
            EnvironmentMap envIrradiance{};
            envIrradiance.width = 32u;
            envIrradiance.height = 16u;
            envIrradiance.levels.push_back({32u, 16u, encodeEquirectRgba8(irradianceEquirect(small, 32u, 16u))});
            const float maxEnvLod = static_cast<float>(envRadiance.mipCount() - 1u);

            struct Hero {
                Vec3 centre;
                float radius;
                Vec3 tint;
                float roughnessBias;
                SurfaceSet surface;
            };
            std::vector<Hero> heroes;
            const Vec3 tints[] = {{0.94f, 0.60f, 0.50f}, {0.90f, 0.92f, 0.96f}, {0.93f, 0.72f, 0.20f},
                                  {0.12f, 0.60f, 0.58f}, {0.72f, 0.22f, 0.34f}};
            const float radii[] = {0.70f, 0.56f, 0.64f, 0.60f, 0.53f};
            const float biases[] = {0.02f, 0.20f, -0.06f, 0.28f, 0.10f};
            for (int k = 0; k < 5; ++k) {
                Hero hero{};
                const float t = static_cast<float>(k) - 2.0f;
                hero.centre = {t * 1.42f, radii[k], 5.2f + std::abs(t) * 0.40f};
                hero.radius = radii[k];
                hero.tint = tints[k];
                hero.roughnessBias = biases[k];
                hero.surface = makeSurfaceSet(128u, static_cast<std::uint32_t>(k) * 7919u + 13u, 6.0f, 0.35f);
                heroes.push_back(std::move(hero));
            }
            const SurfaceSet floorSurface = makeSurfaceSet(192u, 4242u, 9.0f, 0.22f);
            const Vec3 floorAlbedo{0.055f, 0.062f, 0.078f};

            struct HitResult {
                Vec3 radiance{};
                float roughness = 0.0f;
                bool floor = false;
                bool mirror = false;
            };

            const auto trace = [&](Vec3 dir) {
                HitResult result{};
                float bestT = 1.0e30f;
                int heroIndex = -1;
                if (dir.y < -1.0e-4f) {
                    const float t = (0.0f - cam.position.y) / dir.y;
                    if (t > 0.0f) bestT = t;
                }
                for (std::size_t k = 0; k < heroes.size(); ++k) {
                    const Vec3 oc = cam.position - heroes[k].centre;
                    const float b = dot(oc, dir);
                    const float c = dot(oc, oc) - heroes[k].radius * heroes[k].radius;
                    const float discriminant = b * b - c;
                    if (discriminant <= 0.0f) continue;
                    const float t = -b - std::sqrt(discriminant);
                    if (t <= 0.0f || t >= bestT) continue;
                    bestT = t;
                    heroIndex = static_cast<int>(k);
                }

                if (bestT > 1.0e29f) {
                    result.radiance = sampleEquirect(envRadiance, dir, 0.0f);
                    return result;
                }

                const Vec3 p = cam.position + dir * bestT;
                const Vec3 V = -dir;
                Vec3 normal{0.0f, 1.0f, 0.0f};
                Vec3 tint{1.0f, 1.0f, 1.0f};
                const SurfaceSet* surface = &floorSurface;
                float roughnessBias = 0.0f;
                const bool isFloor = (heroIndex < 0);
                result.floor = isFloor;

                if (!isFloor) {
                    const Hero& hero = heroes[static_cast<std::size_t>(heroIndex)];
                    normal = normalize(p - hero.centre);
                    tint = hero.tint;
                    surface = &hero.surface;
                    roughnessBias = hero.roughnessBias;
                }

                float u = 0.0f;
                float v = 0.0f;
                if (isFloor) {
                    u = p.x * 0.12f;
                    v = p.z * 0.12f;
                } else {
                    u = 0.5f + std::atan2(normal.x, normal.z) / 6.2831853f;
                    v = 0.5f - std::asin(std::clamp(normal.y, -1.0f, 1.0f)) / 3.14159265f;
                    u *= 2.2f;
                    v *= 2.2f;
                }

                const Vec3 detail = sampleSurface(*surface, surface->albedo, u, v);
                const Vec3 normalSample =
                    sampleSurface(*surface, surface->normal, u, v) * 2.0f - Vec3{1.0f, 1.0f, 1.0f};
                const Vec3 roughAoSample = sampleSurface(*surface, surface->roughnessAo, u, v);

                // A studio floor is polished: only a whisper of normal detail, low roughness. The
                // material maps do their real work on the heroes.
                const float normalStrength = isFloor ? 0.0f : 0.45f;
                const float roughness = isFloor
                    ? std::clamp(0.09f + roughAoSample.x * 0.12f, 0.06f, 0.32f)
                    : std::clamp(roughAoSample.x * 0.55f + roughnessBias + 0.08f, 0.04f, 1.0f);
                const float ao = roughAoSample.y;
                result.roughness = roughness;

                const Vec3 up = std::abs(normal.y) > 0.95f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f};
                const Vec3 tangent = normalize(cross(up, normal));
                const Vec3 bitangent = cross(normal, tangent);
                const Vec3 N = normalize(normal + (tangent * normalSample.x + bitangent * normalSample.y) * normalStrength);

                const Vec3 albedo = isFloor
                    ? Vec3{floorAlbedo.x, floorAlbedo.y, floorAlbedo.z} * (0.72f + 0.60f * detail.x)
                    : Vec3{tint.x * detail.x, tint.y * detail.y, tint.z * detail.z};

                const float NdotV = std::max(dot(N, V), 1.0e-3f);
                const Vec3 R = reflect(-V, N);
                const Vec3 envDiffuse = sampleEquirect(envIrradiance, N, 0.0f);
                const Vec3 envSpecular = sampleEquirect(envRadiance, R, roughness * maxEnvLod);
                const Vec3 f0 = Vec3{0.05f, 0.05f, 0.05f} + albedo * (isFloor ? 0.16f : 0.10f);
                const Vec3 fresnel = fresnelSchlick(NdotV, f0);

                Vec3 radiance = albedo * envDiffuse * ao;
                const float NdotL = std::max(dot(N, keyDir), 0.0f);
                const Vec3 halfVector = normalize(keyDir + V);
                const float NdotH = std::max(dot(N, halfVector), 0.0f);
                const float spec = ggxSpecular(NdotL, NdotV, roughness) * NdotH * 0.5f;
                radiance = radiance + albedo * keyColor * (NdotL * 0.55f);
                radiance = radiance + keyColor * (fresnel * (spec * NdotL));
                radiance = radiance + envSpecular * (fresnel * (1.0f - roughness * 0.55f) * (isFloor ? 1.6f : 1.0f));

                if (isFloor) {
                    // Contact darkening from the heroes, then their mirror image traced along R.
                    float contact = 1.0f;
                    for (const Hero& hero : heroes) {
                        const Vec3 toCentre = hero.centre - p;
                        const float distance = std::max(length(toCentre), 1.0e-4f);
                        const float horizon = std::sqrt(std::max(0.0f, 1.0f - (hero.radius * hero.radius) /
                                                                            (distance * distance)));
                        const float coverage = std::clamp((horizon - toCentre.y / distance * 0.5f) * 0.7f, 0.0f, 1.0f);
                        contact *= 1.0f - coverage * 0.60f;
                    }
                    radiance = radiance * contact;

                    float nearest = 1.0e30f;
                    int hitHero = -1;
                    const Vec3 mirrorDir = reflect(dir, N);
                    for (std::size_t k = 0; k < heroes.size(); ++k) {
                        const Vec3 oc = p - heroes[k].centre;
                        const float b = dot(oc, mirrorDir);
                        const float c = dot(oc, oc) - heroes[k].radius * heroes[k].radius;
                        const float discriminant = b * b - c;
                        if (discriminant <= 0.0f) continue;
                        const float tHit = -b - std::sqrt(discriminant);
                        if (tHit <= 0.0f || tHit >= nearest) continue;
                        nearest = tHit;
                        hitHero = static_cast<int>(k);
                    }
                    if (hitHero >= 0) {
                        const Hero& hero = heroes[static_cast<std::size_t>(hitHero)];
                        const Vec3 hitPoint = p + mirrorDir * nearest;
                        const Vec3 hitNormal = normalize(hitPoint - hero.centre);
                        const Vec3 reflectionEnv = sampleEquirect(envRadiance, hitNormal, 2.0f);
                        const Vec3 reflected = hero.tint * (reflectionEnv + keyColor * std::max(dot(hitNormal, keyDir), 0.0f) * 0.30f);
                        radiance = mix(radiance, reflected, (1.0f - roughness * 2.2f) * 0.62f);
                        result.mirror = true;
                    }
                }
                // Aerial perspective: blend the hit into the same radiance map the sky uses, so the
                // floor meets the horizon instead of ending in a hard line.
                const float fogFactor = 1.0f - std::exp(-std::max(bestT - 5.0f, 0.0f) * 0.018f);
                if (fogFactor > 0.001f) {
                    radiance = mix(radiance, sampleEquirect(envRadiance, dir, 2.5f), fogFactor * 0.92f);
                }
                result.radiance = radiance;
                return result;
            };

            ImageRGBA8 image{};
            image.width = W;
            image.height = H;
            image.pixels.assign(static_cast<std::size_t>(W) * H * 4u, 255u);

            double mirrorPixels = 0.0;
            double heroPixels = 0.0;
            double roughnessSum = 0.0;
            double maxLuma = 0.0;

            for (std::uint32_t y = 0; y < H; ++y) {
                for (std::uint32_t x = 0; x < W; ++x) {
                    Vec3 accum{};
                    for (int sy = 0; sy < 2; ++sy) {
                        for (int sx = 0; sx < 2; ++sx) {
                            const float px = static_cast<float>(x) + 0.25f + 0.5f * static_cast<float>(sx);
                            const float py = static_cast<float>(y) + 0.25f + 0.5f * static_cast<float>(sy);
                            const float ndcX = (2.0f * px / static_cast<float>(W) - 1.0f) * cam.tanHalfFovY * cam.aspect;
                            const float ndcY = (1.0f - 2.0f * py / static_cast<float>(H)) * cam.tanHalfFovY;
                            const Vec3 dir = normalize(cam.right * ndcX + cam.up * ndcY + cam.forward);
                            const HitResult hit = trace(dir);
                            accum = accum + hit.radiance;
                            if (sx == 0 && sy == 0) {
                                if (!hit.floor) ++heroPixels;
                                if (hit.mirror) ++mirrorPixels;
                                roughnessSum += hit.roughness;
                            }
                        }
                    }
                    const Vec3 radiance = accum * 0.25f;

                    const auto tonemap = [](float value) {
                        const float v = std::max(0.0f, value) * 0.9f;
                        const float mapped = (v * (2.51f * v + 0.03f)) / (v * (2.43f * v + 0.59f) + 0.14f);
                        return static_cast<std::uint8_t>(std::clamp(std::pow(mapped, 1.0f / 2.2f), 0.0f, 1.0f) * 255.0f + 0.5f);
                    };
                    maxLuma = std::max<double>(maxLuma, radiance.x + radiance.y + radiance.z);
                    const std::size_t index = (static_cast<std::size_t>(y) * W + x) * 4u;
                    image.pixels[index + 0u] = tonemap(radiance.x);
                    image.pixels[index + 1u] = tonemap(radiance.y);
                    image.pixels[index + 2u] = tonemap(radiance.z);
                    image.pixels[index + 3u] = 255u;
                }
            }

            const double sampledPixels = static_cast<double>(W) * H;
            const std::string path = outDir + "/40_pbr_materials_ibl.png";
            SoftwareRenderer::savePng(path, image);
            std::cout << "[SakuraEngine v0.10.3] Captured " << path << " -- " << heroes.size()
                      << " materials x procedural albedo/normal/roughnessAO, env " << envRadiance.width << "x"
                      << envRadiance.height << " x" << envRadiance.mipCount() << " levels ("
                      << envRadiance.totalBytes() << " B), 2x2 SSAA, mean roughness "
                      << (roughnessSum / sampledPixels) << ", hero coverage " << (heroPixels / sampledPixels)
                      << ", floor mirror " << (mirrorPixels / sampledPixels) << ", peak luma " << maxLuma << '\n';
            return 0;
        }

        if (std::strcmp(argv[i], "--capture-postfx") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);

            // Real render through the v0.10.1 parity stack: analytic ray-cast scene feeding the
            // same GTAO / bokeh DOF / volumetric fog / water / TAA code the unit tests cover.
            using namespace sakura;
            using namespace sakura::renderer;
            constexpr std::uint32_t W = 1280u;
            constexpr std::uint32_t H = 720u;

            PostCamera cam{};
            cam.position = {0.0f, 1.85f, -2.4f};
            cam.forward = normalize(Vec3{0.0f, -0.07f, 1.0f});
            cam.right = normalize(cross(cam.forward, Vec3{0.0f, 1.0f, 0.0f}));
            cam.up = cross(cam.right, cam.forward);
            cam.tanHalfFovY = std::tan(0.3840f); // 22 degrees
            cam.aspect = static_cast<float>(W) / static_cast<float>(H);

            struct HeroSphere {
                Vec3 centre;
                float radius;
                Vec3 albedo;
            };
            const HeroSphere spheres[] = {
                {{-2.35f, 1.05f, 5.2f}, 1.05f, {0.88f, 0.16f, 0.24f}},
                {{0.65f, 1.50f, 7.9f}, 1.50f, {0.96f, 0.74f, 0.26f}},
                {{3.40f, 0.85f, 4.3f}, 0.85f, {0.16f, 0.72f, 0.66f}},
                {{-0.90f, 0.55f, 11.6f}, 0.55f, {0.72f, 0.76f, 0.90f}},
            };
            const Vec3 sunDir = normalize(Vec3{-0.35f, 0.62f, -0.70f});
            DecalInstance decal{};
            decal.center = {0.95f, 0.012f, 3.3f};
            decal.halfExtent = {1.5f, 0.05f, 1.5f};
            decal.yawRadians = 0.35f;

            const std::vector<GerstnerWave> waves{
                {{1.0f, 0.0f}, 0.10f, 6.0f, 0.35f, 1.1f},
                {{0.0f, 1.0f}, 0.07f, 3.8f, 0.30f, 1.5f},
                {{0.7071f, 0.7071f}, 0.04f, 2.2f, 0.25f, 2.0f},
            };
            const WaterSettings water{};
            const Vec3 skyZenith{0.035f, 0.045f, 0.085f};
            const Vec3 skyHorizon{0.16f, 0.14f, 0.19f};

            GtaoSettings aoSettings{};
            aoSettings.radiusMeters = 1.1f;
            aoSettings.slices = 5;
            aoSettings.steps = 4;
            DofSettings dof{};
            dof.focusDistance = 10.5f;
            dof.focusRange = 3.5f;
            dof.maxCocPixels = 7.0f;
            dof.imageHeightPixels = static_cast<float>(H);
            FogSettings fog{};
            fog.density = 0.014f;
            fog.inscatter = {0.15f, 0.16f, 0.21f};

            std::vector<float> occlusion;
            double aoSum = 0.0;
            double aoMin = 1.0;
            std::uint32_t aoPixels = 0u;
            std::vector<Vec3> worldPositions(static_cast<std::size_t>(W) * H);
            ColorFrame resolved(W, H);
            TaaHistory history{};
            TaaSettings taa{};
            taa.historyBlend = 0.22f;
            const std::vector<Vec2> noVelocity(static_cast<std::size_t>(W) * H, Vec2{0.0f, 0.0f});

            for (std::uint32_t frame = 0; frame < 4u; ++frame) {
                const Vec2 jitter = haltonJitter(frame, 4u);
                ColorFrame colour(W, H);
                DepthNormalFrame depth{};
                depth.width = W;
                depth.height = H;
                depth.linearDepth.assign(static_cast<std::size_t>(W) * H, 0.0f);
                depth.normal.assign(depth.linearDepth.size(), Vec3{0.0f, 0.0f, -1.0f});
                const float time = 0.9f;

                for (std::uint32_t y = 0; y < H; ++y) {
                    for (std::uint32_t x = 0; x < W; ++x) {
                        const std::size_t index = static_cast<std::size_t>(y) * W + x;
                        const float ndcX = (2.0f * (static_cast<float>(x) + 0.5f + jitter.x) / static_cast<float>(W) - 1.0f) *
                                           cam.tanHalfFovY * cam.aspect;
                        const float ndcY = (1.0f - 2.0f * (static_cast<float>(y) + 0.5f + jitter.y) /
                                                       static_cast<float>(H)) *
                                           cam.tanHalfFovY;
                        const Vec3 dir = normalize(cam.right * ndcX + cam.up * ndcY + cam.forward);

                        float bestT = 1.0e30f;
                        Vec3 normal{0.0f, 1.0f, 0.0f};
                        Vec3 albedo{};
                        bool hit = false;
                        bool isWater = false;

                        // Ground plane, then the water strip behind z = 12.
                        if (dir.y < -1.0e-4f) {
                            const float t = (0.0f - cam.position.y) / dir.y;
                            if (t > 0.0f && t < bestT) {
                                const Vec3 p = cam.position + dir * t;
                                if (p.z > 12.0f) {
                                    isWater = true;
                                    bestT = t;
                                    hit = true;
                                    normal = waterNormal(waves, Vec2{p.x, p.z}, time);
                                } else {
                                    bestT = t;
                                    hit = true;
                                    const float checker = (std::sin(p.x * 2.1f) * std::sin(p.z * 2.1f) > 0.0f) ? 0.17f : 0.10f;
                                    albedo = {checker * 0.85f, checker * 0.95f, checker * 1.35f};
                                    Vec2 uv{};
                                    if (projectIntoDecal(decal, p, uv)) {
                                        const float radial = 1.0f - std::min(1.0f, sakura::length(Vec2{uv.x - 0.5f, uv.y - 0.5f}) * 2.0f);
                                        const float mask = radial * radial;
                                        albedo = {albedo.x * (1.0f - mask) + 0.82f * mask,
                                                  albedo.y * (1.0f - mask) + 0.11f * mask,
                                                  albedo.z * (1.0f - mask) + 0.18f * mask};
                                    }
                                }
                            }
                        }
                        // Hero spheres.
                        for (const HeroSphere& sphere : spheres) {
                            const Vec3 oc = cam.position - sphere.centre;
                            const float b = dot(oc, dir);
                            const float c = dot(oc, oc) - sphere.radius * sphere.radius;
                            const float discriminant = b * b - c;
                            if (discriminant <= 0.0f) continue;
                            const float t = -b - std::sqrt(discriminant);
                            if (t <= 0.0f || t >= bestT) continue;
                            bestT = t;
                            hit = true;
                            isWater = false;
                            const Vec3 p = cam.position + dir * t;
                            normal = normalize(p - sphere.centre);
                            albedo = sphere.albedo;
                        }

                        Vec3 radiance{};
                        if (!hit) {
                            const float up = std::clamp(dir.y * 3.0f + 0.25f, 0.0f, 1.0f);
                            radiance = mix(skyHorizon, skyZenith, up);
                            worldPositions[index] = cam.position + dir * 180.0f;
                        } else {
                            const Vec3 p = cam.position + dir * bestT;
                            worldPositions[index] = p;
                            const float viewDepth = dot(p - cam.position, cam.forward);
                            depth.linearDepth[index] = viewDepth;
                            // View-space normal with the camera-facing (+toward viewer) convention.
                            depth.normal[index] = {dot(normal, cam.right), dot(normal, cam.up), dot(normal, cam.forward)};
                            if (isWater) {
                                radiance = shadeWater(-dir, normal, mix(skyHorizon, skyZenith, 0.35f) * 1.6f, water);
                                const float foam = waterFoam(waves, Vec2{p.x, p.z}, time);
                                radiance = radiance + water.foamColor * (foam * 0.35f);
                            } else {
                                const float ndotl = std::max(0.0f, dot(normal, sunDir));
                                const float rim = std::pow(1.0f - std::max(0.0f, dot(normal, -dir)), 3.0f);
                                radiance = albedo * (0.20f + 0.85f * ndotl) + Vec3{0.9f, 0.45f, 0.35f} * (rim * 0.18f);
                                const float specular = std::pow(std::max(0.0f, dot(normal, normalize(sunDir - dir))), 48.0f);
                                radiance = radiance + Vec3{1.0f, 0.86f, 0.62f} * (specular * 0.5f);
                            }
                        }
                        colour.pixels[index] = radiance;
                    }
                }

                if (frame == 0u) {
                    occlusion = gtaoOcclusion(depth, cam, aoSettings);
                    for (std::size_t p = 0; p < occlusion.size(); ++p) {
                        if (depth.linearDepth[p] <= 0.0f) continue;
                        aoSum += occlusion[p];
                        aoMin = std::min(aoMin, static_cast<double>(occlusion[p]));
                        ++aoPixels;
                    }
                }
                applyOcclusion(colour, occlusion);
                colour = bokehDof(colour, depth.linearDepth, dof, 16);
                for (std::size_t p = 0; p < colour.pixels.size(); ++p) {
                    colour.pixels[p] = applyFog(colour.pixels[p], worldPositions[p], cam, sunDir, fog);
                }
                resolved = taaResolve(colour, depth, noVelocity, history, taa);
            }

            ImageRGBA8 image{};
            image.width = W;
            image.height = H;
            image.pixels.assign(static_cast<std::size_t>(W) * H * 4u, 255u);
            for (std::size_t p = 0; p < resolved.pixels.size(); ++p) {
                const Vec3& hdr = resolved.pixels[p];
                // Filmic ACES fit, then sRGB.
                const auto tonemap = [](float v) {
                    const float x = std::max(0.0f, v) * 0.9f;
                    const float mapped = (x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f);
                    return static_cast<std::uint8_t>(std::clamp(std::pow(mapped, 1.0f / 2.2f), 0.0f, 1.0f) * 255.0f + 0.5f);
                };
                image.pixels[p * 4u + 0u] = tonemap(hdr.x);
                image.pixels[p * 4u + 1u] = tonemap(hdr.y);
                image.pixels[p * 4u + 2u] = tonemap(hdr.z);
                image.pixels[p * 4u + 3u] = 255u;
            }
            const std::string path = outDir + "/38_postfx_parity_stack.png";
            sakura::renderer::SoftwareRenderer::savePng(path, image);

            const float meanAo = aoPixels == 0u ? 1.0f : static_cast<float>(aoSum / static_cast<double>(aoPixels));
            std::cout << "[SakuraEngine v0.10.3] Captured " << path
                      << " -- GTAO mean " << meanAo << " / min " << aoMin
                      << " | DOF CoC@" << 20.0f << "m " << circleOfConfusion(20.0f, dof) << " px"
                      << " | fog tau@30m " << fogOpticalDepth(cam.position, cam.position + cam.forward * 30.0f, fog)
                      << " | water h " << waterHeight(waves, {2.0f, 14.0f}, 0.9f) << " m"
                      << " | TAA " << history.frameIndex << " frames\n";

            // The lightmap half of the same pass: bake the stage plane with the renderer's light rig,
            // encode exactly as the upload path does, and write the atlas out so the bake is visible.
            {
                using namespace sakura::renderer;
                const LightmapGrid grid = makeLightmapGrid(Vec3{-8.0f, 0.03f, -8.0f}, Vec3{1.0f, 0.0f, 0.0f},
                    Vec3{0.0f, 0.0f, 1.0f}, 16.0f, 16.0f, Vec3{0.0f, 1.0f, 0.0f}, 32u, 32u);
                BakeSettings bake{};
                bake.hemisphereSamples = 32;
                bake.ambient = 0.0f;
                const std::vector<Vec3> irradiance = bakeLightmapIrradiance(
                    grid.positions, grid.normals, stageBakeLights(), stageBakeOccluders(), bake);
                const std::vector<std::uint8_t> rgba = encodeLightmapRgba8(irradiance, {});
                float peak = 0.0f;
                double mean = 0.0;
                for (const Vec3& texel : irradiance) {
                    peak = std::max({peak, texel.x, texel.y, texel.z});
                    mean += texel.x + texel.y + texel.z;
                }
                mean = irradiance.empty() ? 0.0 : mean / (3.0 * static_cast<double>(irradiance.size()));

                ImageRGBA8 lightmap{};
                lightmap.width = 256u;
                lightmap.height = 256u;
                lightmap.pixels.assign(static_cast<std::size_t>(lightmap.width) * lightmap.height * 4u, 255u);
                for (std::uint32_t y = 0; y < lightmap.height; ++y) {
                    for (std::uint32_t x = 0; x < lightmap.width; ++x) {
                        const std::size_t src = static_cast<std::size_t>(y * 32u / 256u) * 32u + (x * 32u / 256u);
                        const std::size_t dst = static_cast<std::size_t>(y) * lightmap.width + x;
                        for (int c = 0; c < 3; ++c) lightmap.pixels[dst * 4u + c] = rgba[src * 4u + c];
                        lightmap.pixels[dst * 4u + 3u] = 255u;
                    }
                }
                const std::string lightmapPath = outDir + "/39_lightmap_bake.png";
                sakura::renderer::SoftwareRenderer::savePng(lightmapPath, lightmap);
                std::cout << "[SakuraEngine v0.10.3] Captured " << lightmapPath << " -- bake 32x32 texels, peak "
                          << peak << " mean " << mean << " linear irradiance, " << rgba.size()
                          << " B RGBA8 (sRGB, coverage in alpha)\n";
            }
            return 0;
        }

        if (std::strcmp(argv[i], "--capture-v08") == 0 && i + 1 < argc) {
            const std::string outDir = argv[i + 1];
            std::filesystem::create_directories(outDir);

            // 1. Capture 21_walnut_minimal_studio_v08.png (Clutter-Free Unity x Godot-Minimal Studio + Orange Selection Outline + Sun Flare + Sprite VFX + Phosphor Assets)
            {
                Walnut::ApplicationSpecification spec;
                spec.Name = "Sakura Studio v0.8.0";
                spec.Width = 1920u;
                spec.Height = 1080u;
                Walnut::Application app(spec);
                auto layer = std::make_shared<sakura::editor::SakuraEditorLayer>(
                    sakura::editor::EditorWorkspaceLayout::MainSceneStudio);
                app.PushLayer(layer);
                app.SetMenubarCallback([layer]() { layer->RenderMainMenuBar(); });

                for (int f = 0; f < 24; ++f) {
                    app.StepOneFrame(1.0f / 60.0f);
                }
                layer->RefreshViewportRender();
                app.StepOneFrame(1.0f / 60.0f);
                const std::string shot21 = outDir + "/21_walnut_minimal_studio_v08.png";
                app.SaveFramebufferPNG(shot21);
                std::cout << "[SakuraEngine v0.8.0] Captured " << shot21 << " (1920x1080 Clutter-Free Studio)\n";

                // 2. Capture 22_urp_shadergraph_scifi_and_timeline.png (Unity URP ShaderGraph + Blackboard + Focused 3D Shader Sphere + Multi-Track Timeline)
                layer->SetWorkspaceLayout(sakura::editor::EditorWorkspaceLayout::ShaderGraphAndSequencer);
                layer->SelectEntity(layer->shaderOrbEntity());
                layer->FocusCameraOnEntity(layer->shaderOrbEntity());
                for (int f = 0; f < 8; ++f) {
                    app.StepOneFrame(1.0f / 60.0f);
                }
                layer->RefreshShaderPreview();
                layer->RefreshViewportRender();
                app.StepOneFrame(1.0f / 60.0f);
                const std::string shot22 = outDir + "/22_urp_shadergraph_scifi_and_timeline.png";
                app.SaveFramebufferPNG(shot22);
                std::cout << "[SakuraEngine v0.8.0] Captured " << shot22 << " (1920x1080 URP ShaderGraph & Timeline)\n";
            }

            // 3. Capture 23_aaa_sprite_vfx_sunflare_and_gta_npcs.png (1920x1080 2x2-SSAA AAA Sprite VFX + Optical Sun Flare + Sci-Fi Material Orb + GTA-AI NPCs)
            {
                auto rig = sakura::anime::WickedAnimeRig::createShowcase();
                rig.config.drawDebugGizmos = false;
                rig.swordSlashActionMode = true;
                rig.stepSimulation(1.0f / 60.0f, 1.85f, {0.32f, 1.48f, 3.65f});

                sakura::VfxSpriteAtlasLibrary vfxLib;
                vfxLib.generateAllAtlases(256u);

                auto fireVfx = sakura::FlipbookVfxEmitter::createPreset(
                    sakura::AaaVfxPreset::CampfireFlameAndSmoke, {-1.55f, 0.05f, 0.15f});
                fireVfx.emissionScale = 1.20f;
                auto plasmaVfx = sakura::FlipbookVfxEmitter::createPreset(
                    sakura::AaaVfxPreset::SciFiPlasmaCoreAnomaly, {2.55f, 0.85f, -2.90f});
                plasmaVfx.emissionScale = 0.62f; // keep the cyan/magenta plasma ring readable instead of a white blowout
                auto sakuraVfx = sakura::FlipbookVfxEmitter::createPreset(
                    sakura::AaaVfxPreset::SakuraMysticVortex, {0.0f, 0.1f, -0.85f});
                for (int s = 0; s < 24; ++s) {
                    fireVfx.update(1.0f / 30.0f, static_cast<float>(s) * 0.033f);
                    plasmaVfx.update(1.0f / 30.0f, static_cast<float>(s) * 0.033f);
                    sakuraVfx.update(1.0f / 30.0f, static_cast<float>(s) * 0.033f);
                }

                sakura::GtaViNpcSystem npcs;
                npcs.populateDefaultShrineTownPlaza();
                npcs.broadcastStimulus({sakura::WorldStimulusEvent::Kind::VfxSpectacle, {0.0f, 0.0f, 0.0f}, 14.0f, 0.25f});
                npcs.update(0.25f, {0.0f, 0.0f, 0.0f}, false);
                // Stage the plaza crowd so shrine maiden / merchant / guard / tourist / ronin all read in frame
                const sakura::Vec3 crowdSpots[5] = {
                    {-1.80f, 0.0f, -1.55f},  // Miko_Aoi (shrine maiden, mid-left)
                    { 1.62f, 0.0f, -1.90f},  // Merchant_Kenji (street merchant, mid-right)
                    {-2.28f, 0.0f, -0.55f},  // Sentinel_Takeshi (guard, foreground left)
                    { 2.22f, 0.0f, -0.62f},  // Tourist_Hana (tourist, foreground right)
                    {-0.62f, 0.0f, -3.05f},  // Ronin_Kuro (wandering ronin, far center)
                };
                for (std::size_t npcIdx = 0; npcIdx < npcs.npcsMut().size() && npcIdx < 5u; ++npcIdx) {
                    auto& npcMut = npcs.npcsMut()[npcIdx];
                    npcMut.position = crowdSpots[npcIdx];
                    npcMut.velocity = {0.0f, 0.0f, 0.0f};
                }

                sakura::TerrainWorld terr;
                sakura::JobSystem jobs(2u);
                terr.updateStreaming({0.0f, 1.5f, 3.5f}, jobs);
                std::vector<sakura::MeshData> worldMeshes{
                    terr.buildCombinedResidentMesh(),
                    sakura::buildVermilionToriiMesh()};
                for (auto& nm : npcs.buildDebugCrowdMeshes()) {
                    worldMeshes.push_back(std::move(nm));
                }

                sakura::renderer::RenderFrameSettings rs{};
                rs.width = 1920u;
                rs.height = 1080u;
                rs.supersample2x = true;
                rs.skyMood = 1; // Golden Sunset Hour!
                rs.elapsedSeconds = 1.85f;
                rs.camera = {{0.10f, 1.62f, 4.35f}, {0.0f, 1.12f, -0.9f}, 45.0f};
                rs.extraOpaqueWorldMeshes = &worldMeshes;

                sakura::renderer::SoftwareRenderer sw;
                auto img = sw.renderFrame(rig, rs);

                const float aspect = 1920.0f / 1080.0f;
                const sakura::Mat4 viewM = sakura::lookAt(rs.camera.position, rs.camera.target, {0.0f, 1.0f, 0.0f});
                const sakura::Mat4 projM = sakura::perspective(sakura::radians(rs.camera.verticalFovDeg), aspect, 0.1f, 80.0f);
                const sakura::Mat4 vpM = projM * viewM;

                sakuraVfx.compositeFlipbookSpritesOnto(img, vpM, rs.camera.position, vfxLib);
                fireVfx.compositeFlipbookSpritesOnto(img, vpM, rs.camera.position, vfxLib);
                plasmaVfx.compositeFlipbookSpritesOnto(img, vpM, rs.camera.position, vfxLib);

                sakura::SunFlareSystem flare;
                flare.settings.enabled = true;
                flare.settings.sunDirection = sakura::normalize(sakura::Vec3{-0.508f, 0.168f, -0.845f});
                flare.settings.intensity = 0.90f;
                flare.settings.ghostIntensity = 0.38f;
                flare.settings.anamorphicStreak = 0.55f;
                flare.renderOnto(img, viewM, projM, rs.camera.position, nullptr);

                const std::string shot23 = outDir + "/23_aaa_sprite_vfx_sunflare_and_gta_npcs.png";
                sakura::renderer::SoftwareRenderer::savePng(shot23, img);
                std::cout << "[SakuraEngine v0.8.0] Captured " << shot23 << " (1920x1080 2x2-SSAA Sprite VFX + Sun Flare + GTA NPCs)\n";
            }

            // 4. Capture 24_vfx_flipbook_library.png (1920x1080 contact sheet of every procedural 4x4 flipbook)
            {
                sakura::VfxSpriteAtlasLibrary lib;
                lib.generateAllAtlases(256u);

                constexpr std::uint32_t W = 1920u;
                constexpr std::uint32_t H = 1080u;
                sakura::renderer::ImageRGBA8 sheet{};
                sheet.width = W;
                sheet.height = H;
                sheet.pixels.resize(static_cast<std::size_t>(W) * H * 4u, 255u);

                auto blendPixel = [&](std::uint32_t x, std::uint32_t y, const sakura::Vec3& rgb, float a) {
                    if (x >= W || y >= H) return;
                    const std::size_t i = (static_cast<std::size_t>(y) * W + x) * 4u;
                    const float ia = 1.0f - sakura::clamp(a, 0.0f, 1.0f);
                    sheet.pixels[i + 0u] = static_cast<std::uint8_t>(sakura::clamp(
                        (rgb.x * sakura::clamp(a, 0.0f, 1.0f) + static_cast<float>(sheet.pixels[i + 0u]) / 255.0f * ia) * 255.0f, 0.0f, 255.0f));
                    sheet.pixels[i + 1u] = static_cast<std::uint8_t>(sakura::clamp(
                        (rgb.y * sakura::clamp(a, 0.0f, 1.0f) + static_cast<float>(sheet.pixels[i + 1u]) / 255.0f * ia) * 255.0f, 0.0f, 255.0f));
                    sheet.pixels[i + 2u] = static_cast<std::uint8_t>(sakura::clamp(
                        (rgb.z * sakura::clamp(a, 0.0f, 1.0f) + static_cast<float>(sheet.pixels[i + 2u]) / 255.0f * ia) * 255.0f, 0.0f, 255.0f));
                };

                // Studio-dark backdrop with a soft top glow.
                for (std::uint32_t y = 0; y < H; ++y) {
                    for (std::uint32_t x = 0; x < W; ++x) {
                        const float t = static_cast<float>(y) / static_cast<float>(H);
                        const float glow = std::exp(-((static_cast<float>(x) - W * 0.5f) * (static_cast<float>(x) - W * 0.5f)) /
                                                     (W * W * 0.09f) - (static_cast<float>(y) * static_cast<float>(y)) / (H * H * 0.22f));
                        sakura::Vec3 c{0.055f + 0.02f * glow, 0.062f + 0.03f * glow, 0.082f + 0.05f * glow};
                        c = c * (1.0f - 0.25f * t * t);
                        const std::size_t i = (static_cast<std::size_t>(y) * W + x) * 4u;
                        sheet.pixels[i + 0u] = static_cast<std::uint8_t>(c.x * 255.0f);
                        sheet.pixels[i + 1u] = static_cast<std::uint8_t>(c.y * 255.0f);
                        sheet.pixels[i + 2u] = static_cast<std::uint8_t>(c.z * 255.0f);
                        sheet.pixels[i + 3u] = 255u;
                    }
                }
                const std::uint32_t cols = 5u;
                const std::uint32_t rows = 3u;
                const float cardW = 354.0f;
                const float cardH = 214.0f;
                const float padX = 47.0f;
                const float padY = 201.0f;
                const float gapX = 14.0f;
                const float gapY = 18.0f;

                for (std::size_t k = 0; k < static_cast<std::size_t>(sakura::VfxSpriteKind::Count); ++k) {
                    const std::uint32_t cx = static_cast<std::uint32_t>(k % cols);
                    const std::uint32_t cy = static_cast<std::uint32_t>(k / cols);
                    if (cy >= rows) break;
                    const float x0 = padX + static_cast<float>(cx) * (cardW + gapX);
                    const float y0 = padY + static_cast<float>(cy) * (cardH + gapY);
                    // Card + border
                    for (std::uint32_t y = static_cast<std::uint32_t>(y0); y < static_cast<std::uint32_t>(y0 + cardH); ++y) {
                        for (std::uint32_t x = static_cast<std::uint32_t>(x0); x < static_cast<std::uint32_t>(x0 + cardW); ++x) {
                            const bool border = (y < static_cast<std::uint32_t>(y0) + 1u) ||
                                                (y + 1u >= static_cast<std::uint32_t>(y0 + cardH)) ||
                                                (x < static_cast<std::uint32_t>(x0) + 1u) ||
                                                (x + 1u >= static_cast<std::uint32_t>(x0 + cardW));
                            blendPixel(x, y, border ? sakura::Vec3{0.24f, 0.27f, 0.35f} : sakura::Vec3{0.082f, 0.094f, 0.122f}, 1.0f);
                        }
                    }
                    // Four animation frames of this flipbook, laid out as a strip.
                    const sakura::ImageData& atlasImg = lib.atlas(static_cast<sakura::VfxSpriteKind>(k));
                    const float frameSize = 76.0f;
                    const float totalStrip = frameSize * 4.0f + 12.0f;
                    const float stripX = x0 + (cardW - totalStrip) * 0.5f;
                    const float stripY = y0 + (cardH - frameSize) * 0.5f - 4.0f;
                    for (int f = 0; f < 4; ++f) {
                        const float fx = stripX + static_cast<float>(f) * (frameSize + 4.0f);
                        const float phase = static_cast<float>(f) / 3.0f * 0.85f;
                        for (int py = 0; py < static_cast<int>(frameSize); ++py) {
                            for (int px = 0; px < static_cast<int>(frameSize); ++px) {
                                const sakura::Vec2 uv{static_cast<float>(px) / frameSize, static_cast<float>(py) / frameSize};
                                const sakura::Vec4 tex = sakura::VfxSpriteAtlasLibrary::sampleFlipbookFrame(atlasImg, uv, phase);
                                if (tex.w <= 0.004f) continue;
                                const float radial = 1.0f - 0.55f * sakura::saturate(
                                    (uv.x - 0.5f) * (uv.x - 0.5f) + (uv.y - 0.5f) * (uv.y - 0.5f));
                                blendPixel(static_cast<std::uint32_t>(fx) + static_cast<std::uint32_t>(px),
                                           static_cast<std::uint32_t>(stripY) + static_cast<std::uint32_t>(py),
                                           {tex.x * radial, tex.y * radial, tex.z * radial}, tex.w);
                            }
                        }
                    }
                    // Type accent underline (sci-fi kinds get cyan, natural ones sakura pink).
                    const bool sciFi = (k == static_cast<std::size_t>(sakura::VfxSpriteKind::SciFiPlasmaFlipbook) ||
                                        k == static_cast<std::size_t>(sakura::VfxSpriteKind::ElectricArcZap) ||
                                        k == static_cast<std::size_t>(sakura::VfxSpriteKind::LensGlint));
                    const sakura::Vec3 accent = sciFi ? sakura::Vec3{0.38f, 0.86f, 1.0f} : sakura::Vec3{0.96f, 0.47f, 0.62f};
                    for (std::uint32_t y = static_cast<std::uint32_t>(y0 + cardH - 7.0f);
                         y < static_cast<std::uint32_t>(y0 + cardH - 4.0f); ++y) {
                        for (std::uint32_t x = static_cast<std::uint32_t>(x0 + 18.0f);
                             x < static_cast<std::uint32_t>(x0 + cardW - 18.0f); ++x) {
                            blendPixel(x, y, accent, 0.85f);
                        }
                    }
                }

                const std::string shot24 = outDir + "/24_vfx_flipbook_library.png";
                sakura::renderer::SoftwareRenderer::savePng(shot24, sheet);
                std::cout << "[SakuraEngine v0.8.0] Captured " << shot24
                          << " (1920x1080 Procedural 4x4 Flipbook VFX Library)\n";
            }
            return 0;
        }
    }

    return Walnut::Main(argc, argv);
}
