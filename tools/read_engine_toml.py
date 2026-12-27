#!/usr/bin/env python3
"""Check a game's engine.toml and print what one target needs of it as JSON.

    python tools/read_engine_toml.py <engine.toml> --target windows|macos|web

    [game]
    name = "cog_catcher"   # target, bundle and file names: [a-z][a-z0-9_]*
    title = "Cog Catcher"  # window and page title

    [engine]
    version = "0.0.1"      # exactly one version, no ranges
    modules = ["ui"]       # optional modules to link, by default none

    [targets.windows]      # one table for each target the game supports
    debug = "flag"         # what a release build includes: "none" (default) or "flag"
    displays = ["perf"]    # of perf, view, assets and script, by default all;
                           # a debug build has them all anyway

Prints {"name", "title", "version", "modules", "debug", "displays"}, the last two being the
target's. Anything else in the file, in any target's table, is an error: exits 1 naming the file, the
key and the reason. cmake/cogs_game.cmake runs this.
"""

import argparse
import json
import re
import sys
import tomllib
from pathlib import Path

MODULES = ("ui",)
TARGETS = ("windows", "macos", "web")
DEBUG_CHOICES = ("none", "flag")
DISPLAYS = ("perf", "view", "assets", "script")
NAME_PATTERN = re.compile(r"[a-z][a-z0-9_]*")
VERSION_PATTERN = re.compile(r"\d+\.\d+\.\d+")


class EngineTomlError(Exception):
    pass


def check_keys(table, where, known):
    if not isinstance(table, dict):
        raise EngineTomlError(f"{where}: must be a table")
    for key in table:
        if key not in known:
            raise EngineTomlError(f"{where}: unknown key '{key}', expected {', '.join(known)}")


def read_text(table, where, key, default=None):
    value = table.get(key, default)
    if value is None:
        raise EngineTomlError(f"{where} {key}: is missing")
    if not isinstance(value, str) or not value:
        raise EngineTomlError(f"{where} {key}: must be text in quotes")
    return value


def read_choices(table, where, key, choices, default):
    values = table.get(key, list(default))
    if not isinstance(values, list):
        raise EngineTomlError(f"{where} {key}: must be a list")
    for value in values:
        if value not in choices:
            raise EngineTomlError(f"{where} {key}: unknown {value!r}, expected {', '.join(choices)}")
    return values


def read_target(table, where):
    check_keys(table, where, ("debug", "displays"))
    debug = read_text(table, where, "debug", "none")
    if debug not in DEBUG_CHOICES:
        raise EngineTomlError(f"{where} debug: unknown {debug!r}, expected "
                              f"{', '.join(DEBUG_CHOICES)}")
    return {"debug": debug, "displays": read_choices(table, where, "displays", DISPLAYS, DISPLAYS)}


def read_engine_toml(text, target):
    """The settings of an engine.toml for target; raises EngineTomlError."""
    try:
        document = tomllib.loads(text)
    except tomllib.TOMLDecodeError as error:
        raise EngineTomlError(f"is not TOML: {error}")
    check_keys(document, "top level", ("game", "engine", "targets"))
    game, engine, targets = (document.get(key, {}) for key in ("game", "engine", "targets"))

    check_keys(game, "[game]", ("name", "title"))
    name = read_text(game, "[game]", "name")
    if not NAME_PATTERN.fullmatch(name):
        raise EngineTomlError(f"[game] name: '{name}' must be lower-case letters, digits and "
                              "underscores, starting with a letter")
    title = read_text(game, "[game]", "title")

    check_keys(engine, "[engine]", ("version", "modules"))
    version = read_text(engine, "[engine]", "version")
    if not VERSION_PATTERN.fullmatch(version):
        raise EngineTomlError(f"[engine] version: '{version}' must be one version, eg 0.0.1, "
                              "not a range")
    modules = read_choices(engine, "[engine]", "modules", MODULES, ())

    check_keys(targets, "[targets]", TARGETS)
    settings = {key: read_target(table, f"[targets.{key}]") for key, table in targets.items()}
    if target not in settings:
        raise EngineTomlError(f"[targets.{target}]: is missing, so the game does not support "
                              f"{target}")
    return {"name": name, "title": title, "version": version, "modules": modules,
            **settings[target]}


def main():
    parser = argparse.ArgumentParser(description="Check an engine.toml and print it as JSON.")
    parser.add_argument("file", type=Path)
    parser.add_argument("--target", required=True, choices=TARGETS)
    arguments = parser.parse_args()
    try:
        text = arguments.file.read_text(encoding="utf-8")
        print(json.dumps(read_engine_toml(text, arguments.target)))
    except (EngineTomlError, OSError, UnicodeDecodeError) as error:
        print(f"{arguments.file}: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
