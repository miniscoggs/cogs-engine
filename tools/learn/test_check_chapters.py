#!/usr/bin/env python3
"""Tests for check_chapters.py against the fixture guide in tests/fixtures/learn/.

    python -m unittest discover -s tools/learn

Each test copies the fixture guide, which passes, breaks one rule and expects that problem.
"""

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from check_chapters import REPO_ROOT, Checker  # noqa: E402

FIXTURE_DIR = REPO_ROOT / "tests" / "fixtures" / "learn"
CHECKER = Path(__file__).resolve().parent / "check_chapters.py"
URL = "https://docs.python.org/3/library/re.html"


class CheckChaptersTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.learn_dir = Path(temporary.name) / "learn"
        shutil.copytree(FIXTURE_DIR, self.learn_dir)

    def edit(self, relative_path, old, new):
        path = self.learn_dir / relative_path
        text = path.read_text(encoding="utf-8")
        self.assertIn(old, text, f"the fixture {relative_path} has changed")
        path.write_text(text.replace(old, new, 1), encoding="utf-8")

    def write(self, relative_path, text):
        (self.learn_dir / relative_path).write_text(text, encoding="utf-8")

    def problems(self, briefs=None, chapters=None):
        checker = Checker(self.learn_dir, REPO_ROOT)
        checker.run(briefs, chapters)
        return checker.problems

    def assert_problem(self, text, briefs=None, chapters=None):
        problems = self.problems(briefs, chapters)
        self.assertTrue(any(text in problem for problem in problems),
                        f"expected a problem containing {text!r}, got {problems}")

    def test_the_fixture_guide_passes_whole_and_by_id(self):
        self.assertEqual(self.problems(), [])
        self.assertEqual(self.problems(["00", "01"], ["00", "01"]), [])

    def test_an_id_not_in_the_outline_fails(self):
        self.assert_problem("07: not a chapter in the outline", chapters=["07"])

    def test_a_requested_brief_or_chapter_that_is_missing_fails(self):
        self.assert_problem("02-beta.md: missing", briefs=["02"])
        self.assert_problem("02-beta.md: missing", chapters=["02"])

    # briefs

    def test_a_missing_brief_section_fails(self):
        self.edit("briefs/01-alpha.md", "## Analogies\n", "")
        self.assert_problem("## sections are", briefs=["01"])

    def test_brief_sections_out_of_order_fail(self):
        self.edit("briefs/01-alpha.md", "## Analogies", "## Glossary terms!")
        self.edit("briefs/01-alpha.md", "## Glossary terms\n", "## Analogies\n")
        self.edit("briefs/01-alpha.md", "## Glossary terms!", "## Glossary terms")
        self.assert_problem("in that order", briefs=["01"])

    def test_numbered_brief_headings_are_accepted(self):
        self.edit("briefs/01-alpha.md", "## Tier and why", "## 1. Tier and why")
        self.assertEqual(self.problems(["01"]), [])

    def test_a_brief_naming_no_tier_fails(self):
        self.edit("briefs/01-alpha.md", "- Brief: one idea", "- Short: one idea")
        self.assert_problem("names no tier", briefs=["01"])

    def test_a_tier_more_than_one_step_from_the_outline_fails(self):
        self.edit("briefs/01-alpha.md", "- Brief: one idea", "- Deep: one idea")
        self.assert_problem("more than one step", briefs=["01"])

    def test_a_decision_without_an_example_url_fails(self):
        self.edit("briefs/01-alpha.md", f"Python's re module: {URL} |", "Python's re module |")
        self.assert_problem("decision 'Rules from the outline' has no example URL", briefs=["01"])

    def test_a_brief_without_a_decisions_table_fails_except_the_map(self):
        self.edit("briefs/01-alpha.md", "| Rules from the outline", "Rules from the outline")
        self.assert_problem("has no table rows", briefs=["01"])

    def test_a_verified_source_without_a_url_fails(self):
        self.edit("briefs/01-alpha.md", f"{URL} \u00b7", "the re docs \u00b7")
        self.assert_problem("verified source without a URL", briefs=["01"])

    def test_a_url_missing_from_the_verified_sources_fails(self):
        self.edit("briefs/01-alpha.md", "- A linter for prose",
                  "- A linter for prose (https://example.com/lint)")
        self.assert_problem("https://example.com/lint is not listed", briefs=["01"])

    # chapters

    def test_a_chapter_without_its_brief_fails(self):
        (self.learn_dir / "briefs" / "01-alpha.md").unlink()
        self.assert_problem("has no brief", chapters=["01"])

    def test_a_second_title_fails(self):
        self.edit("01-alpha.md", "## Sources", "# Sources")
        self.assert_problem("exactly one # title", chapters=["01"])

    def test_a_template_section_missing_fails(self):
        self.edit("01-alpha.md", "## What this makes easier and harder later\n", "")
        self.assert_problem("## sections are", chapters=["01"])

    def test_try_it_is_optional_only_at_the_brief_tier(self):
        self.edit("01-alpha.md", "## Sources", "## Try it\n\nBreak a rule and run it.\n\n## Sources")
        self.assertEqual(self.problems(chapters=["01"]), [])
        self.edit("briefs/01-alpha.md", "- Brief: one idea", "- Standard: one idea")
        self.edit("01-alpha.md", "## Try it\n", "")
        self.assert_problem("## sections are", chapters=["01"])

    def test_a_word_count_outside_the_tier_fails(self):
        self.write("00-map.md", "# The map\n\n![shot](img/00-shot.png)\n\n*Too short.*\n")
        self.assert_problem("outside the Brief tier's 20-200", chapters=["00"])

    def test_words_in_code_and_link_targets_do_not_count(self):
        many_words = " ".join(["word"] * 300)
        self.edit("01-alpha.md", "#!/usr/bin/env python3", f"# {many_words}")
        self.assertEqual(self.problems(chapters=["01"]), [])

    def test_too_few_images_fails(self):
        self.edit("briefs/01-alpha.md", "- Brief: one idea", "- Standard: one idea")
        self.edit("01-alpha.md", "## Sources", "## Try it\n\nBreak a rule.\n\n## Sources")
        self.assert_problem("1 images, the Standard tier needs at least 2", chapters=["01"])

    def test_a_missing_image_fails(self):
        self.edit("01-alpha.md", "img/01-flow.svg", "img/01-gone.svg")
        self.assert_problem("image img/01-gone.svg does not exist", chapters=["01"])

    def test_an_image_without_an_italic_caption_fails(self):
        self.edit("01-alpha.md", "*The outline feeds the checker, which reports problems.*",
                  "The outline feeds the checker.")
        self.assert_problem("has no italic caption", chapters=["01"])

    def test_a_chapter_without_a_decisions_table_fails(self):
        self.edit("01-alpha.md", "| Rules from the outline", "Rules from the outline")
        self.assert_problem("'Decisions' has no table", chapters=["01"])

    def test_the_map_needs_no_template_sections_or_decisions(self):
        self.assertEqual(self.problems(chapters=["00"]), [])

    def test_a_url_not_in_the_brief_fails(self):
        self.edit("01-alpha.md", f"[Python's re module]({URL})",
                  "[Python's re module](https://example.com/re)")
        self.assert_problem("links https://example.com/re, which is not in its brief",
                            chapters=["01"])

    def test_a_broken_relative_link_fails(self):
        self.edit("01-alpha.md", "(00-map.md)", "(00-gone.md)")
        self.assert_problem("link 00-gone.md does not resolve", chapters=["01"])

    def test_a_code_fence_without_a_language_fails(self):
        self.edit("01-alpha.md", "```python", "```")
        self.assert_problem("has no language", chapters=["01"])

    def test_an_excerpt_without_a_caption_fails(self):
        self.edit("01-alpha.md", "`tools/learn/check_chapters.py:1-3`", "The top of the file.")
        self.assert_problem("has no `path:line` caption", chapters=["01"])

    def test_a_caption_naming_a_missing_file_fails(self):
        self.edit("01-alpha.md", "`tools/learn/check_chapters.py:1-3`", "`tools/learn/gone.py:1-3`")
        self.assert_problem("names a file that does not exist", chapters=["01"])

    def test_a_caption_past_the_end_of_the_file_fails(self):
        self.edit("01-alpha.md", "check_chapters.py:1-3`", "check_chapters.py:1-99999`")
        self.assert_problem("is outside the file's", chapters=["01"])

    def test_an_excerpt_over_25_lines_fails(self):
        self.edit("01-alpha.md", "#!/usr/bin/env python3\n", "x = 1\n" * 26)
        self.assert_problem("more than 25", chapters=["01"])

    # SVGs

    def test_svg_rules(self):
        cases = {
            "<svg": "not valid XML",
            '<svg xmlns="http://www.w3.org/2000/svg"/>': "has no viewBox",
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 8 8" width="800"/>':
                "has a fixed width",
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 8 8"><script/></svg>':
                "contains <script>",
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 8 8"><image/></svg>':
                "contains <image>",
            '<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
            'viewBox="0 0 8 8"><use xlink:href="other.svg#a"/></svg>': "has an external href",
        }
        for text, problem in cases.items():
            with self.subTest(problem=problem):
                self.write("img/01-flow.svg", text)
                self.assert_problem(problem)

    def test_only_the_svgs_a_chapter_uses_are_checked_by_id(self):
        self.write("img/99-unused.svg", "<svg")
        self.assertEqual(self.problems(chapters=["01"]), [])
        self.assert_problem("99-unused.svg: not valid XML")

    def test_the_command_line_exits_0_on_the_fixture_and_1_on_a_problem(self):
        command = [sys.executable, str(CHECKER), "--learn-dir", str(self.learn_dir)]
        self.assertEqual(subprocess.run(command, capture_output=True).returncode, 0)
        self.edit("01-alpha.md", "```python", "```")
        self.assertEqual(subprocess.run(command + ["--chapters", "1"],
                                        capture_output=True).returncode, 1)


if __name__ == "__main__":
    unittest.main()
