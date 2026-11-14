add_executable(playground main.cpp)
target_link_libraries(playground PRIVATE cogs_core cogs_render)
cogs_target_warnings(playground)
cogs_copy_runtime_dlls(playground)
