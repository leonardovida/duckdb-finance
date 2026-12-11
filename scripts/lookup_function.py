#!/usr/bin/env python3
"""Look up a DuckDB Finance function in the local catalog without building DuckDB."""
import argparse
import json
import sys
from pathlib import Path


CATALOG = Path(__file__).resolve().parents[1] / "docs" / "function_catalog.jsonl"


def matches(entries, query, kind=None):
    query = query.strip().casefold()
    terms = query.split()
    found = []
    for entry in entries:
        if kind and entry["kind"] != kind:
            continue
        if entry["name"] == query:
            return [entry]
        text = " ".join(entry[field] for field in ("name", "usage", "purpose", "returns")).casefold()
        if all(term in text for term in terms):
            found.append(entry)
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("query", help="function name or quoted keywords, e.g. 'bond duration'")
    parser.add_argument("--kind", choices=("scalar", "aggregate", "macro", "table"))
    parser.add_argument("--json", action="store_true", help="print matching catalog entries as JSON Lines")
    args = parser.parse_args()
    if not args.query.strip():
        parser.error('provide a search, e.g. make lookup Q="bond duration"')
    with CATALOG.open(encoding="utf-8") as source:
        results = matches(map(json.loads, source), args.query, args.kind)
    if not results:
        print(f"No finance function matches {args.query!r}. Try fewer keywords.", file=sys.stderr)
        return 1
    for entry in results:
        if args.json:
            print(json.dumps(entry, ensure_ascii=False))
        elif len(results) == 1:
            print(f"{entry['usage']}  [{entry['kind']}]\n{entry['purpose']}\n{entry['returns']}\n")
            print(entry["example"])
        else:
            print(f"{entry['name']}  [{entry['kind']}]  {entry['purpose']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
