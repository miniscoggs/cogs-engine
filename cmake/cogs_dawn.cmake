# Resolves the pinned Dawn and defines cogs::webgpu, the only target that provides webgpu.h.
# Native order: COGS_DAWN_LOCAL_DIR, then .cache/dawn/local (built by tools/dawn/build.py) when the
# engine is built on its own with its own cache, then the hash-checked package from the GitHub
# Release. Web uses google/dawn's emdawnwebgpu port.
include(dawn_version)

set(COGS_DAWN_CACHE_DIR "${COGS_CACHE_DIR}/dawn")
set(COGS_DAWN_LOCAL_DIR "" CACHE PATH "A Dawn install to use instead of the pinned package")
# Dawn cannot create a D3D12 device without this, and loads it only from beside webgpu_dawn.dll;
# in the cache because cogs_copy_runtime_dlls is called from other projects' folders
set(COGS_DAWN_FXC_DLL "d3dcompiler_47.dll" CACHE INTERNAL "The shader compiler Dawn loads")

# Downloads url into the Dawn cache, checks its SHA-256 and extracts it to destination once. Builds
# that share the cache take turns, and destination appears only when it is complete.
function(_cogs_dawn_fetch url sha256 destination)
    file(LOCK "${COGS_DAWN_CACHE_DIR}/cmake.lock" GUARD FUNCTION)
    set(stamp "${destination}/.cogs-sha256")
    if(EXISTS "${stamp}")
        file(READ "${stamp}" extracted_sha256)
        if(extracted_sha256 STREQUAL sha256)
            return()
        endif()
    endif()
    cmake_path(GET url FILENAME archive_name)
    set(archive "${COGS_DAWN_CACHE_DIR}/downloads/${archive_name}")
    message(STATUS "Cogs: downloading ${url}")
    file(DOWNLOAD "${url}" "${archive}" EXPECTED_HASH SHA256=${sha256} STATUS download_status)
    list(GET download_status 0 download_code)
    if(NOT download_code EQUAL 0)
        list(GET download_status 1 download_message)
        message(FATAL_ERROR "Cogs: downloading ${url} failed: ${download_message}")
    endif()
    set(unpacked "${destination}.unpacking")
    file(REMOVE_RECURSE "${unpacked}" "${destination}")
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${unpacked}")
    file(WRITE "${unpacked}/.cogs-sha256" "${sha256}")
    file(RENAME "${unpacked}" "${destination}")
endfunction()

function(_cogs_dawn_web)
    set(release "${COGS_EMDAWNWEBGPU_RELEASE}")
    set(package_dir "${COGS_DAWN_CACHE_DIR}/emdawnwebgpu-${release}")
    _cogs_dawn_fetch(
        "https://github.com/google/dawn/releases/download/${release}/emdawnwebgpu_pkg-${release}.zip"
        "${COGS_EMDAWNWEBGPU_SHA256}" "${package_dir}")
    # the port adds the include path at compile time and the bindings library at link time
    set(use_port "--use-port=${package_dir}/emdawnwebgpu_pkg/emdawnwebgpu.port.py")
    add_library(cogs::webgpu INTERFACE IMPORTED GLOBAL)
    target_compile_options(cogs::webgpu INTERFACE "${use_port}")
    target_link_options(cogs::webgpu INTERFACE "${use_port}")
endfunction()

# Returns the platform and toolchain key that name this host's package, as tools/dawn/build.py does.
function(_cogs_dawn_host_target out_platform out_toolchain)
    if(WIN32)
        set(${out_platform} "windows-x64" PARENT_SCOPE)
        set(${out_toolchain} "msvc" PARENT_SCOPE)
    elseif(APPLE)
        set(${out_platform} "macos-universal" PARENT_SCOPE)
        set(${out_toolchain} "appleclang" PARENT_SCOPE)
    else()
        message(FATAL_ERROR "Cogs: no Dawn package for ${CMAKE_SYSTEM_NAME}; set COGS_DAWN_LOCAL_DIR")
    endif()
endfunction()

function(_cogs_dawn_download out_dir)
    _cogs_dawn_host_target(platform toolchain)
    string(TOUPPER "COGS_DAWN_SHA256_${platform}_${toolchain}" hash_variable)
    string(REPLACE "-" "_" hash_variable "${hash_variable}")
    set(package "dawn-${COGS_DAWN_TAG}-${platform}-${toolchain}")
    if(COGS_DAWN_RELEASE_REPOSITORY STREQUAL "" OR COGS_DAWN_RELEASE_TAG STREQUAL ""
            OR "${${hash_variable}}" STREQUAL "")
        message(FATAL_ERROR
            "Cogs: no Dawn found. ${package} has not been published yet "
            "(COGS_DAWN_RELEASE_REPOSITORY, COGS_DAWN_RELEASE_TAG or ${hash_variable} is empty "
            "in cmake/dawn_version.cmake). Build Dawn locally with `python tools/dawn/build.py` "
            "or point COGS_DAWN_LOCAL_DIR at a Dawn install.")
    endif()
    set(package_dir "${COGS_DAWN_CACHE_DIR}/${package}")
    _cogs_dawn_fetch(
        "https://github.com/${COGS_DAWN_RELEASE_REPOSITORY}/releases/download/${COGS_DAWN_RELEASE_TAG}/${package}.zip"
        "${${hash_variable}}" "${package_dir}")
    set(${out_dir} "${package_dir}" PARENT_SCOPE)
endfunction()

function(_cogs_dawn_native)
    if(NOT COGS_DAWN_LOCAL_DIR STREQUAL "")
        set(dawn_dir "${COGS_DAWN_LOCAL_DIR}")
    elseif(PROJECT_IS_TOP_LEVEL AND COGS_CACHE_DIR PATH_EQUAL "${COGS_ENGINE_ROOT}/.cache"
            AND EXISTS "${COGS_DAWN_CACHE_DIR}/local/include/webgpu/webgpu.h")
        set(dawn_dir "${COGS_DAWN_CACHE_DIR}/local")
    else()
        _cogs_dawn_download(dawn_dir)
    endif()
    if(WIN32)
        set(library "${dawn_dir}/bin/webgpu_dawn.dll")
        set(import_library "${dawn_dir}/lib/webgpu_dawn.lib")
        set(shader_compiler "${dawn_dir}/bin/${COGS_DAWN_FXC_DLL}")
    else()
        set(library "${dawn_dir}/lib/libwebgpu_dawn.dylib")
        set(import_library "")
        set(shader_compiler "")
    endif()
    foreach(required
            "${dawn_dir}/include/webgpu/webgpu.h" ${library} ${import_library} ${shader_compiler})
        if(NOT EXISTS "${required}")
            message(FATAL_ERROR "Cogs: ${dawn_dir} is not a Dawn install, ${required} is missing")
        endif()
    endforeach()
    message(STATUS "Cogs: using Dawn from ${dawn_dir}")
    add_library(cogs::webgpu SHARED IMPORTED GLOBAL)
    set_target_properties(cogs::webgpu PROPERTIES
        IMPORTED_LOCATION "${library}"
        INTERFACE_INCLUDE_DIRECTORIES "${dawn_dir}/include")
    if(WIN32)
        set_target_properties(cogs::webgpu PROPERTIES IMPORTED_IMPLIB "${import_library}")
    endif()
endfunction()

if(EMSCRIPTEN)
    _cogs_dawn_web()
else()
    _cogs_dawn_native()
endif()

# Copies the DLLs an executable links (webgpu_dawn.dll and later SDL3) beside it after each build,
# and with webgpu_dawn.dll the shader compiler it loads at run time.
function(cogs_copy_runtime_dlls target)
    if(WIN32)
        set(runtime_dlls "$<TARGET_RUNTIME_DLLS:${target}>")
        set(links_dawn "$<IN_LIST:$<TARGET_FILE:cogs::webgpu>,${runtime_dlls}>")
        set(shader_compiler "$<TARGET_FILE_DIR:cogs::webgpu>/${COGS_DAWN_FXC_DLL}")
        set(copied "${runtime_dlls};$<${links_dawn}:${shader_compiler}>")
        set(copy "copy_if_different;${copied};$<TARGET_FILE_DIR:${target}>")
        add_custom_command(TARGET ${target} POST_BUILD # copying nothing is an error
            COMMAND ${CMAKE_COMMAND} -E "$<IF:$<BOOL:${runtime_dlls}>,${copy},true>"
            COMMAND_EXPAND_LISTS)
    endif()
endfunction()
