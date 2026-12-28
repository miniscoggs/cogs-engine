#!/usr/bin/env python3
"""Write the files a game's own repository starts with.

    python tools/make_game_repo.py --new --name my_game [--title "My game"] --out <dir>
    python tools/make_game_repo.py --game apps/demo --out <dir>

Copies templates/game, which is the same for every game, and then the game's own files. --new takes
those from templates/starter, the smallest game, with {{name}}, {{title}} and {{engine_version}}
filled in: the title is by default the name in title case, the version this engine's. --game takes
an existing game's: engine.toml, src/ and, when there are any, assets/, tests/, web/ and main.cpp.
The CI workflow gets the setup action at the tag of the engine version that engine.toml names. <dir>
must be empty or not exist. Makes no git repository.

The --new command line is a promise: cli.json names it, and every released cogs tool runs it with
--name, --title and --out. Options may be added, never renamed, removed or made necessary.
"""

import argparse
import json
import re
import string
import sys
import tomllib
from pathlib import Path

from build_paths import REPO_ROOT
from read_engine_toml import NAME_PATTERN
from toolchain_env import ToolError
from verify import engine_version

TEMPLATE = REPO_ROOT / "templates" / "game"
STARTER = REPO_ROOT / "templates" / "starter"
REQUIRED = ("engine.toml", "src")
OPTIONAL = ("assets", "tests", "web", "main.cpp")
CI_WORKFLOW = Path(".github/workflows/ci.yml")
SETUP_ACTION_PATTERN = re.compile(rb"(/setup-cogs@)\S+")
PLACEHOLDER_PATTERN = re.compile(rb"\{\{(name|title|engine_version)\}\}")


def game_files(game_dir):
    """Every file an existing game's repository starts with: its path there and its contents."""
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


def new_game_files(name, title=None):
    """The same for a new game made from the starter."""
    if not NAME_PATTERN.fullmatch(name):
        raise ToolError(f"--name: '{name}' must be lower-case letters, digits and underscores, "
                        "starting with a letter")
    if title is None:
        title = string.capwords(name.replace("_", " "))
    if not title.strip() or not title.isprintable():
        raise ToolError(f"--title: {title!r} must be one line of text")
    values = {b"name": name, b"title": title, b"engine_version": engine_version()}
    # each stands in a TOML or TypeScript string, and both escape as JSON does
    texts = {key: json.dumps(value, ensure_ascii=False)[1:-1].encode()
             for key, value in values.items()}
    return {path: PLACEHOLDER_PATTERN.sub(lambda found: texts[found.group(1)], contents)
            for path, contents in game_files(STARTER).items()}


def make_game_repo(files, out_dir):
    """Writes files, as game_files or new_game_files returns them, to out_dir."""
    if out_dir.exists() and (not out_dir.is_dir() or any(out_dir.iterdir())):
        raise ToolError(f"{out_dir} is not an empty folder")
    for path, contents in files.items():
        target = out_dir / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(contents)


def main():
    parser = argparse.ArgumentParser(description="Write the files a game's repository starts with.")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--new", action="store_true", help="make a new game, from the starter")
    source.add_argument("--game", type=Path, help="the folder of an existing game")
    parser.add_argument("--name", help="with --new: the game's name in engine.toml, eg my_game")
    parser.add_argument("--title", help="with --new: the game's title, by default from its name")
    parser.add_argument("--out", type=Path, required=True, help="the folder to write, empty or new")
    arguments = parser.parse_args()
    if arguments.new and arguments.name is None:
        parser.error("--new needs --name")
    if arguments.game and (arguments.name is not None or arguments.title is not None):
        parser.error("--name and --title are only for --new")
    try:
        files = (new_game_files(arguments.name, arguments.title) if arguments.new
                 else game_files(arguments.game.resolve()))
        make_game_repo(files, arguments.out.resolve())
    except (ToolError, OSError) as error:
        print(f"make_game_repo: {error}", file=sys.stderr)
        return 1
    print(f"wrote {arguments.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
