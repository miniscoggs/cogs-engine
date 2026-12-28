# Compares what is installed with toolchains.json: stops on a tool the build cannot work with and
# warns about one that only differs. CMake's own minimum is each project's cmake_minimum_required,
# which tools/check_toolchains.py keeps equal to the file's.

set(toolchains_file "${COGS_ENGINE_ROOT}/toolchains.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${toolchains_file}")
file(READ "${toolchains_file}" toolchains)

if(EMSCRIPTEN)
    string(JSON wanted GET "${toolchains}" emscripten)
    if(NOT EMSCRIPTEN_VERSION VERSION_EQUAL wanted)
        message(FATAL_ERROR "Cogs: Emscripten ${wanted} is wanted (toolchains.json), "
            "found ${EMSCRIPTEN_VERSION}")
    endif()
elseif(WIN32)
    # MSVC 14.x toolsets link with each other, so the Dawn package takes this one or a later one
    string(JSON wanted GET "${toolchains}" msvc toolset)
    string(REPLACE "v" "" minimum_toolset "${wanted}")
    if(NOT MSVC OR MSVC_TOOLSET_VERSION LESS minimum_toolset
            OR NOT MSVC_TOOLSET_VERSION LESS 150)
        set(found "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
        if(MSVC)
            string(APPEND found " (toolset v${MSVC_TOOLSET_VERSION})")
        endif()
        message(FATAL_ERROR "Cogs: the Dawn package needs MSVC ${wanted} or a later 14.x toolset "
            "(toolchains.json), found ${found}")
    endif()
elseif(APPLE)
    # the Xcode version is not checked: the package is a dylib with a C interface
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
        message(FATAL_ERROR "Cogs: the Dawn package needs AppleClang (toolchains.json), found "
            "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
    endif()
endif()

string(JSON wanted GET "${toolchains}" node)
find_program(COGS_NODE node REQUIRED) # the one Node that every command runs
execute_process(COMMAND "${COGS_NODE}" --version OUTPUT_VARIABLE found
    OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT found MATCHES "^v${wanted}\\.")
    message(WARNING "Cogs: Node ${wanted} is wanted (toolchains.json), found ${found}")
endif()
if(EMSCRIPTEN) # its toolchain file takes the first Node on PATH
    set(CMAKE_CROSSCOMPILING_EMULATOR "${COGS_NODE}" CACHE FILEPATH "Runs a web build's tests" FORCE)
endif()

# patch releases of Ninja are not told apart
if(CMAKE_GENERATOR MATCHES "^Ninja")
    string(JSON wanted GET "${toolchains}" ninja)
    execute_process(COMMAND "${CMAKE_MAKE_PROGRAM}" --version OUTPUT_VARIABLE found
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    string(REGEX MATCH "^[0-9]+\\.[0-9]+" wanted_minor "${wanted}")
    string(REGEX MATCH "^[0-9]+\\.[0-9]+" found_minor "${found}")
    if(NOT found_minor STREQUAL wanted_minor)
        message(WARNING "Cogs: Ninja ${wanted} is wanted (toolchains.json), found ${found}")
    endif()
endif()
