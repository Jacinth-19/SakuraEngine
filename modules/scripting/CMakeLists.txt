add_library(SakuraScripting src/scripting.cpp)
add_library(Sakura::Scripting ALIAS SakuraScripting)

target_include_directories(SakuraScripting
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraScripting
  PUBLIC
    Sakura::Scene
  PRIVATE
    sakura_lua
)
target_compile_features(SakuraScripting PUBLIC cxx_std_20)
sakura_configure_target(SakuraScripting)
