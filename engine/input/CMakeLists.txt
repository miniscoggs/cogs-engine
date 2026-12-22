# a leaf below cogs_core, which links it so that App can batch input before tick()
add_library(cogs_input STATIC src/binding_names.cpp src/input.cpp)
target_include_directories(cogs_input PUBLIC include)
# public because input.h takes SDL_Event
target_link_libraries(cogs_input PUBLIC SDL3::SDL3)
cogs_target_warnings(cogs_input)
