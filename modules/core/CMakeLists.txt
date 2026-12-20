add_library(SakuraCore
  src/application.cpp
  src/configuration.cpp
  src/input.cpp
  src/logging.cpp
  src/platform.cpp
  src/window.cpp
)
add_library(Sakura::Core ALIAS SakuraCore)

find_package(Threads REQUIRED)
target_link_libraries(SakuraCore PUBLIC Threads::Threads)

target_include_directories(SakuraCore
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraCore
  PUBLIC
    spdlog::spdlog
    nlohmann_json::nlohmann_json
)

if(SAKURA_ENABLE_WINDOWING)
  target_sources(SakuraCore PRIVATE src/glfw_window.cpp src/glfw_input.cpp)
  target_compile_definitions(SakuraCore PUBLIC SAKURA_HAS_GLFW=1)
  target_link_libraries(SakuraCore PUBLIC glfw)
endif()

sakura_configure_target(SakuraCore)
