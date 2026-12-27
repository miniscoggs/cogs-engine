# Keeps the folders of the machine that builds out of optimised binaries, where __FILE__ and debug
# information would name them. Include it before anything is added: it sets the options for every
# folder the engine adds, its dependencies' too. cogs_hide_private_paths(<target>) does the same for a
# target of a game's own folder.
set(private_path_options "")
if(NOT COGS_PROFILE STREQUAL "development")
    # each compiler replaces the start of a path; which wins does not matter when folders are nested
    set(private_folders "${COGS_ENGINE_ROOT}=cogs" "${COGS_CACHE_DIR}=cache" "${CMAKE_BINARY_DIR}=build")
    if(NOT PROJECT_IS_TOP_LEVEL)
        list(APPEND private_folders "${CMAKE_SOURCE_DIR}=game")
    endif()
    if(MSVC)
        set(path_map_option "/pathmap:")
        # MSVC ignores /pathmap without it
        list(APPEND private_path_options "$<$<COMPILE_LANGUAGE:C,CXX>:/experimental:deterministic>")
    else()
        set(path_map_option "-ffile-prefix-map=")
    endif()
    foreach(mapping IN LISTS private_folders)
        list(APPEND private_path_options
            "$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:${path_map_option}${mapping}>")
    endforeach()
endif()
add_compile_options(${private_path_options})
set_property(GLOBAL PROPERTY COGS_PRIVATE_PATH_OPTIONS "${private_path_options}")

function(cogs_hide_private_paths target)
    get_property(options GLOBAL PROPERTY COGS_PRIVATE_PATH_OPTIONS)
    target_compile_options(${target} PRIVATE ${options})
endfunction()
