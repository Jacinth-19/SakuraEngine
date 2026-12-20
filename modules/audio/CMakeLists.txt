add_library(SakuraAudio
  src/wav.cpp
  src/stream.cpp
  src/mixer.cpp
  src/device.cpp
)
add_library(Sakura::Audio ALIAS SakuraAudio)

target_include_directories(SakuraAudio
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
find_package(Threads REQUIRED)

target_link_libraries(SakuraAudio
  PUBLIC
    glm::glm
  PRIVATE
    miniaudio
    Threads::Threads
    ${CMAKE_DL_LIBS}
)
if(UNIX)
  target_link_libraries(SakuraAudio PRIVATE m)
endif()
target_compile_features(SakuraAudio PUBLIC cxx_std_20)
sakura_configure_target(SakuraAudio)
