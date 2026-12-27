# WGSL with #include, resolved at build time.
#
# Included by the project, this defines cogs_add_shaders(target DIR dir): every dir/*.wgsl is
# resolved into ${CMAKE_BINARY_DIR}/shaders/<name>.wgsl and embedded in
# ${CMAKE_BINARY_DIR}/shaders/shaders.h as cogs::shaders::<name> (a std::string_view), which
# target and its consumers include as "shaders.h". One call per build tree.
#
# Run with cmake -P (as the build does), it performs that resolution. `#include "x.wgsl"` must sit
# alone on its line and names a file in the same directory; each file is pasted in at most once
# per shader, so two includes of common.wgsl do not define its structs twice, and a cycle is an
# error.

if(NOT CMAKE_SCRIPT_MODE_FILE)
    function(cogs_add_shaders target)
        cmake_parse_arguments(PARSE_ARGV 1 arg "" "DIR" "")
        if(NOT arg_DIR)
            message(FATAL_ERROR "cogs_add_shaders(${target}) needs DIR")
        endif()
        cmake_path(ABSOLUTE_PATH arg_DIR BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            NORMALIZE OUTPUT_VARIABLE shader_dir)
        # CONFIGURE_DEPENDS: a new or deleted shader re-runs configure, so DEPENDS stays complete
        file(GLOB shader_files CONFIGURE_DEPENDS "${shader_dir}/*.wgsl")
        if(NOT shader_files)
            message(FATAL_ERROR "cogs_add_shaders(${target}): no .wgsl files in ${shader_dir}")
        endif()

        set(output_dir "${CMAKE_BINARY_DIR}/shaders")
        set(header "${output_dir}/shaders.h")
        set(resolved_files "")
        foreach(shader_file IN LISTS shader_files)
            cmake_path(GET shader_file FILENAME shader_name)
            list(APPEND resolved_files "${output_dir}/${shader_name}")
        endforeach()

        # includes only name files in shader_dir, so depending on all of them is exact
        add_custom_command(
            OUTPUT "${header}" ${resolved_files}
            COMMAND "${CMAKE_COMMAND}" "-DSHADER_DIR=${shader_dir}" "-DOUTPUT_DIR=${output_dir}"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
            DEPENDS ${shader_files} "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
            COMMENT "Resolving WGSL includes into ${output_dir}"
            VERBATIM
        )
        # a public header file set, so consumers' compiles wait for the header to be generated
        target_sources(${target} PUBLIC FILE_SET cogs_shaders TYPE HEADERS
            BASE_DIRS "${output_dir}" FILES "${header}")
    endfunction()

    return()
endif()

# ---- script mode: cmake -DSHADER_DIR=... -DOUTPUT_DIR=... -P cogs_shaders.cmake ----

cmake_policy(VERSION 3.28) # a script run with -P has none set

set(raw_delimiter "cogs_wgsl")
set(raw_chunk_size 4000) # MSVC caps one string literal at 16380 bytes; adjacent ones concatenate

# Sets out_var to file_path's text with each #include line replaced by the named file's resolved
# text. include_stack lists the files being resolved, outermost first.
function(cogs_resolve_wgsl file_path include_stack out_var)
    if(file_path IN_LIST include_stack)
        list(APPEND include_stack "${file_path}")
        list(JOIN include_stack " -> " chain)
        message(FATAL_ERROR "WGSL include cycle: ${chain}")
    endif()
    get_property(already_included GLOBAL PROPERTY cogs_wgsl_included)
    if(file_path IN_LIST already_included)
        set(${out_var} "" PARENT_SCOPE)
        return()
    endif()
    set_property(GLOBAL APPEND PROPERTY cogs_wgsl_included "${file_path}")
    list(APPEND include_stack "${file_path}")

    file(READ "${file_path}" remaining)
    set(remaining "\n${remaining}") # so every include line starts with a newline
    set(include_pattern "\n[ \t]*#include[ \t]*\"([^\"\n]*)\"[ \t\r]*")
    set(resolved "")
    while(TRUE)
        string(REGEX MATCH "${include_pattern}" directive "${remaining}")
        if(NOT directive)
            break()
        endif()
        set(include_name "${CMAKE_MATCH_1}")
        string(FIND "${remaining}" "${directive}" directive_start)
        string(LENGTH "${directive}" directive_length)
        string(SUBSTRING "${remaining}" 0 ${directive_start} before)
        math(EXPR after_start "${directive_start} + ${directive_length}")
        string(SUBSTRING "${remaining}" ${after_start} -1 remaining) # starts at the line's end

        if(include_name MATCHES "[/\\]" OR NOT EXISTS "${SHADER_DIR}/${include_name}")
            message(FATAL_ERROR "${file_path}: #include \"${include_name}\" must name a file in "
                "${SHADER_DIR}")
        endif()
        cogs_resolve_wgsl("${SHADER_DIR}/${include_name}" "${include_stack}" included)
        string(APPEND resolved "${before}\n${included}")
    endwhile()
    string(APPEND resolved "${remaining}")
    string(SUBSTRING "${resolved}" 1 -1 resolved) # the newline added above
    set(${out_var} "${resolved}" PARENT_SCOPE)
endfunction()

if(NOT SHADER_DIR OR NOT OUTPUT_DIR)
    message(FATAL_ERROR "cogs_shaders.cmake needs -DSHADER_DIR and -DOUTPUT_DIR")
endif()
file(GLOB shader_files "${SHADER_DIR}/*.wgsl")
list(SORT shader_files)

set(header_text "// Generated by cmake/cogs_shaders.cmake from ${SHADER_DIR}; do not edit.\n")
string(APPEND header_text "#pragma once\n\n#include <string_view>\n\nnamespace cogs::shaders {\n")
foreach(shader_file IN LISTS shader_files)
    set_property(GLOBAL PROPERTY cogs_wgsl_included "")
    cogs_resolve_wgsl("${shader_file}" "" resolved)

    cmake_path(GET shader_file FILENAME shader_name)
    cmake_path(GET shader_file STEM shader_stem)
    file(WRITE "${OUTPUT_DIR}/${shader_name}" "${resolved}")

    string(FIND "${resolved}" ")${raw_delimiter}\"" delimiter_position)
    if(NOT delimiter_position EQUAL -1)
        message(FATAL_ERROR "${shader_file} contains )${raw_delimiter}\", which ends the literal")
    endif()
    string(MAKE_C_IDENTIFIER "${shader_stem}" identifier)
    string(APPEND header_text "\ninline constexpr std::string_view ${identifier} =")
    string(LENGTH "${resolved}" remaining_length)
    set(chunk_start 0)
    while(chunk_start LESS remaining_length)
        string(SUBSTRING "${resolved}" ${chunk_start} ${raw_chunk_size} chunk)
        string(APPEND header_text "\n    R\"${raw_delimiter}(${chunk})${raw_delimiter}\"")
        math(EXPR chunk_start "${chunk_start} + ${raw_chunk_size}")
    endwhile()
    if(remaining_length EQUAL 0)
        string(APPEND header_text " \"\"")
    endif()
    string(APPEND header_text ";\n")
endforeach()
string(APPEND header_text "\n} // namespace cogs::shaders\n")
# always rewritten, so a touched shader visibly regenerates the header
file(WRITE "${OUTPUT_DIR}/shaders.h" "${header_text}")
