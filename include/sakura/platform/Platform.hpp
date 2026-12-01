// SakuraEngine -- platform layer: the three desktop targets, and what shipping on each one actually
// requires.
//
// The engine's renderer is Vulkan 1.3 on all three platforms. That is one API, but it is *not* one
// deployment story:
//
//   Windows  -- the loader is `vulkan-1.dll`. Either the GPU driver installs it (every current
//               vendor driver does) or the LunarG runtime does. The rest of the story is the MSVC
//               redistributable and a flat directory next to the .exe.
//   Linux    -- `libvulkan.so.1` is a package (`libvulkan1` + a mesa/vendor ICD), the asset and shader
//               directories must be found relative to the binary ($ORIGIN), and the binary has to be
//               built against an older glibc than the one it ships on.
//   macOS    -- there is no native Vulkan. Vulkan runs on Metal through **MoltenVK**, which needs
//               `VK_KHR_portability_enumeration` at instance creation, a `libMoltenVK.dylib`, a
//               portable (single-file) `.app` layout, an `Info.plist` with `LSMinimumSystemVersion`,
//               a hardened-runtime signature and notarisation to run on another Mac at all.
//
// Wicked Engine solves the same problem with three backends (DX12 / Vulkan / Metal) and per-platform
// project files. This engine has one backend and one build system, so the differences are carried here
// as data: `deploymentChecklist()` is what a packaging script (and a human) has to satisfy, and it is
// unit-tested so the list cannot quietly rot as platforms change.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace sakura::platform {

enum class OperatingSystem : std::uint8_t { Windows, Linux, MacOS, Android, Unknown };

enum class Architecture : std::uint8_t { X86_64, Arm64, X86, Unknown };

struct PlatformInfo {
    OperatingSystem os = OperatingSystem::Unknown;
    Architecture arch = Architecture::Unknown;
    std::string osName;      // "Windows", "Linux", "macOS", "Android"
    std::string archName;    // "x86_64", "arm64", "x86"
    std::string targetTriple; // "x86_64-windows-msvc", "x86_64-linux-gnu", "arm64-macos-none"
    std::string executableSuffix; // ".exe" on Windows, empty elsewhere
    std::string dynamicLibrarySuffix; // ".dll", ".so", ".dylib"
    std::string dynamicLibraryPrefix; // "" on Windows, "lib" elsewhere
    std::string defaultRenderer;      // what the engine renders with out of the box
    bool isDesktop = false;           // Windows / Linux / macOS
};

// The platform this binary was compiled for. Compile-time, not a runtime probe: a build that claims
// Windows must have been built by MSVC/clang-cl, and a macOS build has to carry the Apple framework
// paths -- so the answer is decided when the object file is made.
PlatformInfo platformInfo() noexcept;

// `libfoo.so` / `foo.dll` / `libfoo.dylib`.
std::string sharedLibraryName(std::string_view baseName) noexcept;

// Full path of the running executable, with the platform's own API and a `/proc` fallback on Linux.
// Empty when it cannot be determined (which the tests treat as acceptable on exotic sandboxes).
std::filesystem::path executablePath();

// Directory holding the executable.
std::filesystem::path executableDirectory();

// Where to look for `assets/` and `shaders/`, most specific first. The order is the contract used by
// the editor captures and by the Vulkan demo:
//   1. $SAKURA_ASSET_DIR                     (explicit override, used by tests and CI)
//   2. <exe>/assets                          (a portable/zip deployment)
//   3. <exe>/../Resources/assets             (inside a macOS .app bundle)
//   4. <exe>/../../share/sakura/assets       (Linux FHS install: /usr/bin -> /usr/share/sakura)
//   5. <cwd>/assets                          (a developer running from the repo root)
//   6. each ancestor of the executable directory, up to 4 levels ("build/<preset>/<bin>" -> repo)
//   7. each ancestor of the working directory, up to 2 levels
//
// A candidate only counts as *the* assets directory when it contains the engine's marker directories
// (`fonts/` and `ui/`), so a stray empty `assets` left behind by a tool cannot shadow the real tree.
std::vector<std::filesystem::path> assetSearchPaths();

// The first candidate that exists and carries the engine's marker directories; otherwise the first
// existing candidate; otherwise empty.
std::filesystem::path findAssetDirectory();

// Read-only product data: %APPDATA%\<app>, ~/Library/Application Support/<app>,
// $XDG_DATA_HOME/<app> (~/.local/share/<app>). Created on first use by the caller, not here.
std::filesystem::path userDataDirectory(std::string_view appName = "SakuraEngine");

// Candidate files the Vulkan loader can be resolved from, in the order a dynamic loader would try
// them. On macOS MoltenVK first, because there is no system Vulkan.
std::vector<std::string> vulkanLoaderCandidates();

// Instance extensions the platform requires *beyond* the surface extensions the window system
// provides. Apple: VK_KHR_portability_enumeration (plus the properties-2 extension MoltenVK wants),
// and VK_KHR_portability_subset is a device extension, not an instance one.
std::vector<std::string> requiredVulkanInstanceExtensions();

// True when the platform's Vulkan loader can be opened. On a machine with no Vulkan runtime this is
// false and the software reference renderer is the only renderer -- which is exactly the situation in
// this repository's CI.
bool vulkanLoaderAvailable();

// One line describing this build for logs and crash reports:
// "SakuraEngine 0.10.9 | linux x86_64 | vulkan 1.3 | loader libvulkan.so.1 | assets=<path>"
std::string platformSummary();

// A deployment checklist item: what a shippable build needs that the compiler will not tell you.
struct DeploymentRequirement {
    std::string area;      // "Loader", "Assets", "Signing", "Bundle", "Runtime", "Distribution"
    std::string detail;    // human-readable requirement
    bool required = true;  // false = strongly recommended (e.g. notarisation for a local build)
};

// Everything the platform needs for a distributable build. Tested, so it cannot silently rot.
std::vector<DeploymentRequirement> deploymentChecklist();

// Minimal dynamic library handle: the three platforms' APIs behind one type, so plugins and the
// loader probe do not need #ifdefs at every call site.
class SharedLibrary {
public:
    SharedLibrary() = default;
    ~SharedLibrary();
    SharedLibrary(const SharedLibrary&) = delete;
    SharedLibrary& operator=(const SharedLibrary&) = delete;
    SharedLibrary(SharedLibrary&& other) noexcept;
    SharedLibrary& operator=(SharedLibrary&& other) noexcept;

    // Opens by name (`libvulkan.so.1`) or by path. On Apple, "libvulkan.1.dylib" resolves to
    // MoltenVK's shipped name, which is why the candidate list has both.
    bool open(std::string_view nameOrPath);
    void close();
    bool isOpen() const noexcept { return handle_ != nullptr; }

    // nullptr when the library does not export the symbol.
    void* symbol(std::string_view name) const;

    std::string lastError() const { return lastError_; }
    const std::string& path() const noexcept { return path_; }

private:
    void* handle_ = nullptr;
    std::string path_;
    std::string lastError_;
};

} // namespace sakura::platform
