add_executable(playground main.cpp)
target_link_libraries(playground PRIVATE cogs_core)
cogs_target_warnings(playground)
