# Cog Catcher, the demo game: a scripted app over the shared assets folder. tools/tests/smoke.py
# plays it with tests/fixtures/demo.sim.
cogs_add_scripted_app(demo PROJECT tsconfig.json ASSETS ${PROJECT_SOURCE_DIR}/assets
    SOURCES main.cpp SHELL shell.html MODULES ui)
