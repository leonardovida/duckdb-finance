import unittest

from check_release_metadata import DESCRIPTION, pin_manifest, read
from prepare_release import VERSION_SITES, draft_notes, next_version, replace_version


class PrepareReleaseTests(unittest.TestCase):
    def test_bumps(self):
        self.assertEqual(next_version("0.3.9", "patch"), "0.3.10")
        self.assertEqual(next_version("0.3.9", "minor"), "0.4.0")
        self.assertEqual(next_version("0.3.9", "major"), "1.0.0")
        self.assertEqual(next_version("0.3.9", "0.3.12"), "0.3.12")

    def test_rejects_old_and_malformed_versions(self):
        for version in ("0.3.9", "0.3.8", "0.2.99", "v0.4.0", "0.4", "next"):
            with self.subTest(version=version), self.assertRaises(ValueError):
                next_version("0.3.9", version)

    def test_every_version_site_is_found_once(self):
        for path, pattern in VERSION_SITES.items():
            with self.subTest(path=path.name):
                self.assertIn("98.76.54", replace_version(read(path), pattern, "98.76.54"))

    def test_pin_changes_only_version_and_ref(self):
        before = read(DESCRIPTION).replace("  license: MIT\n", "  license: MIT\n  test_config: '{}'\n")
        after = pin_manifest(before, "9.8.7", "a" * 40)
        changed = [new for old, new in zip(before.splitlines(), after.splitlines(), strict=True) if old != new]
        self.assertEqual(changed, ["  version: 9.8.7", "  ref: " + "a" * 40])

    def test_notes_link_pull_requests(self):
        self.assertEqual(
            draft_notes(["fix a thing (#12)", "Direct commit"]),
            "## Changes\n\n- Fix a thing. [#12](https://github.com/leonardovida/duckdb-finance/pull/12)\n"
            "- Direct commit.\n",
        )


if __name__ == "__main__":
    unittest.main()
