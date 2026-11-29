cmake_minimum_required(VERSION 3.22)
project(SakuraEngine VERSION 0.3.0 LANGUAGES C CXX)

option(SAKURA_BUILD_VULKAN_DEMO "Build the interactive Vulkan anime-rendering demo" ON)
option(SAKURA_BUILD_STUDIO_CLI "Build the dependency-free multi-threaded C++20 reference renderer CLI" ON)
option(SAKURA_BUILD_WALNUT_EDITOR "Build the StudioCherno/Walnut Dear ImGui Docking Anime Editor" ON)
option(SAKURA_BUILD_TESTS "Build the core, Wicked-anime, VFX, Lua, Audio, Network, Packager & Walnut tests" ON)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

# Embedded Lua 5.4.7 VM (mirrors Wicked Engine's WickedEngine/LUA)
file(GLOB SAKURA_LUA_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua/*.c")
add_library(sakura_lua STATIC ${SAKURA_LUA_SOURCES})
target_include_directories(sakura_lua PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua")
if(UNIX AND NOT APPLE)
    target_compile_definitions(sakura_lua PRIVATE LUA_USE_POSIX)
endif()

# Core Engine + Wicked Anime + VRM Character Loader + Animation + VFX + ShaderGraph + Audio + Lua + Networking + Packager
add_library(sakura_core
    src/core/Math.cpp
    src/core/Scene.cpp
    src/anime/VrmCharacterAsset.cpp
    src/anime/WickedAnimeSystems.cpp
    src/anime/WickedAnimeRig.cpp
    src/engine/ECSAnimation.cpp
    src/engine/VFXSystem.cpp
    src/engine/ShaderGraph.cpp
    src/engine/AudioSystem.cpp
    src/engine/LuaScripting.cpp
    src/engine/Networking.cpp
    src/engine/AssetPackaging.cpp
    src/renderer/SoftwareRenderer.cpp
)
target_include_directories(sakura_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb"
)
target_link_libraries(sakura_core PUBLIC Threads::Threads sakura_lua)
if(UNIX)
    target_link_libraries(sakura_core PUBLIC m dl)
endif()
target_compile_features(sakura_core PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(sakura_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(sakura_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# StudioCherno/Walnut + Dear ImGui Docking Library & SakuraEditor
add_library(sakura_walnut STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/imgui_demo.cpp
    third_party/walnut/Walnut/Application.cpp
    third_party/walnut/Walnut/Image.cpp
    third_party/walnut/Walnut/Random.cpp
    third_party/walnut/Walnut/Input/Input.cpp
    src/editor/SakuraWalnutEditor.cpp
)
target_include_directories(sakura_walnut PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/walnut"
)
target_link_libraries(sakura_walnut PUBLIC sakura_core)

if(SAKURA_BUILD_WALNUT_EDITOR)
    add_executable(SakuraWalnutEditor src/editor/SakuraEditorMain.cpp)
    target_link_libraries(SakuraWalnutEditor PRIVATE sakura_walnut)
endif()

if(SAKURA_BUILD_STUDIO_CLI)
    add_executable(SakuraStudioCLI src/cli/SakuraStudioCLI.cpp)
    target_link_libraries(SakuraStudioCLI PRIVATE sakura_core)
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
    add_test(NAME sakura_core_tests COMMAND sakura_core_tests)
endif()

if(SAKURA_BUILD_VULKAN_DEMO)
    find_package(Vulkan QUIET)
    find_package(glfw3 3.3 CONFIG QUIET)

    if(Vulkan_FOUND AND (TARGET glfw OR TARGET glfw3::glfw))
        find_program(SAKURA_GLSLC NAMES glslc
            HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
        find_program(SAKURA_GLSLANG NAMES glslangValidator
            HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
        if(NOT SAKURA_GLSLC AND NOT SAKURA_GLSLANG)
            message(FATAL_ERROR "Vulkan and GLFW were found, but neither glslc nor glslangValidator is available. Install the Vulkan SDK or configure with -DSAKURA_BUILD_VULKAN_DEMO=OFF.")
        endif()

        file(GLOB SAKURA_SHADER_FILES CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert"
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag")
        set(SAKURA_SPIRV_FILES)
        foreach(SHADER ${SAKURA_SHADER_FILES})
            get_filename_component(SHADER_NAME ${SHADER} NAME)
            set(SPIRV "${CMAKE_CURRENT_BINARY_DIR}/shaders/${SHADER_NAME}.spv")
            if(SAKURA_GLSLC)
                add_custom_command(OUTPUT "${SPIRV}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
                    COMMAND "${SAKURA_GLSLC}" --target-env=vulkan1.2 -O "${SHADER}" -o "${SPIRV}"
                    DEPENDS "${SHADER}"
                    VERBATIM)
            else()
                add_custom_command(OUTPUT "${SPIRV}"
                    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
                    COMMAND "${SAKURA_GLSLANG}" -V --target-env vulkan1.2 "${SHADER}" -o "${SPIRV}"
                    DEPENDS "${SHADER}"
                    VERBATIM)
            endif()
            list(APPEND SAKURA_SPIRV_FILES "${SPIRV}")
        endforeach()
        add_custom_target(sakura_shaders ALL DEPENDS ${SAKURA_SPIRV_FILES})

        add_executable(SakuraEngine
            src/main.cpp
            src/vulkan/VulkanRenderer.cpp
        )
        target_include_directories(SakuraEngine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
        target_link_libraries(SakuraEngine PRIVATE sakura_core Vulkan::Vulkan)
        if(TARGET glfw)
            target_link_libraries(SakuraEngine PRIVATE glfw)
        else()
            target_link_libraries(SakuraEngine PRIVATE glfw3::glfw)
        endif()
        target_compile_definitions(SakuraEngine PRIVATE
            "SAKURA_SHADER_DIR=\"${CMAKE_CURRENT_BINARY_DIR}/shaders\""
            "SAKURA_WINDOW_TITLE=\"SakuraEngine Anime Rendering Lab\"")
        if(MSVC)
            target_compile_options(SakuraEngine PRIVATE /W4 /permissive-)
        else()
            target_compile_options(SakuraEngine PRIVATE -Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
        endif()
        add_dependencies(SakuraEngine sakura_shaders)
    else()
        message(WARNING "Vulkan SDK and/or GLFW 3.3 was not found. The interactive Vulkan demo is skipped; sakura_core, SakuraWalnutEditor, SakuraStudioCLI, and tests remain available.")
    endif()
endif()
