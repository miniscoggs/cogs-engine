#!/usr/bin/env python3
"""Capture the learning guide's screenshots from the playground into docs/learn/img/.

    python tools/learn/capture_images.py [--preset windows-msvc-debug]

Builds the preset (a native debug one, which has the overlay), then runs the playground on the
software adapter with SDL's dummy audio driver once per shot and writes:

    04-cleared-frame.png              --scene clear: nothing but the clear colour
    04-first-triangle.png             --scene triangle: shaders/triangle.wgsl, a colour per vertex
    06-placeholder-beside-sprite.png  --scene placeholder: the loaded cog, the failed texture
    07-cogs-scene-with-stats.png      --scene f1_smoke --overlay: the scene and its draw calls
    08-text-two-sizes.png             --scene text_sizes, plus its 16 px line scaled up 6x
    11-debug-overlay.png              the overlay panel, cropped from the 07 capture

Cog positions follow real time, so a recapture differs a little. Each PNG is re-deflated at the
highest zlib level, as stb_image_write's own compression is weak.
"""

import argparse
import platform
import re
import struct
import sys
import zlib
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from toolchain_env import ToolError  # noqa: E402
from verify import (  # noqa: E402
    NATIVE_PRESET_PREFIXES,
    REPO_ROOT,
    SMOKE_TIMEOUT_SECONDS,
    playground_binary,
    preset_environment,
    run,
)

IMAGE_DIR = REPO_ROOT / "docs" / "learn" / "img"
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
RGBA = 4  # bytes per pixel in the playground's captures
FRAMES = 30  # enough for the renderer and the assets to be ready on the software adapter
OVERLAY_FRAMES = 300  # fills the overlay's 240-frame graph
OVERLAY_MARGIN = 12  # pixels of scene kept round the cropped panel
SCALED_TEXT_MARGIN = 2  # pixels round the small line's box, so its edges are not cut
OVERLAY_PATTERN = re.compile(r"playground: overlay drawn \d+ frames, panel (\d+)x(\d+) at (\d+),(\d+)")
TEXT_SIZES_PATTERN = re.compile(
    r"playground: text_sizes small (\d+) (\d+) (\d+) (\d+) scaled (\d+) (\d+) (\d+)")


@dataclass
class Image:
    width: int
    height: int
    pixels: bytearray  # RGBA rows, top first

    def crop(self, left, top, width, height):
        starts = [((top + row) * self.width + left) * RGBA for row in range(height)]
        rows = [self.pixels[start:start + width * RGBA] for start in starts]
        return Image(width, height, bytearray(b"".join(rows)))

    def paste_scaled(self, source, left, top, factor):
        """Copies source in at left, top, each pixel as a factor-by-factor block, clipped."""
        for row in range(source.height * factor):
            target_row = top + row
            if not 0 <= target_row < self.height:
                continue
            source_start = row // factor * source.width * RGBA
            source_row = source.pixels[source_start:source_start + source.width * RGBA]
            scaled = b"".join(source_row[column * RGBA:column * RGBA + RGBA] * factor
                              for column in range(source.width))
            width = min(len(scaled) // RGBA, self.width - left)
            start = (target_row * self.width + left) * RGBA
            self.pixels[start:start + width * RGBA] = scaled[:width * RGBA]


@dataclass
class Shot:
    file_name: str
    arguments: list
    frames: int = FRAMES
    finish: object = None  # called with (output, path) after the capture, eg to edit it
    derived: list = field(default_factory=list)  # further files finish writes


def png_chunks(data):
    if not data.startswith(PNG_SIGNATURE):
        raise ToolError("not a PNG")
    offset = len(PNG_SIGNATURE)
    while offset < len(data):
        length, kind = struct.unpack(">I4s", data[offset:offset + 8])
        yield kind, data[offset + 8:offset + 8 + length]
        offset += 12 + length


def chunk(kind, payload):
    return struct.pack(">I", len(payload)) + kind + payload + struct.pack(
        ">I", zlib.crc32(kind + payload))


def recompress(path):
    """Re-deflates a PNG's image data at zlib level 9, keeping stb's filter choices."""
    chunks = list(png_chunks(path.read_bytes()))
    image_data = zlib.decompress(b"".join(payload for kind, payload in chunks if kind == b"IDAT"))
    output = [PNG_SIGNATURE]
    for kind, payload in chunks:
        if kind == b"IDAT":
            if image_data is not None:
                output.append(chunk(b"IDAT", zlib.compress(image_data, 9)))
                image_data = None
        else:
            output.append(chunk(kind, payload))
    path.write_bytes(b"".join(output))


def paeth(left, up, up_left):
    estimate = left + up - up_left
    left_distance, up_distance = abs(estimate - left), abs(estimate - up)
    up_left_distance = abs(estimate - up_left)
    if left_distance <= up_distance and left_distance <= up_left_distance:
        return left
    return up if up_distance <= up_left_distance else up_left


def unfilter(filter_type, line, previous):
    """Undoes one row's PNG filter in place; previous is the row above, already undone."""
    if filter_type == 2:  # up, the common case, without the per-byte branches below
        return bytearray((value + up) & 0xFF for value, up in zip(line, previous))
    if filter_type == 0:
        return line
    for index in range(len(line)):
        left = line[index - RGBA] if index >= RGBA else 0
        up = previous[index]
        if filter_type == 1:
            predictor = left
        elif filter_type == 3:
            predictor = (left + up) // 2
        else:
            predictor = paeth(left, up, previous[index - RGBA] if index >= RGBA else 0)
        line[index] = (line[index] + predictor) & 0xFF
    return line


def read_png(path):
    """Decodes an 8-bit RGBA, non-interlaced PNG, which is what the playground captures."""
    chunks = list(png_chunks(path.read_bytes()))
    width, height, depth, color_type, _, _, interlace = struct.unpack(">IIBBBBB", chunks[0][1])
    if (depth, color_type, interlace) != (8, 6, 0):
        raise ToolError(f"{path} is not an 8-bit RGBA PNG without interlacing")
    data = zlib.decompress(b"".join(payload for kind, payload in chunks if kind == b"IDAT"))
    stride = width * RGBA
    pixels = bytearray(stride * height)
    previous = bytearray(stride)
    for row in range(height):
        start = row * (stride + 1)
        line = unfilter(data[start], bytearray(data[start + 1:start + 1 + stride]), previous)
        pixels[row * stride:(row + 1) * stride] = line
        previous = line
    return Image(width, height, pixels)


def write_png(image, path):
    stride = image.width * RGBA
    raw = b"".join(b"\x00" + bytes(image.pixels[row * stride:(row + 1) * stride])
                   for row in range(image.height))
    header = struct.pack(">IIBBBBB", image.width, image.height, 8, 6, 0, 0, 0)
    path.write_bytes(PNG_SIGNATURE + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9))
                     + chunk(b"IEND", b""))


def match_report(pattern, output, shot):
    match = pattern.search(output)
    if match is None:
        raise ToolError(f"{shot}: the playground did not print the line {pattern.pattern!r}")
    return [int(group) for group in match.groups()]


def crop_overlay(output, path):
    width, height, left, top = match_report(OVERLAY_PATTERN, output, path.name)
    if width == 0:
        raise ToolError(f"{path.name}: the overlay was not drawn")
    image = read_png(path)
    left, top = max(0, left - OVERLAY_MARGIN), max(0, top - OVERLAY_MARGIN)
    right = min(image.width, left + width + 2 * OVERLAY_MARGIN)
    bottom = min(image.height, top + height + 2 * OVERLAY_MARGIN)
    write_png(image.crop(left, top, right - left, bottom - top), IMAGE_DIR / "11-debug-overlay.png")


def paste_scaled_text(output, path):
    left, top, width, height, scaled_left, scaled_top, factor = match_report(
        TEXT_SIZES_PATTERN, output, path.name)
    image = read_png(path)
    margin = SCALED_TEXT_MARGIN
    small_line = image.crop(left - margin, top - margin, width + 2 * margin, height + 2 * margin)
    image.paste_scaled(small_line, scaled_left - margin * factor, scaled_top - margin * factor,
                       factor)
    write_png(image, path)


SHOTS = [
    Shot("04-cleared-frame.png", ["--scene", "clear"]),
    Shot("04-first-triangle.png", ["--scene", "triangle"]),
    Shot("06-placeholder-beside-sprite.png", ["--scene", "placeholder"]),
    Shot("07-cogs-scene-with-stats.png", ["--scene", "f1_smoke", "--overlay"], OVERLAY_FRAMES,
         crop_overlay, ["11-debug-overlay.png"]),
    Shot("08-text-two-sizes.png", ["--scene", "text_sizes"], finish=paste_scaled_text),
]


def capture(preset, shot, environment):
    path = IMAGE_DIR / shot.file_name
    path.unlink(missing_ok=True)
    command = [str(playground_binary(preset)), *shot.arguments, "--frames", str(shot.frames),
               "--exit", "--software", "--capture", str(path)]
    output = run(shot.file_name, command, environment, SMOKE_TIMEOUT_SECONDS, capture_output=True)
    if not path.is_file():
        raise ToolError(f"{shot.file_name}: the playground wrote no capture")
    if shot.finish is not None:
        shot.finish(output, path)
    return [path] + [IMAGE_DIR / name for name in shot.derived]


def capture_all(preset):
    if not preset.endswith("-debug") or preset.startswith("web"):
        raise ToolError(f"{preset}: captures need a native debug preset, which has the overlay")
    environment = preset_environment(preset)
    run(f"{preset} configure", ["cmake", "--preset", preset], environment)
    run(f"{preset} build", ["cmake", "--build", "--preset", preset], environment)
    environment = dict(environment, SDL_AUDIO_DRIVER="dummy")
    IMAGE_DIR.mkdir(parents=True, exist_ok=True)
    written = []
    for shot in SHOTS:
        written += capture(preset, shot, environment)
    print()
    for path in written:
        recompress(path)
        width, height = struct.unpack(">II", path.read_bytes()[16:24])
        print(f"capture_images: {path.relative_to(REPO_ROOT).as_posix()} {width}x{height}, "
              f"{path.stat().st_size // 1024} KiB")


def main():
    native_prefix = NATIVE_PRESET_PREFIXES.get(platform.system())
    parser = argparse.ArgumentParser(description="Capture the learning guide's screenshots.")
    parser.add_argument("--preset", default=f"{native_prefix}-debug" if native_prefix else None,
                        required=native_prefix is None, help="a native debug preset")
    arguments = parser.parse_args()
    try:
        capture_all(arguments.preset)
    except (ToolError, OSError, zlib.error) as error:
        print(f"\ncapture_images: FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
