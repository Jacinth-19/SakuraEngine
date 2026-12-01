cmake_minimum_required(VERSION 3.22)
project(SakuraEngine VERSION 0.10.10 LANGUAGES C CXX)

# Windows / Linux / macOS: one project, one renderer (Vulkan 1.3), three deployment stories.
# Everything platform-specific lives in cmake/SakuraPlatform.cmake and src/platform/Platform.cpp.
include(cmake/SakuraPlatform.cmake)

option(SAKURA_BUILD_VULKAN_DEMO "Build the interactive Vulkan anime-rendering demo" ON)
option(SAKURA_BUILD_STUDIO_CLI "Build the multi-threaded C++20 reference renderer & showcase CLI" ON)
option(SAKURA_BUILD_WALNUT_EDITOR "Build the StudioCherno/Walnut Dear ImGui Docking Anime Editor" ON)
option(SAKURA_BUILD_TESTS "Build the full engine, Jolt, RmlUi, BVH, NavMesh, Audio, Netcode & Walnut tests" ON)
option(SAKURA_ENABLE_PACKAGING "Configure CPack for a shippable build (ZIP / TGZ / DragNDrop)" OFF)
option(SAKURA_STATIC_RUNTIME "Link the C++ runtime statically (Windows: /MT, Linux/macOS: -static-libstdc++)" OFF)

# Android is a different product, not a desktop build with a different flag: there is no editor, no
# CLI, no test runner and no installer, and the deliverable is one shared library inside an APK. The
# engine core, its systems and the CPU reference renderer are the same code.
if(CMAKE_SYSTEM_NAME STREQUAL "Android")
    set(SAKURA_ANDROID_BUILD ON)
    set(SAKURA_BUILD_VULKAN_DEMO OFF)
    set(SAKURA_BUILD_WALNUT_EDITOR OFF)
    set(SAKURA_BUILD_STUDIO_CLI OFF)
    set(SAKURA_BUILD_TESTS OFF)
    set(SAKURA_ENABLE_PACKAGING OFF)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    # volk defines its Android-surface entry point in the translation unit that carries
    # VOLK_IMPLEMENTATION, and only when this macro is visible there. Setting it per-target would leave
    # vkCreateAndroidSurfaceKHR undefined at link time, so it is set for the whole Android build.
    add_compile_definitions(VK_USE_PLATFORM_ANDROID_KHR=1)
    message(STATUS "SakuraEngine: Android build -- engine core + native activity, desktop apps off")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

# One C++ runtime for the whole tree. Vendored projects (Jolt in particular) default to the static
# MSVC runtime, which produces objects that demand libcpmt.lib; linking those next to our /MD
# objects is LNK2038 "RuntimeLibrary mismatch" at the very end of the build. Fix it before any
# add_subdirectory so every target inherits the same choice.
if(MSVC)
    if(SAKURA_STATIC_RUNTIME)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    else()
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    endif()
endif()

# 1. Embedded Lua 5.4.7 VM (mirrors Wicked Engine's WickedEngine/LUA)
file(GLOB SAKURA_LUA_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua/*.c")
add_library(sakura_lua STATIC ${SAKURA_LUA_SOURCES})
target_include_directories(sakura_lua PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua")
if(UNIX AND NOT APPLE)
    target_compile_definitions(sakura_lua PRIVATE LUA_USE_POSIX)
endif()

# 2. Vendored Jolt Physics v5 (Unity-built for fast compilation, matching C++20 RTTI/Exceptions ABI)
set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
set(TARGET_SAMPLES OFF CACHE BOOL "" FORCE)
set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(FLOATING_POINT_EXCEPTIONS_ENABLED OFF CACHE BOOL "" FORCE)
set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
# Jolt's own Vulkan compute pipeline compiles HLSL with `dxc`, which only ships with the Vulkan SDK
# (or a Windows DXC install). The engine never drives Jolt's GPU compute — physics here is CPU-side —
# so requesting it only adds a build dependency that fails on any machine without dxc. CPU compute
# stays available.
set(JPH_USE_VK OFF CACHE BOOL "Jolt's Vulkan compute needs dxc; the engine uses CPU physics" FORCE)
# Same story on Apple: JPH_USE_MTL pulls Jolt's Metal compute driver into the unity build, where
# Foundation.h (Objective-C) is parsed as C++ and dies with "unknown type name 'NSString'" under
# Xcode 26. Unreal-class physics does not need Jolt's GPU compute here either.
set(JPH_USE_MTL OFF CACHE BOOL "Jolt's Metal compute is not used; it also breaks the unity build" FORCE)
# Follow SAKURA_STATIC_RUNTIME: Jolt must pick the same runtime as everything else or the link
# fails with LNK2038 (that mismatch is exactly what the first Windows CI run reported).
set(USE_STATIC_MSVC_RUNTIME_LIBRARY ${SAKURA_STATIC_RUNTIME} CACHE BOOL "" FORCE)
add_subdirectory(third_party/JoltPhysics/Build EXCLUDE_FROM_ALL)
set_target_properties(Jolt PROPERTIES UNITY_BUILD ON)

# 3. Vendored RmlUi 6.2 Core (HTML/CSS Layout + Reactive DataModel, backed by custom stb_truetype FontEngineInterface)
set(RMLUI_FONT_ENGINE "none" CACHE STRING "" FORCE)
set(RMLUI_SAMPLES OFF CACHE BOOL "" FORCE)
set(RMLUI_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(RMLUI_THIRDPARTY_CONTAINERS OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/RmlUi EXCLUDE_FROM_ALL)
set_target_properties(rmlui_core PROPERTIES UNITY_BUILD OFF)

# 3b. Vendored yaml-cpp 0.8.0 (YAML Serialization for Dialogue Graphs, ShaderGraphs, Timelines & Configs)
file(GLOB_RECURSE SAKURA_YAML_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/yaml-cpp/src/*.cpp")
add_library(sakura_yaml STATIC ${SAKURA_YAML_SOURCES})
target_include_directories(sakura_yaml PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/yaml-cpp/include")
target_compile_definitions(sakura_yaml PUBLIC YAML_CPP_STATIC_DEFINE)
set_target_properties(sakura_yaml PROPERTIES UNITY_BUILD ON)


# 3d. Vendored bc7enc_rdo (Richard Geldreich) -- BC1/BC7 encoders, RDO BC7 encoder and a
#     BC7 decoder used by the texture import pipeline and by its round-trip tests.
add_library(sakura_bc7enc STATIC
    third_party/bc7enc_rdo/bc7enc.cpp
    third_party/bc7enc_rdo/bc7decomp.cpp
    third_party/bc7enc_rdo/bc7decomp_ref.cpp
    third_party/bc7enc_rdo/rgbcx.cpp
    third_party/bc7enc_rdo/rdo_bc_encoder.cpp
    third_party/bc7enc_rdo/utils.cpp
    third_party/bc7enc_rdo/ert.cpp
    third_party/bc7enc_rdo/lodepng.cpp)
target_include_directories(sakura_bc7enc PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/bc7enc_rdo")
target_compile_definitions(sakura_bc7enc PUBLIC BC7ENC_RDO_ENABLED=1)
# Third-party code uses anonymous structs and other extensions the engine itself forbids.
target_compile_options(sakura_bc7enc PUBLIC $<$<CXX_COMPILER_ID:GNU,Clang>:-Wno-pedantic>)
if(NOT MSVC)
    target_compile_options(sakura_bc7enc PRIVATE -w)
endif()

# 3e. Vendored VulkanMemoryAllocator 3.2.1 (header-only, compiled by src/vulkan/VmaImplementation.cpp)
add_library(sakura_vma INTERFACE)
target_include_directories(sakura_vma INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/VulkanMemoryAllocator/include")

# 3c. Vendored Tracy Profiler v0.11.1 (On-Demand Socket Telemetry + Scoped Frame Zones)
#
# Not on Android. Tracy's client opens a listening socket from a static constructor and calls exit(1)
# when it cannot reach a server; an Android app may not open that socket, so the process ended with
# status 1 inside dlopen(), before a single line of engine code ran or could be logged. With no
# TRACY_ENABLE, the ZoneScoped macros in the engine compile to nothing and no client is linked.
if(SAKURA_ANDROID_BUILD)
    add_library(sakura_tracy INTERFACE)
    target_include_directories(sakura_tracy INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tracy/public")
    message(STATUS "SakuraEngine: Tracy profiling off on Android -- its client exits the process when it cannot reach a server")
else()
    add_library(sakura_tracy STATIC third_party/tracy/public/TracyClient.cpp)
    target_include_directories(sakura_tracy PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tracy/public")
    target_compile_definitions(sakura_tracy PUBLIC TRACY_ENABLE TRACY_ON_DEMAND TRACY_NO_BROADCAST)
    if(UNIX)
        target_link_libraries(sakura_tracy PUBLIC Threads::Threads dl)
    endif()
endif()

# 4. Core Production Anime Engine Library
add_library(sakura_core
    src/core/Math.cpp
    src/platform/Platform.cpp
    src/core/GpuMemoryModel.cpp
    src/core/Scene.cpp
    src/anime/VrmCharacterAsset.cpp
    src/anime/HairCardsAndJiggle.cpp
    src/anime/WickedAnimeSystems.cpp
    src/anime/WickedAnimeRig.cpp
    src/anime/AnimeDeepPipeline.cpp
    src/engine/ECSAnimation.cpp
    src/engine/VFXSystem.cpp
    src/engine/ShaderGraph.cpp
    src/engine/ProfilerYaml.cpp
    src/engine/DialogueSystem.cpp
    src/engine/AudioSystem.cpp
    src/engine/AudioDeviceOgg.cpp
    src/engine/LuaScripting.cpp
    src/engine/Networking.cpp
    src/engine/AssetPackaging.cpp
    src/engine/BindlessRayTracing.cpp
    src/engine/GpuModernRendering.cpp
    src/engine/JoltPhysicsSystem.cpp
    src/engine/WorldTerrainStreaming.cpp
    src/engine/AnimStateMachine.cpp
    src/engine/NavMeshAI.cpp
    src/engine/RmlUiSystem.cpp
    src/engine/RmlGameUiSuite.cpp
    src/engine/GameplayInput.cpp
    src/engine/CombatAndCamera.cpp
    src/engine/GameFlowAndPrefabs.cpp
    src/engine/VfxSpritesAndSunFlare.cpp
    src/engine/GtaNpcCrashAndPlatform.cpp
    src/engine/BinaryContainerWriter.cpp
    src/engine/SmtpMailTransport.cpp
    src/engine/TextureImport.cpp
    src/engine/Sha1.cpp
    src/engine/LiveUpdateMounts.cpp
    src/engine/TextureUpload.cpp
    src/engine/UiSpriteBakery.cpp
    src/engine/NetworkSession.cpp
    src/engine/DeepeningSystems.cpp
    src/engine/SimulationSystems.cpp
    src/editor/ScatterAndHistory.cpp
    src/renderer/PostProcessStack.cpp
    src/engine/AdaptiveQuality.cpp
    src/editor/ViewportGizmoUndo.cpp
    src/engine/SimulationBinding.cpp
    src/renderer/SurfaceLibrary.cpp
    src/renderer/AnimeSky.cpp
    src/renderer/ProceduralMeshes.cpp
    src/renderer/Volumetrics.cpp
    src/renderer/SoftwareRenderer.cpp
    src/vulkan/Vulkan13ModernRHI.cpp
)
target_include_directories(sakura_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Vulkan-Headers/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/volk"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniaudio"
)
target_link_libraries(sakura_core PUBLIC
    sakura_bc7enc
    Threads::Threads
    sakura_lua
    sakura_yaml
    sakura_tracy
    Jolt
    RmlUi::Core
)
if(UNIX)
    target_link_libraries(sakura_core PUBLIC m dl)
endif()
if(WIN32)
    # Winsock2 is an imported library on Windows; the UDP transport (Networking / NetworkSession)
    # will not link without it.
    target_link_libraries(sakura_core PUBLIC ws2_32)
    target_compile_definitions(sakura_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
target_compile_features(sakura_core PUBLIC cxx_std_20)
sakura_apply_platform(sakura_core)
if(SAKURA_STATIC_RUNTIME)
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    else()
        add_link_options(-static-libstdc++ -static-libgcc)
    endif()
endif()
if(MSVC)
    target_compile_options(sakura_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(sakura_core PRIVATE -Wall -Wextra -Wpedantic)
    set_source_files_properties(
        src/engine/AudioDeviceOgg.cpp
        src/engine/RmlUiSystem.cpp
        src/engine/RmlGameUiSuite.cpp
        PROPERTIES COMPILE_FLAGS "-Wno-unused-parameter -Wno-unused-function -Wno-sign-compare -Wno-missing-field-initializers -Wno-pedantic"
    )
endif()

# 5. StudioCherno/Walnut + Dear ImGui Docking + ImNodes Library & SakuraEditor
add_library(sakura_walnut STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/imgui_demo.cpp
    third_party/imnodes/imnodes.cpp
    third_party/walnut/Walnut/Application.cpp
    third_party/walnut/Walnut/Image.cpp
    third_party/walnut/Walnut/Random.cpp
    third_party/walnut/Walnut/Input/Input.cpp
    src/editor/SakuraWalnutEditor.cpp
    src/editor/HairAndQualityLabPanels.cpp
)
target_include_directories(sakura_walnut PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imnodes"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/walnut"
)
target_link_libraries(sakura_walnut PUBLIC sakura_core)

if(SAKURA_BUILD_WALNUT_EDITOR)
    add_executable(SakuraWalnutEditor src/editor/SakuraEditorMain.cpp)
    target_link_libraries(SakuraWalnutEditor PRIVATE sakura_walnut)
    sakura_apply_platform(SakuraWalnutEditor)
    sakura_set_rpath(SakuraWalnutEditor)
    sakura_make_bundle(SakuraWalnutEditor "Sakura Studio" "dev.sakura.engine.studio")
endif()

if(SAKURA_BUILD_STUDIO_CLI)
    add_executable(SakuraStudioCLI src/cli/SakuraStudioCLI.cpp)
    target_link_libraries(SakuraStudioCLI PRIVATE sakura_core)
    sakura_apply_platform(SakuraStudioCLI)
    sakura_set_rpath(SakuraStudioCLI)
    if(MSVC)
        target_compile_options(SakuraStudioCLI PRIVATE /W4 /permissive-)
    else()
        target_compile_options(SakuraStudioCLI PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(SAKURA_BUILD_TESTS)
    enable_testing()
    add_executable(sakura_core_tests tests/CoreTests.cpp)
    target_link_libraries(sakura_core_tests PRIVATE sakura_walnut sakura_core)
    if(MSVC)
        # MSVC gives a thread 1 MB of stack by default where Linux gives 8 MB. A test suite that is
        # comfortable on Linux can run out of stack here, and the symptom is a bare
        # 0xC0000409 (STATUS_STACK_BUFFER_OVERRUN) with no message. Ask for the Linux-sized stack.
        target_link_options(sakura_core_tests PRIVATE "/STACK:8388608")
    endif()
    add_test(NAME sakura_core_tests COMMAND sakura_core_tests)
endif()

if(SAKURA_BUILD_VULKAN_DEMO)
    find_package(glfw3 3.3 CONFIG QUIET)
    find_program(SAKURA_GLSLC NAMES glslc
        HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
    find_program(SAKURA_GLSLANG NAMES glslangValidator
        HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")

    if((TARGET glfw OR TARGET glfw3::glfw) AND (SAKURA_GLSLC OR SAKURA_GLSLANG))
        file(GLOB SAKURA_SHADER_FILES CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert"
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag"
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.comp"
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.task"
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.mesh")
        set(SAKURA_SPIRV_FILES)
        foreach(SHADER ${SAKURA_SHADER_FILES})
            get_filename_component(SHADER_NAME ${SHADER} NAME)
            set(SPIRV "${CMAKE_CURRENT_BINARY_DIR}/shaders/${SHADER_NAME}.spv")
            if(SAKURA_GLSLC)
                add_custom_command(OUTPUT "${SPIRV}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
                    COMMAND "${SAKURA_GLSLC}" --target-env=vulkan1.3 -O "${SHADER}" -o "${SPIRV}"
                    DEPENDS "${SHADER}"
                    VERBATIM)
            else()
                add_custom_command(OUTPUT "${SPIRV}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
                    COMMAND "${SAKURA_GLSLANG}" -V --target-env vulkan1.3 "${SHADER}" -o "${SPIRV}"
                    DEPENDS "${SHADER}"
                    VERBATIM)
            endif()
            list(APPEND SAKURA_SPIRV_FILES "${SPIRV}")
        endforeach()
        add_custom_target(sakura_shaders ALL DEPENDS ${SAKURA_SPIRV_FILES})

        add_executable(SakuraEngine
            src/main.cpp
            src/vulkan/VulkanRenderer.cpp
            src/vulkan/GpuMemoryAllocator.cpp
            src/vulkan/VmaImplementation.cpp
        )
        target_link_libraries(SakuraEngine PRIVATE sakura_vma)
        target_include_directories(SakuraEngine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
        target_link_libraries(SakuraEngine PRIVATE sakura_core)
        if(TARGET glfw)
            target_link_libraries(SakuraEngine PRIVATE glfw)
        else()
            target_link_libraries(SakuraEngine PRIVATE glfw3::glfw)
        endif()
        target_compile_definitions(SakuraEngine PRIVATE
            "SAKURA_SHADER_DIR=\"${CMAKE_CURRENT_BINARY_DIR}/shaders\""
            "SAKURA_WINDOW_TITLE=\"SakuraEngine Vulkan 1.3 Anime Rendering Lab\"")
        if(MSVC)
            target_compile_options(SakuraEngine PRIVATE /W4 /permissive-)
        else()
            target_compile_options(SakuraEngine PRIVATE -Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
        endif()
        add_dependencies(SakuraEngine sakura_shaders)
    else()
        # Headless CI / sandbox path: still compile VulkanRenderer.cpp as an OBJECT library against
        # vendored Khronos Vulkan-Headers 1.3 + volk to guarantee strict C++20 RHI type-safety.
        add_library(sakura_vulkan13_rhi_obj OBJECT
            src/vulkan/VulkanRenderer.cpp
            src/vulkan/GpuMemoryAllocator.cpp
            src/vulkan/VmaImplementation.cpp)
        target_include_directories(sakura_vulkan13_rhi_obj PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${CMAKE_CURRENT_SOURCE_DIR}/third_party/glfw_stub
            ${CMAKE_CURRENT_SOURCE_DIR}/third_party/VulkanMemoryAllocator/include)
        target_link_libraries(sakura_vulkan13_rhi_obj PRIVATE sakura_vma)
        target_link_libraries(sakura_vulkan13_rhi_obj PRIVATE sakura_core)
        if(MSVC)
            target_compile_options(sakura_vulkan13_rhi_obj PRIVATE /W4 /permissive-)
        else()
            target_compile_options(sakura_vulkan13_rhi_obj PRIVATE -Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
        endif()
        message(STATUS "GLFW 3.3 / glslc not found: compiling VulkanRenderer.cpp via sakura_vulkan13_rhi_obj + volk 1.3; SakuraWalnutEditor, SakuraStudioCLI, and tests remain active.")
    endif()
endif()

# ---------------------------------------------------------------------------------------------
# Android: one shared library whose name the manifest names (android.app.lib_name), plus the NDK's
# own native_app_glue. `android/` is a two-file Gradle project that drives this file; see
# docs/PLATFORM_DEPLOYMENT.md for the commands and for what the APK does and does not contain.
# ---------------------------------------------------------------------------------------------
if(SAKURA_ANDROID_BUILD)
    if(DEFINED CMAKE_ANDROID_NDK AND NOT "${CMAKE_ANDROID_NDK}" STREQUAL "")
        set(SAKURA_NDK_ROOT "${CMAKE_ANDROID_NDK}")
    elseif(DEFINED ANDROID_NDK AND NOT "${ANDROID_NDK}" STREQUAL "")
        set(SAKURA_NDK_ROOT "${ANDROID_NDK}")
    else()
        set(SAKURA_NDK_ROOT "$ENV{ANDROID_NDK_HOME}")
    endif()
    if(NOT EXISTS "${SAKURA_NDK_ROOT}/sources/android/native_app_glue/android_native_app_glue.c")
        message(FATAL_ERROR
            "Android build needs the NDK's native_app_glue. Set ANDROID_NDK_HOME (looked in '${SAKURA_NDK_ROOT}').")
    endif()
    add_library(sakura_android SHARED
        src/android/AndroidApp.cpp
        src/android/AndroidVulkanPresenter.cpp
        "${SAKURA_NDK_ROOT}/sources/android/native_app_glue/android_native_app_glue.c")
    target_include_directories(sakura_android PRIVATE
        "${SAKURA_NDK_ROOT}/sources/android/native_app_glue"
        "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_link_libraries(sakura_android PRIVATE sakura_core android log)
    target_compile_features(sakura_android PRIVATE cxx_std_20)
    # vkCreateAndroidSurfaceKHR and VkAndroidSurfaceCreateInfoKHR only exist when the platform macro is
    # set before <vulkan/vulkan.h>/<volk.h>. Without it the surface path silently has no entry point.
    target_compile_definitions(sakura_android PRIVATE VK_USE_PLATFORM_ANDROID_KHR=1)
    # The platform constructs the activity, so the entry point has to survive --gc-sections.
    # Both of these are looked up by the platform/glue rather than referenced from here. Naming them as
    # undefined makes the link fail if they are missing, instead of producing a library that only fails
    # on a device.
    target_link_options(sakura_android PRIVATE "-u ANativeActivity_onCreate" "-u android_main")
    message(STATUS "SakuraEngine: Android target sakura_android (ABI ${CMAKE_ANDROID_ARCH_ABI})")
endif()

# ---------------------------------------------------------------------------------------------
# Install layout and packaging (all three platforms): one tree with the binaries, assets and SPIR-V.
# `cmake --install build --prefix dist` produces exactly what CPack archives.
# ---------------------------------------------------------------------------------------------
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets/" DESTINATION "assets" OPTIONAL)
if(SAKURA_GLSLC OR SAKURA_GLSLANG)
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/shaders/" DESTINATION "shaders" OPTIONAL)
endif()
if(SAKURA_BUILD_WALNUT_EDITOR)
    install(TARGETS SakuraWalnutEditor
        RUNTIME DESTINATION "." BUNDLE DESTINATION "." COMPONENT Runtime)
endif()
if(SAKURA_BUILD_STUDIO_CLI)
    install(TARGETS SakuraStudioCLI RUNTIME DESTINATION "." COMPONENT Runtime)
endif()

if(SAKURA_ENABLE_PACKAGING)
    sakura_configure_packaging()
endif()
