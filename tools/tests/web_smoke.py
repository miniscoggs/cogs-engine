#!/usr/bin/env python3
"""Play the Cog Catcher demo in a headless browser and check what it did.

    python tools/tests/web_smoke.py [--preset web-debug]

Serves build/<preset>/apps/demo/ and the input script on a local port and opens the demo's page
with launch arguments in its query (see engine/game/web/shell.html and
engine/dev/web/page_pre.js, which only a build with the developer tools has), four times in one browser profile and
then twice in another. The
first visit plays tests/fixtures/demo_flow_keyboard.sim, raises the UI scale and then plays games;
the second carries on from there with --resume; the third reloads the page and must find that scale
and the best score again, from IndexedDB; the fourth plays tests/fixtures/reports/cog_catcher.json,
which must end in the state it holds. The fifth, the debug visit, pauses a game and runs console
commands, one of which sets the score and one saves a report; the sixth carries it on with --resume,
which must be at the same tick and, once the game is lost, end on at least that score. The seventh opens
the page of tests/debug_tools' app that needs --debug with ?debug, which must turn its debug on.
Each run's output is what the page posts back. Before them web_probe.html says which browser it is and
whether it gives a WebGPU device, without which nothing is played. A frame near the end of the first visit, which
web_picture.js reads from the page's canvas, is saved as build/<preset>/web_smoke.png and must not be
blank. The server and the browser are always stopped, on failure too.

The browser is the one COGS_BROWSER names (a path or a command), else the first found of Edge, Chrome,
Chromium and the Chromium that Playwright installed. Exit 0 means it passed; exit 2 means no browser,
which tools/verify.py --full reports and skips.
"""

import argparse
import contextlib
import functools
import http.server
import json
import os
import platform
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from toolchain_env import ToolError  # noqa: E402
from verify import (  # noqa: E402
    DEBUG_FLAG_APP,
    DEBUG_FLAG_FRAMES,
    DEBUG_FLAG_SCRIPT,
    DEMO_APP,
    REPO_ROOT,
    app_dir,
)

FRAMES = 3000  # long enough for about ten games, so that one of them scores
RELOAD_FRAMES = 60
REPLAY_FRAMES = 480  # three times what the report plays, for a fast display
REPORT = REPO_ROOT / "tests" / "fixtures" / "reports" / "cog_catcher.json"
FLOW = REPO_ROOT / "tests" / "fixtures" / "demo_flow_keyboard.sim"
# after the flow, which ends on the menu: into the settings, to the UI scale from wherever the
# focus was left, up a step, back, and play
CHANGE_AND_PLAY = ["300 key Down", "304 key Return", "320 key Up", "324 key Up", "328 key Up",
                   "332 key Down", "336 key Right", "350 key Escape", "370 key Up", "374 key Return"]
CONFIRM_FRAMES = [*range(480, FRAMES - 60, 60), FRAMES - 4]  # starts a new game after each one
SCALE = 1.25
SAVED_PATTERN = re.compile(r"cog catcher: best score (\d+), ui scale ([\d.]+)")
SCORE_PATTERN = re.compile(r"cog catcher: game over, score (\d+)")
RESUMED_PATTERN = re.compile(r"cogs-dev: resumed at tick (\d+)")
DEBUG_FRAMES = 160  # past the debug script's last line
DEBUG_SCORE = 500  # far more than a game scores, so ending on it shows it was carried over
# the game has only just started 20 frames after Return, so it is paused well after that
DEBUG_PLAY = ["20 confirm", "40 key Return", "100 command pause", "102 command show perf",
              "104 command spawn 1", f"106 command score {DEBUG_SCORE}", "108 command report"]
DEBUG_LOSE = ["30 command lives 1"]  # the next cog missed ends the game
LOSE_FRAMES = 1500  # long enough for one to get past, also on a fast display
DEBUG_LINES = [r"cogs-debug: > perf shown", r"cogs-debug: > spawned a cog in lane 1, \d+ in play",
               rf"cogs-debug: > score is now {DEBUG_SCORE}", r"cogs-debug: report saved reports/"]
STORE_SECONDS = 1  # for the browser to store what the program wrote as it quit
TIMEOUT_SECONDS = 300
PICTURE_SECONDS = 30  # for a picture to arrive once the program has quit
STOP_SECONDS = 5  # for the browser to close by itself before it is killed
SKIPPED = 2
PICTURE_FRAME = FRAMES - 60  # in play, and early enough to be read before the program quits
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
PICTURE_SCRIPT = Path(__file__).resolve().parent / "web_picture.js"
PROBE_PAGE = Path(__file__).resolve().parent / "web_probe.html"
BROWSER_LOG = "browser.log"  # in the profile's folder
LOG_TAIL_LINES = 60
BLANK_BYTE_VALUES = 16  # one flat colour has a few in its rows, the demo has over 100
IS_WINDOWS = platform.system() == "Windows"
BROWSER_COMMANDS = ["msedge", "microsoft-edge", "microsoft-edge-stable", "chrome", "google-chrome",
                    "google-chrome-stable", "chromium", "chromium-browser"]
WINDOWS_BROWSERS = [r"Microsoft\Edge\Application\msedge.exe", r"Google\Chrome\Application\chrome.exe",
                    r"Chromium\Application\chrome.exe"]
WINDOWS_ROOTS = ["ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA"]  # environment variables
MACOS_BROWSERS = ["Microsoft Edge", "Google Chrome", "Chromium"]
# in a folder of Playwright's, on Linux, macOS and Windows
PLAYWRIGHT_PATTERNS = ["chromium-*/chrome-linux*/chrome", "chromium-*/chrome-mac*/*.app/Contents/MacOS/*",
                       "chromium-*/chrome-win*/chrome.exe"]
ARGUMENTS = ["--headless=new", "--disable-gpu-sandbox", "--enable-unsafe-webgpu",
             "--enable-features=Vulkan", "--no-first-run", "--no-default-browser-check",
             "--hide-scrollbars", "--mute-audio", "--window-size=1280,720"]
SOFTWARE_ARGUMENTS = ["--use-angle=swiftshader"]
# on Linux the browser must draw through SwiftShader's Vulkan too, or no buffer can be mapped. ANGLE
# stays on SwiftShader: its own Vulkan needs a window system, without which there is no adapter
LINUX_SOFTWARE_ARGUMENTS = [*SOFTWARE_ARGUMENTS, "--use-vulkan=swiftshader"]


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".wasm": "application/wasm", ".sim": "text/plain"}
    result = None  # the page's output, posted to /result when the program quits
    posted = None  # set once it has been
    picture = None  # a frame as a PNG, posted to /picture
    pictured = None  # set once it has been

    def do_POST(self):
        length = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(length)
        if self.path == "/picture":
            type(self).picture = body
            type(self).pictured.set()
        else:
            type(self).result = body.decode("utf-8", errors="replace")
        self.send_response(204)
        self.end_headers()
        if self.path == "/result":
            type(self).posted.set()

    def log_message(self, *_):
        pass


def playwright_folders():
    named = os.environ.get("PLAYWRIGHT_BROWSERS_PATH")
    return [Path(folder) for folder in (
        named, "/opt/pw-browsers", Path.home() / ".cache" / "ms-playwright",
        Path.home() / "Library" / "Caches" / "ms-playwright",
        Path(os.environ.get("LOCALAPPDATA", Path.home())) / "ms-playwright") if folder]


def browser_candidates():
    """Every place a browser may be, the preferred first."""
    yield from filter(None, map(shutil.which, BROWSER_COMMANDS))
    for browser in WINDOWS_BROWSERS if IS_WINDOWS else []:
        yield from (Path(os.environ[root]) / browser for root in WINDOWS_ROOTS if root in os.environ)
    for name in MACOS_BROWSERS:
        yield Path(f"/Applications/{name}.app/Contents/MacOS/{name}")
    for folder in playwright_folders():
        for pattern in PLAYWRIGHT_PATTERNS:
            yield from sorted(folder.glob(pattern), reverse=True)


def find_browser():
    """The browser to play in, or None when there is none."""
    named = os.environ.get("COGS_BROWSER")
    if named:
        found = shutil.which(named)
        if found is None:
            raise ToolError(f"COGS_BROWSER is {named}, which is not a program")
        return found
    return next((str(path) for path in browser_candidates() if Path(path).is_file()), None)


def browser_arguments():
    if platform.system() != "Linux":
        return ARGUMENTS + SOFTWARE_ARGUMENTS
    # Chromium does not start as root with its sandbox on
    return ARGUMENTS + LINUX_SOFTWARE_ARGUMENTS + (["--no-sandbox"] if os.geteuid() == 0 else [])


def stop_browser(process):
    """Stops the browser and every process it started."""
    if IS_WINDOWS:
        # taskkill /T takes the child processes with it
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(process.pid)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        process.wait()
        return
    for stop_signal in (signal.SIGTERM, signal.SIGKILL):
        try:
            os.killpg(process.pid, stop_signal)  # its own group, see run_browser
            process.wait(STOP_SECONDS)
        except (ProcessLookupError, subprocess.TimeoutExpired):
            pass


def serve(directory):
    """Serves directory on a free local port from a thread; returns (server, port)."""
    handler = type("PageHandler", (Handler,), {"posted": threading.Event(),
                                              "pictured": threading.Event()})
    server = http.server.ThreadingHTTPServer(
        ("127.0.0.1", 0), functools.partial(handler, directory=str(directory)))
    server.handler = handler
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, server.server_address[1]


def tail(text):
    return "\n".join((text or "nothing").splitlines()[-LOG_TAIL_LINES:])


def browser_log(profile):
    """The end of what the browser printed on its last run with this profile."""
    return "the browser printed:\n" + tail(
        (profile / BROWSER_LOG).read_text(encoding="utf-8", errors="replace"))


def run_browser(browser, url, profile, server, wants_picture):
    """Opens url in the headless browser and waits for the page to post its output, and its picture
    when it was asked for one; returns the output, and always stops the browser."""
    command = [browser, *browser_arguments(), f"--user-data-dir={profile}", url]
    with (profile / BROWSER_LOG).open("wb") as log:
        process = subprocess.Popen(command, stdout=log, stderr=log, start_new_session=not IS_WINDOWS)
    try:
        if not server.handler.posted.wait(TIMEOUT_SECONDS):
            raise ToolError(f"the page had not finished after {TIMEOUT_SECONDS} s and the browser was "
                            f"stopped; its output so far:\n{tail(server.handler.result)}\n"
                            f"{browser_log(profile)}")
        if wants_picture:
            server.handler.pictured.wait(PICTURE_SECONDS)
        time.sleep(STORE_SECONDS)
        return server.handler.result
    finally:
        stop_browser(process)


def open_page(browser, url, profile, server, wants_picture=False):
    """Opens a page that posts its output once, and returns that."""
    server.handler.result = None
    server.handler.picture = None
    server.handler.posted.clear()
    server.handler.pictured.clear()
    print(f"== web smoke: {url}", flush=True)
    return run_browser(browser, url, profile, server, wants_picture)


def visit(browser, page, profile, server, query):
    """Opens a game's page once; returns its output and JSON summary."""
    output = open_page(browser, f"{page}?{urllib.parse.urlencode({**query, 'report': '1'})}", profile,
                       server, "picture" in query)
    lines = [line for line in output.splitlines() if line.startswith('{"app"')]
    if not lines:
        raise ToolError(f"the page printed no JSON summary:\n{tail(output)}")
    summary = json.loads(lines[-1])
    print(f"== web smoke: {json.dumps(summary)}", flush=True)
    return output, summary


def check_device(browser, site, root, profile, server):
    """Prints which browser it is and its WebGPU adapter, and fails when it gives no device."""
    shutil.copy(PROBE_PAGE, root)
    found = open_page(browser, f"{site}/{PROBE_PAGE.name}", profile, server)
    print(f"== web smoke: {found}", flush=True)
    if not json.loads(found)["device"]:
        raise ToolError(f"{browser} gives no WebGPU device: {found}\n"
                        f"it was started with {' '.join(browser_arguments())}\n{browser_log(profile)}")


def saved_values(output):
    """The best score and UI scale the demo had when it started."""
    found = SAVED_PATTERN.search(output)
    if found is None:
        raise ToolError("the web demo did not say what it had saved:\n" + output[-1500:])
    return int(found.group(1)), float(found.group(2))


def check_run(summary, frames):
    failures = []
    if summary.get("frames") != frames:
        failures.append(f"ran {summary.get('frames')} frames, expected {frames}")
    for key in ("script_errors", "gpu_errors", "paused_ticks"):
        if summary.get(key) != 0:
            failures.append(f"{key} is {summary.get(key)}, expected 0")
    if not summary.get("sprites"):
        failures.append("drew no sprites")
    return failures


def check(first, resumed, reload, replay):
    """Each is (output, summary); check_first has judged the first by itself."""
    failures = (check_run(resumed[1], RELOAD_FRAMES) + check_run(reload[1], RELOAD_FRAMES) +
                check_run(replay[1], REPLAY_FRAMES))
    if RESUMED_PATTERN.findall(resumed[0]) != [str(first[1].get("ticks"))] or \
            "gameplay" not in resumed[1].get("scenes", []):
        failures.append(f"resumed at tick {RESUMED_PATTERN.findall(resumed[0])} on scenes "
                        f"{resumed[1].get('scenes')}, expected {first[1].get('ticks')} and gameplay")
    if replay[1].get("replay") != "match":
        failures.append(f"the replayed report ended with {replay[1].get('replay')}, expected match")
    if first[1].get("scenes") not in (["gameplay"], ["gameplay", "gameover"]):
        failures.append(f"ended on scenes {first[1].get('scenes')}, expected gameplay")
    if not first[1].get("ticks"):
        failures.append("ran no ticks")
    if saved_values(first[0]) != (0, 1.0):
        failures.append(f"a new profile started with {saved_values(first[0])}, expected (0, 1.0)")
    best = max((int(score) for score in SCORE_PATTERN.findall(first[0] + resumed[0])),
               default=0)
    if best == 0:
        failures.append("no game scored, so there was no best score to keep")
    if saved_values(reload[0]) != (best, SCALE):
        failures.append(f"after a reload had best score and UI scale {saved_values(reload[0])}, "
                        f"expected {(best, SCALE)}")
    if reload[1].get("screen_width") != first[1].get("screen_width"):
        failures.append(f"after a reload was {reload[1].get('screen_width')} dp wide, not "
                        f"{first[1].get('screen_width')}")
    if failures:
        raise ToolError("web demo: " + "; ".join(failures))


def check_debug(played, resumed):
    """Each is (output, summary)."""
    failures = []
    for label, (_, summary) in (("debug", played), ("debug resume", resumed)):
        failures += [f"{label}: {key} is {summary.get(key)}, expected 0"
                     for key in ("script_errors", "gpu_errors") if summary.get(key) != 0]
    failures += [f"the page log has no line like {line!r}"
                 for line in DEBUG_LINES if not re.search(line, played[0])]
    if "perf" not in played[1].get("panels_drawn", []):
        failures.append(f"drew the windows {played[1].get('panels_drawn')}, expected perf")
    ticks = played[1].get("ticks")
    if not ticks or RESUMED_PATTERN.findall(resumed[0]) != [str(ticks)]:
        failures.append(f"resumed at tick {RESUMED_PATTERN.findall(resumed[0])}, expected {ticks}")
    scores = [int(score) for score in SCORE_PATTERN.findall(resumed[0])]
    if not scores or scores[0] < DEBUG_SCORE:
        failures.append(f"the resumed game ended on {scores}, expected {DEBUG_SCORE} or more")
    if failures:
        raise ToolError("web demo: " + "; ".join(failures))


def check_flag(output, summary):
    failures = [f"{key} is {summary.get(key)}, expected 0"
                for key in ("script_errors", "gpu_errors") if summary.get(key) != 0]
    if summary.get("panels_drawn") != ["console", "perf"]:
        failures.append(f"drew the windows {summary.get('panels_drawn')}, expected console and perf")
    if "fixture: actionPressed" in output:
        failures.append("the debug host's keys reached the game")
    if failures:
        raise ToolError("web ?debug: " + "; ".join(failures))


def add_picture_script(page, canvas_size=None):
    """Puts web_picture.js, for ?picture=N, ahead of the scripts of a copied page, and gives its
    canvas a (width, height) of its own when asked, as the browser's own bars take from the window's."""
    shutil.copy(PICTURE_SCRIPT, page.parent)
    html = page.read_text(encoding="utf-8")
    if "<head>" not in html:
        raise ToolError(f"{page} has no <head> to add {PICTURE_SCRIPT.name} to")
    added = f'<script src="{PICTURE_SCRIPT.name}"></script>'
    if canvas_size:
        added += ("<style>#canvas {{ width: {}px !important; height: {}px !important; }}</style>"
                  .format(*canvas_size))
    page.write_text(html.replace("<head>", f"<head>{added}", 1), encoding="utf-8")


def png_data(png):
    """A PNG's width, height, bytes per pixel and unpacked rows, each after its filter's number."""
    packed = b""
    start = len(PNG_SIGNATURE)
    while start < len(png):
        length, kind = struct.unpack_from(">I4s", png, start)
        content = png[start + 8:start + 8 + length]
        if kind == b"IHDR":
            width, height, depth, colour = struct.unpack_from(">IIBB", content)
        elif kind == b"IDAT":
            packed += content
        start += length + 12  # the length, the kind and the checksum
    if depth != 8 or colour not in (2, 6):
        raise ToolError(f"a PNG has colour type {colour} at {depth} bits, not 8 bit RGB or RGBA")
    return width, height, 3 if colour == 2 else 4, zlib.decompress(packed)


def is_blank(png):
    """Whether a PNG is one flat colour, judged by how few byte values its rows hold."""
    return len(set(png_data(png)[3])) < BLANK_BYTE_VALUES


def unfilter(kind, row, above, pixel_bytes):
    """A PNG row's own bytes, from what its filter left of them and the row above."""
    row = bytearray(row)
    for index, value in enumerate(row if kind else b""):
        left = row[index - pixel_bytes] if index >= pixel_bytes else 0
        up = above[index]
        if kind == 1:
            predicted = left
        elif kind == 2:
            predicted = up
        elif kind == 3:
            predicted = (left + up) // 2
        else:  # Paeth
            corner = above[index - pixel_bytes] if index >= pixel_bytes else 0
            predicted = min((left, up, corner), key=lambda near: abs(left + up - corner - near))
        row[index] = (value + predicted) & 255
    return bytes(row)


def png_rows(png):
    """A PNG's width, height, bytes per pixel and a generator of its rows' own bytes."""
    width, height, pixel_bytes, data = png_data(png)
    stride = width * pixel_bytes

    def rows():
        above = bytes(stride)
        for start in range(0, height * (stride + 1), stride + 1):
            above = unfilter(data[start], data[start + 1:start + 1 + stride], above, pixel_bytes)
            yield above

    return width, height, pixel_bytes, rows()


def drawn_bands(png):
    """Where a PNG differs from the colour of its top left pixel: a (left, top, right, bottom) for
    each run of rows that do, in fractions of its size."""
    width, height, pixel_bytes, rows = png_rows(png)
    background = None
    bands = []
    in_band = False
    for index, row in enumerate(rows):
        background = background or row[:pixel_bytes]
        drawn = [column for column in range(width)
                 if row[column * pixel_bytes:(column + 1) * pixel_bytes] != background]
        if drawn:
            if not in_band:
                bands.append([width, index, 0, 0])
            band = bands[-1]
            band[0], band[2], band[3] = (min(band[0], drawn[0]), max(band[2], drawn[-1] + 1), index + 1)
        in_band = bool(drawn)
    return [(left / width, top / height, right / width, bottom / height)
            for left, top, right, bottom in bands]


def picture_failures(picture, path):
    """Saves the page's picture; returns what is wrong with it."""
    path.unlink(missing_ok=True)  # an earlier run's
    if not picture or not picture.startswith(PNG_SIGNATURE):
        return ["the page posted no picture"]
    path.write_bytes(picture)
    print(f"== web smoke: picture saved to {path}", flush=True)
    return [f"the page's canvas was blank, see {path}"] if is_blank(picture) else []


def check_first(output, summary, frames, picture, path):
    """Judges a visit that was asked for a picture, showing the page's output when it fails."""
    failures = check_run(summary, frames) + picture_failures(picture, path)
    if failures:
        raise ToolError(f"{'; '.join(failures)}\nthe page's output:\n{tail(output)}")


@contextlib.contextmanager
def scratch_folder(prefix):
    build = REPO_ROOT / "build"
    build.mkdir(exist_ok=True)  # not there yet when only the sample rehearsal has run
    folder = Path(tempfile.mkdtemp(prefix=prefix, dir=build))
    try:
        yield folder
    finally:
        shutil.rmtree(folder, ignore_errors=True)


@contextlib.contextmanager
def web_site():
    """Serves a new folder; gives the folder, the server and the site's address."""
    with scratch_folder("web_smoke_") as root:
        server, port = serve(root)
        try:
            yield root, server, f"http://localhost:{port}"
        finally:
            server.shutdown()
            server.server_close()


def copy_page(page, root):
    if not page.is_file():
        raise ToolError(f"{page} is not built")
    for source in page.parent.glob(f"{page.stem}.*"):
        shutil.copy(source, root / source.name)


def picture_game(page, scripts, frames, canvas_size=None):
    """Plays a debug build's page for some frames once with each input script, and saves the frame
    ten before the last beside the page as <script's name>.png. The canvas fills the browser's page
    unless it is given a (width, height). Returns those paths, or None when there is no browser."""
    browser = find_browser()
    if browser is None:
        return None
    paths = []
    with web_site() as (root, server, site), scratch_folder("web_profile_") as profile:
        copy_page(page, root)
        add_picture_script(root / page.name, canvas_size)
        check_device(browser, site, root, profile, server)
        for name, script in scripts.items():
            (root / "input.sim").write_text(script, encoding="utf-8")
            output, summary = visit(
                browser, f"{site}/{page.name}", profile, server,
                {"args": f"--frames {frames} --exit --simulate /input.sim", "sim": "input.sim",
                 "picture": frames - 10})
            paths.append(page.with_name(f"{name}.png"))
            check_first(output, summary, frames, server.handler.picture, paths[-1])
    return paths


def smoke(preset):
    browser = find_browser()
    if browser is None:
        print("web smoke: skipped, no browser found")
        return SKIPPED
    print(f"== web smoke: playing in {browser}", flush=True)
    # the debug profile is its own, as the score it sets would become the other's best
    with web_site() as (root, server, site), scratch_folder("web_profile_") as profile, \
            scratch_folder("web_profile_") as debug_profile:
        for app in (DEMO_APP, DEBUG_FLAG_APP):
            copy_page(app_dir(preset, app) / f"{app}.html", root)
        add_picture_script(root / f"{DEMO_APP}.html")
        lines = CHANGE_AND_PLAY + [f"{frame} confirm" for frame in CONFIRM_FRAMES]
        (root / "web.sim").write_text(FLOW.read_text(encoding="utf-8") + "\n".join(lines) + "\n",
                                      encoding="utf-8")
        shutil.copy(REPORT, root / "report.json")
        shutil.copy(DEBUG_FLAG_SCRIPT, root / "flag.sim")
        for name, script in (("debug.sim", DEBUG_PLAY), ("lose.sim", DEBUG_LOSE)):
            (root / name).write_text("\n".join(script) + "\n", encoding="utf-8")
        check_device(browser, site, root, profile, server)
        demo = f"{site}/{DEMO_APP}.html"  # one site, as storage is kept per origin
        first = visit(browser, demo, profile, server,
                      {"args": f"--frames {FRAMES} --exit --simulate /input.sim", "sim": "web.sim",
                       "picture": PICTURE_FRAME})
        check_first(*first, FRAMES, server.handler.picture,
                    REPO_ROOT / "build" / preset / "web_smoke.png")
        resumed = visit(browser, demo, profile, server,
                        {"args": f"--frames {RELOAD_FRAMES} --exit --resume"})
        reload = visit(browser, demo, profile, server, {"args": f"--frames {RELOAD_FRAMES} --exit"})
        replay = visit(browser, demo, profile, server,
                       {"args": f"--frames {REPLAY_FRAMES} --exit --replay /replay.json",
                        "replay": "report.json"})
        played = visit(browser, demo, debug_profile, server,
                       {"args": f"--frames {DEBUG_FRAMES} --exit --simulate /input.sim",
                        "sim": "debug.sim"})
        lost = visit(browser, demo, debug_profile, server,
                     {"args": f"--frames {LOSE_FRAMES} --exit --resume --simulate /input.sim",
                      "sim": "lose.sim"})
        flagged = visit(browser, f"{site}/{DEBUG_FLAG_APP}.html", debug_profile, server,
                        {"debug": "", "sim": "flag.sim",
                         "args": f"--frames {DEBUG_FLAG_FRAMES} --exit --simulate /input.sim "
                                 "+show perf"})
    check(first, resumed, reload, replay)
    check_debug(played, lost)
    check_flag(*flagged)
    print("== web smoke: ok", flush=True)
    return 0


def main():
    parser = argparse.ArgumentParser(description="Play the demo in a headless browser.")
    parser.add_argument("--preset", default="web-debug", help="a built web debug preset")
    try:
        return smoke(parser.parse_args().preset)
    except ToolError as error:
        print(f"\nweb smoke: FAILED: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
