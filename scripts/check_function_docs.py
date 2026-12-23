#!/usr/bin/env python3
import json
import re
import sys
from function_discovery import ROOT, read, registered_functions


PARAMETER = r"`(\w+)`(?: \([^)]*\))?"
PARAMETER_LIST = re.compile(rf"\bparameters ({PARAMETER}(?:(?:,| and|, and)(?: constant| required positive)? {PARAMETER})*)", re.I)


def unknown_parameters(catalog: str) -> list[str]:
    """Names in a "parameters `a` (1), `b` (2)" list of a reference row that the function does not have."""
    problems = []
    for line in catalog.splitlines():
        entry = json.loads(line)
        signature = {re.match(r"\w*", name)[0] for names in entry["parameters"] for name in names}
        for listed in PARAMETER_LIST.finditer(entry["returns"]):
            problems += [
                f"{entry['name']}: {name}" for name in re.findall(r"`(\w+)`", listed[1]) if name not in signature
            ]
    return problems


def main() -> int:
    docs = read(ROOT / "docs" / "function_reference.md")
    unknown = unknown_parameters(read(ROOT / "docs" / "function_catalog.jsonl"))
    if unknown:
        print("Reference rows that list a parameter the function does not have:")
        for problem in unknown:
            print(f"  {problem}")
        return 1
    documented = set(re.findall(r"`(fin_[A-Za-z0-9_]+)`", docs))
    functions = registered_functions()
    missing = sorted(function for function in functions if function not in documented)
    if missing:
        print("Missing function reference entries:")
        for function in missing:
            print(f"  {function}")
        return 1
    print(f"Function reference covers {len(functions)} registered functions.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
