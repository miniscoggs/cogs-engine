# Lua, compiled as C++ into one static library, cogs_lua, and sol2 as a header-only interface,
# cogs_sol. Only engine/script and engine/game may link cogs_sol: sol2 stays out of public headers.
set(COGS_LUA_TAG "v5.4.9")
set(COGS_SOL2_TAG "v3.5.0")

CPMAddPackage(
    NAME lua
    GITHUB_REPOSITORY lua/lua
    GIT_TAG ${COGS_LUA_TAG}
    DOWNLOAD_ONLY YES
)
CPMAddPackage(
    NAME sol2
    GITHUB_REPOSITORY ThePhD/sol2
    GIT_TAG ${COGS_SOL2_TAG}
    DOWNLOAD_ONLY YES
)

# the repository is Lua's development tree: onelua.c, ltests.c and lua.c are whole programs
file(GLOB COGS_LUA_SOURCES "${lua_SOURCE_DIR}/*.c")
list(FILTER COGS_LUA_SOURCES EXCLUDE REGEX "/(onelua|ltests|lua)\\.c$")
# as C++, a Lua error unwinds as an exception, so destructors in native frames run
set_source_files_properties(${COGS_LUA_SOURCES} PROPERTIES LANGUAGE CXX)

add_library(cogs_lua STATIC ${COGS_LUA_SOURCES})
target_include_directories(cogs_lua SYSTEM PUBLIC "${lua_SOURCE_DIR}")
if(MSVC)
    target_compile_definitions(cogs_lua PRIVATE _CRT_SECURE_NO_WARNINGS) # the io and os libraries
endif()
if(EMSCRIPTEN)
    # Lua's errors are C++ exceptions, so everything that links it must catch them natively
    target_compile_options(cogs_lua PUBLIC -fwasm-exceptions)
    target_link_options(cogs_lua PUBLIC -fwasm-exceptions)
endif()

add_library(cogs_sol INTERFACE)
target_include_directories(cogs_sol SYSTEM INTERFACE "${sol2_SOURCE_DIR}/include")
target_compile_definitions(cogs_sol INTERFACE SOL_USING_CXX_LUA=1 SOL_ALL_SAFETIES_ON=1
    SOL_NO_NIL=1 SOL_PRINT_ERRORS=0)
target_link_libraries(cogs_sol INTERFACE cogs_lua)
if(MSVC)
    target_compile_options(cogs_sol INTERFACE /bigobj)
endif()
