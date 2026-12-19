# Assets

The playground's and the Cog Catcher demo's assets, read through the VFS (`engine/assets`) as loose files. On web this folder is preloaded into Emscripten's file system at `/assets` (`cmake/cogs_preload.cmake`), so every file here ships in `playground.data` and `demo.data`. `cogs_tests` and `cogs_gpu_tests` read the same files.

The sprites and `audio/click.wav` are generated, not drawn: rerun `python tools/assets/gen_test_assets.py` after changing it and commit the outputs (`--check` compares the committed files with what it would write). `sprites/catcher.png`, `sprites/pause.png` and `sprites/spark.png` are the demo's catcher, pause button and catch spark. `sprites/quadrants.png` is four flat colours that a GPU test reads back exactly, so keep it that way.

`fonts/inter.png` and `fonts/inter.json` are an MSDF atlas of Inter Regular (printable ASCII and the middle dot) and its metrics, made by `python tools/fonts/gen_msdf.py` from `fonts/src/Inter-Regular.ttf` (SIL Open Font License, `fonts/src/LICENSE.txt`). The script also writes the font's kerning into the JSON. The engine loads them together as a `Font` asset (`fonts/inter`); the `.ttf` is not packed into web builds.

`audio/confirmation_001.ogg` is the one fetched sound: a CC0 file from Kenney's Interface Sounds pack, unchanged (`audio/LICENSE-kenney-interface-sounds.txt`). Sounds load as `Sound` assets by their extension-less path, so one name must not have both a `.wav` and an `.ogg`.
