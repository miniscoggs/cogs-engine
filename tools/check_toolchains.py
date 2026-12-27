#!/usr/bin/env python3
"""Check that everything stating a tool's version agrees with toolchains.json.

    python tools/check_toolchains.py                the working tree
    python tools/check_toolchains.py --self-test    that a planted mismatch is found

The places: the table in docs/TOOLCHAINS.md, package.json's compiler versions, the setup action,
which must read its versions from the file, the Python and Ninja versions the workflows state
themselves, COGS_VERSION, and the minimum CMake, Python and macOS versions the CMake files state.
verify.py's script checks run both forms.
"""

import argparse
import json
import re
import shutil
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
TOOLCHAINS = "toolchains.json"
DOCUMENT = "docs/TOOLCHAINS.md"
PACKAGE = "package.json"
ACTION = ".github/actions/setup-cogs/action.yml"
VERSION = "cmake/cogs_version.cmake"
CMAKE_LISTS = ("CMakeLists.txt", "templates/game/CMakeLists.txt")
PRESETS = ("CMakePresets.json", "templates/game/CMakePresets.json")
ENGINE_TOML_READER = "cmake/cogs_engine_toml.cmake"
WORKFLOWS_DIR = ".github/workflows"
DAWN_WORKFLOW = f"{WORKFLOWS_DIR}/dawn.yml"
FILES = (TOOLCHAINS, DOCUMENT, PACKAGE, ACTION, VERSION, *CMAKE_LISTS, *PRESETS,
         ENGINE_TOML_READER)

# a row of the document's table: | tool | `key.in.the.file` | version |
ROW_PATTERN = re.compile(r"^\|[^|]*\| `([a-z_.-]+)` \| `([^`]+)` \|", re.MULTILINE)
# what each of the action's version settings must be
ACTION_SETTINGS = {
    r"python-version:\s*(.+)": "${{ fromJSON(steps.toolchains.outputs.json).python.ci }}",
    r"node-version:\s*(.+)": "${{ fromJSON(steps.toolchains.outputs.json).node }}",
    r"NINJA_VERSION:\s*(.+)": "${{ fromJSON(steps.toolchains.outputs.json).ninja }}",
    r"EMSCRIPTEN_VERSION:\s*(.+)": "${{ fromJSON(steps.toolchains.outputs.json).emscripten }}",
}
# what a workflow that installs a tool itself states, and the key it must equal
WORKFLOW_SETTINGS = {
    r'python-version:\s*"?([^"\s]+)': "python.ci",
    r"ninja==(\S+)": "ninja",
}


def flatten(values, prefix=""):
    """{"a": {"b": "1"}} as {"a.b": "1"}."""
    flat = {}
    for name, value in values.items():
        if isinstance(value, dict):
            flat.update(flatten(value, f"{prefix}{name}."))
        else:
            flat[prefix + name] = value
    return flat


def problems(root):
    """One line for each disagreement, naming both places."""
    def read(path):
        return (root / path).read_text(encoding="utf-8")

    found = []

    def compare(key, place, stated):
        if stated != wanted.get(key):
            found.append(f"{TOOLCHAINS} has {key} {wanted.get(key)}, {place} has {stated}")

    wanted = flatten(json.loads(read(TOOLCHAINS)))

    rows = dict(ROW_PATTERN.findall(read(DOCUMENT)))
    for key in sorted(wanted.keys() | rows.keys()):
        compare(key, DOCUMENT, rows.get(key))

    dependencies = json.loads(read(PACKAGE))["devDependencies"]
    for name in ("typescript", "typescript-to-lua"):
        compare(name, PACKAGE, dependencies.get(name))

    action = read(ACTION)
    for pattern, expression in ACTION_SETTINGS.items():
        settings = re.findall(pattern, action)
        if settings != [expression]:
            stated = ", ".join(settings) or "nothing"
            found.append(f"{ACTION} must take {pattern.split(':')[0]} from {TOOLCHAINS} as "
                         f"{expression}, it has {stated}")

    for workflow in sorted((root / WORKFLOWS_DIR).glob("*.yml")):
        path = workflow.relative_to(root).as_posix()
        for pattern, key in WORKFLOW_SETTINGS.items():
            for stated in sorted(set(re.findall(pattern, read(path)))):
                compare(key, path, stated)

    python_minimum = re.search(r"find_package\(Python3 ([0-9.]+)", read(ENGINE_TOML_READER))
    compare("python.minimum", ENGINE_TOML_READER, python_minimum and python_minimum.group(1))

    version = re.search(r'^set\(COGS_VERSION "(.+?)"\)', read(VERSION), re.MULTILINE)
    compare("engine", VERSION, version and version.group(1))

    for path in CMAKE_LISTS:
        minimum = re.search(r"cmake_minimum_required\(VERSION ([0-9.]+)\)", read(path))
        compare("cmake.minimum", path, minimum and minimum.group(1))
    for path in PRESETS:
        presets = json.loads(read(path))
        minimum = presets["cmakeMinimumRequired"]
        compare("cmake.minimum", path, f"{minimum['major']}.{minimum['minor']}")
        for preset in presets["configurePresets"]:
            target = preset.get("cacheVariables", {}).get("CMAKE_OSX_DEPLOYMENT_TARGET")
            if target is not None:
                compare("macos.deployment_target", path, target)
    return found


def self_test():
    """Plants one mismatch at a time in a copy of the checked files."""
    plants = {
        DOCUMENT: ("| `ninja` | `", "| `ninja` | `9."),
        PACKAGE: ('"typescript": "', '"typescript": "9.'),
        ACTION: ("node-version: ", 'node-version: "9" # '),
        VERSION: ('set(COGS_VERSION "', 'set(COGS_VERSION "9.'),
        DAWN_WORKFLOW: ("ninja==", "ninja==9."),
        ENGINE_TOML_READER: ("find_package(Python3 ", "find_package(Python3 9."),
    }
    workflows = [path.relative_to(REPO_ROOT).as_posix()
                 for path in (REPO_ROOT / WORKFLOWS_DIR).glob("*.yml")]
    for path, (text, replacement) in plants.items():
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for name in (*FILES, *workflows):
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(REPO_ROOT / name, root / name)
            if problems(root):
                return f"the unchanged copy fails: {problems(root)}"
            original = (root / path).read_text(encoding="utf-8")
            (root / path).write_text(original.replace(text, replacement, 1), encoding="utf-8")
            found = problems(root)
            if len(found) != 1 or path not in found[0] or TOOLCHAINS not in found[0]:
                return f"a mismatch planted in {path} gave: {found}"
    return None


def main():
    parser = argparse.ArgumentParser(description="Check the stated tool versions agree.")
    parser.add_argument("--self-test", action="store_true", help="check the check")
    arguments = parser.parse_args()
    if arguments.self_test:
        failure = self_test()
        found = [f"self-test: {failure}"] if failure else []
    else:
        found = problems(REPO_ROOT)
    for line in found:
        print(f"check_toolchains: {line}", file=sys.stderr)
    if not found:
        print("check_toolchains: ok")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
