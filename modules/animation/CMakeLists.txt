add_library(SakuraAnimation
  src/animation.cpp
  src/skinning.cpp
  src/skeletal_animation.cpp
  src/animation_graph.cpp
)
add_library(Sakura::Animation ALIAS SakuraAnimation)

target_include_directories(SakuraAnimation
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraAnimation
  PUBLIC
    Sakura::Scene
    glm::glm
)
target_compile_features(SakuraAnimation PUBLIC cxx_std_20)
sakura_configure_target(SakuraAnimation)
