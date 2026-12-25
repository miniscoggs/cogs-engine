cmake_minimum_required(VERSION 3.28)

# C is for SDL: enabled only in its subdirectory, the top level can fail to generate
project(cogs VERSION 0.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(COGS_BUILD_TESTS "Build the Cogs test executables" ON)
option(COGS_BUILD_PLAYGROUND "Build the playground app" ON)
option(COGS_BUILD_DEMO "Build the Cog Catcher demo game" ON)
option(COGS_DEBUG_HOST "Build the debug host (cogs_debug) and script bridge (cogs_debug_script)" ON)
include(CMakeDependentOption) # the rest are off without the host
cmake_dependent_option(COGS_DEBUG_DISPLAYS
    "Build the read-only displays (cogs_debug_perf, cogs_debug_view, cogs_debug_assets)" ON
    COGS_DEBUG_HOST OFF)
cmake_dependent_option(COGS_DEBUG_WRITE_TOOLS
    "Build the debug tools that change a game (cogs_debug_tools)" OFF COGS_DEBUG_HOST OFF)
cmake_dependent_option(COGS_DEV_TOOLS "Build the development tools (cogs_dev: hot reload, replay, resume)" OFF
    COGS_DEBUG_HOST OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# shared by every build tree, so a dependency is downloaded once
set(CPM_SOURCE_CACHE "${CMAKE_CURRENT_SOURCE_DIR}/.cache/cpm" CACHE PATH "CPM download cache")
include(CPM)
include(cogs_warnings)
include(cogs_dawn)
include(cogs_sdl)
include(cogs_shaders)
include(cogs_preload)
include(cogs_debug)
include(cogs_scripts)
include(cogs_lua)
include(cogs_clay)
if(COGS_DEBUG_HOST)
    include(cogs_imgui)
endif()

add_subdirectory(third_party)
add_subdirectory(engine/input)
add_subdirectory(engine/core)
add_subdirectory(engine/storage)
add_subdirectory(engine/render)
add_subdirectory(engine/audio)
add_subdirectory(engine/assets)
add_subdirectory(engine/script)
add_subdirectory(engine/view)
add_subdirectory(engine/ui)
add_subdirectory(engine/debug)
add_subdirectory(engine/game)
if(COGS_DEV_TOOLS)
    add_subdirectory(engine/dev)
endif()

add_subdirectory(apps/headless)

if(COGS_BUILD_PLAYGROUND)
    add_subdirectory(apps/playground)
endif()

if(COGS_BUILD_DEMO)
    add_subdirectory(apps/demo)
endif()

if(COGS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
