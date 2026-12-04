// MinimalGame -- the per-platform game template.
//
// What this file is for: showing the smallest honest shape of a game on this engine. A fixed-timestep
// loop, a scene, an update/render split, and an exit code. Everything platform-specific (assets, user
// data, the deployment checklist) comes from sakura/platform/Platform.hpp rather than #ifdefs here.
//
// It renders with the CPU reference renderer on purpose: it runs on a CI runner with no GPU, which is
// what makes "the template builds and runs on all three platforms" a claim CI can check. Swap in
// `sakura::renderer::VulkanRenderer` when you have a device and want to move to the GPU path.

#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/platform/Platform.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

namespace {

struct Options {
    std::uint32_t width = 640;
    std::uint32_t height = 360;
    int frames = 3;
    int skyMood = 0;
    bool checklist = false;
    bool realtime = false;
    std::string outputDirectory = "captures";
};

void printUsage() {
    std::cout << "MinimalGame -- a SakuraEngine game template\n"
              << "\n"
              << "  --frames N          render N frames (default 3)\n"
              << "  --size WxH          frame size (default 640x360)\n"
              << "  --sky M             sky mood 0 twilight, 1 sunset, 2 moonlit (default 0)\n"
              << "  --output DIR        where the PNGs go (default captures)\n"
              << "  --realtime          pace the loop to wall clock instead of running flat out\n"
              << "  --checklist         print what a shippable build needs on this platform\n"
              << "  --help              this text\n";
}

bool parseSize(std::string_view text, Options& options) {
    const auto separator = text.find('x');
    if (separator == std::string_view::npos) return false;
    const auto width = std::strtoul(std::string{text.substr(0, separator)}.c_str(), nullptr, 10);
    const auto height = std::strtoul(std::string{text.substr(separator + 1)}.c_str(), nullptr, 10);
    if (width < 16 || height < 16 || width > 8192 || height > 8192) return false;
    options.width = static_cast<std::uint32_t>(width);
    options.height = static_cast<std::uint32_t>(height);
    return true;
}

// Returns false when the command line is unusable; `options.checklist` may still be set by --checklist.
bool parse(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        const auto next = [&](std::string& into) {
            if (i + 1 >= argc) return false;
            into = argv[++i];
            return true;
        };
        std::string value;
        if (argument == "--help" || argument == "-h") {
            printUsage();
            std::exit(0);
        } else if (argument == "--frames") {
            if (!next(value)) return false;
            options.frames = std::max(1, std::atoi(value.c_str()));
        } else if (argument == "--size") {
            if (!next(value) || !parseSize(value, options)) {
                std::cerr << "MinimalGame: --size wants WxH, e.g. 960x540\n";
                return false;
            }
        } else if (argument == "--sky") {
            if (!next(value)) return false;
            options.skyMood = std::atoi(value.c_str());
        } else if (argument == "--output") {
            if (!next(options.outputDirectory)) return false;
        } else if (argument == "--realtime") {
            options.realtime = true;
        } else if (argument == "--checklist") {
            options.checklist = true;
        } else {
            std::cerr << "MinimalGame: unknown argument '" << argument << "'\n";
            printUsage();
            return false;
        }
    }
    return true;
}

// The game. Yours would own its scenes, systems and save state; this one owns a showcase rig so that a
// fresh copy renders something recognisable on the first run.
class Game {
public:
    explicit Game(const Options& options) : options_(options) {}

    bool initialize() {
        settings_.width = options_.width;
        settings_.height = options_.height;
        settings_.skyMood = options_.skyMood;
        // Supersampling doubles the ray budget; a template should start honest about its cost.
        settings_.supersample2x = false;

        const auto platform = sakura::platform::platformInfo();
        std::cout << "platform: " << platform.osName << " " << platform.archName << " (" << platform.targetTriple
                  << "), renderer " << platform.defaultRenderer << "\n";

        // Assets are resolved the same way the editor resolves them: $SAKURA_ASSET_DIR, next to the
        // executable, inside a macOS bundle, the FHS share directory, or an ancestor of the working
        // directory. A template has no assets of its own yet, so this is informational -- delete it when
        // you add your own content tree.
        const auto assets = sakura::platform::findAssetDirectory();
        std::cout << "assets: " << (assets.empty() ? std::string{"not found (fine for this template)"}
                                                   : assets.string())
                  << "\n";

        rig_ = sakura::anime::WickedAnimeRig::createShowcase();
        return true;
    }

    // Fixed timestep: game logic must not depend on how fast the machine draws. The template steps the
    // simulation twice per rendered frame so a headless run advances deterministically.
    void update(double fixedDeltaSeconds) {
        elapsedSeconds_ += fixedDeltaSeconds;
        rig_.stepSimulation(static_cast<float>(fixedDeltaSeconds), static_cast<float>(elapsedSeconds_),
                            settings_.camera.position);
    }

    sakura::renderer::ImageRGBA8 render() const {
        auto frameSettings = settings_;
        frameSettings.elapsedSeconds = static_cast<float>(elapsedSeconds_);
        return renderer_.renderFrame(rig_, frameSettings);
    }

    void shutdown() {}

private:
    Options options_;
    sakura::anime::WickedAnimeRig rig_{};
    sakura::renderer::SoftwareRenderer renderer_{};
    sakura::renderer::RenderFrameSettings settings_{};
    double elapsedSeconds_ = 0.0;
};

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) return 2;

    std::cout << "MinimalGame 0.1 -- " << sakura::platform::platformSummary() << "\n";

    if (options.checklist) {
        auto requirements = sakura::platform::deploymentChecklist();
        std::cout << "\nwhat a shippable build needs on this platform:\n";
        for (const auto& requirement : requirements) {
            std::cout << "  [" << (requirement.required ? "must" : "should") << "] " << requirement.area << ": "
                      << requirement.detail << "\n";
        }
        std::cout << "\n";
    }

    Game game(options);
    if (!game.initialize()) {
        std::cerr << "MinimalGame: initialization failed\n";
        return 1;
    }

    std::error_code error;
    std::filesystem::create_directories(options.outputDirectory, error);
    if (error) {
        std::cerr << "MinimalGame: cannot create " << options.outputDirectory << ": " << error.message() << "\n";
        return 1;
    }

    constexpr double kFixedStepSeconds = 1.0 / 60.0;
    constexpr int kStepsPerFrame = 2;

    int exitCode = 0;
    const auto started = std::chrono::steady_clock::now();
    for (int frame = 0; frame < options.frames; ++frame) {
        const auto frameStart = std::chrono::steady_clock::now();
        for (int step = 0; step < kStepsPerFrame; ++step) game.update(kFixedStepSeconds);

        const auto image = game.render();
        if (image.pixels.empty()) {
            std::cerr << "MinimalGame: frame " << frame << " came back empty\n";
            exitCode = 1;
            break;
        }

        char name[64];
        std::snprintf(name, sizeof(name), "frame_%02d.png", frame);
        const auto path = std::filesystem::path{options.outputDirectory} / name;
        if (!sakura::renderer::SoftwareRenderer::savePng(path.string(), image)) {
            std::cerr << "MinimalGame: could not write " << path << "\n";
            exitCode = 1;
            break;
        }

        const auto frameEnd = std::chrono::steady_clock::now();
        const auto milliseconds = std::chrono::duration<double, std::milli>(frameEnd - frameStart).count();
        std::cout << "frame " << frame << ": " << image.width << "x" << image.height << " in " << std::fixed
                  << std::setprecision(1) << milliseconds << " ms -> " << path.string() << "\n";

        if (options.realtime) {
            const auto budget = std::chrono::duration<double>(1.0 / 60.0);
            const auto spent = std::chrono::duration<double>(frameEnd - frameStart);
            if (spent < budget) {
                std::this_thread::sleep_for(std::chrono::duration_cast<std::chrono::milliseconds>(budget - spent));
            }
        }
    }

    const auto finished = std::chrono::steady_clock::now();
    const auto total = std::chrono::duration<double>(finished - started).count();
    game.shutdown();

    std::cout << "rendered " << options.frames << " frame(s) at " << options.width << "x" << options.height
              << " in " << std::fixed << std::setprecision(2) << total << " s\n";
    return exitCode;
}
