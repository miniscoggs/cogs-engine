# The view tree display. It knows no script or runtime, only a tree.
add_library(cogs_debug_view STATIC src/view.cpp)
target_include_directories(cogs_debug_view PUBLIC include)
target_link_libraries(cogs_debug_view PUBLIC cogs_debug cogs_assets cogs_view PRIVATE cogs_imgui)
target_compile_features(cogs_debug_view PUBLIC cxx_std_20)
cogs_target_warnings(cogs_debug_view)
