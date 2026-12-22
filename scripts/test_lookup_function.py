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

    def test_keywords_rank_the_intended_function_first(self):
        for query, expected in {
            "expected shortfall": "fin_expected_shortfall",
            "value at risk": "fin_var",
            "standard deviation annualized": "fin_volatility",
            "black scholes price": "fin_bsm_price",
            "yield to maturity": "fin_bond_ytm",
            "sharpe": "fin_sharpe",
            "bollinger bands": "fin_bbands",
            "candles": "fin_ohlc",
            "equity curve": "fin_nav",
        }.items():
            with self.subTest(query=query):
                self.assertEqual(matches(self.entries, query)[0]["name"], expected)

    def test_partial_and_misspelled_queries_fall_back_to_the_closest_functions(self):
        partial = [row["name"] for row in matches(self.entries, "drawdown of my crypto wallet")]
        self.assertIn("fin_max_drawdown", partial)
        self.assertLessEqual(len(partial), 10)
        self.assertEqual(matches(self.entries, "fin_volatilty")[0]["name"], "fin_volatility")

    def test_absent_function(self):
        self.assertEqual(matches(self.entries, "zzzqq"), [])
