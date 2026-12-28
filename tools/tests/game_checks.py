"""What the checks that build a game outside the repository share."""

import json
import os
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from build_paths import REPO_ROOT  # noqa: E402
from toolchain_env import IS_WINDOWS, ToolError  # noqa: E402
from verify import bundle_modules  # noqa: E402

EXE_SUFFIX = ".exe" if IS_WINDOWS else ""
GAME_ENTRY = "src.main"
# what a module's name may start with: the game's own scripts, and the engine and the generated test
# entry in the game's .cogs folder
MODULE_PREFIXES = ("src.", "_cogs.")
SOURCE_FOLDERS = ("src", ".cogs")


def run(command, environment, directory):
    print(f"\n== in {directory}: {' '.join(command)}", flush=True)
    # shell on Windows so PATH lookups honour the imported environment
    completed = subprocess.run(command, cwd=directory, env=environment, shell=IS_WINDOWS)
    if completed.returncode != 0:
        raise ToolError(f"{' '.join(command[:2])} failed with exit code {completed.returncode}")


def check_tests(build_dir, environment, expected):
    """The build must have exactly the expected CTest tests, and they must pass."""
    command = ["ctest", "--test-dir", str(build_dir)]
    listed = subprocess.run([*command, "--show-only=json-v1"], env=environment, shell=IS_WINDOWS,
                            capture_output=True, check=True).stdout
    names = {test["name"] for test in json.loads(listed)["tests"]}
    if names != expected:
        raise ToolError(f"the game has the tests {sorted(names)}, not {sorted(expected)}")
    run([*command, "--output-on-failure"], environment, build_dir)


def names_folder(content, folder):
    """Whether content has the path folder, with any slashes, or with dots for them as a module is
    named. A home folder /root is neither the file `ui/root.ts` nor the field `instance.root`."""
    slashes = re.escape(folder).replace("/", r"(?:/|\\{1,2})")
    dots = re.escape(folder.replace("/", "."))
    return re.search(rf"{slashes}(?![\w.-])|(?<![\w)\]]){dots}(?![\w-])", content) is not None


def check_bundle(game_dir, bundle, private_dirs):
    """The bundle and its map must be the same wherever the game's folder is, and name neither it,
    the repository, the home folder nor any of private_dirs."""
    for module in bundle_modules(bundle):
        if module != "lualib_bundle" and not module.startswith(MODULE_PREFIXES):
            raise ToolError(f"{bundle.name} has the module {module}, named from outside the game")

    map_file = Path(f"{bundle}.map")
    for source in json.loads(map_file.read_text(encoding="utf-8"))["sources"]:
        # normpath and not resolve, which would follow the link to the engine
        located = Path(os.path.normpath(bundle.parent / source))
        if not located.is_file() or not located.is_relative_to(game_dir) or \
                located.relative_to(game_dir).parts[0] not in SOURCE_FOLDERS:
            raise ToolError(f"{map_file.name} has the source {source}, which is not in the game")

    for path in (bundle, map_file):
        content = path.read_text(encoding="utf-8").lower()
        for folder in (game_dir, REPO_ROOT, Path.home(), *private_dirs):
            if names_folder(content, folder.as_posix().lower()):
                raise ToolError(f"{path.name} names the folder {folder}")
    print(f"\n== {bundle.name} names nothing outside the game", flush=True)


def check_bundles(game_dir, build_dir, game, private_dirs=()):
    """Checks the game's bundle, which must have its entry, and its script tests' bundle."""
    game_bundle, tests_bundle = (build_dir / "scripts" / name / f"{name}.lua"
                                 for name in (game, f"{game}_rules"))
    if GAME_ENTRY not in bundle_modules(game_bundle):
        raise ToolError(f"{game_bundle.name} has no module {GAME_ENTRY}")
    check_bundle(game_dir, game_bundle, private_dirs)
    check_bundle(game_dir, tests_bundle, private_dirs)
