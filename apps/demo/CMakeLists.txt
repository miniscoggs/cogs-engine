# Cog Catcher, the demo game. tools/tests/smoke.py plays it with tests/fixtures/demo.sim.
cogs_add_scripted_app(demo PROJECT tsconfig.json ASSETS assets TITLE "Cog Catcher" MODULES ui
    DEBUG_ENTRY src/debug/main.ts)
