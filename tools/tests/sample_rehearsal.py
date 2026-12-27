#!/usr/bin/env python3
"""Rehearse what a game's own repository does: fetch the engine at its version, build and test.

    python tools/tests/sample_rehearsal.py [--preset NAME]...

Works under COGS_REHEARSAL_DIR (by default `cogs` in the system's temporary folder). `engine` there
stands in for the engine's repository on GitHub: this working tree's files, committed, ignored ones
left out, with v<version> naming the commit. `sample` is the game tools/make_game_repo.py makes of
apps/demo. The sample fetches the engine from `engine`, then builds and runs its tests with each
preset, by default the host's native debug one and web-debug. Afterwards every file of the sample
must be the template's or the demo's, its CI must use the setup action at the engine version's tag,
.cogs/engine must lead to the fetched engine, the bundles must name no folder of this machine, and
configuring again with COGS_ENGINE_DIR must lead .cogs/engine to this repository. With an optimised
preset the sample's staged folder must name no folder of this machine either and, natively, a copy
of it must run from elsewhere. It builds a whole second engine for each preset, which takes minutes.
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
from game_checks import check_bundles, check_tests, run  # noqa: E402
from make_game_repo import CI_WORKFLOW, game_files, make_game_repo  # noqa: E402
from toolchain_env import ToolError  # noqa: E402
from verify import (NATIVE_PRESET_PREFIXES, check_staged_game, engine_version,  # noqa: E402
                    is_web, preset_environment)

GAME_SOURCE = REPO_ROOT / "apps" / "demo"
FETCHED_ENGINES = cache_dir() / "cpm" / "cogs-engine"  # CPM keeps each fetched version here
MADE_BY_BUILDING = ("build", ".cogs", ".cache")
# set by hand these would replace the engine or the cache that is rehearsed
ENGINE_VARIABLES = ("COGS_ENGINE_DIR", "COGS_CACHE_DIR")
GIT_IDENTITY = ("-c", "user.name=rehearsal", "-c", "user.email=rehearsal@localhost",
                "-c", "commit.gpgsign=false")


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


def check_link(sample, folder, reason):
    """.cogs/engine must lead to folder or to a folder directly in it."""
    linked = (sample / ".cogs" / "engine").resolve()
    if linked != folder and linked.parent != folder:
        raise ToolError(f"{reason}, .cogs/engine leads to {linked}, not to {folder}")
    print(f"\n== {reason}, .cogs/engine leads to {linked}", flush=True)


def check_files(sample):
    """The sample must hold the template's and the game's files, unchanged, and nothing else."""
    expected = game_files(GAME_SOURCE)
    found = {path.relative_to(sample) for folder in sample.iterdir()
             if folder.name not in MADE_BY_BUILDING
             for path in ([folder] if folder.is_file() else folder.rglob("*")) if path.is_file()}
    if found != set(expected):
        raise ToolError("the sample's files differ from the template's and the game's: "
                        f"{sorted(map(str, found ^ set(expected)))}")
    for path, contents in expected.items():
        if (sample / path).read_bytes() != contents:
            raise ToolError(f"building changed the sample's {path}")
    print(f"\n== the sample is {len(found)} files of the template and the game", flush=True)


def check_ci_tag(sample):
    """The sample's CI must use the setup action of the engine version that engine.toml names."""
    engine = tomllib.loads((sample / "engine.toml").read_text(encoding="utf-8"))["engine"]
    workflow = (sample / CI_WORKFLOW).read_text(encoding="utf-8")
    tags = re.findall(r"uses: \S+/setup-cogs@(\S+)", workflow)
    if tags != [f"v{engine['version']}"]:
        raise ToolError(f"engine.toml asks for {engine['version']}, but {CI_WORKFLOW.as_posix()} "
                        f"uses the setup action at {tags}")
    print(f"\n== the sample's CI uses the setup action at {tags[0]}", flush=True)


def configure(sample, preset, environment, *settings):
    run(["cmake", "--preset", preset, *settings], environment, sample)


def rehearse(presets):
    game = tomllib.loads((GAME_SOURCE / "engine.toml").read_text(encoding="utf-8"))["game"]["name"]
    repository = make_engine_repository()
    forget_fetched_engine(repository)
    sample = empty_rehearsal_dir("sample")
    make_game_repo(GAME_SOURCE, sample)
    check_ci_tag(sample)

    environments = {}
    for preset in presets:
        environments[preset] = {name: value for name, value in preset_environment(preset).items()
                                if name not in ENGINE_VARIABLES}
        configure(sample, preset, environments[preset],
                  f"-DCOGS_ENGINE_REPOSITORY={repository.as_posix()}",
                  f"-DCOGS_CACHE_DIR={cache_dir().as_posix()}")
        check_link(sample, FETCHED_ENGINES, "with a fetched engine")
        run(["cmake", "--build", "--preset", preset], environments[preset], sample)
        checks = ["typecheck", "lint", "rules"] + ([] if is_web(preset) else ["smoke"])
        build_dir = sample / "build" / preset
        check_tests(build_dir, environments[preset], {f"{game}_{check}" for check in checks})
        check_bundles(sample, build_dir, game, [sample.parent, cache_dir()])
        if not preset.endswith("-debug"):
            check_staged_game(preset, environments[preset], game, build_dir,
                              [sample.parent, REPO_ROOT, cache_dir()])
    check_files(sample)

    configure(sample, presets[0], environments[presets[0]],
              f"-DCOGS_ENGINE_DIR={REPO_ROOT.as_posix()}")
    check_link(sample, REPO_ROOT, "with COGS_ENGINE_DIR")
    print(f"\nsample rehearsal: ok ({', '.join(presets)})", flush=True)


def default_presets():
    native_prefix = NATIVE_PRESET_PREFIXES.get(platform.system())
    return ([f"{native_prefix}-debug"] if native_prefix else []) + ["web-debug"]


def main():
    parser = argparse.ArgumentParser(description="Build a game that fetches the engine.")
    parser.add_argument("--preset", action="append", help="a preset to build, instead of the "
                        "native debug one and web-debug; may be given more than once")
    arguments = parser.parse_args()
    try:
        rehearse(arguments.preset or default_presets())
    except (ToolError, OSError, subprocess.SubprocessError) as error:
        print(f"sample rehearsal: FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
