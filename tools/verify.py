#!/usr/bin/env python3
"""Configure, build and test Cogs presets, then run the smoke checks.

    python tools/verify.py                 host native debug preset and web-debug
    python tools/verify.py --quick         host native debug preset only
    python tools/verify.py --full          also the release presets
    python tools/verify.py --preset NAME   one preset

Exits non-zero on the first failure. Works from a plain shell: the MSVC and
Emscripten environments are found and imported here.
"""

import argparse
import functools
import os
import platform
import subprocess
import sys
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
IS_WINDOWS = platform.system() == "Windows"
NATIVE_PRESET_PREFIXES = {"Windows": "windows-msvc", "Darwin": "macos"}
WEB_PRESET_PREFIX = "web"
DEFAULT_WINDOWS_EMSDK = Path("C:/emsdk")


class VerifyError(Exception):
    pass


def environment_after(script_command):
    """Returns the environment a shell has after running a script that sets variables."""
    if IS_WINDOWS:
        command = f'cmd /d /s /c "{script_command} >nul 2>&1 && set"'
    else:
        command = ["bash", "-c", f"{script_command} >/dev/null 2>&1 && env"]
    # under Git Bash, MSYSTEM makes emsdk write a bash script that cmd never applies
    base_environment = {name: value for name, value in os.environ.items() if name != "MSYSTEM"}
    completed = subprocess.run(command, capture_output=True, text=True, env=base_environment)
    if completed.returncode != 0:
        raise VerifyError(f"could not import the environment from: {script_command}")
    environment = {}
    for line in completed.stdout.splitlines():
        name, separator, value = line.partition("=")
        if separator and name:
            environment[name] = value
    return environment


@functools.lru_cache(maxsize=None)
def msvc_environment():
    vswhere = (
        Path(os.environ.get("ProgramFiles(x86)", "C:/Program Files (x86)"))
        / "Microsoft Visual Studio/Installer/vswhere.exe"
    )
    if not vswhere.is_file():
        raise VerifyError(f"vswhere not found at {vswhere}; is Visual Studio installed?")
    install_path = subprocess.run(
        [
            str(vswhere),
            "-latest",
            "-products",
            "*",
            "-requires",
            "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
            "-property",
            "installationPath",
        ],
        capture_output=True,
        text=True,
    ).stdout.strip()
    if not install_path:
        raise VerifyError("vswhere found no Visual Studio with the C++ x64 tools")
    return environment_after(f'"{Path(install_path) / "VC/Auxiliary/Build/vcvars64.bat"}"')


@functools.lru_cache(maxsize=None)
def emscripten_environment():
    emsdk_root = os.environ.get("EMSDK") or (str(DEFAULT_WINDOWS_EMSDK) if IS_WINDOWS else "")
    if not emsdk_root or not Path(emsdk_root).is_dir():
        raise VerifyError("Emscripten SDK not found: set EMSDK or install it at C:\\emsdk")
    if IS_WINDOWS:
        return environment_after(f'"{Path(emsdk_root) / "emsdk_env.bat"}"')
    return environment_after(f'source "{Path(emsdk_root) / "emsdk_env.sh"}"')


def is_web(preset):
    return preset.startswith(WEB_PRESET_PREFIX + "-")


def preset_environment(preset):
    if is_web(preset):
        return emscripten_environment()
    if preset.startswith("windows-msvc-"):
        return msvc_environment()
    return dict(os.environ)


def run(label, command, environment):
    print(f"\n== {label}: {' '.join(str(part) for part in command)}", flush=True)
    started = time.monotonic()
    # shell on Windows so PATH lookups honour the imported environment and .bat launchers
    completed = subprocess.run(command, cwd=REPO_ROOT, env=environment, shell=IS_WINDOWS)
    if completed.returncode != 0:
        raise VerifyError(f"{label} failed with exit code {completed.returncode}")
    print(f"== {label}: ok in {time.monotonic() - started:.1f}s", flush=True)


def run_smoke_checks(preset, environment):
    """Runs the built playground; every later smoke check is added here."""
    playground_dir = REPO_ROOT / "build" / preset / "apps" / "playground"
    if is_web(preset):
        command = ["node", str(playground_dir / "playground.js")]
    else:
        command = [str(playground_dir / ("playground.exe" if IS_WINDOWS else "playground"))]
    run(f"{preset} smoke", command, environment)


def verify_preset(preset):
    environment = preset_environment(preset)
    run(f"{preset} configure", ["cmake", "--preset", preset], environment)
    run(f"{preset} build", ["cmake", "--build", "--preset", preset], environment)
    # ctest exits 0 when it finds no tests at all
    test_command = ["ctest", "--preset", preset, "--output-on-failure", "--no-tests=error"]
    run(f"{preset} test", test_command, environment)
    run_smoke_checks(preset, environment)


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
    presets = presets_to_verify(parse_arguments())
    started = time.monotonic()
    try:
        for preset in presets:
            verify_preset(preset)
    except VerifyError as error:
        print(f"\nverify: FAILED: {error}", file=sys.stderr)
        return 1
    print(f"\nverify: ok ({', '.join(presets)}) in {time.monotonic() - started:.1f}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
