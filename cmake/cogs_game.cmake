# cogs_add_game() builds the game in the current folder from its engine.toml, whose keys
# tools/read_engine_toml.py lists, and the standard layout:
#   engine.toml, tsconfig.json, src/main.ts, assets/   what every game has
#   src/debug/main.ts                                  the entry when the debug host is built
#   src/**/*.test.ts                                   script tests
#   tests/smoke.sim                                    the input the smoke run plays
#   main.cpp, web/shell.html                           in place of the engine's own
# The target is the game's name, added with cogs_add_scripted_app. It registers the CTest tests
# <name>_typecheck, <name>_lint, <name>_rules when there are script tests and, natively,
# <name>_smoke; the project must call enable_testing() first.

# Sets out_var to the name engine.toml gives the platform this build is for.
function(_cogs_game_platform out_var)
    if(EMSCRIPTEN)
        set(platform web)
    elseif(WIN32)
        set(platform windows)
    elseif(APPLE)
        set(platform macos)
    else()
        message(FATAL_ERROR "cogs_add_game: a game cannot be built for ${CMAKE_SYSTEM_NAME}")
    endif()
    set(${out_var} ${platform} PARENT_SCOPE)
endfunction()

# Sets out_var to the JSON that tools/read_engine_toml.py makes of the current folder's engine.toml.
function(_cogs_read_engine_toml out_var)
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter) # the first with tomllib
    set(reader "${COGS_ENGINE_ROOT}/tools/read_engine_toml.py")
    set(engine_toml "${CMAKE_CURRENT_SOURCE_DIR}/engine.toml")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${engine_toml}" "${reader}")
    _cogs_game_platform(platform)
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${reader}" "${engine_toml}" --target ${platform}
        OUTPUT_VARIABLE game_json ERROR_VARIABLE reason RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        string(STRIP "${reason}" reason)
        message(FATAL_ERROR "${reason}")
    endif()
    set(${out_var} "${game_json}" PARENT_SCOPE)
endfunction()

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
    string(JSON module_count LENGTH "${game_json}" modules)
    set(modules "")
    if(module_count GREATER 0)
        math(EXPR last "${module_count} - 1")
        foreach(index RANGE ${last})
            string(JSON module GET "${game_json}" modules ${index})
            list(APPEND modules "${module}")
        endforeach()
    endif()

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
    file(GLOB smoke_script CONFIGURE_DEPENDS "${game_dir}/tests/smoke.sim")
    file(GLOB_RECURSE script_tests CONFIGURE_DEPENDS "${game_dir}/src/*.test.ts"
        "${game_dir}/src/*.test.tsx")

    set(optional_files "") # CMake warns about a keyword with an empty value
    if(shell)
        list(APPEND optional_files SHELL "${shell}")
    endif()
    if(debug_entry)
        list(APPEND optional_files DEBUG_ENTRY "${debug_entry}")
    endif()
    cogs_add_scripted_app(${name} PROJECT tsconfig.json ASSETS assets TITLE "${title}"
        ${optional_files} SOURCES ${main_source} MODULES ${modules})

    _cogs_add_game_script_check(${name}_typecheck typescript/bin/tsc --noEmit -p tsconfig.json)
    _cogs_add_game_script_check(${name}_lint eslint/bin/eslint.js --max-warnings 0 src)
    if(script_tests)
        cogs_add_script_tests(${name}_rules PROJECT tsconfig.json)
    endif()
    if(NOT EMSCRIPTEN) # a page needs a browser
        _cogs_add_game_smoke_test(${name}_smoke ${name} "${smoke_script}")
    endif()
endfunction()
