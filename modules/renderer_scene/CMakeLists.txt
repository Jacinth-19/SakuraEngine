add_library(SakuraRendererScene src/scene_renderer.cpp)
add_library(Sakura::RendererScene ALIAS SakuraRendererScene)

target_include_directories(SakuraRendererScene
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraRendererScene
  PUBLIC
    Sakura::Renderer
    Sakura::Scene
    Sakura::Animation
    glm::glm
)
target_compile_features(SakuraRendererScene PUBLIC cxx_std_20)
sakura_configure_target(SakuraRendererScene)
