// Android entry point.
//
// An APK is a native activity, not a desktop binary: there is no argv, no working directory and no
// filesystem next to the executable. This file is the whole of that difference -- it unpacks the
// APK's assets into the app's private directory on first launch, then runs the engine's CPU reference
// renderer against the ANativeWindow that android_native_app_glue hands us.
//
// What this is: the engine core (ECS, animation, physics, audio, the software renderer) running on a
// phone. What this is not: the Vulkan path. There is no swapchain here -- a Vulkan Android surface is
// its own round of work -- so the frame is drawn on the CPU and copied into the window buffer. That is
// honest by construction: it is the same renderer that produces docs/renders/, so a phone frame cannot
// look better than the captures.

#include <android/log.h>
#include <sys/system_properties.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "AndroidVulkanPresenter.hpp"
#include "EvidenceLog.hpp"

#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/platform/Platform.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

namespace {

// Runs when the platform dlopen()s this library, before the activity exists. If this line never
// appears in logcat, the fault is not in the engine at all: the library did not load.
__attribute__((constructor)) void sakuraLibraryLoaded() {
    __android_log_print(ANDROID_LOG_INFO, "SakuraEngine", "libsakura_android.so loaded");
}

constexpr const char* kLogTag = "SakuraEngine";
constexpr const char* kAssetMarker = ".sakura_assets_extracted";

void logInfo(const std::string& message) { __android_log_print(ANDROID_LOG_INFO, kLogTag, "%s", message.c_str()); }

// A second witness. Logcat on an emulator can swallow messages (and did, in CI: the app ran with the
// process alive and not one SakuraEngine line in the buffer), so the same lines are appended to a file
// in the app's own data directory, where `adb shell run-as` can read them.
void logToFile(const std::string& internalDataPath, const std::string& message) {
    if (internalDataPath.empty()) return;
    std::ofstream out(internalDataPath + "/sakura-boot.log", std::ios::app);
    if (out) out << message << "\n";
}

// Where that file lives, once android_main knows. A diagnostic from inside the present loop is worth more in
// that file than in logcat: the smoke test reads the file back, and a phone user can send it with one adb
// command (`adb shell run-as dev.sakura.engine cat files/sakura-boot.log`).
std::string gEvidencePath;

// ---------------------------------------------------------------------------------------------
// Asset extraction: the APK's `assets/` tree becomes <internalDataPath>/assets/ exactly once.
// ---------------------------------------------------------------------------------------------
bool extractAssetTree(AAssetManager* manager, const std::string& assetPath, const std::filesystem::path& destination) {
    AAssetDir* dir = AAssetManager_openDir(manager, assetPath.c_str());
    if (dir == nullptr) return false;
    bool ok = true;
    const char* name = nullptr;
    while ((name = AAssetDir_getNextFileName(dir)) != nullptr) {
        const std::string childAsset = assetPath.empty() ? std::string{name} : assetPath + "/" + name;
        const std::filesystem::path childDestination = destination / name;
        AAsset* file = AAssetManager_open(manager, childAsset.c_str(), AASSET_MODE_STREAMING);
        if (file != nullptr) {
            const off_t length = AAsset_getLength(file);
            std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
            const int read = AAsset_read(file, bytes.data(), bytes.size());
            AAsset_close(file);
            std::error_code ec;
            std::filesystem::create_directories(childDestination.parent_path(), ec);
            std::ofstream out(childDestination, std::ios::binary);
            if (!out || read != static_cast<int>(bytes.size())) {
                ok = false;
                continue;
            }
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            continue;
        }
        // Not a file: treat it as a directory and recurse. AAssetDir cannot tell the two apart.
        std::error_code ec;
        std::filesystem::create_directories(childDestination, ec);
        ok = extractAssetTree(manager, childAsset, childDestination) && ok;
    }
    AAssetDir_close(dir);
    return ok;
}

std::string prepareAssets(android_app* app) {
    const std::filesystem::path internal = app->activity->internalDataPath != nullptr
                                               ? std::filesystem::path{app->activity->internalDataPath}
                                               : std::filesystem::path{"/data/local/tmp"};
    const std::filesystem::path assets = internal / "assets";
    const std::filesystem::path marker = internal / kAssetMarker;
    std::error_code ec;
    if (!std::filesystem::exists(marker, ec)) {
        std::filesystem::create_directories(assets, ec);
        logInfo("extracting APK assets into " + assets.string());
        if (extractAssetTree(app->activity->assetManager, std::string{}, assets)) {
            std::ofstream(marker) << "v1\n";
        } else {
            logInfo("asset extraction reported an error; some assets may be missing");
        }
    }
    return assets.string();
}

// ---------------------------------------------------------------------------------------------
// Window presentation
// ---------------------------------------------------------------------------------------------
// A window buffer is not necessarily 32 bits per pixel. On a 16-bit RGB_565 surface every row is half the
// bytes the copy below used to assume, so writing four bytes per pixel walks off the end of each row into
// the next one: the frame arrives sheared, with shifted hues and banding. The first handset run (a real
// phone, December 2026) looked exactly like that, while the emulator's RGBA_8888 surface looked right --
// which is why the format is now requested, checked and reported instead of assumed.
bool isKnownWindowFormat(std::int32_t format) {
    return format == WINDOW_FORMAT_RGBA_8888 || format == WINDOW_FORMAT_RGBX_8888 ||
           format == WINDOW_FORMAT_RGB_565;
}

void storePixel(std::uint8_t* destination, const std::uint8_t* source, bool fiveSixFive) {
    if (!fiveSixFive) {
        std::memcpy(destination, source, 4u);
        return;
    }
    const std::uint16_t value = static_cast<std::uint16_t>(((source[0] >> 3) << 11) | ((source[1] >> 2) << 5) |
                                                           (source[2] >> 3));
    destination[0] = static_cast<std::uint8_t>(value & 0xFFu);
    destination[1] = static_cast<std::uint8_t>(value >> 8);
}

void present(ANativeWindow* window, const sakura::renderer::ImageRGBA8& image) {
    if (window == nullptr || image.pixels.empty()) return;

    // Ask for 32-bit RGBA rather than accepting whatever the surface defaulted to, and ask for the window's
    // own size so the copy is not fighting a geometry the compositor chose.
    const int32_t windowWidth = ANativeWindow_getWidth(window);
    const int32_t windowHeight = ANativeWindow_getHeight(window);
    if (windowWidth > 0 && windowHeight > 0) {
        ANativeWindow_setBuffersGeometry(window, windowWidth, windowHeight, WINDOW_FORMAT_RGBA_8888);
    }

    ANativeWindow_Buffer buffer{};
    if (ANativeWindow_lock(window, &buffer, nullptr) != 0) return;

    // Say what the device actually handed us, once. A device-specific present bug is invisible without this
    // line, and it is the first thing to ask for in a bug report.
    static bool formatLogged = false;
    if (!formatLogged) {
        formatLogged = true;
        sakura::android::logEvidence("window buffer " + std::to_string(buffer.width) + "x" + std::to_string(buffer.height) +
                    " format=" + std::to_string(buffer.format) + " stride=" + std::to_string(buffer.stride));
    }

    if (!isKnownWindowFormat(buffer.format) || buffer.bits == nullptr || buffer.stride <= 0 ||
        buffer.width == 0 || buffer.height == 0) {
        // An unknown format is not something to scribble four bytes per pixel into.
        sakura::android::logEvidence("window buffer format " + std::to_string(buffer.format) +
                    " is not one this blit understands -- the frame will be stale or blank");
        ANativeWindow_unlockAndPost(window);
        return;
    }

    const bool fiveSixFive = buffer.format == WINDOW_FORMAT_RGB_565;
    const std::uint32_t bytesPerPixel = fiveSixFive ? 2u : 4u;
    const auto bufferWidth = static_cast<std::uint32_t>(buffer.width);
    const auto bufferHeight = static_cast<std::uint32_t>(buffer.height);
    auto* destination = static_cast<std::uint8_t*>(buffer.bits);
    for (std::uint32_t y = 0; y < bufferHeight; ++y) {
        // Nearest-neighbour row scale: the render resolution is chosen for the CPU, not for the panel.
        const std::uint32_t sourceY =
            static_cast<std::uint32_t>(static_cast<std::uint64_t>(y) * image.height / bufferHeight);
        const std::uint8_t* sourceRow = image.pixels.data() + static_cast<std::size_t>(sourceY) * image.width * 4u;
        auto* destinationRow =
            destination + static_cast<std::size_t>(y) * static_cast<std::size_t>(buffer.stride) * bytesPerPixel;
        for (std::uint32_t x = 0; x < bufferWidth; ++x) {
            const std::uint32_t sourceX =
                static_cast<std::uint32_t>(static_cast<std::uint64_t>(x) * image.width / bufferWidth);
            storePixel(destinationRow + static_cast<std::size_t>(x) * bytesPerPixel,
                       sourceRow + static_cast<std::size_t>(sourceX) * 4u, fiveSixFive);
        }
    }
    ANativeWindow_unlockAndPost(window);
}

void handleCommand(android_app* app, int32_t command) {
    auto* window = static_cast<ANativeWindow**>(app->userData);
    switch (command) {
        case APP_CMD_INIT_WINDOW:
            if (app->window != nullptr && window != nullptr) *window = app->window;
            logInfo("window created");
            break;
        case APP_CMD_TERM_WINDOW:
            if (window != nullptr) *window = nullptr;
            logInfo("window destroyed");
            break;
        case APP_CMD_GAINED_FOCUS:
        case APP_CMD_LOST_FOCUS:
            break;
        default:
            break;
    }
}

} // namespace

namespace sakura::android {

void logEvidence(const std::string& message) {
    logInfo(message);
    logToFile(gEvidencePath, message);
}

} // namespace sakura::android

// extern "C" is load-bearing: this function is called by android_native_app_glue.c, which is C. Without
// it the symbol is mangled, the shared library links anyway (undefined symbols are permitted in a
// shared object), and at run time the glue's call has nothing to bind to -- the process starts, the
// activity resumes, and android_main is never entered, with no crash and no log line. That is exactly
// what the emulator did.
extern "C" void android_main(android_app* app) {
    app_dummy();
    // First line out, before anything that can fail: if this never appears in logcat, the fault is in
    // loading the library or creating the activity, not in the engine.
    logInfo("android_main entered");
    const std::string dataPath = app->activity != nullptr && app->activity->internalDataPath != nullptr
                                     ? std::string{app->activity->internalDataPath}
                                     : std::string{};
    gEvidencePath = dataPath;
    logToFile(dataPath, "android_main entered");

    ANativeWindow* window = nullptr;
    app->userData = &window;
    app->onAppCmd = handleCommand;

    logInfo("extracting assets (skipped if this app has run before)");
    const std::string assets = prepareAssets(app);
    logInfo("assets ready at " + assets);
    setenv("SAKURA_ASSET_DIR", assets.c_str(), 1);
    setenv("SAKURA_USER_DATA", app->activity->internalDataPath != nullptr ? app->activity->internalDataPath : "/data/local/tmp", 1);

    const auto info = sakura::platform::platformInfo();
    logToFile(dataPath, "SakuraEngine on " + info.osName + " " + info.archName);
    logInfo("SakuraEngine on " + info.osName + " " + info.archName + " (" + info.targetTriple + "), assets " + assets);

    sakura::anime::WickedAnimeRig rig = sakura::anime::WickedAnimeRig::createShowcase();
    sakura::renderer::SoftwareRenderer renderer;

    // Presentation: Vulkan surface + swapchain when the device has a driver for it, otherwise the
    // ANativeWindow buffer path. The choice is logged, so a smoke test can tell which one ran rather
    // than assuming. `adb shell setprop debug.sakura.present cpu` forces the CPU path, which is how a
    // crash can be bisected between the two without rebuilding anything.
    sakura::android::VulkanPresenter vulkan;
    char presentProp[PROP_VALUE_MAX] = {0};
    const bool propertySaysCpu = __system_property_get("debug.sakura.present", presentProp) > 0 &&
                                 std::strcmp(presentProp, "cpu") == 0;
    // The Vulkan surface path exists and is exercised (see tools/README and the CI emulator job), but it
    // is not the default: on the SwiftShader emulator it presents a few frames and then dies with a
    // SIGSEGV inside the upload, which is a defect in this presenter, not a property of the device. The
    // window-buffer blit is what the APK runs unless someone asks for Vulkan explicitly:
    //   adb shell setprop debug.sakura.present vulkan      (or cpu to be explicit about the default)
    char presentModeProp[PROP_VALUE_MAX] = {0};
    const bool propertySaysVulkan = __system_property_get("debug.sakura.present", presentModeProp) > 0 &&
                                    std::strcmp(presentModeProp, "vulkan") == 0;
    const char* presentEnv = std::getenv("SAKURA_ANDROID_PRESENT");
    const bool envSaysVulkan = presentEnv != nullptr && std::strcmp(presentEnv, "vulkan") == 0;
    bool useVulkan = !propertySaysCpu && (propertySaysVulkan || envSaysVulkan);
    logToFile(dataPath, useVulkan ? "present mode: Vulkan (asked for explicitly)"
                                  : "present mode: window buffer (default)");
    if (propertySaysCpu) logInfo("debug.sakura.present=cpu: presenting through the window buffer on purpose");
    bool vulkanTried = false;

    // The CPU renderer costs what it costs. Rendering at a phone panel resolution would be a slideshow,
    // so the frame is drawn small and scaled into the window; the number is logged so it is not a
    // guess, and the loop never renders faster than it can present.
    float renderScale = 0.40f;
    const auto start = std::chrono::steady_clock::now();
    double frames = 0.0;
    double presentedSeconds = 0.0;
    std::chrono::steady_clock::time_point lastReport = start;

    while (app->destroyRequested == 0) {
        int events = 0;
        android_poll_source* source = nullptr;
        // Blocking when there is no window (nothing to draw), non-blocking otherwise.
        while (ALooper_pollOnce(window != nullptr ? 0 : -1, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source != nullptr) source->process(app, source);
            if (app->destroyRequested != 0) break;
        }
        if (window == nullptr) {
            vulkanTried = false;
            vulkan.shutdown();
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            continue;
        }
        if (useVulkan && !vulkanTried) {
            vulkanTried = true;
            if (vulkan.init(window)) {
                logToFile(dataPath, "presenting through Vulkan: " + vulkan.deviceName());
                logInfo(std::string{"presenting through Vulkan: "} + vulkan.deviceName() + " " +
                        std::to_string(vulkan.width()) + "x" + std::to_string(vulkan.height()));
            } else {
                logToFile(dataPath, "falling back to the window buffer: " + vulkan.lastError());
                logInfo(std::string{"Vulkan present unavailable, falling back to the window buffer: "} +
                        vulkan.lastError());
                useVulkan = false;
            }
        }

        const auto frameStart = std::chrono::steady_clock::now();
        const double elapsed = std::chrono::duration<double>(frameStart - start).count();

        sakura::renderer::RenderFrameSettings settings{};
        const int32_t windowWidth = ANativeWindow_getWidth(window);
        const int32_t windowHeight = ANativeWindow_getHeight(window);
        settings.width = static_cast<std::uint32_t>(static_cast<double>(windowWidth) * renderScale);
        settings.height = static_cast<std::uint32_t>(static_cast<double>(windowHeight) * renderScale);
        // Supersampling doubles the ray work; on a phone the honest default is off.
        settings.supersample2x = false;
        settings.elapsedSeconds = static_cast<float>(elapsed);
        settings.skyMood = 0;

        const auto image = renderer.renderFrame(rig, settings);
        if (useVulkan && vulkan.valid()) {
            if (!vulkan.present(image)) {
                logToFile(dataPath, "Vulkan present failed at frame " + std::to_string(static_cast<int>(frames)) +
                                       ": " + vulkan.lastError() + " -- window buffer from here on");
                logInfo("Vulkan present failed; switching to the window buffer for the rest of the run");
                useVulkan = false;
                present(window, image);
            }
        } else {
            present(window, image);
        }

        const auto frameEnd = std::chrono::steady_clock::now();
        presentedSeconds = std::chrono::duration<double>(frameEnd - frameStart).count();
        frames += 1.0;

        // Frame-time telemetry in logcat, and a crude governor: if a frame takes longer than 50 ms, drop
        // the render scale so the app stays responsive; if it is very fast, allow it back up.
        if (frames >= 30.0) {
            const double fps = frames / std::chrono::duration<double>(frameEnd - lastReport).count();
            logInfo("frame " + std::to_string(static_cast<int>(frames)) + ": " + std::to_string(static_cast<int>(fps)) +
                    " fps at " + std::to_string(settings.width) + "x" + std::to_string(settings.height) +
                    " (cpu " + std::to_string(static_cast<int>(presentedSeconds * 1000.0)) + " ms)");
            if (presentedSeconds > 0.050 && renderScale > 0.20f) renderScale -= 0.05f;
            else if (presentedSeconds < 0.012 && renderScale < 0.60f) renderScale += 0.02f;
            frames = 0.0;
            lastReport = frameEnd;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    vulkan.shutdown();
    logInfo("activity finishing");
}
