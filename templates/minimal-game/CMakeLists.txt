# MinimalGame -- a game built on SakuraEngine.
#
# One source tree, three desktop platforms, three packages. The engine is consumed as a subproject, so a
# copy of this directory plus a checkout of SakuraEngine is a complete, buildable game.
#
#   cmake --preset linux   && cmake --build --preset linux   && (cd build/linux && cpack)
#   cmake --preset windows && cmake --build --preset windows && (cd build/windows && cpack)
#   cmake --preset macos   && cmake --build --preset macos   && (cd build/macos && cpack)
#
# `-DSAKURA_ENGINE_DIR=<path>` points at the engine checkout; by default it is two directories up, which
# is where the engine keeps this template.

cmake_minimum_required(VERSION 3.22)
project(MinimalGame VERSION 0.1.0 LANGUAGES C CXX)

set(SAKURA_ENGINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH
    "Path to the SakuraEngine checkout this game is built against")

if(NOT EXISTS "${SAKURA_ENGINE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "No SakuraEngine checkout at '${SAKURA_ENGINE_DIR}'. Pass -DSAKURA_ENGINE_DIR=<path to SakuraEngine>.")
endif()

# A game needs the engine core and nothing else: no editor, no CLI, no test runner, no installer for the
# engine itself. Setting these before add_subdirectory means the engine's own defaults never build them.
set(SAKURA_BUILD_VULKAN_DEMO OFF CACHE BOOL "" FORCE)
set(SAKURA_BUILD_WALNUT_EDITOR OFF CACHE BOOL "" FORCE)
set(SAKURA_BUILD_STUDIO_CLI OFF CACHE BOOL "" FORCE)
set(SAKURA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SAKURA_ENABLE_PACKAGING OFF CACHE BOOL "" FORCE)

add_subdirectory("${SAKURA_ENGINE_DIR}" "${CMAKE_BINARY_DIR}/sakura-engine" EXCLUDE_FROM_ALL)

add_executable(MinimalGame src/main.cpp)
target_link_libraries(MinimalGame PRIVATE sakura_core)
target_compile_features(MinimalGame PRIVATE cxx_std_20)

# --- per-platform binary shape ----------------------------------------------------------------
if(WIN32)
    # A console program on purpose while you are developing: stdout is your log. Flip this to TRUE for a
    # windowed build, and give the process a message loop.
    set_target_properties(MinimalGame PROPERTIES WIN32_EXECUTABLE FALSE)
elseif(APPLE)
    # A real .app bundle, because that is the only thing a Mac user can double-click, and because asset
    # lookup has a bundle branch (<exe>/../Resources/assets).
    set_target_properties(MinimalGame PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "MinimalGame"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.example.minimalgame"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/MacOSXBundleInfo.plist.in")
endif()

# Put the binary (or the bundle) at the archive root, with assets beside it: the layout
# `sakura::platform::findAssetDirectory()` looks for first.
install(TARGETS MinimalGame
    RUNTIME DESTINATION "." BUNDLE DESTINATION "." COMPONENT Runtime)
install(DIRECTORY "${SAKURA_ENGINE_DIR}/assets/" DESTINATION "assets" COMPONENT Runtime OPTIONAL)
# The engine reads its default project data from a share directory on Linux; nothing here writes to it,
# but a game that does will want the same layout, so the checklist entry stays satisfied either way.

# --- per-platform packaging -------------------------------------------------------------------
# Same rule as the engine's own packaging: a tarball is the Linux norm, a zip is what Windows users
# expect to extract, and a zipped .app is a normal unsigned macOS distribution (a DMG only makes sense
# once the bundle is signed and notarised).
set(CPACK_PACKAGE_NAME "MinimalGame")
set(CPACK_PACKAGE_VENDOR "MinimalGame")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A game built on SakuraEngine")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/package")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
if(WIN32)
    set(CPACK_GENERATOR "ZIP")
    # Without this the zip only runs on a machine that already has Visual Studio's redistributable.
    if(MSVC)
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP FALSE)
        set(CMAKE_INSTALL_UCRT_LIBRARIES TRUE)
        include(InstallRequiredSystemLibraries)
    endif()
elseif(APPLE)
    set(CPACK_GENERATOR "ZIP")
else()
    set(CPACK_GENERATOR "TGZ")
endif()
include(CPack)
