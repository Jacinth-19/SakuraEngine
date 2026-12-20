add_library(SakuraPhysicsScene src/scene_physics.cpp)
add_library(Sakura::PhysicsScene ALIAS SakuraPhysicsScene)

target_include_directories(SakuraPhysicsScene
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraPhysicsScene
  PUBLIC
    Sakura::Physics
    Sakura::Scene
    glm::glm
)
target_compile_features(SakuraPhysicsScene PUBLIC cxx_std_20)
sakura_configure_target(SakuraPhysicsScene)
