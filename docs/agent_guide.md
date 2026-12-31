---
layout: default
title: Agent Guide
description: Lookup commands, conventions, pitfalls, and checklists for agents that write DuckDB Finance SQL or change the extension.
permalink: /agent-guide/
nav_order: 3
---

# Agent Guide

This page is for automated agents. It is self-contained: read it top to bottom
once, then use the lookup commands instead of loading whole pages. The
[Function Reference]({{ '/function-reference/' | relative_url }}) is about
190 KB; do not read it in full.

A plain-text index of the documentation is published at
[`llms.txt`]({{ '/llms.txt' | relative_url }}).

## Facts

- The extension is called `finance`. Load it with
  `INSTALL finance FROM community; LOAD finance;`.
- It registers 479 functions, all named `fin_*`. It targets DuckDB v2.0.1.
- Functions are local and deterministic. Nothing fetches market data, curves,
  or calendars from a network.
- Check the loaded version with `SELECT fin_version();`.

## Look Up A Function

**A DuckDB session with the extension loaded.** Ask the extension, by name or
by keywords. The best match comes first:

```sql
-- One function: signature with defaults, contract, runnable example
FROM fin_help('fin_bsm_price');

-- Search by task
SELECT name, kind, signature, description FROM fin_help('value at risk') LIMIT 5;

-- Everything in one area
SELECT name, signature FROM fin_help() WHERE category = 'Options And Volatility Models';
```

A misspelled name returns similar names. A question that no function matches
in full returns the closest ones, so read the description before using a result.

`fin_help` was added in 0.3.5. In older versions, or to see argument types,
use DuckDB's catalog:

```sql
SELECT function_type, parameters, parameter_types, return_type, description, examples
FROM duckdb_functions()
WHERE function_name = 'fin_bsm_price';
```

**A repository checkout.** `make lookup` searches the same entries without a
build. The catalog file has one JSON object per line with `name`, `kind`,
`category`, `usage`, `parameters`, `purpose`, `returns`, `keywords`, `example`,
and `source`:

```sh
make lookup Q="bond duration"
python3 scripts/lookup_function.py fin_sharpe fin_var          # several functions in full
python3 scripts/lookup_function.py fin_bsm_price --json
rg '"name": "fin_bsm_price"' docs/function_catalog.jsonl
rg -i 'drawdown' docs/function_catalog.jsonl | jq -r '[.name, .kind, .purpose] | @tsv'
jq -r 'select(.category == "Options And Volatility Models") | .name' docs/function_catalog.jsonl
```

For the prose reference, each function is exactly one table row that starts
with its name, so one anchored search returns the full contract:

```sh
rg '^\| `fin_bsm_price` ' docs/function_reference.md
rg -A3 '^-- fin_bsm_price\b' docs/function_examples.sql
rg -n 'fin_bsm_price\(' test/sql/gold_tests.sql
```

**Only the website.** Fetch
[`function_catalog.jsonl`]({{ '/function_catalog.jsonl' | relative_url }}) and
filter it, or use a direct link such as
[`fin_bsm_all`]({{ '/function-reference/#fin_bsm_all' | relative_url }}).
The JSON `parameters` field lists each signature with its defaults, for example
`["r", "annualization := 252", "ddof := 1"]`. When the catalog and the running
session differ in version, follow the session.

Read the source (`source` in the catalog names the registering file) only when
the reference row does not answer an edge-case question.

## Function Kinds

The catalog `kind` field and `duckdb_functions().function_type` tell you how a
function is called.

| Kind | Count | Call shape | Notes |
|---|---|---|---|
| `scalar` | 174 | `SELECT fin_bsm_price('call', 100, 100, 1, 0.05, 0.2)` | Native C++. One value per row. |
| `aggregate` | 120 | `SELECT fin_sharpe(r, 0.0, 252) FROM t` | Native C++. Also valid with `OVER (...)`. |
| `macro` | 152 | `SELECT fin_cagr(r, annualization := 12) FROM t` | SQL macro, scalar or aggregate; some wrap a native aggregate. Only the aggregate macros listed in the reference run over a window frame. |
| `table` | 33 | `SELECT * FROM fin_calendar('NYSE', DATE '2026-01-01', DATE '2026-01-31')` | Used in `FROM`. Several take a table or view name and column names as strings. |

## Conventions That Apply Everywhere

| Topic | Rule |
|---|---|
| Optional parameters | Have defaults. Name any subset: `fin_volatility(r, ddof := 0)`. |
| Rates, returns, volatility, dividend yield | Decimals. `0.05` is 5%, `0.20` is 20% vol. |
| Basis points | Only where the name says `bps` (`fin_bps`, `fin_from_bps`, `fin_spread_bps`). |
| Time to expiry `ttm` | Year fraction. The caller converts dates with `fin_yearfrac`. |
| Annualization | Observations per year, default 252. Pass 12 for monthly data, 52 for weekly. |
| Risk-free rate, MAR, thresholds in risk aggregates | Annual decimal, converted to a per-period rate as `(1 + rate)^(1/annualization) - 1`. |
| Currency | A label. No function converts between currencies; multiply by your own rate first. |
| Notional | Pricing functions return per-unit values. Multiply by quantity yourself. |
| Integer parameters | `BIGINT`; `INTEGER` columns bind. |
| Date parameters | `DATE`, `TIMESTAMP`, or `TIMESTAMPTZ`; the time of day is dropped. |
| Ordering argument `ts` | Integer, `DOUBLE`, `DATE`, `TIMESTAMP`, `TIMESTAMP_NS`, or `TIMESTAMPTZ`. Nanosecond epochs and 64-bit ids order exactly. |
| Numeric time in `fin_twap` and the `fin_exp_decay_*` family | Read as `DOUBLE`, which resolves a present-day nanosecond epoch to 256 ns. Subtract a start value first for tick data. |
| Option kind | `'call'` or `'put'`. |
| Vectors and matrices | `DOUBLE[]` and `DOUBLE[][]`, for example `[[0.04, 0.01], [0.01, 0.09]]`. |

## Errors And NULLs

| Situation | Result |
|---|---|
| `NULL` argument to a scalar | `NULL` for that row. |
| Numeric domain failure in a scalar (negative volatility, invalid periodic base, solver finds no root) | `NULL` for that row. The query continues. |
| Unknown configuration string (day count, compounding, option kind, method, calendar) | Error that starts with the function name, such as `fin_yearfrac: unknown day-count convention 'ACT/999'`. |
| Invalid constant parameter of an aggregate (confidence outside (0, 1), non-positive annualization, period out of range) | Error that starts with the function name. |
| NaN or infinite observation inside an aggregate group | `NULL` for that group. `fin_outlier_count` ignores such rows instead. |
| Too few observations (for example Sharpe of one row, an indicator before its warm-up) | `NULL`. |
| Order-dependent aggregate without an order, merged in parallel | Error `rows reached the aggregate in an undefined order`. |

To make bad inputs fail a pipeline, validate first with `fin_is_price`,
`fin_validate_ohlc`, `fin_validate_return`, or a `WHERE ... IS NULL` check on
the result.

## Pitfalls

1. **Percent instead of decimal.** `fin_bsm_price('call', 100, 100, 1, 5, 20)`
   prices with a 500% rate and 2000% vol. Write `0.05, 0.20`.
2. **Missing order.** Drawdowns, technical indicators, EWMA, GARCH, IV rank,
   Yang-Zhang, and bipower variation depend on row order. Write
   `fin_max_drawdown(r ORDER BY ts)` or use a window with `ORDER BY`. Add a
   tiebreaker when `ts` has duplicates.
3. **Expecting a series from a grouped call.** `fin_rsi(close, 14 ORDER BY ts)`
   returns the value at the last row. For one value per row use
   `OVER (PARTITION BY symbol ORDER BY ts ROWS BETWEEN UNBOUNDED PRECEDING AND CURRENT ROW)`.
4. **Expecting the period to choose the window.** In a sliding frame the
   indicator is computed from the frame rows only, so recursive indicators
   (EMA, RSI, MACD, ATR, ADX) restart at the frame start. Use the running
   frame above for the standard series.
5. **Passing prices to a return function.** `fin_sharpe`, `fin_volatility`,
   `fin_var` and the drawdown functions take decimal returns. Compute them
   first with `fin_simple_return(close, lag(close) OVER (ORDER BY ts))`.
   Technical indicators such as `fin_rsi` take prices.
6. **Passing a relation where a name is expected.** Table functions such as
   `fin_normalize_returns`, `fin_tick_bars`, `fin_bootstrap_curve`, and
   `fin_portfolio_return_table` take the table or view name and its column
   names as strings: `fin_tick_bars('trades', 'ts', 'price', 100)`.
   For a file scan or subquery, pass a parenthesized query as the name:
   `fin_tick_bars('(FROM read_parquet(''trades.parquet''))', 'ts', 'price', 100)`.
7. **Windowing a multi-aggregate macro.** Macros that combine several
   aggregates (for example `fin_performance`) cannot run with `OVER`. Call
   the single metrics instead: `fin_calmar(r, ts) OVER w`.
   The conventions in the function reference list the macros that do run.
   Grouped calls to a macro reject `FILTER`, `DISTINCT` and `ORDER BY`; filter
   inside the argument instead: `fin_win_rate(CASE WHEN r <> 0 THEN r END)`.
8. **Struct results.** Functions such as `fin_bsm_greeks`, `fin_macd`, and
   `fin_bbands` return a `STRUCT`. Read a field with
   `(fin_bsm_greeks(spec)).delta`, or expand with `SELECT unnest(...)`.
9. **Summing incompatible risks.** Delta, DV01, and vega in different units or
   currencies do not add. Normalize to one unit before `sum`.
10. **Old lambda syntax.** DuckDB 2.0 rejects `x -> x + 1` by default. Write
    `lambda x: x + 1` in `list_transform` and similar calls around `fin_*`
    results.
11. **Passing rows to a list function.** `fin_npv`, `fin_irr`, `fin_xirr` and
    the vector and portfolio functions are scalars that take lists. For rows,
    use `fin_xirr_agg(amount, d)` or `fin_irr_agg(amount, period)`, or collect
    a list first: `fin_npv(0.08, list(amount ORDER BY period))`.
12. **Naming the `lambda` parameter.** `lambda` is a reserved word in DuckDB
    2.0, so quote it: `fin_ewma_vol(r, "lambda" := 0.97 ORDER BY ts)`.
13. **Skipping an earlier optional argument on 0.3.4 or older.** Those versions
    bind `fin_volatility(r, 252, ddof := 0)` but not
    `fin_volatility(r, ddof := 0)`.
14. **Nesting cross-sectional helpers.** Each `fin_cs_*` macro contains its own
    window, and DuckDB rejects a window inside a window. Give every step a CTE:
    momentum, then `fin_cs_zscore`, then `fin_cs_weight`.

## Choose A Function

| Task | Use |
|---|---|
| Find a function | `fin_help` |
| Return between two prices | `fin_simple_return`, `fin_log_return` |
| Compound a return series | `fin_total_return`, `fin_cagr` |
| Risk-adjusted performance | `fin_sharpe`, `fin_sortino`, `fin_calmar`, `fin_omega_ratio` |
| Volatility | `fin_volatility`, `fin_ewma_vol`, `fin_parkinson_vol`, `fin_yang_zhang_vol` |
| Drawdown | `fin_max_drawdown`, `fin_avg_drawdown`, `fin_ulcer_index` |
| Tail risk | `fin_var`, `fin_cvar`, `fin_hill_tail_index` |
| Backtest a VaR model | `fin_kupiec_test`, `fin_christoffersen_test` |
| Is a Sharpe ratio luck? | `fin_probabilistic_sharpe`, `fin_deflated_sharpe` for the best of many strategies, `fin_min_track_record` |
| Pairs trading and mean reversion | `fin_cointegration`, `fin_adf`, `fin_kpss`, `fin_variance_ratio` |
| Regression and return diagnostics | `fin_jarque_bera`, `fin_ljung_box`, `fin_arch_lm`, `fin_durbin_watson` |
| Benchmark-relative | `fin_beta`, `fin_alpha`, `fin_tracking_error`, `fin_information_ratio` |
| Option price and Greeks | `fin_bsm_all` for a live European option, `fin_bsm_price` at expiry or zero volatility, `fin_black76_price` for futures, `fin_bachelier_price` for normal vol |
| American option (listed US equities and ETFs) | `fin_american_price`, `fin_american_greeks`, `fin_american_all`, and `fin_american_implied_vol` for quotes |
| Implied volatility | `fin_bsm_implied_vol`, `fin_black76_implied_vol`, `fin_bachelier_implied_vol` |
| Exotic options | `fin_barrier_price`, `fin_double_barrier_price`, `fin_barrier_discrete_level` for daily observation, `fin_asian_price`, `fin_lookback_floating_price`, `fin_lookback_fixed_price`, `fin_spread_option_price`, `fin_digital_price`; `fin_heston_price` for stochastic volatility |
| Volatility surface | `fin_svi_fit` and `fin_sabr_fit` per expiry, `fin_variance_swap_strike` for a VIX-style level, `fin_implied_forward` for the forward, `fin_bsm_strike_from_delta` for 25-delta strikes |
| Discounting and cash flows | `fin_npv(rate, cashflows)` starts at time zero. Use `fin_irr` for equal periods. `fin_xirr` nets flows by date and annualizes on ACT/365F. Fewer than two dates with a nonzero balance give `NULL`. |
| Bonds with settlement and maturity dates | `fin_bond_price_dates`, `fin_bond_ytm_dates`, `fin_bond_analytics`, `fin_bond_cashflows` |
| Bonds with a maturity in years, rounded to whole coupon periods | `fin_bond_price`, `fin_bond_ytm`, `fin_bond_duration`, `fin_bond_convexity`, `fin_dv01` |
| Bonds on a zero curve | `fin_bond_price_curve`, `fin_z_spread`, `fin_key_rate_durations` |
| Loans | `fin_annuity_payment`, `fin_annuity_rate`, `fin_annuity_periods`, `fin_loan_balance`, `fin_loan_schedule` |
| Company valuation and deals | `fin_dcf`, `fin_wacc`, `fin_unlever_beta`, `fin_relever_beta`, `fin_diluted_shares`, `fin_accretion_dilution` |
| Credit | `fin_merton_credit`, `fin_default_probability`, `fin_altman_z` |
| Curve | `fin_bootstrap_curve`, `fin_interpolate_curve`, `fin_curve_zero_rate`, `fin_curve_discount_factor`, `fin_nelson_siegel` |
| Day counts and calendars | `fin_yearfrac`, `fin_is_business_day`, `fin_next_business_day`, `fin_prev_business_day`, `fin_business_days_between`, `fin_calendar` |
| Portfolio math on lists | `fin_portfolio_return`, `fin_portfolio_vol`, `fin_portfolio_sharpe` |
| Performance attribution by segment | `fin_brinson` |
| Active risk from weights | `fin_ex_ante_tracking_error`, `fin_ex_ante_beta` |
| Covariance cleanup before optimizing | `fin_shrink_cov`, `fin_nearest_psd`, `fin_cov_to_corr`, `fin_corr_to_cov` |
| Portfolio weights | `fin_min_variance_weights`, `fin_max_sharpe_weights`, `fin_risk_parity_weights`, `fin_inverse_vol_weights`, `fin_efficient_frontier`; with bounds and targets, `fin_portfolio_optimize` and its settings struct `fin_optimizer_spec` |
| Signal across assets on one date | `fin_cs_winsorize`, `fin_cs_zscore`, `fin_cs_rank`, `fin_cs_demean`; pass `(date, sector)` for sector-neutral scores |
| Signal to weights to profit and loss | `fin_cs_weight`, `fin_backtest` |
| Performance summary in one call | `fin_performance` |
| Risk contribution by holding name | `fin_portfolio_risk_table` |
| Deal or fund IRR from rows | `fin_xirr_agg`, `fin_irr_agg` |
| Technical indicators | `fin_sma`, `fin_ema`, `fin_rsi`, `fin_macd`, `fin_bbands`, `fin_atr`, `fin_adx` |
| Microstructure | `fin_mid`, `fin_spread_bps`, `fin_microprice`, `fin_vwap`, `fin_twap` |
| Bars from ticks | `fin_tick_bars`, `fin_volume_bars`, `fin_dollar_bars`, `fin_imbalance_bars` |
| Vendor-shaped input | `fin_normalize_returns`, `fin_normalize_ohlcv`, `fin_normalize_option_chain` |
| Input validation | `fin_is_price`, `fin_validate_ohlc`, `fin_validate_return` |

Confirm the exact signature with a lookup before writing the call. The
[Function Cookbook]({{ '/function-cookbook/' | relative_url }}) has a runnable
query for each row group.

## Answer Checklist For SQL Tasks

1. Look the function up. Do not write a signature from memory.
2. Write a query that runs after `LOAD finance` with inline `VALUES` when the
   user gave no table.
3. State the units you assumed: decimal rates, year-fraction `ttm`,
   annualization, per-unit notional.
4. Run it when a DuckDB session is available. Without one, copy the shape of
   the catalog `example`.
5. Do not invent market data, curves, holidays, or risk conventions. Ask, or
   put the assumption in the SQL as a named column.

Worked example:

```sql
SELECT risk.price, risk.delta, risk.vega
FROM (SELECT fin_bsm_all('call', 100, 100, 1, 0.05, 0.20) AS risk);
```

Assumptions: spot 100, strike 100, one year to expiry, 5% continuously
compounded rate, 20% annual volatility, no dividends, result per unit of
underlying. Expected: price near 10.4506, delta near 0.6368.

## Changing The Extension

Repository rules live in `AGENTS.md` at the repository root; read it before
editing. The short version:

| To change | Edit | Then |
|---|---|---|
| A native scalar | `src/scalar/*.inc`, registration in `src/scalar/register.inc` | Add gold tests |
| A native aggregate | `src/aggregate/*.inc`, registration in `src/aggregate/register*.inc` | Add gold tests, including a window case |
| A SQL macro | `src/macros/*.inc` | Add gold tests |
| A table function | `src/table_functions/*.inc` | Add gold tests |
| A function's documented contract | Its row in `docs/function_reference.md` and its block in `docs/function_examples.sql` | Regenerate the two generated files below |

Generated files, never edited by hand:

```sh
python3 scripts/generate_function_metadata.py   # src/function_metadata.inc
python3 scripts/generate_function_catalog.py    # docs/function_catalog.jsonl
```

Verify:

```sh
make ci-static                          # seconds, no DuckDB build needed
make check DUCKDB_ROOT=/path/to/duckdb  # full suite against a DuckDB v2.0.1 checkout
```

See the [Development Guide]({{ '/development/' | relative_url }}) for the build
and the test layout.
