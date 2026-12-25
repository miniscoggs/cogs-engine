# The performance display. It knows no script or runtime, so the playground can link it too.
add_library(cogs_debug_perf STATIC src/perf.cpp)
target_include_directories(cogs_debug_perf PUBLIC include)
target_link_libraries(cogs_debug_perf PUBLIC cogs_debug cogs_core PRIVATE cogs_imgui)
cogs_target_warnings(cogs_debug_perf)
