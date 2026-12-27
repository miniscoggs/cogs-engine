# cogs_preload_directory(target SOURCE_DIR MOUNT_POINT)
# On web, packs SOURCE_DIR into the target's .data file so it appears at MOUNT_POINT in
# Emscripten's in-memory file system before main runs; relinks when a file in it changes.
# Elsewhere it does nothing, since native builds read the directory where it is. Font sources
# (*.ttf) and notes (*.md) are left out: the engine reads only the atlases generated from the former.
function(cogs_preload_directory target source_dir mount_point)
    if(NOT EMSCRIPTEN)
        return()
    endif()
    target_link_options(${target} PRIVATE "--preload-file=${source_dir}@${mount_point}"
        "--exclude-file=*.ttf" "--exclude-file=*.md")
    file(GLOB_RECURSE preloaded_files CONFIGURE_DEPENDS "${source_dir}/*")
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${preloaded_files})
endfunction()
