# Alpha

## In short

The checker reads the outline and checks every brief, chapter and diagram against it, so the rules live in one place.

## The mental model

![The outline feeds the checker, which reports problems](img/01-flow.svg)

*The outline feeds the checker, which reports problems.*

## How Cogs does it

The script opens with its usage text.

`tools/learn/check_chapters.py:1-3`

```python
#!/usr/bin/env python3
"""Check the learning guide's briefs, chapters and diagrams against docs/learn/OUTLINE.md.
```

## Decisions

| Decision | Alternatives | Pros | Cons | Who chose what |
| --- | --- | --- | --- | --- |
| Rules from the outline | Hard-coded rules | One source | Parsing | [re](https://docs.python.org/3/library/re.html) |

## What this makes easier and harder later

Changing a rule means editing the outline, not the script. The [map](00-map.md) lists every chapter.

## Sources

- [Python's re module](https://docs.python.org/3/library/re.html)
