#!/usr/bin/env python3
"""Check that a game outside the repository can add the engine, build and pass its own tests.

    python tools/tests/consumer_check.py

Copies tests/consumer out of the repository, to the folder `consumer` under COGS_REHEARSAL_DIR (by
default `cogs` in the system's temporary folder), configures it there with this checkout as the
engine, through the bootstrap of templates/game, and builds it. The engine must bring its headless
runner and leave out its own tests and apps. The tests cogs_add_game registers (type-check, lint,
script tests and a smoke run) must all be there and pass, the game's bundles must name no file by
where this machine keeps it, and a program beside the game must print the engine's version.
"""

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from build_paths import REPO_ROOT, cache_dir, empty_rehearsal_dir  # noqa: E402
from toolchain_env import IS_WINDOWS, ToolError, msvc_environment  # noqa: E402
from verify import bundle_modules, engine_version  # noqa: E402

CONSUMER_SOURCE = REPO_ROOT / "tests" / "consumer"
BOOTSTRAP = REPO_ROOT / "templates" / "game" / "cmake" / "cogs_bootstrap.cmake"
GAME = "consumer_game"
GAME_TESTS = {f"{GAME}_{check}" for check in ("typecheck", "lint", "rules", "smoke")}
RUN_TIMEOUT_SECONDS = 60
EXE_SUFFIX = ".exe" if IS_WINDOWS else ""
GAME_ENTRY = "src.main"
# what a module's name may start with: the game's own scripts, and the engine and the generated test
# entry in the game's .cogs folder
MODULE_PREFIXES = ("src.", "_cogs.")
SOURCE_FOLDERS = ("src", ".cogs")


def run(command, environment):
    print(f"\n== consumer check: {' '.join(command)}", flush=True)
    # shell on Windows so PATH lookups honour the imported environment
    completed = subprocess.run(command, env=environment, shell=IS_WINDOWS)
    if completed.returncode != 0:
        raise ToolError(f"{' '.join(command[:2])} failed with exit code {completed.returncode}")


def check_bundle(source_dir, bundle):
    """The bundle and its map must be the same wherever the game's folder is."""
    for module in bundle_modules(bundle):
        if module != "lualib_bundle" and not module.startswith(MODULE_PREFIXES):
            raise ToolError(f"{bundle.name} has the module {module}, named from outside the game")

    map_file = Path(f"{bundle}.map")
    for source in json.loads(map_file.read_text(encoding="utf-8"))["sources"]:
        # normpath and not resolve, which would follow the link to the engine
        located = Path(os.path.normpath(bundle.parent / source))
        if not located.is_file() or not located.is_relative_to(source_dir) or \
                located.relative_to(source_dir).parts[0] not in SOURCE_FOLDERS:
            raise ToolError(f"{map_file.name} has the source {source}, which is not in the game")

    for path in (bundle, map_file):
        content = path.read_text(encoding="utf-8").lower()
        for folder in (source_dir, REPO_ROOT, Path.home()):
            name = folder.as_posix().lower()
            for form in (name, name.replace("/", "\\"), name.replace("/", "\\\\"),
                         name.replace("/", ".")):
                if form in content:
                    raise ToolError(f"{path.name} contains {form}")
    print(f"\n== consumer check: {bundle.name} names nothing outside the game", flush=True)


def check_tests(build_dir, environment):
    command = ["ctest", "--test-dir", str(build_dir)]
    listed = subprocess.run([*command, "--show-only=json-v1"], env=environment, shell=IS_WINDOWS,
                            capture_output=True, check=True).stdout
    names = {test["name"] for test in json.loads(listed)["tests"]}
    if names != GAME_TESTS:
        raise ToolError(f"the game has the tests {sorted(names)}, not {sorted(GAME_TESTS)}")
    run([*command, "--output-on-failure"], environment)


def check_bundles(source_dir, build_dir):
    game, tests = (build_dir / "scripts" / name / f"{name}.lua"
                   for name in (GAME, f"{GAME}_rules"))
    if GAME_ENTRY not in bundle_modules(game):
        raise ToolError(f"{game.name} has no module {GAME_ENTRY}")
    check_bundle(source_dir, game)
    check_bundle(source_dir, tests)


def check_consumer():
    environment = msvc_environment() if IS_WINDOWS else dict(os.environ)
    source_dir = empty_rehearsal_dir("consumer")
    shutil.copytree(CONSUMER_SOURCE, source_dir, dirs_exist_ok=True)
    (source_dir / "cmake").mkdir()
    shutil.copy(BOOTSTRAP, source_dir / "cmake")
    build_dir = source_dir / "build"
    compilers = ["-DCMAKE_C_COMPILER=cl", "-DCMAKE_CXX_COMPILER=cl"] if IS_WINDOWS else []
    run(["cmake", "-S", str(source_dir), "-B", str(build_dir), "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Debug", f"-DCOGS_ENGINE_DIR={REPO_ROOT.as_posix()}",
         f"-DCOGS_CACHE_DIR={cache_dir().as_posix()}", *compilers], environment)
    run(["cmake", "--build", str(build_dir)], environment)
    check_tests(build_dir, environment)
    check_bundles(source_dir, build_dir)

    engine_build = build_dir / "cogs-engine"
    if not (engine_build / "apps" / "headless" / f"cogs_headless{EXE_SUFFIX}").is_file():
        raise ToolError("the engine did not build cogs_headless")
    for left_out in ("tests", "apps/playground", "apps/demo"):
        if (engine_build / left_out).exists():
            raise ToolError(f"the engine built its own {left_out}")

    output = subprocess.run([str(build_dir / f"consumer{EXE_SUFFIX}")], capture_output=True,
                            text=True, timeout=RUN_TIMEOUT_SECONDS, check=True).stdout.strip()
    if output != engine_version():
        raise ToolError(f"the consumer printed '{output}', not '{engine_version()}'")
    print(f"\nconsumer check: ok, printed {output}", flush=True)


def main():
    try:
        check_consumer()
    except (ToolError, OSError, subprocess.SubprocessError) as error:
        print(f"consumer check: FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
