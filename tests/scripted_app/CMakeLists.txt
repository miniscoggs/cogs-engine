# A game executable built the way a game's is, from the scripted app fixture: tools/verify.py runs
# it for a few frames and checks its exit report.
cogs_add_scripted_app(scripted_fixture_app PROJECT ../fixtures/scripted_app/tsconfig.json
    ASSETS ${PROJECT_SOURCE_DIR}/assets SOURCES main.cpp)
