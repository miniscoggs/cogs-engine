#!/usr/bin/env python3
"""Run the playground's f1_smoke scene with scripted input and check what it did.

    python tools/tests/smoke.py [--preset windows-msvc-debug]

Runs the built playground for 180 frames on the software adapter with SDL's dummy audio driver,
playing tests/fixtures/f1_smoke.sim, and writes build/f1_smoke.png and build/f1_smoke.log. Fails
unless it exits 0 having played one voice for the scripted confirm, applied the scripted pointer
press, drawn in at most the gate's draw calls with no GPU errors, and written the capture. The
preset must already be built; tools/verify.py --full runs this after its presets pass.
"""

import argparse
import json
import os
import platform
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from toolchain_env import ToolError  # noqa: E402
from verify import (  # noqa: E402
    MAX_PLAYGROUND_DRAW_CALLS,
    NATIVE_PRESET_PREFIXES,
    REPO_ROOT,
    SMOKE_TIMEOUT_SECONDS,
    check_png,
    playground_binary,
)

FRAMES = 180
SCRIPT = REPO_ROOT / "tests" / "fixtures" / "f1_smoke.sim"
CAPTURE = REPO_ROOT / "build" / "f1_smoke.png"
LOG = REPO_ROOT / "build" / "f1_smoke.log"
AUDIO_DRIVER_TEXT = "playground: audio dummy"
# what the script does: one confirm and one pointer press
EXPECTED_COUNTS = {"confirms": 1, "voices_played": 1, "pointer_moves": 1, "gpu_errors": 0}


def run_scene(preset):
    """Runs the scripted scene, logging its output; returns the output."""
    command = [str(playground_binary(preset)), "--scene", "f1_smoke", "--frames", str(FRAMES),
               "--exit", "--software", "--capture", str(CAPTURE), "--simulate", str(SCRIPT)]
    environment = dict(os.environ, SDL_AUDIO_DRIVER="dummy")  # SDL3's name for SDL_AUDIODRIVER
    CAPTURE.parent.mkdir(parents=True, exist_ok=True)
    CAPTURE.unlink(missing_ok=True)
    print(f"== f1_smoke: {' '.join(command)}", flush=True)
    try:
        completed = subprocess.run(command, cwd=REPO_ROOT, env=environment,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   timeout=SMOKE_TIMEOUT_SECONDS)
        output, exit_code = completed.stdout, completed.returncode
    except subprocess.TimeoutExpired as expired:
        output, exit_code = expired.stdout or b"", None
    text = output.decode("utf-8", errors="replace")
    LOG.write_text(text, encoding="utf-8")
    print(text, end="", flush=True)
    if exit_code is None:
        raise ToolError(f"f1_smoke had not exited after {SMOKE_TIMEOUT_SECONDS} s and was stopped")
    if exit_code != 0:
        raise ToolError(f"f1_smoke exited with code {exit_code}")
    return text


def run_summary(output):
    """The playground's last line of output is its JSON run summary."""
    lines = [line for line in output.splitlines() if line.startswith("{")]
    if not lines:
        raise ToolError("f1_smoke printed no JSON summary")
    try:
        return json.loads(lines[-1])
    except json.JSONDecodeError as error:
        raise ToolError(f"f1_smoke's summary is not JSON: {error}")


def check_summary(summary):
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


def smoke(preset):
    output = run_scene(preset)
    if AUDIO_DRIVER_TEXT not in output:  # else the voice count proves nothing about a device
        raise ToolError("f1_smoke did not open SDL's dummy audio driver")
    summary = run_summary(output)
    check_summary(summary)
    check_png("f1_smoke", CAPTURE)
    print(f"== f1_smoke: ok, {json.dumps(summary)}", flush=True)


def main():
    native_prefix = NATIVE_PRESET_PREFIXES.get(platform.system())
    parser = argparse.ArgumentParser(description="Run the playground's scripted f1_smoke scene.")
    parser.add_argument("--preset", default=f"{native_prefix}-debug" if native_prefix else None,
                        required=native_prefix is None, help="a built native preset")
    arguments = parser.parse_args()
    try:
        smoke(arguments.preset)
    except ToolError as error:
        print(f"\nsmoke: FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
