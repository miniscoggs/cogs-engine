#!/usr/bin/env python3
"""Check that verify.py's release checks fail on what they search for.

    python tools/tests/check_release_checks.py

Plants each marker in a scratch file, in more than one case, and asserts the check rejects it;
then takes each marker out of the control file and asserts the check rejects that too.
"""

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from toolchain_env import ToolError  # noqa: E402
from verify import DEBUG_MARKERS, PAGE_HOOK_MARKERS, check_markers_absent  # noqa: E402

PADDING = b"\x00\xff" * 64  # a marker is found among bytes that are not text


def rejects(markers, control, paths, reason):
    """True when the check fails with reason in its message."""
    try:
        check_markers_absent("planted", markers, control, paths)
    except ToolError as error:
        return reason in str(error)
    return False


def check_markers(folder, markers):
    control, clean, planted = folder / "control", folder / "clean", folder / "planted"
    control.write_bytes(PADDING.join(markers))
    clean.write_bytes(PADDING)
    check_markers_absent("clean", markers, control, [clean])
    for marker in markers:
        for text in (marker, marker.upper()):
            planted.write_bytes(PADDING + text + PADDING)
            if not rejects(markers, control, [clean, planted], f"{planted} contains"):
                raise ToolError(f"the check passed a file holding {text}")
        planted.write_bytes(PADDING.join(other for other in markers if other != marker))
        if not rejects(markers, planted, [clean], "to find"):
            raise ToolError(f"the check passed with no {marker} in its control")
    if not rejects(markers, control, [folder / "missing"], "cannot read"):
        raise ToolError("the check passed a file that does not exist")


def main():
    try:
        for markers in (DEBUG_MARKERS, PAGE_HOOK_MARKERS):
            with tempfile.TemporaryDirectory() as folder:
                check_markers(Path(folder), markers)
    except ToolError as error:
        print(f"\ncheck_release_checks: FAILED: {error}", file=sys.stderr)
        return 1
    print("check_release_checks: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
