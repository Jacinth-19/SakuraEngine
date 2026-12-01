#include "sakura/platform/Platform.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#    include <windows.h>
#elif defined(__APPLE__)
#    include <mach-o/dyld.h>
#    include <dlfcn.h>
#    include <unistd.h>
#else
#    include <dlfcn.h>
#    include <unistd.h>
#endif

namespace sakura::platform {

namespace {

const char* osNameOf(OperatingSystem os) noexcept {
    switch (os) {
        case OperatingSystem::Windows: return "Windows";
        case OperatingSystem::Linux: return "Linux";
        case OperatingSystem::MacOS: return "macOS";
        case OperatingSystem::Android: return "Android";
        default: return "unknown";
    }
}

const char* archNameOf(Architecture arch) noexcept {
    switch (arch) {
        case Architecture::X86_64: return "x86_64";
        case Architecture::Arm64: return "arm64";
        case Architecture::X86: return "x86";
        default: return "unknown";
    }
}

const char* tripleEnvironmentOf(OperatingSystem os) noexcept {
    // The triple names the ABI a prebuilt binary is compatible with. MSVC and the Apple toolchain have
    // no "gnu" component; Linux does, and it is glibc-specific.
    switch (os) {
        case OperatingSystem::Windows: return "msvc";
        case OperatingSystem::Linux: return "gnu";
        case OperatingSystem::MacOS: return "none";
        case OperatingSystem::Android: return "android";
        default: return "unknown";
    }
}

std::string envOrEmpty(const char* name) {
    const char* value = std::getenv(name);
    return (value != nullptr && *value != '\0') ? std::string{value} : std::string{};
}

} // namespace

PlatformInfo platformInfo() noexcept {
    PlatformInfo info{};
#if defined(_WIN32)
    info.os = OperatingSystem::Windows;
    info.executableSuffix = ".exe";
    info.dynamicLibrarySuffix = ".dll";
    info.dynamicLibraryPrefix = "";
    // Wicked Engine defaults to DX12 here and Vulkan is the opt-in. This engine has one backend, so
    // Windows runs Vulkan through the vendor driver's loader like Linux and macOS do.
    info.defaultRenderer = "Vulkan 1.3";
#elif defined(__ANDROID__)
    // __ANDROID__ also defines __linux__, so it has to be tested first: an APK is not a desktop Linux
    // build, and the loader, the asset story and the deployment checklist all differ.
    info.os = OperatingSystem::Android;
    info.executableSuffix = "";
    info.dynamicLibrarySuffix = ".so";
    info.dynamicLibraryPrefix = "lib";
    info.defaultRenderer = "Vulkan 1.3 (driver loader)";
#elif defined(__APPLE__)
    info.os = OperatingSystem::MacOS;
    info.executableSuffix = "";
    info.dynamicLibrarySuffix = ".dylib";
    info.dynamicLibraryPrefix = "lib";
    info.defaultRenderer = "Vulkan 1.3 (MoltenVK on Metal)";
#else
    info.os = OperatingSystem::Linux;
    info.executableSuffix = "";
    info.dynamicLibrarySuffix = ".so";
    info.dynamicLibraryPrefix = "lib";
    info.defaultRenderer = "Vulkan 1.3";
#endif

#if defined(__aarch64__) || defined(_M_ARM64)
    info.arch = Architecture::Arm64;
#elif defined(__x86_64__) || defined(_M_X64)
    info.arch = Architecture::X86_64;
#elif defined(__i386__) || defined(_M_IX86)
    info.arch = Architecture::X86;
#endif

    info.osName = osNameOf(info.os);
    info.archName = archNameOf(info.arch);
    switch (info.os) {
        case OperatingSystem::Windows:
            info.targetTriple = std::string{info.archName} + "-windows-msvc";
            break;
        case OperatingSystem::Linux:
            info.targetTriple = std::string{info.archName} + "-linux-" + tripleEnvironmentOf(info.os);
            break;
        case OperatingSystem::MacOS:
            info.targetTriple = std::string{info.archName} + "-macos-none";
            break;
        case OperatingSystem::Android:
            info.targetTriple = std::string{info.archName} + "-linux-android";
            break;
        default:
            info.targetTriple = std::string{info.archName} + "-unknown-none";
            break;
    }
    info.isDesktop = info.os == OperatingSystem::Windows || info.os == OperatingSystem::Linux ||
                     info.os == OperatingSystem::MacOS;
    return info;
}

std::string sharedLibraryName(std::string_view baseName) noexcept {
    const PlatformInfo info = platformInfo();
    // A caller that already passes a decorated name ("libvulkan.so.1") gets it back untouched; only a
    // bare stem is decorated. That keeps `sharedLibraryName("vulkan-1")` and
    // `sharedLibraryName("libvulkan.so.1")` both meaningful.
    const std::string name{baseName};
    if (name.find('.') != std::string::npos && name.find('.') != 0) return name;
    return std::string{info.dynamicLibraryPrefix} + name + info.dynamicLibrarySuffix;
}

std::filesystem::path executablePath() {
#if defined(_WIN32)
    std::wstring buffer(32768, L'\0');
    const DWORD length = ::GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) return {};
    buffer.resize(length);
    return std::filesystem::path{buffer};
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size == 0) return {};
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) return {};
    buffer.resize(std::strlen(buffer.c_str()));
    std::error_code ec;
    const auto canonical = std::filesystem::weakly_canonical(std::filesystem::path{buffer}, ec);
    return ec ? std::filesystem::path{buffer} : canonical;
#else
    std::error_code ec;
    const auto proc = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec && !proc.empty()) return proc;
    return {};
#endif
}

std::filesystem::path executableDirectory() {
    const auto exe = executablePath();
    if (exe.empty()) return {};
    return exe.parent_path();
}

std::vector<std::filesystem::path> assetSearchPaths() {
    std::vector<std::filesystem::path> paths;
    const auto push = [&paths](std::filesystem::path candidate) {
        if (candidate.empty()) return;
        std::error_code ec;
        const auto absolute = std::filesystem::absolute(candidate, ec);
        const auto normal = (ec ? candidate : absolute).lexically_normal();
        if (std::find(paths.begin(), paths.end(), normal) == paths.end()) paths.push_back(normal);
    };

    const std::string override = envOrEmpty("SAKURA_ASSET_DIR");
    if (!override.empty()) push(std::filesystem::path{override});

    const auto exeDir = executableDirectory();
    if (!exeDir.empty()) {
        push(exeDir / "assets");
        push(exeDir / ".." / "Resources" / "assets");                 // macOS .app/Contents/MacOS -> ../Resources
        push(exeDir / ".." / ".." / "share" / "sakura" / "assets");   // /usr/bin -> /usr/share/sakura
    }
    std::error_code ec;
    const auto cwd = std::filesystem::current_path(ec);
    if (!ec) push(cwd / "assets");

    // A developer build lives at build/<preset>/<binary> or build/bin/<cfg>/<binary>, several levels
    // below the repository. Walking up (rather than guessing a fixed depth) is what keeps
    // `ctest --test-dir build/<preset>` and an IDE launch working with the same rule.
    const auto walkUp = [&push](const std::filesystem::path& start, int levels) {
        if (start.empty()) return;
        std::filesystem::path dir = start;
        for (int level = 0; level < levels; ++level) {
            const auto parent = dir.parent_path();
            if (parent.empty() || parent == dir) break;
            dir = parent;
            push(dir / "assets");
        }
    };
    walkUp(exeDir, 4);
    if (!ec) walkUp(cwd, 2);
    return paths;
}

std::filesystem::path findAssetDirectory() {
    // A directory called "assets" is not necessarily *the* assets directory: a tool that ran with the
    // build tree as its working directory leaves an empty one behind, and it would shadow the real tree
    // for every later run. The marker files decide, not the name -- this exact shadowing broke the test
    // suite the first time the CI preset was built.
    std::error_code ec;
    std::filesystem::path fallback;
    for (const auto& candidate : assetSearchPaths()) {
        if (!std::filesystem::is_directory(candidate, ec)) continue;
        if (fallback.empty()) fallback = candidate;
        if (std::filesystem::is_directory(candidate / "fonts", ec) &&
            std::filesystem::is_directory(candidate / "ui", ec)) {
            return candidate;
        }
    }
    return fallback;
}

std::filesystem::path userDataDirectory(std::string_view appName) {
    const PlatformInfo info = platformInfo();
    const std::string app{appName};
    if (info.os == OperatingSystem::Windows) {
        const std::string appData = envOrEmpty("APPDATA");
        if (!appData.empty()) return std::filesystem::path{appData} / app;
        return std::filesystem::path{"."} / app;
    }
    if (info.os == OperatingSystem::Android) {
        // An app's writable directory comes from the activity, not from a home directory, so the
        // native activity publishes it here before the engine asks.
        const std::string override = envOrEmpty("SAKURA_USER_DATA");
        if (!override.empty()) return std::filesystem::path{override} / app;
        return std::filesystem::path{"/data/local/tmp"} / app;
    }
    if (info.os == OperatingSystem::MacOS) {
        const std::string home = envOrEmpty("HOME");
        if (!home.empty()) return std::filesystem::path{home} / "Library" / "Application Support" / app;
        return std::filesystem::path{"."} / app;
    }
    const std::string xdg = envOrEmpty("XDG_DATA_HOME");
    if (!xdg.empty()) return std::filesystem::path{xdg} / app;
    const std::string home = envOrEmpty("HOME");
    if (!home.empty()) return std::filesystem::path{home} / ".local" / "share" / app;
    return std::filesystem::path{"."} / app;
}

std::vector<std::string> vulkanLoaderCandidates() {
    const PlatformInfo info = platformInfo();
    switch (info.os) {
        case OperatingSystem::Windows:
            // The vendor driver's loader, then the LunarG runtime's copy, then the SDK's (for a
            // developer running from a terminal that has VULKAN_SDK set).
            return {"vulkan-1.dll", "C:\\Windows\\System32\\vulkan-1.dll", "vulkan-1.dll"};
        case OperatingSystem::MacOS:
            // There is no system Vulkan: MoltenVK ships its own loader, under both the Vulkan and the
            // MoltenVK names depending on how it was built.
            return {"libvulkan.1.dylib", "libMoltenVK.dylib", "/usr/local/lib/libvulkan.1.dylib",
                    "/opt/homebrew/lib/libvulkan.1.dylib", "@executable_path/../Frameworks/libMoltenVK.dylib"};
        case OperatingSystem::Linux:
            return {"libvulkan.so.1", "libvulkan.so"};
        case OperatingSystem::Android:
            // Android has no ICD files: the platform loader finds the vendor driver itself.
            return {"libvulkan.so"};
        default:
            return {};
    }
}

std::vector<std::string> requiredVulkanInstanceExtensions() {
    std::vector<std::string> extensions;
#if defined(__APPLE__)
    // MoltenVK is a portability implementation, so the loader refuses to enumerate it unless the
    // application asks for it. Without these two the instance is created with zero devices.
    extensions.emplace_back("VK_KHR_portability_enumeration");
    extensions.emplace_back("VK_KHR_get_physical_device_properties2");
#endif
    return extensions;
}

bool vulkanLoaderAvailable() {
    for (const std::string& candidate : vulkanLoaderCandidates()) {
        SharedLibrary library;
        if (library.open(candidate)) {
            // A loader without vkGetInstanceProcAddr is not a loader.
            if (library.symbol("vkGetInstanceProcAddr") != nullptr || library.symbol("_vkGetInstanceProcAddr") != nullptr) {
                return true;
            }
        }
    }
    return false;
}

std::string platformSummary() {
    const PlatformInfo info = platformInfo();
    std::string summary = "SakuraEngine | " + info.osName + " " + info.archName + " (" + info.targetTriple + ") | " +
                          info.defaultRenderer;
    if (vulkanLoaderAvailable()) {
        summary += " | loader present";
    } else {
        summary += " | no Vulkan loader: software reference renderer only";
    }
    const auto assets = findAssetDirectory();
    summary += " | assets=" + (assets.empty() ? std::string{"<not found>"} : assets.string());
    return summary;
}

std::vector<DeploymentRequirement> deploymentChecklist() {
    const PlatformInfo info = platformInfo();
    std::vector<DeploymentRequirement> items;

    // Shared by all three: the shaders are compiled to SPIR-V at build time by glslc/glslangValidator
    // and shipped next to the binary, so they are a payload, not an embedded resource. That is a
    // deployment item on every platform, and a missing shaders/ directory is the most common way a
    // build "works on my machine" and dies on someone else's.
    items.push_back({"Assets", "assets/ and shaders/ must ship beside the binary (or $SAKURA_ASSET_DIR must be set)", true});

    switch (info.os) {
        case OperatingSystem::Windows:
            items.push_back({"Loader", "vulkan-1.dll: installed by current GPU drivers, otherwise ship the LunarG runtime", true});
            items.push_back({"Runtime", "MSVC redistributable (vcruntime140.dll, msvcp140.dll) or /MT static runtime", true});
            items.push_back({"Distribution", "ZIP of the build directory is enough; no installer, no registry keys", false});
            items.push_back({"Signing", "Authenticode signature before distribution, or SmartScreen will warn", false});
            break;
        case OperatingSystem::Android:
            items.push_back({"Loader", "libvulkan.so is part of the platform: no ICD files to ship", true});
            items.push_back({"Bundle", "assets/ live inside the APK and are extracted by the activity on first launch", true});
            items.push_back({"Signing", "release APKs need a signing config (debug signing is not distributable)", false});
            break;
        case OperatingSystem::Linux:
            items.push_back({"Loader", "libvulkan.so.1 (package libvulkan1) plus a vendor or Mesa ICD", true});
            items.push_back({"Runtime", "Build against an older glibc than the target (e.g. Ubuntu 22.04 baseline)", true});
            items.push_back({"Bundle", "$ORIGIN-relative RPATH so the binary finds its own libraries from any cwd", true});
            items.push_back({"Distribution", "tar.gz or AppImage with assets/, shaders/ and the binary in one tree", false});
            break;
        case OperatingSystem::MacOS:
            items.push_back({"Loader", "libMoltenVK.dylib shipped in Contents/Frameworks and loaded by the loader", true});
            items.push_back({"Loader", "VK_KHR_portability_enumeration requested at instance creation (else zero devices)", true});
            items.push_back({"Bundle", "Portable .app: Contents/MacOS/<bin>, Contents/Resources/assets, Contents/Frameworks", true});
            items.push_back({"Bundle", "Info.plist with CFBundleIdentifier, LSMinimumSystemVersion 11.0 and NSHighResolutionCapable", true});
            items.push_back({"Signing", "codesign with a hardened runtime, then notarytool + staple, or Gatekeeper blocks it", true});
            items.push_back({"Signing", "Notarisation is skipped only for a local unsigned build", false});
            break;
        default:
            break;
    }

    // Every desktop target of this engine renders with Vulkan; the software reference renderer exists
    // as a fallback and as the capture path, not as a shipping backend.
    items.push_back({"Runtime", "Vulkan 1.3 capable GPU; the software renderer is a fallback, not a backend", true});
    return items;
}

// ---------------------------------------------------------------------------------------------
// SharedLibrary
// ---------------------------------------------------------------------------------------------

SharedLibrary::~SharedLibrary() { close(); }

SharedLibrary::SharedLibrary(SharedLibrary&& other) noexcept
    : handle_(other.handle_), path_(std::move(other.path_)), lastError_(std::move(other.lastError_)) {
    other.handle_ = nullptr;
}

SharedLibrary& SharedLibrary::operator=(SharedLibrary&& other) noexcept {
    if (this != &other) {
        close();
        handle_ = other.handle_;
        path_ = std::move(other.path_);
        lastError_ = std::move(other.lastError_);
        other.handle_ = nullptr;
    }
    return *this;
}

bool SharedLibrary::open(std::string_view nameOrPath) {
    close();
    path_ = std::string{nameOrPath};
#if defined(_WIN32)
    const HMODULE handle = ::LoadLibraryA(path_.c_str());
    if (handle == nullptr) {
        lastError_ = "LoadLibrary failed for " + path_;
        return false;
    }
    handle_ = reinterpret_cast<void*>(handle);
#else
    void* handle = ::dlopen(path_.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        // dlerror() clears itself when read, so it is read exactly once.
        const char* reason = ::dlerror();
        lastError_ = (reason != nullptr) ? std::string{reason} : ("dlopen failed for " + path_);
        return false;
    }
    handle_ = handle;
#endif
    lastError_.clear();
    return true;
}

void SharedLibrary::close() {
#if defined(_WIN32)
    if (handle_ != nullptr) ::FreeLibrary(reinterpret_cast<HMODULE>(handle_));
#else
    if (handle_ != nullptr) ::dlclose(handle_);
#endif
    handle_ = nullptr;
}

void* SharedLibrary::symbol(std::string_view name) const {
    if (handle_ == nullptr) return nullptr;
    const std::string symbolName{name};
#if defined(_WIN32)
    return reinterpret_cast<void*>(::GetProcAddress(reinterpret_cast<HMODULE>(handle_), symbolName.c_str()));
#else
    return ::dlsym(handle_, symbolName.c_str());
#endif
}

} // namespace sakura::platform
