#!/usr/bin/env python3
"""Rehearse what a game's own repository does: fetch the engine at its version, build and test.

    python tools/tests/sample_rehearsal.py [--preset NAME]... | --all

Works under COGS_REHEARSAL_DIR (by default `cogs` in the system's temporary folder). `engine` there
stands in for the engine's repository on GitHub: this working tree's files, committed, ignored ones
left out, with v<version> naming the commit. `sample` is the game tools/make_game_repo.py makes of
apps/demo. The sample fetches the engine from `engine`, then builds and runs its tests with each
preset, by default the host's native debug one and web-debug; --all is every preset of the host,
debug, diagnostic and release, native and web. Each build must hold the debug code engine.toml asks
of it and no more, which is compared with that target's debug build when this run made it, and a
native optimised one with debug is started to see it. Afterwards every file of the sample
must be the template's or the demo's, its CI must install the oldest cogs tool that cli.json allows,
.cogs/engine must lead to the fetched engine, the bundles must name no folder of this machine, and
configuring again with COGS_ENGINE_DIR must lead .cogs/engine to this repository. With an optimised
preset the sample's staged folder must name no folder of this machine either and, natively, a copy
of it must run from elsewhere. `starter` is the game make_game_repo.py --new makes: it must build
with the first preset, pass its tests and still be the files it was made of. When that is web-debug and
there is a browser its page is also played, and its pictures must show the sprite and the line of text
whole and in the middle, the line changed by a tap. Every preset, and the
starter, builds a whole engine, which takes minutes.

When COGS_CLI names a cogs program (https://github.com/miniscoggs/cogs-cli), it then makes the starter
again, as `cli_starter`, and builds and tests it with the first preset. It gets the engine from an
archive of `engine`, as it would GitHub's of the tag, and starts from the empty cache `cogs_home`, so
it downloads every tool, over 2 GB for web.
"""

import argparse
import os
import platform
import re
import shutil
import subprocess
import sys
import tomllib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from build_paths import REPO_ROOT, cache_dir, empty_rehearsal_dir, remove_tree  # noqa: E402
from game_checks import EXE_SUFFIX, check_bundles, check_tests, run  # noqa: E402
from make_game_repo import CI_WORKFLOW, game_files, make_game_repo, new_game_files, oldest_cli  # noqa: E402
from toolchain_env import ToolError  # noqa: E402
from verify import (BUNDLE_DEBUG_MARKERS, DEBUG_ENTRY, DEBUG_MARKERS, DISPLAY_ENTRY,  # noqa: E402
                    DISPLAY_MARKERS, NATIVE_PRESET_PREFIXES, PAGE_HOOK_MARKERS,
                    SMOKE_TIMEOUT_SECONDS, SOFTWARE_FLAGS, TOOL_MARKERS, WEB_PRESET_PREFIX,
                    check_markers_absent, check_markers_present, check_module_present,
                    check_modules_absent, check_staged_game, dev_commands, engine_version,
                    is_debug_entry, is_debug_tool, is_display_entry, is_in_debug, is_web,
                    preset_environment, run_scripted_app_smoke)
from verify import run as run_captured  # noqa: E402
from web_smoke import drawn_bands, picture_game  # noqa: E402

GAME_SOURCE = REPO_ROOT / "apps" / "demo"
STARTER_GAME = "starter_game"
STARTER_FRAMES = 120  # long past the tap in its tests/smoke.sim
MIDDLE_TOLERANCE = 0.02  # of the picture's width; a line of text is centred by its advance
FETCHED_ENGINES = cache_dir() / "cpm" / "cogs-engine"  # CPM keeps each fetched version here
MADE_BY_BUILDING = ("build", ".cogs", ".cache")
# set by hand these would replace the engine or the cache that is rehearsed
ENGINE_VARIABLES = ("COGS_ENGINE_DIR", "COGS_CACHE_DIR")
GIT_IDENTITY = ("-c", "user.name=rehearsal", "-c", "user.email=rehearsal@localhost",
                "-c", "commit.gpgsign=false")
ALL_DISPLAYS = ("perf", "view", "assets", "script")
CONFIGURATIONS = ("debug", "diagnostic", "release")


def git(directory, *arguments):
    """Runs git in directory and returns what it prints."""
    completed = subprocess.run(["git", "-c", "core.longpaths=true", "-c", "core.autocrlf=false",
                                *arguments], cwd=directory, capture_output=True)
    if completed.returncode != 0:
        raise ToolError(f"git {arguments[0]} failed in {directory}: "
                        f"{completed.stderr.decode(errors='replace').strip()}")
    return completed.stdout.decode()


def make_engine_repository():
    """Returns a new git repository of the working tree's files, where v<version> is its one branch."""
    repository = empty_rehearsal_dir("engine")
    listed = git(REPO_ROOT, "ls-files", "-z", "--cached", "--others", "--exclude-standard")
    for name in filter(None, listed.split("\0")):
        source = REPO_ROOT / name
        if not source.is_file():  # deleted, but not yet in a commit
            continue
        target = repository / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
    git(repository, "init", f"--initial-branch=v{engine_version()}")
    git(repository, "add", "--all", "--force")  # the machine's own ignore rules do not apply
    git(repository, *GIT_IDENTITY, "commit", "--no-verify", "--message", "the engine")
    return repository


def forget_fetched_engine(repository):
    """Deletes what earlier rehearsals fetched from repository: CPM fetches a version only once."""
    for fetched in FETCHED_ENGINES.glob("*/"):
        config = fetched / ".git" / "config"
        if not config.is_file() or repository.as_posix() in config.read_text(encoding="utf-8"):
            remove_tree(fetched)


def check_link(game_dir, folder, reason):
    """.cogs/engine must lead to folder or to a folder directly in it."""
    linked = (game_dir / ".cogs" / "engine").resolve()
    if linked != folder and linked.parent != folder:
        raise ToolError(f"{reason}, .cogs/engine leads to {linked}, not to {folder}")
    print(f"\n== {reason}, .cogs/engine leads to {linked}", flush=True)


def check_files(game_dir, expected):
    """The game's folder must hold the files it was made of, unchanged, and nothing else."""
    found = {path.relative_to(game_dir) for folder in game_dir.iterdir()
             if folder.name not in MADE_BY_BUILDING
             for path in ([folder] if folder.is_file() else folder.rglob("*")) if path.is_file()}
    if found != set(expected):
        raise ToolError(f"the files of {game_dir} differ from those it was made of: "
                        f"{sorted(map(str, found ^ set(expected)))}")
    for path, contents in expected.items():
        if (game_dir / path).read_bytes() != contents:
            raise ToolError(f"building changed {game_dir / path}")
    print(f"\n== {game_dir.name} is the {len(found)} files it was made of", flush=True)


def check_ci_cli(game_dir):
    """The game's CI must install the oldest cogs tool that the engine works with."""
    workflow = (game_dir / CI_WORKFLOW).read_text(encoding="utf-8")
    versions = re.findall(r'COGS_CLI_VERSION: "(.*)"', workflow)
    if versions != [oldest_cli()]:
        raise ToolError(f"cli.json's oldest cogs is {oldest_cli()}, but {CI_WORKFLOW.as_posix()} "
                        f"installs {versions}")
    print(f"\n== the CI of {game_dir.name} installs cogs {versions[0]}", flush=True)


def asked_debug(preset):
    """What engine.toml asks of a preset's build: its displays, none for no debug host at all, the
    debug tools, and whether debug is off without --debug."""
    target, configuration = preset.split("-")[0], preset.rpartition("-")[2]
    engine_toml = tomllib.loads((GAME_SOURCE / "engine.toml").read_text(encoding="utf-8"))
    table = engine_toml["targets"][target]
    if configuration == "debug":
        return ALL_DISPLAYS, True, False
    flagged = configuration == "release" and table.get("debug") == "flag"
    if configuration == "release" and not flagged:
        return (), False, False
    return tuple(table.get("displays", ALL_DISPLAYS)), False, flagged


def output_dir(build_dir, preset, game):
    return build_dir if preset.endswith("-debug") else build_dir / "dist" / game


def binary(build_dir, preset, game):
    return output_dir(build_dir, preset, game) / f"{game}{'.wasm' if is_web(preset) else EXE_SUFFIX}"


def check_debug_code(preset, game, build_dir):
    """The binary, a page's other files and the bundle must hold what engine.toml asks and no more.
    What must be absent is first found in the target's debug build, when this run made it."""
    displays, tools, _ = asked_debug(preset)
    built = binary(build_dir, preset, game)
    bundle = build_dir / "scripts" / game / f"{game}.lua"
    host = [DISPLAY_MARKERS[0]] if displays else []
    present = host + [f"cogs-debug: {name}".encode() for name in displays]
    if tools:
        check_markers_present(f"{preset} {game} debug code check", [*present, *TOOL_MARKERS], built)
        check_module_present(f"{preset} {game} debug entry check", is_debug_entry, DEBUG_ENTRY,
                             bundle)
        return
    if present:
        check_markers_present(f"{preset} {game} displays check", present, built)
    if "script" in displays:
        check_module_present(f"{preset} {game} display entry check", is_display_entry,
                             DISPLAY_ENTRY, bundle)

    control_preset = f"{preset.rpartition('-')[0]}-debug"
    control_dir = build_dir.parent / control_preset
    control = binary(control_dir, control_preset, game)
    control_bundle = control_dir / "scripts" / game / bundle.name
    if not control.is_file():
        print(f"\n== {preset}: absent debug code not checked, {control_preset} was not built",
              flush=True)
        return
    searched = [built]
    if is_web(preset):
        searched += [built.with_suffix(suffix) for suffix in (".js", ".html", ".data")]
        check_markers_absent(f"{preset} {game} page hooks check", PAGE_HOOK_MARKERS,
                             control.with_suffix(".js"), searched[1:])
    if displays:
        absent = [marker for marker in (*DISPLAY_MARKERS, *TOOL_MARKERS) if marker not in present]
        check_markers_absent(f"{preset} {game} debug code check", absent, control, searched)
        check_modules_absent(f"{preset} {game} bundled debug tools check", is_debug_tool,
                             control_bundle, [bundle])
    else:
        check_markers_absent(f"{preset} {game} debug code check", DEBUG_MARKERS, control, searched)
        check_markers_absent(f"{preset} {game} bundled debug text check", BUNDLE_DEBUG_MARKERS,
                             control, [bundle])
        check_modules_absent(f"{preset} {game} bundled debug modules check", is_in_debug,
                             control_bundle, [bundle])


def check_debug_runs(preset, environment, game, build_dir):
    """Starts a native optimised build that has debug: the performance display must draw, only after
    --debug when the flag is needed, and no command that changes the game may be listed."""
    displays, tools, flagged = asked_debug(preset)
    if is_web(preset) or tools or not displays:
        return

    def start(name, flags, expected):
        label = f"{game} {name} smoke"
        return run_scripted_app_smoke(
            preset, environment, game, output_dir(build_dir, preset, game), label, flags,
            log_prefix=("cogs-debug: > perf", "cogs-debug: '"),
            expected_log=expected, storage=build_dir / "smoke" / "storage" / name.replace(" ", "_"))

    if "perf" in displays:
        shown = ["cogs-debug: > perf shown"]
        runs = [("debug", [], shown, ["perf"])]
        if flagged:
            refused = ("cogs-debug: 'show perf' was not run: debug is off, start with --debug to "
                       "turn it on")
            runs = [("no flag", [], [refused], []), ("flag", ["--debug"], shown, ["perf"])]
        for name, flags, expected, panels in runs:
            drawn = start(name, [*flags, "+show", "perf"], expected).get("panels_drawn")
            if drawn != panels:
                raise ToolError(f"{preset} {game} {name}: drew the windows {drawn}, not {panels}")
    label = f"{preset} {game} command tiers smoke"
    command = [str(binary(build_dir, preset, game)), "--frames", "20", "--exit", *SOFTWARE_FLAGS,
               "--storage", str(build_dir / "smoke" / "storage" / "list"),
               *(["--debug"] if flagged else []), "+list"]
    output = run_captured(label, command, environment, SMOKE_TIMEOUT_SECONDS, capture_output=True)
    if "cogs-debug: > list (display): " not in output or dev_commands(output):
        raise ToolError(f"{label}: the commands were not listed, or one of them changes the game")


def configure(game_dir, preset, environment, *settings):
    run(["cmake", "--preset", preset, *settings], environment, game_dir)


def build_and_test(game_dir, game, preset, environment, repository):
    """Builds the game with the engine fetched from repository, tests it and checks its bundles.
    Returns its build folder."""
    configure(game_dir, preset, environment,
              f"-DCOGS_ENGINE_REPOSITORY={repository.as_posix()}",
              f"-DCOGS_CACHE_DIR={cache_dir().as_posix()}")
    check_link(game_dir, FETCHED_ENGINES, "with a fetched engine")
    run(["cmake", "--build", "--preset", preset], environment, game_dir)
    checks = ["typecheck", "lint", "rules"] + ([] if is_web(preset) else ["smoke"])
    build_dir = game_dir / "build" / preset
    check_tests(build_dir, environment, {f"{game}_{check}" for check in checks})
    check_bundles(game_dir, build_dir, game, [game_dir.parent, cache_dir()])
    return build_dir


def check_starter_picture(path):
    """The picture must hold the sprite and, below it, the line of text, both whole and centred."""
    bands = drawn_bands(path.read_bytes())
    if len(bands) != 2 or any(left <= 0 or top <= 0 or right >= 1 or bottom >= 1 or
                              abs((left + right) / 2 - 0.5) > MIDDLE_TOLERANCE
                              for left, top, right, bottom in bands):
        raise ToolError(f"{path} does not show a whole sprite above a whole line of text in the "
                        f"middle, but has something drawn at {bands}")


def check_starter_page(starter, build_dir):
    """Plays the starter's page without a tap and with one."""
    page = build_dir / f"{STARTER_GAME}.html"
    tap = (starter / "tests" / "smoke.sim").read_text(encoding="utf-8")
    pictures = picture_game(page, {"untapped": "", "tapped": tap}, STARTER_FRAMES)
    if pictures is None:
        print("\n== starter page: not played, no browser found", flush=True)
        return
    for path in pictures:
        check_starter_picture(path)
    untapped, tapped = (path.read_bytes() for path in pictures)
    if untapped == tapped:
        raise ToolError(f"a tap changed nothing in {pictures[1]}")
    print("\n== starter page: shows the sprite and the line of text, which a tap changes", flush=True)


def rehearse_starter(preset, environment, repository):
    """Makes a new game from the starter, builds it and tests it."""
    files = new_game_files(STARTER_GAME)
    starter = empty_rehearsal_dir("starter")
    make_game_repo(files, starter)
    check_ci_cli(starter)
    build_dir = build_and_test(starter, STARTER_GAME, preset, environment, repository)
    if preset == "web-debug":  # only a debug page has the test hooks
        check_starter_page(starter, build_dir)
    check_files(starter, files)


def find_cli():
    """The cogs program that COGS_CLI names, or None when it is not set."""
    named = os.environ.get("COGS_CLI")
    if not named:
        return None
    found = shutil.which(named)
    if found is None:
        raise ToolError(f"COGS_CLI is {named}, which is not a program")
    return str(Path(found).resolve())


def rehearse_cli(cli, preset, repository):
    """Has the cogs program make, build and test a new game, from an empty cache."""
    version = engine_version()
    home = empty_rehearsal_dir("cogs_home")
    remote = empty_rehearsal_dir("remote")
    git(repository, "archive", "--format=tar.gz", f"--prefix=cogs-engine-{version}/",
        f"--output={remote / f'engine-{version}.tar.gz'}", f"v{version}")
    # the machine's own, not a preset's: cogs finds the compiler by itself
    environment = {name: value for name, value in os.environ.items() if name not in ENGINE_VARIABLES}
    environment["COGS_HOME"] = str(home)
    environment["COGS_ENGINE_URL"] = f"file://{remote.as_posix()}/engine-{{version}}.tar.gz"

    starter = empty_rehearsal_dir("cli_starter")
    run([cli, "new", STARTER_GAME, "--engine", version, "--path", str(starter)], environment,
        starter.parent)
    options = ["--target", preset.split("-")[0], "--profile", preset.rpartition("-")[2]]
    run([cli, "build", *options], environment, starter)
    check_link(starter, home / "engines", "built by cogs")
    run([cli, "test", *options], environment, starter)
    check_files(starter, new_game_files(STARTER_GAME))
    if (starter / ".cache").exists():
        raise ToolError(f"cogs downloaded into {starter / '.cache'}, not only into {home}")
    print(f"\n== {preset}: cogs made, built and tested the starter", flush=True)


def rehearse(presets):
    cli = find_cli()
    game = tomllib.loads((GAME_SOURCE / "engine.toml").read_text(encoding="utf-8"))["game"]["name"]
    repository = make_engine_repository()
    forget_fetched_engine(repository)
    sample = empty_rehearsal_dir("sample")
    files = game_files(GAME_SOURCE)
    make_game_repo(files, sample)
    check_ci_cli(sample)

    environments = {}
    for preset in presets:
        environments[preset] = {name: value for name, value in preset_environment(preset).items()
                                if name not in ENGINE_VARIABLES}
        build_dir = build_and_test(sample, game, preset, environments[preset], repository)
        if not preset.endswith("-debug"):
            check_staged_game(preset, environments[preset], game, build_dir,
                              [sample.parent, REPO_ROOT, cache_dir()])
        check_debug_code(preset, game, build_dir)
        check_debug_runs(preset, environments[preset], game, build_dir)
    check_files(sample, files)

    configure(sample, presets[0], environments[presets[0]],
              f"-DCOGS_ENGINE_DIR={REPO_ROOT.as_posix()}")
    check_link(sample, REPO_ROOT, "with COGS_ENGINE_DIR")
    rehearse_starter(presets[0], environments[presets[0]], repository)
    if cli:
        rehearse_cli(cli, presets[0], repository)
    print(f"\nsample rehearsal: ok ({', '.join(presets)})", flush=True)


def host_presets(configurations):
    """The host's native presets, when it has them, and the web's, of each configuration."""
    native_prefix = NATIVE_PRESET_PREFIXES.get(platform.system())
    prefixes = ([native_prefix] if native_prefix else []) + [WEB_PRESET_PREFIX]
    return [f"{prefix}-{configuration}" for prefix in prefixes for configuration in configurations]


def main():
    parser = argparse.ArgumentParser(description="Build a game that fetches the engine.")
    scope = parser.add_mutually_exclusive_group()
    scope.add_argument("--preset", action="append", help="a preset to build, instead of the "
                       "native debug one and web-debug; may be given more than once")
    scope.add_argument("--all", action="store_true", help="build every preset of this host")
    arguments = parser.parse_args()
    try:
        rehearse(arguments.preset
                 or host_presets(CONFIGURATIONS if arguments.all else CONFIGURATIONS[:1]))
    except (ToolError, OSError, subprocess.SubprocessError) as error:
        print(f"sample rehearsal: FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
