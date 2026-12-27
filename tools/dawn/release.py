#!/usr/bin/env python3
"""Helpers for .github/workflows/dawn.yml and ci.yml, all reading cmake/dawn_version.cmake and
toolchains.json.

    python tools/dawn/release.py pins                  dawn_tag, emdawnwebgpu_release, emscripten_version
    python tools/dawn/release.py toolchain             msvc_major (Windows) or xcode_major (macOS)
    python tools/dawn/release.py release-tag --msvc-major N --xcode-major N
    python tools/dawn/release.py fetch-web DIR         download the hash-checked emdawnwebgpu zip
    python tools/dawn/release.py sums DIR --tag TAG --repository OWNER/REPO

Values print as name=value lines, ready to append to $GITHUB_OUTPUT. `sums` writes DIR/SHA256SUMS
for every zip in DIR and prints, as markdown, what to set in cmake/dawn_version.cmake and
toolchains.json to switch builds to the release.
"""

import argparse
import hashlib
import subprocess
import sys
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from build import (  # noqa: E402
    MACOS_TARGET,
    WINDOWS_TARGET,
    package_file_name,
    package_hash_variable,
    read_pin,
)
from toolchain_env import IS_WINDOWS, ToolError, msvc_environment  # noqa: E402


def emdawnwebgpu_asset(release):
    return f"emdawnwebgpu_pkg-{release}.zip"


def pins():
    pin = read_pin()
    return {
        "dawn_tag": pin["COGS_DAWN_TAG"],
        "emdawnwebgpu_release": pin["COGS_EMDAWNWEBGPU_RELEASE"],
        "emscripten_version": pin["COGS_EMSCRIPTEN_VERSION"],
    }


def toolchain():
    # MSVC toolsets 14.x are binary compatible, so the major is what a package depends on
    if IS_WINDOWS:
        return {"msvc_major": msvc_environment()["VCToolsVersion"].split(".")[0]}
    version_line = subprocess.run(["xcodebuild", "-version"], capture_output=True, text=True,
                                  check=True).stdout.splitlines()[0]  # eg "Xcode 16.4"
    return {"xcode_major": version_line.split()[1].split(".")[0]}


def release_tag(msvc_major, xcode_major):
    """dawn-<tag>-<toolchain key>, the key being MSVC major + Xcode major + Emscripten version."""
    pin = pins()
    key = f"msvc{msvc_major}-xcode{xcode_major}-em{pin['emscripten_version']}"
    return {"tag": f"dawn-{pin['dawn_tag']}-{key}"}


def fetch_web(directory):
    pin = read_pin()
    release = pin["COGS_EMDAWNWEBGPU_RELEASE"]
    asset = emdawnwebgpu_asset(release)
    url = f"https://github.com/google/dawn/releases/download/{release}/{asset}"
    with urllib.request.urlopen(url) as response:
        archive = response.read()
    digest = hashlib.sha256(archive).hexdigest()
    if digest != pin["COGS_EMDAWNWEBGPU_SHA256"]:
        raise ToolError(f"{asset} has SHA-256 {digest}, expected {pin['COGS_EMDAWNWEBGPU_SHA256']}")
    directory.mkdir(parents=True, exist_ok=True)
    (directory / asset).write_bytes(archive)
    return {"path": (directory / asset).as_posix()}


def sums(directory, tag, repository):
    """Writes SHA256SUMS and returns the markdown that pins the release."""
    pin = read_pin()
    expected = [package_file_name(pin["COGS_DAWN_TAG"], target)
                for target in (WINDOWS_TARGET, MACOS_TARGET)]
    expected.append(emdawnwebgpu_asset(pin["COGS_EMDAWNWEBGPU_RELEASE"]))
    missing = [name for name in expected if not (directory / name).is_file()]
    if missing:
        raise ToolError(f"missing from {directory}: {', '.join(missing)}")
    digests = {name: hashlib.sha256((directory / name).read_bytes()).hexdigest()
               for name in expected}
    (directory / "SHA256SUMS").write_text(
        "".join(f"{digest}  {name}\n" for name, digest in digests.items()), encoding="utf-8")
    pin_lines = [f'set(COGS_DAWN_RELEASE_REPOSITORY "{repository}")']
    for target, name in zip((WINDOWS_TARGET, MACOS_TARGET), expected):
        pin_lines.append(f'set({package_hash_variable(target)} "{digests[name]}")')
    return "\n".join([f"### Dawn release `{tag}`", "",
                      f'Set `dawn.release` in `toolchains.json` to `"{tag}"`, and these in '
                      "`cmake/dawn_version.cmake`:", "", "```cmake", *pin_lines,
                      "```"])


def parse_arguments():
    parser = argparse.ArgumentParser(description="Dawn release helpers for the workflows.")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("pins", help="print the pinned versions")
    commands.add_parser("toolchain", help="print this host's toolchain major version")
    tag_parser = commands.add_parser("release-tag", help="print the release tag")
    tag_parser.add_argument("--msvc-major", required=True)
    tag_parser.add_argument("--xcode-major", required=True)
    web_parser = commands.add_parser("fetch-web", help="download the emdawnwebgpu package")
    web_parser.add_argument("directory", type=Path)
    sums_parser = commands.add_parser("sums", help="write SHA256SUMS and print the pins")
    sums_parser.add_argument("directory", type=Path)
    sums_parser.add_argument("--tag", required=True)
    sums_parser.add_argument("--repository", required=True)
    return parser.parse_args()


def main():
    arguments = parse_arguments()
    try:
        if arguments.command == "sums":
            print(sums(arguments.directory, arguments.tag, arguments.repository))
            return 0
        values = {
            "pins": pins,
            "toolchain": toolchain,
            "release-tag": lambda: release_tag(arguments.msvc_major, arguments.xcode_major),
            "fetch-web": lambda: fetch_web(arguments.directory),
        }[arguments.command]()
    except (ToolError, OSError, subprocess.CalledProcessError) as error:
        print(f"release: FAILED: {error}", file=sys.stderr)
        return 1
    for name, value in values.items():
        print(f"{name}={value}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
