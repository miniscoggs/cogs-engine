# Vendored single-header libraries. Each implementation is compiled once here, without Cogs'
# warnings-as-errors, and consumers see the headers as system headers.
add_library(cogs_stb STATIC stb/stb_impl.cpp)
target_include_directories(cogs_stb SYSTEM PUBLIC stb)
if(MSVC)
    target_compile_definitions(cogs_stb PRIVATE _CRT_SECURE_NO_WARNINGS) # stb uses fopen
endif()
