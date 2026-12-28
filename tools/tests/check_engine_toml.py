#!/usr/bin/env python3
"""Test tools/read_engine_toml.py, which verify.py's script checks run.

    python tools/tests/check_engine_toml.py
"""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

READER = Path(__file__).resolve().parent.parent / "read_engine_toml.py"
GOOD = """\
[game]
name = "cog_catcher"
title = "Cog Catcher: d\u00e9j\u00e0 vu"

[engine]
version = "0.0.1"
modules = ["ui"]

[targets.windows]
debug = "flag"
displays = ["perf", "script"]

[targets.web]
"""
# what is replaced in GOOD, with what, and what the error must then say
REJECTED = {
    "unknown table": ("[game]", "[extra]\n[game]", "top level: unknown key 'extra'"),
    "unknown game key": ("title =", "icon = 1\ntitle =", "[game]: unknown key 'icon'"),
    "unknown target key": ("debug =", "speed = 1\ndebug =",
                           "[targets.windows]: unknown key 'speed'"),
    "unknown module": ('["ui"]', '["ui", "physics"]', "[engine] modules: unknown 'physics'"),
    "unknown target": ("[targets.web]", "[targets.linux]", "[targets]: unknown key 'linux'"),
    "unknown display": ('"perf"', '"tools"', "[targets.windows] displays: unknown 'tools'"),
    "unknown debug choice": ('"flag"', '"always"', "[targets.windows] debug: unknown 'always'"),
    "bad name": ("cog_catcher", "Cog-Catcher", "[game] name: 'Cog-Catcher' must be"),
    "name of a CMake target": ("cog_catcher", "test", "[game] name: 'test' is a name the build uses"),
    "name of a build folder": ("cog_catcher", "scripts",
                               "[game] name: 'scripts' is a name the build uses"),
    "name of an engine target": ("cog_catcher", "cogs_core",
                                 "[game] name: 'cogs_core' must not start with cogs_"),
    "missing title": ("title =", "#", "[game] title: is missing"),
    "version range": ('"0.0.1"', '"^0.0.1"', "[engine] version: '^0.0.1' must be one version"),
    "version of two numbers": ('"0.0.1"', '"0.1"', "[engine] version: '0.1' must be one version"),
    "version not text": ('"0.0.1"', "1", "[engine] version: must be text"),
    "modules not a list": ('["ui"]', '"ui"', "[engine] modules: must be a list"),
    "target not a table": ("[targets.web]", "[targets]\nweb = 1",
                           "[targets.web]: must be a table"),
    "not TOML": ("[game]", "[game", "is not TOML"),
}


class EngineTomlTest(unittest.TestCase):
    def read(self, text, target="windows"):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "engine.toml"
            path.write_text(text, encoding="utf-8")
            return subprocess.run([sys.executable, str(READER), str(path), "--target", target],
                                  capture_output=True, text=True)

    def test_prints_the_settings_of_the_target(self):
        completed = self.read(GOOD)
        self.assertEqual(completed.returncode, 0, completed.stderr)
        self.assertEqual(json.loads(completed.stdout), {
            "name": "cog_catcher", "title": "Cog Catcher: d\u00e9j\u00e0 vu", "version": "0.0.1",
            "modules": ["ui"], "debug": "flag", "displays": ["perf", "script"]})

    def test_fills_in_the_defaults(self):
        completed = self.read(GOOD.replace('modules = ["ui"]\n', ""), "web")
        self.assertEqual(completed.returncode, 0, completed.stderr)
        settings = json.loads(completed.stdout)
        self.assertEqual((settings["modules"], settings["debug"], settings["displays"]),
                         ([], "none", ["perf", "view", "assets", "script"]))

    def test_rejects_a_target_with_no_table(self):
        completed = self.read(GOOD, "macos")
        self.assertEqual(completed.returncode, 1)
        self.assertIn("engine.toml: [targets.macos]: is missing", completed.stderr)

    def test_rejects_what_the_schema_does_not_allow(self):
        for name, (found, replacement, reason) in REJECTED.items():
            with self.subTest(name):
                self.assertIn(found, GOOD)
                completed = self.read(GOOD.replace(found, replacement, 1))
                self.assertEqual(completed.returncode, 1)
                self.assertIn(f"engine.toml: {reason}", completed.stderr)
                self.assertEqual(completed.stdout, "")


if __name__ == "__main__":
    unittest.main()
