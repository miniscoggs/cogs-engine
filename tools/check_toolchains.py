#!/usr/bin/env python3
"""Check that everything stating a tool's version agrees with toolchains.json.

    python tools/check_toolchains.py                the working tree
    python tools/check_toolchains.py --self-test    that a planted mismatch is found
    python tools/check_toolchains.py --downloads    that every archive cli.json lists, for every
                                                    host, has its SHA-256 and holds its programs

The places: the table in docs/TOOLCHAINS.md, package.json's compiler versions, the setup action,
which must read its versions from the file, the Python and Ninja versions the workflows state
themselves, COGS_VERSION, the minimum CMake, Python and macOS versions the CMake files state, and
cli.json, which must also have every key a command-line tool reads. verify.py's script checks run
the first two forms. The third downloads several hundred megabytes into build/, so run it by hand
after changing cli.json.
"""

import argparse
import hashlib
import json
import re
import shutil
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
from pathlib import Path, PurePosixPath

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
CLI = "cli.json"
FILES = (TOOLCHAINS, CLI, DOCUMENT, PACKAGE, ACTION, VERSION, *CMAKE_LISTS, *PRESETS,
         ENGINE_TOML_READER)
DOWNLOADS_DIR = REPO_ROOT / "build" / "cli-downloads"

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

VERSION_PATTERN = r"\d+\.\d+\.\d+"
CLI_SCHEMA = 1
CLI_HOSTS = ("windows-x64", "macos-arm64", "macos-x64", "linux-x64")
CLI_TOOLS = ("cmake", "ninja", "node", "python", "emsdk")
# what cli.json must say of each tool's archive for each host
CLI_ARCHIVE_KEYS = {
    "url": (str, r"https://\S+(\.tar\.gz|\.zip)"),
    "sha256": (str, r"[0-9a-f]{64}"),
    "strip": (int, r"\d"),
    "bin": (str, r"\.|\w[^\\:]*"),  # a relative path with forward slashes
}
# every other key it must have, but the lists
CLI_KEYS = {
    "schema": (int, str(CLI_SCHEMA)),
    "engine": (str, VERSION_PATTERN),
    "cli.minimum": (str, VERSION_PATTERN),
    **{f"presets.{target}": (str, r"[a-z-]+") for target in ("windows", "macos", "web")},
    **{f"tools.{tool}.version": (str, VERSION_PATTERN) for tool in CLI_TOOLS},
    "tools.emsdk.emscripten": (str, VERSION_PATTERN),
    **{f"tools.{tool}.hosts.{host}.{key}": rule for tool in CLI_TOOLS for host in CLI_HOSTS
       for key, rule in CLI_ARCHIVE_KEYS.items()},
}
CLI_LISTS = ("profiles", "commands.new", "commands.watch")


def flatten(values, prefix=""):
    """{"a": {"b": "1"}} as {"a.b": "1"}."""
    flat = {}
    for name, value in values.items():
        if isinstance(value, dict):
            flat.update(flatten(value, f"{prefix}{name}."))
        else:
            flat[prefix + name] = value
    return flat


def version_parts(version):
    return [int(part) for part in version.split(".")]


def cli_shape_problems(stated):
    """One line for each key of the flattened cli.json that is missing or malformed."""
    found = []
    for key, (kind, pattern) in CLI_KEYS.items():
        value = stated.get(key)
        if not isinstance(value, kind) or not re.fullmatch(pattern, str(value)):
            found.append(f"{CLI} has {key} {value}, it must match {pattern}")
    for key in CLI_LISTS:
        value = stated.get(key)
        if not isinstance(value, list) or not value or not all(isinstance(item, str)
                                                               for item in value):
            found.append(f"{CLI} has {key} {value}, it must be a list of strings")
    return found


def cli_problems(root, wanted):
    """One line for each thing wrong with cli.json, given the flattened toolchains.json."""
    try:
        contract = json.loads((root / CLI).read_text(encoding="utf-8"))
    except OSError as error:
        return [f"{CLI} cannot be read: {error}"]
    except json.JSONDecodeError as error:
        return [f"{CLI} is not JSON: {error}"]
    if not isinstance(contract, dict):
        return [f"{CLI} is not a JSON object"]
    stated = flatten(contract)
    found = cli_shape_problems(stated)
    if found:
        return found

    def require(agrees, key, wanted_key):
        if not agrees:
            found.append(f"{TOOLCHAINS} has {wanted_key} {wanted[wanted_key]}, "
                         f"{CLI} has {key} {stated[key]}")

    for key, wanted_key in (("engine", "engine"), ("tools.ninja.version", "ninja"),
                            ("tools.emsdk.emscripten", "emscripten")):
        require(stated[key] == wanted[wanted_key], key, wanted_key)
    node = "tools.node.version"
    require(stated[node].split(".")[0] == wanted["node"], node, "node")
    for tool in ("cmake", "python"):
        key = f"tools.{tool}.version"
        minimum = f"{tool}.minimum"
        require(version_parts(stated[key]) >= version_parts(wanted[minimum]), key, minimum)

    if not found:  # a wrong version would be reported again for each host
        for tool in CLI_TOOLS:
            version = stated[f"tools.{tool}.version"]
            for host in CLI_HOSTS:
                url = f"tools.{tool}.hosts.{host}.url"
                if version not in stated[url]:
                    found.append(f"{CLI} has {tool} {version}, but {url} is {stated[url]}")

    template_presets = PRESETS[1]
    presets = json.loads((root / template_presets).read_text(encoding="utf-8"))["configurePresets"]
    offered = {preset["name"] for preset in presets if not preset.get("hidden")}
    named = {f"{stated[f'presets.{target}']}-{profile}" for target in ("windows", "macos", "web")
             for profile in stated["profiles"]}
    if named != offered:
        found.append(f"{CLI}'s presets and profiles do not make those of {template_presets}, "
                     f"which differ in {', '.join(sorted(named ^ offered))}")
    for command in ("new", "watch"):
        script = stated[f"commands.{command}"][0]
        if not (root / script).is_file():
            found.append(f"{CLI} has commands.{command} {script}, which does not exist")
    if "--new" not in stated["commands.new"]:  # without it the script wants --game
        found.append(f"{CLI} has commands.new {stated['commands.new']}, which has no --new")
    return found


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
    return found + cli_problems(root, wanted)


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
    # a key of cli.json, what to put there (None removes it) and what the line must name
    cli_plants = [
        ("engine", "9.0.0", TOOLCHAINS),
        ("tools.ninja.version", "9.0.0", TOOLCHAINS),
        ("tools.emsdk.emscripten", "9.0.0", TOOLCHAINS),
        ("tools.node.version", "9.0.0", TOOLCHAINS),
        ("tools.cmake.version", "3.9.0", TOOLCHAINS),
        ("tools.python.version", "3.9.0", TOOLCHAINS),
        ("schema", CLI_SCHEMA + 1, "schema"),
        ("cli.minimum", None, "cli.minimum"),
        ("tools.cmake.hosts.linux-x64.sha256", None, "tools.cmake.hosts.linux-x64.sha256"),
        ("tools.node.hosts.macos-x64.strip", "1", "tools.node.hosts.macos-x64.strip"),
        ("tools.ninja.hosts.windows-x64.url", "https://example.com/ninja-9.zip", "ninja-9.zip"),
        ("presets.web", "wasm", "wasm-debug"),
        ("commands.new", [], "commands.new"),
        ("commands.new", ["tools/make_game_repo.py"], "--new"),
        ("commands.watch", ["tools/missing.py"], "tools/missing.py"),
    ]
    contract = json.loads((REPO_ROOT / CLI).read_text(encoding="utf-8"))
    copied = [*FILES, *(command[0] for command in contract["commands"].values()),
              *(path.relative_to(REPO_ROOT).as_posix()
                for path in (REPO_ROOT / WORKFLOWS_DIR).glob("*.yml"))]
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        for name in copied:
            (root / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(REPO_ROOT / name, root / name)
        if problems(root):
            return f"the unchanged copy fails: {problems(root)}"

        def failure(path, changed, named, plant):
            """What is wrong with the report on the file's changed text, or None."""
            original = (root / path).read_text(encoding="utf-8")
            (root / path).write_text(changed, encoding="utf-8")
            found = problems(root)
            (root / path).write_text(original, encoding="utf-8")
            if len(found) != 1 or path not in found[0] or named not in found[0]:
                return f"{plant} planted in {path} gave: {found}"
            return None

        failures = [failure(path, (root / path).read_text(encoding="utf-8").replace(
                        text, replacement, 1), TOOLCHAINS, "a mismatch")
                    for path, (text, replacement) in plants.items()]
        failures += [failure(CLI, json.dumps(with_value(contract, key, value)), named,
                             f"{key} {value}") for key, value, named in cli_plants]
        failures.append(failure(CLI, "{", "not JSON", "broken JSON"))
        failures.append(failure(CLI, "[]", "not a JSON object", "a list"))
        (root / CLI).unlink()
        found = problems(root)
        if len(found) != 1 or f"{CLI} cannot be read" not in found[0]:
            failures.append(f"no {CLI} gave: {found}")
    return next(filter(None, failures), None)


def with_value(values, key, value):
    """A copy with the value at a dotted key replaced, or removed when it is None."""
    first, _, rest = key.partition(".")
    changed = {**values, first: with_value(values[first], rest, value) if rest else value}
    return {name: entry for name, entry in changed.items() if entry is not None}


def archive_files(archive):
    """The path of every file and link in a .zip or .tar.gz."""
    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive) as contents:
            return [name for name in contents.namelist() if not name.endswith("/")]
    with tarfile.open(archive) as contents:
        return [member.name for member in contents if not member.isdir()]


def program_name(tool, host):
    if not host.startswith("windows"):
        return tool
    return f"{tool}.bat" if tool == "emsdk" else f"{tool}.exe"


def download(url, target):
    """Writes what the URL holds to a file and returns its SHA-256."""
    target.parent.mkdir(parents=True, exist_ok=True)
    print(f"== downloading {url}", flush=True)
    with urllib.request.urlopen(url) as response, target.open("wb") as file:
        shutil.copyfileobj(response, file)
    with target.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def download_problems():
    """One line for each archive of cli.json that cannot be downloaded, has another SHA-256 or does
    not hold the tool's program where the file says."""
    tools = json.loads((REPO_ROOT / CLI).read_text(encoding="utf-8"))["tools"]
    found = []
    digests = {}  # by URL, as hosts share archives
    for tool, details in tools.items():
        for host, archive in details["hosts"].items():
            url = archive["url"]
            target = DOWNLOADS_DIR / tool / url.rsplit("/", 1)[1]
            place = f"{CLI} tools.{tool}.hosts.{host}"
            try:
                if url not in digests:
                    digests[url] = download(url, target)
            except OSError as error:
                found.append(f"{place}: {url}: {error}")
                continue
            if digests[url] != archive["sha256"]:
                found.append(f"{place}: {url} has SHA-256 {digests[url]}, "
                             f"not {archive['sha256']}")
                continue
            program = PurePosixPath(archive["bin"]) / program_name(tool, host)
            unpacked = {PurePosixPath(*PurePosixPath(name).parts[archive["strip"]:])
                        for name in archive_files(target)}
            if program not in unpacked:
                found.append(f"{place}: {url} has no {program} once unpacked")
    return found


def main():
    parser = argparse.ArgumentParser(description="Check the stated tool versions agree.")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--self-test", action="store_true", help="check the check")
    mode.add_argument("--downloads", action="store_true",
                      help=f"download every archive {CLI} lists, for every host, and compare its "
                           "SHA-256; too slow and too dependent on the network for verify.py")
    arguments = parser.parse_args()
    if arguments.self_test:
        failure = self_test()
        found = [f"self-test: {failure}"] if failure else []
    else:
        found = problems(REPO_ROOT)
        if arguments.downloads and not found:
            found = download_problems()
    for line in found:
        print(f"check_toolchains: {line}", file=sys.stderr)
    if not found:
        print("check_toolchains: ok")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
