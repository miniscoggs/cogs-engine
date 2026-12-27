"""Generates the MSDF font atlases under packages/engine/assets/fonts/ with msdf-atlas-gen.

    python tools/fonts/gen_msdf.py            writes <name>.png and <name>.json there
    python tools/fonts/gen_msdf.py --fetch    first downloads the pinned msdf-atlas-gen

The outputs are committed, so only a machine that changes a font needs the tool. It is the
Windows release of Chlumsky/msdf-atlas-gen, kept in .cache/tools/ (not committed); --fetch
downloads it from GitHub and checks its SHA-256. Elsewhere pass --tool with a build of the same
version. Standard library only.

Each atlas covers printable ASCII plus the middle dot. The JSON is msdf-atlas-gen's own layout
(atlas, metrics, glyphs, kerning) with the y axis pointing down, which engine/render/text.cpp
reads. msdf-atlas-gen takes kerning only from a font's legacy `kern` table, which modern fonts
such as Inter leave out, so this script reads the pair kerning from the font's GPOS table itself
and writes it into the JSON's kerning array.
"""

import argparse
import hashlib
import io
import json
import platform
import struct
import subprocess
import sys
import urllib.request
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from build_paths import cache_dir  # noqa: E402

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
FONTS_DIR = REPO_ROOT / "packages" / "engine" / "assets" / "fonts"

TOOL_VERSION = "1.4"
TOOL_URL = (
    "https://github.com/Chlumsky/msdf-atlas-gen/releases/download/"
    f"v{TOOL_VERSION}/msdf-atlas-gen-{TOOL_VERSION}-win64.zip"
)
TOOL_SHA256 = "55ab2bef57b9c7bf305b610989fa8eeda812d85bc93e632b8c39ce05b6e64e9d"
TOOL_DIR = cache_dir() / "tools" / f"msdf-atlas-gen-{TOOL_VERSION}"
TOOL_NAME = "msdf-atlas-gen.exe" if platform.system() == "Windows" else "msdf-atlas-gen"

CHARSET = "[0x20, 0x7E], 0xB7"  # printable ASCII and U+00B7 MIDDLE DOT

# name -> source font under FONTS_DIR/src/
FONTS = {"inter": "Inter-Regular.ttf"}

EM_SIZE = 48  # atlas pixels per em
PIXEL_RANGE = 6  # distance range in atlas pixels; wider keeps small text smooth and allows outlines


class ToolError(Exception):
    pass


# --- GPOS pair kerning ----------------------------------------------------------------------------

GPOS_PAIR_ADJUSTMENT = 2
GPOS_EXTENSION = 9
VALUE_X_ADVANCE = 0x0004


class FontFile:
    """The few OpenType tables kerning needs: head, cmap and GPOS."""

    def __init__(self, data):
        self.data = data
        (table_count,) = struct.unpack_from(">H", data, 4)
        self.tables = {}
        for index in range(table_count):
            tag, _, offset, _ = struct.unpack_from(">4sIII", data, 12 + 16 * index)
            self.tables[tag.decode("latin-1")] = offset

    def u16(self, offset):
        return struct.unpack_from(">H", self.data, offset)[0]

    def i16(self, offset):
        return struct.unpack_from(">h", self.data, offset)[0]

    def u32(self, offset):
        return struct.unpack_from(">I", self.data, offset)[0]

    def units_per_em(self):
        return self.u16(self.tables["head"] + 18)

    def glyph_ids(self, codepoints):
        """Code point -> glyph id through the Windows Unicode BMP cmap (format 4)."""
        cmap = self.tables["cmap"]
        subtable = None
        for index in range(self.u16(cmap + 2)):
            record = cmap + 4 + 8 * index
            platform_id, encoding_id = self.u16(record), self.u16(record + 2)
            if (platform_id, encoding_id) in ((3, 1), (0, 3)) and self.u16(
                cmap + self.u32(record + 4)
            ) == 4:
                subtable = cmap + self.u32(record + 4)
                break
        if subtable is None:
            raise ToolError("the font has no format 4 Unicode cmap")
        segment_count = self.u16(subtable + 6) // 2
        ends = subtable + 14
        starts = ends + 2 * segment_count + 2
        deltas = starts + 2 * segment_count
        range_offsets = deltas + 2 * segment_count
        glyphs = {}
        for codepoint in codepoints:
            for segment in range(segment_count):
                if codepoint > self.u16(ends + 2 * segment):
                    continue
                start = self.u16(starts + 2 * segment)
                if codepoint < start:
                    break
                delta = self.u16(deltas + 2 * segment)
                range_offset_at = range_offsets + 2 * segment
                range_offset = self.u16(range_offset_at)
                if range_offset == 0:
                    glyph = (codepoint + delta) & 0xFFFF
                else:  # an offset from its own position into glyphIdArray
                    glyph = self.u16(range_offset_at + range_offset + 2 * (codepoint - start))
                    glyph = (glyph + delta) & 0xFFFF if glyph else 0
                if glyph:
                    glyphs[codepoint] = glyph
                break
        return glyphs

    def coverage_index(self, coverage, glyph):
        if self.u16(coverage) == 1:
            for index in range(self.u16(coverage + 2)):
                if self.u16(coverage + 4 + 2 * index) == glyph:
                    return index
            return None
        for index in range(self.u16(coverage + 2)):
            record = coverage + 4 + 6 * index
            if self.u16(record) <= glyph <= self.u16(record + 2):
                return self.u16(record + 4) + glyph - self.u16(record)
        return None

    def glyph_class(self, class_def, glyph):
        if self.u16(class_def) == 1:
            first = self.u16(class_def + 2)
            if first <= glyph < first + self.u16(class_def + 4):
                return self.u16(class_def + 6 + 2 * (glyph - first))
            return 0
        for index in range(self.u16(class_def + 2)):
            record = class_def + 4 + 6 * index
            if self.u16(record) <= glyph <= self.u16(record + 2):
                return self.u16(record + 4)
        return 0

    def pair_subtables(self):
        """Each `kern` feature lookup's pair adjustment subtables, as lists per lookup."""
        gpos = self.tables.get("GPOS")
        if gpos is None:
            return []
        features = gpos + self.u16(gpos + 6)
        lookup_list = gpos + self.u16(gpos + 8)
        lookup_indices = set()
        for index in range(self.u16(features)):
            record = features + 2 + 6 * index
            if self.data[record : record + 4] == b"kern":
                feature = features + self.u16(record + 4)
                for position in range(self.u16(feature + 2)):
                    lookup_indices.add(self.u16(feature + 4 + 2 * position))
        lookups = []
        for lookup_index in sorted(lookup_indices):
            lookup = lookup_list + self.u16(lookup_list + 2 + 2 * lookup_index)
            lookup_type = self.u16(lookup)
            subtables = []
            for index in range(self.u16(lookup + 4)):
                subtable = lookup + self.u16(lookup + 6 + 2 * index)
                subtable_type = lookup_type
                if lookup_type == GPOS_EXTENSION:
                    subtable_type = self.u16(subtable + 2)
                    subtable += self.u32(subtable + 4)
                if subtable_type == GPOS_PAIR_ADJUSTMENT:
                    subtables.append(subtable)
            lookups.append(subtables)
        return lookups

    def pair_adjustment(self, subtable, first, second):
        """The first glyph's x advance change, or None when the subtable does not apply."""
        coverage_index = self.coverage_index(subtable + self.u16(subtable + 2), first)
        if coverage_index is None:
            return None
        format1, format2 = self.u16(subtable + 4), self.u16(subtable + 6)
        size1 = 2 * bin(format1).count("1")
        size2 = 2 * bin(format2).count("1")
        # offset of XAdvance inside a value record: one field per lower format bit
        x_advance = 2 * bin(format1 & (VALUE_X_ADVANCE - 1)).count("1")
        if self.u16(subtable) == 1:
            pair_set = subtable + self.u16(subtable + 10 + 2 * coverage_index)
            for index in range(self.u16(pair_set)):
                record = pair_set + 2 + (2 + size1 + size2) * index
                if self.u16(record) == second:
                    if not format1 & VALUE_X_ADVANCE:
                        return 0
                    return self.i16(record + 2 + x_advance)
            return None
        first_class = self.glyph_class(subtable + self.u16(subtable + 8), first)
        second_class = self.glyph_class(subtable + self.u16(subtable + 10), second)
        class2_count = self.u16(subtable + 14)
        record = subtable + 16 + (size1 + size2) * (first_class * class2_count + second_class)
        return self.i16(record + x_advance) if format1 & VALUE_X_ADVANCE else 0


def gpos_kerning(font_path, codepoints):
    """[{unicode1, unicode2, advance}] in ems for every nonzero pair, msdf-atlas-gen's format."""
    font = FontFile(font_path.read_bytes())
    glyphs = font.glyph_ids(codepoints)
    lookups = font.pair_subtables()
    scale = 1.0 / font.units_per_em()
    kerning = []
    for first_codepoint in sorted(glyphs):
        for second_codepoint in sorted(glyphs):
            total = 0
            for subtables in lookups:
                for subtable in subtables:  # the first that applies, as a shaper does
                    adjustment = font.pair_adjustment(
                        subtable, glyphs[first_codepoint], glyphs[second_codepoint]
                    )
                    if adjustment is not None:
                        total += adjustment
                        break
            if total:
                kerning.append(
                    {"unicode1": first_codepoint, "unicode2": second_codepoint,
                     "advance": total * scale}
                )
    return kerning


def add_kerning(json_path, font_path):
    layout = json.loads(json_path.read_text(encoding="utf-8"))
    if layout.get("kerning"):
        return len(layout["kerning"])  # the font had a kern table
    codepoints = [glyph["unicode"] for glyph in layout["glyphs"]]
    layout["kerning"] = gpos_kerning(font_path, codepoints)
    json_path.write_text(json.dumps(layout, separators=(",", ":")), encoding="utf-8")
    return len(layout["kerning"])


def fetch_tool():
    print(f"gen_msdf: downloading {TOOL_URL}")
    with urllib.request.urlopen(TOOL_URL) as response:
        archive = response.read()
    digest = hashlib.sha256(archive).hexdigest()
    if digest != TOOL_SHA256:
        raise ToolError(f"the download's SHA-256 is {digest}, expected {TOOL_SHA256}")
    with zipfile.ZipFile(io.BytesIO(archive)) as zipped:
        member = next((name for name in zipped.namelist() if name.endswith("/" + TOOL_NAME)), None)
        if member is None:
            raise ToolError(f"the archive has no {TOOL_NAME}")
        TOOL_DIR.mkdir(parents=True, exist_ok=True)
        (TOOL_DIR / TOOL_NAME).write_bytes(zipped.read(member))


def generate(tool, name, source):
    font_path = FONTS_DIR / "src" / source
    if not font_path.is_file():
        raise ToolError(f"missing font {font_path}")
    command = [
        str(tool),
        "-font", str(font_path),
        "-chars", CHARSET,
        "-type", "msdf",
        "-format", "png",
        "-imageout", str(FONTS_DIR / f"{name}.png"),
        "-json", str(FONTS_DIR / f"{name}.json"),
        "-size", str(EM_SIZE),
        "-pxrange", str(PIXEL_RANGE),
        "-yorigin", "top",
        "-potr",
        "-seed", "0",
        "-threads", "1",  # the same atlas on every run
    ]
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        raise ToolError(f"msdf-atlas-gen failed for {name}:\n{result.stdout}{result.stderr}")
    pair_count = add_kerning(FONTS_DIR / f"{name}.json", font_path)
    print(f"gen_msdf: wrote {FONTS_DIR / name}.png and {name}.json ({pair_count} kerning pairs)")


def main():
    parser = argparse.ArgumentParser(description="Generate Cogs' MSDF font atlases.")
    parser.add_argument("--fetch", action="store_true", help="download the pinned tool first")
    parser.add_argument("--tool", type=Path, default=TOOL_DIR / TOOL_NAME,
                        help=f"msdf-atlas-gen {TOOL_VERSION} executable")
    arguments = parser.parse_args()
    try:
        if arguments.fetch:
            fetch_tool()
        if not arguments.tool.is_file():
            raise ToolError(f"no msdf-atlas-gen at {arguments.tool}; run with --fetch or --tool")
        for name, source in FONTS.items():
            generate(arguments.tool, name, source)
    except (ToolError, OSError) as error:
        print(f"gen_msdf: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
