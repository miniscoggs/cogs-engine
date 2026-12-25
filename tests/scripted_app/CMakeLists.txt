# A game executable built the way a game's is, from the scripted app fixture: tools/verify.py runs
# it for a few frames and checks its exit report, and that it has no Clay code: it is built without
# the ui module.
cogs_add_scripted_app(scripted_fixture_app PROJECT ../fixtures/scripted_app/tsconfig.json
    ASSETS ${PROJECT_SOURCE_DIR}/assets SOURCES main.cpp)

# the same with no debug library but the host, whose log shows that no other is linked
if(COGS_DEBUG_HOST AND NOT EMSCRIPTEN)
    cogs_add_scripted_app(host_only_app PROJECT ../fixtures/scripted_app/tsconfig.json
        ASSETS ${PROJECT_SOURCE_DIR}/assets SOURCES main.cpp DEBUG none)
endif()
