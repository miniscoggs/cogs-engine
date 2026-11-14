CPMAddPackage(
    NAME doctest
    GITHUB_REPOSITORY doctest/doctest
    GIT_TAG v2.5.3
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "DOCTEST_WITH_TESTS OFF" "DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF" "DOCTEST_NO_INSTALL ON"
)

add_executable(cogs_tests main.cpp core/app_config_test.cpp core/asset_id_test.cpp core/memory_test.cpp
    core/slot_map_test.cpp core/time_test.cpp core/version_test.cpp)
target_link_libraries(cogs_tests PRIVATE cogs_core doctest::doctest)
cogs_target_warnings(cogs_tests)

if(EMSCRIPTEN)
    # a failed REQUIRE throws, and Emscripten cannot catch exceptions unless asked to
    target_compile_options(cogs_tests PRIVATE -fwasm-exceptions)
    target_link_options(cogs_tests PRIVATE -fwasm-exceptions)
endif()

# on web the toolchain's CMAKE_CROSSCOMPILING_EMULATOR runs this as `node cogs_tests.js`
add_test(NAME cogs_tests COMMAND cogs_tests)

add_subdirectory(gpu)
