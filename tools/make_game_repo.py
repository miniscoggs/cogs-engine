#!/usr/bin/env python3
"""Write the files a game's own repository starts with.

    python tools/make_game_repo.py --game apps/demo --out <dir>

Copies templates/game, which is the same for every game, and then the game's own files: engine.toml,
src/ and, when there are any, assets/, tests/, web/ and main.cpp. <dir> must be empty or not exist.
Makes no git repository.
"""

import argparse
import shutil
import sys
from pathlib import Path

from build_paths import REPO_ROOT
from toolchain_env import ToolError

TEMPLATE = REPO_ROOT / "templates" / "game"
REQUIRED = ("engine.toml", "src")
OPTIONAL = ("assets", "tests", "web", "main.cpp")


def game_files(game_dir):
    """Every file a game's repository starts with: its path there and the file it is a copy of."""
    for name in REQUIRED:
        if not (game_dir / name).exists():
            raise ToolError(f"{game_dir} has no {name}, so it is not a game")
    files = {path.relative_to(TEMPLATE): path for path in TEMPLATE.rglob("*") if path.is_file()}
    for name in REQUIRED + OPTIONAL:
        source = game_dir / name
        for path in [source] if source.is_file() else source.rglob("*"):
            if path.is_file():
                files[path.relative_to(game_dir)] = path
    return files


def make_game_repo(game_dir, out_dir):
    if out_dir.exists() and (not out_dir.is_dir() or any(out_dir.iterdir())):
        raise ToolError(f"{out_dir} is not an empty folder")
    for path, source in game_files(game_dir).items():
        target = out_dir / path
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)


def main():
    parser = argparse.ArgumentParser(description="Write the files a game's repository starts with.")
    parser.add_argument("--game", type=Path, required=True, help="the folder of an existing game")
    parser.add_argument("--out", type=Path, required=True, help="the folder to write, empty or new")
    arguments = parser.parse_args()
    try:
        make_game_repo(arguments.game.resolve(), arguments.out.resolve())
    except (ToolError, OSError) as error:
        print(f"make_game_repo: {error}", file=sys.stderr)
        return 1
    print(f"wrote {arguments.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
