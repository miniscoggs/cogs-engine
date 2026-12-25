# Cog Catcher, the demo game: a scripted app over the shared assets folder. tools/tests/smoke.py
# plays it with tests/fixtures/demo.sim.
cogs_add_scripted_app(demo PROJECT tsconfig.json ASSETS ${PROJECT_SOURCE_DIR}/assets
    SOURCES main.cpp SHELL shell.html MODULES ui DEBUG_ENTRY src/debug/main.ts)

# the page's test hooks, for tools/tests/web_smoke.py
if(EMSCRIPTEN AND COGS_DEBUG_HOST)
    set(page_hooks "${CMAKE_CURRENT_SOURCE_DIR}/debug/page_pre.js")
    target_link_options(demo PRIVATE "--pre-js=${page_hooks}")
    set_property(TARGET demo APPEND PROPERTY LINK_DEPENDS "${page_hooks}")
endif()
