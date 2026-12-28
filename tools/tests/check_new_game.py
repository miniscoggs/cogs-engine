#!/usr/bin/env python3
"""Test tools/make_game_repo.py --new, and type-check and lint the game it writes.

    python tools/tests/check_new_game.py

verify.py's script checks run it, so that a mistake in templates/starter fails without a build.
sample_rehearsal.py builds the same game and runs its tests.
"""

import re
import shutil
import subprocess
import sys
import tempfile
import tomllib
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from build_paths import REPO_ROOT  # noqa: E402
from make_game_repo import oldest_cli  # noqa: E402
from toolchain_env import IS_WINDOWS  # noqa: E402
from verify import engine_version  # noqa: E402

MAKE_GAME_REPO = REPO_ROOT / "tools" / "make_game_repo.py"
NODE_MODULES = REPO_ROOT / "node_modules"
# a placeholder left over, but not a workflow's ${{ expression }}, or the demo's name
LEFT_OVER_PATTERN = re.compile(r"(?<!\$)\{\{|cog_catcher|cog catcher", re.IGNORECASE)
AWKWARD_TITLE = 'Tom\'s "D\u00e9j\u00e0" \\ {{name}}'


def link_engine(game_dir):
    """Makes .cogs/engine lead to this repository, as configuring the game does."""
    link = game_dir / ".cogs" / "engine"
    link.parent.mkdir()
    if IS_WINDOWS:  # a junction needs no privilege
        subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(REPO_ROOT)], check=True,
                       capture_output=True)
    else:
        link.symlink_to(REPO_ROOT, target_is_directory=True)


class NewGameTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.out = Path(folder.name).resolve() / "game"

    def make(self, *arguments):
        return subprocess.run([sys.executable, str(MAKE_GAME_REPO), *arguments, "--out",
                               str(self.out)], capture_output=True, text=True)

    def make_new(self, *arguments):
        completed = self.make("--new", *arguments)
        self.assertEqual(completed.returncode, 0, completed.stderr)

    def refuse(self, exit_code, reason, *arguments):
        completed = self.make(*arguments)
        self.assertEqual(completed.returncode, exit_code, completed.stderr)
        self.assertIn(reason, completed.stderr)

    def read(self, path):
        return (self.out / path).read_text(encoding="utf-8")

    def test_fills_in_the_placeholders(self):
        self.make_new("--name", "space_race2")
        settings = tomllib.loads(self.read("engine.toml"))
        self.assertEqual(settings["game"], {"name": "space_race2", "title": "Space Race2"})
        self.assertEqual(settings["engine"], {"version": engine_version()})
        self.assertEqual(list(settings["targets"]), ["windows", "macos", "web"])
        self.assertIn('id: "space_race2"', self.read("src/main.ts"))
        self.assertIn('title: "Space Race2"', self.read("src/main.ts"))
        self.assertIn(f'COGS_CLI_VERSION: "{oldest_cli()}"', self.read(".github/workflows/ci.yml"))
        self.assertFalse((self.out / ".git").exists())
        for path in self.out.rglob("*"):
            if path.is_file() and path.suffix != ".png":
                self.assertIsNone(LEFT_OVER_PATTERN.search(path.read_text(encoding="utf-8")), path)

    def test_passes_the_type_check_and_the_lint(self):
        self.make_new("--name", "my_game", "--title", AWKWARD_TITLE)
        self.assertEqual(tomllib.loads(self.read("engine.toml"))["game"]["title"], AWKWARD_TITLE)
        link_engine(self.out)
        # what the CTest tests <name>_typecheck and <name>_lint run (cmake/cogs_game.cmake)
        for tool in (["typescript/bin/tsc", "--noEmit", "-p", "tsconfig.json"],
                     ["eslint/bin/eslint.js", "--max-warnings", "0", "src"]):
            with self.subTest(tool[0]):
                completed = subprocess.run(
                    [shutil.which("node"), str(NODE_MODULES / tool[0]), *tool[1:]], cwd=self.out,
                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8")
                self.assertEqual(completed.returncode, 0,
                                 f"templates/starter, as a game:\n{completed.stdout}")

    def test_refuses_bad_names_and_titles(self):
        for name in ("Space", "2048", "my-game", "my game", "", "my_game\n"):
            with self.subTest(name):
                self.refuse(1, "must be lower-case letters", "--new", "--name", name)
        for name in ("test", "all", "clean", "help", "install", "scripts"):
            with self.subTest(name):
                self.refuse(1, "is a name the build uses itself", "--new", "--name", name)
        for name in ("cogs_core", "cogs_headless"):
            with self.subTest(name):
                self.refuse(1, "must not start with cogs_", "--new", "--name", name)
        for title in ("", " ", "two\nlines"):
            with self.subTest(title):
                self.refuse(1, "must be one line of text", "--new", "--name", "game", "--title",
                            title)
        self.assertFalse(self.out.exists())

    def test_refuses_a_folder_that_is_not_empty(self):
        self.out.mkdir()
        (self.out / "notes.txt").write_text("mine", encoding="utf-8")
        self.refuse(1, "is not an empty folder", "--new", "--name", "game")
        self.assertEqual([path.name for path in self.out.iterdir()], ["notes.txt"])

    def test_refuses_options_that_do_not_go_together(self):
        self.refuse(2, "not allowed with", "--new", "--name", "game", "--game", "apps/demo")
        self.refuse(2, "--new needs --name", "--new")
        self.refuse(2, "only for --new", "--game", "apps/demo", "--name", "game")
        self.refuse(2, "is required", "--name", "game")


if __name__ == "__main__":
    unittest.main()
