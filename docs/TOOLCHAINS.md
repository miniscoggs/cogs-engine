# Toolchains

Exact versions of the tools Cogs is built with. Update this file whenever a tool or a pinned dependency changes.

## Required versions

[toolchains.json](../toolchains.json) lists what this engine version needs. CMake and the setup action read it, and `tools/check_toolchains.py` fails when this table or anything else disagrees with it.

| Tool | Key | Version | At configure |
| --- | --- | --- | --- |
| Cogs | `engine` | `0.0.1` | the version this list is for |
| CMake, minimum | `cmake.minimum` | `3.28` | an older one is an error |
| Ninja | `ninja` | `1.13.0` | another minor version is a warning |
| Python, minimum | `python.minimum` | `3.11` | an older one is an error |
| Python on CI | `python.ci` | `3.13` | not checked |
| Node | `node` | `24` | another major version is a warning |
| Emscripten | `emscripten` | `5.0.6` | on web, any other is an error |
| MSVC toolset | `msvc.toolset` | `v143` | on Windows, an older one, one that is not 14.x or another compiler is an error |
| macOS deployment target | `macos.deployment_target` | `12.0` | set by the presets |
| Xcode the Dawn package is built with | `macos.xcode` | `26` | not checked; on macOS a compiler that is not AppleClang is an error |
| Dawn, file-safe branch | `dawn.tag` | `chromium-8158` | names the package |
| Dawn release | `dawn.release` | `dawn-chromium-8158-msvc14-xcode26-em5.0.6` | the package downloaded |
| TypeScript | `typescript` | `6.0.2` | installed from `package-lock.json` |
| TypeScriptToLua | `typescript-to-lua` | `1.37.5` | installed from `package-lock.json` |

## What a command-line tool reads

[cli.json](../cli.json) says what a `cogs` command-line tool must know about this engine version, so that the tool itself knows nothing about any one version. The engine's own build does not read it.

| Key | What it holds |
| --- | --- |
| `schema` | The version of this shape, 1. A tool refuses one it does not know |
| `engine` | This engine's version |
| `cli.minimum` | The oldest tool that can use this engine |
| `presets`, `profiles` | A CMake preset of a game is `<presets[target]>-<profile>`, eg `windows-msvc-debug` |
| `commands` | The engine's own scripts: `new` makes a game and `watch` runs one with hot reload. Each is a list of arguments for Python, the first a path from the engine's folder. The tool adds its own after them: `--name N [--title T] --out DIR` to `new`, and `<name> --build-dir DIR [-- game arguments]` to `watch`, where `<name>` is `[game] name` in `engine.toml` and `DIR` a configured native `debug` build |
| `tools.<name>.version` | The exact version of `cmake`, `ninja`, `node`, `python` or `emsdk` |
| `tools.emsdk.emscripten` | The version to give `emsdk install` and `emsdk activate` |
| `tools.<name>.hosts.<host>` | The archive for `windows-x64`, `macos-arm64`, `macos-x64` or `linux-x64`: its `url` (a `.tar.gz` or `.zip`), its `sha256`, how many leading path parts to `strip` when unpacking, and the folder that then holds the programs, `bin` (`.` is the top one) |

The shape is a promise to every released tool: keys may be added, never renamed or removed, without raising `schema`. The same holds for the options the tool adds to `commands`: a released tool goes on giving them to every later engine. A tool ignores keys it does not know.

`watch` needs nothing on `PATH`: it runs the CMake, Ninja and Node that `DIR` was configured with. `new` runs no other program.

How a tool configures and builds a game is part of the same promise. It runs `cmake --preset <preset>` in the game's folder, then `cmake --build --preset <preset>` and `ctest --preset <preset>`. It gives:

| Name | Given as | What it is |
| --- | --- | --- |
| `COGS_ENGINE_DIR` | `-D` | This engine's folder, used in place of fetching it. `npm ci` runs there when `node_modules` is missing or out of date |
| `COGS_CACHE_DIR` | `-D` | Where dependencies are downloaded to. Builds may share it, also at the same time |
| `COGS_NODE` | `-D` | The `node` program that every command runs |
| `COGS_NPM` | `-D`, optional | The `npm` program (`npm.cmd` on Windows). Without it the one beside `COGS_NODE` is used |
| `Python3_EXECUTABLE` | `-D` | The Python that reads `engine.toml` |
| `CMAKE_MAKE_PROGRAM` | `-D`, or Ninja's folder on `PATH` | The `ninja` program |
| `EMSDK` | the environment, for web | The folder of the Emscripten SDK, with `tools.emsdk.emscripten` installed and activated |
| `EMSDK_PYTHON` | the environment, for web | The Python that `emcc` runs with. Without it `emcc` on Linux and macOS takes `python3`, then `python`, from `PATH` |

On Windows a native build also needs the MSVC environment, which the tool sets up itself. A configured build has, in the game's folder:

| Path | What it is |
| --- | --- |
| `build/<preset>/` | The build. A `debug` one holds the program there, as `<name>.exe`, `<name>` on macOS, or `<name>.html` and its files on web |
| `build/<preset>/dev/<name>.json` | Native builds only: the paths of the game's `project` (its `tsconfig.json`), script `bundle` and `executable` |
| `build/<preset>/dist/<name>/` | A `diagnostic` or `release` build's program with all it needs to run elsewhere |

`tools/check_toolchains.py` checks that every key is there and that the versions agree with `toolchains.json`: Ninja and Emscripten exactly, Node's major version, and CMake and Python at or above the minimum. After changing an archive also run `python tools/check_toolchains.py --downloads`, which downloads them all (over 500 MB) into `build/cli-downloads/`, compares each SHA-256 and looks for the program. The gate does not run it.

## Windows (primary dev machine, Windows 11 Pro)

Recorded 2026-11-14.

| Tool | Version | Installed with | Notes |
| --- | --- | --- | --- |
| Visual Studio 2022 Community | 17.14.45 (build 17.14.37906.3) | Visual Studio Installer | "Desktop development with C++" workload; updated from 17.5.1 |
| MSVC toolset (v143) | 14.44.35207 | Visual Studio Installer | |
| Windows SDK | 10.0.26100.0 | Visual Studio Installer | |
| CMake | 4.4.4 | `winget install Kitware.CMake` | The project needs 3.28 or later. CMake 4 rejects projects that declare `cmake_minimum_required` below 3.5, which can affect old third-party dependencies |
| Ninja | 1.13.2 | `winget install Ninja-build.Ninja` | |
| Python | 3.13.17 | `winget install Python.Python.3.13` | Per-user install, first on `PATH` ahead of the Microsoft Store alias |
| Node | 26.15.0, npm 11.21.3 | Already installed (24.12.0 when first recorded) | Runs the web test build (`node cogs_tests.js`), the npm workspace and the script build. CI pins Node 24 |
| Emscripten SDK (emsdk) | commit `708dcbc` (2026-11-12) | `git clone` to `C:\emsdk` | `emsdk install 5.0.6`, `emsdk activate 5.0.6` (not `--permanent`) |
| Emscripten | 5.0.6 | emsdk | Pinned to the release Dawn's emdawnwebgpu package is tested against (`emscripten` in `toolchains.json`). 7.0.0 was installed first and replaced on 2026-11-14; emsdk keeps one `upstream/` directory, so installing a version replaces the previous one. Brings its own Node 24.19.0 and Python 3.13.3, used only inside the emsdk environment |
| Git | 2.39.2.windows.1 | Already installed | `core.longpaths` is `true` globally |
| Microsoft Edge | 157.0.4341.46 | Already installed | Optional; used headless to rasterise SVG diagrams |
| actionlint | 1.7.12 | `python tools/lint_workflows.py` (run by `verify.py --full`) into `.cache/tools/actionlint-1.7.12/` (not committed) | rhysd/actionlint GitHub release `v1.7.12`; the Windows, macOS and Linux amd64/arm64 archives' SHA-256 values from the release's checksums file are pinned in the script |
| msdf-atlas-gen | 1.4 (MSDFgen 1.13.0), `msdf-atlas-gen-1.4-win64.zip` | `python tools/fonts/gen_msdf.py --fetch` into `.cache/tools/msdf-atlas-gen-1.4/` (not committed) | Chlumsky/msdf-atlas-gen GitHub release `v1.4`, SHA-256 `55ab2bef57b9c7bf305b610989fa8eeda812d85bc93e632b8c39ce05b6e64e9d` (the digest GitHub lists). Only needed to regenerate `packages/engine/assets/fonts/`; the atlases are committed |

Machine settings: Windows long paths are enabled (`LongPathsEnabled` = 1).

## macOS and CI

`.github/actions/setup-cogs`, which `ci.yml` uses on the `windows-latest`, `macos-latest` and `ubuntu-latest` runners, installs Python, Node and Ninja and, for web presets, the Emscripten SDK (`git clone` of emsdk, then `install` and `activate`), each at its version in the table above. On Windows it puts the MSVC environment into the job (`python tools/toolchain_env.py --github`). It caches the CPM sources and the Dawn packages in `COGS_CACHE_DIR`, by default `.cache`. CMake and the compiler are the runner image's own. The sample jobs of `release.yml` and the CI of a game made from `templates/game` install `cogs` instead, which fetches the tools `cli.json` lists.

| Pin | Version | Where |
| --- | --- | --- |
| `actions/checkout` | v7.0.1, `3d3c42e5aac5ba805825da76410c181273ba90b1` | `.github/workflows/*.yml`, `templates/game/.github/workflows/ci.yml` |
| `actions/setup-python` | v7.1.0, `6d4fd22b20465ccc0f7354476588e8df7c9ca0e0`, Python 3.13 | `.github/actions/setup-cogs`, `dawn.yml`, `release.yml` |
| `actions/setup-node` | v7.2.0, `8fccf151e3ba8038c300f83b40c8fd1e94f9c5ce`, Node 24 with npm's cache in this repository | `.github/actions/setup-cogs` |
| `actions/cache` | v6.1.0, `55cc8345863c7cc4c66a329aec7e433d2d1c52a9` | `.github/actions/setup-cogs`, `templates/game/.github/workflows/ci.yml` |
| `actions/upload-artifact` | v7.0.2, `cf430e030ddbb5b0abf93d22962f4752f3646cd9` | `ci.yml`, `dawn.yml`, `templates/game/.github/workflows/ci.yml` |
| `actions/download-artifact` | v8.0.2, `9000827ccba6bdab643e8b6fd33ac0654aef8333` | `dawn.yml` |
| Ninja (PyPI `ninja`) | 1.13.0 | `dawn.yml` (the setup action reads `toolchains.json`) |

## Pinned dependencies

Each dependency is added here with its tag when a step pins it. Those fetched by CPM are archives, downloaded by `cogs_add_archive` (`cmake/cogs_archive.cmake`) and checked against the SHA-256 beside the tag: SDL's own release archive, and GitHub's archive of the tag or commit for the others. To move one to another version, change its tag and its hash together.

| Dependency | Version | Pinned in | Notes |
| --- | --- | --- | --- |
| CPM.cmake | v0.43.2 | `cmake/CPM.cmake` (the release file, committed) and `templates/game/cmake/cogs_bootstrap.cmake` (downloaded by a game that fetches the engine) | SHA-256 `49a3bef91ceb65bb66d57255e12d1ffd22abc2f6408fa9fe4534c544a2f232aa` |
| doctest | v2.5.3 | `tests/CMakeLists.txt` | Fetched by CPM into `.cache/cpm` |
| Dawn | branch `chromium/8158`, commit `e327e2a60b08179ee8a04056f58dad8ca4b69b5f` | `cmake/dawn_version.cmake`, `toolchains.json` | Downloaded from this repository's release `dawn-chromium-8158-msvc14-xcode26-em5.0.6`, which `.github/workflows/dawn.yml` built with MSVC 19.52 and Apple Clang 21; `tools/dawn/build.py` builds it locally. The same revision as google/dawn's GitHub release `v20261111.144539`, whose `emdawnwebgpu_pkg` the web build uses. On Windows the install also carries `d3dcompiler_47.dll` from Windows SDK 10.0.26100.0, which Dawn loads from beside its DLL to compile shaders |
| Emdawnwebgpu | `emdawnwebgpu_pkg-v20261111.144539.zip` | `cmake/dawn_version.cmake` (`COGS_EMDAWNWEBGPU_RELEASE`, `COGS_EMDAWNWEBGPU_SHA256`) | Public asset of google/dawn release `v20261111.144539`, downloaded and hash-checked by `cmake/cogs_dawn.cmake` into `.cache/dawn/`. SHA-256 `6bf198adf90e16c3e67acce310bb48be2716fbd8cd9a4309f7c265358126481b`, the digest GitHub lists for the asset |
| SDL3 | `release-3.4.20` | `cmake/cogs_sdl.cmake` (`COGS_SDL_TAG`) | Built from source by CPM as a static library on every platform, web included (Emscripten 5.0.6's own `--use-port=sdl3` is 3.4.2 and marked experimental). Trimmed to the audio, video and gamepad subsystems (events come with video), with HIDAPI natively for PlayStation and Switch pads and for the virtual pad the tests use; GPU, render, camera, haptic, power, sensor, dialog, tray, OpenGL, OpenGL ES and Vulkan are off |
| stb_image | v2.32, nothings/stb commit `9600522de53973336fa033a289858a4354cbb04c` | `third_party/stb/stb_image.h` (committed) | Decodes PNG textures in `engine/assets` (built with `STBI_ONLY_PNG` and `STBI_NO_STDIO`). Compiled in `cogs_stb` beside stb_image_write. SHA-256 `deb4f18c9ca21b751a1323019031c94c0bf5ca1d2929ef5913cc56f00aab6e91`; public domain or MIT, the licence is at the end of the file |
| stb_image_write | v1.18, nothings/stb commit `9600522de53973336fa033a289858a4354cbb04c` | `third_party/stb/stb_image_write.h` (committed) | Writes the playground's `--capture` PNGs. Compiled once in `third_party/stb/stb_impl.cpp` as `cogs_stb`. SHA-256 `a8e7f77f0ccfdc9bac09a71268b131931ff81aafca82c393aeb6aaba10d9e7ca`; public domain or MIT, the licence is at the end of the file |
| json.h (sheredom) | tag `pre-ai`, commit `33cbab1d306528e9fa673fecde792a23d864a801` | `third_party/json/json.h` (committed) | Header-only JSON reader for the MSDF font metrics (`engine/render/src/text.cpp`), source maps and the debug console's file (CMake target `cogs_json`). SHA-256 `05ba424b053087e297ca4803a467ac583a1d8bbc602723682015dff3f42b3bed`; public domain (Unlicense), the licence is at the top of the file. |
| stb_vorbis | v1.24, nothings/stb commit `9600522de53973336fa033a289858a4354cbb04c` | `third_party/stb/stb_vorbis.c` (committed) | Decodes OGG sounds in `engine/audio` (built with `STB_VORBIS_NO_STDIO` and `STB_VORBIS_NO_PUSHDATA_API`), compiled as C++ in `third_party/stb/stb_vorbis_impl.cpp` within `cogs_stb`. SHA-256 `b52cf518355f7b2d181f18b97b812f361ffeb26299d935c8cf29e842401d60a6`; public domain or MIT, the licence is at the end of the file |
| Kenney Interface Sounds | 1.0, `Audio/confirmation_001.ogg` | `assets/audio/` (committed with `LICENSE-kenney-interface-sounds.txt`) | From the pack zip at kenney.nl/assets/interface-sounds (SHA-256 `f2193d072726d6758a5f7871b2dcc54dcce0d5c35c6f0a62f92549b327c81232`); CC0. The file's SHA-256 is `063564703b6094d70718a3e787a55cc9141611e4ecd6b6637f8828f79b4a8c3a` |
| Inter | 4.1, `extras/ttf/Inter-Regular.ttf` from `Inter-4.1.zip` | `packages/engine/assets/fonts/src/` (committed with `LICENSE.txt`) | rsms/inter GitHub release `v4.1`; SIL Open Font License 1.1. Source of `packages/engine/assets/fonts/inter.png` and `inter.json`; left out of the web data pack |
| Dear ImGui | v1.93.0, ocornut/imgui commit `c1aaac65e896a45f81f47a4d68f9959e0f86c859` | `cmake/cogs_imgui.cmake` (`COGS_IMGUI_TAG`) | Fetched by CPM (download only) and compiled with its `imgui_impl_sdl3` and `imgui_impl_wgpu` backends and `misc/cpp/imgui_stdlib.cpp` as `cogs_imgui`, only when `COGS_DEBUG_HOST` is ON. Built with `IMGUI_IMPL_WEBGPU_BACKEND_DAWN` (natively and for emdawnwebgpu) and `IMGUI_DISABLE_OBSOLETE_FUNCTIONS`; MIT |
| ImPlot | v1.1, epezent/implot commit `819f200639455a58b6b3d4156b70e4271aeb2d00` | `cmake/cogs_imgui.cmake` (`COGS_IMPLOT_TAG`) | Fetched by CPM (download only) and compiled into `cogs_imgui` (`implot.cpp`, `implot_items.cpp`; not the demo) for the performance display's frame-time graph; MIT |
| Lua | v5.4.9, lua/lua commit `312b9efaa1061c2c4cad08554dbc1351c3270eef` | `cmake/cogs_lua.cmake` (`COGS_LUA_TAG`) | Fetched by CPM (download only). The repository is Lua's development tree with no CMake file: every `.c` but `onelua.c`, `ltests.c` and `lua.c` is compiled **as C++** into `cogs_lua`, so a Lua error unwinds as a C++ exception; on web `-fwasm-exceptions` is public on the target. MIT |
| sol2 | v3.5.0, ThePhD/sol2 commit `9190880c593dfb018ccf5cc9729ab87739709862` | `cmake/cogs_lua.cmake` (`COGS_SOL2_TAG`) | Header only: its `include/` is the `cogs_sol` interface target, with `SOL_USING_CXX_LUA=1`, `SOL_ALL_SAFETIES_ON=1`, `SOL_NO_NIL=1`, `SOL_PRINT_ERRORS=0`, and `/bigobj` on MSVC. Linked only by `engine/script` and the tests (through `cogs_script_private`). Not `v4.0.0-alpha`. MIT |
| Clay | tag `v0.14`, nicbarker/clay commit `b25a31c1a152915cd7dd6796e6592273e5a10aac` | `cmake/cogs_clay.cmake` (`COGS_CLAY_COMMIT`) | The layout solver behind `engine/ui`, fetched by CPM (download only): one header, compiled as `cogs_clay` by `engine/ui/src/clay.c`, as C except with MSVC, whose C enums are a different size from the C++ ones in `clay.h`. zlib licence, at the end of the header |
| typescript, typescript-to-lua | 6.0.2 and 1.37.5, with lua-types 2.15.0 and @typescript-to-lua/language-extensions 1.19.0 | root `package.json` (exact versions) and `package-lock.json` | The script compiler, run by `cmake/cogs_scripts.cmake` through `tools/build_script_bundle.mjs`. TypeScript 7 does not work with TSTL 1.37.5, which peers on exactly 6.0.2; TypeScript 6 also requires `rootDir` once the output layout depends on it, and rejects `baseUrl` (deprecated), so each game's tsconfig maps `@cogs/engine` with its own `paths`. The `tests/fixtures/script/out/` bundle was generated with these and is committed |
| eslint, typescript-eslint | 10.17.0 and 8.76.0 | root `package.json` (exact versions) and `package-lock.json` | Flat config in `eslint.config.mjs`; the rules safe subset and its local rules are in `tools/eslint/` |
