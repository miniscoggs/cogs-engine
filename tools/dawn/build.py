#!/usr/bin/env python3
"""Builds the pinned Dawn as the monolithic shared library webgpu_dawn and installs it.

    python tools/dawn/build.py                     fetch, build, install to .cache/dawn/local
    python tools/dawn/build.py --prefix DIR        install somewhere else
    python tools/dawn/build.py --package           also zip the install into .cache/dawn/packages
    python tools/dawn/build.py --check PREFIX      only check an install's layout

The revision comes from cmake/dawn_version.cmake and toolchains.json. Windows and macOS only.
"""

import argparse
import json
import hashlib
import os
import platform
import re
import shutil
import subprocess
import sys
import time
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from build_paths import cache_dir  # noqa: E402
from toolchain_env import IS_WINDOWS, ToolError, msvc_environment  # noqa: E402

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
VERSION_FILE = REPO_ROOT / "cmake" / "dawn_version.cmake"
TOOLCHAINS_FILE = REPO_ROOT / "toolchains.json"
DAWN_CACHE = cache_dir() / "dawn"
SOURCE_DIR = DAWN_CACHE / "src"
BUILD_DIR = DAWN_CACHE / "build"
PACKAGE_DIR = DAWN_CACHE / "packages"
DEFAULT_PREFIX = DAWN_CACHE / "local"
FOUND_PREFIX = REPO_ROOT / ".cache" / "dawn" / "local"  # the one cmake/cogs_dawn.cmake looks in
DAWN_GIT_URL = "https://github.com/google/dawn.git"
PACKAGED_DIRS = ("include", "lib", "bin", "licenses")
# package file -> notice in Dawn's source, for each project whose code ends up in the package
LICENSE_FILES = {
    "licenses/dawn.txt": "LICENSE",
    "licenses/abseil-cpp.txt": "third_party/abseil-cpp/LICENSE",
    "licenses/renderdoc.txt": "third_party/renderdoc/LICENSE.md",
    "licenses/webgpu-headers.txt": "third_party/webgpu-headers/LICENSE",
}
FXC_DLL = "d3dcompiler_47.dll"  # Dawn loads its HLSL compiler by name from beside webgpu_dawn.dll
IS_MACOS = platform.system() == "Darwin"


# (platform, toolchain) naming each native package, matching cmake/cogs_dawn.cmake
WINDOWS_TARGET = ("windows-x64", "msvc")
MACOS_TARGET = ("macos-universal", "appleclang")


def host_target():
    """Returns (platform, toolchain) naming this host's package."""
    if IS_WINDOWS:
        return WINDOWS_TARGET
    if IS_MACOS:
        return MACOS_TARGET
    raise ToolError("Dawn is built natively on Windows and macOS only")


def package_file_name(tag, target):
    return f"dawn-{tag}-{target[0]}-{target[1]}.zip"


def package_hash_variable(target):
    """The cmake/dawn_version.cmake variable holding the package's SHA-256."""
    return f"COGS_DAWN_SHA256_{target[0]}_{target[1]}".upper().replace("-", "_")


def expected_install_files():
    if IS_WINDOWS:
        return [
            "include/webgpu/webgpu.h",
            "lib/webgpu_dawn.lib",
            "bin/webgpu_dawn.dll",
            f"bin/{FXC_DLL}",
            *LICENSE_FILES,
        ]
    return ["include/webgpu/webgpu.h", "lib/libwebgpu_dawn.dylib", *LICENSE_FILES]


def read_pin():
    pin = dict(re.findall(r'set\((\w+)\s+"([^"]*)"\)', VERSION_FILE.read_text(encoding="utf-8")))
    if not pin.get("COGS_DAWN_COMMIT"):
        raise ToolError(f"COGS_DAWN_COMMIT is not set in {VERSION_FILE}")
    toolchains = json.loads(TOOLCHAINS_FILE.read_text(encoding="utf-8"))
    pin["COGS_DAWN_TAG"] = toolchains["dawn"]["tag"]
    pin["COGS_EMSCRIPTEN_VERSION"] = toolchains["emscripten"]
    return pin


def run(label, command, environment, cwd=REPO_ROOT):
    print(f"\n== {label}: {' '.join(str(part) for part in command)}", flush=True)
    started = time.monotonic()
    completed = subprocess.run([str(part) for part in command], cwd=cwd, env=environment)
    if completed.returncode != 0:
        raise ToolError(f"{label} failed with exit code {completed.returncode}")
    print(f"== {label}: ok in {time.monotonic() - started:.1f}s", flush=True)


def current_commit():
    completed = subprocess.run(
        ["git", "-C", str(SOURCE_DIR), "rev-parse", "HEAD"], capture_output=True, text=True
    )
    return completed.stdout.strip() if completed.returncode == 0 else ""


def fetch_source(commit, environment):
    if current_commit() == commit:
        print(f"== source: {SOURCE_DIR} is already at {commit}", flush=True)
        return
    SOURCE_DIR.mkdir(parents=True, exist_ok=True)
    if not (SOURCE_DIR / ".git").is_dir():
        run("source init", ["git", "init", "--quiet", SOURCE_DIR], environment)
    # a single commit is enough: Dawn's own fetch script pulls its dependencies at configure time
    git = ["git", "-C", SOURCE_DIR]
    run("source fetch", [*git, "fetch", "--depth", "1", DAWN_GIT_URL, commit], environment)
    checkout_command = [*git, "checkout", "--quiet", "--force", "--detach", "FETCH_HEAD"]
    run("source checkout", checkout_command, environment)


def configure_arguments(prefix):
    def switch(enabled):
        return "ON" if enabled else "OFF"

    arguments = [
        "-G", "Ninja",
        "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_INSTALL_PREFIX={prefix.as_posix()}",
        "-DDAWN_FETCH_DEPENDENCIES=ON",
        "-DDAWN_BUILD_MONOLITHIC_LIBRARY=SHARED",
        "-DDAWN_ENABLE_INSTALL=ON",
        f"-DDAWN_ENABLE_D3D12={switch(IS_WINDOWS)}",
        "-DDAWN_ENABLE_D3D11=OFF",
        f"-DDAWN_ENABLE_METAL={switch(IS_MACOS)}",
        "-DDAWN_ENABLE_VULKAN=OFF",
        "-DDAWN_ENABLE_DESKTOP_GL=OFF",
        "-DDAWN_ENABLE_OPENGLES=OFF",
        "-DDAWN_ENABLE_NULL=OFF",
        "-DDAWN_USE_GLFW=OFF",
        "-DDAWN_BUILD_SAMPLES=OFF",
        "-DDAWN_BUILD_TESTS=OFF",
        "-DDAWN_BUILD_BENCHMARKS=OFF",
        "-DDAWN_BUILD_PROTOBUF=OFF",  # only the Tint IR binary format and fuzzers need it
        "-DTINT_BUILD_IR_BINARY=OFF",
        "-DTINT_BUILD_TESTS=OFF",
        "-DTINT_BUILD_CMD_TOOLS=OFF",
        "-DTINT_BUILD_GLSL_VALIDATOR=OFF",
    ]
    if IS_WINDOWS:
        arguments += ["-DCMAKE_C_COMPILER=cl", "-DCMAKE_CXX_COMPILER=cl"]
    if IS_MACOS:
        arguments += [
            "-DCMAKE_OSX_ARCHITECTURES=x86_64;arm64",
            "-DCMAKE_OSX_DEPLOYMENT_TARGET=12.0",
        ]
    return arguments


def install_licenses(prefix):
    """Copies the notices that binary redistribution requires; Dawn's install leaves them out."""
    for package_path, source_path in LICENSE_FILES.items():
        destination = prefix / package_path
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(SOURCE_DIR / source_path, destination)


def build_and_install(prefix):
    environment = msvc_environment() if IS_WINDOWS else dict(os.environ)
    fetch_source(read_pin()["COGS_DAWN_COMMIT"], environment)
    configure_command = ["cmake", "-S", SOURCE_DIR, "-B", BUILD_DIR, *configure_arguments(prefix)]
    run("configure", configure_command, environment)
    run("build", ["cmake", "--build", BUILD_DIR], environment)
    run("install", ["cmake", "--install", BUILD_DIR, "--prefix", prefix], environment)
    if IS_WINDOWS:
        # Dawn's build copies the Windows SDK's compiler into its build tree but does not install it
        shutil.copy2(BUILD_DIR / FXC_DLL, prefix / "bin" / FXC_DLL)
    install_licenses(prefix)


def check_install(prefix):
    missing = [name for name in expected_install_files() if not (prefix / name).is_file()]
    for name in expected_install_files():
        print(f"{'missing' if name in missing else 'found  '} {prefix / name}")
    if missing:
        raise ToolError(f"{prefix} is not a complete Dawn install")


def package_install(prefix):
    target = host_target()
    archive = PACKAGE_DIR / package_file_name(read_pin()["COGS_DAWN_TAG"], target)
    PACKAGE_DIR.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as package:
        for directory in PACKAGED_DIRS:
            for path in sorted((prefix / directory).rglob("*")):
                if path.is_file():
                    package.write(path, path.relative_to(prefix).as_posix())
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    print(f"\n== package: {archive}\n   set({package_hash_variable(target)} \"{digest}\")")


def parse_arguments():
    parser = argparse.ArgumentParser(description="Build the pinned Dawn as webgpu_dawn.")
    parser.add_argument("--prefix", type=Path, default=DEFAULT_PREFIX, help="install directory")
    parser.add_argument("--package", action="store_true", help="zip the install after building")
    parser.add_argument("--check", type=Path, metavar="PREFIX", help="only check an install")
    return parser.parse_args()


def main():
    arguments = parse_arguments()
    started = time.monotonic()
    try:
        if arguments.check:
            check_install(arguments.check.resolve())
            return 0
        prefix = arguments.prefix.resolve()
        host_target()
        build_and_install(prefix)
        check_install(prefix)
        if arguments.package:
            package_install(prefix)
        if prefix != FOUND_PREFIX:
            print(f"\n== to build with it: -DCOGS_DAWN_LOCAL_DIR={prefix.as_posix()}")
    except ToolError as error:
        print(f"\ndawn: FAILED: {error}", file=sys.stderr)
        return 1
    print(f"\ndawn: ok in {time.monotonic() - started:.1f}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
