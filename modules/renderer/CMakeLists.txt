add_library(SakuraRenderer src/renderer.cpp)
add_library(Sakura::Renderer ALIAS SakuraRenderer)

target_include_directories(SakuraRenderer
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraRenderer
  PUBLIC
    glm::glm
)
target_compile_features(SakuraRenderer PUBLIC cxx_std_20)
sakura_configure_target(SakuraRenderer)
