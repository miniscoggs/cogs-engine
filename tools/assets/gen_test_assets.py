"""Generates the apps' and the tests' assets: shapes drawn in code and a synthesised click.

    python tools/assets/gen_test_assets.py           writes them where they are used
    python tools/assets/gen_test_assets.py --check   fails if the committed files differ

The outputs are committed, so this only reruns when an asset changes. Standard library only:
PNGs and the WAV are written by the small encoders below. --check compares decoded pixels and
samples rather than file bytes, because zlib's compressed output may differ between versions.
"""

import argparse
import math
import struct
import sys
import zlib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
SHARED_SPRITES = "assets/sprites"  # the playground's and the tests'
DEMO_SPRITES = "apps/demo/assets/sprites"
STARTER_SPRITES = "templates/starter/assets/sprites"
ENGINE_AUDIO = "packages/engine/assets/audio"
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
SUPERSAMPLES = 4  # per axis, for the cog's anti-aliased edge

# quadrants.png: flat colours a GPU test reads back exactly, top-left, top-right, bottom-left,
# bottom-right
QUADRANT_SIZE = 32
QUADRANT_COLOURS = [(255, 0, 0, 255), (0, 255, 0, 255), (0, 0, 255, 255), (255, 255, 255, 255)]

COG_SIZE = 128
COG_COLOUR = (214, 160, 58)  # brass
COG_TEETH = 10

BACKGROUND_WIDTH = 256
BACKGROUND_HEIGHT = 144
BACKGROUND_GRID = 16

# the demo's catcher: a tray, wider at the top, with a lighter rim
CATCHER_WIDTH = 160
CATCHER_HEIGHT = 48
CATCHER_RIM = 10  # rows
CATCHER_COLOUR = (96, 168, 196)  # steel blue
CATCHER_RIM_COLOUR = (164, 214, 232)

PAUSE_SIZE = 64
PAUSE_COLOUR = (236, 236, 240)

SPARK_SIZE = 32
SPARK_COLOUR = (255, 236, 170)  # warm white

CLICK_RATE = 48000
CLICK_SECONDS = 0.06


# --- encoders -----------------------------------------------------------------------------------


class Image:
    """RGBA8, top row first."""

    def __init__(self, width, height):
        self.width = width
        self.height = height
        self.pixels = bytearray(width * height * 4)

    def set(self, x, y, rgba):
        offset = (y * self.width + x) * 4
        self.pixels[offset : offset + 4] = bytes(rgba)


def png_chunk(kind, data):
    body = kind + data
    return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)


def encode_png(image):
    # colour type 6 (RGBA), 8 bits, every scanline with filter 0 (none)
    header = struct.pack(">IIBBBBB", image.width, image.height, 8, 6, 0, 0, 0)
    row_bytes = image.width * 4
    raw = bytearray()
    for y in range(image.height):
        raw.append(0)
        raw += image.pixels[y * row_bytes : (y + 1) * row_bytes]
    return (
        PNG_SIGNATURE
        + png_chunk(b"IHDR", header)
        + png_chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + png_chunk(b"IEND", b"")
    )


def decode_png(data):
    """Reads back what encode_png writes (RGBA8, filter 0) as (width, height, pixels)."""
    if not data.startswith(PNG_SIGNATURE):
        raise ValueError("not a PNG")
    offset = len(PNG_SIGNATURE)
    width = height = None
    compressed = bytearray()
    while offset < len(data):
        (length,) = struct.unpack(">I", data[offset : offset + 4])
        kind = data[offset + 4 : offset + 8]
        body = data[offset + 8 : offset + 8 + length]
        offset += 12 + length
        if kind == b"IHDR":
            width, height, depth, colour_type = struct.unpack(">IIBB", body[:10])
            if depth != 8 or colour_type != 6:
                raise ValueError("not 8-bit RGBA")
        elif kind == b"IDAT":
            compressed += body
    raw = zlib.decompress(bytes(compressed))
    row_bytes = width * 4
    pixels = bytearray()
    for y in range(height):
        start = y * (row_bytes + 1)
        if raw[start] != 0:
            raise ValueError("a scanline filter other than none")
        pixels += raw[start + 1 : start + 1 + row_bytes]
    return width, height, bytes(pixels)


def encode_wav(samples, rate):
    """Mono 16-bit PCM from floats in -1..1."""
    frames = b"".join(
        struct.pack("<h", round(max(-1.0, min(1.0, sample)) * 32767)) for sample in samples
    )
    fmt = struct.pack("<HHIIHH", 1, 1, rate, rate * 2, 2, 16)
    body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt
    body += b"data" + struct.pack("<I", len(frames)) + frames
    return b"RIFF" + struct.pack("<I", len(body)) + body


def wav_payload(data):
    """The sample data and format of what encode_wav writes, for --check."""
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("not a WAV")
    fmt_start = data.index(b"fmt ") + 8
    data_start = data.index(b"data") + 8
    return data[fmt_start : fmt_start + 16], data[data_start:]


# --- the assets ---------------------------------------------------------------------------------


def quadrants():
    image = Image(QUADRANT_SIZE * 2, QUADRANT_SIZE * 2)
    for y in range(image.height):
        for x in range(image.width):
            quadrant = (y // QUADRANT_SIZE) * 2 + x // QUADRANT_SIZE
            image.set(x, y, QUADRANT_COLOURS[quadrant])
    return image


def inside_cog(x, y):
    """Whether a point, in units where the cog spans -1..1, is on the cog."""
    radius = math.hypot(x, y)
    if radius < 0.28:  # the axle hole
        return False
    angle = math.atan2(y, x)
    # each tooth covers the middle 40% of its sector, with a trapezoid falloff at its flanks
    sector = (angle / (2 * math.pi) * COG_TEETH) % 1.0
    tooth = max(0.0, min(1.0, (0.5 - abs(sector - 0.5)) * 8.0 - 1.4))
    return radius < 0.72 + 0.22 * tooth


def cog():
    image = Image(COG_SIZE, COG_SIZE)
    step = 1.0 / SUPERSAMPLES
    for y in range(COG_SIZE):
        for x in range(COG_SIZE):
            covered = 0
            for sub_y in range(SUPERSAMPLES):
                for sub_x in range(SUPERSAMPLES):
                    cog_x = ((x + (sub_x + 0.5) * step) / COG_SIZE) * 2.0 - 1.0
                    cog_y = ((y + (sub_y + 0.5) * step) / COG_SIZE) * 2.0 - 1.0
                    covered += inside_cog(cog_x, cog_y)
            alpha = round(255 * covered / (SUPERSAMPLES * SUPERSAMPLES))
            # straight (not premultiplied) alpha: a transparent pixel keeps the cog's colour so
            # linear filtering does not darken the edge
            image.set(x, y, COG_COLOUR + (alpha,))
    return image


def supersampled(width, height, inside, colour_at):
    """An image whose alpha is the share of each pixel's subsamples inside a shape; inside takes
    pixel coordinates, colour_at a pixel's row and column."""
    image = Image(width, height)
    step = 1.0 / SUPERSAMPLES
    for y in range(height):
        for x in range(width):
            covered = sum(
                inside(x + (sub_x + 0.5) * step, y + (sub_y + 0.5) * step)
                for sub_y in range(SUPERSAMPLES)
                for sub_x in range(SUPERSAMPLES)
            )
            alpha = round(255 * covered / (SUPERSAMPLES * SUPERSAMPLES))
            image.set(x, y, colour_at(x, y) + (alpha,))
    return image


def inside_catcher(x, y):
    """A trapezoid narrowing by a sixth of the width each side, its bottom corners rounded."""
    depth = y / CATCHER_HEIGHT
    inset = CATCHER_WIDTH / 6 * depth
    if y < 0 or y > CATCHER_HEIGHT or x < inset or x > CATCHER_WIDTH - inset:
        return False
    corner = 12
    bottom = CATCHER_HEIGHT - corner
    for centre_x in (inset + corner, CATCHER_WIDTH - inset - corner):
        beyond = x < centre_x if centre_x < CATCHER_WIDTH / 2 else x > centre_x
        if y > bottom and beyond:
            return math.hypot(x - centre_x, y - bottom) <= corner
    return True


def catcher():
    return supersampled(CATCHER_WIDTH, CATCHER_HEIGHT, inside_catcher,
                        lambda x, y: CATCHER_RIM_COLOUR if y < CATCHER_RIM else CATCHER_COLOUR)


def inside_pause(x, y):
    """A disc with two upright bars cut out of it."""
    half = PAUSE_SIZE / 2
    if math.hypot(x - half, y - half) > half - 1:
        return False
    in_bar_rows = PAUSE_SIZE * 0.3 <= y <= PAUSE_SIZE * 0.7
    in_bar = PAUSE_SIZE * 0.34 <= x <= PAUSE_SIZE * 0.45 or PAUSE_SIZE * 0.55 <= x <= PAUSE_SIZE * 0.66
    return not (in_bar_rows and in_bar)


def pause_icon():
    return supersampled(PAUSE_SIZE, PAUSE_SIZE, inside_pause, lambda x, y: PAUSE_COLOUR)


def spark():
    # a soft glow: alpha falls with the square of the distance from the centre
    image = Image(SPARK_SIZE, SPARK_SIZE)
    half = SPARK_SIZE / 2
    for y in range(SPARK_SIZE):
        for x in range(SPARK_SIZE):
            distance = math.hypot(x + 0.5 - half, y + 0.5 - half) / half
            alpha = round(255 * max(0.0, 1.0 - distance) ** 2)
            image.set(x, y, SPARK_COLOUR + (alpha,))
    return image


def background():
    image = Image(BACKGROUND_WIDTH, BACKGROUND_HEIGHT)
    for y in range(BACKGROUND_HEIGHT):
        depth = y / (BACKGROUND_HEIGHT - 1)
        base = (round(24 + 30 * depth), round(32 + 22 * depth), round(52 + 10 * depth))  # dusk, top to bottom
        for x in range(BACKGROUND_WIDTH):
            on_grid = x % BACKGROUND_GRID == 0 or y % BACKGROUND_GRID == 0
            colour = tuple(min(255, channel + 18) for channel in base) if on_grid else base
            image.set(x, y, colour + (255,))
    return image


def click():
    # a short tone burst with a sharp attack and an exponential decay, plus a little
    # deterministic noise for the transient
    count = round(CLICK_RATE * CLICK_SECONDS)
    seed = 0x2545F491
    samples = []
    for index in range(count):
        seconds = index / CLICK_RATE
        seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
        noise = seed / 0x3FFFFFFF - 1.0
        envelope = math.exp(-seconds * 90.0)
        tone = math.sin(2 * math.pi * 1800.0 * seconds) * 0.6
        tone += math.sin(2 * math.pi * 3100.0 * seconds) * 0.2
        transient = noise * 0.5 * math.exp(-seconds * 600.0)
        samples.append((tone * envelope + transient) * 0.8)
    return samples


def outputs():
    """Each asset's path in the repository, its file bytes, and a function comparing contents."""
    pngs = {
        f"{SHARED_SPRITES}/quadrants.png": quadrants(),
        f"{DEMO_SPRITES}/catcher.png": catcher(),
        f"{DEMO_SPRITES}/pause.png": pause_icon(),
        f"{DEMO_SPRITES}/spark.png": spark(),
    }
    for folder in (SHARED_SPRITES, DEMO_SPRITES):  # a copy each, as a game's folder stands alone
        pngs[f"{folder}/cog.png"] = cog()
        pngs[f"{folder}/background.png"] = background()
    pngs[f"{STARTER_SPRITES}/cog.png"] = cog()
    for name, image in pngs.items():
        yield name, encode_png(image), lambda data, image=image: decode_png(data) == (
            image.width,
            image.height,
            bytes(image.pixels),
        )
    wav = encode_wav(click(), CLICK_RATE)
    yield f"{ENGINE_AUDIO}/click.wav", wav, lambda data: wav_payload(data) == wav_payload(wav)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="compare with the committed files")
    arguments = parser.parse_args()
    stale = []
    for name, data, same_content in outputs():
        path = REPO_ROOT / name
        if arguments.check:
            try:
                matches = same_content(path.read_bytes())
            except (OSError, ValueError):
                matches = False
            if not matches:
                stale.append(name)
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        print(f"wrote {name} ({len(data)} bytes)")
    if stale:
        print(f"stale, rerun tools/assets/gen_test_assets.py: {', '.join(stale)}", file=sys.stderr)
        return 1
    if arguments.check:
        print("generated assets match")
    return 0


if __name__ == "__main__":
    sys.exit(main())
