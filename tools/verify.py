#!/usr/bin/env python3
"""Configure, build and test Cogs presets, then run the smoke checks.

    python tools/verify.py                 host native debug preset and web-debug
    python tools/verify.py --quick         host native debug preset only
    python tools/verify.py --full          also the diagnostic and release presets, the shader
                                           rebuild check, the generated assets check, the engine
                                           built from another project's folder, the scripted f1_smoke
                                           scene and demo runs, the demo played in a headless browser
                                           (skipped without one) and an actionlint pass
                                           over the workflows, the build without git
                                           (tools/tests/no_git_check.py) and the sample rehearsal
    python tools/verify.py --sample        the sample rehearsal alone: a game's own repository,
                                           made from the demo, that fetches the engine,
                                           and a new game made from the starter
                                           (tools/tests/sample_rehearsal.py)
    python tools/verify.py --preset NAME   one preset

Every mode first checks that the stated engine versions agree and runs `npm ci` when node_modules does not match package-lock.json, then the
script checks: typecheck, ESLint and the lint rules' own tests, then the release checks' own
test, the new game's (tools/tests/check_new_game.py), the one of what the checks that build a game
share (tools/tests/check_game_checks.py), the engine.toml reader's, the check of what
states a tool's version against toolchains.json and the one of the documents' links and quoted code
(tools/tests/check_docs.py). Every preset checks that no app's script bundle holds a test or
the testing library. A diagnostic or release preset searches the demo's staged folder for this
machine's folders and, natively, runs a copy of it from elsewhere. A release preset ends with the
release checks: no debug code in any app's binary or script bundle, no test hooks in the web demo's
page, no Clay in an app without the ui module and no native that crashes on purpose but in the app
made for it. They build the debug twin's control app and the
demo's bundle, which must hold what they search for. A diagnostic preset ends with its own: the debug
host and every display in, and nothing of the debug tools. Exits non-zero on the first failure.
Works from a plain shell: the MSVC and Emscripten environments are found and imported by
toolchain_env.py.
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
import tomllib
from pathlib import Path

from build_paths import cache_dir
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
# what debug code leaves in a binary, in lower case: Dear ImGui names itself (eg
# "imgui_impl_sdl3"), and every debug and developer library logs a line with its prefix
DEBUG_MARKERS = (b"imgui", b"cogs-debug:", b"cogs-dev:")
# what the write tools and the developer tools log, which no optimised build may have
TOOL_MARKERS = (b"cogs-debug: tools", b"cogs-dev:")
# what the host and each display log, which a diagnostic build must have
DISPLAY_MARKERS = (b"cogs-debug: host", b"cogs-debug: perf", b"cogs-debug: view",
                   b"cogs-debug: assets", b"cogs-debug: script")
# a command that may change the game, as `list` prints it
DEV_COMMAND_PATTERN = re.compile(r"cogs-debug: > (\S+) \(dev\): ")
# what debug code leaves in a script bundle, besides its modules
BUNDLE_DEBUG_MARKERS = (b"imgui", b"cogs-debug")
# a module of a script bundle, named by its path with dots for slashes: from the repository's root,
# or for a game outside it from the game's folder, where the engine is _cogs.engine
BUNDLE_MODULE_PATTERN = re.compile(rb'^\["([^"\n]+)"\] = ', re.MULTILINE)
# the test hooks of a web app's page, engine/dev/web/page_pre.js
PAGE_HOOK_MARKERS = (b'get("sim")', b'get("replay")', b'get("report")')
# an error message of the layout solver's, in any binary with the ui module
CLAY_MARKER = b"Clay attempted to allocate memory in its arena"
RELEASE_CHECKS_TEST = REPO_ROOT / "tools" / "tests" / "check_release_checks.py"
NEW_GAME_TEST = REPO_ROOT / "tools" / "tests" / "check_new_game.py"
DOCS_CHECK = REPO_ROOT / "tools" / "tests" / "check_docs.py"
GAME_CHECKS_TEST = REPO_ROOT / "tools" / "tests" / "check_game_checks.py"
ENGINE_TOML_TEST = REPO_ROOT / "tools" / "tests" / "check_engine_toml.py"
TOOLCHAINS_CHECK = REPO_ROOT / "tools" / "check_toolchains.py"
RELEASE_CHECK = REPO_ROOT / "tools" / "check_release.py"
SAMPLE_REHEARSAL = REPO_ROOT / "tools" / "tests" / "sample_rehearsal.py"
CONSUMER_CHECK = REPO_ROOT / "tools" / "tests" / "consumer_check.py"
NO_GIT_CHECK = REPO_ROOT / "tools" / "tests" / "no_git_check.py"
SHADER_REBUILD_CHECK = REPO_ROOT / "tools" / "tests" / "check_shader_rebuild.py"
GENERATED_ASSETS_CHECK = REPO_ROOT / "tools" / "assets" / "gen_test_assets.py"
SCRIPTED_APP = "scripted_fixture_app"  # tests/scripted_app, a game executable from a bundle
HOST_ONLY_APP = "host_only_app"  # the same with no debug library but the host
DEBUG_TOOLS_APP = "debug_tools_app"  # tests/debug_tools, with debug commands of its own
DEBUG_FLAG_APP = "debug_flag_app"  # the same, whose debug is off without --debug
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
DEBUG_REPORT_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "debug_report.sim"
DEMO_REPORT_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "demo_report.sim"
DEMO_REPORT_FRAMES = 225  # past the script's last line
DEMO_REPLAY_FRAMES = 480  # three times what it plays, for a fast display
REPORT_SAVED_TEXT = "cogs-debug: report saved "  # then its storage name and size
DEBUG_TOOLS_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "debug_tools.sim"
DEBUG_TOOLS_FRAMES = 60  # well past the script's last line
DEBUG_FLAG_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "debug_flag.sim"
DEBUG_FLAG_FRAMES = 40  # past the script's last line
DEBUG_STEP_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "debug_step.sim"
DEBUG_STEP_FRAMES = 40  # well past the last tick stepped
DEMO_SET_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "demo_set.sim"
DEMO_SET_FRAMES = 185  # past the script's last line
DEMO_REWIND_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "demo_rewind.sim"
DEMO_REWIND_FRAMES = 330  # past the script's last line
DEMO_REWIND_TICKS = 60  # two seconds of them
DEMO_RESUME_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "demo_resume.sim"
DEMO_RESUME_FRAMES = 225  # past the script's last line
DEMO_COMMANDS_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "demo_commands.sim"
DEMO_COMMANDS_FRAMES = 200  # past the script's last line, and the move to the menu
DEMO_DEBUG_REPLAY = "demo_debug_report"  # the CTest test whose bundle replays a devOnly report
DEBUG_DISPLAYS_SCRIPT = REPO_ROOT / "tests" / "fixtures" / "debug_displays.sim"
DEBUG_DISPLAYS_FRAMES = 80  # past the script's last line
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
    "writer": ("writer", 200, 1, [1, 2, 3, 4, 5]),
}
FINAL_REPORT_TEXT = "game: report saved "  # the engine's own, at the last rung
CRASH_APP = "crash_app"  # tests/crash, a game that crashes on request
CRASH_SCRIPTS = REPO_ROOT / "tests" / "fixtures" / "crash"
CRASH_FRAMES = 2400  # far past the crash, at the game's tick 75
# each way it crashes: how the process ends, by an NTSTATUS on Windows and elsewhere the signal, and
# what the report calls it on each
CRASH_RUNS = {
    "memory": ((0xC0000005, "access violation"), (-11, "segmentation fault")),
    "abort": ((0xC0000409, "abort"), (-6, "abort")),
    "exception": ((0xE06D7363, "uncaught C++ exception"),
                  (-6, "terminate, eg by an uncaught C++ exception")),
}
CRASH_FILE = "crash.pending"  # what a crash leaves for the next run
CRASH_REPORT_TEXT = "game: crash report saved "
CRASH_REPLAY = "crash_report"  # the CTest test whose bundle replays the crashing game's reports
# the native it crashes by, which no other app may have
CRASH_MARKERS = (b"crash_on_purpose",)
ERRORS_REPLAY = "errors_report"  # the CTest test whose bundle replays the failing game's reports
# debug builds without --no-error-pause: held at the error, then resumed from the panel
ERRORS_HOLD_RUNS = {
    "hold": ("handler", 40, 0, []),
    "resume": ("resume", 80, 0, [1]),
}
# every app a preset builds and its folder (see built_apps and app_dir)
APP_DIRS = {
    "playground": "apps/playground",
    DEMO_APP: "apps/demo",
    "cogs_headless": "apps/headless",
    SCRIPTED_APP: "tests/scripted_app",
    DEBUG_TOOLS_APP: "tests/debug_tools",
    DEBUG_FLAG_APP: "tests/debug_tools",
    GALLERY_APP: "tests/ui_gallery",
    ERRORS_APP: "tests/errors",
    CRASH_APP: "tests/crash",
}
# those of APP_DIRS added with cogs_add_game, which an optimised preset builds in dist/<app>
GAMES = (DEMO_APP,)
# what a native staged folder holds beside the executable and its libraries
STAGED_FOLDERS = ("assets", "engine_assets", "scripts")
STAGED_FRAMES = 120
RUNTIME_LIBRARY_SUFFIXES = (".dll", ".dylib")  # built elsewhere, so they name other machines' folders
# those of APP_DIRS with scripts
BUNDLED_APPS = (SCRIPTED_APP, DEBUG_TOOLS_APP, DEBUG_FLAG_APP, DEMO_APP, GALLERY_APP, ERRORS_APP,
                CRASH_APP)
TESTS_BUNDLE = "demo_rules"  # holds the demo's tests and the testing library
DEBUG_ENTRY = "src.debug.main"  # after any prefix
DISPLAY_ENTRY = "src.debug.displays"
# the parts of a debug/ folder, the engine's or a game's, that hold the debug tools
TOOL_MODULE_PATTERN = re.compile(r"(^|\.)debug\.(tools|dev|actions)(\.|$)")
DEMO_BUNDLE_TARGET = "demo_scripts_demo"  # the CMake target of the demo's bundle alone
SCRIPTED_SMOKE = REPO_ROOT / "tools" / "tests" / "smoke.py"
WEB_SMOKE = REPO_ROOT / "tools" / "tests" / "web_smoke.py"
WEB_SMOKE_SKIPPED = 2  # web_smoke.py's exit code when it finds no browser
WEB_SMOKE_TIMEOUT_SECONDS = 2400  # more than its seven visits may take
WORKFLOW_LINT = REPO_ROOT / "tools" / "lint_workflows.py"
VERSION_FILE = REPO_ROOT / "cmake" / "cogs_version.cmake"
VERSION_TEST = REPO_ROOT / "tests" / "core" / "version_test.cpp"
ENGINE_PACKAGE = REPO_ROOT / "packages" / "engine" / "package.json"
PACKAGE_LOCK = REPO_ROOT / "package-lock.json"
ENGINE_TOMLS = [REPO_ROOT / folder / "engine.toml" for folder in ("apps/demo", "tests/consumer")]
INSTALLED_LOCK = REPO_ROOT / "node_modules" / ".package-lock.json"  # npm's record of the install


class VerifyError(ToolError):
    pass


def is_web(preset):
    return preset.startswith(WEB_PRESET_PREFIX + "-")


def has_debug_host(preset):
    return preset.endswith(("-debug", "-diagnostic"))


def has_debug_tools(preset):
    """The write tools and the developer tools."""
    return preset.endswith("-debug")


def app_dir(preset, app):
    """The folder a preset builds an app in."""
    build_dir = REPO_ROOT / "build" / preset
    is_staged = app in GAMES and not preset.endswith("-debug")
    return build_dir / "dist" / app if is_staged else build_dir / APP_DIRS[app]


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


def run(label, command, environment, timeout_seconds=None, capture_output=False, exit_code=0,
        directory=REPO_ROOT):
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
            cwd=directory,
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
    # debug and diagnostic presets build the overlay (COGS_DEBUG_HOST=ON); --overlay starts it shown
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
                           log_prefix=None, expected_log=(), storage=None, script_errors=0,
                           directory=REPO_ROOT):
    """Runs a scripted app, a game built from a bundle, which must draw, quit cleanly and end its
    report with a JSON summary showing script_errors and no WebGPU errors. The lines it logs that start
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
    output = run(label, command, environment, SMOKE_TIMEOUT_SECONDS, capture_output=True,
                 directory=directory)
    if DEVICE_ERRORS_TEXT in output:
        raise VerifyError(f"{label}: the app reported WebGPU errors")
    lines = output.strip().splitlines()
    summary = json_summary(label, output)
    if summary.get("script_errors") != script_errors or summary.get("gpu_errors") != 0:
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
    """Plays keys and presses at the scripted fixture, which logs those that reach it: a build with
    the debug host keeps F1, the grave key and presses on its stats from the game, one without nothing."""
    beside, on_stats = "fixture: pointerDown 0 100,300", "fixture: pointerDown 0 850,40"
    probe = "fixture: actionPressed probe"
    expected = ([beside, on_stats] if has_debug_host(preset)
                else [probe, probe, on_stats, beside, probe, probe, on_stats])
    run_scripted_app_smoke(preset, environment, SCRIPTED_APP, app_dir, "debug input smoke",
                           ["--size", GALLERY_WINDOW, "--display-scale", "1", "--simulate",
                            str(DEBUG_INPUT_SCRIPT)],
                           DEBUG_INPUT_FRAMES, "fixture: ", expected)


def run_debug_commands_smoke(preset, environment, app_dir):
    """Runs console commands at launch and from an input script: a build with the debug host
    logs what each prints, one without only that it has none."""
    if has_debug_host(preset):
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
    libraries = ["cogs-debug: perf", "cogs-debug: view", "cogs-debug: assets",
                 "cogs-debug: script"]
    if has_debug_tools(preset):
        libraries += ["cogs-debug: tools", "cogs-dev: tools"]
    run_scripted_app_smoke(preset, environment, SCRIPTED_APP, app_dir, "debug stats smoke",
                           ["+stat", "fps", "+stat", "calls"], log_prefix=prefixes,
                           expected_log=[*libraries, "cogs-debug: > fps on",
                                         "cogs-debug: > calls on", "cogs-debug: host"])
    run_scripted_app_smoke(preset, environment, HOST_ONLY_APP, app_dir, "debug host only smoke",
                           log_prefix=("cogs-debug: ", "cogs-dev: "),
                           expected_log=["cogs-debug: host"])


def run_debug_tools_smoke(preset, environment, app_dir):
    """Runs the console commands a game's own debug code defines, one of which throws: that must be
    counted and printed, and the game must run on, neither held nor recovered."""
    expected = ["at launch", "hello", "fail failed: Error: failed on purpose", "picked bolt",
                "pick: 'bolt' is not one of its choices for <part>", "usage: pick <part>"]
    summary = run_scripted_app_smoke(
        preset, environment, DEBUG_TOOLS_APP, app_dir, "debug tools smoke",
        ["+echo", "at", "launch", "--simulate", str(DEBUG_TOOLS_SCRIPT)], DEBUG_TOOLS_FRAMES,
        "cogs-debug: > ", [f"cogs-debug: > {line}" for line in expected], script_errors=1)
    # a tick is about two frames, so this many run only if they still do after the error
    if summary.get("paused_frames") != 0 or summary.get("recovery_rungs") != [] or \
            summary.get("ticks", 0) < DEBUG_TOOLS_FRAMES // 4:
        raise VerifyError(f"{preset} debug tools smoke: the game did not run on: {summary}")


def dev_commands(output):
    """The names of the commands that may change the game, in what `list` printed."""
    return DEV_COMMAND_PATTERN.findall(output)


def run_command_tiers_smoke(preset, environment, build_dir):
    """Lists the console's commands in the demo and in the debug tools fixture, which defines one that
    changes the game: only a build with the debug tools may have any of those."""
    for app in (DEMO_APP, DEBUG_TOOLS_APP):
        label = f"{preset} {app} command tiers smoke"
        executable = app_dir(preset, app) / (f"{app}.exe" if IS_WINDOWS else app)
        storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / f"{app}_tiers"
        command = [str(executable), "--frames", "20", "--exit", *SOFTWARE_FLAGS, "--storage",
                   str(storage), "+list"]
        output = run(label, command, environment, SMOKE_TIMEOUT_SECONDS, capture_output=True)
        if "cogs-debug: > list (display): " not in output:
            raise VerifyError(f"{label}: the commands were not listed")
        found = dev_commands(output)
        if bool(found) != has_debug_tools(preset):
            raise VerifyError(f"{label}: listed the dev commands {found}")


def run_debug_flag_smoke(preset, environment, app_dir):
    """Plays the debug host's keys and commands at an app that needs --debug: without it nothing is
    drawn, one line says debug is off and the game gets the keys; with it the host has them all."""
    probe = "fixture: actionPressed probe"
    refused = ("cogs-debug: 'show perf' was not run: debug is off, start with --debug to turn it "
               "on")
    helped = "cogs-debug: > list shows every command, help <command> says how to use one"
    runs = [("off", [], [refused, probe, probe, probe], []),
            ("on", ["--debug"], [*(f"cogs-debug: > perf {state}" for state in ("shown", "hidden", "shown")), helped],
             ["console", "perf"])]
    for name, flags, expected, panels in runs:
        summary = run_scripted_app_smoke(
            preset, environment, DEBUG_FLAG_APP, app_dir, f"debug flag {name} smoke",
            [*flags, "+show", "perf", "--simulate", str(DEBUG_FLAG_SCRIPT)], DEBUG_FLAG_FRAMES,
            ("cogs-debug: > ", "cogs-debug: '", "fixture: "), expected)
        if summary.get("panels_drawn") != panels:
            raise VerifyError(f"{preset} debug flag {name} smoke: the last frame drew the windows "
                              f"{summary.get('panels_drawn')}, expected {panels}")


def run_no_debug_smoke(preset, environment, app_dir):
    """Starts a build that has no debug host with --debug, which it must say it does not have."""
    run_scripted_app_smoke(preset, environment, SCRIPTED_APP, app_dir, "no debug smoke",
                           ["--debug"], log_prefix=f"{SCRIPTED_APP}: '",
                           expected_log=[f"{SCRIPTED_APP}: '--debug': not in this build"])


def run_debug_step_smoke(preset, environment, app_dir):
    """Pauses the debug tools fixture before its first tick, then does so again and steps three
    ticks, which must be all that run."""
    runs = [("pause", [], ["paused"], 0),
            ("step", ["--simulate", str(DEBUG_STEP_SCRIPT)], ["paused", "stepping 3 ticks"], 3)]
    for name, flags, expected, ticks in runs:
        summary = run_scripted_app_smoke(
            preset, environment, DEBUG_TOOLS_APP, app_dir, f"debug {name} smoke",
            ["+pause", *flags], DEBUG_STEP_FRAMES, "cogs-debug: > ",
            [f"cogs-debug: > {line}" for line in expected])
        if summary.get("ticks") != ticks or summary.get("paused_frames") != DEBUG_STEP_FRAMES:
            raise VerifyError(f"{preset} debug {name} smoke: expected {ticks} ticks, all paused: "
                              f"{summary}")


def run_debug_displays_smoke(preset, environment, app_dir):
    """Presses the controls of a display written in TypeScript, which logs what they change, then
    shows one that throws: that must be reported once and hidden, and the game must run on."""
    expected = ["cogs-debug: > widgets shown", "widgets: pressed 1", "widgets: ticked true",
                "widgets: pressed 2", "widgets: ticked false", "cogs-debug: > broken shown",
                "cogs-debug: > broken failed: Error: a display broken on purpose"]
    summary = run_scripted_app_smoke(
        preset, environment, DEBUG_TOOLS_APP, app_dir, "debug displays smoke",
        ["+show", "widgets", "--size", GALLERY_WINDOW, "--display-scale", "1", "--simulate",
         str(DEBUG_DISPLAYS_SCRIPT)],
        DEBUG_DISPLAYS_FRAMES, ("cogs-debug: > ", "widgets: "), expected, script_errors=1)
    if summary.get("paused_frames") != 0 or summary.get("recovery_rungs") != []:
        raise VerifyError(f"{preset} debug displays smoke: the game did not run on: {summary}")


def run_debug_windows_smoke(preset, environment, app_dir):
    """Opens every display over the demo, those written in TypeScript too, whose last frame must
    have them all."""
    # as registered: the demo's displays, then its tools
    displays = ["perf", "view", "assets", "state", "log", "cogs"]
    if has_debug_tools(preset):
        displays.append("timeline")
    flags = [flag for display in displays for flag in ("+show", display)]
    summary = run_scripted_app_smoke(preset, environment, DEMO_APP, app_dir, "debug windows smoke",
                                     flags)
    if summary.get("panels_drawn") != displays:
        raise VerifyError(f"{preset} debug windows smoke: the last frame drew the windows "
                          f"{summary.get('panels_drawn')}")


def run_console_smoke(preset, environment, app_dir):
    """Types into the debug console of the scripted fixture, which logs the actions that reach it:
    none may while the console is open. A second run must have the first's history and binds."""
    helped = "cogs-debug: > list shows every command, help <command> says how to use one"
    versioned = f"cogs-debug: > Cogs {engine_version()}"
    expected = [[helped, "fixture: actionPressed bump", "cogs-debug: > F5 runs version", versioned],
                [helped, versioned]]
    storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / "console"
    shutil.rmtree(storage, ignore_errors=True)
    for script, logged in zip(CONSOLE_SCRIPTS, expected):
        run_scripted_app_smoke(preset, environment, SCRIPTED_APP, app_dir,
                               f"debug {script.stem} smoke", ["--simulate", str(script)],
                               CONSOLE_FRAMES, ("cogs-debug: > ", "fixture: "), logged, storage)


def fnv1a64(data):
    """The hash of the engine's storage::checksum."""
    value = 0xcbf29ce484222325
    for byte in data:
        value = ((value ^ byte) * 0x100000001b3) % 2 ** 64
    return f"{value:016x}"


def saved_reports(label, storage, output, reasons, saved_text=REPORT_SAVED_TEXT):
    """The data of each report in a storage folder, oldest first. There must be one for each of the
    reasons, whole, with a matching checksum, and logged after saved_text with its name and size."""
    paths = sorted((storage / "reports").glob("*"))
    logged = logged_lines(output, saved_text)
    expected = [f"{saved_text}reports/{path.name} ({path.stat().st_size} bytes)"
                for path in paths]
    if sorted(logged) != expected:
        raise VerifyError(f"{label}: logged {logged}, but the reports are {expected}")
    reports = []
    for path in paths:
        _, separator, data = path.read_bytes().partition(b',"data":')
        try:
            report = json.loads(path.read_bytes())
        except json.JSONDecodeError as error:
            raise VerifyError(f"{label}: {path.name} is not JSON: {error}")
        header = report["header"]
        if not separator or header["kind"] != "report" or header["checksum"] != fnv1a64(data[:-1]):
            raise VerifyError(f"{label}: {path.name} has a wrong header: {header}")
        reports.append(report["data"])
    if [report["reason"] for report in reports] != reasons:
        raise VerifyError(f"{label}: saved {len(reports)} reports, expected {reasons}")
    return reports


def run_report_smoke(preset, environment, build_dir):
    """Asks for a report in the console of the scripted fixture, then by the error panel's button in
    the game that throws on request, which with the developer tools has by then saved one by itself."""
    by_itself = ["rules error"] if has_debug_tools(preset) else []
    runs = [
        (SCRIPTED_APP, build_dir / "tests" / "scripted_app", DEBUG_REPORT_SCRIPT, ["command"]),
        (ERRORS_APP, build_dir / "tests" / "errors", ERRORS_SCRIPTS / "report.sim",
         [*by_itself, "error panel"]),
    ]
    for app, app_dir, script, reasons in runs:
        label = f"{preset} {app} report smoke"
        storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / f"{app}_report"
        shutil.rmtree(storage, ignore_errors=True)
        command = [str(app_dir / (f"{app}.exe" if IS_WINDOWS else app)), "--frames", "60", "--exit",
                   *SOFTWARE_FLAGS, "--size", "1280x720", "--display-scale", "1", "--storage",
                   str(storage), "--simulate", str(script), "--capture",
                   str(REPO_ROOT / "build" / preset / "smoke" / f"{app}_report.png")]
        output = run(label, command, environment, SMOKE_TIMEOUT_SECONDS, capture_output=True)
        reports = saved_reports(label, storage, output, reasons)
        if app == ERRORS_APP:
            check_rules_reports(label, reports)


def run_replay_smoke(preset, environment, app_dir):
    """Plays the demo by a script and saves a report, then has the demo play that report itself,
    which must end in the report's state and hold the game there."""
    storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / "demo_replay"
    shutil.rmtree(storage, ignore_errors=True)
    recorded = run_scripted_app_smoke(
        preset, environment, DEMO_APP, app_dir, "demo record smoke",
        ["--simulate", str(DEMO_REPORT_SCRIPT)], DEMO_REPORT_FRAMES, storage=storage)
    paths = list((storage / "reports").glob("*.json"))
    if len(paths) != 1 or not recorded.get("ticks") or "replay" in recorded:
        raise VerifyError(f"{preset} demo record smoke: saved {len(paths)} reports: {recorded}")
    summary = run_scripted_app_smoke(
        preset, environment, DEMO_APP, app_dir, "demo replay smoke", ["--replay", str(paths[0])],
        DEMO_REPLAY_FRAMES, "cogs-debug: replay", ["cogs-debug: replay finished: state matches"])
    if summary.get("replay") != "match" or summary.get("scenes") != ["gameplay"] or \
            not summary.get("paused_frames"):
        raise VerifyError(f"{preset} demo replay smoke: ended with {summary}")


def run_set_smoke(preset, environment, build_dir):
    """Sets the demo's score in the console: the report saved after it must hold that as an action,
    be devOnly and replay to the same state in the bundle with the demo's debug actions."""
    label = f"{preset} demo set smoke"
    storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / "demo_set"
    shutil.rmtree(storage, ignore_errors=True)
    run_scripted_app_smoke(preset, environment, DEMO_APP, app_dir(preset, DEMO_APP),
                           "demo set smoke", ["--simulate", str(DEMO_SET_SCRIPT)], DEMO_SET_FRAMES,
                           "cogs-debug: > score", ["cogs-debug: > score is now 40"], storage)
    paths = list((storage / "reports").glob("*.json"))
    if len(paths) != 1:
        raise VerifyError(f"{label}: saved {len(paths)} reports, expected one")
    report = json.loads(paths[0].read_bytes())["data"]
    actions = [entry["action"] for entry in report["replay"]["actions"]]
    if {"type": "debug.set", "path": "score", "value": 40} not in actions or not report["devOnly"]:
        raise VerifyError(f"{label}: the report has devOnly {report['devOnly']}, actions {actions}")
    bundle = build_dir / "scripts" / DEMO_DEBUG_REPLAY / f"{DEMO_DEBUG_REPLAY}.lua"
    run(f"{preset} demo set replay",
        [str(app_binary(preset, "cogs_headless")), "replay", str(bundle), str(paths[0])],
        environment, SMOKE_TIMEOUT_SECONDS)


def run_demo_commands_smoke(preset, environment, build_dir):
    """Runs the demo's own console commands, which must leave the cogs, score and screen they say;
    the report saved after them must replay in the bundle with the demo's debug actions."""
    storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / "demo_commands"
    shutil.rmtree(storage, ignore_errors=True)
    # held by the tools while the cogs are counted, so none has spawned by itself
    expected = ["paused", "spawned a cog in lane 1, 1 in play", "score is now 12", "resumed",
                "on menu"]
    summary = run_scripted_app_smoke(
        preset, environment, DEMO_APP, app_dir(preset, DEMO_APP), "demo commands smoke",
        ["--simulate", str(DEMO_COMMANDS_SCRIPT)], DEMO_COMMANDS_FRAMES,
        tuple(f"cogs-debug: > {line}" for line in expected),  # not the path the report prints
       
        [f"cogs-debug: > {line}" for line in expected], storage)
    paths = list((storage / "reports").glob("*.json"))
    if len(paths) != 1 or summary.get("scenes") != ["menu"]:
        raise VerifyError(f"{preset} demo commands smoke: saved {len(paths)} reports: {summary}")
    bundle = build_dir / "scripts" / DEMO_DEBUG_REPLAY / f"{DEMO_DEBUG_REPLAY}.lua"
    run(f"{preset} demo commands replay",
        [str(app_binary(preset, "cogs_headless")), "replay", str(bundle), str(paths[0])],
        environment, SMOKE_TIMEOUT_SECONDS)


def run_rewind_smoke(preset, environment, build_dir):
    """Plays the demo by a script that saves a report, goes back two seconds and saves another. The
    second must be the first's game as many ticks earlier, and replay to the state it holds."""
    label = f"{preset} demo rewind smoke"
    storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / "demo_rewind"
    shutil.rmtree(storage, ignore_errors=True)
    summary = run_scripted_app_smoke(
        preset, environment, DEMO_APP, app_dir(preset, DEMO_APP), "demo rewind smoke",
        ["--simulate", str(DEMO_REWIND_SCRIPT)], DEMO_REWIND_FRAMES, storage=storage)
    paths = sorted((storage / "reports").glob("*.json"))
    if len(paths) != 2 or not summary.get("paused_frames"):
        raise VerifyError(f"{label}: saved {len(paths)} reports, expected two: {summary}")
    played, rewound = (json.loads(path.read_bytes())["data"]["replay"] for path in paths)
    kept = [entry for entry in played["actions"] if entry["tick"] <= rewound["ticks"]]
    if played["ticks"] - rewound["ticks"] != DEMO_REWIND_TICKS or rewound["actions"] != kept:
        raise VerifyError(f"{label}: went from tick {played['ticks']} to {rewound['ticks']} with "
                          f"the actions {rewound['actions']}")
    bundle = build_dir / "scripts" / DEMO_DEBUG_REPLAY / f"{DEMO_DEBUG_REPLAY}.lua"
    run(f"{preset} demo rewind replay",
        [str(app_binary(preset, "cogs_headless")), "replay", str(bundle), str(paths[1])],
        environment, SMOKE_TIMEOUT_SECONDS)


def run_resume_smoke(preset, environment, build_dir):
    """Plays the demo by a script, then runs it twice more on the same storage folder, each saving a
    report before its first tick: with --resume that must hold the first run's game, on the same
    screen at the same tick, and without it a new game."""
    storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / "demo_resume"
    shutil.rmtree(storage, ignore_errors=True)
    runs = {
        "demo play smoke": (["--simulate", str(DEMO_RESUME_SCRIPT)], DEMO_RESUME_FRAMES),
        "demo resume smoke": (["--resume", "+report"], 20),
        "demo fresh smoke": (["+report"], 20),
    }
    ends = []
    known = set()
    for name, (flags, frames) in runs.items():
        summary = run_scripted_app_smoke(preset, environment, DEMO_APP, app_dir(preset, DEMO_APP),
                                         name, flags, frames, storage=storage)
        saved = set((storage / "reports").glob("*.json")) - known
        if len(saved) != 1:
            raise VerifyError(f"{preset} {name}: saved {len(saved)} reports, expected one")
        known |= saved
        report = json.loads(saved.pop().read_bytes())["data"]
        ends.append(({key: report.get(key) for key in ("tick", "stateHash", "app")}, summary))
    (played, played_run), (resumed, resumed_run), (fresh, fresh_run) = ends
    if not played["tick"] or resumed != played or \
            resumed_run["scenes"] != played_run["scenes"] or \
            resumed_run["ticks"] < played_run["ticks"]:
        raise VerifyError(f"{preset} demo resume smoke: played to {played}, {played_run}, but "
                          f"resumed at {resumed}, {resumed_run}")
    if fresh["tick"] != 0 or fresh["app"] == played["app"] or fresh_run["scenes"] != ["splash"]:
        raise VerifyError(f"{preset} demo fresh smoke: started at {fresh}, {fresh_run}")


def check_rules_reports(label, reports):
    """Each must hold what the failing game's rules threw on: the action, payload and all."""
    for report in reports:
        error = report.get("error", {})
        if error.get("action") != {"type": "refuse", "parts": ["bolt", "nut"]} or \
                "failed on purpose" not in error.get("message", "") or error.get("logLength") != 1:
            raise VerifyError(f"{label}: a report's error is {error}")


def check_final_report(preset, environment, label, storage, output, summary, is_engines):
    """The one report of a run that reached the last rung: named in the log and the summary, about the
    error that led there, written by the script or, is_engines, by the engine, and replaying to the
    state it holds."""
    report, = saved_reports(label, storage, output, ["gave-up"], FINAL_REPORT_TEXT)
    path, = (storage / "reports").glob("*")
    failures = []
    if summary.get("report") != f"reports/{path.name}":
        failures.append(f"the summary names the report {summary.get('report')}, not {path.name}")
    if "the frame failed on purpose" not in report.get("error", {}).get("message", ""):
        failures.append(f"the report's error is {report.get('error')}")
    if len(report["replay"]["actions"]) != 3:
        failures.append(f"the report's replay is {report['replay']}")
    # the engine's snapshot is from before the last action
    snapshot = {"logLength": 2, "state": {"count": 2, "poisoned": False}} if is_engines else None
    if report.get("snapshot") != snapshot or bool(report.get("log")) != is_engines:
        failures.append(f"the report has the snapshot {report.get('snapshot')} and "
                        f"{len(report.get('log', []))} log lines")
    if failures:
        raise VerifyError(f"{label}: " + "; ".join(failures))
    replayed = run(f"{label} replay", [str(app_binary(preset, "cogs_headless")), "replay",
                                       str(script_bundle(preset, ERRORS_REPLAY)), str(path)],
                   environment, SMOKE_TIMEOUT_SECONDS, capture_output=True)
    if "state matches" not in replayed:
        raise VerifyError(f"{label}: the replayed report's state does not match")


def run_errors_smoke(preset, environment, app_dir):
    """Runs the game that throws on request: what it throws must reach the expected rungs of the
    engine's error ladder and leave its state alone, and hold a build with the debug host under its panel."""
    executable = app_dir / (f"{ERRORS_APP}.exe" if IS_WINDOWS else ERRORS_APP)
    has_panel = has_debug_host(preset)
    runs = [(name, *expected, False) for name, expected in ERRORS_RUNS.items()]
    if has_panel:
        runs += [(name, *expected, True) for name, expected in ERRORS_HOLD_RUNS.items()]
    for name, script, frames, exit_code, rungs, holds in runs:
        label = f"{preset} errors {name} smoke"
        storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / f"{ERRORS_APP}_{name}"
        shutil.rmtree(storage, ignore_errors=True)
        flags = ["--no-error-pause"] if has_panel and not holds else []  # release never holds
        command = [str(executable), "--frames", str(frames), "--exit", *SOFTWARE_FLAGS, "--size",
                   "1280x720", "--display-scale", "1", "--storage", str(storage), "--simulate",
                   str(ERRORS_SCRIPTS / f"{script}.sim"), "--capture",
                   str(REPO_ROOT / "build" / preset / "smoke" / f"errors_{name}.png"), *flags]
        output = run(label, command, environment, SMOKE_TIMEOUT_SECONDS, capture_output=True,
                     exit_code=exit_code)
        summary = json_summary(label, output)
        # short of the last rung only the rules' errors are, and only by the developer tools
        if 5 in rungs:
            check_final_report(preset, environment, label, storage, output, summary, name == "writer")
        else:
            saved = ["rules error"] if has_debug_tools(preset) and name == "rules" else []
            check_rules_reports(label, saved_reports(label, storage, output, saved))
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
        if len(states) != {"frames": 0, "writer": 0, "hold": 1}.get(name, 2) or len(set(states)) > 1:
            failures.append(f"logged {logged}, not the same state before and after")
        if (ERRORS_MENU_LINE in logged) != (4 in rungs):
            failures.append("called the recover hook at the wrong time")
        if exit_code != 0 and summary.get("frames", 0) >= frames:
            failures.append("was not closed by the key")
        if failures:
            raise VerifyError(f"{label}: " + "; ".join(failures))


def run_crash_smoke(preset, environment, app_dir):
    """Crashes the game that does so on request in each of its ways: the process must end as it would
    have by itself and leave a file, of which the next run makes one report, names it to the script
    and starts as ever. The report must replay to the state at its snapshot."""
    executable = app_dir / (f"{CRASH_APP}.exe" if IS_WINDOWS else CRASH_APP)
    for kind, expected in CRASH_RUNS.items():
        exit_code, what = expected[0 if IS_WINDOWS else 1]
        label = f"{preset} crash {kind} smoke"
        storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / f"{CRASH_APP}_{kind}"
        shutil.rmtree(storage, ignore_errors=True)
        command = [str(executable), "--frames", str(CRASH_FRAMES), "--exit", *SOFTWARE_FLAGS,
                   "--storage", str(storage), "--simulate", str(CRASH_SCRIPTS / f"{kind}.sim")]
        run(label, command, environment, SMOKE_TIMEOUT_SECONDS, capture_output=True,
            exit_code=exit_code)
        left = [path.name for path in storage.rglob("*")]
        if left != [CRASH_FILE]:
            raise VerifyError(f"{label}: left {left}, expected {CRASH_FILE} alone")
        relaunch = [str(executable), "--frames", "5", "--exit", *SOFTWARE_FLAGS, "--storage",
                    str(storage)]
        output = run(f"{label} relaunch", relaunch, environment, SMOKE_TIMEOUT_SECONDS,
                     capture_output=True)
        report, = saved_reports(label, storage, output, ["crash"], CRASH_REPORT_TEXT)
        path, = (storage / "reports").glob("*")
        failures = []
        if (storage / CRASH_FILE).exists():
            failures.append(f"the next run left {CRASH_FILE}")
        if logged_lines(output, "crash: ") != [f"crash: the last run left reports/{path.name}"]:
            failures.append("the script was not told of the report")
        if report["error"] != {"what": "crash", "message": what, "traceback": ""}:
            failures.append(f"the report's error is {report['error']}")
        # the game's last action is after the snapshot
        if report["snapshot"] != {"logLength": 2, "state": {"count": 2, "ticks": 60}, "tick": 60} or \
                len(report["replay"]["actions"]) != 3 or report["tick"] < 75 or not report["log"]:
            failures.append(f"the report holds {report}")
        if failures:
            raise VerifyError(f"{label}: " + "; ".join(failures))
        replayed = run(f"{label} replay", [str(app_binary(preset, "cogs_headless")), "replay",
                                           str(script_bundle(preset, CRASH_REPLAY)), str(path)],
                       environment, SMOKE_TIMEOUT_SECONDS, capture_output=True)
        if "state matches" not in replayed:
            raise VerifyError(f"{label}: the replayed report's state does not match")


def run_smoke_checks(preset, environment):
    """Runs the built playground for a few frames; every later smoke check is added here."""
    build_dir = REPO_ROOT / "build" / preset
    run_scripted_app_smoke(preset, environment, SCRIPTED_APP, build_dir / "tests" / "scripted_app",
                           "scripted app smoke")
    run_scripted_app_smoke(preset, environment, DEBUG_TOOLS_APP,
                           build_dir / "tests" / "debug_tools", "debug tools app smoke")
    run_scripted_app_smoke(preset, environment, DEMO_APP, app_dir(preset, DEMO_APP),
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
    if has_debug_host(preset):
        run_debug_libraries_smoke(preset, environment, build_dir / "tests" / "scripted_app")
        run_command_tiers_smoke(preset, environment, build_dir)
        run_debug_displays_smoke(preset, environment, build_dir / "tests" / "debug_tools")
        run_debug_windows_smoke(preset, environment, app_dir(preset, DEMO_APP))
        run_console_smoke(preset, environment, build_dir / "tests" / "scripted_app")
        run_report_smoke(preset, environment, build_dir)
        run_debug_flag_smoke(preset, environment, build_dir / "tests" / "debug_tools")
    else:
        run_no_debug_smoke(preset, environment, build_dir / "tests" / "scripted_app")
    if has_debug_tools(preset):
        run_debug_tools_smoke(preset, environment, build_dir / "tests" / "debug_tools")
        run_debug_step_smoke(preset, environment, build_dir / "tests" / "debug_tools")
        run_replay_smoke(preset, environment, app_dir(preset, DEMO_APP))
        run_set_smoke(preset, environment, build_dir)
        run_demo_commands_smoke(preset, environment, build_dir)
        run_rewind_smoke(preset, environment, build_dir)
        run_resume_smoke(preset, environment, build_dir)
    run_errors_smoke(preset, environment, build_dir / "tests" / "errors")
    if not has_debug_tools(preset):  # a development build has no crash handler
        run_crash_smoke(preset, environment, build_dir / "tests" / "crash")
    executable = playground_dir / ("playground.exe" if IS_WINDOWS else "playground")
    command = [str(executable), "--frames", "120", "--exit"]
    run_playground(f"{preset} smoke", command, environment)
    run_capture_smoke(preset, executable, environment)
    if has_debug_host(preset):
        run_overlay_smoke(preset, executable, environment)


def folders_named_in(path, folders):
    """Those of folders whose path the file holds: in any case, with either slash, escaped or not, as
    8-bit or 16-bit text."""
    try:
        content = path.read_bytes().lower()
    except OSError as error:
        raise VerifyError(f"private paths check: cannot read {path}: {error}")
    named = []
    for folder in folders:
        posix = folder.as_posix().lower()
        forms = (posix, posix.replace("/", "\\"), posix.replace("/", "\\\\"))
        if any(form.encode(encoding) in content for form in forms
               for encoding in ("utf-8", "utf-16-le")):
            named.append(folder)
    return named


def check_no_private_paths(label, folder, private_dirs):
    """No file of a staged game may name any of private_dirs, but for the libraries it came with."""
    paths = [path for path in sorted(folder.rglob("*"))
             if path.is_file() and path.suffix not in RUNTIME_LIBRARY_SUFFIXES]
    if not paths:
        raise VerifyError(f"{label}: {folder} is empty")
    for path in paths:
        for named in folders_named_in(path, private_dirs):
            raise VerifyError(f"{label}: {path} contains {named}")
    print(f"\n== {label}: none in {len(paths)} files", flush=True)


def check_staged_game(preset, environment, game, build_dir, private_dirs):
    """Searches a game's staged folder for private_dirs, copies it elsewhere under build_dir and,
    natively, runs the copy from another folder."""
    staged = build_dir / "dist" / game
    check_no_private_paths(f"{preset} {game} private paths check", staged, private_dirs)
    copies = build_dir / "moved"
    shutil.rmtree(copies, ignore_errors=True)
    copy = copies / f"{game} \u00e9"  # a player's folder may have a space and any letter
    shutil.copytree(staged, copy)
    if not is_web(preset):
        missing = [name for name in STAGED_FOLDERS if not (copy / name).is_dir()]
        if missing:
            raise VerifyError(f"{preset} {game} moved copy: {staged} has no {', '.join(missing)}")
    working_dir = copies / "elsewhere"
    working_dir.mkdir()
    run_scripted_app_smoke(preset, environment, game, copy, f"{game} moved copy smoke",
                           frames=STAGED_FRAMES, storage=copies / "storage", directory=working_dir)


def engine_version():
    """The version set in cmake/cogs_version.cmake."""
    found = re.search(r'^set\(COGS_VERSION "(.+?)"\)', VERSION_FILE.read_text(encoding="utf-8"),
                      re.MULTILINE)
    if found is None:
        raise VerifyError(f"{VERSION_FILE} does not set COGS_VERSION")
    return found.group(1)


def check_versions():
    """Everything that states the engine's version must state the one CMake builds with."""
    version = engine_version()
    package = json.loads(ENGINE_PACKAGE.read_text(encoding="utf-8"))
    locked = json.loads(PACKAGE_LOCK.read_text(encoding="utf-8"))["packages"]["packages/engine"]
    tested = re.search(r'version\(\)\) == "(.+?)"', VERSION_TEST.read_text(encoding="utf-8"))
    stated = {ENGINE_PACKAGE: package["version"], PACKAGE_LOCK: locked["version"],
              VERSION_TEST: tested and tested.group(1)}
    for path in ENGINE_TOMLS:
        stated[path] = tomllib.loads(path.read_text(encoding="utf-8"))["engine"]["version"]
    for path, found in stated.items():
        if found != version:
            raise VerifyError(f"version check: {path} has {found}, but {VERSION_FILE.name} sets "
                              f"{version}")
    print(f"\n== version check: {version} everywhere", flush=True)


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
    """Compares the stated versions, installs the npm workspace if it is out of date, then
    type-checks and lints the scripts, tests the lint rules, the release checks, the new game that
    make_game_repo.py writes, what the checks of games share and the engine.toml reader, checks what states a tool's version against
    toolchains.json, what a release states its own in and the documents."""
    environment = dict(os.environ)
    check_versions()
    run("release versions", [sys.executable, str(RELEASE_CHECK)], environment)
    if node_modules_match_lockfile():
        print("\n== npm ci: node_modules matches package-lock.json", flush=True)
    else:
        run("npm ci", ["npm", "ci", "--no-audit", "--no-fund"], environment)
    run("script typecheck", ["npm", "run", "typecheck"], environment)
    run("script lint", ["npm", "run", "lint"], environment)
    run("lint rule tests", ["npm", "run", "test:lint-rules"], environment)
    run("release checks test", [sys.executable, str(RELEASE_CHECKS_TEST)], environment)
    run("new game test", [sys.executable, str(NEW_GAME_TEST)], environment)
    run("game checks test", [sys.executable, str(GAME_CHECKS_TEST)], environment)
    run("engine.toml test", [sys.executable, str(ENGINE_TOML_TEST)], environment)
    run("toolchain list", [sys.executable, str(TOOLCHAINS_CHECK)], environment)
    run("toolchain list test", [sys.executable, str(TOOLCHAINS_CHECK), "--self-test"], environment)
    run("documents", [sys.executable, str(DOCS_CHECK)], environment)
    run("documents test", [sys.executable, str(DOCS_CHECK), "--self-test"], environment)


def verify_preset(preset):
    environment = preset_environment(preset)
    run(f"{preset} configure", ["cmake", "--preset", preset], environment)
    run(f"{preset} build", ["cmake", "--build", "--preset", preset], environment)
    # ctest exits 0 when it finds no tests at all
    test_command = ["ctest", "--preset", preset, "--output-on-failure", "--no-tests=error"]
    run(f"{preset} test", test_command, environment)
    check_no_tests_in_bundles(preset)
    if has_debug_host(preset):
        check_demo_debug_entry(preset)
    run_smoke_checks(preset, environment)
    if not preset.endswith("-debug"):
        for game in GAMES:
            check_staged_game(preset, environment, game, REPO_ROOT / "build" / preset,
                              [REPO_ROOT, cache_dir()])
    if preset.endswith("-release"):
        run_release_checks(preset, environment)
    if preset.endswith("-diagnostic"):
        run_diagnostic_checks(preset, environment)


def app_binary(preset, app):
    suffix = ".wasm" if is_web(preset) else ".exe" if IS_WINDOWS else ""
    return app_dir(preset, app) / f"{app}{suffix}"


def script_bundle(preset, name):
    return REPO_ROOT / "build" / preset / "scripts" / name / f"{name}.lua"


def app_bundles(preset):
    """The script bundle of every app the preset builds."""
    apps = [app for app in built_apps(preset) if app in BUNDLED_APPS]
    if has_debug_host(preset) and not is_web(preset):
        apps.append(HOST_ONLY_APP)
    return [script_bundle(preset, app) for app in apps]


def bundle_modules(path):
    """The names of the modules in a script bundle."""
    try:
        names = BUNDLE_MODULE_PATTERN.findall(path.read_bytes())
    except OSError as error:
        raise VerifyError(f"bundle check: cannot read {path}: {error}")
    if not names:
        raise VerifyError(f"bundle check: found no modules in {path}")
    return [name.decode() for name in names]


def is_test_file(module):
    return module.endswith("_test")  # name.test.ts: TypeScriptToLua writes a dot in a name as _


def is_in_testing(module):
    return "testing" in module.split(".")[:-1]


def is_in_debug(module):
    return "debug" in module.split(".")[:-1]


def is_debug_entry(module):
    return f".{module}".endswith(f".{DEBUG_ENTRY}")


def is_display_entry(module):
    return f".{module}".endswith(f".{DISPLAY_ENTRY}")


def is_debug_tool(module):
    return TOOL_MODULE_PATTERN.search(module) is not None


def check_modules_absent(label, is_unwanted, control, paths):
    """No bundle in paths may hold a module is_unwanted picks; control must hold one, which proves
    the search finds it."""
    if not any(is_unwanted(module) for module in bundle_modules(control)):
        raise VerifyError(f"{label}: the control {control} has no such module to find")
    for path in paths:
        for module in bundle_modules(path):
            if is_unwanted(module):
                raise VerifyError(f"{label}: {path} contains {module}")
    print(f"\n== {label}: none in {', '.join(path.name for path in paths)}", flush=True)


def check_no_tests_in_bundles(preset):
    control = script_bundle(preset, TESTS_BUNDLE)
    bundles = app_bundles(preset)
    check_modules_absent(f"{preset} bundled test files check", is_test_file, control, bundles)
    check_modules_absent(f"{preset} bundled testing library check", is_in_testing, control, bundles)


def check_module_present(label, is_wanted, name, bundle):
    if not any(is_wanted(module) for module in bundle_modules(bundle)):
        raise VerifyError(f"{label}: {bundle} has no {name}")
    print(f"\n== {label}: {bundle.name} has {name}", flush=True)


def check_demo_debug_entry(preset):
    """The demo's bundle must hold its debug entry or, without the debug tools, its displays."""
    wanted = [(is_display_entry, DISPLAY_ENTRY)]
    if has_debug_tools(preset):
        wanted.append((is_debug_entry, DEBUG_ENTRY))
    for is_wanted, name in wanted:
        check_module_present(f"{preset} debug entry check", is_wanted, name,
                             script_bundle(preset, DEMO_APP))


def markers_in(path, markers):
    """Those of markers, which are in lower case, that the file holds in any case."""
    try:
        content = path.read_bytes().lower()
    except OSError as error:
        raise VerifyError(f"release checks: cannot read {path}: {error}")
    return [marker for marker in markers if marker in content]


def check_markers_absent(label, markers, control, paths):
    """No file in paths may hold any of markers; control must hold them all, which proves the
    search finds each one."""
    held = markers_in(control, markers)
    for marker in markers:
        if marker not in held:
            raise VerifyError(f"{label}: the control {control} has no '{marker.decode()}' to find")
    for path in paths:
        for marker in markers_in(path, markers):
            raise VerifyError(f"{label}: {path} contains '{marker.decode()}'")
    print(f"\n== {label}: none in {', '.join(path.name for path in paths)}", flush=True)


def check_markers_present(label, markers, path):
    held = markers_in(path, markers)
    for marker in markers:
        if marker not in held:
            raise VerifyError(f"{label}: {path} has no '{marker.decode()}'")
    print(f"\n== {label}: all in {path.name}", flush=True)


def build_controls(preset, environment):
    """Builds what the checks of an optimised preset compare it with; returns the debug preset."""
    debug_preset = f"{preset.rpartition('-')[0]}-debug"
    # the page's hooks are in a web app's own output; elsewhere its bundle is enough
    controls = [SCRIPTED_APP, DEMO_APP if is_web(preset) else DEMO_BUNDLE_TARGET]
    run(f"{debug_preset} control configure", ["cmake", "--preset", debug_preset], environment)
    run(f"{debug_preset} control build",
        ["cmake", "--build", "--preset", debug_preset, "--target", *controls], environment)
    return debug_preset


def built_apps(preset):
    """The apps a preset builds: web has no errors or crash app, and only a debug host needs a flag."""
    left_out = {ERRORS_APP: is_web(preset), CRASH_APP: is_web(preset),
                DEBUG_FLAG_APP: not has_debug_host(preset)}
    return [app for app in APP_DIRS if not left_out.get(app)]


def check_no_page_hooks(preset, debug_preset):
    pages = [app_binary(preset, app) for app in built_apps(preset) if app in BUNDLED_APPS]
    check_markers_absent(f"{preset} page hooks check", PAGE_HOOK_MARKERS,
                         app_binary(debug_preset, DEMO_APP).with_suffix(".js"),
                         [page.with_suffix(suffix) for page in pages for suffix in (".html", ".js")])


def check_no_crash_native(preset):
    """No app but the one made for it may be able to crash on purpose. Web has no such app."""
    if is_web(preset):
        return
    apps = [app for app in built_apps(preset) if app != CRASH_APP]
    check_markers_absent(f"{preset} crash native check", CRASH_MARKERS,
                         app_binary(preset, CRASH_APP), [app_binary(preset, app) for app in apps])
    crash_bundle = script_bundle(preset, CRASH_APP)
    check_markers_absent(f"{preset} bundled crash native check", CRASH_MARKERS, crash_bundle,
                         [path for path in app_bundles(preset) if path != crash_bundle])


def run_diagnostic_checks(preset, environment):
    """Checks a built diagnostic preset: the debug host and every display in, no debug tools."""
    debug_preset = build_controls(preset, environment)
    check_markers_present(f"{preset} displays check", DISPLAY_MARKERS,
                          app_binary(preset, SCRIPTED_APP))
    check_markers_absent(f"{preset} debug tools check", TOOL_MARKERS,
                         app_binary(debug_preset, SCRIPTED_APP),
                         [app_binary(preset, app) for app in built_apps(preset)])
    check_modules_absent(f"{preset} bundled debug tools check", is_debug_tool,
                         script_bundle(debug_preset, DEMO_APP), app_bundles(preset))
    check_no_crash_native(preset)
    if is_web(preset):
        check_no_page_hooks(preset, debug_preset)


def run_release_checks(preset, environment):
    """Checks a built release preset for debug code, test hooks and Clay where it is not linked."""
    debug_preset = build_controls(preset, environment)
    check_markers_absent(f"{preset} debug code check", DEBUG_MARKERS,
                         app_binary(debug_preset, SCRIPTED_APP),
                         [app_binary(preset, app) for app in built_apps(preset)])
    bundles = app_bundles(preset)
    check_modules_absent(f"{preset} bundled debug modules check", is_in_debug,
                         script_bundle(debug_preset, DEMO_APP), bundles)
    check_markers_absent(f"{preset} bundled debug text check", BUNDLE_DEBUG_MARKERS,
                         app_binary(debug_preset, SCRIPTED_APP), bundles)
    if is_web(preset):
        check_no_page_hooks(preset, debug_preset)
    check_no_crash_native(preset)
    check_no_clay_without_ui_module(preset)


def check_no_clay_without_ui_module(preset):
    """A release scripted app built without the ui module must carry no Clay code; the demo, which
    has the module, proves the search finds it."""
    demo_binary = app_binary(preset, DEMO_APP)
    if CLAY_MARKER not in demo_binary.read_bytes():
        raise VerifyError(f"release Clay check: {demo_binary} has no Clay to find")
    if CLAY_MARKER in app_binary(preset, SCRIPTED_APP).read_bytes():
        raise VerifyError(f"release Clay check: {preset}'s scripted app contains Clay code")
    print(f"\n== {preset} release Clay check: no Clay in the scripted app", flush=True)


def run_full_checks(presets):
    """Checks that only --full runs, once every preset has passed."""
    # the first preset is the native debug one when there is a native one
    command = [sys.executable, str(SHADER_REBUILD_CHECK), "--preset", presets[0]]
    run("shader rebuild check", command, dict(os.environ))
    run("generated assets check", [sys.executable, str(GENERATED_ASSETS_CHECK), "--check"],
        dict(os.environ))
    run("workflow lint", [sys.executable, str(WORKFLOW_LINT)], dict(os.environ))
    run("no git check", [sys.executable, str(NO_GIT_CHECK)], dict(os.environ))
    if not is_web(presets[0]):
        run("consumer check", [sys.executable, str(CONSUMER_CHECK)], dict(os.environ))
        run("scripted smoke", [sys.executable, str(SCRIPTED_SMOKE), "--preset", presets[0]],
            dict(os.environ))
    run_web_smoke(presets)
    run_sample_rehearsal()


def run_sample_rehearsal():
    run("sample rehearsal", [sys.executable, str(SAMPLE_REHEARSAL)], dict(os.environ))


def run_web_smoke(presets):
    """Plays the web demo in a headless browser when the web debug preset is among those verified and
    there is a browser; says so and goes on when there is none."""
    if "web-debug" not in presets:
        return
    command = [sys.executable, str(WEB_SMOKE), "--preset", "web-debug"]
    print(f"\n== web smoke: {' '.join(command)}", flush=True)
    code = subprocess.run(command, cwd=REPO_ROOT, timeout=WEB_SMOKE_TIMEOUT_SECONDS).returncode
    if code == WEB_SMOKE_SKIPPED:
        print("== web smoke: skipped, no browser found", flush=True)
    elif code != 0:
        raise VerifyError(f"web smoke failed with exit code {code}")


def presets_to_verify(arguments):
    if arguments.sample:
        return []
    if arguments.preset:
        return [arguments.preset]
    native_prefix = NATIVE_PRESET_PREFIXES.get(platform.system())
    prefixes = [native_prefix] if native_prefix else []
    if not arguments.quick or not native_prefix:
        prefixes.append(WEB_PRESET_PREFIX)
    configurations = ["debug", "diagnostic", "release"] if arguments.full else ["debug"]
    return [f"{prefix}-{configuration}" for prefix in prefixes for configuration in configurations]


def parse_arguments():
    parser = argparse.ArgumentParser(description="Configure, build and test Cogs presets.")
    scope = parser.add_mutually_exclusive_group()
    scope.add_argument("--quick", action="store_true", help="host native debug preset only")
    scope.add_argument("--full", action="store_true", help="also build and test the diagnostic and release presets")
    scope.add_argument("--sample", action="store_true",
                       help="only build a game that fetches the engine")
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
        if arguments.sample:
            run_sample_rehearsal()
    except ToolError as error:
        print(f"\nverify: FAILED: {error}", file=sys.stderr)
        return 1
    print(f"\nverify: ok ({', '.join(presets) or 'sample'}) in {time.monotonic() - started:.1f}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
