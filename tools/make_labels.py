#!/usr/bin/env python3
"""Writes the small text in resources/labels.bin. Needs Pillow.

    python3 tools/make_labels.py

The file has the format that tools/make_digits.py describes, but without any
digits. The slot in the header is the width of a space and the height of the text.
It has a set for each size of the text, in the order of the LabelSize enum in
src/labels.h. Nothing is picked at random from them: each character has its own place,
in the order of TEXT in src/labels.c.
"""
from c_source import ROOT, text
from make_digits import WHITE, Style, bounds, write_data
from make_sky import text_glyphs

OUT = ROOT / "resources" / "labels.bin"
TEXT_SIZES = 15, 20
SPACE = 4

TEXT = text("labels.c", "TEXT")


def glyphs_of(size):
    glyphs = text_glyphs(TEXT, size, threshold=130)
    # so sharp, the bottom of the U gets so narrow that it looks like a V
    fuller = text_glyphs(TEXT, size, threshold=100)
    glyphs[TEXT.index("U")] = fuller[TEXT.index("U")]
    return glyphs


def main():
    sets = [glyphs_of(size) for size in TEXT_SIZES]
    height = max(top + h for _, top, _, h in map(bounds, sets[0]))
    style = Style((SPACE, height))
    for glyphs in sets:
        style.add_set(WHITE, glyphs)
    print(write_data(OUT, style.pack()))


if __name__ == "__main__":
    main()
