#!/usr/bin/env python3
"""Check that verify.py's release checks fail on what they search for.

    python tools/tests/check_release_checks.py

Plants each marker in a scratch file, in more than one case, and asserts the check rejects it;
then takes each marker out of the control file and asserts the check rejects that too. Does the
same with the modules a script bundle may not hold, and takes away in turn each marker and module a
diagnostic build must have. Last it plants a folder's path in a staged game, in each form it may take.
"""

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from toolchain_env import ToolError  # noqa: E402
from verify import (BUNDLE_DEBUG_MARKERS, CRASH_MARKERS, DEBUG_MARKERS, DISPLAY_MARKERS,  # noqa: E402
                    PAGE_HOOK_MARKERS, TOOL_MARKERS, check_markers_absent, check_markers_present,
                    check_module_present, check_modules_absent, check_no_private_paths, dev_commands, is_debug_entry,
                    is_debug_tool, is_display_entry, is_in_debug, is_in_testing, is_test_file)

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
    is_debug_tool: ["packages.engine.src.debug.tools.edit", "src.debug.actions",
                    "_cogs.engine.packages.engine.src.debug.dev.auto_report"],
}
# what a diagnostic build's bundle may hold of debug code
DISPLAY_MODULES = ["src.debug.displays", "src.debug.displays.cogs",
                   "packages.engine.src.debug.commands", "packages.engine.src.debug.displays.state",
                   "tests.fixtures.debug_tools.src.main"]
LISTED = ("cogs-debug: > list (display): lists every command\n"
          "cogs-debug: > goto (dev): goes to a screen\n"
          "cogs-debug: > note (display): prints (dev): text\n")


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


def check_diagnostic(folder):
    bundle, binary = folder / "bundle", folder / "binary"
    write_bundle(bundle, [*CLEAN_MODULES, *DISPLAY_MODULES])
    control = folder / "control"
    write_bundle(control, ["src.debug.tools.spawn"])
    check_modules_absent("displays", is_debug_tool, control, [bundle])
    check_module_present("displays", is_display_entry, "the entry", bundle)
    write_bundle(bundle, [*CLEAN_MODULES, "src.debug.displays.cogs"])
    try:
        check_module_present("planted", is_display_entry, "the entry", bundle)
    except ToolError:
        pass
    else:
        raise ToolError("the check passed a bundle with no display entry")

    binary.write_bytes(PADDING.join(DISPLAY_MARKERS))
    check_markers_present("displays", DISPLAY_MARKERS, binary)
    for marker in DISPLAY_MARKERS:
        binary.write_bytes(PADDING.join(other for other in DISPLAY_MARKERS if other != marker))
        try:
            check_markers_present("planted", DISPLAY_MARKERS, binary)
        except ToolError:
            continue
        raise ToolError(f"the check passed a file without {marker}")

    if dev_commands(LISTED) != ["goto"]:
        raise ToolError(f"found the dev commands {dev_commands(LISTED)}, not goto")


def check_private_paths(folder):
    staged = folder / "staged"
    staged.mkdir()
    private = Path("C:/Users/Someone/game")
    (staged / "clean").write_bytes(PADDING + b"C:/Users/Someone/other")
    (staged / "library.dll").write_bytes(str(private).encode())
    check_no_private_paths("clean", staged, [private])
    planted = staged / "planted"
    for text in ("C:/Users/Someone/game/a.cpp", "c:\\users\\someone\\GAME\\a.cpp",
                 "C:\\\\Users\\\\Someone\\\\game\\\\a.cpp"):
        for encoding in ("utf-8", "utf-16-le"):
            planted.write_bytes(PADDING + text.encode(encoding) + PADDING)
            try:
                check_no_private_paths("planted", staged, [private])
            except ToolError:
                continue
            raise ToolError(f"the check passed a file holding {text} as {encoding}")


def main():
    try:
        for markers in (DEBUG_MARKERS, PAGE_HOOK_MARKERS, BUNDLE_DEBUG_MARKERS, TOOL_MARKERS,
                        CRASH_MARKERS):
            with tempfile.TemporaryDirectory() as folder:
                check_markers(Path(folder), markers)
        for is_unwanted, modules in UNWANTED_MODULES.items():
            with tempfile.TemporaryDirectory() as folder:
                check_modules(Path(folder), is_unwanted, modules)
        with tempfile.TemporaryDirectory() as folder:
            check_diagnostic(Path(folder))
        with tempfile.TemporaryDirectory() as folder:
            check_private_paths(Path(folder))
    except ToolError as error:
        print(f"\ncheck_release_checks: FAILED: {error}", file=sys.stderr)
        return 1
    print("check_release_checks: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
