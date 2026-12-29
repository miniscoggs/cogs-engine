#!/usr/bin/env python3
"""Check that everything a release states its version in agrees.

    python tools/check_release.py                 the working tree
    python tools/check_release.py --tag v0.0.1    and that the tag being released matches

The places: COGS_VERSION, packages/engine/package.json, toolchains.json, the newest section of
CHANGELOG.md and, in templates/game, the README's links to the guides. The version of the cogs tool that
the CI workflow there installs must be cli.json's oldest. verify.py's script checks run it without a tag.
"""

import argparse
import json
import re
import sys

from make_game_repo import oldest_cli
from verify import ENGINE_PACKAGE, REPO_ROOT, VERSION_FILE, VerifyError, engine_version

TOOLCHAINS = REPO_ROOT / "toolchains.json"
CHANGELOG = REPO_ROOT / "CHANGELOG.md"
TEMPLATE_README = REPO_ROOT / "templates" / "game" / "README.md"
TEMPLATE_CI = REPO_ROOT / "templates" / "game" / ".github" / "workflows" / "ci.yml"


def first_match(path, pattern):
    found = re.search(pattern, path.read_text(encoding="utf-8"), re.MULTILINE)
    return found and found.group(1)


def problems(tag):
    """One line for each place that does not state COGS_VERSION."""
    version = engine_version()
    stated = {
        ENGINE_PACKAGE: json.loads(ENGINE_PACKAGE.read_text(encoding="utf-8"))["version"],
        TOOLCHAINS: json.loads(TOOLCHAINS.read_text(encoding="utf-8"))["engine"],
        CHANGELOG: first_match(CHANGELOG, r"^## (\S+)"),  # the newest comes first
        # every version the links name, so that one left behind shows
        TEMPLATE_README: ", ".join(sorted(set(re.findall(
            r"/blob/v([^/]+)/docs/", TEMPLATE_README.read_text(encoding="utf-8"))))),
    }
    found = [f"{path.relative_to(REPO_ROOT).as_posix()} has {value}, but {VERSION_FILE.name} sets "
             f"{version}" for path, value in stated.items() if value != version]
    installed = first_match(TEMPLATE_CI, r'COGS_CLI_VERSION: "([^"]+)"')
    if installed != oldest_cli():
        found.append(f"{TEMPLATE_CI.relative_to(REPO_ROOT).as_posix()} installs cogs {installed}, but "
                     f"cli.json's oldest is {oldest_cli()}")
    if tag is not None and tag != f"v{version}":
        found.append(f"the tag is {tag}, but {VERSION_FILE.name} sets {version}, so it must be "
                     f"v{version}")
    return found


def main():
    parser = argparse.ArgumentParser(description="Check the stated release versions agree.")
    parser.add_argument("--tag", help="the tag being released, eg v0.0.1")
    arguments = parser.parse_args()
    try:
        found = problems(arguments.tag)
    except VerifyError as error:
        found = [str(error)]
    for line in found:
        print(f"check_release: {line}", file=sys.stderr)
    if not found:
        print("check_release: ok")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
