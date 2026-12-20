add_executable(sakura_core_info core_info.cpp)
target_link_libraries(sakura_core_info PRIVATE Sakura::Core)
sakura_configure_target(sakura_core_info)

add_executable(sakura_scene_info scene_info.cpp)
target_link_libraries(sakura_scene_info PRIVATE Sakura::Scene)
sakura_configure_target(sakura_scene_info)
