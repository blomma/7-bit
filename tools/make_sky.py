#!/usr/bin/env python3
"""Writes the characters of the sky in resources/sky. Needs Pillow.

    python3 tools/make_sky.py

There is one file for each display, in the format that tools/make_digits.py
describes, but without any digits. The slot in the header is the size of a cell,
the room that one of the small characters takes. The sets come in the order of the
SkySet enum in src/sky.c, which also decides where they go and in what color.
"""
from c_source import ROOT, text
from make_digits import (
    BDF, OUTLINED, WHITE, Style, bounds, large_glyph, move, write_data,
)

OUT = ROOT / "resources" / "sky"

# font: the small characters
# temperature: the size of the characters of the temperature
SCREENS = {
    "~color~200w": dict(font="5x8", temperature=28),
    "~color~260w": dict(font="6x10", temperature=32),
}

SMALL_SETS = ["@%&#$8", "/", "\\", "|", "-", "*+x.", ".'+*"]
TEMPERATURE = text("sky.c", "TEMPERATURE")


def text_glyphs(chars, size, threshold=120):
    """The characters flush left, but at the height they have in a line of text."""
    glyphs = [large_glyph(char, size, threshold) for char in chars]
    top = min(bounds(glyph)[1] for glyph in glyphs)
    return [move(glyph, -bounds(glyph)[0], -top) for glyph in glyphs]


def make_sky(screen):
    style = Style(BDF[screen["font"]][:2])
    sets = [style.cell(screen["font"], chars, WHITE) for chars in SMALL_SETS]
    sets.append(
        style.add_set(OUTLINED, text_glyphs(TEMPERATURE, screen["temperature"]))
    )
    assert sets == list(range(len(sets))), "two sets are the same"
    return style.pack()


def main():
    for tags, screen in SCREENS.items():
        print(write_data(OUT / f"sky{tags}.bin", make_sky(screen)))


if __name__ == "__main__":
    main()
