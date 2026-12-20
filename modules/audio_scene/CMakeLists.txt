add_library(SakuraAudioScene src/scene_audio.cpp)
add_library(Sakura::AudioScene ALIAS SakuraAudioScene)

target_include_directories(SakuraAudioScene
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(SakuraAudioScene
  PUBLIC
    Sakura::Audio
    Sakura::Scene
    glm::glm
)
target_compile_features(SakuraAudioScene PUBLIC cxx_std_20)
sakura_configure_target(SakuraAudioScene)
