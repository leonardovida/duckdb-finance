#!/usr/bin/env python3
import argparse
import json
import re
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DESCRIPTION = ROOT / "community-extension" / "description.yml"
EXTENSION_CONFIG = ROOT / "extension_config.cmake"
VCPKG_MANIFEST = ROOT / "vcpkg.json"
SEMVER = re.compile(r"^\d+\.\d+\.\d+$")
SHA = re.compile(r"^[0-9a-f]{40}$")


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def field(text: str, name: str) -> str | None:
    match = re.search(rf"(?m)^\s*{re.escape(name)}:\s*(\S+)\s*$", text)
    return match.group(1) if match else None


def render_exact_ref(text: str, sha: str) -> str:
    if not SHA.fullmatch(sha):
        raise ValueError(f"release SHA must be a 40-character lowercase hex commit, got {sha!r}")
    rendered, count = re.subn(r"(?m)^(\s*ref:\s*)\S+\s*$", rf"\g<1>{sha}", text)
    if count != 1:
        raise ValueError("community-extension/description.yml must contain exactly one repo.ref entry")
    return rendered


def pin_manifest(text: str, version: str, sha: str) -> str:
    """Point a catalog manifest to a release and leave its other fields, which reviewers may have edited, alone."""
    pinned, count = re.subn(r"(?m)^(  version:[ ]*)\S+[ ]*$", rf"\g<1>{version}", text)
    if count != 1:
        raise ValueError("the catalog manifest must contain exactly one extension.version entry")
    return render_exact_ref(pinned, sha)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--tag", help="release tag, for example v0.1.0")
    parser.add_argument("--sha", help="exact commit SHA to render into the community extension manifest")
    parser.add_argument("--render", type=Path, help="write a release-ready manifest with repo.ref pinned to --sha")
    parser.add_argument("--pin", type=Path, help="set version and repo.ref in an existing manifest to this release and --sha")
    args = parser.parse_args()

    text = read(DESCRIPTION)
    extension_config = read(EXTENSION_CONFIG)
    errors: list[str] = []

    try:
        vcpkg_manifest = json.loads(read(VCPKG_MANIFEST))
    except (OSError, json.JSONDecodeError) as exc:
        vcpkg_manifest = {}
        errors.append(f"vcpkg.json must be valid JSON: {exc}")
    if not isinstance(vcpkg_manifest, dict):
        vcpkg_manifest = {}
        errors.append("vcpkg.json must contain a JSON object")

    version = field(text, "version")
    extension_version_match = re.search(r"(?m)^\s*EXTENSION_VERSION\s+(\S+)\s*$", extension_config)
    extension_version = extension_version_match.group(1) if extension_version_match else None
    vcpkg_version = vcpkg_manifest.get("version-string")
    repo = field(text, "github")
    ref = field(text, "ref")
    license_name = field(text, "license")

    if not version or not SEMVER.fullmatch(version):
        errors.append("extension.version must be a plain MAJOR.MINOR.PATCH value")
    if extension_version != version:
        errors.append("extension_config.cmake EXTENSION_VERSION must match extension.version")
    if vcpkg_version != version:
        errors.append("vcpkg.json version-string must match extension.version")
    if repo != "leonardovida/duckdb-finance":
        errors.append("repo.github must be leonardovida/duckdb-finance")
    if not ref or (ref != "main" and not SHA.fullmatch(ref)):
        errors.append("repo.ref must be main for development or an exact 40-character commit SHA for submission")
    if license_name != "MIT":
        errors.append("extension.license must be MIT")
    if "licence:" in text:
        errors.append("use extension.license, not extension.licence")

    if args.tag:
        expected = args.tag[1:] if args.tag.startswith("v") else args.tag
        if expected != version:
            errors.append(f"tag {args.tag} does not match extension.version {version}")

    if (args.render or args.pin) and not args.sha:
        errors.append("--render and --pin require --sha")

    if errors:
        print("Release metadata check failed:")
        for error in errors:
            print(f"  {error}")
        return 1

    if args.pin:
        args.pin.write_text(pin_manifest(read(args.pin), version, args.sha), encoding="utf-8")
        print(f"Pinned {args.pin} to finance {version}")
    if args.render:
        rendered = render_exact_ref(text, args.sha)
        args.render.parent.mkdir(parents=True, exist_ok=True)
        args.render.write_text(rendered, encoding="utf-8")
        print(f"Rendered release manifest to {args.render}")
    if not args.render and not args.pin:
        print(f"Release metadata is valid for finance {version}.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
