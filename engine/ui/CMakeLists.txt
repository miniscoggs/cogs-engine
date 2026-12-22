# Clay's implementation, apart so that it is built without Cogs' warnings-as-errors
add_library(cogs_clay STATIC src/clay.c)
if(MSVC)
    # clay.h's enums take 4 bytes in MSVC's C but 1 in C++, so as C its structs would not match the
    # ones layout_pass.cpp sees
    set_source_files_properties(src/clay.c PROPERTIES LANGUAGE CXX)
endif()
target_include_directories(cogs_clay SYSTEM PUBLIC "${COGS_CLAY_INCLUDE_DIR}")

# lays out a view tree; optional, so nothing in the core links it
add_library(cogs_ui STATIC src/layout_pass.cpp)
target_include_directories(cogs_ui PUBLIC include)
target_link_libraries(cogs_ui PUBLIC cogs_core cogs_assets cogs_view PRIVATE cogs_clay)
cogs_target_warnings(cogs_ui)
