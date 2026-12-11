import json
import unittest

from lookup_function import CATALOG, matches


class LookupTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.entries = [json.loads(line) for line in CATALOG.read_text(encoding="utf-8").splitlines()]

    def test_exact_name_beats_cross_references(self):
        self.assertEqual(matches(self.entries, "  FIN_IRR "), [e for e in self.entries if e["name"] == "fin_irr"])

    def test_unordered_terms_and_kind(self):
        rows = matches(self.entries, "duration BOND", "scalar")
        self.assertIn("fin_bond_duration", [row["name"] for row in rows])
        self.assertTrue(all(row["kind"] == "scalar" for row in rows))
        self.assertEqual(matches(self.entries, "fin_bond_duration", "aggregate"), [])

    def test_absent_function(self):
        self.assertEqual(matches(self.entries, "no-such-function"), [])
