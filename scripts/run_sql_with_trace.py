#!/usr/bin/env python3
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def split_statements(sql: str) -> list[str]:
    statements: list[str] = []
    start = 0
    in_string = False
    escape_string = False
    in_identifier = False
    in_line_comment = False
    block_comment_depth = 0
    dollar_quote: str | None = None
    continuation_whitespace = re.compile(r"(?:[ \t\f\r\n]|--[^\r\n]*)*")
    i = 0

    while i < len(sql):
        current = sql[i]
        if dollar_quote is not None:
            if sql.startswith(dollar_quote, i):
                i += len(dollar_quote)
                dollar_quote = None
            else:
                i += 1
            continue
        if in_line_comment:
            if current in "\r\n":
                in_line_comment = False
            i += 1
            continue
        if block_comment_depth:
            if sql.startswith("/*", i):
                block_comment_depth += 1
                i += 2
            elif sql.startswith("*/", i):
                block_comment_depth -= 1
                i += 2
            else:
                i += 1
            continue
        if in_string:
            if escape_string and current == "\\" and i + 1 < len(sql):
                i += 2
                continue
            if current == "'" and i + 1 < len(sql) and sql[i + 1] == "'":
                i += 2
                continue
            if current == "'":
                if escape_string:
                    # DuckDB retains E-string escapes in newline-concatenated
                    # literal fragments, including intervening line comments.
                    whitespace = continuation_whitespace.match(sql, i + 1)
                    assert whitespace is not None
                    next_quote = whitespace.end()
                    if (
                        ("\n" in whitespace.group() or "\r" in whitespace.group())
                        and sql[next_quote:next_quote + 1] == "'"
                    ):
                        i = next_quote + 1
                        continue
                in_string = False
            i += 1
            continue
        if in_identifier:
            if current == '"' and i + 1 < len(sql) and sql[i + 1] == '"':
                i += 2
                continue
            if current == '"':
                in_identifier = False
            i += 1
            continue
        if sql.startswith("--", i):
            in_line_comment = True
            i += 2
            continue
        if sql.startswith("/*", i):
            block_comment_depth = 1
            i += 2
            continue
        if current == "'":
            in_string = True
            escape_string = (
                i > 0
                and sql[i - 1] in "eE"
                and (
                    i == 1
                    or not (sql[i - 2].isalnum() or sql[i - 2] in "_$" or ord(sql[i - 2]) >= 128)
                )
            )
        elif current == '"':
            in_identifier = True
        elif current == "$":
            match = re.match(r"\$(?:[A-Za-z_][A-Za-z0-9_]*)?\$", sql[i:])
            if match:
                dollar_quote = match.group(0)
                i += len(dollar_quote)
                continue
        elif current == ";":
            statement = sql[start : i + 1].strip()
            if statement:
                statements.append(statement)
            start = i + 1
        i += 1

    trailing = sql[start:].strip()
    if trailing:
        statements.append(trailing)
    return statements


def preview(statement: str) -> str:
    return " ".join(statement.split())


def duckdb_cli(duckdb: str) -> list[str]:
    """Run isolated tests without applying a developer's ~/.duckdbrc."""
    return [duckdb, "-no-agent", "-init", os.devnull, "-unsigned"]


def sql_literal(value: str) -> str:
    return "'" + value.replace("'", "''") + "'"


def profile_path(output: Path, index: int) -> Path:
    return Path(str(output) + ".d") / f"statement-{index:04d}.json"


DONE_MARKER = "duckdb-finance: finished statement "


def last_finished_statement(output: str) -> int:
    """The highest statement number that the shell confirmed, or 0."""
    finished = re.findall(rf"^{re.escape(DONE_MARKER)}(\d+)\r?$", output, re.MULTILINE)
    return max(map(int, finished), default=0)


def run_prefix(args: argparse.Namespace, statements: list[str], count: int, *, trace: bool, output=None) -> int:
    """Run the first `count` statements. `output` receives the results and a marker line after every statement."""
    stderr = None if trace else subprocess.DEVNULL
    process = subprocess.Popen(
        duckdb_cli(args.duckdb),
        stdin=subprocess.PIPE,
        stdout=subprocess.DEVNULL if output is None else output,
        stderr=stderr,
        text=True,
    )
    assert process.stdin is not None
    try:
        process.stdin.write(f".bail on\nLOAD {sql_literal(args.extension)};\n")
        profile_output = getattr(args, "profile_output", None)
        if profile_output and trace:
            process.stdin.write("PRAGMA enable_profiling='json';\n")
        process.stdin.flush()
        for index, statement in enumerate(statements[:count], start=1):
            if profile_output and trace:
                path = profile_path(profile_output, index).resolve()
                process.stdin.write(f"PRAGMA profiling_output={sql_literal(str(path))};\n")
            if trace:
                print(
                    f"duckdb-finance: running statement {index}: {preview(statement)}",
                    file=sys.stderr,
                    flush=True,
                )
            process.stdin.write(statement + "\n")
            if output is not None and statement.endswith(";"):
                process.stdin.write(f".print {DONE_MARKER}{index}\n")
            process.stdin.flush()
        process.stdin.close()
    except BrokenPipeError:
        return process.wait()
    return process.wait()


def find_first_failing_statement(args: argparse.Namespace, statements: list[str]) -> int | None:
    low = 1
    high = len(statements)
    result: int | None = None
    while low <= high:
        mid = (low + high) // 2
        print(f"duckdb-finance: checking statements 1..{mid}", file=sys.stderr, flush=True)
        if run_prefix(args, statements, mid, trace=False) == 0:
            low = mid + 1
        else:
            result = mid
            high = mid - 1
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description="Run DuckDB SQL while printing the current statement.")
    parser.add_argument("--duckdb", required=True, help="Path to the DuckDB shell")
    parser.add_argument("--extension", required=True, help="Path to the loadable extension")
    parser.add_argument("sql_file", type=Path)
    parser.add_argument("--profile-output", type=Path, help="Save per-statement profiles in PATH.d and the last profile at PATH")
    args = parser.parse_args()

    statements = split_statements(args.sql_file.read_text(encoding="utf-8"))
    if args.profile_output:
        profile_directory = Path(str(args.profile_output) + ".d")
        profile_directory.mkdir(parents=True, exist_ok=True)
        args.profile_output.unlink(missing_ok=True)
        # A rerun must not mistake an old profile for a newly executed query.
        for index in range(1, len(statements) + 1):
            profile_path(args.profile_output, index).unlink(missing_ok=True)
    with tempfile.TemporaryFile("w+", encoding="utf-8", errors="replace") as output:
        status = run_prefix(args, statements, len(statements), trace=True, output=output)
        output.seek(0)
        finished = last_finished_statement(output.read()) if status > 0 else 0
    if args.profile_output:
        profiles = [
            {"statement": index, "sql": statement,
             "profile": str(profile_path(args.profile_output, index).resolve())
                        if profile_path(args.profile_output, index).exists() else None}
            for index, statement in enumerate(statements, start=1)
        ]
        (profile_directory / "statements.json").write_text(json.dumps(profiles, indent=2) + "\n", encoding="utf-8")
        written = [entry["profile"] for entry in profiles if entry["profile"]]
        if written:
            shutil.copyfile(written[-1], args.profile_output)
    if status == 0:
        return 0

    if 0 < finished < len(statements):
        # The shell stops at the first error, so the statement after the last finished one failed.
        failing = finished + 1
    else:
        print("duckdb-finance: SQL failed; bisecting first failing statement", file=sys.stderr, flush=True)
        failing = find_first_failing_statement(args, statements)
    if failing is not None:
        print(
            f"duckdb-finance: first failing statement {failing}: {preview(statements[failing - 1])}",
            file=sys.stderr,
            flush=True,
        )
    return status


if __name__ == "__main__":
    sys.exit(main())
