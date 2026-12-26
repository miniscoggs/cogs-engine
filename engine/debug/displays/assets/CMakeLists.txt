# The assets display: what each scope holds.
add_library(cogs_debug_assets STATIC src/assets.cpp)
target_include_directories(cogs_debug_assets PUBLIC include)
target_link_libraries(cogs_debug_assets PUBLIC cogs_debug cogs_assets PRIVATE cogs_imgui)
target_compile_features(cogs_debug_assets PUBLIC cxx_std_20)
cogs_target_warnings(cogs_debug_assets)
