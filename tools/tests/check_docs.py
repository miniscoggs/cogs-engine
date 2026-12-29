#!/usr/bin/env python3
"""Check that what README.md and docs/ point at exists and that the code they quote is current.

    python tools/tests/check_docs.py                the working tree
    python tools/tests/check_docs.py --self-test    that planted mistakes are found

Every relative link and image must lead to a file or folder of this checkout and, with a #fragment, to
a heading of that document. A fenced block right below a comment `<!-- from: <path>:<N>-<M> -->` must
be lines N to M of that file, whose path is from the repository's root; the indentation all the lines
share does not count. The comment must be alone on its line, with `from:` in small letters. A block
without the comment is not checked. verify.py's script checks run both forms.
"""

import argparse
import re
import sys
import tempfile
import textwrap
import urllib.parse
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
FENCE_PATTERN = re.compile(r"^\s*(`{3,}|~{3,})(.*)$")
SOURCE_PATTERN = re.compile(r"^\s*<!--\s*from:(.*?)-->\s*$")
MISWRITTEN_SOURCE_PATTERN = re.compile(r"<!--\s*from:", re.IGNORECASE)  # where SOURCE_PATTERN fails
RANGE_PATTERN = re.compile(r"(\S.*):(\d+)-(\d+)")
INLINE_CODE_PATTERN = re.compile(r"(`+).+?\1")
LINK_PATTERNS = (
    re.compile(r"\]\(\s*(<[^>]*>|(?:[^\s()]|\([^\s()]*\))+)"),  # [text](target "title"), ![text](target)
    re.compile(r"^\s*\[[^\]]+\]:\s*(\S+)"),  # [name]: target
    re.compile(r"""<(?:a|img)\s[^>]*?(?:href|src)=["']([^"']+)["']"""),
)
EXTERNAL_PATTERN = re.compile(r"[a-z][a-z0-9+.-]*:|//", re.IGNORECASE)
HEADING_PATTERN = re.compile(r"^ {0,3}#{1,6}\s+(.*?)(?:\s+#+)?\s*$")


def split_blocks(text):
    """A document's prose lines and fenced blocks: (line number, line) pairs, and for each block
    the number of its first fence's line and its own lines."""
    prose, blocks = [], []
    fence = None
    for number, line in enumerate(text.splitlines(), 1):
        found = FENCE_PATTERN.match(line)
        if fence is None and found:
            fence = found.group(1)
            blocks.append((number, []))
        elif fence is None:
            prose.append((number, line))
        elif found and found.group(1).startswith(fence) and not found.group(2).strip():
            fence = None
        else:
            blocks[-1][1].append(line)
    return prose, blocks


def heading_ids(document):
    """The fragments GitHub gives a document's headings."""
    ids = set()
    for _, line in split_blocks(document.read_text(encoding="utf-8"))[0]:
        found = HEADING_PATTERN.match(line)
        if not found:
            continue
        text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", found.group(1))  # a link counts as its text
        base = re.sub(r"[^\w\- ]", "", text.lower()).replace(" ", "-")
        name, repeat = base, 0
        while name in ids:
            repeat += 1
            name = f"{base}-{repeat}"
        ids.add(name)
    return ids


def link_problem(root, document, target):
    """What is wrong with a link of a document, or None."""
    target = target.strip("<>")
    if EXTERNAL_PATTERN.match(target):
        return None
    path, _, fragment = target.partition("#")
    linked = (document.parent / urllib.parse.unquote(path)).resolve() if path else document
    if not linked.is_relative_to(root):
        return f"the link {target} leads outside the repository"
    if not linked.exists():
        return f"the link {target} leads to nothing"
    if fragment and linked.suffix == ".md" and \
            urllib.parse.unquote(fragment) not in heading_ids(linked):
        return f"the link {target} names no heading"
    return None


def excerpt_problem(root, source, block):
    """What is wrong with a block that a comment says is from source, or None."""
    found = RANGE_PATTERN.fullmatch(source)
    if not found:
        return f"'from: {source}' is not <path>:<first line>-<last line>"
    if block is None:
        return f"no code block follows 'from: {source}'"
    path, first, last = (root / found.group(1)).resolve(), int(found.group(2)), int(found.group(3))
    if not path.is_relative_to(root) or not path.is_file():
        return f"'from: {source}' names no file of the repository"
    lines = path.read_text(encoding="utf-8").splitlines()
    if not 1 <= first <= last <= len(lines):
        return f"'from: {source}' is not a range of the file's {len(lines)} lines"
    wanted, quoted = (textwrap.dedent("\n".join(text)) for text in (lines[first - 1:last], block))
    return None if quoted == wanted else f"the code block is not what {source} holds now"


def document_problems(root, document):
    """(line number, what is wrong) for each mistake in a document."""
    prose, blocks = split_blocks(document.read_text(encoding="utf-8"))
    blocks = dict(blocks)
    for number, line in prose:
        source = SOURCE_PATTERN.match(line)
        if source:
            yield number, excerpt_problem(root, source.group(1).strip(), blocks.get(number + 1))
            continue
        text = INLINE_CODE_PATTERN.sub("", line)
        if MISWRITTEN_SOURCE_PATTERN.search(text):
            yield number, "a 'from:' comment must be alone on its line, in small letters"
        for pattern in LINK_PATTERNS:
            for target in pattern.findall(text):
                yield number, link_problem(root, document, target)


def problems(root):
    """One line for each mistake, with its document and line."""
    return [f"{document.relative_to(root).as_posix()}:{number}: {problem}"
            for document in (root / "README.md", *sorted((root / "docs").rglob("*.md")))
            for number, problem in document_problems(root, document) if problem]


def self_test():
    """Plants one mistake at a time in a small repository; returns what went unnoticed, or None."""
    source = "function add() {\n    if (ready) {\n        count += 1;\n    }\n}\n"
    quoted = "if (ready) {\n    count += 1;\n}"
    guide = ("# The guide\n\n## Add `one`, twice\n\n[readme](../README.md) [below](#add-one-twice)\n"
             '![a cog](img/a%20cog.png "A cog") `[not](a-link)` `<!-- From: a -->` '
             "[site](https://example.com/none)\n\n"
             f"<!-- from: src/add.ts:2-4 -->\n```ts\n{quoted}\n```\n\n"
             "```md\n[not checked](nowhere.md)\n<!-- from: nowhere -->\n```\n")
    guide_path, source_path = "docs/guide.md", "src/add.ts"
    files = {"README.md": "# Readme\n\n[guide](./docs/guide.md#the-guide) [docs](./docs)\n",
             guide_path: guide, source_path: source, "docs/img/a cog.png": ""}
    # the file to change, a text in it, what replaces it, and the document's line and the reason reported
    plants = [
        (source_path, "count += 1", "count += 2", f"{guide_path}:8", "is not what"),
        (source_path, "function", "\nfunction", f"{guide_path}:8", "is not what"),
        (guide_path, "    count += 1", "  count += 1", f"{guide_path}:8", "is not what"),
        (guide_path, ":2-4", ":2-6", f"{guide_path}:8", "not a range"),
        (guide_path, ":2-4", ":0-4", f"{guide_path}:8", "not a range"),
        (guide_path, ":2-4", ":4-2", f"{guide_path}:8", "not a range"),
        (guide_path, ":2-4", ":2", f"{guide_path}:8", "is not <path>"),
        (guide_path, "src/add.ts", "src/gone.ts", f"{guide_path}:8", "names no file"),
        (guide_path, "src/add.ts", "../add.ts", f"{guide_path}:8", "names no file"),
        (guide_path, "-->\n```ts", "-->\n\n```ts", f"{guide_path}:8", "no code block"),
        (guide_path, "<!-- from: src", "See <!-- from: src", f"{guide_path}:8", "alone on its line"),
        (guide_path, "-->\n```ts", "--> below\n```ts", f"{guide_path}:8", "alone on its line"),
        (guide_path, "<!-- from: src", "<!-- From: src", f"{guide_path}:8", "small letters"),
        (guide_path, "../README.md", "../GONE.md", f"{guide_path}:5", "leads to nothing"),
        (guide_path, "../README.md", "../../README.md", f"{guide_path}:5", "outside"),
        (guide_path, "(#add-one-twice)", "(#add-two)", f"{guide_path}:5", "no heading"),
        (guide_path, "a%20cog", "a%20wheel", f"{guide_path}:6", "leads to nothing"),
        (guide_path, "# The guide", "# A guide", "README.md:3", "no heading"),
    ]
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder).resolve()
        for path, text in files.items():
            (root / path).parent.mkdir(parents=True, exist_ok=True)
            (root / path).write_text(text, encoding="utf-8")
        if problems(root):
            return f"the repository without a mistake fails: {problems(root)}"
        for path, text, replacement, place, reason in plants:
            (root / path).write_text(files[path].replace(text, replacement, 1), encoding="utf-8")
            found = problems(root)
            (root / path).write_text(files[path], encoding="utf-8")
            if len(found) != 1 or not found[0].startswith(f"{place}: ") or reason not in found[0]:
                return f"{replacement!r} for {text!r} in {path} gave: {found}"
    return None


def main():
    parser = argparse.ArgumentParser(description="Check the links and quoted code of the documents.")
    parser.add_argument("--self-test", action="store_true", help="check the check")
    if parser.parse_args().self_test:
        failure = self_test()
        found = [f"self-test: {failure}"] if failure else []
    else:
        found = problems(REPO_ROOT)
    for problem in found:
        print(problem, file=sys.stderr)
    if not found:
        print("documents: ok")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
