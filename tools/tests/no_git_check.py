#!/usr/bin/env python3
"""Check that a game builds on a machine without git, and that two builds can share one cache.

    python tools/tests/no_git_check.py

Makes a game's folder from tests/consumer, in the folder `no_git` under COGS_REHEARSAL_DIR (by
default `cogs` in the system's temporary folder), with this checkout as the engine, the host's first
debug preset, a PATH that has no git and an empty cache in build/no_git_cache. Two build folders of
the game are configured at once: both must succeed and Dawn must be downloaded once. Then the first
is built and its tests must pass.
"""

import os
import platform
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from build_paths import REPO_ROOT, empty_rehearsal_dir, remove_tree  # noqa: E402
from game_checks import check_tests, run  # noqa: E402
from make_game_repo import game_files, make_game_repo  # noqa: E402
from toolchain_env import IS_WINDOWS, ToolError  # noqa: E402
from verify import NATIVE_PRESET_PREFIXES, WEB_PRESET_PREFIX, is_web, preset_environment  # noqa: E402

GAME_SOURCE = REPO_ROOT / "tests" / "consumer"
GAME = "consumer_game"
CACHE = REPO_ROOT / "build" / "no_git_cache"
PRESET = f"{NATIVE_PRESET_PREFIXES.get(platform.system(), WEB_PRESET_PREFIX)}-debug"
DAWN_DOWNLOAD_TEXT = "Cogs: downloading "  # what cmake/cogs_dawn.cmake logs before it fetches


def is_git(path):
    return path.stem == "git" or path.name.startswith("git-")


def without_git(search_path, links_root):
    """Returns search_path with no git on it. A folder that has git is left out on Windows, where it
    is git's own; elsewhere, eg /usr/bin, links to its other programs take its place."""
    folders = []
    for index, name in enumerate(filter(None, search_path.split(os.pathsep))):
        folder = Path(name)
        if not shutil.which("git", path=name):
            folders.append(name)
        elif not IS_WINDOWS:
            links = links_root / str(index)
            links.mkdir(parents=True)
            for program in folder.iterdir():
                if not is_git(program):
                    (links / program.name).symlink_to(program)
            folders.append(str(links))
    without = os.pathsep.join(folders)
    if shutil.which("git", path=without):
        raise ToolError(f"git is still found on {without}")
    return without


def configure_at_once(game_dir, build_dirs, environment):
    """Configures the game into every one of build_dirs at the same time; returns what each printed."""
    logs = [build_dir.with_suffix(".log") for build_dir in build_dirs]
    configures = []
    for build_dir, log in zip(build_dirs, logs):
        command = ["cmake", "--preset", PRESET, "-B", str(build_dir),
                   f"-DCOGS_ENGINE_DIR={REPO_ROOT.as_posix()}",
                   f"-DCOGS_CACHE_DIR={CACHE.as_posix()}"]
        print(f"\n== in {game_dir}, at the same time: {' '.join(command)}", flush=True)
        with log.open("wb") as output:
            configures.append(subprocess.Popen(command, cwd=game_dir, env=environment, stdout=output,
                                               stderr=subprocess.STDOUT, shell=IS_WINDOWS))
    codes = [configure.wait() for configure in configures]  # every one, so that none is left running
    printed = [log.read_text(encoding="utf-8", errors="replace") for log in logs]
    for build_dir, code, text in zip(build_dirs, codes, printed):
        if code != 0:
            print(text, file=sys.stderr, flush=True)
            raise ToolError(f"the configure of {build_dir} failed with exit code {code}")
    return printed


def check_without_git():
    work_dir = empty_rehearsal_dir("no_git")
    if CACHE.exists():
        remove_tree(CACHE)
    environment = dict(preset_environment(PRESET))
    # Windows spells it Path
    path_variable = next(name for name in environment if name.upper() == "PATH")
    environment[path_variable] = without_git(environment[path_variable], work_dir / "programs")

    game_dir = work_dir / "game"
    make_game_repo(game_files(GAME_SOURCE), game_dir)
    (game_dir / "build").mkdir()
    build_dirs = [game_dir / "build" / name for name in ("first", "second")]
    downloads = "".join(configure_at_once(game_dir, build_dirs, environment)).count(DAWN_DOWNLOAD_TEXT)
    if downloads != 1:
        raise ToolError(f"two configures downloaded Dawn {downloads} times, not once")

    run(["cmake", "--build", str(build_dirs[0])], environment, game_dir)
    checks = ["typecheck", "lint", "rules"] + ([] if is_web(PRESET) else ["smoke"])
    check_tests(build_dirs[0], environment, {f"{GAME}_{check}" for check in checks})
    print(f"\nno git check: ok ({PRESET})", flush=True)


def main():
    try:
        check_without_git()
    except (ToolError, OSError, subprocess.SubprocessError) as error:
        print(f"no git check: FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
