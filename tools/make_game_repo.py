#!/usr/bin/env python3
"""Write the files a game's own repository starts with.

    python tools/make_game_repo.py --game apps/demo --out <dir>

Copies templates/game, which is the same for every game, and then the game's own files: engine.toml,
src/ and, when there are any, assets/, tests/, web/ and main.cpp. The CI workflow gets the setup
action at the tag of the engine version that engine.toml names. <dir> must be empty or not exist.
Makes no git repository.
"""

import argparse
import re
import sys
import tomllib
from pathlib import Path

from build_paths import REPO_ROOT
from toolchain_env import ToolError

TEMPLATE = REPO_ROOT / "templates" / "game"
REQUIRED = ("engine.toml", "src")
OPTIONAL = ("assets", "tests", "web", "main.cpp")
CI_WORKFLOW = Path(".github/workflows/ci.yml")
SETUP_ACTION_PATTERN = re.compile(rb"(/setup-cogs@)\S+")


def game_files(game_dir):
    """Every file a game's repository starts with: its path there and its contents."""
    for name in REQUIRED:
        if not (game_dir / name).exists():
            raise ToolError(f"{game_dir} has no {name}, so it is not a game")
    files = {path.relative_to(TEMPLATE): path.read_bytes()
             for path in TEMPLATE.rglob("*") if path.is_file()}
    for name in REQUIRED + OPTIONAL:
        source = game_dir / name
        for path in [source] if source.is_file() else source.rglob("*"):
            if path.is_file():
                files[path.relative_to(game_dir)] = path.read_bytes()
    engine = tomllib.loads(files[Path("engine.toml")].decode())["engine"]
    files[CI_WORKFLOW] = SETUP_ACTION_PATTERN.sub(rb"\g<1>v" + engine["version"].encode(),
                                                  files[CI_WORKFLOW])
    return files


def make_game_repo(game_dir, out_dir):
    if out_dir.exists() and (not out_dir.is_dir() or any(out_dir.iterdir())):
        raise ToolError(f"{out_dir} is not an empty folder")
    for path, contents in game_files(game_dir).items():
        target = out_dir / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(contents)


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
