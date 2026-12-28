#!/usr/bin/env python3
"""Check that a project outside the repository can add the engine and use its libraries directly.

    python tools/tests/consumer_check.py

Makes a game's folder from tests/consumer as tools/make_game_repo.py does, in the folder `consumer`
under COGS_REHEARSAL_DIR (by default `cogs` in the system's temporary folder), with tests/consumer's
own CMakeLists.txt and C++ program, and builds it with this checkout as the engine and without
presets. sample_rehearsal.py covers a whole game that fetches the engine; this covers what that does
not: a program beside the game that links the engine's libraries itself, which must print the
engine's version, and a game with no optional module and no debug entry. The engine must bring its
headless runner and leave out its own tests and apps, and the game's tests must pass.
"""

import os
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from build_paths import REPO_ROOT, cache_dir, empty_rehearsal_dir  # noqa: E402
from game_checks import EXE_SUFFIX, check_bundles, check_tests, run  # noqa: E402
from make_game_repo import game_files, make_game_repo  # noqa: E402
from toolchain_env import IS_WINDOWS, ToolError, msvc_environment  # noqa: E402
from verify import engine_version  # noqa: E402

CONSUMER_SOURCE = REPO_ROOT / "tests" / "consumer"
OWN_FILES = ("CMakeLists.txt", "link_check.cpp")  # what no game's repository starts with
GAME = "consumer_game"
GAME_TESTS = {f"{GAME}_{check}" for check in ("typecheck", "lint", "rules", "smoke")}
RUN_TIMEOUT_SECONDS = 60


def check_consumer():
    environment = msvc_environment() if IS_WINDOWS else dict(os.environ)
    source_dir = empty_rehearsal_dir("consumer")
    make_game_repo(game_files(CONSUMER_SOURCE), source_dir)
    for name in OWN_FILES:
        shutil.copy(CONSUMER_SOURCE / name, source_dir)
    build_dir = source_dir / "build"
    compilers = ["-DCMAKE_C_COMPILER=cl", "-DCMAKE_CXX_COMPILER=cl"] if IS_WINDOWS else []
    run(["cmake", "-S", str(source_dir), "-B", str(build_dir), "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Debug", f"-DCOGS_ENGINE_DIR={REPO_ROOT.as_posix()}",
         f"-DCOGS_CACHE_DIR={cache_dir().as_posix()}", *compilers], environment, source_dir)
    run(["cmake", "--build", str(build_dir)], environment, source_dir)
    check_tests(build_dir, environment, GAME_TESTS)
    check_bundles(source_dir, build_dir, GAME)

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
