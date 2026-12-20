add_library(SakuraScene src/scene.cpp src/prefab.cpp)
add_library(Sakura::Scene ALIAS SakuraScene)

target_include_directories(SakuraScene
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraScene
  PUBLIC
    EnTT::EnTT
    glm::glm
    nlohmann_json::nlohmann_json
)
sakura_configure_target(SakuraScene)
