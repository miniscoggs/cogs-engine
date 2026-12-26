add_library(cogs_view STATIC src/view_render.cpp src/tweens.cpp src/ui_router.cpp
    src/view_tree.cpp)
target_include_directories(cogs_view PUBLIC include)
target_link_libraries(cogs_view PUBLIC cogs_core cogs_input cogs_render cogs_assets)
target_compile_features(cogs_view PUBLIC cxx_std_20)
cogs_target_warnings(cogs_view)
