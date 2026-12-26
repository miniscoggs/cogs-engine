# cogs_link_debug(<target> <library>...) links those of the libraries that this build has beside the
# debug host, cogs_debug, and defines COGS_APP_DEBUG_<NAME> for each so the target's sources know to
# register it. COGS_DEBUG_LIBRARIES names them all, in the order they register: perf, the
# performance display; view, the view tree's; assets, the loaded assets'; script, the bridge that
# gives scripts commands and displays; tools, which change a running game; dev, hot reload and
# playing a report.
set(COGS_DEBUG_LIBRARIES perf view assets script tools dev CACHE INTERNAL "Every debug library")

function(cogs_link_debug target)
    foreach(library IN LISTS ARGN)
        if(NOT library IN_LIST COGS_DEBUG_LIBRARIES)
            message(FATAL_ERROR "cogs_link_debug(${target}): there is no debug library ${library}")
        endif()
        if(library STREQUAL "dev")
            set(library_target cogs_dev)
        else()
            set(library_target cogs_debug_${library})
        endif()
        if(NOT TARGET ${library_target}) # left out of this build by its option
            continue()
        endif()
        target_link_libraries(${target} PRIVATE ${library_target})
        string(TOUPPER "${library}" library_name)
        target_compile_definitions(${target} PRIVATE COGS_APP_DEBUG_${library_name})
    endforeach()
endfunction()
