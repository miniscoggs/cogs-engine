# Assets

The playground's and the tests' assets, read through the VFS (`engine/assets`) as loose files. The font and the click sound that the engine's own widgets use are in [packages/engine/assets](../packages/engine/assets), and Cog Catcher's sprites are in [apps/demo/assets](../apps/demo/assets). An app has its own folder and the engine's mounted together, its own searched first. On web they are preloaded into Emscripten's file system at `/assets` and `/engine_assets` (`cmake/cogs_preload.cmake`), so every file in them but the font source and these notes ships in the app's `.data`.

The sprites and the engine's `audio/click.wav` are generated, not drawn: rerun `python tools/assets/gen_test_assets.py` after changing it and commit the outputs (`--check` compares the committed files with what it would write). `sprites/cog.png` and `sprites/background.png` are written both here and for the demo, whose folder must stand alone. `sprites/quadrants.png` is four flat colours that a GPU test reads back exactly, so keep it that way.

`audio/confirmation_001.ogg` is the one fetched sound: a CC0 file from Kenney's Interface Sounds pack, unchanged (`audio/LICENSE-kenney-interface-sounds.txt`). Sounds load as `Sound` assets by their extension-less path, so one name must not have both a `.wav` and an `.ogg` in the same folder.
