# A project of its own that adds the engine as a game does, built by tools/tests/consumer_check.py
# from a copy outside the repository.
cmake_minimum_required(VERSION 3.28)

# C is for SDL: enabled only in its subdirectory, the top level can fail to generate
project(cogs_consumer LANGUAGES C CXX)

set(COGS_ENGINE_DIR "" CACHE PATH "The engine's folder")
if(NOT COGS_ENGINE_DIR)
    message(FATAL_ERROR "set COGS_ENGINE_DIR to the engine's folder")
endif()
add_subdirectory("${COGS_ENGINE_DIR}" cogs-engine)

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE cogs_core)
# these read the engine's settings from this folder's scope, not the engine's
cogs_link_debug(consumer perf)
cogs_copy_runtime_dlls(consumer)

enable_testing()
cogs_add_scripted_app(consumer_game PROJECT tsconfig.json ASSETS "${COGS_ENGINE_DIR}/assets"
    SOURCES game.cpp)
cogs_add_script_tests(consumer_script_tests PROJECT tsconfig.json)
set(software "")
if(WIN32) # only D3D12 has a CPU adapter
    set(software --software)
endif()
add_test(NAME consumer_game_runs COMMAND consumer_game --frames 20 --exit ${software}
    --storage "${CMAKE_BINARY_DIR}/storage")
set_tests_properties(consumer_game_runs PROPERTIES TIMEOUT 120)
