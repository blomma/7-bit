#!/usr/bin/env python3
"""Writes the character data in resources/digits. Needs Pillow.

    python3 tools/make_digits.py

There is one file for each style and display. It does not hold finished digits.
It says where the characters of a digit go, and which characters may go in each
place. The watch picks among them again every minute.

A digit sits in the middle of a slot. The four slots stand side by side on a band
of solid color, which the watch fills in itself. The band is as high as a slot.
Behind the characters of a digit lies its backing, the black shape of the digit. It
is a little larger than the digit, which gives the whole digit an outline.

The format, read by src/c/ascii.c. Offsets are 16 bits, little endian, from the
start of the file. Everything else is a byte.

    header    slot width, slot height, number of glyphs, number of sets
    offsets   one for each glyph, then one for each set, then three for each of
              the digits 0 to 9: its backing and its two layouts
    glyph     x, y, width, height, then the rows, lowest bit on the left
    set       ink, number of glyphs, then the glyphs to pick from
    backing   number of rectangles, then x, y, width and height for each
    layout    number of characters, then x, y and set for each, in the order to
              draw them
"""
import random
import struct
from multiprocessing import Pool
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
FONTS = ROOT / "tools" / "fonts"
OUT = ROOT / "resources" / "digits"

# the values match the Ink enum in src/c/ascii.c
# OUTLINED is white, with a black outline a pixel wide over what is beneath it
WHITE, SHADOW, OUTLINED = range(3)

# slot:   size of one slot in pixels
# outline: how far the backing reaches past the digit, in pixels
# mosaic, extruded: font, digit size in cells, stroke size in cells
# packed: digit size and stroke in pixels, then the large character sizes
# stacked: digit size and stroke in pixels, then the character heights, each with
#         the share of a character to leave in view
SCREENS = {
    "~bw": dict(
        slot=(36, 78), outline=1, mono=True,
        mosaic=("4x6", 8, 10, 3, 2), extruded=("4x6", 7, 9, 2, 2),
        packed=(32, 60, 11, (13, 10, 8)),
        stacked=(32, 60, 13, ((11, 0.62), (6, 0.6))),
    ),
    "~color~144w": dict(
        slot=(36, 78), outline=1, mono=False,
        mosaic=("4x6", 8, 10, 3, 2), extruded=("4x6", 7, 9, 2, 2),
        packed=(32, 62, 11, (13, 10, 8)),
        stacked=(32, 62, 13, ((11, 0.62), (6, 0.6))),
    ),
    "~color~180w": dict(
        slot=(40, 78), outline=1, mono=False,
        mosaic=("4x6", 9, 10, 3, 2), extruded=("4x6", 8, 10, 3, 2),
        packed=(34, 62, 12, (14, 11, 8)),
        stacked=(34, 62, 14, ((12, 0.62), (7, 0.6))),
    ),
    "~color~200w": dict(
        slot=(50, 96), outline=2, mono=False,
        mosaic=("5x8", 8, 9, 3, 2), extruded=("4x6", 9, 11, 3, 2),
        packed=(42, 75, 14, (16, 12, 9)),
        stacked=(42, 75, 17, ((14, 0.62), (8, 0.6))),
    ),
    "~color~260w": dict(
        slot=(60, 110), outline=3, mono=False,
        mosaic=("6x10", 8, 9, 3, 2), extruded=("5x8", 9, 10, 3, 2),
        packed=(50, 84, 16, (19, 14, 10)),
        stacked=(50, 84, 20, ((17, 0.62), (10, 0.6))),
    ),
}

SEGMENTS = {
    "0": "abcdef", "2": "abged", "3": "abgcd", "4": "fgbc", "5": "afgcd",
    "6": "afgedc", "7": "abcf", "8": "abcdefg", "9": "abcdfg",
}


def load_bdf(name):
    """Returns (cell width, cell height, {character: set of pixels})."""
    glyphs, code = {}, None
    lines = iter((FONTS / f"{name}.bdf").read_text(errors="ignore").splitlines())
    for line in lines:
        key, *rest = line.split() or [""]
        if key == "FONTBOUNDINGBOX":
            width, height, _, bottom = map(int, rest)
        elif key == "ENCODING":
            code = int(rest[0])
        elif key == "BBX":
            w, h, left, base = map(int, rest)
        elif key == "BITMAP" and 32 <= code < 127:
            pixels = set()
            for row in range(h):
                text = next(lines).strip()
                bits = int(text, 16)
                for col in range(w):
                    if bits >> (len(text) * 4 - 1 - col) & 1:
                        pixels.add((col + left, height + bottom - h - base + row))
            glyphs[chr(code)] = pixels
    return width, height, glyphs


BDF = {name: load_bdf(name) for name in ("4x6", "5x8", "6x10")}


def large_glyph(char, size):
    font = ImageFont.truetype(str(FONTS / "JetBrainsMono-ExtraBold.ttf"), size)
    image = Image.new("L", (size * 2, size * 2))
    ImageDraw.Draw(image).text((size // 2, size // 4), char, font=font, fill=255)
    image = image.crop(image.getbbox())
    pixels = image.load()
    return {
        (x, y) for x in range(image.width) for y in range(image.height)
        if pixels[x, y] > 120
    }


def move(pixels, dx, dy):
    return {(x + dx, y + dy) for x, y in pixels}


def bounds(pixels):
    """Returns left, top, width and height."""
    left, top = min(x for x, _ in pixels), min(y for _, y in pixels)
    return (left, top, max(x for x, _ in pixels) - left + 1,
            max(y for _, y in pixels) - top + 1)


def grow(pixels, gap_x=1, gap_y=1):
    return {
        (x + i, y + j) for x, y in pixels
        for i in range(-gap_x, gap_x + 1) for j in range(-gap_y, gap_y + 1)
    }


def shape(digit, w, h, sx, sy):
    """The square outline of a digit, w by h units with sx by sy strokes."""
    units, middle = set(), (h - sy) // 2

    def fill(x0, y0, width, height):
        units.update(
            (x, y) for x in range(x0, x0 + width) for y in range(y0, y0 + height)
        )

    if digit == "1":
        stem = (w - sx + 1) // 2
        fill(0, 0, stem + sx, sy)
        fill(stem, 0, sx, h)
        fill(0, h - sy, w, sy)
        return units

    on = SEGMENTS[digit]
    if "a" in on: fill(0, 0, w, sy)
    if "g" in on: fill(0, middle, w, sy)
    if "d" in on: fill(0, h - sy, w, sy)
    if "f" in on: fill(0, 0, sx, sy + 1 if digit == "7" else middle)
    if "b" in on: fill(w - sx, 0, sx, middle + sy)
    if "e" in on: fill(0, middle, sx, h - middle)
    if "c" in on: fill(w - sx, middle, sx, h - middle)
    return units


class Style:
    """Collects the glyphs, sets, backings and layouts of one file."""

    def __init__(self, screen):
        self.screen = screen
        self.glyphs, self.sets = [], []
        self.digits = []

    def add_glyph(self, pixels):
        glyph = frozenset(pixels)
        if glyph not in self.glyphs:
            self.glyphs.append(glyph)
        return self.glyphs.index(glyph)

    def add_set(self, ink, pixel_sets):
        entry = (ink, tuple(self.add_glyph(pixels) for pixels in pixel_sets))
        if entry not in self.sets:
            self.sets.append(entry)
        return self.sets.index(entry)

    def cell(self, font, chars, ink):
        return self.add_set(ink, [BDF[font][2][char] for char in chars])

    def pack(self):
        glyphs = [pack_glyph(pixels) for pixels in self.glyphs]
        sets = [bytes([ink, len(ids), *ids]) for ink, ids in self.sets]
        digits = [pack_list(entries) for digit in self.digits for entries in digit]
        chunks = glyphs + sets + digits
        assert len(glyphs) < 256 and len(sets) < 256

        offset, offsets, body, seen = 4 + 2 * len(chunks), [], b"", {}
        for chunk in chunks:
            if chunk not in seen:
                seen[chunk] = offset + len(body)
                body += chunk
            offsets.append(seen[chunk])
        header = bytes([*self.screen["slot"], len(glyphs), len(sets)])
        return header + struct.pack(f"<{len(offsets)}H", *offsets) + body


def pack_glyph(pixels):
    left, top, width, height = bounds(pixels)
    assert width <= 30, "src/c/ascii.c handles rows of 32 bits, outline included"
    rows = bytearray((width + 7) // 8 * height)
    for x, y in pixels:
        x, y = x - left, y - top
        rows[y * ((width + 7) // 8) + x // 8] |= 1 << x % 8
    return bytes([left, top, width, height]) + bytes(rows)


def pack_list(entries):
    return bytes([len(entries)]) + bytes(value for entry in entries for value in entry)


def cell_pixels(cells, width, height):
    return {
        (x * width + i, y * height + j) for x, y in cells
        for i in range(width) for j in range(height)
    }


def rectangles(pixels):
    """Splits a shape into rectangles: (x, y, width, height) for each."""
    left, top, width, height = bounds(pixels)
    done, open_runs = [], {}
    for y in range(top, top + height + 1):
        runs, start = set(), None
        for x in range(left, left + width + 1):
            if (x, y) in pixels:
                start = x if start is None else start
            elif start is not None:
                runs.add((start, x - start))
                start = None
        # a run that the row above has too makes its rectangle higher
        for run in [run for run in open_runs if run not in runs]:
            x, w = run
            first = open_runs.pop(run)
            done.append((x, first, w, y - first))
        for run in runs:
            open_runs.setdefault(run, y)
    return sorted(done)


def mosaic(digit, style):
    """Brackets and slashes around the edge, dense symbols inside."""
    font, w, h, sx, sy = style.screen["mosaic"]
    width, height, _ = BDF[font]
    layout = []
    cells = shape(digit, w, h, sx, sy)
    for x, y in sorted(cells):
        top, bottom = (x, y - 1) not in cells, (x, y + 1) not in cells
        left, right = (x - 1, y) not in cells, (x + 1, y) not in cells
        if (top and left) or (bottom and right and not top):
            chars = "/"
        elif (top and right) or (bottom and left):
            chars = "\\"
        elif left:
            chars = "[({"
        elif right:
            chars = "])}"
        elif top:
            chars = '=~^"'
        elif bottom:
            chars = "=_~"
        else:
            chars = "%&@#$8"
        layout.append((x * width, y * height, style.cell(font, chars, WHITE)))
    return [layout, layout], cell_pixels(cells, width, height), (w * width, h * height)


def extruded(digit, style):
    """A lit top edge, a mixed face, and a shadow down and to the right."""
    font, w, h, sx, sy = style.screen["extruded"]
    width, height, _ = BDF[font]
    depth = 0 if style.screen["mono"] else 1
    layout = []
    cells = shape(digit, w, h, sx, sy)
    if depth:
        for x, y in sorted(cells):
            if (x + 1, y + 1) not in cells:
                shadow = style.cell(font, "\\", SHADOW)
                layout.append(((x + 1) * width, (y + 1) * height, shadow))
    for x, y in sorted(cells):
        if (x, y - 1) not in cells:
            chars = "="
        elif (x - 1, y) not in cells:
            chars = "|"
        else:
            chars = "#%&#@"
        layout.append((x * width, y * height, style.cell(font, chars, WHITE)))
    covered = cells | move(cells, depth, depth)
    size = ((w + depth) * width, (h + depth) * height)
    return [layout, layout], cell_pixels(covered, width, height), size


def gap_sizes(sizes):
    """Finds the gaps that several different dense characters fill snugly.

    Returns {(width, height): [(character, pixels centered in the gap)]}.
    """
    pool = [(c, large_glyph(c, size)) for size in sizes for c in "@&%#$?+*=!<>"]
    pool += [(c, BDF["4x6"][2][c]) for c in "#%+=*x<>!?&$@:-.'\"~^"]
    measured = []
    for char, pixels in pool:
        left, top, width, height = bounds(pixels)
        measured.append((char, move(pixels, -left, -top), width, height))

    gaps = {}
    for w in range(1, 20):
        for h in range(1, 22):
            area, fits = w * h, []
            for char, pixels, width, height in measured:
                # a larger gap may leave a pixel or two unused
                snug = (
                    w - (w > 4) - (w > 9) <= width <= w
                    and h - (h > 4) - (h > 9) <= height <= h
                )
                density = 0 if area <= 12 else 0.42 if area < 25 else 0.36
                if snug and len(pixels) >= density * area:
                    dx, dy = (w - width) // 2, (h - height) // 2
                    fits.append((char, move(pixels, dx, dy)))
            needed = 2 if area <= 12 else 3 if area < 70 else 4
            if len({char for char, _ in fits}) >= needed:
                gaps[w, h] = fits
    return gaps


def fill_with_gaps(region, gaps, rng):
    """Fills a digit with gaps, a few large ones first, a pixel apart."""
    free, layout = set(region), []
    room = {"large": 6, "medium": 8, "small": len(region)}

    def order(gap):
        area = gap[0] * gap[1]
        return -area * (rng.uniform(0.6, 1) if area >= 30 else 1)

    for w, h in sorted(gaps, key=order):
        area = w * h
        tier = "large" if area >= 70 else "medium" if area >= 30 else "small"
        while room[tier]:
            places = []
            for x, y in sorted(free):
                inside = ((x + i, y + j) for i in range(w) for j in range(h))
                if not all(point in free for point in inside):
                    continue
                around = [(x + i, y + j) for i in range(w) for j in (-1, h)]
                around += [(x + i, y + j) for i in (-1, w) for j in range(h)]
                touching = sum(point not in free for point in around)
                places.append((touching + rng.random() * (14 if area >= 30 else 3), x, y))
            if not places:
                break
            _, x, y = max(places)
            layout.append((x, y, (w, h)))
            room[tier] -= 1
            free.difference_update(
                (x + i, y + j) for i in range(-1, w + 1) for j in range(-1, h + 1)
            )
    return layout


def packed(digit, style):
    """Characters of every size, fitted together until the digit is full."""
    w, h, stroke, sizes = style.screen["packed"]
    rng, region = random.Random(int(digit) + 90), shape(digit, w, h, stroke, stroke)
    if not hasattr(style, "gaps"):
        style.gaps = gap_sizes(sizes)
    layouts = []
    for _ in range(2):
        layouts.append([
            (x, y, style.add_set(WHITE, [pixels for _, pixels in style.gaps[gap]]))
            for x, y, gap in fill_with_gaps(region, style.gaps, rng)
        ])
    return layouts, region, (w, h)


def characters_of_height(height):
    """Finds the box of that height that fits the most of the dense characters.

    Returns its width and the pixels of each character, centered in the box.
    """
    spare = 2 if height < 15 else 3
    sizes = {
        char: [large_glyph(char, size) for size in range(6, 42)] for char in "@&%#$8"
    }
    best_width, best = 0, []
    for width in range(max(4, round(height * 0.6)), round(height * 0.85) + 1):
        fits = []
        for glyphs in sizes.values():
            boxes = [(bounds(pixels), pixels) for pixels in glyphs]
            boxes = [
                (w * h, (width - w) // 2 - left, (height - h) // 2 - top, pixels)
                for (left, top, w, h), pixels in boxes
                if 0 <= width - w <= spare and 0 <= height - h <= spare
            ]
            if boxes:
                _, dx, dy, pixels = max(boxes, key=lambda box: box[0])
                fits.append(move(pixels, dx, dy))
        if len(fits) > len(best):
            best_width, best = width, fits
    return best_width, best


def pile_up(region, w, h, sizes, rng):
    """Covers a digit with overlapping characters, the bottom one first.

    It works from the top down. Each character goes where about half of it or
    more is still in view, so that it can be told what it is.
    """
    # a bit for each pixel, with room around the digit for the outlines
    stride = w + 2

    def to_bits(pixels):
        return sum(1 << (y + 1) * stride + x + 1 for x, y in pixels)

    free, pile = to_bits(region), []
    for size, (width, height, glyphs, share) in enumerate(sizes):
        # what most of the characters that may go here hide
        outlined = [grow(pixels) for pixels in glyphs]
        hidden = {
            pixel for pixel in set().union(*outlined)
            if sum(pixel in pixels for pixels in outlined) * 2 >= len(outlined)
        }
        hidden_bits = to_bits(hidden)

        places = []
        for x, y in sorted(region):
            checks = [
                (x + i, y + j)
                for i in (0, width // 2, width - 1) for j in (0, height // 2, height - 1)
            ]
            if not all(point in region for point in checks):
                continue
            on_edge = sum(
                sum((x + i, line) not in region for i in range(width)) / width
                for line in (y - 1, y + height)
            ) + sum(
                sum((line, y + j) not in region for j in range(height)) / height
                for line in (x - 1, x + width)
            )
            places.append((x, y, on_edge, hidden_bits << y * stride + x))

        while True:
            choices = []
            for x, y, on_edge, bits in places:
                in_view = (bits & free).bit_count() / len(hidden)
                if in_view >= 0.5:
                    overlap = abs(in_view - share) * 3 if pile else 0
                    choices.append((on_edge - overlap + rng.random() * 0.5, x, y, bits))
            if not choices:
                break
            _, x, y, bits = max(choices)
            pile.append((x, y, size))
            free &= ~bits
    return pile[::-1]


def stacked(digit, style):
    """Characters lying on top of each other, each with a thin outline."""
    w, h, stroke, heights = style.screen["stacked"]
    rng, region = random.Random(int(digit) + 500), shape(digit, w, h, stroke, stroke)
    if not hasattr(style, "sizes"):
        style.sizes = [
            (width, height, glyphs, share) for height, share in heights
            for width, glyphs in [characters_of_height(height)]
        ]
    layouts = []
    for _ in range(2):
        layouts.append([
            (x, y, style.add_set(OUTLINED, style.sizes[size][2]))
            for x, y, size in pile_up(region, w, h, style.sizes, rng)
        ])
    return layouts, region, (w, h)


STYLES = {
    "mosaic": mosaic, "extruded": extruded, "packed": packed, "stacked": stacked,
}


def make_style(name, screen):
    style = Style(screen)
    slot_w, slot_h = screen["slot"]
    for digit in "0123456789":
        layouts, region, (w, h) = STYLES[name](digit, style)
        left, top = (slot_w - w) // 2, (slot_h - h) // 2
        assert left >= 0 and top >= 0, f"{name} {digit} does not fit its slot"
        layouts = [[(x + left, y + top, s) for x, y, s in layout] for layout in layouts]
        backing = grow(move(region, left, top), screen["outline"], screen["outline"])
        x, y, width, height = bounds(backing)
        assert x >= 0 and y >= 0 and x + width <= slot_w and y + height <= slot_h, (
            f"the outline of {name} {digit} does not fit its slot"
        )
        style.digits.append([rectangles(backing), *layouts])
    return style.pack()


def write_file(job):
    name, tags = job
    path = OUT / f"{name}{tags}.bin"
    path.write_bytes(make_style(name, SCREENS[tags]))
    return f"{path.relative_to(ROOT)} {path.stat().st_size} bytes"


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    with Pool() as pool:
        for line in pool.imap(write_file, [(n, t) for t in SCREENS for n in STYLES]):
            print(line)


if __name__ == "__main__":
    main()
