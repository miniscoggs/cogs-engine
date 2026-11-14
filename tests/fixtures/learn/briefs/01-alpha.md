# Brief: 01 Alpha

## Tier and why

- Brief: one idea carries the chapter.

## What was actually built

- `tools/learn/check_chapters.py` checks the guide against its outline.

## Section plan

- How Cogs does it: `tools/learn/check_chapters.py:1-3`, the usage text.

## Decisions table, filled

| Decision | Alternatives | Pros | Cons | Who chose what |
| --- | --- | --- | --- | --- |
| Rules from the outline | Hard-coded rules | One source of truth | Parsing | Python's re module: https://docs.python.org/3/library/re.html |

## Diagrams and screenshots

- `img/01-flow.svg`: outline to checker to report.

## Analogies

- A linter for prose; it cannot judge the writing.

## Glossary terms

- Checker: a script that reports what breaks a rule.

## Verified sources

- Python ships regular expressions · https://docs.python.org/3/library/re.html · "This module provides regular expression matching operations similar to those found in Perl."

## Cross-references

- None.
