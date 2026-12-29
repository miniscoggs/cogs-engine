#!/usr/bin/env python3
"""Print a release's notes as markdown: its section of CHANGELOG.md, then the toolchain list.

    python tools/release_notes.py [v0.0.1]       by default the version in toolchains.json
    python tools/release_notes.py --print-tag    print the release's tag instead

The section is expected to end with its Toolchains heading, which the table goes under. Links to
files of the repository are made to lead to them at the tag.
"""

import argparse
import json
import re
import sys

from build_paths import REPO_ROOT
from check_toolchains import DOCUMENT, TOOLCHAINS, flatten
from toolchain_env import ToolError

CHANGELOG = REPO_ROOT / "CHANGELOG.md"
REPOSITORY_URL = "https://github.com/miniscoggs/cogs-engine"
# a row of the document's table: | tool | `key.in.the.file` |
TOOL_NAME_PATTERN = re.compile(r"^\| ([^|]+) \| `([a-z_.-]+)` \|", re.MULTILINE)


def changelog_section(version):
    text = CHANGELOG.read_text(encoding="utf-8")
    found = re.search(rf"^## {re.escape(version)}\n(.*?)(?=^## |\Z)", text,
                      re.MULTILINE | re.DOTALL)
    if found is None:
        raise ToolError(f"{CHANGELOG.name} has no section '## {version}'")
    return found.group(1).strip()


def toolchain_table(versions):
    document = (REPO_ROOT / DOCUMENT).read_text(encoding="utf-8")
    names = {key: name for name, key in TOOL_NAME_PATTERN.findall(document)}
    rows = [f"| {names[key]} | {value} |" for key, value in versions.items() if key != "engine"]
    return "\n".join(["| Tool | Version |", "| --- | --- |", *rows])


def read_versions():
    return flatten(json.loads((REPO_ROOT / TOOLCHAINS).read_text(encoding="utf-8")))


def release_notes(tag):
    versions = read_versions()
    tag = tag or f"v{versions['engine']}"
    if tag != f"v{versions['engine']}":
        raise ToolError(f"{TOOLCHAINS} is for v{versions['engine']}, not {tag}")
    section = changelog_section(versions["engine"])
    section = section.replace("](./", f"]({REPOSITORY_URL}/blob/{tag}/")
    return f"{section}\n\n{toolchain_table(versions)}"


def main():
    parser = argparse.ArgumentParser(description="Print a release's notes as markdown.")
    parser.add_argument("tag", nargs="?", help="the release's tag, eg v0.0.1")
    parser.add_argument("--print-tag", action="store_true", help="print the tag, not the notes")
    arguments = parser.parse_args()
    try:
        notes = release_notes(arguments.tag)
        print(f"v{read_versions()['engine']}" if arguments.print_tag else notes)
    except ToolError as error:
        print(f"release_notes: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
