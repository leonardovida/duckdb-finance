"""Parameter lists of the SQL macros registered in src/macros/*.inc."""

import json
import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
MACRO_ENTRY = re.compile(r'\{\s*"(fin_[a-z0-9_]+)"\s*,\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\}')
STRING_LITERAL = re.compile(r'"((?:[^"\\]|\\.)*)"')


def top_level_split(text: str) -> list[str]:
    parts: list[str] = []
    depth = 0
    quote = ""
    start = 0
    for index, char in enumerate(text):
        if quote:
            if char == quote:
                quote = ""
            continue
        if char in "'\"":
            quote = char
        elif char in "([{":
            depth += 1
        elif char in ")]}":
            depth -= 1
        elif char == "," and depth == 0:
            parts.append(text[start:index].strip())
            start = index + 1
    parts.append(text[start:].strip())
    return [part for part in parts if part]


def macro_parameters() -> dict[str, list[str]]:
    """Parameter lists (with defaults) of the SQL macros in src/macros/*.inc."""
    parameters: dict[str, list[str]] = {}
    for path in sorted((ROOT / "src" / "macros").glob("*.inc")):
        for name, literals in MACRO_ENTRY.findall(path.read_text(encoding="utf-8")):
            definition = "".join(
                json.loads(f'"{piece}"') for piece in STRING_LITERAL.findall(literals)
            )
            depth = 0
            quote = ""
            for index, char in enumerate(definition):
                if quote:
                    if char == quote:
                        quote = ""
                    continue
                if char in "'\"":
                    quote = char
                elif char == "(":
                    depth += 1
                elif char == ")":
                    depth -= 1
                    if depth == 0:
                        parameters[name] = top_level_split(definition[1:index])
                        break
    return parameters
