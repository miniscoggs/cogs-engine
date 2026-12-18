# TypeScript scripts, compiled to one Lua bundle per project at build time.
#
# cogs_add_scripts(<target> PROJECT <tsconfig> OUTPUT_NAME <name>) builds the project with
# TypeScriptToLua (through tools/build_script_bundle.mjs) into
# ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and <name>.lua.map, before <target> builds. A type
# error fails the build. On web the directory is preloaded into <target> at /scripts/<name>.
# Needs the root npm workspace installed (npm ci at the repository root).

set(_cogs_scripts_builder "${PROJECT_SOURCE_DIR}/tools/build_script_bundle.mjs")

function(cogs_add_scripts target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "PROJECT;OUTPUT_NAME" "")
    if(NOT arg_PROJECT OR NOT arg_OUTPUT_NAME)
        message(FATAL_ERROR "cogs_add_scripts(${target}) needs PROJECT and OUTPUT_NAME")
    endif()
    if(NOT EXISTS "${PROJECT_SOURCE_DIR}/node_modules/typescript-to-lua/dist/tstl.js")
        message(FATAL_ERROR "cogs_add_scripts(${target}): node_modules is missing or incomplete. "
            "Run `npm ci` in ${PROJECT_SOURCE_DIR}, or build through `python tools/verify.py`, "
            "which runs it for you.")
    endif()
    find_program(COGS_NODE node REQUIRED)

    cmake_path(ABSOLUTE_PATH arg_PROJECT BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        NORMALIZE OUTPUT_VARIABLE project_file)
    cmake_path(GET project_file PARENT_PATH project_dir)
    # CONFIGURE_DEPENDS: a new or deleted script re-runs configure, so DEPENDS stays complete
    file(GLOB_RECURSE script_sources CONFIGURE_DEPENDS "${project_dir}/src/*.ts"
        "${PROJECT_SOURCE_DIR}/packages/*/src/*.ts")
    if(NOT script_sources)
        message(FATAL_ERROR "cogs_add_scripts(${target}): no .ts files in ${project_dir}/src")
    endif()

    set(output_dir "${CMAKE_BINARY_DIR}/scripts/${arg_OUTPUT_NAME}")
    set(bundle "${output_dir}/${arg_OUTPUT_NAME}.lua")
    add_custom_command(
        OUTPUT "${bundle}" "${bundle}.map"
        COMMAND "${COGS_NODE}" "${_cogs_scripts_builder}" "${project_file}" "${output_dir}"
            "${arg_OUTPUT_NAME}"
        DEPENDS ${script_sources} "${project_file}" "${PROJECT_SOURCE_DIR}/tsconfig.base.json"
            "${PROJECT_SOURCE_DIR}/package-lock.json" "${_cogs_scripts_builder}"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        COMMENT "Compiling ${arg_PROJECT} to ${arg_OUTPUT_NAME}.lua"
        VERBATIM
    )
    add_custom_target(${target}_scripts_${arg_OUTPUT_NAME} DEPENDS "${bundle}" "${bundle}.map")
    add_dependencies(${target} ${target}_scripts_${arg_OUTPUT_NAME})

    if(EMSCRIPTEN)
        target_link_options(${target} PRIVATE
            "--preload-file=${output_dir}@/scripts/${arg_OUTPUT_NAME}")
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${bundle}" "${bundle}.map")
    endif()
endfunction()
