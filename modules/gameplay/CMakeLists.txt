add_library(SakuraGameplay src/movement.cpp)
add_library(Sakura::Gameplay ALIAS SakuraGameplay)

target_include_directories(SakuraGameplay
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraGameplay
  PUBLIC
    Sakura::Core
    Sakura::Scene
    glm::glm
)
target_compile_features(SakuraGameplay PUBLIC cxx_std_20)
sakura_configure_target(SakuraGameplay)
