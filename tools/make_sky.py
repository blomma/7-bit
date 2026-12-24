#!/usr/bin/env python3
"""Writes the characters of the sky in resources/sky. Needs Pillow.

    python3 tools/make_sky.py

There is one file for each display, in the format that tools/make_digits.py
describes, but without any digits. The slot in the header is the size of a cell,
the room that one of the small characters takes. The sets come in the order of the
SkySet enum in src/c/sky.c, which also decides where they go and in what color.
"""
from PIL import Image, ImageDraw, ImageFont

from make_digits import BDF, FONTS, OUTLINED, ROOT, WHITE, Style, bounds, move

OUT = ROOT / "resources" / "sky"

# font: the small characters
# temperature: the size of the characters of the temperature
SCREENS = {
    "~color~200w": dict(font="5x8", temperature=28),
    "~color~260w": dict(font="6x10", temperature=32),
}

SMALL_SETS = ["@%&#$8", "/", "\\", "|", "-", "*+x.", ".'+*"]
TEMPERATURE = "0123456789-°"


def text_glyphs(chars, size, threshold=120):
    """The characters flush left, but at the height they have in a line of text."""
    font = ImageFont.truetype(str(FONTS / "JetBrainsMono-ExtraBold.ttf"), size)
    glyphs = []
    for char in chars:
        image = Image.new("L", (size * 2, size * 2))
        ImageDraw.Draw(image).text((size // 2, 0), char, font=font, fill=255)
        pixels = image.load()
        glyphs.append({
            (x, y) for x in range(image.width) for y in range(image.height)
            if pixels[x, y] > threshold
        })
    top = min(bounds(glyph)[1] for glyph in glyphs)
    return [move(glyph, -bounds(glyph)[0], -top) for glyph in glyphs]


def make_sky(screen):
    style = Style({"slot": BDF[screen["font"]][:2]})
    sets = [style.cell(screen["font"], chars, WHITE) for chars in SMALL_SETS]
    sets += [
        style.add_set(OUTLINED, [glyph])
        for glyph in text_glyphs(TEMPERATURE, screen["temperature"])
    ]
    assert sets == list(range(len(sets))), "two sets are the same"
    return style.pack()


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for tags, screen in SCREENS.items():
        path = OUT / f"sky{tags}.bin"
        path.write_bytes(make_sky(screen))
        print(f"{path.relative_to(ROOT)} {path.stat().st_size} bytes")


if __name__ == "__main__":
    main()
