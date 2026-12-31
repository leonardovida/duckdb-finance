---
layout: default
title: Function Cookbook
description: Task-based DuckDB Finance SQL examples for common analytics work.
permalink: /function-cookbook/
nav_order: 5
wide: true
---

# Function Cookbook

Use this page to choose the right functions for common finance tasks. Each
example is intentionally small and assumes the extension is already loaded.

For exact signatures, defaults, and return notes, run
`FROM fin_help('fin_sharpe')` or use the
[Function Reference]({{ '/function-reference/' | relative_url }}).

## Returns And Risk

Turn prices or returns into common performance metrics:

```sql
WITH returns(d, r) AS (
  VALUES (DATE '2026-01-02', 0.01), (DATE '2026-01-05', -0.02), (DATE '2026-01-06', 0.03),
         (DATE '2026-01-07', 0.015), (DATE '2026-01-08', -0.005)
)
SELECT
  fin_total_return(r) AS total_return,
  fin_volatility(r) AS annualized_volatility,
  fin_sharpe(r, 0.0, 252) AS sharpe,
  fin_sortino(r, 0.0, 252) AS sortino,
  fin_max_drawdown(r ORDER BY d) AS max_drawdown,
  fin_calmar(r, d, 252) AS calmar
FROM returns;
```

Native aggregates such as `fin_sharpe`, `fin_volatility`, `fin_beta`,
`fin_var`, `fin_cvar` and `fin_max_drawdown` also run as window functions,
for example a 252-row rolling Sharpe ratio:

```sql
SELECT d, fin_sharpe(r, 0.0, 252) OVER (ORDER BY d ROWS BETWEEN 251 PRECEDING AND CURRENT ROW) AS rolling_sharpe
FROM (VALUES (DATE '2026-01-02', 0.01), (DATE '2026-01-05', -0.02), (DATE '2026-01-06', 0.03)) AS t(d, r);
```

Pass arguments by position or as `name := value`. Optional parameters have
defaults, so monthly data needs only `fin_sharpe(r, annualization := 12)`.
Order-dependent aggregates (drawdowns, GARCH,
Yang-Zhang, IV rank) need `ORDER BY` inside the call or a window `ORDER BY`.

Use `fin_simple_return(price, previous_price)` or
`fin_log_return(price, previous_price)` when starting from prices.

## Option Pricing And Greeks

Price an option and return risk columns in one row:

```sql
SELECT
  fin_bsm_price(spec) AS price,
  fin_bsm_delta(spec) AS delta,
  fin_bsm_gamma(spec) AS gamma,
  fin_bsm_vega(spec) AS vega,
  fin_bsm_implied_vol('call', 10.450583572185565, 100.0, 100.0, 1.0, 0.05) AS implied_vol
FROM (
  SELECT fin_option_spec('call', 100.0, 100.0, 1.0, 0.05, 0.20) AS spec
);
```

Use `fin_black76_price` for futures or forward-style underliers,
`fin_bachelier_price` for normal-vol workflows, and the `fin_american_*`
functions for options that can be exercised early.

Listed US equity and ETF options are American. Turn their quotes into implied
volatility and Greeks, and flag the ones worth exercising now:

```sql
WITH quotes(kind, strike, ttm, mid) AS (
  VALUES ('put', 90.0, 0.5, 2.05), ('put', 100.0, 0.5, 5.60), ('put', 120.0, 0.5, 20.40)
), solved AS (
  SELECT *, fin_american_implied_vol(kind, mid, 100.0, strike, ttm, 0.05, 0.01) AS iv
  FROM quotes
)
SELECT kind, strike, iv, unnest(fin_american_all(kind, 100.0, strike, ttm, 0.05, iv, 0.01))
FROM solved;
```

## Fixed Income And Cash Flows

Discount cash flows, solve yield, and inspect bond risk:

```sql
SELECT
  fin_discount_factor(0.05, 2.0, 'continuous') AS discount_factor,
  fin_npv([-100.0, 60.0, 60.0], [0.0, 1.0, 2.0], 0.10, 'periodic') AS npv,
  fin_irr([-100.0, 60.0, 60.0]) AS irr,
  fin_bond_price(0.05, 0.04, 5.0, 2, 100.0) AS bond_price,
  fin_bond_duration(0.05, 0.04, 5.0, 2, 100.0, 'modified') AS duration,
  fin_bond_convexity(0.05, 0.04, 5.0, 2, 100.0) AS convexity;
```

For a bond with real dates, solve the yield from the quoted clean price and read
every risk measure from one call. Values are per 100 of face:

```sql
WITH holdings(bond, face, coupon, maturity, clean_price) AS (
  VALUES ('T 4.5 2036', 5000000, 0.045, DATE '2036-02-15', 101.9),
         ('T 3.75 2029', 8000000, 0.0375, DATE '2029-06-30', 99.4)
), priced AS (
  SELECT *, fin_bond_ytm_dates(clean_price, coupon, DATE '2026-03-10', maturity) AS ytm,
         fin_bond_analytics(coupon, ytm, DATE '2026-03-10', maturity) AS a
  FROM holdings
)
SELECT bond, round(ytm, 5) AS ytm,
       round(face / 100 * (a).dirty_price, 2) AS market_value,
       round(face / 100 * (a).dv01, 2) AS dv01
FROM priced;
```

`fin_bond_cashflows` turns the same columns into a cash ladder:

```sql
WITH holdings(face, coupon, maturity) AS (
  VALUES (5000000, 0.045, DATE '2036-02-15'), (8000000, 0.0375, DATE '2029-06-30')
), flows AS (
  SELECT unnest(fin_bond_cashflows(coupon, DATE '2026-03-10', maturity, face := face)) AS flow
  FROM holdings
)
SELECT year((flow).date) AS year, sum((flow).coupon) AS coupons, sum((flow).principal) AS principal
FROM flows
GROUP BY year
ORDER BY year;
```

Measure credit bonds against a zero curve with a Z-spread, and see which part of
the curve they are exposed to:

```sql
WITH curve AS (
  SELECT [1.0, 2.0, 5.0, 10.0] AS tenors, [0.035, 0.036, 0.038, 0.04] AS zeros
), spreads AS (
  SELECT tenors, zeros, fin_z_spread(97.25, 0.055, 7.0, tenors, zeros) AS z_spread
  FROM curve
)
SELECT round(fin_bps(z_spread), 1) AS z_spread_bps,
       fin_key_rate_durations(0.055, 7.0, tenors, zeros, z_spread) AS key_rate_durations
FROM spreads;
```

Inputs are caller-owned. The extension does not fetch curves or infer day-count
rules unless the function explicitly accepts that convention.

## Loans, Valuation, And Credit

Expand a loan book into its payments and add them up by month. `rate` is the
rate per payment period:

```sql
WITH loans(loan, principal, annual_rate, months) AS (
  VALUES ('A', 250000.0, 0.060, 36), ('B', 90000.0, 0.075, 24)
), payments AS (
  SELECT loan, unnest(fin_loan_schedule(principal, annual_rate / 12, months)) AS p
  FROM loans
)
SELECT (p).period AS month, round(sum((p).interest), 2) AS interest,
       round(sum((p).principal), 2) AS principal, round(sum((p).balance), 2) AS balance
FROM payments
GROUP BY month
ORDER BY month
LIMIT 12;
```

Value a company from its peers' leverage to a price per share. Each step feeds
the next one:

```sql
WITH peers(equity_beta, debt_to_equity) AS (
  VALUES (1.25, 0.40), (1.10, 0.25), (1.45, 0.70)
), capital AS (
  SELECT 0.04 + 0.05 * fin_relever_beta(median(fin_unlever_beta(equity_beta, debt_to_equity, 0.25)), 0.35, 0.25)
           AS cost_of_equity
  FROM peers
), valued AS (
  SELECT fin_wacc(1 / 1.35, 0.35 / 1.35, cost_of_equity, 0.06, 0.25) AS wacc,
         fin_dcf([100, 110, 120, 128, 135], wacc, terminal_growth := 0.025, net_debt := 400, mid_year := true) AS dcf
  FROM capital
)
SELECT round(wacc, 4) AS wacc, round((dcf).enterprise_value, 1) AS enterprise_value,
       round((dcf).pv_terminal_value / (dcf).enterprise_value, 3) AS terminal_share,
       round((dcf).equity_value / fin_diluted_shares(100, 15, [5, 3], [8, 20]), 2) AS value_per_share
FROM valued;
```

Compare the default risk that equity prices imply with the one in the credit
spread:

```sql
WITH firms(firm, equity_value, equity_vol, debt, spread) AS (
  VALUES ('Alpha', 40.0, 0.30, 60.0, 0.0120), ('Beta', 12.0, 0.65, 80.0, 0.0480)
)
SELECT firm,
       round((fin_merton_credit(equity_value, equity_vol, debt, 0.04, 5)).distance_to_default, 2) AS distance_to_default,
       round((fin_merton_credit(equity_value, equity_vol, debt, 0.04, 5)).default_probability, 4) AS merton_probability,
       round(fin_default_probability(spread, 5), 4) AS spread_probability
FROM firms;
```

## Portfolio Construction

Use list and matrix helpers for small portfolio calculations:

```sql
SELECT
  fin_portfolio_return([0.5, 0.5], [0.08, 0.12]) AS expected_return,
  fin_portfolio_vol([0.5, 0.5], [[0.04, 0.01], [0.01, 0.09]]) AS volatility,
  fin_inverse_vol_weights([0.20, 0.30]) AS inverse_vol_weights;
```

For table-shaped optimizer output, use table functions:

```sql
SELECT *
FROM fin_efficient_frontier([0.08, 0.12], [[0.04, 0.01], [0.01, 0.09]], 5);
```

Define a mandate once with `fin_optimizer_spec` and reuse it for every portfolio:

```sql
SET VARIABLE mandate = fin_optimizer_spec('max_sharpe', risk_free := 0.02, max_weight := 0.4);

SELECT *
FROM fin_portfolio_optimize(
  [0.08, 0.12, 0.10],
  [[0.04, 0.006, 0.01], [0.006, 0.09, 0.02], [0.01, 0.02, 0.0625]],
  getvariable('mandate')
);
```

When portfolio inputs already live in tables, keep them table-shaped:

```sql
CREATE OR REPLACE TABLE portfolio_inputs AS
FROM (VALUES ('AAA', 0.6, 0.08), ('BBB', 0.4, 0.05)) t(asset_id, weight, expected_return);

CREATE OR REPLACE TABLE covariance_rows AS
FROM (VALUES ('AAA', 'AAA', 0.04), ('AAA', 'BBB', 0.006), ('BBB', 'BBB', 0.09)) t(asset_i, asset_j, covariance);

SELECT *
FROM fin_portfolio_return_table('portfolio_inputs', 'asset_id', 'weight', 'expected_return');

SELECT *
FROM fin_portfolio_variance_table(
  'portfolio_inputs',
  'asset_id',
  'weight',
  'covariance_rows',
  'asset_i',
  'asset_j',
  'covariance'
);
```

## Technical Indicators And Microstructure

Compute indicators from rows already in DuckDB:

```sql
WITH prices(ts, close, high, low, volume) AS (
  VALUES
    (TIMESTAMP '2026-01-01 09:30:00', 100.0, 101.0,  99.5, 1000.0),
    (TIMESTAMP '2026-01-01 09:31:00', 101.0, 102.0, 100.5, 1200.0),
    (TIMESTAMP '2026-01-01 09:32:00', 100.5, 101.5, 100.0,  900.0)
)
SELECT
  fin_sma(close, 3 ORDER BY ts) AS sma,
  fin_rsi(close, 2 ORDER BY ts) AS rsi,
  fin_vwap(close, volume) AS vwap
FROM prices;
```

Technical indicators are order-dependent aggregates: put `ORDER BY` inside the
call to get the value at the latest row, or use a running window to get the
TA-Lib series for every row (`NULL` until the indicator's lookback is filled):

```sql
WITH prices(ts, close) AS (
  VALUES
    (TIMESTAMP '2026-01-01 09:30:00', 100.0),
    (TIMESTAMP '2026-01-01 09:31:00', 101.0),
    (TIMESTAMP '2026-01-01 09:32:00', 100.5),
    (TIMESTAMP '2026-01-01 09:33:00', 102.0)
)
SELECT
  ts,
  close,
  fin_sma(close, 3) OVER running AS sma,
  fin_rsi(close, 2) OVER running AS rsi,
  fin_bbands(close, 3, 2.0) OVER running AS bands
FROM prices
WINDOW running AS (ORDER BY ts ROWS BETWEEN UNBOUNDED PRECEDING AND CURRENT ROW);
```

Turn indicators into signals with `fin_cross`. Window calls do not nest, so
compute the lines first and the crossing in the next step. `fin_ohlcv_rollup`
turns the bars into coarser ones, and `fin_supertrend` adds a trailing stop:

```sql
WITH bars AS (
  SELECT DATE '2026-01-01' + i::INTEGER AS d, 100 + 8 * sin(i / 6) AS close, close + 1 AS high, close - 1 AS low,
    close - 0.3 AS open, 1000 + i AS volume
  FROM range(120) t(i)
), lines AS (
  SELECT *, fin_ema(close, 5) OVER running AS fast, fin_ema(close, 20) OVER running AS slow,
    (fin_supertrend(high, low, close) OVER running).direction AS trend
  FROM bars
  WINDOW running AS (ORDER BY d ROWS BETWEEN UNBOUNDED PRECEDING AND CURRENT ROW)
)
SELECT d, close, trend, fin_cross(fast, slow) OVER (ORDER BY d ROWS BETWEEN UNBOUNDED PRECEDING AND CURRENT ROW) AS signal
FROM lines
QUALIFY signal <> 0
ORDER BY d;

SELECT date_trunc('week', d) AS week, unnest(fin_ohlcv_rollup(open, high, low, close, volume, d))
FROM (SELECT DATE '2026-01-05' + i::INTEGER AS d, 100 + i AS open, 102 + i AS high, 99 + i AS low, 101 + i AS close, 1000 AS volume FROM range(14) t(i))
GROUP BY week
ORDER BY week;
```

For tick-derived bars, load ticks into a table and use
`fin_tick_bars`, `fin_volume_bars`, `fin_dollar_bars`, or
`fin_imbalance_bars`.

## Calendars And Validation

Generate dates and validate common market-data rows:

```sql
SELECT *
FROM fin_calendar('weekday', DATE '2026-05-04', DATE '2026-05-08');

SELECT
  fin_is_price(100.0) AS valid_price,
  fin_validate_ohlc(100.0, 102.0, 99.0, 101.0) AS valid_ohlc,
  fin_parse_day_count('ACT/365F') AS convention;
```

Use validation helpers at ingestion boundaries so invalid data fails early.

## Source Normalization

Normalize source-specific column names before applying analytics. These helpers
do not fetch vendor data; they reshape tables, views, or external-file scans
that are already queryable by DuckDB.

```sql
CREATE OR REPLACE TABLE raw_returns AS
FROM (VALUES
  (DATE '2026-01-02', 'AAA', 0.010),
  (DATE '2026-01-05', 'AAA', -0.004)
) t(trade_date, ticker, return_1d);

CREATE OR REPLACE TABLE raw_options AS
FROM (VALUES
  ('C', 100.0, 105.0, DATE '2026-12-18', DATE '2026-06-18', 0.05, 0.22, 0.01)
) t(cp, underlying_px, strike_px, expiry_dt, valuation_dt, zero_rate, iv, q);

SELECT *
FROM fin_normalize_returns('raw_returns', 'trade_date', 'ticker', 'return_1d');

SELECT
  option_kind,
  fin_bsm_price(option_spec) AS model_price
FROM fin_normalize_option_chain(
  'raw_options',
  'cp',
  'underlying_px',
  'strike_px',
  'expiry_dt',
  'valuation_dt',
  'zero_rate',
  'iv',
  'q'
);
```

## Choosing Between Similar Functions

| Need | Prefer | Notes |
|---|---|---|
| Pairwise return from two prices | `fin_simple_return`, `fin_log_return` | Use before aggregating returns. |
| Aggregate total performance | `fin_total_return` | Takes return rows. |
| Option PV and basic Greeks | `fin_option_spec` with `fin_bsm_price`, `fin_bsm_delta`, `fin_bsm_gamma`, `fin_bsm_vega` | Prefer specs when a workflow reuses the same option inputs across multiple functions. |
| American options | `fin_american_price`, `fin_american_all`, `fin_american_implied_vol` | Use for listed US equity and ETF options. |
| Implied volatility | `fin_bsm_implied_vol`, `fin_black76_implied_vol`, `fin_bachelier_implied_vol` | Match the pricing model. |
| Bonds you hold or trade | `fin_bond_analytics`, `fin_bond_ytm_dates`, `fin_bond_cashflows` | Take settlement and maturity dates and handle accrued interest. |
| Bond what-ifs without dates | `fin_bond_price`, `fin_bond_ytm`, `fin_bond_duration`, `fin_bond_convexity` | Maturity in years, rounded to whole coupon periods. |
| Portfolio frontier rows | `fin_efficient_frontier` | Table function, useful for examples and local diagnostics. |
