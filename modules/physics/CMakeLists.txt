add_library(SakuraPhysics src/physics.cpp src/serialization.cpp)
add_library(Sakura::Physics ALIAS SakuraPhysics)

target_include_directories(SakuraPhysics
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraPhysics
  PUBLIC
    glm::glm
  PRIVATE
    Jolt::Jolt
    nlohmann_json::nlohmann_json
)
target_compile_features(SakuraPhysics PUBLIC cxx_std_20)
sakura_configure_target(SakuraPhysics)
