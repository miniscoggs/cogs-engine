# TypeScript scripts, compiled to one Lua bundle per project at build time.
#
# cogs_add_scripts(<target> PROJECT <tsconfig> OUTPUT_NAME <name>) builds the project with
# TypeScriptToLua (through tools/build_script_bundle.mjs) into
# ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and <name>.lua.map, before <target> builds. A type
# error fails the build. On web the directory is preloaded into <target> at /scripts/<name>.
# Needs the root npm workspace installed (npm ci at the repository root).

set(_cogs_scripts_builder "${PROJECT_SOURCE_DIR}/tools/build_script_bundle.mjs")

# Adds the command that builds project_file into ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and
# its map; the remaining arguments are extra files it depends on.
function(_cogs_add_bundle_command project_file name comment)
    find_program(COGS_NODE node REQUIRED)
    set(output_dir "${CMAKE_BINARY_DIR}/scripts/${name}")
    set(bundle "${output_dir}/${name}.lua")
    add_custom_command(
        OUTPUT "${bundle}" "${bundle}.map"
        COMMAND "${COGS_NODE}" "${_cogs_scripts_builder}" "${project_file}" "${output_dir}" "${name}"
        DEPENDS ${ARGN} "${project_file}" "${PROJECT_SOURCE_DIR}/tsconfig.base.json"
            "${PROJECT_SOURCE_DIR}/package-lock.json" "${_cogs_scripts_builder}"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        COMMENT "${comment}"
        VERBATIM
    )
endfunction()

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
    _cogs_add_bundle_command("${project_file}" "${arg_OUTPUT_NAME}"
        "Compiling ${arg_PROJECT} to ${arg_OUTPUT_NAME}.lua" ${script_sources})
    add_custom_target(${target}_scripts_${arg_OUTPUT_NAME} DEPENDS "${bundle}" "${bundle}.map")
    add_dependencies(${target} ${target}_scripts_${arg_OUTPUT_NAME})

    if(EMSCRIPTEN)
        target_link_options(${target} PRIVATE
            "--preload-file=${output_dir}@/scripts/${arg_OUTPUT_NAME}")
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${bundle}" "${bundle}.map")
    endif()
endfunction()

# cogs_add_script_tests(<name> PROJECT <tsconfig>) bundles every *.test.ts under the project's src/
# into ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and registers the CTest test <name>, which runs
# it with `cogs_headless test` from the repository root (so failures name repo-relative .ts files).
# A TSTL bundle has one entry file, so an entry importing each test file is generated in the build
# tree, with a tsconfig that extends the project's; both are rewritten only when the set of test
# files changes. On web the runner reads the bundle from the real file system under Node.
function(cogs_add_script_tests name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "PROJECT" "")
    if(NOT arg_PROJECT)
        message(FATAL_ERROR "cogs_add_script_tests(${name}) needs PROJECT")
    endif()
    if(NOT TARGET cogs_headless)
        message(FATAL_ERROR "cogs_add_script_tests(${name}): cogs_headless is not defined yet")
    endif()

    cmake_path(ABSOLUTE_PATH arg_PROJECT BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        NORMALIZE OUTPUT_VARIABLE project_file)
    cmake_path(GET project_file PARENT_PATH project_dir)
    file(GLOB_RECURSE test_files CONFIGURE_DEPENDS "${project_dir}/src/*.test.ts")
    list(SORT test_files)
    file(GLOB_RECURSE script_sources CONFIGURE_DEPENDS "${project_dir}/src/*.ts"
        "${PROJECT_SOURCE_DIR}/packages/*/src/*.ts")

    set(generated_dir "${CMAKE_BINARY_DIR}/script_tests/${name}")
    set(entry "${generated_dir}/${name}.ts")
    set(entry_imports "")
    foreach(test_file IN LISTS test_files)
        cmake_path(RELATIVE_PATH test_file BASE_DIRECTORY "${generated_dir}"
            OUTPUT_VARIABLE import_path)
        # TSTL cannot resolve relative imports with an extension
        string(REGEX REPLACE "\\.ts$" "" import_path "${import_path}")
        if(NOT import_path MATCHES "^\\.")
            set(import_path "./${import_path}")
        endif()
        string(APPEND entry_imports "import \"${import_path}\";\n")
    endforeach()
    file(CONFIGURE OUTPUT "${entry}" CONTENT
"// Generated by cogs_add_script_tests from ${arg_PROJECT}: every test file, and the exports
// cogs_headless calls.
${entry_imports}
export { nextFailure, runTests } from \"@cogs/engine/testing\";
" @ONLY)

    # paths are set again here: TSTL resolves an inherited paths entry against this directory, and
    # joins each target onto it, so the targets must be relative
    cmake_path(RELATIVE_PATH PROJECT_SOURCE_DIR BASE_DIRECTORY "${generated_dir}"
        OUTPUT_VARIABLE repo_from_generated)
    set(engine_src "${repo_from_generated}/packages/engine/src")
    set(test_project "${generated_dir}/tsconfig.json")
    file(CONFIGURE OUTPUT "${test_project}" CONTENT
"{
  \"extends\": \"${project_file}\",
  \"compilerOptions\": {
    \"paths\": {
      \"@cogs/engine\": [\"${engine_src}/index.ts\"],
      \"@cogs/engine/*\": [\"${engine_src}/*\"]
    }
  },
  \"include\": [\"${project_dir}/src\", \"${entry}\"],
  \"tstl\": { \"luaBundleEntry\": \"${entry}\" }
}
" @ONLY)

    set(bundle "${CMAKE_BINARY_DIR}/scripts/${name}/${name}.lua")
    _cogs_add_bundle_command("${test_project}" "${name}"
        "Compiling the tests in ${arg_PROJECT} to ${name}.lua"
        ${script_sources} "${entry}" "${project_file}")
    add_custom_target(${name}_bundle ALL DEPENDS "${bundle}" "${bundle}.map")

    cmake_path(RELATIVE_PATH bundle BASE_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE bundle_from_repo)
    add_test(NAME ${name} COMMAND cogs_headless test "${bundle_from_repo}"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endfunction()

# cogs_add_script_replay_test(<name> PROJECT <tsconfig> REPLAY <replay.json> HASH <hash>) bundles
# the project (its tstl.luaBundleEntry, which must export runReplay) into
# ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and registers the CTest test <name>, which plays
# the replay with `cogs_headless replay` and passes only when the final state's hash is <hash>.
function(cogs_add_script_replay_test name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "PROJECT;REPLAY;HASH" "")
    if(NOT arg_PROJECT OR NOT arg_REPLAY OR NOT arg_HASH)
        message(FATAL_ERROR "cogs_add_script_replay_test(${name}) needs PROJECT, REPLAY and HASH")
    endif()
    if(NOT TARGET cogs_headless)
        message(FATAL_ERROR "cogs_add_script_replay_test(${name}): cogs_headless is not defined yet")
    endif()
    cmake_path(ABSOLUTE_PATH arg_PROJECT BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        NORMALIZE OUTPUT_VARIABLE project_file)
    cmake_path(GET project_file PARENT_PATH project_dir)
    cmake_path(ABSOLUTE_PATH arg_REPLAY BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        NORMALIZE OUTPUT_VARIABLE replay_file)
    file(GLOB_RECURSE script_sources CONFIGURE_DEPENDS "${project_dir}/src/*.ts"
        "${PROJECT_SOURCE_DIR}/packages/*/src/*.ts")

    set(bundle "${CMAKE_BINARY_DIR}/scripts/${name}/${name}.lua")
    _cogs_add_bundle_command("${project_file}" "${name}" "Compiling ${arg_PROJECT} to ${name}.lua"
        ${script_sources})
    add_custom_target(${name}_bundle ALL DEPENDS "${bundle}" "${bundle}.map")

    cmake_path(RELATIVE_PATH bundle BASE_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE bundle_from_repo)
    cmake_path(RELATIVE_PATH replay_file BASE_DIRECTORY "${PROJECT_SOURCE_DIR}"
        OUTPUT_VARIABLE replay_from_repo)
    add_test(NAME ${name} COMMAND cogs_headless replay "${bundle_from_repo}" "${replay_from_repo}"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "final state hash ${arg_HASH}")
endfunction()

# cogs_add_scripted_app(<target> PROJECT <tsconfig> ASSETS <dir> SOURCES <main.cpp>...
# [SHELL <shell.html>]) adds a game executable: the sources (usually one file with
# COGS_SCRIPTED_APP_MAIN), linked with ScriptedApp, and the project's bundle as
# ${CMAKE_BINARY_DIR}/scripts/<target>/<target>.lua. It defines COGS_APP_BUNDLE and
# COGS_APP_ASSETS_DIR for the sources: the build and source trees natively, the preloaded
# /scripts/<target> and /assets on web, where the executable is an .html (from SHELL when given).
# Natively it also writes ${CMAKE_BINARY_DIR}/dev/<target>.json, which tools/dev.py reads to find
# the project, the bundle and the executable.
function(cogs_add_scripted_app target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "PROJECT;ASSETS;SHELL" "SOURCES")
    if(NOT arg_PROJECT OR NOT arg_ASSETS OR NOT arg_SOURCES)
        message(FATAL_ERROR "cogs_add_scripted_app(${target}) needs PROJECT, ASSETS and SOURCES")
    endif()
    cmake_path(ABSOLUTE_PATH arg_ASSETS BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        NORMALIZE OUTPUT_VARIABLE assets_dir)
    add_executable(${target} ${arg_SOURCES})
    target_link_libraries(${target} PRIVATE cogs_game_app)
    cogs_target_warnings(${target})
    cogs_copy_runtime_dlls(${target})
    cogs_add_scripts(${target} PROJECT "${arg_PROJECT}" OUTPUT_NAME ${target})
    if(EMSCRIPTEN)
        cogs_preload_directory(${target} "${assets_dir}" /assets)
        target_compile_definitions(${target} PRIVATE
            COGS_APP_BUNDLE="/scripts/${target}/${target}.lua" COGS_APP_ASSETS_DIR="/assets")
        set_target_properties(${target} PROPERTIES SUFFIX ".html")
        # the page may write files (an input script for --simulate) before the program starts
        target_link_options(${target} PRIVATE "-sEXPORTED_RUNTIME_METHODS=FS")
        # the player's files, in the browser's IndexedDB under the target's name
        set(COGS_STORAGE_NAME "${target}")
        set(storage_script "${CMAKE_CURRENT_BINARY_DIR}/${target}_storage_pre.js")
        configure_file("${PROJECT_SOURCE_DIR}/engine/storage/web/storage_pre.js"
            "${storage_script}" @ONLY)
        target_link_options(${target} PRIVATE -lidbfs.js "--pre-js=${storage_script}")
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${storage_script}")
        if(arg_SHELL)
            cmake_path(ABSOLUTE_PATH arg_SHELL BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
                NORMALIZE OUTPUT_VARIABLE shell_file)
            target_link_options(${target} PRIVATE "--shell-file=${shell_file}")
            set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${shell_file}")
        endif()
    else()
        set(bundle "${CMAKE_BINARY_DIR}/scripts/${target}/${target}.lua")
        target_compile_definitions(${target} PRIVATE
            COGS_APP_BUNDLE="${bundle}" COGS_APP_ASSETS_DIR="${assets_dir}")
        cmake_path(ABSOLUTE_PATH arg_PROJECT BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            NORMALIZE OUTPUT_VARIABLE project_file)
        file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/dev/${target}.json" CONTENT
"{\"project\": \"${project_file}\", \"bundle\": \"${bundle}\", \"executable\": \"$<TARGET_FILE:${target}>\"}
")
    endif()
endfunction()
