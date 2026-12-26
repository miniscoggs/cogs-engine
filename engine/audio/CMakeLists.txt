add_library(cogs_audio STATIC src/audio.cpp src/sound.cpp)
target_include_directories(cogs_audio PUBLIC include)
# sound.cpp decodes OGG through stb_vorbis; audio.cpp alone plays, so a program that only decodes
# (cogs_tests on web) links no audio device code
target_link_libraries(cogs_audio PUBLIC cogs_core PRIVATE cogs_stb)
target_compile_features(cogs_audio PUBLIC cxx_std_20)
cogs_target_warnings(cogs_audio)
