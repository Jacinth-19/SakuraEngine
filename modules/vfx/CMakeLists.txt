add_library(SakuraVfx src/vfx.cpp)
add_library(Sakura::Vfx ALIAS SakuraVfx)

target_include_directories(SakuraVfx
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraVfx PUBLIC glm::glm)
target_compile_features(SakuraVfx PUBLIC cxx_std_20)
sakura_configure_target(SakuraVfx)
