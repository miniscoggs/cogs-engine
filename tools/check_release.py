#!/usr/bin/env python3
"""Check that everything a release states its version in agrees.

    python tools/check_release.py                 the working tree
    python tools/check_release.py --tag v0.0.1    and that the tag being released matches

The places: COGS_VERSION, packages/engine/package.json, toolchains.json, the newest section of
CHANGELOG.md and, in templates/game, the README's link to the guide and the setup action's tag in the
CI workflow. verify.py's script checks run it without a tag.
"""

import argparse
import json
import re
import sys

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
        TEMPLATE_README: first_match(TEMPLATE_README, r"/blob/v([^/]+)/docs/USING\.md"),
        TEMPLATE_CI: first_match(TEMPLATE_CI, r"/setup-cogs@v(\S+)"),
    }
    found = [f"{path.relative_to(REPO_ROOT).as_posix()} has {value}, but {VERSION_FILE.name} sets "
             f"{version}" for path, value in stated.items() if value != version]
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
