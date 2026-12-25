#!/usr/bin/env python3
"""Check that the documented defaults match the built-in behavior of every scalar and aggregate function.

DuckDB binds a documented default as a constant, and the extension drops trailing constants that equal their default
so that the kernel applies its own (src/finance_extension.cpp). This check compares each call without optional
arguments to the same call with one default passed from a column, which the extension cannot drop.
"""
import argparse
import csv
import io
import subprocess
import sys

from function_examples import FunctionExample, Parameter, parse_examples
from generate_function_catalog import registration_sites
from run_sql_with_trace import duckdb_cli, sql_literal


ROWS = 400
PRICE = "100 + 5 * sin(i / 7.0) + (i % 11) / 10.0"
MATRIX = "[[0.04, 0.01], [0.01, 0.09]]"
OPTION = "fin_option_spec('call', 100, 105, 0.5, 0.03, 0.2, 0.01)"

# A value in range for each required parameter name, as SQL over the row number i.
SAMPLES = {
    "acquirer_net_income": "500.0",
    "acquirer_shares": "200.0",
    "alpha": "0.08",
    "ask": "101.0",
    "asset": "'a'",
    "asset_beta": "0.9",
    "barrier": "80.0",
    "barrier_type": "'down-out'",
    "beta": "0.9",
    "beta0": "0.04",
    "beta1": "-0.01",
    "beta2": "-0.005",
    "bid": "99.0",
    "calendar": "'NYSE'",
    "call_price": "8.0",
    "cashflows": "[-100.0, 60.0, 60.0]",
    "clean_price": "98.5",
    "close": PRICE,
    "cost_of_debt": "0.06",
    "cost_of_equity": "0.1",
    "coupon_rate": "0.05",
    "cov_matrix": MATRIX,
    "date": "DATE '2026-01-01' + i::INTEGER",
    "dates": "[DATE '2026-01-01', DATE '2027-01-01', DATE '2028-01-01']",
    "debt": "120.0",
    "debt_to_equity": "0.6",
    "debt_value": "300.0",
    "delta": "0.25",
    "denominator": "(i % 3)::DOUBLE",
    "df1": "0.97",
    "df2": "0.93",
    "discount_factor": "0.9",
    "discount_rate": "0.1",
    "ebit": "150.0",
    "end_date": "DATE '2027-02-28' + i::INTEGER",
    "equity_beta": "1.3",
    "equity_value": "700.0",
    "equity_vol": "0.4",
    "expiry_date": "DATE '2026-09-30'",
    "extreme": "100.0",
    "factor": "((i * 37) % 101)::DOUBLE",
    "forward": "100.0",
    "forward_return": "sin(i * 1.3) / 50",
    "future_value": "110.0",
    "high": f"{PRICE} + 1.5",
    "kappa": "2.0",
    "kind": "'call'",
    "last_coupon_date": "DATE '2026-01-15'",
    "log_r": "sin(i * 1.7) / 50",
    "lower": "80.0",
    "low": f"{PRICE} - 1.0",
    "matrix": MATRIX,
    "maturities": "[1.0, 2.0, 5.0]",
    "maturity": "5.0",
    "maturity_date": "DATE '2031-08-15' + i::INTEGER",
    "mean": "0.0",
    "mu": "[0.08, 0.12]",
    "new_shares": "40.0",
    "next_coupon_date": "DATE '2026-07-15'",
    "nu": "0.4",
    "numerator": "10.0",
    "omega": "0.000002",
    "open": f"{PRICE} + 0.25",
    "payment": "-12.0",
    "period": "3",
    "periods": "12.0",
    "present_value": "100.0",
    "price": "100.137",
    "principal": "1000.0",
    "profile": "[{'price_low': 1.0, 'price_high': 2.0, 'volume': 3.0}, {'price_low': 2.0, 'price_high': 3.0, 'volume': 5.0 + i}]",
    "put_price": "6.0",
    "pvalues": "[0.01, 0.04, 0.03, 0.2]",
    "q": "0.4",
    "r": "sin(i * 1.7) / 50 + 0.0004",
    "rate": "0.03",
    "rebate": "1.0",
    "retained_earnings": "300.0",
    "rho": "-0.3",
    "sales": "1100.0",
    "settlement_date": "DATE '2026-04-01'",
    "sigma": "0.3",
    "signed_volume": "(i % 7 - 3) * 10.0",
    "spec": OPTION,
    "spot": "100.0",
    "spread": "0.015",
    "start_date": "DATE '2026-01-31'",
    "stddev": "10.0",
    "strike": "105.0",
    "t": "2.0",
    "t1": "1.0",
    "t2": "2.0",
    "target_net_income": "80.0",
    "tau1": "1.8",
    "theta": "0.05",
    "tick": "0.25",
    "times": "[0.0, 1.0, 2.0]",
    "total_assets": "1000.0",
    "total_liabilities": "550.0",
    "ts": "TIMESTAMP '2026-06-01 22:30:00' + INTERVAL 1 HOUR * i",
    "ttm": "0.5",
    "v0": "0.04",
    "valuation_date": "DATE '2026-03-31'",
    "upper": "125.0",
    "var": "0.0185",
    "vol": "0.2",
    "volume": "100.0 + (i % 9)",
    "w": "1.0 + (i % 5)",
    "weights": "[0.6, 0.4]",
    "working_capital": "120.0",
    "x": "((i * 53) % 97)::DOUBLE - 48",
    "ytm": "0.045",
    "zero_rates": "[0.03, 0.035, 0.04]",
}
# The functions reject a missing value for these, or accept only constants.
OVERRIDES = {
    ("fin_american_implied_vol", "price"): "6.0",
    ("fin_loan_balance", "periods"): "12",
    ("fin_loan_schedule", "periods"): "12",
    ("fin_black76_implied_vol", "price"): "6.0",
    ("fin_bsm_implied_vol", "price"): "6.0",
    ("fin_digital_price", "price"): "6.0",
    ("fin_volume_profile", "price"): PRICE,
    ("fin_double_barrier_price", "barrier_type"): "'knock-out'",
    ("fin_sabr_fit", "strike"): "90.0 + i",
    ("fin_variance_swap_strike", "strike"): "90.0 + i",
    ("fin_sabr_vol", "beta"): "0.5",
    ("fin_sabr_vol", "alpha"): "2.0",
}
CONSTANT_ONLY = {"ma_type", "bins"}
CONSTANT_ONLY_IN = {("fin_trade_sign", "method")}
# bucket_volume has no usable default: its placeholder raises an error that explains how to choose one.
SKIPPED = {"fin_vpin"}


def sample(function: str, parameter: str) -> str:
    expression = OVERRIDES.get((function, parameter)) or SAMPLES.get(parameter)
    if expression is None:
        raise SystemExit(f"{function}: add a sample value for the required parameter {parameter!r}")
    return expression


def checks(example: FunctionExample, aggregate: bool) -> list[str]:
    queries = []
    for signature in example.signatures:
        optional = [parameter for parameter in signature if parameter.default]
        if not optional:
            continue
        required = [parameter for parameter in signature if not parameter.default]
        arguments = [f'"{p.name}" := {sample(example.name, p.name)}' for p in required]
        order = " ORDER BY i" if aggregate else ""

        def call(extra: list[Parameter]) -> str:
            values = []
            for p in extra:
                constant = p.name in CONSTANT_ONLY or (example.name, p.name) in CONSTANT_ONLY_IN
                column = p.default if constant or p.default == "NULL" else f'd."{p.name}"'
                values.append(f'"{p.name}" := {column}')
            return f"{example.name}({', '.join(arguments + values)}{order})"

        columns = ", ".join(f'{p.default} AS "{p.name}"' for p in optional)
        for extra in [[p] for p in optional] + ([optional] if len(optional) > 1 else []):
            omitted, explicit = call([]), call(extra)
            equal = "count(a) > 0 AND bool_and(a IS NOT DISTINCT FROM b)"
            label = f"{example.name}({', '.join(str(p) for p in extra)})"
            queries.append(
                f"SELECT {sql_literal(label)} AS name, {equal} AS ok FROM (SELECT {omitted} AS a, {explicit} AS b "
                f"FROM range({ROWS}) AS rows(i), (SELECT * FROM (SELECT {columns}) LIMIT 1) AS d)"
            )
    return queries


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--duckdb", required=True, help="DuckDB shell")
    parser.add_argument("--extension", required=True, help="finance extension to load")
    args = parser.parse_args()

    kinds = {name: kind for name, (_, kind) in registration_sites().items()}
    queries = []
    for example in parse_examples():
        if kinds[example.name] in ("scalar", "aggregate") and example.name not in SKIPPED:
            queries += checks(example, kinds[example.name] == "aggregate")
    script = f".bail off\nLOAD {sql_literal(args.extension)};\n.mode csv\n.headers off\n" + ";\n".join(queries) + ";\n"
    process = subprocess.run([*duckdb_cli(args.duckdb), ":memory:"], input=script, capture_output=True, text=True)
    rows = [row for row in csv.reader(io.StringIO(process.stdout)) if len(row) == 2]
    failures = [name for name, ok in rows if ok != "true"]
    if process.stderr.strip() or failures or len(rows) != len(queries):
        print("Documented defaults that do not match the function:")
        for name in failures:
            print(f"  {name}")
        print(process.stderr.strip()[:4000])
        return 1
    print(f"Checked {len(rows)} documented defaults.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
