#!/usr/bin/env python3
"""Takes pictures of an app's screens at a phone's size and a desktop's, for a person to look at.

    python tools/tests/ui_shots.py [--preset windows-msvc-debug] [--debug] [--only TEXT]

With --debug it takes DEBUG_SHOTS instead, the debug windows, at a desktop's size only. Those are
for a debug preset, are only ever looked at and are never compared with a baseline.

Each shot plays an input script on the software adapter and writes its last frame as
build/shots/<name>-<size>.png, with the script and the app's output beside it. Fails when a run
exits with an error, reports a script or GPU error, or writes no picture. The preset must already
be built. tools/verify.py does not run this, as nothing here judges the pictures.
"""

import argparse
import platform
import shutil
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import NamedTuple

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from smoke import run_app, run_summary  # noqa: E402
from toolchain_env import IS_WINDOWS, ToolError  # noqa: E402
from verify import NATIVE_PRESET_PREFIXES, REPO_ROOT, check_png  # noqa: E402

SHOTS_DIR = REPO_ROOT / "build" / "shots"
FRAMES = 70  # most scripts act by frame 40, which leaves tweens time to finish
WORKERS = 4  # the software adapter keeps several cores busy for each run


class Size(NamedTuple):
    """A window, in dp and dp insets from the left, top, right and bottom."""

    width: int
    height: int
    display_scale: int
    safe_area: tuple[int, int, int, int]


class Shot(NamedTuple):
    """A picture of an app after a script, in which {play} is where POINTS says that is."""

    app: str
    script: str
    name: str
    frames: int = FRAMES


SIZES = {
    "phone": Size(390, 844, 3, (0, 47, 0, 34)),  # a notch above, a home bar below
    "desktop": Size(1600, 900, 1, (0, 0, 0, 0)),
}
APP_DIRS = {"ui_gallery": "tests/ui_gallery", "demo": "apps/demo",
            "debug_tools_app": "tests/debug_tools"}
# what the scripts point at, in dp, by app and size
POINTS = {
    "demo": {"phone": {}, "desktop": {}},  # driven by keys, which need no positions
    "debug_tools_app": {"desktop": {}},  # by console commands
    "ui_gallery": {
        "phone": {"play": (64, 213), "open_dialog": (78, 668), "controls": (195, 668),
                  "effects": (200, 270), "thumb": (166, 467), "drag_to": (300, 467),
                  "blank": (195, 795)},
        "desktop": {"play": (370, 166), "open_dialog": (860, 304), "controls": (975, 304),
                    "effects": (560, 218), "thumb": (520, 407), "drag_to": (670, 407),
                    "blank": (200, 700)},
    },
}
# Cog Catcher by keys, up to each of its screens: a confirm leaves the splash for the menu
DEMO_MENU = "10 confirm"
DEMO_SETTINGS = DEMO_MENU + "\n30 key Down\n34 key Return"
DEMO_SCALED = DEMO_SETTINGS + "\n46 key Down\n50 key Right\n54 key Right"  # UI scale to 150%
# past volume, UI scale and fullscreen, to the button
DEMO_CONTROLS = DEMO_SETTINGS + "\n46 key Down\n50 key Down\n54 key Down\n58 key Return"
DEMO_CAPTURE = DEMO_CONTROLS + "\n76 key Return"
DEMO_PLAY = DEMO_MENU + "\n30 key Return"
DEMO_PAUSE = DEMO_PLAY + "\n90 pause"
SHOTS = [
    Shot("demo", "", "demo-splash", 30),  # before it moves on by itself
    Shot("demo", DEMO_MENU, "demo-menu"),
    Shot("demo", DEMO_SETTINGS, "demo-settings"),
    Shot("demo", DEMO_SCALED, "demo-settings-150"),
    Shot("demo", DEMO_CONTROLS, "demo-controls", 90),
    Shot("demo", DEMO_SCALED + "\n62 key Down\n66 key Down\n70 key Return", "demo-controls-150",
         110),
    Shot("demo", DEMO_CAPTURE + "\n84 key Q", "demo-controls-custom", 110),
    Shot("demo", DEMO_CONTROLS + "\n76 key Right\n80 key Return", "demo-capture-pad", 110),
    Shot("demo", DEMO_CAPTURE, "demo-capture", 110),
    Shot("demo", DEMO_PLAY, "demo-gameplay", 200),
    Shot("demo", DEMO_PAUSE, "demo-pause", 130),
    Shot("demo", DEMO_PAUSE + "\n110 key Down\n114 key Return", "demo-pause-settings", 150),
    Shot("demo", DEMO_PAUSE + "\n110 key Down\n114 key Return\n134 key Down\n138 key Down"
         "\n142 key Down\n146 key Return", "demo-pause-controls", 180),
    # long enough with no more input for three cogs to get past
    Shot("demo", DEMO_PLAY, "demo-game-over", 1500),
    Shot("ui_gallery", "", "gallery"),
    Shot("ui_gallery", "20 pointer move {play}", "gallery-hover"),
    Shot("ui_gallery", "20 pointer down {play}", "gallery-pressed"),
    Shot("ui_gallery", "20 key Down", "gallery-focus"),
    Shot("ui_gallery", "20 pointer {open_dialog}", "gallery-dialog"),
    Shot("ui_gallery", "20 pointer {open_dialog}\n40 key Down", "gallery-dialog-focus"),
    Shot("ui_gallery", "10 pointer {controls}", "controls"),
    Shot("ui_gallery", "10 pointer {controls}\n20 pointer move {effects}", "controls-hover"),
    Shot("ui_gallery", "10 pointer {controls}\n20 pointer down {effects}", "controls-pressed"),
    Shot("ui_gallery", "10 pointer {controls}\n20 pointer {effects}", "controls-toggled"),
    Shot("ui_gallery", "10 pointer {controls}\n20 key Down\n24 key Down", "controls-toggle-focus"),
    Shot("ui_gallery", "10 pointer {controls}\n20 key Down\n24 key Down\n28 key Down\n32 key Down"
         "\n36 key Right", "controls-slider-focus"),
    Shot("ui_gallery", "10 pointer {controls}\n20 pointer down {thumb}\n30 pointer move {drag_to}",
         "controls-drag"),
    Shot("ui_gallery", "10 pointer {controls}\n20 pad dpad_down", "controls-controller"),
    Shot("ui_gallery", "10 pointer {controls}\n20 touch down {blank}\n22 touch up {blank}",
         "controls-touch"),
]
# the console, after a command has printed, with the displays Tab offers for the next one
DEMO_TYPE = ("\n100 keydown `\n100 text `\n100 keyup `\n105 text help\n108 key Return"
             "\n112 text sh\n116 key Tab\n120 key Tab")
DEBUG_SHOTS = [
    Shot("debug_tools_app", "5 command show widgets", "debug-widgets"),
    Shot("demo", DEMO_PLAY + DEMO_TYPE, "debug-console", 160),
    Shot("demo", DEMO_PLAY + "\n100 command show perf", "debug-perf", 200),
    # a few moves and long enough for cogs to be caught or missed, so both have something to show
    Shot("demo", DEMO_PLAY + "\n60 key Left\n80 key Right\n100 key Right\n280 command show state",
         "debug-state", 300),
    Shot("demo", DEMO_PLAY + "\n60 key Left\n80 key Right\n100 key Right\n280 command show log",
         "debug-log", 300),
    Shot("debug_tools_app", "5 command pause\n6 command timescale 0.5\n8 command step 3\n20 command show perf",
         "debug-paused"),
    # the checkbox of the view tree's window, then a cog
    Shot("demo", DEMO_PLAY + "\n100 command show view\n110 pointer 118 137\n130 pointer 800 760",
         "debug-view", 200),
    Shot("demo", DEMO_PLAY + "\n100 command show assets", "debug-assets", 200),
    Shot("demo", DEMO_PLAY + "\n60 command spawn 1\n80 command spawn 3\n100 command show cogs",
         "debug-cogs", 160),
    Shot("demo", DEMO_PLAY + "\n60 key Left\n80 key Right\n240 command rewind 2"
         "\n245 command show timeline", "debug-timeline", 280),
]
DEBUG_SIZES = ["desktop"]


def in_pixels(lengths, size, separator):
    return separator.join(str(length * size.display_scale) for length in lengths)


def take(preset, shot, size_name):
    """Runs one shot at one size; returns the picture's path."""
    size = SIZES[size_name]
    label = f"{shot.name}-{size_name}"
    points = {name: in_pixels(point, size, " ")
              for name, point in POINTS[shot.app][size_name].items()}
    storage = SHOTS_DIR / "storage" / label
    shutil.rmtree(storage, ignore_errors=True)  # settings an earlier run saved
    script = SHOTS_DIR / f"{label}.sim"
    script.write_text(shot.script.format(**points) + "\n", encoding="utf-8")
    capture = SHOTS_DIR / f"{label}.png"
    executable = REPO_ROOT / "build" / preset / APP_DIRS[shot.app] / shot.app
    command = [f"{executable}.exe" if IS_WINDOWS else str(executable), "--frames", str(shot.frames),
               "--exit", "--software", "--size", in_pixels((size.width, size.height), size, "x"),
               "--display-scale", str(size.display_scale), "--safe-area",
               in_pixels(size.safe_area, size, ","), "--simulate", str(script), "--storage",
               str(storage), "--capture", str(capture)]
    output = run_app(label, command, capture, SHOTS_DIR / f"{label}.log")
    summary = run_summary(label, output)
    for key in ("script_errors", "gpu_errors"):
        if summary.get(key) != 0:
            raise ToolError(f"{label}: {key} is {summary.get(key)}, expected 0")
    check_png(label, capture)
    return capture


def main():
    native_prefix = NATIVE_PRESET_PREFIXES.get(platform.system())
    parser = argparse.ArgumentParser(description="Take pictures of the apps' screens.")
    parser.add_argument("--preset", default=f"{native_prefix}-debug" if native_prefix else None,
                        required=native_prefix is None, help="a built native preset")
    parser.add_argument("--only", default="", metavar="TEXT", help="shots whose name contains TEXT")
    parser.add_argument("--debug", action="store_true", help="the debug windows instead")
    arguments = parser.parse_args()
    sizes = DEBUG_SIZES if arguments.debug else list(SIZES)
    shots = [shot for shot in (DEBUG_SHOTS if arguments.debug else SHOTS)
             if arguments.only in shot.name]
    if not shots:
        print(f"ui_shots: FAILED: no shot's name contains {arguments.only}", file=sys.stderr)
        return 1
    SHOTS_DIR.mkdir(parents=True, exist_ok=True)
    failures = []
    pictures = []
    with ThreadPoolExecutor(WORKERS) as pool:
        runs = [pool.submit(take, arguments.preset, shot, size) for shot in shots for size in sizes]
        for run in runs:
            try:
                pictures.append(run.result())
            except (ToolError, OSError) as error:
                failures.append(str(error))
    print(f"\nui_shots: wrote {len(pictures)} of {len(shots) * len(sizes)} pictures")
    for picture in pictures:
        print(f"  {picture.relative_to(REPO_ROOT).as_posix()}")
    for failure in failures:
        print(f"ui_shots: FAILED: {failure}", file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
