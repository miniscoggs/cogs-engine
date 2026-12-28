# SDL3 from source on every platform (static), trimmed to video, events, audio and controllers.
# Defines SDL3::SDL3, which cogs_core links publicly.
set(COGS_SDL_TAG "release-3.4.20")
set(COGS_SDL_SHA256 "f3bb06f55bed9557227a700af2ea62e49497ebdf58037732a731a5fb3ef8581f")

# HIDAPI drives PlayStation and Switch pads natively and brings the virtual pad the tests use;
# the web has the browser's Gamepad API instead
if(EMSCRIPTEN)
    set(cogs_sdl_hidapi OFF)
else()
    set(cogs_sdl_hidapi ON)
endif()

string(REPLACE "release-" "SDL3-" sdl_archive "${COGS_SDL_TAG}")
cogs_add_archive(SDL3
    URL "https://github.com/libsdl-org/SDL/releases/download/${COGS_SDL_TAG}/${sdl_archive}.tar.gz"
    SHA256 ${COGS_SDL_SHA256}
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS
        "SDL_SHARED OFF"
        "SDL_STATIC ON"
        "SDL_TEST_LIBRARY OFF"
        "SDL_TESTS OFF"
        "SDL_EXAMPLES OFF"
        "SDL_INSTALL OFF"
        "SDL_AUDIO ON"
        "SDL_VIDEO ON"
        "SDL_GPU OFF"
        "SDL_RENDER OFF"
        "SDL_CAMERA OFF"
        "SDL_JOYSTICK ON"
        "SDL_HAPTIC OFF"
        "SDL_HIDAPI ${cogs_sdl_hidapi}"
        "SDL_POWER OFF"
        "SDL_SENSOR OFF"
        "SDL_DIALOG OFF"
        "SDL_TRAY OFF"
        "SDL_OPENGL OFF"
        "SDL_OPENGLES OFF"
        "SDL_VULKAN OFF"
        "SDL_DISKAUDIO OFF"
)
