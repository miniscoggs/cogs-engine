# A game outside the engine's folder and a program beside it, which tools/tests/consumer_check.py
# builds from a copy that has the other files of templates/game.
cmake_minimum_required(VERSION 3.28)

# C is for SDL: enabled only in its subdirectory, the top level can fail to generate
project(cogs_consumer LANGUAGES C CXX)

include(cmake/cogs_bootstrap.cmake)

enable_testing()
cogs_add_game()

# beside the game, a program that links the engine's libraries itself
add_executable(consumer link_check.cpp)
target_link_libraries(consumer PRIVATE cogs_core)
# these read the engine's settings from this folder's scope, not the engine's
cogs_link_debug(consumer perf)
cogs_copy_runtime_dlls(consumer)
