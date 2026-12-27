# Reading a game's engine.toml. The bootstrap in a game's repository includes this file and calls
# cogs_read_game_debug, so both names are kept from version to version.

# Sets out_var to the name engine.toml gives the platform this build is for.
function(_cogs_game_platform out_var)
    if(EMSCRIPTEN)
        set(platform web)
    elseif(WIN32)
        set(platform windows)
    elseif(APPLE)
        set(platform macos)
    else()
        message(FATAL_ERROR "a game cannot be built for ${CMAKE_SYSTEM_NAME}")
    endif()
    set(${out_var} ${platform} PARENT_SCOPE)
endfunction()

# Sets out_var to the JSON that tools/read_engine_toml.py makes of the current folder's engine.toml.
function(_cogs_read_engine_toml out_var)
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter) # the first with tomllib
    set(reader "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/read_engine_toml.py")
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

# Sets out_var to the texts of the list under key in game_json.
function(_cogs_json_list out_var game_json key)
    set(values "")
    string(JSON count LENGTH "${game_json}" ${key})
    if(count GREATER 0)
        math(EXPR last "${count} - 1")
        foreach(index RANGE ${last})
            string(JSON value GET "${game_json}" ${key} ${index})
            list(APPEND values "${value}")
        endforeach()
    endif()
    set(${out_var} "${values}" PARENT_SCOPE)
endfunction()

# Sets COGS_GAME_DEBUG and COGS_GAME_DISPLAYS to the debug and displays that the current folder's
# engine.toml gives this platform. Call it before adding the engine, whose cogs_profile.cmake reads
# them.
function(cogs_read_game_debug)
    _cogs_read_engine_toml(game_json)
    string(JSON debug GET "${game_json}" debug)
    _cogs_json_list(displays "${game_json}" displays)
    set(COGS_GAME_DEBUG "${debug}" PARENT_SCOPE)
    set(COGS_GAME_DISPLAYS "${displays}" PARENT_SCOPE)
endfunction()
