#!/usr/bin/env python3
"""Run every ```sql block of the README and the documentation pages against the built extension.

Each page runs in one fresh session, in page order, so a block may use tables that an earlier block on the same page
created. Blocks that use a network, another extension or the reader's own files are skipped, and DuckDB may not install
an extension by itself, so the check gives the same result on every machine.
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

from run_sql_with_trace import duckdb_cli, sql_literal


ROOT = Path(__file__).resolve().parents[1]
# The reference has one-line usages in table rows; docs/function_examples.sql holds its runnable examples.
SKIPPED_PAGES = {"function_reference.md"}
SQL_BLOCK = re.compile(r"^```sql\n(.*?)^```", re.M | re.S)
EXTERNAL = re.compile(r"\b(INSTALL|ATTACH|read_csv|read_parquet|read_json|quack_serve)\b|\.(csv|parquet)'", re.I)


def doc_pages() -> list[Path]:
    return [ROOT / "README.md"] + [p for p in sorted((ROOT / "docs").glob("*.md")) if p.name not in SKIPPED_PAGES]


def runnable_blocks(text: str) -> list[str]:
    return [block for block in SQL_BLOCK.findall(text) if not EXTERNAL.search(block)]


def page_script(blocks: list[str], extension: str) -> str:
    parts = [".bail on", "SET autoinstall_known_extensions = false;", f"LOAD {sql_literal(extension)};"]
    for number, block in enumerate(blocks, 1):
        parts.append(f".print -- block {number}")
        parts.append(block.rstrip().rstrip(";") + "\n;" if not block.lstrip().startswith(".") else block.rstrip())
    return "\n".join(parts) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--duckdb", required=True)
    parser.add_argument("--extension", required=True)
    args = parser.parse_args()

    failures = 0
    total = 0
    for page in doc_pages():
        blocks = runnable_blocks(page.read_text(encoding="utf-8"))
        if not blocks:
            continue
        total += len(blocks)
        extension = str(Path(args.extension).resolve())
        result = subprocess.run(
            duckdb_cli(args.duckdb), input=page_script(blocks, extension), cwd=ROOT, capture_output=True, text=True
        )
        if result.returncode != 0 or result.stderr.strip():
            failures += 1
            last = [line for line in result.stdout.splitlines() if line.startswith("-- block ")]
            where = last[-1][3:] if last else "loading the extension"
            print(f"{page.relative_to(ROOT)}: {where} failed:\n{result.stderr.strip()}")
    if failures:
        return 1
    print(f"Documentation SQL check passed: {total} blocks.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
