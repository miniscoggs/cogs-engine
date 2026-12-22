# SDL3 from source on every platform (static), trimmed to video, events, audio and controllers.
# Defines SDL3::SDL3, which cogs_core links publicly.
set(COGS_SDL_TAG "release-3.4.20")

# HIDAPI drives PlayStation and Switch pads natively and brings the virtual pad the tests use;
# the web has the browser's Gamepad API instead
if(EMSCRIPTEN)
    set(cogs_sdl_hidapi OFF)
else()
    set(cogs_sdl_hidapi ON)
endif()

CPMAddPackage(
    NAME SDL3
    GITHUB_REPOSITORY libsdl-org/SDL
    GIT_TAG ${COGS_SDL_TAG}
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
