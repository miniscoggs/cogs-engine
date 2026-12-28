cogs_add_archive(doctest
    URL "https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.tar.gz"
    SHA256 174ebc4e769928959614789c5b4e9c3d0a0f81a62bb608756b127bfebfb21331
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "DOCTEST_WITH_TESTS OFF" "DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF" "DOCTEST_NO_INSTALL ON"
)

add_executable(cogs_tests main.cpp assets/assets_test.cpp assets/vfs_test.cpp audio/decode_test.cpp
    core/app_config_test.cpp core/asset_id_test.cpp core/game_clock_test.cpp
    core/crash_handler_test.cpp core/input_script_test.cpp core/json_text_test.cpp core/log_tail_test.cpp core/memory_test.cpp core/slot_map_test.cpp core/time_test.cpp
    core/version_test.cpp game/black_box_test.cpp game/crash_record_test.cpp game/error_ladder_test.cpp game/game_runtime_test.cpp input/binding_names_test.cpp
    input/gamepad_test.cpp input/input_test.cpp render/sprite_batch_test.cpp
    render/text_layout_test.cpp script/script_host_test.cpp script/source_map_test.cpp
    storage/storage_test.cpp ui/layout_pass_test.cpp ui/ui_module_test.cpp
    view/tweens_test.cpp view/ui_router_test.cpp view/view_tree_test.cpp)
if(NOT EMSCRIPTEN)
    # plays through SDL's dummy driver, which needs a thread; Node has neither that nor a browser's
    # audio, so web runs only the decode tests
    target_sources(cogs_tests PRIVATE audio/voice_test.cpp)
    # drives an App through its host on SDL's dummy video driver, which web builds lack
    target_sources(cogs_tests PRIVATE core/app_frame_test.cpp)
    # opens SDL's virtual gamepad, which comes with HIDAPI
    target_sources(cogs_tests PRIVATE input/gamepad_device_test.cpp)
endif()
target_link_libraries(cogs_tests PRIVATE cogs_core cogs_assets cogs_audio cogs_input cogs_render
    cogs_script_private cogs_storage cogs_ui cogs_view cogs_game doctest::doctest)
cogs_target_warnings(cogs_tests)

if(COGS_DEBUG_HOST) # its commands need no window or GPU
    target_sources(cogs_tests PRIVATE debug/commands_test.cpp debug/console_state_test.cpp
        debug/script_commands_test.cpp)
    target_link_libraries(cogs_tests PRIVATE cogs_debug cogs_debug_script)
endif()

# files the tests read through the VFS, the fixtures, the project's assets and the engine's own:
# where they are natively, preloaded on web
set(engine_assets_dir "${COGS_ENGINE_ROOT}/packages/engine/assets")
# as a game's assets folder with a placeholder alone: nothing in it is packed for web
set(notes_only_dir "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/vfs/notes_only")
if(EMSCRIPTEN)
    target_compile_definitions(cogs_tests PRIVATE COGS_TEST_FIXTURES_DIR="/fixtures"
        COGS_PROJECT_ASSETS_DIR="/assets" COGS_ENGINE_ASSETS_DIR="/engine_assets"
        COGS_TEST_NOTES_ONLY_DIR="/notes_only" COGS_TEST_STORAGE_DIR="/test_storage")
else()
    target_compile_definitions(cogs_tests PRIVATE
        COGS_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
        COGS_PROJECT_ASSETS_DIR="${PROJECT_SOURCE_DIR}/assets"
        COGS_ENGINE_ASSETS_DIR="${engine_assets_dir}"
        COGS_TEST_NOTES_ONLY_DIR="${notes_only_dir}"
        COGS_TEST_STORAGE_DIR="${CMAKE_BINARY_DIR}/test_storage")
endif()
cogs_preload_directory(cogs_tests "${CMAKE_CURRENT_SOURCE_DIR}/fixtures" /fixtures)
cogs_preload_directory(cogs_tests "${PROJECT_SOURCE_DIR}/assets" /assets)
cogs_preload_directory(cogs_tests "${engine_assets_dir}" /engine_assets)
cogs_preload_directory(cogs_tests "${notes_only_dir}" /notes_only)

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
# the scripted app fixture: a game started with startGame, for GameRuntime's tests
cogs_add_scripts(cogs_tests PROJECT fixtures/scripted_app/tsconfig.json OUTPUT_NAME scripted_app)
if(EMSCRIPTEN)
    target_compile_definitions(cogs_tests PRIVATE COGS_TEST_SCRIPTED_APP_DIR="/scripts/scripted_app")
else()
    target_compile_definitions(cogs_tests PRIVATE
        COGS_TEST_SCRIPTED_APP_DIR="${CMAKE_BINARY_DIR}/scripts/scripted_app")
endif()

# the debug tools fixture with its commands but not its displays, which need a window
if(COGS_DEBUG_HOST)
    cogs_add_scripts(cogs_tests PROJECT fixtures/debug_tools/tsconfig.json OUTPUT_NAME debug_tools
        ENTRY src/debug/commands_only.ts)
    if(EMSCRIPTEN)
        target_compile_definitions(cogs_tests PRIVATE
            COGS_TEST_DEBUG_TOOLS_DIR="/scripts/debug_tools")
    else()
        target_compile_definitions(cogs_tests PRIVATE
            COGS_TEST_DEBUG_TOOLS_DIR="${CMAKE_BINARY_DIR}/scripts/debug_tools")
    endif()
endif()

# hot reload (debug desktop builds only): versions of one fixture game, swapped in by the test
if(COGS_DEV_TOOLS AND NOT EMSCRIPTEN)
    target_sources(cogs_tests PRIVATE dev/hot_reload_test.cpp)
    target_link_libraries(cogs_tests PRIVATE cogs_dev)
    cogs_add_scripts(cogs_tests PROJECT fixtures/reload/tsconfig.json OUTPUT_NAME reload_v1)
    foreach(version IN ITEMS v2 v3_replay v4_restart v5_rejects)
        cogs_add_scripts(cogs_tests PROJECT fixtures/reload/tsconfig.${version}.json
            OUTPUT_NAME reload_${version})
    endforeach()
    target_compile_definitions(cogs_tests PRIVATE COGS_TEST_RELOAD_DIR="${CMAKE_BINARY_DIR}/scripts"
        COGS_TEST_BUILD_DIR="${CMAKE_BINARY_DIR}")
endif()

if(EMSCRIPTEN)
    # a failed REQUIRE throws, and Emscripten cannot catch exceptions unless asked to
    target_compile_options(cogs_tests PRIVATE -fwasm-exceptions)
    target_link_options(cogs_tests PRIVATE -fwasm-exceptions)
endif()

# on web the toolchain's CMAKE_CROSSCOMPILING_EMULATOR runs this as `node cogs_tests.js`
add_test(NAME cogs_tests COMMAND cogs_tests)

# TypeScript tests, run by cogs_headless (natively, and under Node on web)
cogs_add_script_tests(engine_script_tests PROJECT ../packages/engine/tsconfig.json)
# --filter runs only the tests whose full name contains the text
add_test(NAME engine_script_tests_filter COMMAND cogs_headless test
    "${build_dir_from_repo}/scripts/engine_script_tests/engine_script_tests.lua"
    --filter "toHaveLength >" WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
set_tests_properties(engine_script_tests_filter PROPERTIES PASS_REGULAR_EXPRESSION "^2 passed, 0 failed")
# a bundle with failing tests must exit non-zero, after running the rest and reporting each
# failure at its TypeScript line
cogs_add_script_tests(failing_script_tests PROJECT fixtures/failing_tests/tsconfig.json)
set_tests_properties(failing_script_tests PROPERTIES WILL_FAIL TRUE)
add_test(NAME failing_script_tests_report COMMAND cogs_headless test
    "${build_dir_from_repo}/scripts/failing_script_tests/failing_script_tests.lua"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
string(CONCAT failing_report_pattern
    "FAIL tests/fixtures/failing_tests/src/mixed\\.test\\.ts:7: mixed > fails a check: "
    "toEqual: values differ at \\.score: expected 2, received 1[\r\n]+"
    "FAIL tests/fixtures/failing_tests/src/mixed\\.test\\.ts:15: mixed > fails by throwing: "
    "[^\r\n]*thrown on purpose[\r\n]+"
    "2 passed, 2 failed")
set_tests_properties(failing_script_tests_report PROPERTIES
    PASS_REGULAR_EXPRESSION "${failing_report_pattern}")
# and one with no tests at all must fail too, because none ran and not because it did not load
cogs_add_script_tests(empty_script_tests PROJECT fixtures/empty_tests/tsconfig.json)
set_tests_properties(empty_script_tests PROPERTIES WILL_FAIL TRUE)
add_test(NAME empty_script_tests_report COMMAND cogs_headless test
    "${build_dir_from_repo}/scripts/empty_script_tests/empty_script_tests.lua"
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
set_tests_properties(empty_script_tests_report PROPERTIES PASS_REGULAR_EXPRESSION "^no tests ran")

# the game structure runtime on two fixture games, and a committed replay that must reach the same
# final state everywhere (natively and under Node on web)
cogs_add_script_tests(game_fixture_tests PROJECT fixtures/games/tsconfig.json)
cogs_add_script_replay_test(game_fixture_replay PROJECT fixtures/games/tsconfig.json
    REPLAY fixtures/games/replays/runner.json HASH ae2df7d7a3070f06)

# saved reports played again: the demo's ends in the state it holds, and a copy with one action
# altered does not
cogs_add_script_report_test(demo_report PROJECT ../apps/demo/tsconfig.json ENTRY src/headless.ts
    REPORT fixtures/reports/cog_catcher.json)
set(replay_altered cogs_headless replay "${build_dir_from_repo}/scripts/demo_report/demo_report.lua"
    tests/fixtures/reports/cog_catcher_altered.json)
add_test(NAME demo_report_altered COMMAND ${replay_altered}
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
set_tests_properties(demo_report_altered PROPERTIES WILL_FAIL TRUE)
add_test(NAME demo_report_altered_reason COMMAND ${replay_altered}
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
set_tests_properties(demo_report_altered_reason PROPERTIES PASS_REGULAR_EXPRESSION "state differs")
# a report whose score was set in the console, which needs the bundle with the demo's debug actions
if(COGS_DEBUG_WRITE_TOOLS)
    cogs_add_script_report_test(demo_debug_report PROJECT ../apps/demo/tsconfig.json
        ENTRY src/debug/headless.ts REPORT fixtures/reports/cog_catcher_set.json)
endif()
# the report of a rules error: its action still fails, which --expect-fixed does not accept, until
# the rules are fixed
cogs_add_script_report_test(errors_report PROJECT fixtures/errors/tsconfig.json
    ENTRY src/headless.ts REPORT fixtures/reports/errors_refuse.json)
set(replay_error cogs_headless replay
    "${build_dir_from_repo}/scripts/errors_report/errors_report.lua"
    tests/fixtures/reports/errors_refuse.json)
add_test(NAME errors_report_reproduced COMMAND ${replay_error}
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
set_tests_properties(errors_report_reproduced PROPERTIES
    PASS_REGULAR_EXPRESSION "failing action: reproduced")
add_test(NAME errors_report_not_fixed COMMAND ${replay_error} --expect-fixed
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
set_tests_properties(errors_report_not_fixed PROPERTIES WILL_FAIL TRUE)
cogs_add_script_report_test(errors_report_fixed PROJECT fixtures/errors/tsconfig.json
    ENTRY src/headless_fixed.ts REPORT fixtures/reports/errors_refuse.json EXPECT_FIXED)
# the report of a crash, which is checked at its snapshot and not at the end of its replay
cogs_add_script_report_test(crash_report PROJECT fixtures/crash/tsconfig.json
    ENTRY src/headless.ts REPORT fixtures/reports/crash.json)

add_subdirectory(gpu)
if(NOT EMSCRIPTEN) # only ever run natively
    add_subdirectory(crash)
    add_subdirectory(errors)
endif()
add_subdirectory(scripted_app)
add_subdirectory(debug_tools)
add_subdirectory(ui_gallery)
