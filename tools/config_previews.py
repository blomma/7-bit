#!/usr/bin/env python3
"""Writes the digit styles into the settings page, src/pkjs/config.html.

    python3 tools/config_previews.py            # update the page
    python3 tools/config_previews.py --check    # fail if it is out of date

The page draws a picture of each style from the same data as the watch. The
Pebble app bundles only the page itself, so the data has to be in it, between the
"previews: begin" and "previews: end" comments. It is that of emery on both
watches, as the styles look alike on them.

The order is that of the Style enum in src/main.c. This also checks that STYLES
in src/pkjs/settings.js has the same order. page_format.py then formats the page.
"""
import base64
import re
import sys
from pathlib import Path

from page_format import formatted

ROOT = Path(__file__).resolve().parent.parent
PAGE = ROOT / "src" / "pkjs" / "config.html"
SETTINGS = ROOT / "src" / "pkjs" / "settings.js"
WATCH = ROOT / "src" / "main.c"
DIGITS = ROOT / "resources" / "digits"

BEGIN = "// previews: begin (tools/config_previews.py)\n"
END = "// previews: end\n"


def style_names():
    """The names of the styles in lower case, by their value on the watch."""
    values = re.findall(r"^    STYLE_(\w+)\s*= (\d+),", WATCH.read_text(), re.M)
    names = [name.lower() for name, _ in sorted(values, key=lambda v: int(v[1]))]
    assert [int(value) for _, value in values] == list(range(len(names)))

    table = re.search(r"var STYLES = \[(.*?)\n\];", SETTINGS.read_text(), re.S)
    on_phone = [name.lower() for name in re.findall(r'name: "(\w+)"', table[1])]
    if not names or on_phone != names:
        sys.exit(f"The styles differ: {names} in {WATCH.name}, "
                 f"{on_phone} in {SETTINGS.name}")
    return names


def previews():
    lines = ["const PREVIEWS = [\n"]
    for name in style_names():
        data = (DIGITS / f"{name}~color~200w.bin").read_bytes()
        lines.append(f'"{base64.b64encode(data).decode()}", // {name}\n')
    return "".join([*lines, "];\n"])


def main():
    page = PAGE.read_text()
    before, rest = page.split(BEGIN)
    _, after = rest.split(END)
    updated = formatted(before + BEGIN + previews() + END + after, PAGE)
    # The page is formatted too, so that only a change to the content counts.
    if updated == formatted(page, PAGE):
        print("The previews are up to date")
    elif "--check" in sys.argv[1:]:
        sys.exit("The previews are out of date: run tools/config_previews.py")
    else:
        PAGE.write_text(updated)
        print("Updated the previews")


if __name__ == "__main__":
    main()
