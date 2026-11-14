# Vendored single-header libraries. Each implementation is compiled once here, without Cogs'
# warnings-as-errors, and consumers see the headers as system headers.
add_library(cogs_stb STATIC stb/stb_impl.cpp stb/stb_vorbis_impl.cpp)
target_include_directories(cogs_stb SYSTEM PUBLIC stb)
# assets are PNG and OGG, decoded from memory the VFS read; include stb_vorbis.c with
# STB_VORBIS_HEADER_ONLY defined for its declarations
target_compile_definitions(cogs_stb PUBLIC STBI_ONLY_PNG STBI_NO_STDIO STB_VORBIS_NO_STDIO
    STB_VORBIS_NO_PUSHDATA_API)
if(MSVC)
    target_compile_definitions(cogs_stb PRIVATE _CRT_SECURE_NO_WARNINGS) # stb uses fopen
endif()

# sheredom/json.h: a header-only JSON reader, used for font atlas metrics
add_library(cogs_json INTERFACE)
target_include_directories(cogs_json SYSTEM INTERFACE json)
