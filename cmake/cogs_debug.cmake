# The debug libraries an executable can link beside the debug host, cogs_debug, in the order they
# register: perf, the performance display; view, the view tree's; assets, the loaded assets';
# script, the bridge that gives scripts commands and displays; tools, which change a running game;
# dev, hot reload and playing a report.
set(COGS_DEBUG_LIBRARIES perf view assets script tools dev)
set(_cogs_debug_perf_option COGS_DEBUG_DISPLAYS)
set(_cogs_debug_view_option COGS_DEBUG_DISPLAYS)
set(_cogs_debug_assets_option COGS_DEBUG_DISPLAYS)
set(_cogs_debug_script_option COGS_DEBUG_HOST)
set(_cogs_debug_tools_option COGS_DEBUG_WRITE_TOOLS)
set(_cogs_debug_dev_option COGS_DEV_TOOLS)

# cogs_link_debug(<target> <library>...) links those of the libraries that this build has, and
# defines COGS_APP_DEBUG_<NAME> for each so the target's sources know to register it.
function(cogs_link_debug target)
    foreach(library IN LISTS ARGN)
        if(NOT library IN_LIST COGS_DEBUG_LIBRARIES)
            message(FATAL_ERROR "cogs_link_debug(${target}): there is no debug library ${library}")
        endif()
        set(option "${_cogs_debug_${library}_option}")
        if(NOT ${option})
            continue()
        endif()
        if(library STREQUAL "dev")
            target_link_libraries(${target} PRIVATE cogs_dev)
        else()
            target_link_libraries(${target} PRIVATE cogs_debug_${library})
        endif()
        string(TOUPPER "${library}" library_name)
        target_compile_definitions(${target} PRIVATE COGS_APP_DEBUG_${library_name})
    endforeach()
endfunction()
