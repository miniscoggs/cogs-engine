#!/usr/bin/env python3
"""Make the pictures of the starter game that the documents show.

    python tools/doc_pictures.py [--out docs/img] [--only NAME]

Makes a new game as make_game_repo.py --new does, in doc_pictures under COGS_REHEARSAL_DIR (by default
`cogs` in the system's temporary folder), as a game inside this checkout does not build. Builds it for
web-debug with this checkout as its engine and plays its page in the browser web_smoke.py finds. Each entry of
PICTURES is the starter with some edits, and becomes <out>/<name>.png, 640 pixels wide. The pictures are
the same on every run. It builds a whole engine, which takes minutes, so verify.py does not run it;
check_docs.py checks that the pictures a document shows exist.
"""

import argparse
import math
import subprocess
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
sys.path[:0] = [str(TOOLS / "tests"), str(TOOLS / "assets")]
from build_paths import REPO_ROOT, cache_dir, empty_rehearsal_dir  # noqa: E402
from game_checks import run  # noqa: E402
from gen_test_assets import Image, encode_png, supersampled  # noqa: E402
from make_game_repo import make_game_repo, new_game_files  # noqa: E402
from toolchain_env import ToolError  # noqa: E402
from verify import preset_environment  # noqa: E402
from web_smoke import picture_game, png_rows  # noqa: E402

GAME = "my_game"
PRESET = "web-debug"
FRAMES = 120  # long past the assets' loading
PLAYED_SIZE = (1280, 720)
SCALE = 2  # the played size over the saved one

STAR_SIZE = 128
STAR_COLOUR = (120, 190, 255)  # light blue
STAR_POINTS = 5
STAR_INNER = 0.45  # of the outer radius

PLAY = "src/view/play.ts"


def inside_star(x, y):
    """Whether a pixel position is in a star with one point straight up."""
    half = STAR_SIZE / 2
    sector = 2 * math.pi / STAR_POINTS
    # the angle from the nearest point's direction, as the star is the same on both its sides
    angle = math.atan2(x - half, half - y) % sector
    angle = min(angle, sector - angle)
    along, across = (math.hypot(x - half, y - half) / (half - 2) * part
                     for part in (math.cos(angle), math.sin(angle)))
    # the edge runs from the point at (1, 0) to the inner corner
    corner_along, corner_across = (STAR_INNER * math.cos(sector / 2), STAR_INNER * math.sin(sector / 2))
    return (1 - along) * corner_across >= across * (1 - corner_along)


def star():
    return encode_png(supersampled(STAR_SIZE, STAR_SIZE, inside_star, lambda x, y: STAR_COLOUR))


# the edits docs/GETTING-STARTED.md makes, one after the other
TEXT_EDIT = (PLAY, "`Taps: ${taps}`", "`Cogs polished: ${taps}`")
SPRITE_EDIT = (PLAY, '"sprites/cog"; // assets/sprites/cog.png', '"sprites/star"; // assets/sprites/star.png')

# by name: the edits to the starter (file, old text, new text), and the files to add to it, each with
# the function that makes its contents
PICTURES = {
    "starter": ([], {}),
    "starter-text": ([TEXT_EDIT], {}),
    "starter-sprite": ([TEXT_EDIT, SPRITE_EDIT],
                       {"assets/sprites/star.png": star}),
}


def edited_files(files, edits, added):
    """The files of a game, as new_game_files returns them, with edits and files to add applied."""
    files = dict(files)
    for name, old, new in edits:
        contents = files[Path(name)]
        if contents.count(old.encode()) != 1:
            raise ToolError(f"the starter's {name} does not have {old!r} exactly once")
        files[Path(name)] = contents.replace(old.encode(), new.encode())
    return files | {Path(name): make() for name, make in added.items()}


def change_game(game_dir, current, wanted):
    """Makes game_dir, which has the current files, have the wanted ones."""
    for path in current.keys() - wanted.keys():
        (game_dir / path).unlink()
    for path, contents in wanted.items():
        if current.get(path) != contents:
            (game_dir / path).write_bytes(contents)


def scaled_down(png):
    """The picture at 1/SCALE of its size, each pixel the mean of those it stands for."""
    width, height, pixel_bytes, rows = png_rows(png)
    if (width, height) != PLAYED_SIZE:
        raise ToolError(f"the page's canvas is {width} by {height}, not {PLAYED_SIZE}")
    rows = list(rows)
    image = Image(width // SCALE, height // SCALE)
    for y in range(image.height):
        block_rows = rows[y * SCALE:(y + 1) * SCALE]
        for x in range(image.width):
            starts = [column * pixel_bytes for column in range(x * SCALE, (x + 1) * SCALE)]
            colour = [round(sum(row[start + channel] for row in block_rows for start in starts) / SCALE ** 2)
                      for channel in range(3)]
            image.set(x, y, (*colour, 255))
    return encode_png(image)


def make_pictures(names, out_dir):
    environment = preset_environment(PRESET)
    starter = new_game_files(GAME)
    versions = {name: edited_files(starter, *PICTURES[name]) for name in names}
    game_dir = empty_rehearsal_dir("doc_pictures")
    make_game_repo(starter, game_dir)
    run(["cmake", "--preset", PRESET, f"-DCOGS_ENGINE_DIR={REPO_ROOT.as_posix()}",
         f"-DCOGS_CACHE_DIR={cache_dir().as_posix()}"], environment, game_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    current = starter
    for name, files in versions.items():
        change_game(game_dir, current, files)
        current = files
        run(["cmake", "--build", "--preset", PRESET], environment, game_dir)
        played = picture_game(game_dir / "build" / PRESET / f"{GAME}.html", {name: ""}, FRAMES,
                              PLAYED_SIZE)
        if played is None:
            raise ToolError("no browser found, see tools/tests/web_smoke.py")
        picture = out_dir / f"{name}.png"
        picture.write_bytes(scaled_down(played[0].read_bytes()))
        print(f"\n== wrote {picture}", flush=True)


def main():
    parser = argparse.ArgumentParser(description="Make the pictures the documents show.")
    parser.add_argument("--out", type=Path, default=REPO_ROOT / "docs" / "img",
                        help="the folder to write to, docs/img by default")
    parser.add_argument("--only", choices=PICTURES, metavar="NAME",
                        help=f"one picture: {', '.join(PICTURES)}")
    arguments = parser.parse_args()
    try:
        make_pictures([arguments.only] if arguments.only else list(PICTURES), arguments.out.resolve())
    except (ToolError, OSError, subprocess.SubprocessError) as error:
        print(f"doc pictures: FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
