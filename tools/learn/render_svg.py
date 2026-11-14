#!/usr/bin/env python3
"""Rasterise a learning-guide SVG to PNG with headless Microsoft Edge, so its writer can look at it.

    python tools/learn/render_svg.py docs/learn/img/04-frame.svg

Writes build/learn/<name>.png (dark text on white) and build/learn/<name>-dark.png (light text on
a dark page), since diagrams draw in currentColor for both themes. The SVG is inlined into a page
rather than opened directly, so currentColor follows the page's colour. Exits 0 with a warning
when Edge is not installed (set COGS_EDGE to its path if it is somewhere unusual).
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ElementTree
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
OUTPUT_DIR = REPO_ROOT / "build" / "learn"
RENDER_WIDTH = 1600  # twice the outline's 800-unit viewBox, so small text stays legible
EDGE_TIMEOUT_SECONDS = 60
THEMES = {"": ("#ffffff", "#1f2328"), "-dark": ("#0d1117", "#e6edf3")}  # suffix: page, text
EDGE_CANDIDATES = [
    Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"))
    / "Microsoft" / "Edge" / "Application" / "msedge.exe",
    Path(os.environ.get("ProgramFiles", r"C:\Program Files"))
    / "Microsoft" / "Edge" / "Application" / "msedge.exe",
    Path("/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge"),
]
PAGE = """<!doctype html>
<html><head><meta charset="utf-8"><style>
html, body {{ margin: 0; background: {background}; color: {color}; }}
svg {{ display: block; width: 100%; height: auto; }}
</style></head><body>{svg}</body></html>
"""


def find_edge():
    configured = os.environ.get("COGS_EDGE")
    if configured:
        return Path(configured)
    for name in ("msedge", "microsoft-edge"):
        found = shutil.which(name)
        if found:
            return Path(found)
    return next((candidate for candidate in EDGE_CANDIDATES if candidate.is_file()), None)


def view_box_size(svg_path):
    """The viewBox's width and height; raises ValueError for an SVG the guide would reject."""
    try:
        root = ElementTree.parse(svg_path).getroot()
    except ElementTree.ParseError as error:
        raise ValueError(f"{svg_path} is not valid XML: {error}")
    view_box = root.attrib.get("viewBox", "").replace(",", " ").split()
    if len(view_box) != 4:
        raise ValueError(f"{svg_path} has no viewBox")
    return float(view_box[2]), float(view_box[3])


def render(edge, svg_path, page_dir):
    width, height = view_box_size(svg_path)
    render_height = max(1, round(RENDER_WIDTH * height / width))
    # the page inlines the SVG, so its XML declaration and doctype must go
    svg = re.sub(r"<\?xml[^>]*\?>|<!DOCTYPE[^>]*>", "", svg_path.read_text(encoding="utf-8"))
    OUTPUT_DIR.mkdir(parents=True, exist_ok=True)
    outputs = []
    for suffix, (background, color) in THEMES.items():
        page = page_dir / f"page{suffix}.html"
        page.write_text(PAGE.format(background=background, color=color, svg=svg), encoding="utf-8")
        output = OUTPUT_DIR / f"{svg_path.stem}{suffix}.png"
        output.unlink(missing_ok=True)
        command = [str(edge), "--headless", "--disable-gpu", "--hide-scrollbars", "--no-first-run",
                   f"--user-data-dir={page_dir / 'profile'}",  # apart from any open Edge
                   f"--window-size={RENDER_WIDTH},{render_height}", f"--screenshot={output}",
                   page.as_uri()]
        subprocess.run(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       timeout=EDGE_TIMEOUT_SECONDS)
        if not output.is_file():
            raise ValueError(f"Edge wrote no screenshot for {svg_path}")
        outputs.append(output)
    return outputs


def main():
    parser = argparse.ArgumentParser(description="Rasterise an SVG with headless Edge.")
    parser.add_argument("svg", type=Path)
    svg_path = parser.parse_args().svg.resolve()
    if not svg_path.is_file():
        print(f"render_svg: FAILED: {svg_path} does not exist", file=sys.stderr)
        return 1
    edge = find_edge()
    if edge is None:
        print("render_svg: warning: Microsoft Edge not found, nothing rendered (set COGS_EDGE)")
        return 0
    try:
        with tempfile.TemporaryDirectory() as page_dir:
            outputs = render(edge, svg_path, Path(page_dir))
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        print(f"render_svg: FAILED: {error}", file=sys.stderr)
        return 1
    for output in outputs:
        print(f"render_svg: wrote {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
