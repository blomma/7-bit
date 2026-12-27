#!/usr/bin/env python3
"""Writes the small text in resources/labels.bin. Needs Pillow.

    python3 tools/make_labels.py

The file has the format that tools/make_digits.py describes, but without any
digits. The slot in the header is the width of a space and the height of the text.
It has a single set, and nothing is picked at random from it: each character has its
own place, in the order of TEXT in src/labels.c.
"""
from c_source import ROOT, text
from make_digits import WHITE, Style, bounds, write_data
from make_sky import text_glyphs

OUT = ROOT / "resources" / "labels.bin"
TEXT_SIZE = 15
SPACE = 4

TEXT = text("labels.c", "TEXT")


def main():
    glyphs = text_glyphs(TEXT, TEXT_SIZE, threshold=130)
    height = max(top + h for _, top, _, h in map(bounds, glyphs))
    style = Style((SPACE, height))
    style.add_set(WHITE, glyphs)
    print(write_data(OUT, style.pack()))


if __name__ == "__main__":
    main()
