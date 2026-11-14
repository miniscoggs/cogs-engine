# Assets

The playground's assets, read through the VFS (`engine/assets`) as loose files. On web this folder is preloaded into Emscripten's file system at `/assets` (`cmake/cogs_preload.cmake`), so every file here ships in `playground.data`. `cogs_tests` and `cogs_gpu_tests` read the same files.

The sprites and `audio/click.wav` are generated, not drawn: rerun `python tools/assets/gen_test_assets.py` after changing it and commit the outputs (`--check` compares the committed files with what it would write). `sprites/quadrants.png` is four flat colours that a GPU test reads back exactly, so keep it that way.
