#!/usr/bin/env python3
"""Test tools/tests/game_checks.py, which verify.py's script checks run.

    python tools/tests/check_game_checks.py
"""

import unittest

from game_checks import names_folder


class NamesFolderTest(unittest.TestCase):
    def test_finds_a_folder_however_it_is_written(self):
        for content, folder in (
                ('"sources":["/home/me/game/src/main.ts"]', "/home/me/game"),
                ("c:\\work\\game\\src", "c:/work/game"),
                ("c:\\\\work\\\\game\\\\src", "c:/work/game"),  # as JSON escapes it
                ('["home.me.game.src.main"]', "home/me/game"),
                ("in /root", "/root")):
            with self.subTest(content):
                self.assertTrue(names_folder(content, folder))

    def test_passes_over_names_that_only_look_like_it(self):
        for content, folder in (
                ('"../src/ui/root.ts"', "/root"),
                ("instance.root = node", "/root"),
                ("get().root", "/root"),
                ("/home/me/game2/src", "/home/me/game"),
                ("/home/me/game-old", "/home/me/game")):
            with self.subTest(content):
                self.assertFalse(names_folder(content, folder))


if __name__ == "__main__":
    unittest.main()
