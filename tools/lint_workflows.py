#!/usr/bin/env python3
"""Lint the GitHub Actions workflows with the pinned actionlint.

    python tools/lint_workflows.py

Downloads rhysd/actionlint's release binary for this host into .cache/tools/ once, checks its
SHA-256, and runs it over .github/workflows/ here and in templates/game. tools/verify.py --full runs this.
"""

import hashlib
import io
import platform
import subprocess
import sys
import tarfile
import urllib.request
import zipfile
from pathlib import Path

from build_paths import cache_dir
from toolchain_env import IS_WINDOWS, ToolError

REPO_ROOT = Path(__file__).resolve().parent.parent
ACTIONLINT_VERSION = "1.7.12"
# from the release's actionlint_1.7.12_checksums.txt
ACTIONLINT_SHA256 = {
    "windows_amd64": "6e7241b51e6817ea6a047693d8e6fed13b31819c9a0dd6c5a726e1592d22f6e9",
    "darwin_amd64": "5b44c3bc2255115c9b69e30efc0fecdf498fdb63c5d58e17084fd5f16324c644",
    "darwin_arm64": "aba9ced2dee8d27fecca3dc7feb1a7f9a52caefa1eb46f3271ea66b6e0e6953f",
    "linux_amd64": "8aca8db96f1b94770f1b0d72b6dddcb1ebb8123cb3712530b08cc387b349a3d8",
}
TOOLS_DIR = cache_dir() / "tools" / f"actionlint-{ACTIONLINT_VERSION}"
WORKFLOW_DIRS = [root / ".github" / "workflows"
                 for root in (REPO_ROOT, REPO_ROOT / "templates" / "game")]


def host_asset():
    system = {"Windows": "windows", "Darwin": "darwin", "Linux": "linux"}.get(platform.system())
    machine = {"amd64": "amd64", "x86_64": "amd64", "arm64": "arm64", "aarch64": "arm64"}.get(
        platform.machine().lower())
    target = f"{system}_{machine}"
    if target not in ACTIONLINT_SHA256:
        raise ToolError(f"no pinned actionlint for {platform.system()} {platform.machine()}")
    extension = "zip" if system == "windows" else "tar.gz"
    return target, f"actionlint_{ACTIONLINT_VERSION}_{target}.{extension}"


def fetch_actionlint():
    """Returns the path of the pinned actionlint, downloading it first if needed."""
    executable = TOOLS_DIR / ("actionlint.exe" if IS_WINDOWS else "actionlint")
    if executable.is_file():
        return executable
    target, asset = host_asset()
    url = f"https://github.com/rhysd/actionlint/releases/download/v{ACTIONLINT_VERSION}/{asset}"
    print(f"== actionlint: downloading {url}", flush=True)
    with urllib.request.urlopen(url) as response:
        archive = response.read()
    digest = hashlib.sha256(archive).hexdigest()
    if digest != ACTIONLINT_SHA256[target]:
        raise ToolError(f"{asset} has SHA-256 {digest}, expected {ACTIONLINT_SHA256[target]}")
    TOOLS_DIR.mkdir(parents=True, exist_ok=True)
    if asset.endswith(".zip"):
        with zipfile.ZipFile(io.BytesIO(archive)) as package:
            executable.write_bytes(package.read(executable.name))
    else:
        with tarfile.open(fileobj=io.BytesIO(archive), mode="r:gz") as package:
            executable.write_bytes(package.extractfile(executable.name).read())
        executable.chmod(0o755)
    return executable


def lint():
    workflows = []
    for folder in WORKFLOW_DIRS:
        found = sorted(folder.glob("*.yml"))
        if not found:
            raise ToolError(f"no workflows found in {folder}")
        workflows += found
    command = [str(fetch_actionlint()), *[str(path) for path in workflows]]
    print(f"== actionlint: {' '.join(path.relative_to(REPO_ROOT).as_posix() for path in workflows)}", flush=True)
    if subprocess.run(command, cwd=REPO_ROOT).returncode != 0:
        raise ToolError("actionlint reported errors")
    print("== actionlint: ok", flush=True)


def main():
    try:
        lint()
    except ToolError as error:
        print(f"\nlint_workflows: FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
