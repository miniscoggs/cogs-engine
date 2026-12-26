# TypeScript scripts, compiled to one Lua bundle per project at build time.
#
# cogs_add_scripts(<target> PROJECT <tsconfig> OUTPUT_NAME <name> [ENTRY <file>]) builds ENTRY, by
# default the project's tstl.luaBundleEntry, and what it imports with TypeScriptToLua (through
# tools/build_script_bundle.mjs) into ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and
# <name>.lua.map, before <target> builds. A type error in those files fails the build. On web the
# directory is preloaded into <target> at /scripts/<name>.
# Needs the engine's npm workspace installed (npm ci in the engine folder).

# Adds the command that builds project_file into ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and
# its map; the remaining arguments are extra files it depends on.
function(_cogs_add_bundle_command project_file name comment)
    find_program(COGS_NODE node REQUIRED)
    set(builder "${COGS_ENGINE_ROOT}/tools/build_script_bundle.mjs")
    set(output_dir "${CMAKE_BINARY_DIR}/scripts/${name}")
    set(bundle "${output_dir}/${name}.lua")
    add_custom_command(
        OUTPUT "${bundle}" "${bundle}.map"
        COMMAND "${COGS_NODE}" "${builder}" "${project_file}" "${output_dir}" "${name}"
        DEPENDS ${ARGN} "${project_file}" "${COGS_ENGINE_ROOT}/tsconfig.base.json"
            "${COGS_ENGINE_ROOT}/package-lock.json" "${builder}"
        WORKING_DIRECTORY "${COGS_ENGINE_ROOT}"
        COMMENT "${comment}"
        VERBATIM
    )
endfunction()

# Sets out_var to the project's scripts and every package's; a new or deleted one re-runs configure,
# so a bundle's DEPENDS stays complete.
function(_cogs_glob_scripts out_var project_dir)
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${project_dir}/src/*.ts"
        "${project_dir}/src/*.tsx" "${COGS_ENGINE_ROOT}/packages/*/src/*.ts"
        "${COGS_ENGINE_ROOT}/packages/*/src/*.tsx")
    set(${out_var} "${sources}" PARENT_SCOPE)
endfunction()

# Sets out_var to the JSON "paths" of a generated tsconfig in generated_dir: @cogs/engine, then the
# project file's own entries. TSTL resolves an inherited entry against generated_dir and joins each
# target onto it, so every target is rewritten relative to that directory.
function(_cogs_generated_paths out_var project_file generated_dir)
    cmake_path(RELATIVE_PATH COGS_ENGINE_ROOT BASE_DIRECTORY "${generated_dir}"
        OUTPUT_VARIABLE repo_from_generated)
    set(engine_src "${repo_from_generated}/packages/engine/src")
    set(paths "{}")
    string(JSON paths SET "${paths}" "@cogs/engine" "[\"${engine_src}/index.ts\"]")
    string(JSON paths SET "${paths}" "@cogs/engine/*" "[\"${engine_src}/*\"]")

    file(READ "${project_file}" project_json)
    string(JSON count ERROR_VARIABLE no_paths LENGTH "${project_json}" compilerOptions paths)
    if(NOT no_paths AND count GREATER 0)
        cmake_path(GET project_file PARENT_PATH project_dir)
        math(EXPR last "${count} - 1")
        foreach(index RANGE ${last})
            string(JSON alias MEMBER "${project_json}" compilerOptions paths ${index})
            string(JSON targets GET "${project_json}" compilerOptions paths "${alias}")
            string(JSON target_count LENGTH "${targets}")
            math(EXPR target_last "${target_count} - 1")
            foreach(target_index RANGE ${target_last})
                string(JSON target GET "${targets}" ${target_index})
                cmake_path(ABSOLUTE_PATH target BASE_DIRECTORY "${project_dir}" NORMALIZE)
                cmake_path(RELATIVE_PATH target BASE_DIRECTORY "${generated_dir}")
                string(JSON targets SET "${targets}" ${target_index} "\"${target}\"")
            endforeach()
            string(JSON paths SET "${paths}" "${alias}" "${targets}")
        endforeach()
    endif()
    set(${out_var} "${paths}" PARENT_SCOPE)
endfunction()

# Sets out_var to where cogs_add_scripts generates the tsconfig of the bundle <name>.
function(_cogs_bundle_project out_var name)
    set(${out_var} "${CMAKE_BINARY_DIR}/script_projects/${name}/tsconfig.json" PARENT_SCOPE)
endfunction()

# Writes the tsconfig of the bundle <name>: the project with entry as its only file, because TSTL
# bundles every file a project includes, its tests too. An empty entry means the project's own.
function(_cogs_generate_bundle_project project_file name entry)
    cmake_path(GET project_file PARENT_PATH project_dir)
    if(NOT entry)
        file(READ "${project_file}" project_json)
        string(JSON entry ERROR_VARIABLE no_entry GET "${project_json}" tstl luaBundleEntry)
        if(no_entry)
            message(FATAL_ERROR "${project_file} has no tstl.luaBundleEntry")
        endif()
    endif()
    cmake_path(ABSOLUTE_PATH entry BASE_DIRECTORY "${project_dir}" NORMALIZE)
    if(NOT EXISTS "${entry}")
        message(FATAL_ERROR "the entry of the bundle ${name} does not exist: ${entry}")
    endif()

    _cogs_bundle_project(bundle_project "${name}")
    cmake_path(GET bundle_project PARENT_PATH generated_dir)
    _cogs_generated_paths(paths "${project_file}" "${generated_dir}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${project_file}")
    file(CONFIGURE OUTPUT "${bundle_project}" CONTENT
"{
  \"extends\": \"${project_file}\",
  \"compilerOptions\": { \"paths\": ${paths} },
  \"include\": [],
  \"files\": [\"${entry}\"],
  \"tstl\": { \"luaBundleEntry\": \"${entry}\" }
}
" @ONLY)
endfunction()

function(cogs_add_scripts target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "PROJECT;OUTPUT_NAME;ENTRY" "")
    if(NOT arg_PROJECT OR NOT arg_OUTPUT_NAME)
        message(FATAL_ERROR "cogs_add_scripts(${target}) needs PROJECT and OUTPUT_NAME")
    endif()
    if(NOT EXISTS "${COGS_ENGINE_ROOT}/node_modules/typescript-to-lua/dist/tstl.js")
        message(FATAL_ERROR "cogs_add_scripts(${target}): node_modules is missing or incomplete. "
            "Run `npm ci` in ${COGS_ENGINE_ROOT}, or build through `python tools/verify.py`, "
            "which runs it for you.")
    endif()

    cmake_path(ABSOLUTE_PATH arg_PROJECT BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        NORMALIZE OUTPUT_VARIABLE project_file)
    cmake_path(GET project_file PARENT_PATH project_dir)
    # CONFIGURE_DEPENDS: a new or deleted script re-runs configure, so DEPENDS stays complete
    _cogs_glob_scripts(script_sources "${project_dir}")
    if(NOT script_sources)
        message(FATAL_ERROR "cogs_add_scripts(${target}): no .ts or .tsx files in ${project_dir}/src")
    endif()

    _cogs_generate_bundle_project("${project_file}" "${arg_OUTPUT_NAME}" "${arg_ENTRY}")
    _cogs_bundle_project(bundle_project "${arg_OUTPUT_NAME}")
    set(output_dir "${CMAKE_BINARY_DIR}/scripts/${arg_OUTPUT_NAME}")
    set(bundle "${output_dir}/${arg_OUTPUT_NAME}.lua")
    _cogs_add_bundle_command("${bundle_project}" "${arg_OUTPUT_NAME}"
        "Compiling ${arg_PROJECT} to ${arg_OUTPUT_NAME}.lua" ${script_sources} "${project_file}")
    add_custom_target(${target}_scripts_${arg_OUTPUT_NAME} DEPENDS "${bundle}" "${bundle}.map")
    add_dependencies(${target} ${target}_scripts_${arg_OUTPUT_NAME})

    if(EMSCRIPTEN)
        target_link_options(${target} PRIVATE
            "--preload-file=${output_dir}@/scripts/${arg_OUTPUT_NAME}")
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${bundle}" "${bundle}.map")
    endif()
endfunction()

# cogs_add_script_tests(<name> PROJECT <tsconfig>) bundles every *.test.ts(x) under the project's src/
# into ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and registers the CTest test <name>, which runs
# it with `cogs_headless test` from the engine folder (so failures name repo-relative .ts files).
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
    file(GLOB_RECURSE test_files CONFIGURE_DEPENDS "${project_dir}/src/*.test.ts"
        "${project_dir}/src/*.test.tsx")
    list(SORT test_files)
    _cogs_glob_scripts(script_sources "${project_dir}")

    set(generated_dir "${CMAKE_BINARY_DIR}/script_tests/${name}")
    set(entry "${generated_dir}/${name}.ts")
    set(entry_imports "")
    foreach(test_file IN LISTS test_files)
        cmake_path(RELATIVE_PATH test_file BASE_DIRECTORY "${generated_dir}"
            OUTPUT_VARIABLE import_path)
        # TSTL cannot resolve relative imports with an extension
        string(REGEX REPLACE "\\.tsx?$" "" import_path "${import_path}")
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

    _cogs_generated_paths(test_paths "${project_file}" "${generated_dir}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${project_file}")
    set(test_project "${generated_dir}/tsconfig.json")
    file(CONFIGURE OUTPUT "${test_project}" CONTENT
"{
  \"extends\": \"${project_file}\",
  \"compilerOptions\": { \"paths\": ${test_paths} },
  \"include\": [\"${project_dir}/src\", \"${entry}\"],
  \"tstl\": { \"luaBundleEntry\": \"${entry}\" }
}
" @ONLY)

    set(bundle "${CMAKE_BINARY_DIR}/scripts/${name}/${name}.lua")
    _cogs_add_bundle_command("${test_project}" "${name}"
        "Compiling the tests in ${arg_PROJECT} to ${name}.lua"
        ${script_sources} "${entry}" "${project_file}")
    add_custom_target(${name}_bundle ALL DEPENDS "${bundle}" "${bundle}.map")

    cmake_path(RELATIVE_PATH bundle BASE_DIRECTORY "${COGS_ENGINE_ROOT}"
        OUTPUT_VARIABLE bundle_from_repo)
    add_test(NAME ${name} COMMAND cogs_headless test "${bundle_from_repo}"
        WORKING_DIRECTORY "${COGS_ENGINE_ROOT}")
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
    _cogs_glob_scripts(script_sources "${project_dir}")

    set(bundle "${CMAKE_BINARY_DIR}/scripts/${name}/${name}.lua")
    _cogs_add_bundle_command("${project_file}" "${name}" "Compiling ${arg_PROJECT} to ${name}.lua"
        ${script_sources})
    add_custom_target(${name}_bundle ALL DEPENDS "${bundle}" "${bundle}.map")

    cmake_path(RELATIVE_PATH bundle BASE_DIRECTORY "${COGS_ENGINE_ROOT}"
        OUTPUT_VARIABLE bundle_from_repo)
    cmake_path(RELATIVE_PATH replay_file BASE_DIRECTORY "${COGS_ENGINE_ROOT}"
        OUTPUT_VARIABLE replay_from_repo)
    add_test(NAME ${name} COMMAND cogs_headless replay "${bundle_from_repo}" "${replay_from_repo}"
        WORKING_DIRECTORY "${COGS_ENGINE_ROOT}")
    set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "final state hash ${arg_HASH}")
endfunction()

# cogs_add_script_report_test(<name> PROJECT <tsconfig> REPORT <report.json> [ENTRY <file>]
# [EXPECT_FIXED]) bundles ENTRY, a path from the project's folder and by default its
# tstl.luaBundleEntry, which must export runReplay (see replayFile in packages/engine), into
# ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and registers the CTest test <name>, which plays the
# report with `cogs_headless replay` and passes only when the game ends in the report's state and,
# with EXPECT_FIXED, accepts the action the report's error is about. A devOnly report needs an entry
# that also imports the game's debug code.
function(cogs_add_script_report_test name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "EXPECT_FIXED" "PROJECT;REPORT;ENTRY" "")
    if(NOT arg_PROJECT OR NOT arg_REPORT)
        message(FATAL_ERROR "cogs_add_script_report_test(${name}) needs PROJECT and REPORT")
    endif()
    if(NOT TARGET cogs_headless)
        message(FATAL_ERROR "cogs_add_script_report_test(${name}): cogs_headless is not defined yet")
    endif()
    cmake_path(ABSOLUTE_PATH arg_PROJECT BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        NORMALIZE OUTPUT_VARIABLE project_file)
    cmake_path(GET project_file PARENT_PATH project_dir)
    cmake_path(ABSOLUTE_PATH arg_REPORT BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        NORMALIZE OUTPUT_VARIABLE report_file)
    _cogs_glob_scripts(script_sources "${project_dir}")
    _cogs_generate_bundle_project("${project_file}" "${name}" "${arg_ENTRY}")
    _cogs_bundle_project(bundle_project "${name}")
    _cogs_add_bundle_command("${bundle_project}" "${name}" "Compiling ${arg_PROJECT} to ${name}.lua"
        ${script_sources} "${project_file}")
    set(bundle "${CMAKE_BINARY_DIR}/scripts/${name}/${name}.lua")
    add_custom_target(${name}_bundle ALL DEPENDS "${bundle}" "${bundle}.map")

    cmake_path(RELATIVE_PATH bundle BASE_DIRECTORY "${COGS_ENGINE_ROOT}"
        OUTPUT_VARIABLE bundle_from_repo)
    cmake_path(RELATIVE_PATH report_file BASE_DIRECTORY "${COGS_ENGINE_ROOT}"
        OUTPUT_VARIABLE report_from_repo)
    set(expect_fixed "")
    if(arg_EXPECT_FIXED)
        set(expect_fixed --expect-fixed)
    endif()
    add_test(NAME ${name} COMMAND cogs_headless replay "${bundle_from_repo}" "${report_from_repo}"
        ${expect_fixed} WORKING_DIRECTORY "${COGS_ENGINE_ROOT}")
endfunction()

# cogs_add_declared_natives(<target> <typings> <module>) reads the functions a native.d.ts declares
# in cogs_native, whenever it changes, into cogs/<module>/declared_natives.inc on <target>'s include
# path: a quoted name and a comma a line, for checking against the ones that are registered.
function(cogs_add_declared_natives target typings module)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${typings}")
    file(STRINGS "${typings}" declared_lines REGEX "^[ ]+function [a-z_]+[<(]")
    set(names "")
    foreach(line IN LISTS declared_lines)
        string(REGEX REPLACE "^[ ]+function ([a-z_]+).*" "\\1" name "${line}")
        list(APPEND names "${name}")
    endforeach()
    list(REMOVE_DUPLICATES names)
    list(SORT names)
    set(names_text "")
    foreach(name IN LISTS names)
        string(APPEND names_text "\"${name}\",\n")
    endforeach()
    cmake_path(RELATIVE_PATH typings BASE_DIRECTORY "${COGS_ENGINE_ROOT}"
        OUTPUT_VARIABLE typings_from_repo)
    set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
    file(CONFIGURE OUTPUT "${generated_dir}/cogs/${module}/declared_natives.inc"
        CONTENT "// Generated from ${typings_from_repo} by cogs_add_declared_natives.\n${names_text}")
    target_include_directories(${target} PRIVATE "${generated_dir}")
endfunction()

# cogs_add_scripted_app(<target> PROJECT <tsconfig> ASSETS <dir> SOURCES <main.cpp>...
# [SHELL <shell.html>] [MODULES <module>...] [DEBUG <library>...|none] [DEBUG_ENTRY <file>]) adds a
# game executable: the sources (usually one file with COGS_SCRIPTED_APP_MAIN), linked with
# ScriptedApp, and the project's bundle as ${CMAKE_BINARY_DIR}/scripts/<target>/<target>.lua. It
# defines COGS_APP_BUNDLE and COGS_APP_ASSETS_DIR for the sources: the build and source trees
# natively, the preloaded /scripts/<target> and /assets on web, where the executable is an .html
# (from SHELL when given).
# Natively it also writes ${CMAKE_BINARY_DIR}/dev/<target>.json, which tools/dev.py reads to find
# the project, the bundle and the executable. MODULES names the optional engine parts to link, of
# which there is one: ui, the layout of nodes with a layout style. DEBUG names the debug libraries
# to link beside the debug host (see cogs_link_debug), all of them by default and with none no other;
# those the build leaves out, as a release build does every one, are passed over. DEBUG_ENTRY, a path
# from the project's folder, is the file bundled instead of the project's entry when the debug host
# is built: it imports the game's debug code, then the entry.
function(cogs_add_scripted_app target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "PROJECT;ASSETS;SHELL;DEBUG_ENTRY"
        "SOURCES;MODULES;DEBUG")
    if(NOT arg_PROJECT OR NOT arg_ASSETS OR NOT arg_SOURCES)
        message(FATAL_ERROR "cogs_add_scripted_app(${target}) needs PROJECT, ASSETS and SOURCES")
    endif()
    cmake_path(ABSOLUTE_PATH arg_ASSETS BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        NORMALIZE OUTPUT_VARIABLE assets_dir)
    add_executable(${target} ${arg_SOURCES})
    target_link_libraries(${target} PRIVATE cogs_game_app)
    foreach(module IN LISTS arg_MODULES)
        if(NOT module STREQUAL "ui")
            message(FATAL_ERROR "cogs_add_scripted_app(${target}): there is no module ${module}")
        endif()
        target_link_libraries(${target} PRIVATE cogs_${module})
        string(TOUPPER "${module}" module_name)
        target_compile_definitions(${target} PRIVATE COGS_APP_MODULE_${module_name})
    endforeach()
    if(NOT arg_DEBUG)
        set(arg_DEBUG ${COGS_DEBUG_LIBRARIES})
    elseif(arg_DEBUG STREQUAL "none")
        set(arg_DEBUG "")
    endif()
    cogs_link_debug(${target} ${arg_DEBUG})
    cmake_path(IS_PREFIX COGS_ENGINE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" is_engine_app)
    if(is_engine_app) # a game elsewhere picks its own warnings
        cogs_target_warnings(${target})
    endif()
    cogs_copy_runtime_dlls(${target})
    set(bundle_entry "")
    if(TARGET cogs_debug_script AND arg_DEBUG_ENTRY)
        set(bundle_entry ENTRY "${arg_DEBUG_ENTRY}")
    endif()
    cogs_add_scripts(${target} PROJECT "${arg_PROJECT}" OUTPUT_NAME ${target} ${bundle_entry})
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
        configure_file("${COGS_ENGINE_ROOT}/engine/storage/web/storage_pre.js"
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
        _cogs_bundle_project(bundle_project ${target})
        file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/dev/${target}.json" CONTENT
"{\"project\": \"${bundle_project}\", \"bundle\": \"${bundle}\", \"executable\": \"$<TARGET_FILE:${target}>\"}
")
    endif()
endfunction()
