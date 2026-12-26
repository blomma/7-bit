"""Reads what the scripts share with the C code from there, so that it is written once."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def read_source(file):
    return (ROOT / "src" / file).read_text()


def enum_names(file, prefix):
    """The names in an enum in lower case and without the prefix, by their value."""
    values = re.findall(rf"^    {prefix}_(\w+)\s*= (\d+),", read_source(file), re.M)
    assert values and [int(value) for _, value in values] == list(range(len(values)))
    return [name.lower() for name, _ in values]


def text(file, name):
    """The characters of a text, in which the C code has a name for the degree sign."""
    literal = re.search(rf"\b{name}\[\] = (.*?);", read_source(file), re.S)[1]
    return "".join(re.findall(r'"(.*?)"', literal.replace("DEGREE_SIGN", '"°"')))


def size(file, name):
    """The width and height that a name stands for."""
    match = re.search(rf"#define {name} GSize\((\d+), (\d+)\)", read_source(file))
    return int(match[1]), int(match[2])
