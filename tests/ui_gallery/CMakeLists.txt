# The widget gallery: tools/verify.py presses its buttons and tools/tests/ui_shots.py takes its
# picture.
cogs_add_scripted_app(ui_gallery PROJECT ../fixtures/ui_gallery/tsconfig.json
    ASSETS ${PROJECT_SOURCE_DIR}/assets SOURCES main.cpp MODULES ui)

# a bundle holds only the widgets it imports; the gallery, which imports every one, proves the
# check finds a module
cogs_add_scripts(ui_gallery PROJECT ../fixtures/button_only/tsconfig.json OUTPUT_NAME button_only)
add_test(NAME widgets_only_imported COMMAND ${CMAKE_COMMAND}
    -DWITH=${CMAKE_BINARY_DIR}/scripts/ui_gallery/ui_gallery.lua
    -DWITHOUT=${CMAKE_BINARY_DIR}/scripts/button_only/button_only.lua
    -DPRESENT=packages.engine.src.widgets.button -DMODULE=packages.engine.src.widgets.modal
    -P ${CMAKE_CURRENT_SOURCE_DIR}/check_bundle_modules.cmake)
