"""Format the settings page the way the repository keeps it.

config_previews.py builds its part of src/pkjs/config.html without caring about
line breaks and indentation. Prettier then lays out the whole page by .prettierrc,
as it does when the page is formatted by hand. Without this, a page that has
been formatted would always look out of date to its --check.

Needs Node, for npx.
"""

import subprocess

# Another version may lay out the page differently. .versionrc.json names the
# same one, for the changelog.
PRETTIER = "prettier@3.10.2"


def formatted(page, path):
    """The page's text as Prettier lays it out; path tells it the language."""
    result = subprocess.run(
        ["npx", "--yes", PRETTIER, "--stdin-filepath", str(path)],
        input=page,
        capture_output=True,
        encoding="utf-8",
    )
    if result.returncode != 0:
        raise SystemExit(f"{path}: Prettier failed\n{result.stderr}")
    return result.stdout
