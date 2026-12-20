add_library(SakuraEditor src/editor.cpp)
add_library(Sakura::Editor ALIAS SakuraEditor)

target_include_directories(SakuraEditor
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraEditor
  PUBLIC
    Sakura::Core
    Sakura::Scene
    glm::glm
)
target_compile_features(SakuraEditor PUBLIC cxx_std_20)
sakura_configure_target(SakuraEditor)
