---
layout: default
title: Finance SQL Playbooks
description: Runnable DuckDB Finance workflows for desk-style analysis.
permalink: /playbooks/
nav_order: 9
wide: true
---

# Finance SQL Playbooks

These playbooks show complete SQL workflows using the `finance` extension. They
are written for quant developers, desk strategists, and finance users who want
local, inspectable analytics in DuckDB without an external pricing service.

The examples assume market inputs are already normalized. Rates and returns are
decimals, vols are annualized decimals, option `ttm` values are year fractions,
and currency labels are metadata unless a query explicitly performs FX pricing
or conversion.

For model and unit conventions, read the
[Quant Developer Guide]({{ '/quant-developer-guide/' | relative_url }}) first.

Run the companion SQL file from a checkout of this repository after installing
and loading the published extension:

```sql
INSTALL finance FROM community;
LOAD finance;
.read examples/playbooks.sql
```

When developing from source, build and validate through the local Makefile flow:

```sh
make debug DUCKDB_ROOT=/path/to/duckdb
make smoke DUCKDB_ROOT=/path/to/duckdb
```

The `.read examples/playbooks.sql` path is relative to the repository checkout
where the DuckDB shell is running.

## Playbook 1: Equity Option Desk Snapshot

Goal: price a small listed-option sheet, calculate PV and Greeks, and keep the
input specification visible as structured data.

```sql
CREATE OR REPLACE TEMP TABLE desk_options AS
SELECT * FROM (VALUES
  ('SPX_ATM_CALL', 'call', 'SPX', 100.0, 100.0, 1.00, 0.050, 0.200, 0.000, 10.0, 'USD'),
  ('SX5E_OTM_PUT', 'put', 'SX5E', 4100.0, 4200.0, 0.75, 0.025, 0.220, 0.015, 5.0, 'EUR')
) AS t(trade_id, kind, underlier, spot, strike, ttm, rate, vol, dividend_yield, notional, currency);

SELECT
  trade_id,
  underlier,
  currency,
  notional * fin_bsm_price(option_spec) AS model_price,
  notional * fin_bsm_delta(option_spec) AS model_delta,
  notional * fin_bsm_gamma(option_spec) AS model_gamma,
  notional * fin_bsm_vega(option_spec) AS model_vega
FROM (
  SELECT *, fin_option_spec(kind, spot, strike, ttm, rate, vol, dividend_yield) AS option_spec
  FROM desk_options
)
ORDER BY trade_id;
```

Desk note: the model inputs are explicit: spot, strike, year fraction, rate,
vol, dividend yield, notional, and currency. Reconcile the returned Vega unit
before mixing it with a vendor or desk risk report.

## Playbook 2: Cross-Asset Portfolio Rollup

Goal: combine locally priced equity, FX, rates, and credit rows into aggregate
portfolio PV and a caller-normalized risk column.

```sql
CREATE OR REPLACE TEMP TABLE portfolio_lines AS
SELECT * FROM (VALUES
  ('CROSS_ASSET', 'SPX_ATM_CALL', 'EqOption', 2.0, 10.450583572185565, 0.6368306511756191, 'USD'),
  ('CROSS_ASSET', 'EURUSD_PUT', 'FXOption', 1.0, 41552.14735205903, 0.0, 'USD'),
  ('CROSS_ASSET', 'USD_5Y_RECEIVE', 'IRSwap', 1.0, 22499.99999999999, -450.0, 'USD'),
  ('CROSS_ASSET', 'CDX_IG_CALL', 'CDIndexOption', 1.0, 2112.902425772036, 75.0, 'USD')
) AS t(portfolio_id, trade_name, instrument_type, quantity, value, risk, currency);

SELECT
  portfolio_id,
  sum(value * quantity) AS portfolio_value,
  sum(risk * quantity) AS portfolio_risk
FROM portfolio_lines
GROUP BY portfolio_id;
```

Desk note: this assumes the input risk column is already in a common unit such
as USD PnL under a named scenario, USD DV01, or another explicitly normalized
quantity.

## Playbook 3: Scenario PnL Explain

Goal: apply a market-data shock and compare full revaluation with a second-order
Taylor approximation.

```sql
WITH base AS (
  SELECT
    'call' AS kind,
    100.0 AS spot,
    100.0 AS strike,
    1.0 AS ttm,
    0.05 AS rate,
    0.20 AS vol,
    0.0 AS dividend_yield,
    0.05 AS spot_shock
),
shocked AS (
  SELECT
    *,
    spot * (1.0 + spot_shock) AS shocked_spot
  FROM base
)
SELECT
  fin_bsm_price(fin_option_spec(kind, spot, strike, ttm, rate, vol, dividend_yield)) AS base_price,
  fin_bsm_price(fin_option_spec(kind, shocked_spot, strike, ttm, rate, vol, dividend_yield)) AS shocked_price,
  fin_bsm_price(fin_option_spec(kind, shocked_spot, strike, ttm, rate, vol, dividend_yield))
    - fin_bsm_price(fin_option_spec(kind, spot, strike, ttm, rate, vol, dividend_yield)) AS full_reval_pnl,
  fin_bsm_delta(fin_option_spec(kind, spot, strike, ttm, rate, vol, dividend_yield)) * (shocked_spot - spot)
    + 0.5 * fin_bsm_gamma(fin_option_spec(kind, spot, strike, ttm, rate, vol, dividend_yield))
      * (shocked_spot - spot) * (shocked_spot - spot) AS delta_gamma_pnl
FROM shocked;
```

Desk note: this is the standard local sanity check for whether a proposed shock
is small enough for delta-gamma explain. Large spot, vol, or rate moves should
be treated as full-revaluation scenarios.

## Playbook 4: Rates Curve Shift And Swap PV

Goal: apply a curve scenario to a par rate and revalue a simple receive-fixed
swap PV.

```sql
WITH swap_inputs AS (
  SELECT
    0.045 AS fixed_rate,
    0.040 AS par_rate,
    0.0005 AS parallel_shift,
    4.5 AS annuity,
    1000000.0 AS notional
)
SELECT
  par_rate AS base_par_rate,
  par_rate + parallel_shift AS shocked_par_rate,
  (fixed_rate - par_rate) * annuity * notional AS base_pv,
  (fixed_rate - (par_rate + parallel_shift)) * annuity * notional AS shocked_pv
FROM swap_inputs;
```

Desk note: this query shocks a scalar par rate. It does not rebuild an
interpolated discount curve, project cash flows, or apply day-count conventions.
Use it as a deterministic rates what-if, not as a replacement for a full rates
library.

## Playbook 5: Factor And Return Tear Sheet

Goal: calculate return, volatility, drawdown, and a compact factor report from a
small research table.

```sql
CREATE OR REPLACE TEMP TABLE research_returns AS
SELECT * FROM (VALUES
  (DATE '2026-01-02', 'AAA', 0.010, 1.0, 0.012),
  (DATE '2026-01-05', 'AAA', -0.020, 2.0, -0.018),
  (DATE '2026-01-06', 'AAA', 0.030, 3.0, 0.034),
  (DATE '2026-01-07', 'AAA', 0.015, 4.0, 0.020),
  (DATE '2026-01-08', 'AAA', -0.005, 5.0, 0.001)
) AS t(d, asset, r, factor, forward_return);

SELECT
  fin_total_return(r) AS total_return,
  fin_volatility(r) AS volatility,
  fin_sharpe(r) AS sharpe,
  fin_max_drawdown(r ORDER BY d) AS max_drawdown
FROM research_returns;

SELECT *
FROM fin_factor_report('research_returns', 'd', 'asset', 'factor', 'forward_return', 5);
```

Quant note: this is a research plumbing check. The factor report is useful for
fast local diagnostics, while production factor research should pin universe
selection, winsorization, neutralization, lagging, and transaction-cost
assumptions explicitly.

## Playbook 6: Market Microstructure Bars

Goal: turn ticks into simple bars and compute spread/imbalance diagnostics.

```sql
CREATE OR REPLACE TEMP TABLE ticks AS
SELECT * FROM (VALUES
  (TIMESTAMP '2026-01-01 09:30:00', 100.00, 10.0,  99.95, 100.05, 500.0, 600.0),
  (TIMESTAMP '2026-01-01 09:30:01', 100.10, 20.0, 100.05, 100.15, 550.0, 450.0),
  (TIMESTAMP '2026-01-01 09:30:02',  99.90, 30.0,  99.85,  99.95, 400.0, 700.0)
) AS t(ts, price, volume, bid, ask, bid_size, ask_size);

SELECT
  ts,
  fin_mid(bid, ask) AS mid,
  fin_spread_bps(bid, ask) AS spread_bps,
  fin_order_imbalance(bid_size, ask_size) AS order_imbalance,
  fin_microprice(bid, bid_size, ask, ask_size) AS microprice
FROM ticks
ORDER BY ts;

SELECT *
FROM fin_tick_bars('ticks', 'ts', 'price', 2);
```

Trade cost analysis: classify each trade, join the midpoint a second later and
split the effective spread into what the liquidity provider keeps and the price
impact. The two parts add up to the effective spread.

```sql
WITH quotes AS (
  SELECT ts, price, volume, fin_mid(bid, ask) AS mid, fin_trade_sign(price, bid, ask, lag(price) OVER (ORDER BY ts)) AS side
  FROM (SELECT ts, price + CASE WHEN volume > 15 THEN 0.03 ELSE -0.03 END AS price, volume, bid, ask FROM ticks)
)
SELECT
  t.ts, t.side,
  fin_effective_spread_bps(t.side, t.price, t.mid) AS effective,
  fin_realized_spread_bps(t.side, t.price, t.mid, q.mid) AS realized,
  fin_price_impact_bps(t.side, t.mid, q.mid) AS impact
FROM quotes t ASOF JOIN quotes q ON q.ts >= t.ts + INTERVAL 1 SECOND
ORDER BY t.ts;
```

Order flow: the change in depth at the best quotes, trade signs without quotes,
and the cost of an order that walks the book.

```sql
SELECT
  fin_order_flow_imbalance(bid, bid_size, ask, ask_size ORDER BY ts) AS order_flow_imbalance,
  fin_tick_sign(price ORDER BY ts) AS last_trade_side,
  fin_value_area(fin_volume_profile(price, volume, 4)) AS value_area,
  fin_book_sweep([100.02, 100.03, 100.05], [300, 500, 1000], 1000) AS market_order
FROM ticks;
```

Microstructure note: these helpers are designed for local validation and simple
signal construction. For exchange-grade analysis, normalize timestamps, session
filters, quote conditions, trade corrections, and venue-specific rules before
calling the functions.

## Playbook 7: From Signal To Net Performance

Goal: turn prices into a sector-neutral momentum book, charge trading costs, and
see where the risk sits. Every step is a table or a CTE, so you can filter, join
or inspect it with plain SQL. The prices are synthetic, so ignore the result
itself.

```sql
CREATE OR REPLACE TEMP TABLE prices AS
SELECT DATE '2025-01-01' + d::INTEGER AS date, 'S' || a AS symbol,
  CASE WHEN a < 4 THEN 'tech' ELSE 'energy' END AS sector,
  100 * exp(0.0004 * d + 0.10 * sin(d / (12.0 + a) + a) + 0.01 * sin(d * (a + 2.3))) AS close
FROM range(260) t(d), range(8) s(a);

CREATE OR REPLACE TEMP TABLE book AS
WITH features AS (
  SELECT date, symbol, sector,
    fin_simple_return(close, lag(close) OVER w) AS ret,
    fin_simple_return(close, lag(close, 20) OVER w) AS momentum
  FROM prices
  WINDOW w AS (PARTITION BY symbol ORDER BY date)
), scored AS (
  SELECT *, fin_cs_zscore(momentum, (date, sector)) AS score FROM features
)
SELECT date, symbol, ret, fin_cs_weight(score, date) AS weight FROM scored;

CREATE OR REPLACE TEMP TABLE pnl AS
FROM fin_backtest('book', 'date', 'symbol', 'weight', 'ret', cost_bps := 5);

-- One-line summary, then the same series by month and over a rolling window.
SELECT unnest(fin_performance(net_return, date)) FROM pnl;

SELECT date_trunc('month', date) AS month, fin_total_return(net_return) AS net, sum(cost) AS cost
FROM pnl GROUP BY month ORDER BY month;

SELECT date, nav, drawdown, fin_sharpe(net_return) OVER (ORDER BY date ROWS 62 PRECEDING) AS sharpe_63d
FROM pnl ORDER BY date;

-- Which names carry the risk of the latest book?
FROM fin_portfolio_risk_table('(FROM book WHERE date = (SELECT max(date) FROM book))',
  'symbol', 'weight', 'book', 'date', 'ret')
ORDER BY abs(risk_share) DESC;
```

- `fin_backtest` applies each weight to the return one date later, so a signal
  that uses today's close cannot earn today's return.
- `fin_cs_*` functions contain their own window. DuckDB does not nest windows, so
  give each step its own CTE, as `features`, `scored` and `book` do here.
- Rebalance less often by carrying weights forward: compute them on rebalance
  dates and use `last_value(weight IGNORE NULLS) OVER (PARTITION BY symbol ORDER BY date)`.

Quant note: costs are a flat charge per unit traded, with no market impact,
borrow fee or financing. Use point-in-time universes to avoid survivorship bias.

## Playbook 8: Deal And Fund Returns

Goal: report IRR and money multiples per deal and for the whole fund from one
cash flow table.

```sql
CREATE OR REPLACE TEMP TABLE flows AS
SELECT * FROM (VALUES
  ('Alpha', DATE '2021-03-31', -40.0), ('Alpha', DATE '2023-06-30', 12.0), ('Alpha', DATE '2025-12-31', 85.0),
  ('Beta',  DATE '2022-01-15', -25.0), ('Beta',  DATE '2022-09-30', -10.0), ('Beta',  DATE '2025-12-31', 31.0)
) AS t(deal, flow_date, amount);

SELECT coalesce(deal, 'Fund') AS deal,
  -sum(amount) FILTER (WHERE amount < 0) AS invested,
  sum(amount) FILTER (WHERE amount > 0) AS returned,
  returned / invested AS multiple,
  fin_xirr_agg(amount, flow_date) AS irr
FROM flows
GROUP BY ROLLUP (deal)
ORDER BY grouping(flows.deal), irr DESC;
```

`ROLLUP` adds the fund line, whose IRR comes from the pooled cash flows. Add the
current valuation as a final positive flow for deals that are still held.

## Playbook 9: Portfolio Pages In An Application

Goal: serve performance numbers for one account at a time, quickly.

```sql
CREATE OR REPLACE TEMP TABLE account_returns AS
SELECT a AS account_id, DATE '2024-01-01' + d::INTEGER AS date,
  0.0004 + 0.01 * sin(d * 1.3 + a) AS r, 0.0003 + 0.008 * sin(d * 1.3) AS benchmark_r
FROM range(100) t(a), range(500) s(d)
ORDER BY account_id, date;

PREPARE account_summary AS
SELECT unnest(fin_performance(r, date, benchmark_r))
FROM account_returns WHERE account_id = $1 AND date >= $2;

EXECUTE account_summary(42, DATE '2024-06-01');
```

- Store the table ordered by the column the page filters on. DuckDB skips row
  groups that cannot match, so a page reads one account and leaves the rest.
- Pass values as parameters of a prepared statement. It also keeps user input out
  of the SQL text. Table and column names given to table functions such as
  `fin_backtest` are SQL, so never build them from user input.
- Load the extension once per process and keep the connection open.
- Precompute daily results (`pnl` above) in a table and calculate ratios on read.

## Playbook 10: Volatility Surface Signals

Goal: turn option quotes into one row of signals per expiry: the implied
forward, a VIX-style volatility, a fitted smile, the 25-delta risk reversal and
the max-pain strike.

```sql
CREATE OR REPLACE TEMP TABLE chain AS
WITH strikes AS (
  SELECT ttm, k::DOUBLE AS strike,
         fin_svi_vol(ln(k / (100 * exp(0.03 * ttm))), ttm, 0.01 * ttm, 0.10 * ttm, -0.5, 0.0, 0.2) AS vol
  FROM (VALUES (0.25), (0.50)) e(ttm), range(60, 145, 5) s(k)
)
SELECT ttm, strike, kind, fin_bsm_price(kind, 100, strike, ttm, 0.03, vol) AS mid,
       1000 - 8 * abs(strike - IF(kind = 'call', 110, 95)) AS open_interest
FROM strikes, (VALUES ('call'), ('put')) k(kind);

CREATE OR REPLACE TEMP TABLE wide AS
SELECT ttm, strike,
       any_value(mid) FILTER (kind = 'call') AS call_mid, any_value(mid) FILTER (kind = 'put') AS put_mid,
       sum(open_interest) FILTER (kind = 'call') AS call_oi, sum(open_interest) FILTER (kind = 'put') AS put_oi
FROM chain
GROUP BY ttm, strike;

WITH forwards AS (
  SELECT ttm, fin_implied_forward(strike, call_mid, put_mid, ttm) AS f, fin_max_pain(strike, call_oi, put_oi) AS max_pain
  FROM wide
  GROUP BY ttm
), quotes AS (
  -- Out-of-the-money options carry the volatility information.
  SELECT w.*, f.forward, f.discount_factor, f.rate, max_pain, ln(strike / f.forward) AS k,
         IF(strike >= f.forward, fin_black76_implied_vol('call', call_mid, f.forward, strike, ttm, f.rate),
            fin_black76_implied_vol('put', put_mid, f.forward, strike, ttm, f.rate)) AS iv
  FROM wide w JOIN forwards USING (ttm)
), smiles AS (
  SELECT ttm, any_value(forward) AS forward, any_value(rate) AS rate, any_value(max_pain) AS max_pain,
         100 * sqrt(fin_variance_swap_strike(strike, call_mid, put_mid, forward, ttm, rate)) AS vix_style,
         fin_svi_fit(k, iv * iv * ttm) AS svi
  FROM quotes
  GROUP BY ttm
), wings AS (
  SELECT *, fin_svi_vol(0, ttm, svi.a, svi.b, svi.rho, svi.m, svi.sigma) AS atm_vol,
         fin_bsm_strike_from_delta('call', 0.25, 100, ttm, rate, atm_vol) AS call_25d,
         fin_bsm_strike_from_delta('put', -0.25, 100, ttm, rate, atm_vol) AS put_25d
  FROM smiles
)
SELECT ttm, round(forward, 2) AS forward, max_pain, round(vix_style, 2) AS vix_style, round(atm_vol, 4) AS atm_vol,
       round(fin_svi_vol(ln(call_25d / forward), ttm, svi.a, svi.b, svi.rho, svi.m, svi.sigma)
             - fin_svi_vol(ln(put_25d / forward), ttm, svi.a, svi.b, svi.rho, svi.m, svi.sigma), 4) AS risk_reversal_25d
FROM wings
ORDER BY ttm;
```

Desk note: the 25-delta strikes use the at-the-money volatility, a common
shortcut. Recompute them with the fitted volatility at each strike when the
skew is steep.
