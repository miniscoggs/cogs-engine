# The same in every game: engine.toml says what the game is, and the files beside it follow the
# standard layout that cogs_add_game() builds.
cmake_minimum_required(VERSION 3.28)

project(game LANGUAGES C CXX) # C is for the engine's libraries

include(cmake/cogs_bootstrap.cmake)

enable_testing()
cogs_add_game()
