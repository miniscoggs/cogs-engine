#!/usr/bin/env python3
"""Run the playground's f1_smoke scene and the Cog Catcher demo with scripted input and check
what they did.

    python tools/tests/smoke.py [--preset windows-msvc-debug]

Both run on the software adapter, where there is one (Windows), with SDL's dummy audio driver. The preset must already be built;
tools/verify.py --full runs this after its presets pass.

f1_smoke: the playground for 180 frames playing tests/fixtures/f1_smoke.sim, writing
build/f1_smoke.png and build/f1_smoke.log. Fails unless it exits 0 having played one voice for
the scripted confirm, applied the scripted pointer press, drawn in at most the gate's draw calls
with no GPU errors, and written the capture.

demo: the demo several times over nine scripts, each run stopping at a different frame and writing
its last frame and output as build/demo_<run>.png and .log. apps/demo/tests/smoke.sim plays by keys:
splash, menu, gameplay, pause menu, menu, gameplay, then confirm once a second, which starts a new
game whenever one is over. demo_pointer.sim does the same by pointer, and demo_unplug.sim unplugs
the controller during play. demo_rebind.sim changes the UI scale and rebinds pause to another key
and another controller button, then uses both; the relaunch run starts again on the files it left,
which must still have the scale and the key, and the relaunch_best run starts on the restart
run's files, which must give back the best score of its rounds. Each run must exit 0 with no script
or GPU errors and the expected scene stack; no tick may run on a paused frame, the gameplay run
must have spent the pause paused, and the runs that play to the end must have logged a game over
and then a new game.

demo_flow_<input>.sim walks every screen by mouse, keys, a controller and touch alone, stopping on
the Controls page, on the pause menu and at the end; the last two must have played.

debug tools, on a debug preset: the demo with every display shown; typing into its console
(demo_console.sim), which must keep the keys from the game; a report and its --replay; pause, step
and timescale (demo_time.sim); set and the demo's commands; rewind; and --resume. Most of these are
tools/verify.py's own checks. Then, when the matching release preset is built, its demo plays
demo_commands.sim, and must log every command as not in this build and play on.
"""

import argparse
import json
import os
import platform
import re
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from toolchain_env import IS_WINDOWS, ToolError  # noqa: E402
from verify import (  # noqa: E402
    DEMO_APP,
    DEMO_COMMANDS_FRAMES,
    DEMO_COMMANDS_SCRIPT,
    MAX_PLAYGROUND_DRAW_CALLS,
    NATIVE_PRESET_PREFIXES,
    REPO_ROOT,
    SMOKE_TIMEOUT_SECONDS,
    SOFTWARE_FLAGS,
    app_binary,
    app_dir,
    check_png,
    logged_lines,
    run_debug_windows_smoke,
    run_demo_commands_smoke,
    run_replay_smoke,
    run_resume_smoke,
    run_rewind_smoke,
    run_scripted_app_smoke,
    run_set_smoke,
    saved_reports,
)

FRAMES = 180
SCRIPT = REPO_ROOT / "tests" / "fixtures" / "f1_smoke.sim"
CAPTURE = REPO_ROOT / "build" / "f1_smoke.png"
LOG = REPO_ROOT / "build" / "f1_smoke.log"
AUDIO_DRIVER_TEXT = "playground: audio dummy"
# what the script does: one confirm and one pointer press
EXPECTED_COUNTS = {"confirms": 1, "voices_played": 1, "pointer_moves": 1, "gpu_errors": 0}

FIXTURES = REPO_ROOT / "tests" / "fixtures"
DEMO_KEYS = REPO_ROOT / "apps" / "demo" / "tests" / "smoke.sim"
DEMO_POINTER = FIXTURES / "demo_pointer.sim"
DEMO_UNPLUG = FIXTURES / "demo_unplug.sim"
DEMO_REBIND = FIXTURES / "demo_rebind.sim"
DEMO_RELAUNCH = FIXTURES / "demo_relaunch.sim"
DEMO_FLOWS = ("mouse", "keyboard", "controller", "touch")  # each a demo_flow_<input>.sim
# where each flow is stopped: the frame, and the stack it must show there
DEMO_FLOW_STOPS = {
    "controls": (100, ["controls"]),
    "pause": (262, ["gameplay", "pause"]),
    "end": (320, ["menu"]),
}
DEMO_WINDOW = ["--size", "1280x720", "--display-scale", "1"]  # what the pointer positions are for
DEMO_CONFIRM_FRAME = 20  # smoke.sim's confirm that skips the splash
DEMO_PAUSE_FRAMES = (180, 240)  # its pause press and the key that plays again from the menu
# frames between the pause press and the overlay holding the clock, at most
DEMO_PAUSE_LATENCY = 30
# keeps the gameplay run under 156 ticks, the soonest a round can be lost; by the real clock a slow
# machine runs more
DEMO_GAMEPLAY_CLOCK = ["--frame-ms", "20"]
# each run: its script, its frame count and the stack it must end on
DEMO_RUNS = {
    "splash": (DEMO_KEYS, 15, ["splash"]),
    "menu": (DEMO_KEYS, 35, ["menu"]),
    "pause": (DEMO_KEYS, 196, ["gameplay", "pause"]),
    "quit": (DEMO_KEYS, 232, ["menu"]),
    "gameplay": (DEMO_KEYS, 360, ["gameplay"]),
    # about 20 s of play: a catcher left in one lane misses 3 cogs well within that
    "restart": (DEMO_KEYS, 1440, ["gameplay"]),
    "pointer_pause": (DEMO_POINTER, 200, ["gameplay", "pause"]),
    "pointer_quit": (DEMO_POINTER, 232, ["menu"]),
    "pointer_restart": (DEMO_POINTER, 1440, ["gameplay"]),
    "unplug": (DEMO_UNPLUG, 190, ["gameplay", "pause"]),
    "rebind_key": (DEMO_REBIND, 315, ["gameplay", "pause"]),
    "rebind_pad": (DEMO_REBIND, 400, ["gameplay", "pause"]),
    "relaunch": (DEMO_RELAUNCH, 200, ["gameplay", "pause"]),
    "relaunch_best": (DEMO_KEYS, 15, ["splash"]),
}
DEMO_RUNS.update({f"flow_{kind}_{stop}": (FIXTURES / f"demo_flow_{kind}.sim", frames, scenes)
                  for kind in DEMO_FLOWS for stop, (frames, scenes) in DEMO_FLOW_STOPS.items()})
# runs that start on another's files; the rest on none
DEMO_STORAGE = {"relaunch": "rebind_pad", "relaunch_best": "restart"}
# the screen's width in dp once demo_rebind.sim has set the UI scale to 125%
DEMO_SCALED_RUNS = ("rebind_key", "rebind_pad", "relaunch")
DEMO_SCALED_WIDTH = 1024
# what the demo logs when a round ends and when the next begins
DEMO_GAME_OVER_TEXT = "cog catcher: game over"
DEMO_NEW_GAME_TEXT = "cog catcher: new game"
DEMO_ROUND_SCORE = re.compile(DEMO_GAME_OVER_TEXT + r", score (\d+)")
DEMO_BEST_SCORE = re.compile(r"cog catcher: best score (\d+)")  # logged as the demo starts
DEMO_CONSOLE = FIXTURES / "demo_console.sim"
DEMO_CONSOLE_FRAMES = 100  # past the script's last line
DEMO_TIME = FIXTURES / "demo_time.sim"
DEMO_TIME_FRAMES = 110  # leaves some to play on in after resume
DEMO_STEPPED_TICKS = 3
HELP_LINE = "cogs-debug: > list shows every command, help <command> says how to use one"


def run_app(label, command, capture, log):
    """Runs an app with silent audio, writing its output to log; returns
    the output."""
    environment = dict(os.environ, SDL_AUDIO_DRIVER="dummy")  # SDL3's name for SDL_AUDIODRIVER
    capture.parent.mkdir(parents=True, exist_ok=True)
    capture.unlink(missing_ok=True)
    print(f"== {label}: {' '.join(command)}", flush=True)
    try:
        completed = subprocess.run(command, cwd=REPO_ROOT, env=environment,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   timeout=SMOKE_TIMEOUT_SECONDS)
        output, exit_code = completed.stdout, completed.returncode
    except subprocess.TimeoutExpired as expired:
        output, exit_code = expired.stdout or b"", None
    text = output.decode("utf-8", errors="replace")
    log.write_text(text, encoding="utf-8")
    print(text, end="", flush=True)
    if exit_code is None:
        raise ToolError(f"{label} had not exited after {SMOKE_TIMEOUT_SECONDS} s and was stopped")
    if exit_code != 0:
        raise ToolError(f"{label} exited with code {exit_code}")
    return text


def run_summary(label, output):
    """An app's last line of output is its JSON run summary."""
    lines = [line for line in output.splitlines() if line.startswith("{")]
    if not lines:
        raise ToolError(f"{label} printed no JSON summary")
    try:
        return json.loads(lines[-1])
    except json.JSONDecodeError as error:
        raise ToolError(f"{label}'s summary is not JSON: {error}")


def check_f1_summary(summary):
    failures = [f"{key} is {summary.get(key)}, expected {expected}"
                for key, expected in EXPECTED_COUNTS.items() if summary.get(key) != expected]
    if summary.get("frames") != FRAMES:
        failures.append(f"ran {summary.get('frames')} frames, expected {FRAMES}")
    draw_calls = summary.get("draw_calls", 0)
    if not 0 < draw_calls <= MAX_PLAYGROUND_DRAW_CALLS:
        failures.append(f"took {draw_calls} draw calls, expected 1 to {MAX_PLAYGROUND_DRAW_CALLS}")
    if summary.get("sprites", 0) == 0:
        failures.append("drew no sprites")
    if failures:
        raise ToolError("f1_smoke: " + "; ".join(failures))


def smoke_f1(preset):
    command = [str(app_binary(preset, "playground")), "--scene", "f1_smoke", "--frames", str(FRAMES),
               "--exit", *SOFTWARE_FLAGS, "--capture", str(CAPTURE), "--simulate", str(SCRIPT)]
    output = run_app("f1_smoke", command, CAPTURE, LOG)
    if AUDIO_DRIVER_TEXT not in output:  # else the voice count proves nothing about a device
        raise ToolError("f1_smoke did not open SDL's dummy audio driver")
    summary = run_summary("f1_smoke", output)
    check_f1_summary(summary)
    check_png("f1_smoke", CAPTURE)
    print(f"== f1_smoke: ok, {json.dumps(summary)}", flush=True)


def demo_binary(preset):
    return app_dir(preset, DEMO_APP) / ("demo.exe" if IS_WINDOWS else "demo")


def check_demo_run(shot, output, summary, frames, scenes, earlier_output):
    """earlier_output is what the run whose files this one started on printed, if any."""
    failures = []
    if summary.get("frames") != frames:
        failures.append(f"ran {summary.get('frames')} frames, expected {frames}")
    for key in ("script_errors", "gpu_errors", "paused_ticks"):
        if summary.get(key) != 0:
            failures.append(f"{key} is {summary.get(key)}, expected 0")
    if summary.get("scenes") != scenes:
        failures.append(f"ended on scenes {summary.get('scenes')}, expected {scenes}")
    if summary.get("sprites", 0) == 0:
        failures.append("drew no sprites")
    if shot in ("splash", "menu") and summary.get("ticks") != 0:
        failures.append(f"ran {summary.get('ticks')} ticks before play, expected none")
    if shot == "gameplay":
        if summary.get("ticks", 0) == 0:
            failures.append("ran no ticks")
        # the splash holds the clock until the confirm, the pause menu and menu for most of theirs
        pause_start, pause_end = DEMO_PAUSE_FRAMES
        least = DEMO_CONFIRM_FRAME + pause_end - pause_start - DEMO_PAUSE_LATENCY
        if summary.get("paused_frames", 0) < least:
            failures.append(f"was paused {summary.get('paused_frames')} frames, expected at "
                            f"least {least}")
    if shot.startswith("flow_") and not shot.endswith("_controls") and not summary.get("ticks"):
        failures.append("ran no ticks")
    if shot in DEMO_SCALED_RUNS and summary.get("screen_width") != DEMO_SCALED_WIDTH:
        failures.append(f"was {summary.get('screen_width')} dp wide, expected {DEMO_SCALED_WIDTH}")
    if shot.endswith("restart"):
        game_over = output.find(DEMO_GAME_OVER_TEXT)
        if game_over < 0:
            failures.append("never reached a game over")
        elif DEMO_NEW_GAME_TEXT not in output[game_over:]:
            failures.append("did not start a new game after its game over")
    if shot == "relaunch_best":
        best_played = max(int(score) for score in DEMO_ROUND_SCORE.findall(earlier_output))
        best_loaded = DEMO_BEST_SCORE.search(output)
        if not best_loaded or int(best_loaded.group(1)) != best_played:
            failures.append(f"started with best score {best_loaded and best_loaded.group(1)}, "
                            f"expected {best_played}")
    if failures:
        raise ToolError(f"demo {shot}: " + "; ".join(failures))


def smoke_demo(preset):
    outputs = {}
    for shot, (script, frames, scenes) in DEMO_RUNS.items():
        label = f"demo {shot}"
        capture = REPO_ROOT / "build" / f"demo_{shot}.png"
        log = REPO_ROOT / "build" / f"demo_{shot}.log"
        storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / DEMO_STORAGE.get(shot, shot)
        if shot not in DEMO_STORAGE:
            shutil.rmtree(storage, ignore_errors=True)
        command = [str(demo_binary(preset)), "--frames", str(frames), "--exit", *SOFTWARE_FLAGS,
                   *DEMO_WINDOW, "--capture", str(capture), "--simulate", str(script), "--storage",
                   str(storage), *(DEMO_GAMEPLAY_CLOCK if shot == "gameplay" else [])]
        outputs[shot] = output = run_app(label, command, capture, log)
        summary = run_summary(label, output)
        check_demo_run(shot, output, summary, frames, scenes, outputs.get(DEMO_STORAGE.get(shot)))
        check_png(label, capture)
        print(f"== {label}: ok, {json.dumps(summary)}", flush=True)


def run_demo_with_reports(preset, environment, label, script, frames, report_count):
    """Runs the demo by a script on an empty storage folder; returns its summary, the lines its
    console printed, but for the reports', and the reports it saved."""
    storage = REPO_ROOT / "build" / preset / "smoke" / "storage" / script.stem
    shutil.rmtree(storage, ignore_errors=True)
    log = REPO_ROOT / "build" / f"{script.stem}.log"
    command = [str(demo_binary(preset)), "--frames", str(frames), "--exit", *SOFTWARE_FLAGS,
               "--storage", str(storage), "--simulate", str(script)]
    output = run_app(label, command, REPO_ROOT / "build" / f"{script.stem}.png", log)
    summary = run_summary(label, output)
    for key in ("script_errors", "gpu_errors"):
        if summary.get(key) != 0:
            raise ToolError(f"{label}: {key} is {summary.get(key)}, expected 0")
    printed = logged_lines(output, "cogs-debug: > ")
    return summary, printed, saved_reports(label, storage, output, ["command"] * report_count)


def smoke_demo_console(preset, environment):
    label = "demo console"
    summary, printed, (report,) = run_demo_with_reports(
        preset, environment, label, DEMO_CONSOLE, DEMO_CONSOLE_FRAMES, 1)
    played = report["replay"]["actions"]  # ticks are not among them
    if HELP_LINE not in printed or summary.get("scenes") != ["gameplay"] or played:
        raise ToolError(f"{label}: typed keys must print help and stay from the game, but printed "
                        f"{printed}, played {played} and ended on {summary.get('scenes')}")


def smoke_demo_time(preset, environment):
    label = "demo time tools"
    summary, printed, (before, after) = run_demo_with_reports(
        preset, environment, label, DEMO_TIME, DEMO_TIME_FRAMES, 2)
    expected = [f"cogs-debug: > {line}" for line in
                ("paused", f"stepping {DEMO_STEPPED_TICKS} ticks", "time scale 2", "resumed")]
    printed = [line for line in printed if not line.endswith(".json")]  # the reports' paths
    if printed != expected:
        raise ToolError(f"{label}: printed {printed}, expected {expected}")
    if after["tick"] - before["tick"] != DEMO_STEPPED_TICKS or summary.get("ticks") <= after["tick"]:
        raise ToolError(f"{label}: went from tick {before['tick']} to {after['tick']} by stepping "
                        f"{DEMO_STEPPED_TICKS} and ran {summary.get('ticks')} in all")


def smoke_release_demo(preset, environment):
    """The release demo plays the debug demo's script of commands, none of which it may have."""
    release = preset.removesuffix("-debug") + "-release"
    if not demo_binary(release).is_file():
        print(f"== release demo commands: skipped, {release} is not built", flush=True)
        return
    lines = DEMO_COMMANDS_SCRIPT.read_text(encoding="utf-8").splitlines()
    refused = [f"cogs: '{line.split(' command ', 1)[1]}': not in this build"
               for line in lines if " command " in line and not line.startswith("#")]
    storage = REPO_ROOT / "build" / release / "smoke" / "storage" / "demo_commands"
    shutil.rmtree(storage, ignore_errors=True)
    summary = run_scripted_app_smoke(
        release, environment, DEMO_APP, demo_binary(release).parent, "demo commands smoke",
        ["--simulate", str(DEMO_COMMANDS_SCRIPT)], DEMO_COMMANDS_FRAMES,
        ("cogs: '", "cogs-debug: ", "cogs-dev: "), refused, storage)
    # the script's commands would have held the clock and left for the menu
    if summary.get("scenes") != ["gameplay"] or not summary.get("ticks") or \
            (storage / "reports").exists():
        raise ToolError(f"release demo commands: the game was not left alone: {summary}")


def smoke_debug_tools(preset):
    environment = dict(os.environ, SDL_AUDIO_DRIVER="dummy")
    build_dir = REPO_ROOT / "build" / preset
    demo_dir = demo_binary(preset).parent
    run_debug_windows_smoke(preset, environment, demo_dir)
    smoke_demo_console(preset, environment)
    run_replay_smoke(preset, environment, demo_dir)
    smoke_demo_time(preset, environment)
    run_set_smoke(preset, environment, build_dir)
    run_demo_commands_smoke(preset, environment, build_dir)
    run_rewind_smoke(preset, environment, build_dir)
    run_resume_smoke(preset, environment, build_dir)
    smoke_release_demo(preset, environment)


def main():
    native_prefix = NATIVE_PRESET_PREFIXES.get(platform.system())
    parser = argparse.ArgumentParser(description="Run the scripted f1_smoke scene and demo.")
    parser.add_argument("--preset", default=f"{native_prefix}-debug" if native_prefix else None,
                        required=native_prefix is None, help="a built native preset")
    arguments = parser.parse_args()
    try:
        smoke_f1(arguments.preset)
        smoke_demo(arguments.preset)
        if arguments.preset.endswith("-debug"):  # a release build has no debug tools
            smoke_debug_tools(arguments.preset)
    except ToolError as error:
        print(f"\nsmoke: FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
