#!/usr/bin/env python3
"""Print a markdown table of the built playground's and demo's sizes for one or more presets.

    python tools/report_sizes.py --preset windows-msvc-release [--preset web-release ...]

Native presets report the executable; web presets report the .js, .wasm and .data files and
their total, which is what a browser downloads. A scripted app also gets its script bundle, which on
web is already inside the .data file. CI appends the table to $GITHUB_STEP_SUMMARY.
"""

import argparse
import sys

from toolchain_env import ToolError
from verify import IS_WINDOWS, REPO_ROOT, is_web

WEB_EXTENSIONS = (".js", ".wasm", ".data")
APPS = ("playground", "demo")  # each under apps/<name>/, its executable named after it
SCRIPTED_APPS = ("demo",)  # those with a script bundle, scripts/<name>/<name>.lua


def preset_files(preset, app):
    app_dir = REPO_ROOT / "build" / preset / "apps" / app
    if is_web(preset):
        return [app_dir / f"{app}{extension}" for extension in WEB_EXTENSIONS]
    return [app_dir / (f"{app}.exe" if IS_WINDOWS else app)]


def bundle_file(preset, app):
    return REPO_ROOT / "build" / preset / "scripts" / app / f"{app}.lua"


def size_rows(preset, app):
    """Returns (file name, bytes) rows for an app in preset, with a total row for web."""
    files = preset_files(preset, app)
    bundles = [bundle_file(preset, app)] if app in SCRIPTED_APPS else []
    missing = [str(path) for path in files + bundles if not path.is_file()]
    if missing:
        raise ToolError(f"{preset} is not built: missing {', '.join(missing)}")
    rows = [(path.name, path.stat().st_size) for path in files]
    if is_web(preset):
        rows.append((f"**{app} total**", sum(size for _, size in rows)))
    return rows + [(f"{path.name} (script bundle)", path.stat().st_size) for path in bundles]


def format_table(presets):
    lines = ["| Preset | File | Bytes | MiB |", "| --- | --- | ---: | ---: |"]
    for preset in presets:
        for app in APPS:
            for name, size in size_rows(preset, app):
                lines.append(f"| {preset} | {name} | {size:,} | {size / (1024 * 1024):.2f} |")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description="Print the built apps' sizes as markdown.")
    parser.add_argument("--preset", action="append", required=True, help="a built preset")
    arguments = parser.parse_args()
    try:
        table = format_table(arguments.preset)
    except ToolError as error:
        print(f"report_sizes: FAILED: {error}", file=sys.stderr)
        return 1
    print("### App sizes\n")
    print(table)
    return 0


if __name__ == "__main__":
    sys.exit(main())
