#!/usr/bin/env python3
"""Set the version of the next release in every file that states it, and draft its release notes.

    python3 scripts/prepare_release.py patch      # or minor, major, or an exact X.Y.Z

Release notes that already exist are kept. A draft lists the commits since the previous release tag, so it needs a
checkout with tags. Commit the result through a pull request: merging it to main starts the release workflow.
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

from check_release_metadata import DESCRIPTION, EXTENSION_CONFIG, ROOT, SEMVER, VCPKG_MANIFEST, field, read


GOLD_TESTS = ROOT / "test" / "sql" / "gold_tests.sql"
NOTES = ROOT / ".github" / "release-notes"
REPOSITORY = "https://github.com/leonardovida/duckdb-finance"
# Each pattern keeps the text around the version in its first and last group.
VERSION_SITES = {
    DESCRIPTION: r"(?m)^(  version: )\S+()$",
    EXTENSION_CONFIG: r"(?m)^(\s*EXTENSION_VERSION )\S+()$",
    VCPKG_MANIFEST: r'("version-string": ")[^"]+(")',
    GOLD_TESTS: r"(assert_eq\('release version', fin_version\(\), 'finance )[^']+('\))",
}


def next_version(current: str, bump: str) -> str:
    major, minor, patch = map(int, current.split("."))
    if bump == "major":
        return f"{major + 1}.0.0"
    if bump == "minor":
        return f"{major}.{minor + 1}.0"
    if bump == "patch":
        return f"{major}.{minor}.{patch + 1}"
    if not SEMVER.fullmatch(bump):
        raise ValueError(f"expected patch, minor, major or X.Y.Z, got {bump!r}")
    if tuple(map(int, bump.split("."))) <= (major, minor, patch):
        raise ValueError(f"version {bump} is not newer than {current}")
    return bump


def replace_version(text: str, pattern: str, version: str) -> str:
    replaced, count = re.subn(pattern, rf"\g<1>{version}\g<2>", text)
    if count != 1:
        raise ValueError(f"expected exactly one version matching {pattern}, found {count}")
    return replaced


def draft_notes(subjects: list[str]) -> str:
    lines = []
    for subject in subjects:
        match = re.fullmatch(r"(.*\S)\s+\(#(\d+)\)", subject)
        title, link = (match[1], f" [#{match[2]}]({REPOSITORY}/pull/{match[2]})") if match else (subject, "")
        lines.append(f"- {title[0].upper()}{title[1:].rstrip('.')}.{link}")
    return "## Changes\n\n" + "\n".join(lines) + "\n"


def commits_since(tag: str) -> list[str]:
    log = subprocess.run(["git", "log", "--first-parent", "--format=%s", f"{tag}..HEAD"],
                         cwd=ROOT, capture_output=True, text=True)
    if log.returncode:
        raise ValueError(f"cannot list the commits since {tag}; fetch tags or write the notes by hand: {log.stderr.strip()}")
    return [line for line in log.stdout.splitlines() if line]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("version", help="patch, minor, major or X.Y.Z")
    args = parser.parse_args()
    current = field(read(DESCRIPTION), "version")
    try:
        if not current or not SEMVER.fullmatch(current):
            raise ValueError(f"invalid current version {current!r}")
        version = next_version(current, args.version)
        updates = {path: replace_version(read(path), pattern, version) for path, pattern in VERSION_SITES.items()}
        notes = NOTES / f"v{version}.md"
        if not notes.exists():
            subjects = commits_since(f"v{current}")
            if not subjects:
                raise ValueError(f"nothing to release: no commits since v{current}")
            updates[notes] = draft_notes(subjects)
    except ValueError as error:
        print(f"prepare_release: {error}", file=sys.stderr)
        return 1
    for path, text in updates.items():
        path.write_text(text, encoding="utf-8")
    print(version)
    return 0


if __name__ == "__main__":
    sys.exit(main())
