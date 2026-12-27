# cogs_add_game() builds the game in the current folder from its engine.toml, whose keys
# tools/read_engine_toml.py lists, and the standard layout:
#   engine.toml, tsconfig.json, src/main.ts, assets/   what every game has
#   src/debug/main.ts                                  the entry when the write tools are built
#   src/debug/displays.ts                              comes before src/main.ts when only the displays
#                                                      are built
#   src/**/*.test.ts                                   script tests
#   tests/smoke.sim                                    the input the smoke run plays
#   main.cpp, web/shell.html                           in place of the engine's own
# The target is the game's name, added with cogs_add_scripted_app, with DEBUG_FLAG in a release build
# whose debug is "flag". It registers the CTest tests <name>_typecheck, <name>_lint, <name>_rules when
# there are script tests and, natively, <name>_smoke; the project must call enable_testing() first.
# An optimised build is staged in dist/<name>/ of the build tree, which runs wherever it is copied.

# Registers a CTest test that runs a tool of the engine's node_modules in the game's folder.
function(_cogs_add_game_script_check name tool)
    find_program(COGS_NODE node REQUIRED)
    add_test(NAME ${name} COMMAND "${COGS_NODE}" "${COGS_ENGINE_ROOT}/node_modules/${tool}" ${ARGN}
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endfunction()

# Registers a CTest test that runs the game for 120 frames, playing script when it is not empty.
function(_cogs_add_game_smoke_test name target script)
    set(flags --frames 120 --exit --storage "${CMAKE_BINARY_DIR}/smoke/storage/${name}")
    if(WIN32) # only D3D12 has a CPU adapter
        list(APPEND flags --software)
    endif()
    if(script)
        list(APPEND flags --simulate "${script}")
    endif()
    add_test(NAME ${name} COMMAND ${target} ${flags})
    # an error the game recovers from leaves its exit code at 0
    set_tests_properties(${name} PROPERTIES TIMEOUT 120 ENVIRONMENT SDL_AUDIO_DRIVER=dummy
        FAIL_REGULAR_EXPRESSION "\"(script|gpu)_errors\":[1-9]")
endfunction()

function(cogs_add_game)
    _cogs_read_engine_toml(game_json)
    string(JSON name GET "${game_json}" name)
    string(JSON title GET "${game_json}" title)
    string(JSON debug GET "${game_json}" debug)
    _cogs_json_list(modules "${game_json}" modules)

    set(game_dir "${CMAKE_CURRENT_SOURCE_DIR}")
    foreach(required IN ITEMS tsconfig.json src/main.ts assets)
        if(NOT EXISTS "${game_dir}/${required}")
            message(FATAL_ERROR "cogs_add_game: ${game_dir} has no ${required}")
        endif()
    endforeach()
    # globs, so that adding or deleting one of these re-runs configure
    file(GLOB main_source CONFIGURE_DEPENDS "${game_dir}/main.cpp")
    file(GLOB shell CONFIGURE_DEPENDS "${game_dir}/web/shell.html")
    file(GLOB debug_entry CONFIGURE_DEPENDS "${game_dir}/src/debug/main.ts")
    file(GLOB display_entry CONFIGURE_DEPENDS "${game_dir}/src/debug/displays.ts")
    file(GLOB smoke_script CONFIGURE_DEPENDS "${game_dir}/tests/smoke.sim")
    file(GLOB_RECURSE script_tests CONFIGURE_DEPENDS "${game_dir}/src/*.test.ts"
        "${game_dir}/src/*.test.tsx")

    set(optional_arguments "") # CMake warns about a keyword with an empty value
    get_property(profile GLOBAL PROPERTY COGS_PROFILE)
    if(profile STREQUAL "release" AND debug STREQUAL "flag")
        list(APPEND optional_arguments DEBUG_FLAG)
    endif()
    if(NOT profile STREQUAL "development") # whose hot reload needs the source folders
        list(APPEND optional_arguments STAGED)
    endif()
    if(shell)
        list(APPEND optional_arguments SHELL "${shell}")
    endif()
    if(debug_entry)
        list(APPEND optional_arguments DEBUG_ENTRY "${debug_entry}")
    endif()
    if(display_entry)
        list(APPEND optional_arguments DISPLAY_ENTRY "${display_entry}")
    endif()
    cogs_add_scripted_app(${name} PROJECT tsconfig.json ASSETS assets TITLE "${title}"
        ${optional_arguments} SOURCES ${main_source} MODULES ${modules})

    _cogs_add_game_script_check(${name}_typecheck typescript/bin/tsc --noEmit -p tsconfig.json)
    _cogs_add_game_script_check(${name}_lint eslint/bin/eslint.js --max-warnings 0 src)
    if(script_tests)
        cogs_add_script_tests(${name}_rules PROJECT tsconfig.json)
    endif()
    if(NOT EMSCRIPTEN) # a page needs a browser
        _cogs_add_game_smoke_test(${name}_smoke ${name} "${smoke_script}")
    endif()
endfunction()
