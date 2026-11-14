#!/usr/bin/env python3
"""Print a markdown table of the built playground's size for one or more presets.

    python tools/report_sizes.py --preset windows-msvc-release [--preset web-release ...]

Native presets report the executable; web presets report the .js, .wasm and .data files and
their total, which is what a browser downloads. CI appends the table to $GITHUB_STEP_SUMMARY.
"""

import argparse
import sys

from toolchain_env import ToolError
from verify import REPO_ROOT, is_web, playground_binary

WEB_EXTENSIONS = (".js", ".wasm", ".data")


def preset_files(preset):
    if is_web(preset):
        playground_dir = REPO_ROOT / "build" / preset / "apps" / "playground"
        return [playground_dir / f"playground{extension}" for extension in WEB_EXTENSIONS]
    return [playground_binary(preset)]


def size_rows(preset):
    """Returns (file name, bytes) rows for preset, with a total row for web."""
    files = preset_files(preset)
    missing = [str(path) for path in files if not path.is_file()]
    if missing:
        raise ToolError(f"{preset} is not built: missing {', '.join(missing)}")
    rows = [(path.name, path.stat().st_size) for path in files]
    if is_web(preset):
        rows.append(("**total**", sum(size for _, size in rows)))
    return rows


def format_table(presets):
    lines = ["| Preset | File | Bytes | MiB |", "| --- | --- | ---: | ---: |"]
    for preset in presets:
        for name, size in size_rows(preset):
            lines.append(f"| {preset} | {name} | {size:,} | {size / (1024 * 1024):.2f} |")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description="Print the built playground's size as markdown.")
    parser.add_argument("--preset", action="append", required=True, help="a built preset")
    arguments = parser.parse_args()
    try:
        table = format_table(arguments.preset)
    except ToolError as error:
        print(f"report_sizes: FAILED: {error}", file=sys.stderr)
        return 1
    print("### Playground size\n")
    print(table)
    return 0


if __name__ == "__main__":
    sys.exit(main())
