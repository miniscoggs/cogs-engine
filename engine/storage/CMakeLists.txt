# The player's files: settings and saved games, written atomically. On web a page's storage is
# loaded and saved by web/storage_pre.js, which cogs_add_scripted_app links in.
add_library(cogs_storage STATIC src/storage.cpp)
target_include_directories(cogs_storage PUBLIC include)
target_link_libraries(cogs_storage PUBLIC cogs_core)
target_compile_features(cogs_storage PUBLIC cxx_std_20)
cogs_target_warnings(cogs_storage)
