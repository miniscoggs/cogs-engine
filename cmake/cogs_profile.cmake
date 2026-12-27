# What a build tree is for, COGS_PROFILE, and the debug code that follows from it. Include it in the
# engine's CMakeLists.txt alone; it sets these for the folders the engine adds:
#   COGS_DEBUG_HOST         the debug host, cogs_debug
#   COGS_DEBUG_DISPLAYS     the display libraries, of COGS_ALL_DISPLAYS
#   COGS_DEBUG_WRITE_TOOLS  cogs_debug_tools, which changes a running game
#   COGS_DEV_TOOLS          cogs_dev: hot reload, replay, resume
#
#   profile       host and displays           write and development tools   optimised
#   development   on, every display           on                            no
#   diagnostic    on                          never                         yes
#   release       on when COGS_GAME_DEBUG     never                         yes
#                 is flag, otherwise off
#
# COGS_GAME_DEBUG, none or flag, and COGS_GAME_DISPLAYS, the displays outside development, are what a
# game's engine.toml says (cogs_read_game_debug); without a game they are none and every display.

set(COGS_PROFILE "" CACHE STRING "development, diagnostic or release; empty goes by CMAKE_BUILD_TYPE")
set_property(CACHE COGS_PROFILE PROPERTY STRINGS development diagnostic release)
if(NOT COGS_PROFILE)
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        set(COGS_PROFILE development)
    else()
        set(COGS_PROFILE release)
    endif()
endif()
if(NOT COGS_PROFILE MATCHES "^(development|diagnostic|release)$")
    message(FATAL_ERROR "COGS_PROFILE is '${COGS_PROFILE}', expected development, diagnostic or release")
endif()
if(COGS_PROFILE STREQUAL "development" AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    message(FATAL_ERROR "COGS_PROFILE is development, whose tools no optimised build may have, but "
        "CMAKE_BUILD_TYPE is '${CMAKE_BUILD_TYPE}', not Debug")
endif()

set(COGS_ALL_DISPLAYS perf view assets script)
if(NOT DEFINED COGS_GAME_DEBUG)
    set(COGS_GAME_DEBUG none)
endif()
if(NOT DEFINED COGS_GAME_DISPLAYS)
    set(COGS_GAME_DISPLAYS ${COGS_ALL_DISPLAYS})
endif()

# for cogs_add_game, which runs in the game's folder
set_property(GLOBAL PROPERTY COGS_PROFILE ${COGS_PROFILE})

# plain variables, so that a build tree cannot keep an earlier profile's in its cache
set(COGS_DEBUG_HOST OFF)
set(COGS_DEBUG_DISPLAYS "")
set(COGS_DEBUG_WRITE_TOOLS OFF)
set(COGS_DEV_TOOLS OFF)
if(COGS_PROFILE STREQUAL "development")
    set(COGS_DEBUG_HOST ON)
    set(COGS_DEBUG_DISPLAYS ${COGS_ALL_DISPLAYS})
    set(COGS_DEBUG_WRITE_TOOLS ON)
    set(COGS_DEV_TOOLS ON)
elseif(COGS_PROFILE STREQUAL "diagnostic" OR COGS_GAME_DEBUG STREQUAL "flag")
    set(COGS_DEBUG_HOST ON)
    set(COGS_DEBUG_DISPLAYS ${COGS_GAME_DISPLAYS})
    list(REMOVE_DUPLICATES COGS_DEBUG_DISPLAYS)
endif()
