#!/usr/bin/env python3
"""Look up DuckDB Finance functions in the local catalog without building DuckDB.

The ranking matches the SQL function fin_help (src/table_functions/help.inc).
"""
import argparse
import difflib
import json
import re
import sys
from pathlib import Path


CATALOG = Path(__file__).resolve().parents[1] / "docs" / "function_catalog.jsonl"
FILLER = {
    "a", "an", "and", "at", "by", "calculate", "compute", "fin", "for", "from", "how", "in", "of", "on", "the", "to",
    "with",
}
PARTIAL_MATCHES = 10


def search_terms(query):
    words = [
        word[:-1] if len(word) > 3 and word.endswith("s") and not word.endswith("ss") else word
        for word in re.findall(r"[a-z0-9]+", query.lower())
    ]
    return [word for word in words if word not in FILLER]


def contains(text, term):
    """Terms of up to three letters must be whole words: "iv" is not in "dividend"."""
    text = text.lower()
    return term in text if len(term) > 3 else term in re.findall(r"[a-z0-9]+", text)


def score(entry, term):
    name = entry["name"].removeprefix("fin_")
    if term in name.split("_"):
        return 8
    if contains(name, term):
        return 5
    if contains(entry["keywords"], term):
        return 6
    if contains(entry["purpose"], term) or contains(entry["category"], term):
        return 3
    return 1 if contains(entry["returns"], term) else 0


def contains_phrase(entry, phrase):
    return any(phrase in entry[field].replace("_", " ").lower() for field in ("name", "keywords", "purpose"))


def matches(entries, query, kind=None):
    """Entries that match the query, best first: an exact name, every word, most words, or a similar name."""
    exact = query.strip().lower()
    entries = list(entries)
    for entry in entries:
        if entry["name"] in (exact, f"fin_{exact}"):
            return [entry] if not kind or entry["kind"] == kind else []
    entries = [entry for entry in entries if not kind or entry["kind"] == kind]
    terms = search_terms(query)
    ranked = []
    for entry in entries:
        scores = [score(entry, term) for term in terms]
        if len(terms) > 1 and contains_phrase(entry, exact):
            scores.append(10)
        if any(scores):
            ranked.append((-sum(map(bool, scores[: len(terms)])), -sum(scores), entry["name"], entry))
    ranked.sort(key=lambda row: row[:3])
    complete = bool(ranked) and -ranked[0][0] == len(terms)
    if complete or (ranked and " " in exact):
        found = [entry for matched, _, _, entry in ranked if matched == ranked[0][0]]
        return found if complete else found[:PARTIAL_MATCHES]
    names = {entry["name"].removeprefix("fin_"): entry for entry in entries}
    return [names[name] for name in difflib.get_close_matches(exact.removeprefix("fin_"), names, n=5, cutoff=0.75)]


def signature(entry):
    calls = [f"{entry['name']}({', '.join(parameters)})" for parameters in entry["parameters"]]
    return " | ".join(calls) or entry["usage"]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("query", nargs="+", help="function names or keywords, e.g. fin_sharpe or bond duration")
    parser.add_argument("--kind", choices=("scalar", "aggregate", "macro", "table"))
    parser.add_argument("--json", action="store_true", help="print matching catalog entries as JSON Lines")
    args = parser.parse_args()
    query = " ".join(args.query).strip()
    if not query:
        parser.error('provide a search, e.g. make lookup Q="bond duration"')
    with CATALOG.open(encoding="utf-8") as source:
        entries = [json.loads(line) for line in source]
    # Several function names give one full entry each.
    by_name = {entry["name"]: entry for entry in entries if not args.kind or entry["kind"] == args.kind}
    names = query.lower().replace(",", " ").split()
    named = len(names) > 1 and all(name in by_name for name in names)
    results = [by_name[name] for name in names] if named else matches(entries, query, args.kind)
    if not results:
        print(f"No finance function matches {query!r}. Try other keywords.", file=sys.stderr)
        return 1
    for entry in results:
        if args.json:
            print(json.dumps(entry, ensure_ascii=False))
        elif named or len(results) == 1:
            print(f"{signature(entry)}  [{entry['kind']}]\n{entry['purpose']}\n{entry['returns']}\n\n{entry['example']}\n")
        else:
            print(f"{entry['name']}  [{entry['kind']}]  {entry['purpose']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
