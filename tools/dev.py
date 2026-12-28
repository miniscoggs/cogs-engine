#!/usr/bin/env python3
"""Run a scripted app with hot reload: edit its TypeScript and see the change in the running game.

    python tools/dev.py <app> [--preset NAME | --build-dir DIR] [-- app arguments...]

Builds the native debug preset (which has COGS_DEV_TOOLS on), or with --build-dir the app in any
configured build tree that has COGS_DEV_TOOLS on, eg that of a game outside this repository. Then
starts `tstl --watch` on the project the app's bundle is built from and launches the app. Each time the watcher finishes a bundle, its map's sources are
rewritten as tools/build_script_bundle.mjs does and both files are copied over the bundle the app
reads, which reloads it at the next frame boundary. Stops the watcher when the app exits or on
Ctrl+C. <app> is a cogs_add_scripted_app target, eg scripted_fixture_app.

`<app> --build-dir DIR [-- app arguments...]` is a promise: cli.json names this script, and every
released cogs tool runs it so. Options may be added, never renamed, removed or made necessary. It
needs no program on PATH: CMake and Node are those the build tree was configured with, and CMake runs
the tree's own Ninja.
"""

import argparse
import json
import platform
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

from toolchain_env import IS_WINDOWS, ToolError, msvc_environment

REPO_ROOT = Path(__file__).resolve().parent.parent
NATIVE_DEBUG_PRESETS = {"Windows": "windows-msvc-debug", "Darwin": "macos-debug"}
TSTL = REPO_ROOT / "node_modules" / "typescript-to-lua" / "dist" / "tstl.js"
BUNDLE_BUILDER = REPO_ROOT / "tools" / "build_script_bundle.mjs"
POLL_SECONDS = 0.2


def build(commands):
    environment = msvc_environment() if IS_WINDOWS else None
    for command in commands:
        print(f"== {' '.join(command)}", flush=True)
        if subprocess.run(command, cwd=REPO_ROOT, env=environment, shell=IS_WINDOWS).returncode:
            raise ToolError(f"{' '.join(command)} failed")


def configured_program(build_dir, variable):
    """The program that a build tree's CMake cache names."""
    try:
        cache = (build_dir / "CMakeCache.txt").read_text(encoding="utf-8")
    except OSError:
        raise ToolError(f"{build_dir} is not a configured build tree")
    found = re.search(rf"^{variable}:\w+=(.+)$", cache, re.MULTILINE)
    if found is None:
        raise ToolError(f"{build_dir / 'CMakeCache.txt'} has no {variable}")
    return found.group(1)


def read_app_description(build_dir, app):
    description = build_dir / "dev" / f"{app}.json"
    try:
        return json.loads(description.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        raise ToolError(f"{app} is not a scripted app of {build_dir.name} (no {description})")


def stamp(path):
    try:
        status = path.stat()
        return status.st_size, status.st_mtime_ns
    except OSError:
        return None


class BundleCopier:
    """Copies the watcher's finished bundle and map over the app's, once both have stopped
    changing and only when they differ from what the app has."""

    def __init__(self, node, project, staged_bundle, bundle):
        self.node = node
        self.project = project
        self.staged_bundle = staged_bundle
        self.staged_map = Path(f"{staged_bundle}.map")
        self.bundle = bundle
        self.map = Path(f"{bundle}.map")
        self.last_seen = None
        self.handled = None

    def poll(self):
        current = (stamp(self.staged_bundle), stamp(self.staged_map))
        if None in current or current != self.last_seen:
            self.last_seen = current  # wait one more poll for the watcher to finish writing
            return
        if current == self.handled:
            return
        command = [self.node, str(BUNDLE_BUILDER), "--map-only", self.project,
                   str(self.staged_bundle.parent), self.staged_bundle.stem]
        if subprocess.run(command, cwd=REPO_ROOT).returncode != 0:
            print("dev: could not rewrite the map's sources; skipping this build", flush=True)
        elif self.staged_bundle.read_bytes() != self.bundle.read_bytes() or \
                self.staged_map.read_bytes() != self.map.read_bytes():
            shutil.copyfile(self.staged_map, self.map)
            shutil.copyfile(self.staged_bundle, self.bundle)
            print(f"dev: copied a new {self.bundle.name}", flush=True)
        self.handled = (stamp(self.staged_bundle), stamp(self.staged_map))
        self.last_seen = self.handled


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def run(app, preset, build_dir, app_arguments):
    if build_dir:
        cmake = configured_program(build_dir, "CMAKE_COMMAND")
        build([[cmake, "--build", str(build_dir), "--target", app]])
    else:
        build([["cmake", "--preset", preset],
               ["cmake", "--build", "--preset", preset, "--target", app]])
        build_dir = REPO_ROOT / "build" / preset
    node = configured_program(build_dir, "COGS_NODE")
    description = read_app_description(build_dir, app)
    bundle = Path(description["bundle"])
    # beside the app's bundle at the same depth, so the map's relative sources stay valid
    staging = bundle.parent.with_name(bundle.parent.name + ".watch")
    staging.mkdir(parents=True, exist_ok=True)
    watcher = subprocess.Popen([node, str(TSTL), "-p", description["project"], "--outDir",
                                str(staging), "--luaBundle", bundle.name, "--watch"],
                               cwd=REPO_ROOT)
    game = None
    try:
        game = subprocess.Popen([description["executable"], *app_arguments], cwd=REPO_ROOT)
        copier = BundleCopier(node, description["project"], staging / bundle.name, bundle)
        while game.poll() is None:
            if watcher.poll() is not None:
                raise ToolError("tstl --watch stopped")
            copier.poll()
            time.sleep(POLL_SECONDS)
        return game.returncode
    except KeyboardInterrupt:
        return 130
    finally:
        if game is not None:
            stop(game)
        stop(watcher)


def main():
    parser = argparse.ArgumentParser(description="Run a scripted app with hot reload.")
    parser.add_argument("app", help="a cogs_add_scripted_app target, eg scripted_fixture_app")
    tree = parser.add_mutually_exclusive_group()
    tree.add_argument("--preset", default=NATIVE_DEBUG_PRESETS.get(platform.system()),
                      help="a native debug preset (default: this machine's)")
    tree.add_argument("--build-dir", type=Path, help="a configured build tree, of any project")
    parser.add_argument("app_arguments", nargs="*", help="after --, passed to the app")
    arguments = parser.parse_args()
    if not arguments.preset and not arguments.build_dir:
        print("dev: no native debug preset for this platform", file=sys.stderr)
        return 1
    try:
        build_dir = arguments.build_dir and arguments.build_dir.resolve()
        return run(arguments.app, arguments.preset, build_dir, arguments.app_arguments)
    except ToolError as error:
        print(f"dev: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
