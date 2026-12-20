cmake_minimum_required(VERSION 3.24)

project(SakuraEngine VERSION 0.1.0 LANGUAGES CXX C)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(SAKURA_TOP_LEVEL_DEFAULT ON)
else()
  set(SAKURA_TOP_LEVEL_DEFAULT OFF)
endif()

option(SAKURA_ENABLE_WINDOWING "Build the GLFW desktop window backend" ON)
option(SAKURA_BUILD_EXAMPLES "Build Sakura Engine examples" ${SAKURA_TOP_LEVEL_DEFAULT})
option(SAKURA_BUILD_TESTS "Build Sakura Engine tests" ${SAKURA_TOP_LEVEL_DEFAULT})
option(SAKURA_ENABLE_SANITIZERS "Enable address and undefined-behavior sanitizers" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(SakuraDependencies)
include(SakuraTarget)

if(SAKURA_BUILD_TESTS)
  enable_testing()
endif()

add_subdirectory(modules/core)
add_subdirectory(modules/renderer)
add_subdirectory(modules/scene)
add_subdirectory(modules/animation)
add_subdirectory(modules/vfx)
add_subdirectory(modules/physics)
add_subdirectory(modules/physics_scene)
add_subdirectory(modules/audio)
add_subdirectory(modules/audio_scene)
add_subdirectory(modules/renderer_scene)
add_subdirectory(modules/editor)
add_subdirectory(modules/gameplay)
add_subdirectory(modules/scripting)

if(SAKURA_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

if(SAKURA_BUILD_TESTS)
  add_subdirectory(tests)
endif()
