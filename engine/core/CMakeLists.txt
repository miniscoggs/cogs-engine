add_library(cogs_core STATIC src/version.cpp)
target_include_directories(cogs_core PUBLIC include)
cogs_target_warnings(cogs_core)
