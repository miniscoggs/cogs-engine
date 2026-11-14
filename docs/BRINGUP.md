# Bring-up checklist

Code and configuration that was written on Windows but only runs on macOS or in CI, so nobody has run it yet. Each line is one assumption to check first when those targets are brought up. Remove a line once it has been checked.

## macOS

- `CMakePresets.json`: the `macos-debug` and `macos-release` presets have never been configured. They assume Ninja, Apple Clang from the Xcode command line tools, a universal build through `CMAKE_OSX_ARCHITECTURES=x86_64;arm64` and `CMAKE_OSX_DEPLOYMENT_TARGET=12.0`.
- `tools/verify.py`: on macOS it picks the `macos-*` presets and runs them in the shell's own environment, and it imports Emscripten with `source $EMSDK/emsdk_env.sh` under `bash`. Neither path has run. `EMSDK` must be set, because only Windows has a default location.
- `cmake/cogs_warnings.cmake`: `-Wall -Wextra -Werror` has only been compiled by Emscripten's Clang, not Apple Clang 14, which may warn about different things.

## CI

- `CMakePresets.json`: the `windows-msvc-*` presets name only the C++ compiler (`cl`). CMake looks for a C compiler in the order `cc`, `gcc`, `cl`, and GitHub's `windows-latest` image is expected to have a MinGW `gcc` on `PATH`. Once a C dependency is in the build, check that its C files are compiled by `cl` too, and set `CMAKE_C_COMPILER` in the preset if they are not.
- `tools/verify.py`: on Linux (the `ubuntu-latest` Emscripten job) it runs only the `web-*` presets and imports Emscripten the same way as on macOS. That path has not run, and `EMSDK` must be set.
