#!/usr/bin/env python3
"""Configure, build and test Cogs presets, then run the smoke checks.

    python tools/verify.py                 host native debug preset and web-debug
    python tools/verify.py --quick         host native debug preset only
    python tools/verify.py --full          also the release presets, the shader rebuild check,
                                           the generated assets check, that no ImGui is in a
                                           release playground or scripted app and no dev tools in a release
                                           scripted app nor Clay in one without the ui
                                           module, the scripted f1_smoke scene and
                                           demo runs, the demo played in headless Edge
                                           (skipped without Edge) and an actionlint pass
                                           over .github/workflows
    python tools/verify.py --preset NAME   one preset

Every mode first runs `npm ci` when node_modules does not match package-lock.json, then the
script checks: typecheck, ESLint and the lint rules' own tests. Exits non-zero on the first
failure. Works from a plain shell: the MSVC and Emscripten environments are found and imported
by toolchain_env.py.
"""

import argparse
import json
import os
import platform
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

from toolchain_env import IS_WINDOWS, ToolError, emscripten_environment, msvc_environment

REPO_ROOT = Path(__file__).resolve().parent.parent
NATIVE_PRESET_PREFIXES = {"Windows": "windows-msvc", "Darwin": "macos"}
WEB_PRESET_PREFIX = "web"
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
SMOKE_TIMEOUT_SECONDS = 120  # a playground that never quits must fail the gate, not hang it
SOFTWARE_FLAGS = ["--software"] if IS_WINDOWS else []  # only D3D12 has a CPU adapter, WARP
DEVICE_ERRORS_TEXT = "WebGPU errors"  # in the count the playground prints on quit, if not zero
# the playground's exit report; SDL allocates as soon as it starts, so a zero core peak means the
# SDL allocator hook is not counting
CORE_MEMORY_PATTERN = re.compile(r"playground: memory core +\d+ bytes now, +(\d+) peak")
# printed on quit once the playground's texture and font assets have loaded and uploaded
TEXTURE_READY_TEXT = "playground: texture sprites/cog ready"
FONT_READY_TEXT = "playground: font fonts/inter ready"
SOUND_READY_TEXT = "playground: sound audio/click ready"
# the playground's last frame: a background run, one cog run however many layers they use, and
# one text run for the line and its shadow
FRAME_STATS_PATTERN = re.compile(r"playground: last frame (\d+) draw calls, (\d+) sprites")
MAX_PLAYGROUND_DRAW_CALLS = 3
# printed on quit; an --overlay run of a debug build must have drawn the panel
OVERLAY_PATTERN = re.compile(r"playground: overlay drawn (\d+) frames, panel (\d+)x(\d+)")
# what macOS logs before each line, eg `2026-01-02 03:04:05.678 demo[123:4567] `
LOG_HEADER_PATTERN = re.compile(r"^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d+ \S+\[\d+:\d+\] ")
# any Dear ImGui code leaves this in a binary (eg "imgui_impl_sdl3"); release builds must have none
IMGUI_MARKER = b"imgui"
# every cogs_dev log line starts with this, so a binary holding any of its code holds it
DEV_TOOLS_MARKER = b"cogs-dev: "
# an error message of the layout solver's, in any binary with the ui module
CLAY_MARKER = b"Clay attempted to allocate memory in its arena"
SHADER_REBUILD_CHECK = REPO_ROOT / "tools" / "tests" / "check_shader_rebuild.py"
GENERATED_ASSETS_CHECK = REPO_ROOT / "tools" / "assets" / "gen_test_assets.py"
SCRIPTED_APP = "scripted_fixture_app"  # tests/scripted_app, a game executable from a bundle
HOST_ONLY_APP = "host_only_app"  # the same with no debug library but the host
DEMO_APP = "demo"  # apps/demo, Cog Catcher
GALLERY_APP = "ui_gallery"  # tests/ui_gallery, every widget on one screen
GALLERY_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "ui_gallery.sim"
GALLERY_FRAMES = 170  # past the script's last line
GALLERY_WINDOW = "1000x600"  # the script's pointer positions are for it; fits a 1024x768 display
# what the gallery logs as the script presses it: with the pointer, with keys, then with a controller
GALLERY_LOG = ["gallery: play pressed", "gallery: dialog opened", "gallery: dialog closed"] * 3
# the window flags smoke's window, in points; no display has this scale, so ignoring the flag shows
WINDOW_POINTS = (800, 450)
WINDOW_DISPLAY_SCALE = 1.6
WINDOW_SAFE_POINTS = (8, 16, 24, 32)  # left, top, right, bottom
DEBUG_INPUT_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "debug_input.sim"
DEBUG_INPUT_FRAMES = 80  # past the script's last line
DEBUG_COMMANDS_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "debug_commands.sim"
# played in turn on one storage folder
CONSOLE_SCRIPTS = [REPO_ROOT / "tests" / "fixtures" / name
                   for name in ("console.sim", "console_again.sim")]
CONSOLE_FRAMES = 50  # past either script's last line
ERRORS_APP = "errors"  # tests/errors, a game that throws on request
ERRORS_SCRIPTS = REPO_ROOT / "tests" / "fixtures" / "errors"
ERRORS_LOG = "faulty: "  # what starts the lines it logs
ERRORS_MENU_LINE = "faulty: back to the menu"
# each run: its input script, its frames, the exit code and the rungs of the engine's error ladder
# it must reach. In the last the engine gives up and the script then closes the app.
ERRORS_RUNS = {
    "handler": ("handler", 40, 0, [1]),
    "rules": ("rules", 40, 0, [1]),
    "render": ("render", 50, 0, [1, 2, 3]),
    "frames": ("frames", 200, 1, [1, 2, 3, 4, 5]),
}
# debug builds without --no-error-pause: held at the error, then resumed from the panel
ERRORS_HOLD_RUNS = {
    "hold": ("handler", 40, 0, []),
    "resume": ("resume", 80, 0, [1]),
}
SCRIPTED_SMOKE = REPO_ROOT / "tools" / "tests" / "smoke.py"
WEB_SMOKE = REPO_ROOT / "tools" / "tests" / "web_smoke.py"
WEB_SMOKE_SKIPPED = 2  # web_smoke.py's exit code when Edge is not installed
WEB_SMOKE_TIMEOUT_SECONDS = 660  # more than its two visits may take
WORKFLOW_LINT = REPO_ROOT / "tools" / "lint_workflows.py"
PACKAGE_LOCK = REPO_ROOT / "package-lock.json"
INSTALLED_LOCK = REPO_ROOT / "node_modules" / ".package-lock.json"  # npm's record of the install


class VerifyError(ToolError):
    pass


def is_web(preset):
    return preset.startswith(WEB_PRESET_PREFIX + "-")


def preset_environment(preset):
    if is_web(preset):
        return emscripten_environment()
    if preset.startswith("windows-msvc-"):
        return msvc_environment()
    return dict(os.environ)


def echo(captured):
    """Passes a command's captured output on to the console and returns it as text."""
    captured = captured or b""
    sys.stdout.flush()
    sys.stdout.buffer.write(captured)
    sys.stdout.buffer.flush()
    return captured.decode("utf-8", errors="replace")


def run(label, command, environment, timeout_seconds=None, capture_output=False, exit_code=0):
    """Runs command, which must exit with exit_code in time; returns its output when that is
    captured."""
    print(f"\n== {label}: {' '.join(str(part) for part in command)}", flush=True)
    started = time.monotonic()
    # shell on Windows so PATH lookups honour the imported environment and .bat launchers;
    # not with a timeout, which would stop the shell and leave the program itself running
    use_shell = IS_WINDOWS and timeout_seconds is None
    pipes = {"stdout": subprocess.PIPE, "stderr": subprocess.STDOUT} if capture_output else {}
    try:
        completed = subprocess.run(
            command,
            cwd=REPO_ROOT,
            env=environment,
            shell=use_shell,
            timeout=timeout_seconds,
            **pipes,
        )
    except subprocess.TimeoutExpired as expired:
        echo(expired.stdout)
        raise VerifyError(f"{label} had not exited after {timeout_seconds} s and was stopped")
    output = echo(completed.stdout) if capture_output else ""
    if completed.returncode != exit_code:
        raise VerifyError(f"{label} failed with exit code {completed.returncode}" +
                          (f", expected {exit_code}" if exit_code != 0 else ""))
    print(f"== {label}: ok in {time.monotonic() - started:.1f}s", flush=True)
    return output


def run_playground(label, command, environment):
    """Runs the playground, which must quit with no WebGPU errors, its texture, font and click
    sound loaded, its sprites batched and SDL's memory counted."""
    output = run(label, command, environment, SMOKE_TIMEOUT_SECONDS, capture_output=True)
    if DEVICE_ERRORS_TEXT in output:
        raise VerifyError(f"{label}: the playground reported WebGPU errors")
    if TEXTURE_READY_TEXT not in output:
        raise VerifyError(f"{label}: the playground did not report its texture ready")
    if FONT_READY_TEXT not in output:
        raise VerifyError(f"{label}: the playground did not report its font ready")
    if SOUND_READY_TEXT not in output:
        raise VerifyError(f"{label}: the playground did not report its click sound ready")
    frame_stats = FRAME_STATS_PATTERN.search(output)
    if frame_stats is None or int(frame_stats.group(2)) == 0:
        raise VerifyError(f"{label}: the playground did not report drawing sprites")
    if int(frame_stats.group(1)) > MAX_PLAYGROUND_DRAW_CALLS:
        raise VerifyError(f"{label}: the playground took {frame_stats.group(1)} draw calls, "
                          f"more than {MAX_PLAYGROUND_DRAW_CALLS}")
    core_memory = CORE_MEMORY_PATTERN.search(output)
    if core_memory is None or int(core_memory.group(1)) == 0:
        raise VerifyError(f"{label}: the playground did not report a core memory peak above 0")
    return output


def check_web_outputs(preset, playground_dir):
    # the web playground needs a browser canvas, so Node cannot run it; .data is the preloaded
    # assets folder
    names = ["playground.html", "playground.js", "playground.wasm", "playground.data"]
    missing = [name for name in names if not (playground_dir / name).is_file()]
    if missing:
        raise VerifyError(f"{preset} smoke: missing {', '.join(missing)} in {playground_dir}")
    print(f"\n== {preset} smoke: found {', '.join(names)}", flush=True)


def check_png(preset, path):
    try:
        header = path.read_bytes()[:24]
    except OSError:
        raise VerifyError(f"{preset} capture smoke: {path} was not written")
    width, height = struct.unpack(">II", header[16:24]) if len(header) == 24 else (0, 0)
    if not header.startswith(PNG_SIGNATURE) or width == 0 or height == 0:
        raise VerifyError(f"{preset} capture smoke: {path} is not a PNG with a size")
    print(f"\n== {preset} capture smoke: {path.name} is a {width}x{height} PNG", flush=True)


def run_capture_smoke(preset, executable, environment):
    # the capture path, on the software adapter where there is one, as headless runs and
    # screenshots use them
    capture = REPO_ROOT / "build" / preset / "smoke" / "frame.png"
    capture.parent.mkdir(parents=True, exist_ok=True)
    capture.unlink(missing_ok=True)
    command = [str(executable), "--frames", "30", "--exit", *SOFTWARE_FLAGS, "--capture",
               str(capture)]
    run_playground(f"{preset} capture smoke", command, environment)
    check_png(preset, capture)


def run_overlay_smoke(preset, executable, environment):
    # debug presets build the overlay (COGS_DEBUG_HOST=ON); --overlay starts it shown
    command = [str(executable), "--frames", "30", "--exit", "--overlay"]
    output = run_playground(f"{preset} overlay smoke", command, environment)
    overlay = OVERLAY_PATTERN.search(output)
    if overlay is None or int(overlay.group(1)) == 0 or int(overlay.group(2)) == 0:
        raise VerifyError(f"{preset} overlay smoke: the playground did not draw the overlay")


def logged_lines(output, prefix):
    """The lines an app logged that start with prefix, without the time and process macOS puts
    before each."""
    lines = (LOG_HEADER_PATTERN.sub("", line) for line in output.splitlines())
    return [line for line in lines if line.startswith(prefix)]


def json_summary(label, output):
    """The JSON summary a scripted app prints as its last line."""
    lines = output.strip().splitlines()
    try:
        summary = json.loads(lines[-1]) if lines else None
    except json.JSONDecodeError:
        summary = None
    if not isinstance(summary, dict):
        raise VerifyError(f"{label}: the last line is not the JSON summary")
    return summary


def run_scripted_app_smoke(preset, environment, app, app_dir, label, flags=(), frames=20,
                           log_prefix=None, expected_log=(), storage=None):
    """Runs a scripted app, a game built from a bundle, which must draw, quit cleanly and end its
    report with a JSON summary showing no script or WebGPU errors. The lines it logs that start
    with log_prefix, or any of several, must be expected_log. Returns the summary, or None on web, where the app is
    not run."""
    label = f"{preset} {label}"
    if is_web(preset):
        # needs a browser canvas, so only the outputs are checked
        names = [f"{app}.{suffix}" for suffix in ("html", "js", "wasm", "data")]
        missing = [name for name in names if not (app_dir / name).is_file()]
        if missing:
            raise VerifyError(f"{label}: missing {', '.join(missing)}")
        print(f"\n== {label}: found {', '.join(names)}", flush=True)
        return None
    executable = app_dir / (f"{app}.exe" if IS_WINDOWS else app)
    # not the player's folder
    storage = storage or REPO_ROOT / "build" / preset / "smoke" / "storage" / app
    command = [str(executable), "--frames", str(frames), "--exit", *SOFTWARE_FLAGS, "--storage",
               str(storage), *flags]
    output = run(label, command, environment, SMOKE_TIMEOUT_SECONDS, capture_output=True)
    if DEVICE_ERRORS_TEXT in output:
        raise VerifyError(f"{label}: the app reported WebGPU errors")
    lines = output.strip().splitlines()
    summary = json_summary(label, output)
    if summary.get("script_errors") != 0 or summary.get("gpu_errors") != 0:
        raise VerifyError(f"{label}: the summary reports errors: {lines[-1]}")
    if not summary.get("frames_drawn") or not summary.get("sprites"):
        raise VerifyError(f"{label}: the app drew nothing: {lines[-1]}")
    if log_prefix is not None:
        logged = logged_lines(output, log_prefix)
        if logged != list(expected_log):
            raise VerifyError(f"{label}: the app logged {logged}, expected {list(expected_log)}")
    return summary


def run_window_flags_smoke(preset, environment, app, app_dir):
    """Runs a native scripted app with --size, --display-scale and --safe-area, whose summary must
    show the screen and safe area they give, in dp."""
    label = "window flags smoke"
    flags = ["--size", "x".join(str(length) for length in WINDOW_POINTS), "--display-scale",
             str(WINDOW_DISPLAY_SCALE), "--safe-area",
             ",".join(str(inset) for inset in WINDOW_SAFE_POINTS)]
    summary = run_scripted_app_smoke(preset, environment, app, app_dir, label, flags)
    try:
        reported = [float(summary["screen_width"]), float(summary["screen_height"]),
                    *(float(inset) for inset in summary["safe_area"])]
    except (KeyError, TypeError, ValueError):
        raise VerifyError(f"{preset} {label}: the summary has no screen size and safe area")
    # pixels per point, a whole number: 2 on a Retina display
    density = max(round(reported[0] * WINDOW_DISPLAY_SCALE / WINDOW_POINTS[0]), 1)
    expected = [points * density / WINDOW_DISPLAY_SCALE
                for points in (*WINDOW_POINTS, *WINDOW_SAFE_POINTS)]
    if len(reported) != len(expected) or any(
            abs(got - wanted) > 0.01 for got, wanted in zip(reported, expected)):
        raise VerifyError(f"{preset} {label}: the screen and safe area should be {expected} dp, "
                          f"not {reported}")


def run_debug_input_smoke(preset, environment, app_dir):
    """Plays keys and presses at the scripted fixture, which logs those that reach it: a debug build
    keeps F1, the grave key and presses on its stats from the game, a release build nothing."""
    beside, on_stats = "fixture: pointerDown 0 100,300", "fixture: pointerDown 0 850,40"
    probe = "fixture: actionPressed probe"
    expected = ([beside, on_stats] if preset.endswith("-debug")
                else [probe, probe, on_stats, beside, probe, probe, on_stats])
    run_scripted_app_smoke(preset, environment, SCRIPTED_APP, app_dir, "debug input smoke",
                           ["--size", GALLERY_WINDOW, "--display-scale", "1", "--simulate",
                            str(DEBUG_INPUT_SCRIPT)],
                           DEBUG_INPUT_FRAMES, "fixture: ", expected)


def run_debug_commands_smoke(preset, environment, app_dir):
    """Runs console commands at launch and from an input script: a debug build logs what each
    prints, a release build only that it has none."""
    if preset.endswith("-debug"):
        prefix = "cogs-debug: > "
        expected = ["perf shown", "list shows every command, help <command> says how to use one",
                    "perf hidden", "show: 'nothing' is not one of its choices for <display>",
                    "usage: show <display>"]
    else:
        prefix = "cogs: '"
        expected = [f"{line}': not in this build"
                    for line in ("show perf", "help", "hide perf", "show nothing")]
    run_scripted_app_smoke(preset, environment, SCRIPTED_APP, app_dir, "debug commands smoke",
                           ["+show", "perf", "--simulate", str(DEBUG_COMMANDS_SCRIPT)],
                           log_prefix=prefix, expected_log=[prefix + line for line in expected])


def run_debug_libraries_smoke(preset, environment, app_dir):
    """Turns two stats on in the scripted fixture, which must log each debug library it has; one
    built with DEBUG none must log only the host."""
    prefixes = ("cogs-debug: ", "cogs-dev: tools")
    libraries = ["cogs-debug: perf", "cogs-debug: script", "cogs-debug: tools", "cogs-dev: tools"]
    run_scripted_app_smoke(preset, environment, SCRIPTED_APP, app_dir, "debug stats smoke",
                           ["+stat", "fps", "+stat", "calls"], log_prefix=prefixes,
                           expected_log=[*libraries, "cogs-debug: > fps on",
                                         "cogs-debug: > calls on", "cogs-debug: host"])
    run_scripted_app_smoke(preset, environment, HOST_ONLY_APP, app_dir, "debug host only smoke",
                           log_prefix=("cogs-debug: ", "cogs-dev: "),
                           expected_log=["cogs-debug: host"])


def run_console_smoke(preset, environment, app_dir):
    """Types into the debug console of the scripted fixture, which logs the actions that reach it:
    none may while the console is open. A second run must have the first's history and binds."""
    version_source = REPO_ROOT / "engine" / "core" / "src" / "version.cpp"
    version = re.search(r'return "(.+?)"', version_source.read_text(encoding="utf-8")).group(1)
    helped = "cogs-debug: > list shows every command, help <command> says how to use one"
    versioned = f"cogs-debug: > Cogs {version}"
    expected = [[helped, "fixture: actionPressed bump", "cogs-debug: > F5 runs version", versioned],
                [helped, versioned]]
    storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / "console"
    shutil.rmtree(storage, ignore_errors=True)
    for script, logged in zip(CONSOLE_SCRIPTS, expected):
        run_scripted_app_smoke(preset, environment, SCRIPTED_APP, app_dir,
                               f"debug {script.stem} smoke", ["--simulate", str(script)],
                               CONSOLE_FRAMES, ("cogs-debug: > ", "fixture: "), logged, storage)


def run_errors_smoke(preset, environment, app_dir):
    """Runs the game that throws on request: what it throws must reach the expected rungs of the
    engine's error ladder and leave its state alone, and hold a debug build under its panel."""
    executable = app_dir / (f"{ERRORS_APP}.exe" if IS_WINDOWS else ERRORS_APP)
    storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / ERRORS_APP
    is_debug = preset.endswith("-debug")
    runs = [(name, *expected, False) for name, expected in ERRORS_RUNS.items()]
    if is_debug:
        runs += [(name, *expected, True) for name, expected in ERRORS_HOLD_RUNS.items()]
    for name, script, frames, exit_code, rungs, holds in runs:
        label = f"{preset} errors {name} smoke"
        flags = ["--no-error-pause"] if is_debug and not holds else []  # release never holds
        command = [str(executable), "--frames", str(frames), "--exit", *SOFTWARE_FLAGS, "--size",
                   "1280x720", "--display-scale", "1", "--storage", str(storage), "--simulate",
                   str(ERRORS_SCRIPTS / f"{script}.sim"), "--capture",
                   str(REPO_ROOT / "build" / preset / "smoke" / f"errors_{name}.png"), *flags]
        output = run(label, command, environment, SMOKE_TIMEOUT_SECONDS, capture_output=True,
                     exit_code=exit_code)
        summary = json_summary(label, output)
        logged = logged_lines(output, ERRORS_LOG)
        states = [line for line in logged if line != ERRORS_MENU_LINE]
        failures = []
        if summary.get("recovery_rungs") != rungs:
            failures.append(f"reached rungs {summary.get('recovery_rungs')}, expected {rungs}")
        if not summary.get("script_errors") or summary.get("gpu_errors") != 0:
            failures.append("should have script errors and no WebGPU errors")
        if (summary.get("error_holds") == 1) != holds or \
                (summary.get("error_panel_frames", 0) > 0) != holds or \
                (summary.get("paused_frames", 0) > 0) != holds:
            failures.append("was not held under the error panel" if holds else "was held")
        # reports made while held are never seen
        if len(states) != {"frames": 0, "hold": 1}.get(name, 2) or len(set(states)) > 1:
            failures.append(f"logged {logged}, not the same state before and after")
        if (ERRORS_MENU_LINE in logged) != (4 in rungs):
            failures.append("called the recover hook at the wrong time")
        if exit_code != 0 and summary.get("frames", 0) >= frames:
            failures.append("was not closed by the key")
        if failures:
            raise VerifyError(f"{label}: " + "; ".join(failures))


def run_smoke_checks(preset, environment):
    """Runs the built playground for a few frames; every later smoke check is added here."""
    build_dir = REPO_ROOT / "build" / preset
    run_scripted_app_smoke(preset, environment, SCRIPTED_APP, build_dir / "tests" / "scripted_app",
                           "scripted app smoke")
    run_scripted_app_smoke(preset, environment, DEMO_APP, build_dir / "apps" / "demo",
                           "demo smoke")
    run_scripted_app_smoke(preset, environment, GALLERY_APP, build_dir / "tests" / "ui_gallery",
                           "gallery smoke",
                           ["--size", GALLERY_WINDOW, "--display-scale", "1", "--simulate",
                            str(GALLERY_SCRIPT)],
                           GALLERY_FRAMES, "gallery: ", GALLERY_LOG)
    playground_dir = REPO_ROOT / "build" / preset / "apps" / "playground"
    if is_web(preset):
        check_web_outputs(preset, playground_dir)
        return
    run_window_flags_smoke(preset, environment, SCRIPTED_APP, build_dir / "tests" / "scripted_app")
    run_debug_input_smoke(preset, environment, build_dir / "tests" / "scripted_app")
    run_debug_commands_smoke(preset, environment, build_dir / "tests" / "scripted_app")
    if preset.endswith("-debug"):
        run_debug_libraries_smoke(preset, environment, build_dir / "tests" / "scripted_app")
        run_console_smoke(preset, environment, build_dir / "tests" / "scripted_app")
    run_errors_smoke(preset, environment, build_dir / "tests" / "errors")
    executable = playground_dir / ("playground.exe" if IS_WINDOWS else "playground")
    command = [str(executable), "--frames", "120", "--exit"]
    run_playground(f"{preset} smoke", command, environment)
    run_capture_smoke(preset, executable, environment)
    if preset.endswith("-debug"):
        run_overlay_smoke(preset, executable, environment)


def node_modules_match_lockfile():
    """True when npm's hidden lockfile records exactly the packages package-lock.json pins, less
    the optional ones npm skips on this platform."""
    try:
        wanted = json.loads(PACKAGE_LOCK.read_text(encoding="utf-8"))["packages"]
        installed = json.loads(INSTALLED_LOCK.read_text(encoding="utf-8"))["packages"]
    except (OSError, ValueError, KeyError):
        return False
    wanted = {path: entry for path, entry in wanted.items() if path}  # "" is the root package
    if any(wanted.get(path) != entry for path, entry in installed.items()):
        return False
    return all(path in installed or entry.get("optional") for path, entry in wanted.items())


def run_script_checks():
    """Installs the npm workspace if it is out of date, then type-checks and lints the scripts
    and tests the lint rules."""
    environment = dict(os.environ)
    if node_modules_match_lockfile():
        print("\n== npm ci: node_modules matches package-lock.json", flush=True)
    else:
        run("npm ci", ["npm", "ci", "--no-audit", "--no-fund"], environment)
    run("script typecheck", ["npm", "run", "typecheck"], environment)
    run("script lint", ["npm", "run", "lint"], environment)
    run("lint rule tests", ["npm", "run", "test:lint-rules"], environment)


def verify_preset(preset):
    environment = preset_environment(preset)
    run(f"{preset} configure", ["cmake", "--preset", preset], environment)
    run(f"{preset} build", ["cmake", "--build", "--preset", preset], environment)
    # ctest exits 0 when it finds no tests at all
    test_command = ["ctest", "--preset", preset, "--output-on-failure", "--no-tests=error"]
    run(f"{preset} test", test_command, environment)
    run_smoke_checks(preset, environment)


def app_binary(preset, app_dir, app):
    suffix = ".wasm" if is_web(preset) else ".exe" if IS_WINDOWS else ""
    return REPO_ROOT / "build" / preset / app_dir / f"{app}{suffix}"


def playground_binary(preset):
    return app_binary(preset, "apps/playground", "playground")


def check_no_imgui_in_release(presets):
    """A release playground or scripted app (COGS_DEBUG_HOST=OFF) must carry no Dear ImGui code; its
    debug twin, which must, proves the search finds it."""
    for preset in [name for name in presets if name.endswith("-release")]:
        for binary in (playground_binary, scripted_app_binary):
            debug_binary = binary(preset.removesuffix("-release") + "-debug")
            if debug_binary.is_file() and IMGUI_MARKER not in debug_binary.read_bytes().lower():
                raise VerifyError(f"release ImGui check: {debug_binary} has no ImGui to find")
            if IMGUI_MARKER in binary(preset).read_bytes().lower():
                raise VerifyError(f"release ImGui check: {binary(preset)} contains ImGui code")
        print(f"\n== {preset} release ImGui check: no ImGui in the playground or a scripted app",
              flush=True)


def scripted_app_binary(preset):
    return app_binary(preset, "tests/scripted_app", SCRIPTED_APP)


def check_no_dev_tools_in_release(presets):
    """A release scripted app (COGS_DEV_TOOLS=OFF) must carry no development tools; its debug twin,
    which must, proves the search finds them."""
    for preset in [name for name in presets if name.endswith("-release")]:
        debug_preset = preset.removesuffix("-release") + "-debug"
        debug_binary = scripted_app_binary(debug_preset)
        if debug_binary.is_file() and DEV_TOOLS_MARKER not in debug_binary.read_bytes():
            raise VerifyError(f"release dev tools check: {debug_binary} has none to find")
        if DEV_TOOLS_MARKER in scripted_app_binary(preset).read_bytes():
            raise VerifyError(f"release dev tools check: {preset}'s scripted app contains them")
        print(f"\n== {preset} release dev tools check: none in the scripted app", flush=True)


def check_no_clay_without_ui_module(presets):
    """A release scripted app built without the ui module must carry no Clay code; the demo, which
    has the module, proves the search finds it."""
    for preset in [name for name in presets if name.endswith("-release")]:
        demo_binary = app_binary(preset, "apps/demo", DEMO_APP)
        if CLAY_MARKER not in demo_binary.read_bytes():
            raise VerifyError(f"release Clay check: {demo_binary} has no Clay to find")
        if CLAY_MARKER in scripted_app_binary(preset).read_bytes():
            raise VerifyError(f"release Clay check: {preset}'s scripted app contains Clay code")
        print(f"\n== {preset} release Clay check: no Clay in the scripted app", flush=True)


def run_full_checks(presets):
    """Checks that only --full runs, once every preset has passed."""
    check_no_imgui_in_release(presets)
    check_no_dev_tools_in_release(presets)
    check_no_clay_without_ui_module(presets)
    # the first preset is the native debug one when there is a native one
    command = [sys.executable, str(SHADER_REBUILD_CHECK), "--preset", presets[0]]
    run("shader rebuild check", command, dict(os.environ))
    run("generated assets check", [sys.executable, str(GENERATED_ASSETS_CHECK), "--check"],
        dict(os.environ))
    run("workflow lint", [sys.executable, str(WORKFLOW_LINT)], dict(os.environ))
    if not is_web(presets[0]):
        run("scripted smoke", [sys.executable, str(SCRIPTED_SMOKE), "--preset", presets[0]],
            dict(os.environ))
    run_web_smoke(presets)


def run_web_smoke(presets):
    """Plays the web demo in headless Edge when the web debug preset is among those verified and
    Edge is installed; says so and goes on when it is not."""
    if "web-debug" not in presets:
        return
    command = [sys.executable, str(WEB_SMOKE), "--preset", "web-debug"]
    print(f"\n== web smoke: {' '.join(command)}", flush=True)
    code = subprocess.run(command, cwd=REPO_ROOT, timeout=WEB_SMOKE_TIMEOUT_SECONDS).returncode
    if code == WEB_SMOKE_SKIPPED:
        print("== web smoke: skipped, Microsoft Edge not found", flush=True)
    elif code != 0:
        raise VerifyError(f"web smoke failed with exit code {code}")


def presets_to_verify(arguments):
    if arguments.preset:
        return [arguments.preset]
    native_prefix = NATIVE_PRESET_PREFIXES.get(platform.system())
    prefixes = [native_prefix] if native_prefix else []
    if not arguments.quick or not native_prefix:
        prefixes.append(WEB_PRESET_PREFIX)
    configurations = ["debug", "release"] if arguments.full else ["debug"]
    return [f"{prefix}-{configuration}" for prefix in prefixes for configuration in configurations]


def parse_arguments():
    parser = argparse.ArgumentParser(description="Configure, build and test Cogs presets.")
    scope = parser.add_mutually_exclusive_group()
    scope.add_argument("--quick", action="store_true", help="host native debug preset only")
    scope.add_argument("--full", action="store_true", help="also build and test the release presets")
    scope.add_argument("--preset", help="verify one preset by name")
    return parser.parse_args()


def main():
    arguments = parse_arguments()
    presets = presets_to_verify(arguments)
    started = time.monotonic()
    try:
        run_script_checks()
        for preset in presets:
            verify_preset(preset)
        if arguments.full:
            run_full_checks(presets)
    except ToolError as error:
        print(f"\nverify: FAILED: {error}", file=sys.stderr)
        return 1
    print(f"\nverify: ok ({', '.join(presets)}) in {time.monotonic() - started:.1f}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
