"""Finds the MSVC and Emscripten toolchains and returns their shell environments.

Shared by the scripts in tools/ so each works from a plain shell.
"""

import functools
import os
import platform
import subprocess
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
