# Dependencies fetched as archives, so a game's build needs no git.
include_guard(GLOBAL)

# Removes package_dir when it is empty, which is how a failed download leaves it: CPM takes any
# folder that exists for a finished one. Under CPM's own lock, as an empty one may be in use.
function(_cogs_forget_failed_archive package_dir)
    file(LOCK "${package_dir}/../cmake.lock" GUARD FUNCTION)
    file(GLOB contents "${package_dir}/*")
    if(NOT contents)
        file(REMOVE_RECURSE "${package_dir}")
    endif()
endfunction()

# cogs_add_archive(<name> URL <url> SHA256 <hash> [<argument of CPMAddPackage>...]) adds the package
# in the archive, kept in cpm/<name>/ of COGS_CACHE_DIR, and sets <name>_SOURCE_DIR.
function(cogs_add_archive name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "URL;SHA256" "")
    string(TOLOWER "${name}" folder)
    string(SUBSTRING "${arg_SHA256}" 0 8 key) # short, for Windows' limit on a path
    _cogs_forget_failed_archive("${CPM_SOURCE_CACHE}/${folder}/${key}")
    CPMAddPackage(NAME ${name} URL "${arg_URL}" URL_HASH "SHA256=${arg_SHA256}"
        CUSTOM_CACHE_KEY ${key} ${arg_UNPARSED_ARGUMENTS})
    set(${name}_SOURCE_DIR "${${name}_SOURCE_DIR}" PARENT_SCOPE)
endfunction()
