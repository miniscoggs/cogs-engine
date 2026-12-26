#!/usr/bin/env python3
"""Check that verify.py's release checks fail on what they search for.

    python tools/tests/check_release_checks.py

Plants each marker in a scratch file, in more than one case, and asserts the check rejects it;
then takes each marker out of the control file and asserts the check rejects that too. Does the
same with the modules a script bundle may not hold.
"""

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from toolchain_env import ToolError  # noqa: E402
from verify import (BUNDLE_DEBUG_MARKERS, DEBUG_MARKERS, PAGE_HOOK_MARKERS,  # noqa: E402
                    check_markers_absent, check_modules_absent, is_debug_entry, is_in_debug,
                    is_in_testing, is_test_file)

PADDING = b"\x00\xff" * 64  # a marker is found among bytes that are not text


CLEAN_MODULES = ["lualib_bundle", "apps.game.src.main", "apps.game.src.view.debug",
                 "apps.game.src.view.testing", "apps.game.src.rules.test_rig", "src.main",
                 "_cogs.engine.packages.engine.src.index"]
# for each module check, modules it must reject
UNWANTED_MODULES = {
    is_test_file: ["apps.game.src.rules.move_test", "main_test", "src.rules.move_test"],
    is_in_testing: ["packages.engine.src.testing.index",
                    "_cogs.engine.packages.engine.src.testing.index"],
    is_in_debug: ["apps.game.src.debug.main", "packages.engine.src.debug.displays.state",
                  "src.debug.main", "_cogs.engine.packages.engine.src.debug.displays.state"],
    is_debug_entry: ["apps.game.src.debug.main", "src.debug.main"],
}


def rejects(unwanted, control, paths, reason, check=check_markers_absent):
    """True when the check fails with reason in its message."""
    try:
        check("planted", unwanted, control, paths)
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


def write_bundle(path, modules):
    """Writes modules in the form TypeScriptToLua gives a bundle."""
    entries = "".join(f'["{module}"] = function(...) \nreturn {{}}\n end,\n' for module in modules)
    path.write_text(f"local ____modules = {{\n{entries}}}\n", encoding="utf-8")


def check_modules(folder, is_unwanted, unwanted_modules):
    control, clean, planted = folder / "control", folder / "clean", folder / "planted"
    write_bundle(clean, CLEAN_MODULES)
    for module in unwanted_modules:
        write_bundle(control, [module])
        write_bundle(planted, [*CLEAN_MODULES, module])
        check_modules_absent("clean", is_unwanted, control, [clean])
        if not rejects(is_unwanted, control, [clean, planted], f"{planted} contains {module}",
                       check_modules_absent):
            raise ToolError(f"the check passed a bundle holding {module}")
    if not rejects(is_unwanted, clean, [clean], "to find", check_modules_absent):
        raise ToolError("the check passed with no unwanted module in its control")
    planted.write_bytes(PADDING)
    if not rejects(is_unwanted, control, [planted], "no modules", check_modules_absent):
        raise ToolError("the check passed a file that is not a bundle")


def main():
    try:
        for markers in (DEBUG_MARKERS, PAGE_HOOK_MARKERS, BUNDLE_DEBUG_MARKERS):
            with tempfile.TemporaryDirectory() as folder:
                check_markers(Path(folder), markers)
        for is_unwanted, modules in UNWANTED_MODULES.items():
            with tempfile.TemporaryDirectory() as folder:
                check_modules(Path(folder), is_unwanted, modules)
    except ToolError as error:
        print(f"\ncheck_release_checks: FAILED: {error}", file=sys.stderr)
        return 1
    print("check_release_checks: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
