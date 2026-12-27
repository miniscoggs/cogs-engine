"""Finds the MSVC and Emscripten toolchains and returns their shell environments.

Shared by the scripts in tools/ so each works from a plain shell.

    python tools/toolchain_env.py --github    puts MSVC's into the later steps of a GitHub Actions job
"""

import argparse
import functools
import itertools
import os
import platform
import subprocess
import sys
from pathlib import Path

IS_WINDOWS = platform.system() == "Windows"
DEFAULT_WINDOWS_EMSDK = Path("C:/emsdk")


class ToolError(Exception):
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
        raise ToolError(f"could not import the environment from: {script_command}")
    environment = {}
    for line in completed.stdout.splitlines():
        name, separator, value = line.partition("=")
        if separator and name:
            environment[name] = value
    return environment


@functools.lru_cache(maxsize=None)
def msvc_environment():
    if os.environ.get("VSCMD_ARG_TGT_ARCH") == "x64":  # vcvars64 has run in this shell
        return dict(os.environ)
    vswhere = (
        Path(os.environ.get("ProgramFiles(x86)", "C:/Program Files (x86)"))
        / "Microsoft Visual Studio/Installer/vswhere.exe"
    )
    if not vswhere.is_file():
        raise ToolError(f"vswhere not found at {vswhere}; is Visual Studio installed?")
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
        raise ToolError("vswhere found no Visual Studio with the C++ x64 tools")
    return environment_after(f'"{Path(install_path) / "VC/Auxiliary/Build/vcvars64.bat"}"')


@functools.lru_cache(maxsize=None)
def emscripten_environment():
    emsdk_root = os.environ.get("EMSDK") or (str(DEFAULT_WINDOWS_EMSDK) if IS_WINDOWS else "")
    if not emsdk_root or not Path(emsdk_root).is_dir():
        raise ToolError("Emscripten SDK not found: set EMSDK or install it at C:\\emsdk")
    if IS_WINDOWS:
        return environment_after(f'"{Path(emsdk_root) / "emsdk_env.bat"}"')
    return environment_after(f'source "{Path(emsdk_root) / "emsdk_env.sh"}"')


def github_job_lines(before, after):
    """What to append to GITHUB_ENV and to GITHUB_PATH to turn the environment before into after."""
    before = {name.upper(): value for name, value in before.items()}  # Windows ignores their case
    after = {name.upper(): value for name, value in after.items()}
    old_folders = before["PATH"].split(os.pathsep)
    # not what is put after the old ones: Visual Studio's own CMake and Ninja
    new_folders = list(itertools.takewhile(lambda folder: folder not in old_folders,
                                           after.pop("PATH").split(os.pathsep)))
    variables = [f"{name}={value}" for name, value in after.items() if before.get(name) != value]
    return variables, new_folders[::-1]  # the runner puts each line in front of the ones before


def export_to_github_job():
    variables, folders = github_job_lines(os.environ, msvc_environment())
    for file_variable, lines in (("GITHUB_ENV", variables), ("GITHUB_PATH", folders)):
        with open(os.environ[file_variable], "a", encoding="utf-8") as file:
            file.writelines(f"{line}\n" for line in lines)


def main():
    parser = argparse.ArgumentParser(description="Export the MSVC environment.")
    parser.add_argument("--github", action="store_true", required=True,
                        help="append it to GITHUB_ENV and GITHUB_PATH")
    parser.parse_args()
    try:
        export_to_github_job()
    except ToolError as error:
        print(f"toolchain_env: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
