# SakuraEngine -- platform configuration for the three desktop targets.
#
# Wicked Engine carries a Visual Studio solution for Windows, a CMake project for Linux and Xcode
# projects for macOS/iOS, and picks a different renderer on each (DX12 / Vulkan / Metal). SakuraEngine
# deliberately does not: one CMake project, one renderer (Vulkan 1.3), three deployment stories.
# Everything that differs between the targets lives in this file and in `src/platform/Platform.cpp`,
# so the rest of the build stays platform-neutral.
#
# Included from the top-level CMakeLists.txt right after project().

if(SAKURA_PLATFORM_CMAKE_INCLUDED)
    return()
endif()
set(SAKURA_PLATFORM_CMAKE_INCLUDED ON)

# ---------------------------------------------------------------------------------------------
# 1. Detect
# ---------------------------------------------------------------------------------------------
if(WIN32)
    set(SAKURA_PLATFORM_WINDOWS ON)
    set(SAKURA_PLATFORM_NAME "Windows")
elseif(ANDROID)
    set(SAKURA_PLATFORM_ANDROID ON)
    set(SAKURA_PLATFORM_NAME "Android")
elseif(APPLE)
    set(SAKURA_PLATFORM_MACOS ON)
    set(SAKURA_PLATFORM_NAME "macOS")
elseif(UNIX)
    set(SAKURA_PLATFORM_LINUX ON)
    set(SAKURA_PLATFORM_NAME "Linux")
else()
    message(FATAL_ERROR "SakuraEngine targets Windows, Linux, macOS and Android. '${CMAKE_SYSTEM_NAME}' is not one of them.")
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
        set(SAKURA_ARCH_NAME "arm64")
    else()
        set(SAKURA_ARCH_NAME "x86_64")
    endif()
else()
    set(SAKURA_ARCH_NAME "x86")
endif()

# The triple the platform layer reports, built here so the unit test can compare the build system's
# answer with the compiled-in one.
if(SAKURA_PLATFORM_WINDOWS)
    set(SAKURA_TARGET_TRIPLE "${SAKURA_ARCH_NAME}-windows-msvc")
elseif(SAKURA_PLATFORM_MACOS)
    set(SAKURA_TARGET_TRIPLE "${SAKURA_ARCH_NAME}-macos-none")
elseif(SAKURA_PLATFORM_ANDROID)
    set(SAKURA_TARGET_TRIPLE "${SAKURA_ARCH_NAME}-linux-android")
else()
    set(SAKURA_TARGET_TRIPLE "${SAKURA_ARCH_NAME}-linux-gnu")
endif()

message(STATUS "SakuraEngine platform: ${SAKURA_PLATFORM_NAME} (${SAKURA_TARGET_TRIPLE}), compiler ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")

# ---------------------------------------------------------------------------------------------
# 2. Deployment target / minimum versions
# ---------------------------------------------------------------------------------------------
# MoltenVK 1.2 needs macOS 11 for the Metal features the renderer uses; building for anything older
# links, but the instance creation path is not the one that was tested.
if(SAKURA_PLATFORM_MACOS AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
    message(STATUS "SakuraEngine: CMAKE_OSX_DEPLOYMENT_TARGET defaulted to 11.0 (MoltenVK minimum)")
endif()

# ---------------------------------------------------------------------------------------------
# 3. Per-platform compile/link policy
# ---------------------------------------------------------------------------------------------
function(sakura_apply_platform target)
    if(SAKURA_PLATFORM_WINDOWS)
        target_compile_definitions(${target} PRIVATE
            WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
        if(MSVC)
            target_compile_options(${target} PRIVATE /utf-8 /Zc:__cplusplus /EHsc)
        endif()
    elseif(SAKURA_PLATFORM_MACOS)
        target_compile_definitions(${target} PRIVATE SAKURA_PLATFORM_MACOS=1)
    else()
        target_compile_definitions(${target} PRIVATE SAKURA_PLATFORM_LINUX=1)
    endif()
    # The platform layer's own name, so a log line can never disagree with the build that produced it.
    target_compile_definitions(${target} PRIVATE "SAKURA_PLATFORM_NAME=\"${SAKURA_PLATFORM_NAME}\"")
endfunction()

# ---------------------------------------------------------------------------------------------
# 4. Bundles, RPATH and install layout
# ---------------------------------------------------------------------------------------------
# A shipped desktop build is one directory tree, identical in shape on all three platforms:
#
#   <root>/SakuraWalnutEditor[.exe]
#   <root>/assets/...
#   <root>/shaders/*.spv
#   <root>/lib/            (Linux/macOS when linking shared libraries)
#
# macOS wraps that tree in a .app, which is the one platform that insists on a bundle:
#   SakuraEngine.app/Contents/MacOS/SakuraWalnutEditor
#   SakuraEngine.app/Contents/Resources/assets
#   SakuraEngine.app/Contents/Frameworks/libMoltenVK.dylib
function(sakura_make_bundle target display_name bundle_id)
    if(SAKURA_PLATFORM_MACOS)
        set_target_properties(${target} PROPERTIES
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_BUNDLE_NAME "${display_name}"
            MACOSX_BUNDLE_GUI_IDENTIFIER "${bundle_id}"
            MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
            MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/MacOSXBundleInfo.plist.in")
    endif()
endfunction()

# $ORIGIN-relative RPATH so a Linux build finds its own libraries from any working directory, and
# @executable_path on macOS for the Frameworks directory. Without this the binary only runs from the
# build tree, which is the most common "it works here" failure for a portable build.
function(sakura_set_rpath target)
    if(SAKURA_PLATFORM_LINUX)
        set_target_properties(${target} PROPERTIES
            INSTALL_RPATH "$ORIGIN;$ORIGIN/../lib"
            BUILD_WITH_INSTALL_RPATH FALSE)
    elseif(SAKURA_PLATFORM_MACOS)
        set_target_properties(${target} PROPERTIES
            INSTALL_RPATH "@executable_path/../Frameworks"
            BUILD_WITH_INSTALL_RPATH FALSE)
    endif()
endfunction()

# ---------------------------------------------------------------------------------------------
# 5. Packaging (CPack)
# ---------------------------------------------------------------------------------------------
# The layout is a plain directory tree, so every platform's packager is "archive this tree":
# ZIP on Windows, TGZ on Linux, a drag-and-drop disk image on macOS. No installer, no registry.
function(sakura_configure_packaging)
    set(CPACK_PACKAGE_NAME "SakuraEngine")
    set(CPACK_PACKAGE_VENDOR "SakuraEngine")
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Anime 3D engine, editor and reference renderer (Vulkan 1.3)")
    if(SAKURA_PLATFORM_WINDOWS)
        set(CPACK_GENERATOR "ZIP")
    elseif(SAKURA_PLATFORM_MACOS)
        # A zipped .app is a normal macOS distribution. A DMG is the nicer artefact, but only once the
        # bundle is signed and notarised -- an unsigned disk image just teaches users to click through
        # Gatekeeper, and hdiutil in a headless runner is one more thing that can fail for no good reason.
        set(CPACK_GENERATOR "ZIP")
    else()
        set(CPACK_GENERATOR "TGZ")
    endif()
    # A Windows zip that omits the C++ runtime only runs on a machine that already has Visual Studio's
    # redistributable installed. InstallRequiredSystemLibraries copies the release CRT next to the
    # binaries so the archive is self-contained; it is a no-op off MSVC.
    if(MSVC)
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP FALSE)
        set(CMAKE_INSTALL_UCRT_LIBRARIES TRUE)
        include(InstallRequiredSystemLibraries)
    endif()
    # Same tree everywhere, so a support ticket reads the same on three platforms.
    set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/package")
    set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
    include(CPack)
endfunction()
