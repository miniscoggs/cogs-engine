CPMAddPackage(
    NAME doctest
    GITHUB_REPOSITORY doctest/doctest
    GIT_TAG v2.5.3
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "DOCTEST_WITH_TESTS OFF" "DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF" "DOCTEST_NO_INSTALL ON"
)

add_executable(cogs_tests main.cpp assets/assets_test.cpp assets/vfs_test.cpp audio/decode_test.cpp
    core/app_config_test.cpp core/asset_id_test.cpp core/input_script_test.cpp
    core/memory_test.cpp core/slot_map_test.cpp core/time_test.cpp core/version_test.cpp
    input/input_test.cpp render/sprite_batch_test.cpp render/text_layout_test.cpp
    script/script_host_test.cpp script/source_map_test.cpp)
if(NOT EMSCRIPTEN)
    # plays through SDL's dummy driver, which needs a thread; Node has neither that nor a browser's
    # audio, so web runs only the decode tests
    target_sources(cogs_tests PRIVATE audio/voice_test.cpp)
endif()
target_link_libraries(cogs_tests PRIVATE cogs_core cogs_assets cogs_audio cogs_input cogs_render
    cogs_script_private doctest::doctest)
cogs_target_warnings(cogs_tests)

# files the tests read through the VFS, the fixtures and the project's generated assets: where
# they are natively, preloaded on web
if(EMSCRIPTEN)
    target_compile_definitions(cogs_tests PRIVATE COGS_TEST_FIXTURES_DIR="/fixtures"
        COGS_PROJECT_ASSETS_DIR="/assets")
else()
    target_compile_definitions(cogs_tests PRIVATE
        COGS_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
        COGS_PROJECT_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets")
endif()
cogs_preload_directory(cogs_tests "${CMAKE_CURRENT_SOURCE_DIR}/fixtures" /fixtures)
cogs_preload_directory(cogs_tests "${PROJECT_SOURCE_DIR}/assets" /assets)

# the fixture script project, compiled at build time; its map's sources resolve against the
# bundle's directory relative to the repository
cogs_add_scripts(cogs_tests PROJECT fixtures/scripts/tsconfig.json OUTPUT_NAME fixture)
cmake_path(RELATIVE_PATH CMAKE_BINARY_DIR BASE_DIRECTORY "${PROJECT_SOURCE_DIR}"
    OUTPUT_VARIABLE build_dir_from_repo)
target_compile_definitions(cogs_tests PRIVATE
    COGS_TEST_SCRIPT_MAP_DIR="${build_dir_from_repo}/scripts/fixture")
if(EMSCRIPTEN)
    target_compile_definitions(cogs_tests PRIVATE COGS_TEST_SCRIPTS_DIR="/scripts/fixture")
else()
    target_compile_definitions(cogs_tests PRIVATE
        COGS_TEST_SCRIPTS_DIR="${CMAKE_BINARY_DIR}/scripts/fixture")
endif()

if(EMSCRIPTEN)
    # a failed REQUIRE throws, and Emscripten cannot catch exceptions unless asked to
    target_compile_options(cogs_tests PRIVATE -fwasm-exceptions)
    target_link_options(cogs_tests PRIVATE -fwasm-exceptions)
endif()

# on web the toolchain's CMAKE_CROSSCOMPILING_EMULATOR runs this as `node cogs_tests.js`
add_test(NAME cogs_tests COMMAND cogs_tests)

add_subdirectory(gpu)
