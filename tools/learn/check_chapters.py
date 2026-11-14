#!/usr/bin/env python3
"""Check the learning guide's briefs, chapters and diagrams against docs/learn/OUTLINE.md.

    python tools/learn/check_chapters.py                     everything that exists
    python tools/learn/check_chapters.py --briefs 01 02      those briefs only
    python tools/learn/check_chapters.py --chapters 03       that chapter and the SVGs it uses

Briefs: the outline's nine brief sections in order, a tier within one step of the outline's,
every Decisions row and every Verified sources item carrying a URL, and every URL in the brief
listed under Verified sources. Chapters: one # title, the template's ## sections in order (Try it
may be dropped at the Brief tier), a word count in the tier's range, the tier's minimum images,
images that exist with an italic caption under each, a Decisions table, only URLs from the brief,
relative links that resolve, a language on every code fence, and every excerpt in How Cogs does
it captioned `path:line` or `path:start-end` with a path and lines that exist (at most 25 lines).
Chapter 00, the map, has no template sections or Decisions table to check. SVGs: valid XML with a
viewBox, no fixed width, and no <script>, <image> or external href.

Tiers, sections and chapter files are read from the outline, so the checker follows it.
"""

import argparse
import re
import sys
import xml.etree.ElementTree as ElementTree
from dataclasses import dataclass, field
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
LEARN_DIR = REPO_ROOT / "docs" / "learn"

MAP_CHAPTER = "00"  # the map: no template sections, no decisions
TRY_IT_SECTION = "Try it"
BRIEF_TIER = "Brief"  # the tier that may drop Try it
DECISIONS_SECTION = "Decisions"
HOW_SECTION = "How Cogs does it"
BRIEF_TIER_SECTION = "Tier and why"
BRIEF_DECISIONS_SECTION = "Decisions table, filled"
BRIEF_SOURCES_SECTION = "Verified sources"
MAX_EXCERPT_LINES = 25

URL_PATTERN = re.compile(r"https?://[^\s<>()\[\]`\"']+")
HEADING_PATTERN = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$")
FENCE_PATTERN = re.compile(r"^\s*(```+|~~~+)\s*(\S*)")
NUMBERED_BOLD_ITEM = re.compile(r"^\d+\.\s+\*\*(.+?)\*\*")
TIER_ROW = re.compile(r"^\|\s*(\w+)\s*\|\s*([\d,]+)\s*[-\u2013]\s*([\d,]+)\s*\|\s*(\d+)\s*\|")
CHAPTER_ROW = re.compile(r"^\|\s*(\d\d)\s*\|\s*`([^`]+)`\s*\|[^|]*\|\s*(\w+)\s*\|")
IMAGE_PATTERN = re.compile(r"!\[[^\]]*\]\(([^)\s]+)[^)]*\)")
LINK_PATTERN = re.compile(r"(?<!!)\[[^\]]*\]\(([^)\s]+)[^)]*\)")
CAPTION_PATTERN = re.compile(r"`([\w./-]+):(\d+)(?:-(\d+))?`")
LIST_ITEM = re.compile(r"^\s*(?:[-*+]|\d+\.)\s+")
TABLE_SEPARATOR = re.compile(r"^\|?\s*:?-{3,}:?\s*(\|\s*:?-{3,}:?\s*)*\|?\s*$")
WORD_PATTERN = re.compile(r"\w")


@dataclass
class Tier:
    name: str
    min_words: int
    max_words: int
    min_images: int


@dataclass
class Outline:
    tiers: list  # of Tier, shallowest first
    chapter_sections: list
    brief_sections: list
    chapters: dict  # id -> (file name, default tier name)

    def tier(self, name):
        return next((tier for tier in self.tiers if tier.name == name), None)

    def tier_index(self, name):
        return [tier.name for tier in self.tiers].index(name)


@dataclass
class CodeBlock:
    start: int  # line index of the opening fence
    end: int  # line index of the closing fence
    language: str


@dataclass
class Markdown:
    """A markdown file split into what the checks need, with fenced code kept apart."""

    lines: list
    prose: list = field(default_factory=list)  # lines outside code fences, others blanked
    code_blocks: list = field(default_factory=list)
    headings: list = field(default_factory=list)  # (level, text, line index)

    @classmethod
    def parse(cls, text):
        markdown = cls(text.splitlines())
        open_block = None
        for index, line in enumerate(markdown.lines):
            fence = FENCE_PATTERN.match(line)
            if open_block is not None:
                markdown.prose.append("")
                if fence and line.strip().startswith(open_block[1]):
                    markdown.code_blocks.append(CodeBlock(open_block[0], index, open_block[2]))
                    open_block = None
                continue
            if fence:
                open_block = (index, fence.group(1), fence.group(2))
                markdown.prose.append("")
                continue
            markdown.prose.append(line)
            heading = HEADING_PATTERN.match(line)
            if heading:
                markdown.headings.append((len(heading.group(1)), heading.group(2), index))
        if open_block is not None:
            markdown.code_blocks.append(CodeBlock(open_block[0], len(markdown.lines), "?"))
        return markdown

    def section_names(self):
        return [text for level, text, _ in self.headings if level == 2]

    def section(self, name):
        """The prose lines of the ## section called name, up to the next # or ## heading."""
        start = None
        for level, text, index in self.headings:
            if start is not None and level <= 2:
                return self.prose[start:index]
            if level == 2 and normalise(text) == normalise(name):
                start = index + 1
        return self.prose[start:] if start is not None else None

    def section_of_line(self, line_index):
        current = None
        for level, text, index in self.headings:
            if index > line_index:
                break
            if level <= 2:
                current = text if level == 2 else None
        return current


def normalise(heading):
    """Compares headings without numbering, emphasis, case or spacing."""
    heading = re.sub(r"^\d+[.)]\s*", "", heading.strip())
    return " ".join(heading.replace("*", "").replace("_", " ").lower().split())


def urls_in(lines):
    return {url.rstrip(".,;:!?").rstrip("/") for line in lines for url in URL_PATTERN.findall(line)}


def parse_number(text):
    return int(text.replace(",", ""))


def section_lines(text, heading):
    """Lines under a ## heading of the outline, up to the next ## heading."""
    lines = text.splitlines()
    try:
        start = lines.index(f"## {heading}") + 1
    except ValueError:
        return []
    end = next((index for index in range(start, len(lines)) if lines[index].startswith("## ")),
               len(lines))
    return lines[start:end]


def read_outline(learn_dir):
    text = (learn_dir / "OUTLINE.md").read_text(encoding="utf-8")
    tiers = [Tier(match.group(1), parse_number(match.group(2)), parse_number(match.group(3)),
                  int(match.group(4)))
             for line in section_lines(text, "Depth tiers") if (match := TIER_ROW.match(line))]
    chapter_sections = [match.group(1) for line in section_lines(text, "Chapter template")
                        if (match := NUMBERED_BOLD_ITEM.match(line))]
    brief_sections = [match.group(1) for line in section_lines(text, "Brief format")
                      if (match := NUMBERED_BOLD_ITEM.match(line))]
    chapters = {match.group(1): (match.group(2), match.group(3))
                for line in section_lines(text, "Chapters") if (match := CHAPTER_ROW.match(line))}
    if not tiers or not chapter_sections or not brief_sections or not chapters:
        raise ValueError(f"{learn_dir / 'OUTLINE.md'}: could not read its tiers, chapter template, "
                         "brief format or chapter table")
    return Outline(tiers, chapter_sections, brief_sections, chapters)


def table_rows(lines):
    """The data rows of the first pipe table in lines, each as a list of cells."""
    rows = []
    in_table = False
    for line in lines:
        stripped = line.strip()
        if not stripped.startswith("|"):
            if in_table:
                break
            continue
        if TABLE_SEPARATOR.match(stripped):
            in_table = True
            continue
        if in_table:
            rows.append([cell.strip() for cell in stripped.strip("|").split("|")])
    return rows


class Checker:
    def __init__(self, learn_dir, repo_root):
        self.learn_dir = Path(learn_dir)
        self.repo_root = Path(repo_root)
        self.outline = read_outline(self.learn_dir)
        self.problems = []

    def problem(self, path, message):
        try:
            shown = path.relative_to(self.repo_root)
        except ValueError:
            shown = path
        self.problems.append(f"{shown.as_posix()}: {message}")

    def known_id(self, chapter_id):
        if chapter_id in self.outline.chapters:
            return True
        self.problems.append(f"{chapter_id}: not a chapter in the outline")
        return False

    def brief_path(self, chapter_id):
        return self.learn_dir / "briefs" / self.outline.chapters[chapter_id][0]

    def chapter_path(self, chapter_id):
        return self.learn_dir / self.outline.chapters[chapter_id][0]

    def brief_tier(self, chapter_id, brief, report=True):
        """The tier a brief names, or None, having reported why when report is set."""
        path = self.brief_path(chapter_id)
        lines = brief.section(BRIEF_TIER_SECTION) or []
        names = "|".join(re.escape(tier.name) for tier in self.outline.tiers)
        match = re.search(rf"\b({names})\b", "\n".join(lines))
        if match is None:
            if report:
                self.problem(path, f"'{BRIEF_TIER_SECTION}' names no tier "
                                   f"({', '.join(tier.name for tier in self.outline.tiers)})")
            return None
        default = self.outline.chapters[chapter_id][1]
        if report and abs(self.outline.tier_index(match.group(1)) - self.outline.tier_index(default)) > 1:
            self.problem(path, f"tier {match.group(1)} is more than one step from the outline's "
                               f"{default}")
        return self.outline.tier(match.group(1))

    def check_brief(self, chapter_id):
        path = self.brief_path(chapter_id)
        if not path.is_file():
            self.problem(path, "missing")
            return
        brief = Markdown.parse(path.read_text(encoding="utf-8"))
        found = [normalise(name) for name in brief.section_names()]
        expected = [normalise(name) for name in self.outline.brief_sections]
        if found != expected:
            self.problem(path, f"## sections are {brief.section_names()}, expected "
                               f"{self.outline.brief_sections} in that order")
            return
        self.brief_tier(chapter_id, brief)
        source_lines = brief.section(BRIEF_SOURCES_SECTION)
        items = [line for line in source_lines if LIST_ITEM.match(line)]
        for item in items:
            if not URL_PATTERN.search(item):
                self.problem(path, f"verified source without a URL: {item.strip()}")
        if chapter_id != MAP_CHAPTER:
            if not items:
                self.problem(path, f"'{BRIEF_SOURCES_SECTION}' lists no sources")
            rows = table_rows(brief.section(BRIEF_DECISIONS_SECTION))
            if not rows:
                self.problem(path, f"'{BRIEF_DECISIONS_SECTION}' has no table rows")
            for row in rows:
                if not URL_PATTERN.search(row[-1]):
                    self.problem(path, f"decision '{row[0]}' has no example URL in its last column")
        verified = urls_in(source_lines)
        for url in sorted(urls_in(brief.prose) - verified):
            self.problem(path, f"{url} is not listed under '{BRIEF_SOURCES_SECTION}'")

    def check_chapter(self, chapter_id):
        path = self.chapter_path(chapter_id)
        if not path.is_file():
            self.problem(path, "missing")
            return []
        brief_path = self.brief_path(chapter_id)
        if not brief_path.is_file():
            self.problem(path, f"has no brief at {brief_path.name}")
            return []
        brief = Markdown.parse(brief_path.read_text(encoding="utf-8"))
        # the brief's own check reports a missing tier
        tier = self.brief_tier(chapter_id, brief, report=False) or self.outline.tier(
            self.outline.chapters[chapter_id][1])
        chapter = Markdown.parse(path.read_text(encoding="utf-8"))

        titles = [heading for heading in chapter.headings if heading[0] == 1]
        if len(titles) != 1 or chapter.headings[0][0] != 1:
            self.problem(path, f"needs exactly one # title before any other heading, has "
                               f"{len(titles)}")
        if chapter_id != MAP_CHAPTER:
            self.check_template_sections(path, chapter, tier)
            if not table_rows(chapter.section(DECISIONS_SECTION) or []):
                self.problem(path, f"'{DECISIONS_SECTION}' has no table")

        words = count_words(chapter.prose)
        if not tier.min_words <= words <= tier.max_words:
            self.problem(path, f"{words} words, outside the {tier.name} tier's "
                               f"{tier.min_words}-{tier.max_words}")
        images = self.check_images(path, chapter)
        if len(images) < tier.min_images:
            self.problem(path, f"{len(images)} images, the {tier.name} tier needs at least "
                               f"{tier.min_images}")
        for url in sorted(urls_in(chapter.prose) - urls_in(brief.prose)):
            self.problem(path, f"links {url}, which is not in its brief")
        self.check_relative_links(path, chapter)
        self.check_code_blocks(path, chapter)
        return [image for image in images if image.suffix.lower() == ".svg"]

    def check_template_sections(self, path, chapter, tier):
        found = [normalise(name) for name in chapter.section_names()]
        expected = [normalise(name) for name in self.outline.chapter_sections]
        optional = normalise(TRY_IT_SECTION)
        if tier.name == BRIEF_TIER and optional not in found:
            expected.remove(optional)
        if found != expected:
            self.problem(path, f"## sections are {chapter.section_names()}, expected "
                               f"{self.outline.chapter_sections} in that order")

    def check_images(self, path, chapter):
        """Checks each image exists and has a caption; returns the distinct image files."""
        images = []
        for index, line in enumerate(chapter.prose):
            for target in IMAGE_PATTERN.findall(line):
                image = (path.parent / target).resolve()
                if not image.is_file():
                    self.problem(path, f"image {target} does not exist")
                elif image not in images:
                    images.append(image)
                if IMAGE_PATTERN.sub("", line).strip():
                    self.problem(path, f"image {target} is not on a line of its own")
                caption = next((text.strip() for text in chapter.prose[index + 1:] if text.strip()),
                               "")
                if not re.match(r"^([*_])[^*_].*\1$", caption):
                    self.problem(path, f"image {target} has no italic caption under it")
        return images

    def check_relative_links(self, path, chapter):
        for line in chapter.prose:
            for target in LINK_PATTERN.findall(line):
                if re.match(r"^(https?:|mailto:|#)", target):
                    continue
                if not (path.parent / target.split("#")[0]).exists():
                    self.problem(path, f"link {target} does not resolve")

    def check_code_blocks(self, path, chapter):
        for block in chapter.code_blocks:
            if not block.language:
                self.problem(path, f"code fence at line {block.start + 1} has no language")
            caption = self.caption_near(chapter, block)
            in_how_section = normalise(chapter.section_of_line(block.start) or "") == normalise(
                HOW_SECTION)
            if caption is None:
                if in_how_section:
                    self.problem(path, f"excerpt at line {block.start + 1} has no `path:line` "
                                       "caption")
                continue
            self.check_caption(path, block, caption)

    @staticmethod
    def caption_near(chapter, block):
        """The `path:line` caption on the nearest non-blank line before or after a block."""
        before = next((line for line in reversed(chapter.lines[:block.start]) if line.strip()), "")
        after = next((line for line in chapter.lines[block.end + 1:] if line.strip()), "")
        for line in (before, after):
            match = CAPTION_PATTERN.search(line)
            if match:
                return match
        return None

    def check_caption(self, path, block, caption):
        source = self.repo_root / caption.group(1)
        label = caption.group(0)
        if not source.is_file():
            self.problem(path, f"caption {label} names a file that does not exist")
            return
        first = int(caption.group(2))
        last = int(caption.group(3) or first)
        line_count = len(source.read_text(encoding="utf-8", errors="replace").splitlines())
        if not 1 <= first <= last <= line_count:
            self.problem(path, f"caption {label} is outside the file's {line_count} lines")
        excerpt_lines = block.end - block.start - 1
        if excerpt_lines > MAX_EXCERPT_LINES:
            self.problem(path, f"excerpt {label} is {excerpt_lines} lines, more than "
                               f"{MAX_EXCERPT_LINES}")

    def check_svg(self, path):
        try:
            root = ElementTree.parse(path).getroot()
        except ElementTree.ParseError as error:
            self.problem(path, f"not valid XML: {error}")
            return
        if local_name(root.tag) != "svg":
            self.problem(path, "root element is not <svg>")
        if "viewBox" not in root.attrib:
            self.problem(path, "has no viewBox")
        if not root.attrib.get("width", "%").endswith("%"):
            self.problem(path, "has a fixed width")
        for element in root.iter():
            if local_name(element.tag) in ("script", "image"):
                self.problem(path, f"contains <{local_name(element.tag)}>")
            for name, value in element.attrib.items():
                if local_name(name) == "href" and not value.startswith("#"):
                    self.problem(path, f"has an external href {value}")

    def run(self, brief_ids=None, chapter_ids=None):
        """Checks the given ids, or with neither given, everything that exists."""
        check_all = brief_ids is None and chapter_ids is None
        if check_all:
            brief_ids = [chapter_id for chapter_id in self.outline.chapters
                         if self.brief_path(chapter_id).is_file()]
            chapter_ids = [chapter_id for chapter_id in self.outline.chapters
                           if self.chapter_path(chapter_id).is_file()]
        svgs = []
        for chapter_id in brief_ids or []:
            if self.known_id(chapter_id):
                self.check_brief(chapter_id)
        for chapter_id in chapter_ids or []:
            if self.known_id(chapter_id):
                svgs += [svg for svg in self.check_chapter(chapter_id) if svg not in svgs]
        if check_all:
            svgs = sorted((self.learn_dir / "img").glob("*.svg"))
        for svg in svgs:
            self.check_svg(svg)
        return {"briefs": brief_ids or [], "chapters": chapter_ids or [], "svgs": svgs}


def local_name(tag):
    return tag.rsplit("}", 1)[-1]


def count_words(prose):
    """Words of prose and tables; link targets and image lines are not words."""
    text = "\n".join(IMAGE_PATTERN.sub(" ", line) for line in prose)
    text = re.sub(r"\]\([^)]*\)", "]", text)
    return sum(1 for token in text.split() if WORD_PATTERN.search(token))


def chapter_id(text):
    if not text.isdigit():
        raise argparse.ArgumentTypeError(f"'{text}' is not a chapter number")
    return text.zfill(2)


def parse_arguments():
    parser = argparse.ArgumentParser(description="Check the learning guide.")
    parser.add_argument("--briefs", nargs="+", type=chapter_id, metavar="ID")
    parser.add_argument("--chapters", nargs="+", type=chapter_id, metavar="ID")
    parser.add_argument("--learn-dir", type=Path, default=LEARN_DIR, help=argparse.SUPPRESS)
    parser.add_argument("--repo-root", type=Path, default=REPO_ROOT, help=argparse.SUPPRESS)
    return parser.parse_args()


def main():
    arguments = parse_arguments()
    try:
        checker = Checker(arguments.learn_dir, arguments.repo_root)
    except (OSError, ValueError) as error:
        print(f"check_chapters: FAILED: {error}", file=sys.stderr)
        return 1
    checked = checker.run(arguments.briefs, arguments.chapters)
    for problem in checker.problems:
        print(problem, file=sys.stderr)
    summary = (f"{len(checked['briefs'])} briefs, {len(checked['chapters'])} chapters, "
               f"{len(checked['svgs'])} SVGs")
    if checker.problems:
        print(f"check_chapters: FAILED: {len(checker.problems)} problems in {summary}",
              file=sys.stderr)
        return 1
    print(f"check_chapters: ok ({summary})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
