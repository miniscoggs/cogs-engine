# The performance display. It knows no script or runtime, so the playground can link it too.
add_library(cogs_debug_perf STATIC src/perf.cpp)
target_include_directories(cogs_debug_perf PUBLIC include)
target_link_libraries(cogs_debug_perf PUBLIC cogs_debug cogs_core PRIVATE cogs_imgui)
target_compile_features(cogs_debug_perf PUBLIC cxx_std_20)
cogs_target_warnings(cogs_debug_perf)
