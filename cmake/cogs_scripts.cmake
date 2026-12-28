# TypeScript scripts, compiled to one Lua bundle per project at build time.
#
# cogs_add_scripts(<target> PROJECT <tsconfig> OUTPUT_NAME <name> [ENTRY <file>]) builds ENTRY, by
# default the project's tstl.luaBundleEntry, and what it imports with TypeScriptToLua (through
# tools/build_script_bundle.mjs) into ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and
# <name>.lua.map, before <target> builds. A type error in those files fails the build. On web the
# directory is preloaded into <target> at /scripts/<name>.
# A project outside the engine's folder gets .cogs/engine, a link to the engine, beside its tsconfig:
# TypeScriptToLua bundles only files under the project's own folder.
# Needs the engine's npm workspace, which is installed below when the engine is a subproject and
# otherwise by `npm ci` in the engine's folder.

# Sets out_var to whether node_modules is missing, older than the lock file or half installed.
function(_cogs_needs_node_modules out_var lock_file unfinished)
    set(is_needed FALSE)
    # npm writes its own lock file last; IS_NEWER_THAN is also true when that is missing
    if(EXISTS "${unfinished}"
            OR "${lock_file}" IS_NEWER_THAN "${COGS_ENGINE_ROOT}/node_modules/.package-lock.json")
        set(is_needed TRUE)
    endif()
    set(${out_var} ${is_needed} PARENT_SCOPE)
endfunction()

# Runs npm ci in the engine's folder when it is needed. Builds that share the engine take turns.
function(_cogs_install_node_modules)
    set(lock_file "${COGS_ENGINE_ROOT}/package-lock.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${lock_file}")
    set(unfinished "${COGS_ENGINE_ROOT}/.npm-ci-unfinished") # there until npm ci succeeds
    _cogs_needs_node_modules(is_needed "${lock_file}" "${unfinished}")
    if(NOT is_needed)
        return()
    endif()
    file(LOCK "${COGS_ENGINE_ROOT}/.npm-ci.lock" GUARD FUNCTION)
    _cogs_needs_node_modules(is_needed "${lock_file}" "${unfinished}") # another build may have run it
    if(NOT is_needed)
        return()
    endif()
    cmake_path(GET COGS_NODE PARENT_PATH node_dir)
    # on Windows plain npm is a shell script
    find_program(COGS_NPM NAMES npm.cmd npm HINTS "${node_dir}" REQUIRED)
    message(STATUS "Installing the engine's script tools (npm ci in ${COGS_ENGINE_ROOT})")
    file(TOUCH "${unfinished}")
    # npm itself starts the first node on PATH
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env --modify "PATH=path_list_prepend:${node_dir}"
            "${COGS_NPM}" ci --include=dev --no-audit --no-fund
        WORKING_DIRECTORY "${COGS_ENGINE_ROOT}" RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "npm ci failed in ${COGS_ENGINE_ROOT}: ${result}")
    endif()
    file(REMOVE "${unfinished}")
endfunction()

set(npm "${COGS_NPM}") # read in every configure, or CMake warns that a -DCOGS_NPM was not used
if(NOT PROJECT_IS_TOP_LEVEL)
    _cogs_install_node_modules()
endif()

# Sets out_var to the folder link leads to, or to nothing when it leads nowhere.
function(_cogs_linked_dir out_var link)
    set(linked_dir "")
    if(EXISTS "${link}")
        if(CMAKE_HOST_WIN32 AND IS_SYMLINK "${link}")
            file(READ_SYMLINK "${link}" link) # REAL_PATH follows no junction before CMake 4
            string(REGEX REPLACE [[^\\\?\?\\]] "" link "${link}") # \??\C:\engine
            file(TO_CMAKE_PATH "${link}" link)
        endif()
        file(REAL_PATH "${link}" linked_dir)
    endif()
    set(${out_var} "${linked_dir}" PARENT_SCOPE)
endfunction()

# Makes link a link to the engine's folder, replacing one that points elsewhere: a junction on
# Windows, which needs no privilege, and a symbolic link on other systems.
function(_cogs_link_engine link)
    file(REAL_PATH "${COGS_ENGINE_ROOT}" engine_dir)
    _cogs_linked_dir(linked_dir "${link}")
    if(linked_dir STREQUAL engine_dir)
        return()
    endif()
    cmake_path(GET link PARENT_PATH parent_dir)
    file(MAKE_DIRECTORY "${parent_dir}")
    cmake_path(NATIVE_PATH link native_link)
    if(IS_SYMLINK "${link}")
        if(CMAKE_HOST_WIN32)
            execute_process(COMMAND cmd /c rmdir "${native_link}") # the link, never what it points to
        else()
            file(REMOVE "${link}")
        endif()
    endif()
    if(CMAKE_HOST_WIN32)
        cmake_path(NATIVE_PATH engine_dir native_engine)
        execute_process(COMMAND cmd /c mklink /J "${native_link}" "${native_engine}"
            OUTPUT_QUIET ERROR_VARIABLE reason)
    else()
        execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink "${engine_dir}" "${link}"
            ERROR_VARIABLE reason)
    endif()
    string(STRIP "${reason}" reason)
    _cogs_linked_dir(linked_dir "${link}")
    if(NOT linked_dir STREQUAL engine_dir)
        message(FATAL_ERROR "cannot link ${link} to the engine in ${engine_dir}: ${reason}\n"
            "If something else is at that path, delete it and configure again.")
    endif()
endfunction()

# Sets out_root to the folder the project's modules and tests are named from: the engine's for a
# project inside it, else the project's own; and out_engine to where that folder has the engine,
# which outside it is a link made here.
function(_cogs_script_root out_root out_engine project_dir)
    cmake_path(IS_PREFIX COGS_ENGINE_ROOT "${project_dir}" NORMALIZE is_inside_engine)
    if(is_inside_engine)
        set(root "${COGS_ENGINE_ROOT}")
        set(engine "${COGS_ENGINE_ROOT}")
    else()
        set(root "${project_dir}")
        set(engine "${project_dir}/.cogs/engine")
        _cogs_link_engine("${engine}")
    endif()
    set(${out_root} "${root}" PARENT_SCOPE)
    set(${out_engine} "${engine}" PARENT_SCOPE)
endfunction()

# Adds the command that builds project_file into ${CMAKE_BINARY_DIR}/scripts/<name>/<name>.lua and
# its map, naming files in errors from root; the remaining arguments are extra files it depends on.
function(_cogs_add_bundle_command project_file name root comment)
    set(builder "${COGS_ENGINE_ROOT}/tools/build_script_bundle.mjs")
    set(output_dir "${CMAKE_BINARY_DIR}/scripts/${name}")
    set(bundle "${output_dir}/${name}.lua")
    add_custom_command(
        OUTPUT "${bundle}" "${bundle}.map"
        COMMAND "${COGS_NODE}" "${builder}" "${project_file}" "${output_dir}" "${name}"
        DEPENDS ${ARGN} "${project_file}" "${COGS_ENGINE_ROOT}/tsconfig.base.json"
            "${COGS_ENGINE_ROOT}/tsconfig.game.json" "${COGS_ENGINE_ROOT}/package-lock.json"
            "${builder}"
        WORKING_DIRECTORY "${root}"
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

# Sets out_var to the JSON "compilerOptions" of a generated tsconfig in generated_dir: "paths" with
# @cogs/engine, then the project file's own entries; and outside the engine's folder a "rootDir",
# which inside it is inherited. TSTL resolves an inherited entry against generated_dir and joins each
# target onto it, so every target is rewritten relative to that directory.
function(_cogs_generated_options out_var project_file generated_dir)
    cmake_path(GET project_file PARENT_PATH project_dir)
    _cogs_script_root(root engine_dir "${project_dir}")
    cmake_path(RELATIVE_PATH engine_dir BASE_DIRECTORY "${generated_dir}")
    set(engine_src "${engine_dir}/packages/engine/src")
    set(paths "{}")
    string(JSON paths SET "${paths}" "@cogs/engine" "[\"${engine_src}/index.ts\"]")
    string(JSON paths SET "${paths}" "@cogs/engine/*" "[\"${engine_src}/*\"]")

    file(READ "${project_file}" project_json)
    string(JSON count ERROR_VARIABLE no_paths LENGTH "${project_json}" compilerOptions paths)
    if(NOT no_paths AND count GREATER 0)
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
    set(options "{}")
    string(JSON options SET "${options}" paths "${paths}")
    if(NOT root STREQUAL COGS_ENGINE_ROOT)
        string(JSON options SET "${options}" rootDir "\"${root}\"")
    endif()
    set(${out_var} "${options}" PARENT_SCOPE)
endfunction()

# Sets out_var to where cogs_add_scripts generates the tsconfig of the bundle <name>.
function(_cogs_bundle_project out_var name)
    set(${out_var} "${CMAKE_BINARY_DIR}/script_projects/${name}/tsconfig.json" PARENT_SCOPE)
endfunction()

# Sets out_var to the project's own entry, its tstl.luaBundleEntry, as an absolute path.
function(_cogs_project_entry out_var project_file)
    file(READ "${project_file}" project_json)
    string(JSON entry ERROR_VARIABLE no_entry GET "${project_json}" tstl luaBundleEntry)
    if(no_entry)
        message(FATAL_ERROR "${project_file} has no tstl.luaBundleEntry")
    endif()
    cmake_path(GET project_file PARENT_PATH project_dir)
    cmake_path(ABSOLUTE_PATH entry BASE_DIRECTORY "${project_dir}" NORMALIZE)
    set(${out_var} "${entry}" PARENT_SCOPE)
endfunction()

# Sets out_var to where the generated entry <kind>/<name>.ts of a project goes: in the build tree, or
# in .cogs/ for a project outside the engine, whose files must all be under its folder.
function(_cogs_generated_entry out_var project_dir kind name)
    _cogs_script_root(root engine_dir "${project_dir}")
    if(root STREQUAL COGS_ENGINE_ROOT)
        set(entry "${CMAKE_BINARY_DIR}/${kind}/${name}/${name}.ts")
    else()
        set(entry "${root}/.cogs/${kind}/${name}.ts")
    endif()
    set(${out_var} "${entry}" PARENT_SCOPE)
endfunction()

# Sets out_var to a line for the script importer that imports each of the remaining arguments.
function(_cogs_script_imports out_var importer)
    cmake_path(GET importer PARENT_PATH importer_dir)
    set(imports "")
    foreach(script IN LISTS ARGN)
        cmake_path(RELATIVE_PATH script BASE_DIRECTORY "${importer_dir}" OUTPUT_VARIABLE import_path)
        # TSTL cannot resolve relative imports with an extension
        string(REGEX REPLACE "\\.tsx?$" "" import_path "${import_path}")
        if(NOT import_path MATCHES "^\\.")
            set(import_path "./${import_path}")
        endif()
        string(APPEND imports "import \"${import_path}\";\n")
    endforeach()
    set(${out_var} "${imports}" PARENT_SCOPE)
endfunction()

# Writes the tsconfig of the bundle <name>: the project with entry as its only file, because TSTL
# bundles every file a project includes, its tests too. An empty entry means the project's own.
function(_cogs_generate_bundle_project project_file name entry)
    cmake_path(GET project_file PARENT_PATH project_dir)
    if(NOT entry)
        _cogs_project_entry(entry "${project_file}")
    endif()
    cmake_path(ABSOLUTE_PATH entry BASE_DIRECTORY "${project_dir}" NORMALIZE)
    if(NOT EXISTS "${entry}")
        message(FATAL_ERROR "the entry of the bundle ${name} does not exist: ${entry}")
    endif()

    _cogs_bundle_project(bundle_project "${name}")
    cmake_path(GET bundle_project PARENT_PATH generated_dir)
    _cogs_generated_options(options "${project_file}" "${generated_dir}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${project_file}")
    file(CONFIGURE OUTPUT "${bundle_project}" CONTENT
"{
  \"extends\": \"${project_file}\",
  \"compilerOptions\": ${options},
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
    if(arg_ENTRY) # which may be generated, outside src/
        cmake_path(ABSOLUTE_PATH arg_ENTRY BASE_DIRECTORY "${project_dir}" NORMALIZE)
        list(APPEND script_sources "${arg_ENTRY}")
    endif()

    _cogs_generate_bundle_project("${project_file}" "${arg_OUTPUT_NAME}" "${arg_ENTRY}")
    _cogs_bundle_project(bundle_project "${arg_OUTPUT_NAME}")
    set(output_dir "${CMAKE_BINARY_DIR}/scripts/${arg_OUTPUT_NAME}")
    set(bundle "${output_dir}/${arg_OUTPUT_NAME}.lua")
    _cogs_script_root(root engine_dir "${project_dir}")
    _cogs_add_bundle_command("${bundle_project}" "${arg_OUTPUT_NAME}" "${root}"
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
# it with `cogs_headless test` from the engine's folder, or the project's when it is outside that (so
# failures name .ts files relative to it).
# A TSTL bundle has one entry file, so an entry importing each test file is generated in the build
# tree (in .cogs/script_tests/ for a project outside the engine, whose files must all be under its
# folder), with a tsconfig that extends the project's; both are rewritten only when the set of test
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
    _cogs_script_root(root engine_dir "${project_dir}")
    _cogs_generated_entry(entry "${project_dir}" script_tests ${name})
    _cogs_script_imports(entry_imports "${entry}" ${test_files})
    file(CONFIGURE OUTPUT "${entry}" CONTENT
"// Generated by cogs_add_script_tests from ${arg_PROJECT}: every test file, and the exports
// cogs_headless calls.
${entry_imports}
export { nextFailure, runTests } from \"@cogs/engine/testing\";
" @ONLY)

    _cogs_generated_options(options "${project_file}" "${generated_dir}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${project_file}")
    set(test_project "${generated_dir}/tsconfig.json")
    file(CONFIGURE OUTPUT "${test_project}" CONTENT
"{
  \"extends\": \"${project_file}\",
  \"compilerOptions\": ${options},
  \"include\": [\"${project_dir}/src\", \"${entry}\"],
  \"tstl\": { \"luaBundleEntry\": \"${entry}\" }
}
" @ONLY)

    set(bundle "${CMAKE_BINARY_DIR}/scripts/${name}/${name}.lua")
    _cogs_add_bundle_command("${test_project}" "${name}" "${root}"
        "Compiling the tests in ${arg_PROJECT} to ${name}.lua"
        ${script_sources} "${entry}" "${project_file}")
    add_custom_target(${name}_bundle ALL DEPENDS "${bundle}" "${bundle}.map")

    cmake_path(RELATIVE_PATH bundle BASE_DIRECTORY "${root}"
        OUTPUT_VARIABLE bundle_from_root)
    add_test(NAME ${name} COMMAND cogs_headless test "${bundle_from_root}"
        WORKING_DIRECTORY "${root}")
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

    _cogs_script_root(root engine_dir "${project_dir}")
    _cogs_generate_bundle_project("${project_file}" "${name}" "")
    _cogs_bundle_project(bundle_project "${name}")

    set(bundle "${CMAKE_BINARY_DIR}/scripts/${name}/${name}.lua")
    _cogs_add_bundle_command("${bundle_project}" "${name}" "${root}"
        "Compiling ${arg_PROJECT} to ${name}.lua" ${script_sources} "${project_file}")
    add_custom_target(${name}_bundle ALL DEPENDS "${bundle}" "${bundle}.map")

    cmake_path(RELATIVE_PATH bundle BASE_DIRECTORY "${root}"
        OUTPUT_VARIABLE bundle_from_root)
    cmake_path(RELATIVE_PATH replay_file BASE_DIRECTORY "${root}"
        OUTPUT_VARIABLE replay_from_root)
    add_test(NAME ${name} COMMAND cogs_headless replay "${bundle_from_root}" "${replay_from_root}"
        WORKING_DIRECTORY "${root}")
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
    _cogs_script_root(root engine_dir "${project_dir}")
    _cogs_add_bundle_command("${bundle_project}" "${name}" "${root}"
        "Compiling ${arg_PROJECT} to ${name}.lua" ${script_sources} "${project_file}")
    set(bundle "${CMAKE_BINARY_DIR}/scripts/${name}/${name}.lua")
    add_custom_target(${name}_bundle ALL DEPENDS "${bundle}" "${bundle}.map")

    cmake_path(RELATIVE_PATH bundle BASE_DIRECTORY "${root}"
        OUTPUT_VARIABLE bundle_from_root)
    cmake_path(RELATIVE_PATH report_file BASE_DIRECTORY "${root}"
        OUTPUT_VARIABLE report_from_root)
    set(expect_fixed "")
    if(arg_EXPECT_FIXED)
        set(expect_fixed --expect-fixed)
    endif()
    add_test(NAME ${name} COMMAND cogs_headless replay "${bundle_from_root}" "${report_from_root}"
        ${expect_fixed} WORKING_DIRECTORY "${root}")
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

# Sets out_var to a generated source file that is a scripted app's whole program.
function(_cogs_generate_app_main out_var target)
    set(main_file "${CMAKE_CURRENT_BINARY_DIR}/${target}_main.cpp")
    file(CONFIGURE OUTPUT "${main_file}" CONTENT
"// Generated by cogs_add_scripted_app(${target}).

#include \"cogs/game/scripted_app_main.h\"

COGS_SCRIPTED_APP_MAIN(COGS_APP_BUNDLE, COGS_APP_ASSETS_DIR)
" @ONLY)
    set(${out_var} "${main_file}" PARENT_SCOPE)
endfunction()

# Sets out_var to a generated entry that loads displays, then the project's own entry.
function(_cogs_generate_display_entry out_var target project displays)
    cmake_path(ABSOLUTE_PATH project BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE)
    cmake_path(GET project PARENT_PATH project_dir)
    cmake_path(ABSOLUTE_PATH displays BASE_DIRECTORY "${project_dir}" NORMALIZE)
    _cogs_project_entry(project_entry "${project}")
    _cogs_generated_entry(entry "${project_dir}" script_entries ${target})
    _cogs_script_imports(imports "${entry}" "${displays}" "${project_entry}")
    file(CONFIGURE OUTPUT "${entry}" CONTENT
"// Generated by cogs_add_scripted_app(${target}): the game's displays, then the game.
${imports}" @ONLY)
    set(${out_var} "${entry}" PARENT_SCOPE)
endfunction()

# Sets out_var to the engine's page for a game, engine/game/web/shell.html, written with this title.
function(_cogs_generate_shell out_var target title)
    string(REPLACE "&" "&amp;" COGS_PAGE_TITLE "${title}")
    string(REPLACE "<" "&lt;" COGS_PAGE_TITLE "${COGS_PAGE_TITLE}")
    set(shell_file "${CMAKE_CURRENT_BINARY_DIR}/${target}_shell.html")
    configure_file("${COGS_ENGINE_ROOT}/engine/game/web/shell.html" "${shell_file}" @ONLY)
    set(${out_var} "${shell_file}" PARENT_SCOPE)
endfunction()

# Builds a scripted app into stage_dir with all it needs to run there: its runtime libraries, assets/,
# engine_assets/ and scripts/. On web Emscripten has packed those into the files it writes.
function(_cogs_stage_app target stage_dir assets_dir engine_assets_dir bundle)
    set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${stage_dir}")
    if(EMSCRIPTEN)
        return()
    endif()
    set(stage_script "${COGS_ENGINE_ROOT}/cmake/cogs_stage.cmake")
    # has no output, so that every build picks up a changed, new or deleted asset
    add_custom_target(${target}_stage
        COMMAND "${CMAKE_COMMAND}" "-DFROM=${assets_dir}" "-DTO=${stage_dir}/assets"
            -P "${stage_script}"
        COMMAND "${CMAKE_COMMAND}" "-DFROM=${engine_assets_dir}" "-DTO=${stage_dir}/engine_assets"
            -P "${stage_script}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${stage_dir}/scripts"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${bundle}" "${bundle}.map"
            "${stage_dir}/scripts"
        COMMENT "Staging ${target} in ${stage_dir}"
        VERBATIM)
    add_dependencies(${target}_stage ${target}_scripts_${target})
    add_dependencies(${target} ${target}_stage)
    if(MSVC)
        # a build with debug information names its .pdb without the folder
        target_link_options(${target} PRIVATE "/PDBALTPATH:%_PDB%")
    elseif(APPLE)
        set_target_properties(${target} PROPERTIES BUILD_WITH_INSTALL_RPATH ON
            INSTALL_RPATH "@executable_path")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_FILE:cogs::webgpu>
                $<TARGET_FILE_DIR:${target}>)
    endif()
endfunction()

# cogs_add_scripted_app(<target> PROJECT <tsconfig> ASSETS <dir> [SOURCES <main.cpp>...]
# [TITLE <title>] [SHELL <shell.html>] [MODULES <module>...] [DEBUG <library>...|none]
# [DEBUG_FLAG] [STAGED] [DEBUG_ENTRY <file>] [DISPLAY_ENTRY <file>]) adds a game executable: the sources (one file with
# COGS_SCRIPTED_APP_MAIN, generated when none are given), linked with ScriptedApp, and the project's
# bundle as
# ${CMAKE_BINARY_DIR}/scripts/<target>/<target>.lua. It defines COGS_APP_BUNDLE, COGS_APP_ASSETS_DIR
# and COGS_APP_ENGINE_ASSETS_DIR (packages/engine/assets, searched after the game's) for the sources:
# the build and source trees natively, the preloaded /scripts/<target>, /assets and /engine_assets on
# web, where the executable is an .html, from SHELL when given and otherwise from the engine's shell
# with TITLE, by default the target's name. With STAGED the executable, or the page's files, are built
# into ${CMAKE_BINARY_DIR}/dist/<target>/, which natively also gets the runtime libraries, assets/,
# engine_assets/ and scripts/: the three defines are then relative and the folder runs from anywhere.
# Natively it also writes ${CMAKE_BINARY_DIR}/dev/<target>.json, which tools/dev.py reads to find
# the project, the bundle and the executable. MODULES names the optional engine parts to link, of
# which there is one: ui, the layout of nodes with a layout style. DEBUG names the debug libraries
# to link beside the debug host (see cogs_link_debug), all of them by default and with none no other;
# those the build leaves out (see cogs_profile.cmake) are passed over. With
# DEBUG_FLAG what is linked stays off until the app is started with --debug, which the engine's shell
# passes on for ?debug. DEBUG_ENTRY and DISPLAY_ENTRY are paths from the project's folder. When the write tools are built, DEBUG_ENTRY is bundled instead
# of the project's entry: it imports the game's debug code, then the entry. Otherwise, when the script
# bridge is built, DISPLAY_ENTRY, which imports only what may be in an optimised build, is loaded
# before the project's entry.
function(cogs_add_scripted_app target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "DEBUG_FLAG;STAGED" "PROJECT;ASSETS;TITLE;SHELL;DEBUG_ENTRY;DISPLAY_ENTRY"
        "SOURCES;MODULES;DEBUG")
    if(NOT arg_PROJECT OR NOT arg_ASSETS)
        message(FATAL_ERROR "cogs_add_scripted_app(${target}) needs PROJECT and ASSETS")
    endif()
    if(NOT arg_SOURCES)
        _cogs_generate_app_main(arg_SOURCES ${target})
    endif()
    cmake_path(ABSOLUTE_PATH arg_ASSETS BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        NORMALIZE OUTPUT_VARIABLE assets_dir)
    set(engine_assets_dir "${COGS_ENGINE_ROOT}/packages/engine/assets")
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
    if(arg_DEBUG_FLAG)
        target_compile_definitions(${target} PRIVATE COGS_APP_NEEDS_DEBUG_FLAG)
    endif()
    cmake_path(IS_PREFIX COGS_ENGINE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" is_engine_app)
    if(is_engine_app) # a game elsewhere picks its own warnings
        cogs_target_warnings(${target})
    else()
        cogs_hide_private_paths(${target}) # the engine's folders have the options already
    endif()
    cogs_copy_runtime_dlls(${target})
    set(bundle_entry "")
    if(TARGET cogs_debug_tools AND arg_DEBUG_ENTRY)
        set(bundle_entry ENTRY "${arg_DEBUG_ENTRY}")
    elseif(TARGET cogs_debug_script AND arg_DISPLAY_ENTRY)
        _cogs_generate_display_entry(display_entry ${target} "${arg_PROJECT}" "${arg_DISPLAY_ENTRY}")
        set(bundle_entry ENTRY "${display_entry}")
    endif()
    cogs_add_scripts(${target} PROJECT "${arg_PROJECT}" OUTPUT_NAME ${target} ${bundle_entry})
    set(bundle "${CMAKE_BINARY_DIR}/scripts/${target}/${target}.lua")
    if(arg_STAGED)
        _cogs_stage_app(${target} "${CMAKE_BINARY_DIR}/dist/${target}" "${assets_dir}"
            "${engine_assets_dir}" "${bundle}")
    endif()
    if(EMSCRIPTEN)
        cogs_preload_directory(${target} "${assets_dir}" /assets)
        cogs_preload_directory(${target} "${engine_assets_dir}" /engine_assets)
        target_compile_definitions(${target} PRIVATE
            COGS_APP_BUNDLE="/scripts/${target}/${target}.lua" COGS_APP_ASSETS_DIR="/assets"
            COGS_APP_ENGINE_ASSETS_DIR="/engine_assets")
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
        else()
            if(NOT arg_TITLE)
                set(arg_TITLE "${target}")
            endif()
            _cogs_generate_shell(shell_file ${target} "${arg_TITLE}")
        endif()
        target_link_options(${target} PRIVATE "--shell-file=${shell_file}")
        set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${shell_file}")
    else()
        if(arg_STAGED)
            target_compile_definitions(${target} PRIVATE
                COGS_APP_BUNDLE="scripts/${target}.lua" COGS_APP_ASSETS_DIR="assets"
                COGS_APP_ENGINE_ASSETS_DIR="engine_assets")
        else()
            target_compile_definitions(${target} PRIVATE
                COGS_APP_BUNDLE="${bundle}" COGS_APP_ASSETS_DIR="${assets_dir}"
                COGS_APP_ENGINE_ASSETS_DIR="${engine_assets_dir}")
        endif()
        _cogs_bundle_project(bundle_project ${target})
        file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/dev/${target}.json" CONTENT
"{\"project\": \"${bundle_project}\", \"bundle\": \"${bundle}\", \"executable\": \"$<TARGET_FILE:${target}>\"}
")
    endif()
endfunction()
