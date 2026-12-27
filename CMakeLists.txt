cmake_minimum_required(VERSION 3.28)

include(cmake/cogs_version.cmake)

# C is for SDL: enabled only in its subdirectory, the top level can fail to generate
project(cogs VERSION ${COGS_VERSION} LANGUAGES C CXX)

# in the cache because the functions in cmake/ read it when a game calls them from its own folder
set(COGS_ENGINE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "The engine's folder")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# a game that adds the engine gets its libraries and the headless runner alone
option(COGS_BUILD_TESTS "Build the Cogs test executables" ${PROJECT_IS_TOP_LEVEL})
option(COGS_BUILD_PLAYGROUND "Build the playground app" ${PROJECT_IS_TOP_LEVEL})
option(COGS_BUILD_DEMO "Build the Cog Catcher demo game" ${PROJECT_IS_TOP_LEVEL})
# the engine's own presets set these four; a game's do not, and get them all in a debug build alone
string(COMPARE EQUAL "${CMAKE_BUILD_TYPE}" "Debug" is_debug_build)
option(COGS_DEBUG_HOST "Build the debug host (cogs_debug) and script bridge (cogs_debug_script)"
    ${is_debug_build})
include(CMakeDependentOption) # the rest are off without the host
cmake_dependent_option(COGS_DEBUG_DISPLAYS
    "Build the read-only displays (cogs_debug_perf, cogs_debug_view, cogs_debug_assets)" ${is_debug_build}
    COGS_DEBUG_HOST OFF)
cmake_dependent_option(COGS_DEBUG_WRITE_TOOLS
    "Build the debug tools that change a game (cogs_debug_tools)" ${is_debug_build}
    COGS_DEBUG_HOST OFF)
cmake_dependent_option(COGS_DEV_TOOLS "Build the development tools (cogs_dev: hot reload, replay, resume)"
    ${is_debug_build} COGS_DEBUG_HOST OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# shared by every build tree, so a dependency is downloaded once; tools/build_paths.py finds the
# same folder for the scripts
if(DEFINED ENV{COGS_CACHE_DIR} AND NOT "$ENV{COGS_CACHE_DIR}" STREQUAL "")
    file(TO_CMAKE_PATH "$ENV{COGS_CACHE_DIR}" default_cache_dir)
else()
    set(default_cache_dir "${CMAKE_SOURCE_DIR}/.cache")
endif()
set(COGS_CACHE_DIR "${default_cache_dir}" CACHE PATH "Holds cpm/, dawn/ and tools/")
cmake_path(ABSOLUTE_PATH COGS_CACHE_DIR BASE_DIRECTORY "${CMAKE_SOURCE_DIR}" NORMALIZE)
set(CPM_SOURCE_CACHE "${COGS_CACHE_DIR}/cpm" CACHE PATH "Follows COGS_CACHE_DIR" FORCE)
include(CPM)
include(cogs_warnings)
include(cogs_dawn)
include(cogs_sdl)
include(cogs_shaders)
include(cogs_preload)
include(cogs_debug)
include(cogs_scripts)
include(cogs_game)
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

if(COGS_BUILD_TESTS) # before the demo, which has tests of its own
    enable_testing()
endif()

add_subdirectory(apps/headless)

if(COGS_BUILD_PLAYGROUND)
    add_subdirectory(apps/playground)
endif()

if(COGS_BUILD_DEMO)
    add_subdirectory(apps/demo)
endif()

if(COGS_BUILD_TESTS)
    add_subdirectory(tests)
endif()
