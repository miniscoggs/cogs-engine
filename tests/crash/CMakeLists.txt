# A game that crashes on request, in three ways: tools/verify.py checks that each leaves a report. Its
# module, whose native crashes the process, is linked into no other app.
cogs_add_scripted_app(crash_app PROJECT ../fixtures/crash/tsconfig.json
    ASSETS ${PROJECT_SOURCE_DIR}/assets SOURCES main.cpp crash_module.cpp)
target_link_libraries(crash_app PRIVATE cogs_game_private)
cogs_add_declared_natives(crash_app "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/crash/src/native.d.ts"
    crash)
