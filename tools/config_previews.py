#!/usr/bin/env python3
"""Writes the digit styles into the settings page, src/pkjs/config.html.

    python3 tools/config_previews.py            # update the page
    python3 tools/config_previews.py --check    # fail if it is out of date

The page draws a picture of each style from the same data as the watch. The
Pebble app bundles only the page itself, so the data has to be in it, between the
"previews: begin" and "previews: end" comments. It is that of emery on both
watches, as the styles look alike on them.

The order is that of the Style enum in src/main.c. This also checks that STYLES
in src/pkjs/settings.js has the same order.

Prettier then lays out the whole page by .prettierrc, as it does when the page is
formatted by hand. Without this, a page that has been formatted would always look
out of date to --check. This needs Node, for npm.
"""
import base64
import re
import subprocess
import sys

from c_source import ROOT, enum_names, read_source

PAGE = ROOT / "src" / "pkjs" / "config.html"
DIGITS = ROOT / "resources" / "digits"

BEGIN = "// previews: begin (tools/config_previews.py)\n"
END = "// previews: end\n"


def style_names():
    """The names of the styles in lower case, by their value on the watch."""
    names = enum_names("main.c", "STYLE")
    table = re.search(r"var STYLES = \[(.*?)\n\];", read_source("pkjs/settings.js"), re.S)
    on_phone = [name.lower() for name in re.findall(r'name: "(\w+)"', table[1])]
    if on_phone != names:
        sys.exit(f"The styles differ: {names} in main.c, {on_phone} in settings.js")
    return names


def previews():
    lines = ["const PREVIEWS = [\n"]
    for name in style_names():
        data = (DIGITS / f"{name}~color~200w.bin").read_bytes()
        lines.append(f'"{base64.b64encode(data).decode()}", // {name}\n')
    return "".join([*lines, "];\n"])


def formatted(page):
    """The page as Prettier lays it out, in the version that package.json names."""
    result = subprocess.run(
        ["npm", "run", "--silent", "prettier", "--", "--stdin-filepath", str(PAGE)],
        cwd=ROOT, input=page, capture_output=True, encoding="utf-8",
    )
    if result.returncode != 0:
        sys.exit(f"{PAGE}: Prettier failed\n{result.stderr}")
    return result.stdout


def main():
    page = PAGE.read_text()
    before, rest = page.split(BEGIN)
    _, after = rest.split(END)
    updated = formatted(before + BEGIN + previews() + END + after)
    # The page is formatted too, so that only a change to the content counts.
    if updated == formatted(page):
        print("The previews are up to date")
    elif "--check" in sys.argv[1:]:
        sys.exit("The previews are out of date: run tools/config_previews.py")
    else:
        PAGE.write_text(updated)
        print("Updated the previews")


if __name__ == "__main__":
    main()
