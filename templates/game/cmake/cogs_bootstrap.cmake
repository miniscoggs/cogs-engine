# Adds the version of Cogs that engine.toml names to this project. Include it after project(), which
# must enable both C and CXX.
#
# COGS_ENGINE_DIR, a cache or environment variable, names a local engine folder to use instead of
# fetching one. COGS_ENGINE_REPOSITORY is the git repository that is fetched, at the tag v<version>.
# Downloads are kept in COGS_CACHE_DIR, a cache or environment variable, by default .cache here.

set(cogs_engine_toml "${CMAKE_CURRENT_SOURCE_DIR}/engine.toml")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${cogs_engine_toml}")
file(READ "${cogs_engine_toml}" cogs_engine_toml_text)
# the [engine] header and the lines up to the next table; the engine checks the rest of the file
string(REGEX MATCH "(^|\n)\\[engine\\][^\n]*(\n[^[\n][^\n]*|\n)*" cogs_engine_table
    "${cogs_engine_toml_text}")
if(NOT cogs_engine_table MATCHES "\n[ \t]*version[ \t]*=[ \t]*[\"']([^\"'\n]+)[\"']")
    message(FATAL_ERROR "${cogs_engine_toml}: [engine] has no version, eg version = \"0.0.1\"")
endif()
set(cogs_wanted_version "${CMAKE_MATCH_1}")
if(NOT cogs_wanted_version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$") # it names the tag to fetch
    message(FATAL_ERROR "${cogs_engine_toml}: [engine] version: '${cogs_wanted_version}' must be "
        "one version, eg 0.0.1, not a range")
endif()

if(NOT COGS_ENGINE_DIR AND NOT "$ENV{COGS_ENGINE_DIR}" STREQUAL "")
    file(TO_CMAKE_PATH "$ENV{COGS_ENGINE_DIR}" cogs_engine_dir)
    set(COGS_ENGINE_DIR "${cogs_engine_dir}" CACHE PATH "A local engine folder" FORCE)
endif()
set(COGS_ENGINE_REPOSITORY "https://github.com/miniscoggs/cogs-engine.git" CACHE STRING
    "The git repository the engine is fetched from")

unset(CPM_DIRECTORY CACHE) # the last configure's, which may have used another engine folder
if(COGS_ENGINE_DIR)
    set(cogs_engine_dir "${COGS_ENGINE_DIR}")
    set(cogs_version_mismatch WARNING)
else()
    if(NOT "$ENV{COGS_CACHE_DIR}" STREQUAL "")
        file(TO_CMAKE_PATH "$ENV{COGS_CACHE_DIR}" cogs_default_cache_dir)
    else()
        set(cogs_default_cache_dir "${CMAKE_SOURCE_DIR}/.cache")
    endif()
    set(COGS_CACHE_DIR "${cogs_default_cache_dir}" CACHE PATH "Holds cpm/, dawn/ and tools/")
    cmake_path(ABSOLUTE_PATH COGS_CACHE_DIR BASE_DIRECTORY "${CMAKE_SOURCE_DIR}" NORMALIZE
        OUTPUT_VARIABLE cogs_cache_dir)
    set(CPM_SOURCE_CACHE "${cogs_cache_dir}/cpm" CACHE PATH "Follows COGS_CACHE_DIR" FORCE)
    set(cogs_cpm_file "${cogs_cache_dir}/cpm/cpm/CPM_0.43.2.cmake")
    file(DOWNLOAD "https://github.com/cpm-cmake/CPM.cmake/releases/download/v0.43.2/CPM.cmake"
        "${cogs_cpm_file}" # not downloaded again when it has this hash
        EXPECTED_HASH SHA256=49a3bef91ceb65bb66d57255e12d1ffd22abc2f6408fa9fe4534c544a2f232aa)
    include("${cogs_cpm_file}")
    CPMAddPackage(NAME cogs-engine GIT_REPOSITORY "${COGS_ENGINE_REPOSITORY}"
        GIT_TAG "v${cogs_wanted_version}" DOWNLOAD_ONLY YES)
    set(cogs_engine_dir "${cogs-engine_SOURCE_DIR}")
    set(cogs_version_mismatch FATAL_ERROR)
endif()

include("${cogs_engine_dir}/cmake/cogs_version.cmake") # sets COGS_VERSION
if(NOT COGS_VERSION STREQUAL cogs_wanted_version)
    message(${cogs_version_mismatch} "${cogs_engine_toml} asks for Cogs ${cogs_wanted_version}, but "
        "${cogs_engine_dir} is ${COGS_VERSION}")
endif()
include("${cogs_engine_dir}/cmake/cogs_engine_toml.cmake")
cogs_read_game_debug() # what engine.toml has the engine compile in, with COGS_PROFILE
add_subdirectory("${cogs_engine_dir}" cogs-engine)
