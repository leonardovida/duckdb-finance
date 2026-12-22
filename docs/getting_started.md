---
layout: default
title: Getting Started
description: Run first pricing and risk queries with DuckDB Finance.
permalink: /getting-started/
nav_order: 2
---

# Getting Started

<p class="lead">Go from closing prices to returns, risk per symbol and rolling
metrics, then price an option and a bond. No finance library or API key needed.</p>

## Load The Extension

Run this in the DuckDB CLI or any DuckDB client. `INSTALL` is needed once,
`LOAD` in every new session:

```sql
INSTALL finance FROM community;
LOAD finance;
SELECT fin_version();
```

See [Installation]({{ '/installation/' | relative_url }}) for restricted
environments and source builds.

## 1. Turn Prices Into Returns

Start with four daily closes for two symbols:

```sql
CREATE OR REPLACE TABLE prices AS
SELECT * FROM (VALUES
  ('AAA', DATE '2026-01-05', 100.0), ('AAA', DATE '2026-01-06', 102.0),
  ('AAA', DATE '2026-01-07',  99.0), ('AAA', DATE '2026-01-08', 103.0),
  ('BBB', DATE '2026-01-05',  50.0), ('BBB', DATE '2026-01-06',  50.5),
  ('BBB', DATE '2026-01-07',  51.0), ('BBB', DATE '2026-01-08',  50.0)
) AS t(symbol, day, close);

CREATE OR REPLACE VIEW daily AS
SELECT symbol, day, close,
       fin_simple_return(close, lag(close) OVER (PARTITION BY symbol ORDER BY day)) AS r
FROM prices;
```

`r` is a decimal: `0.02` is 2%. The first row of each symbol has no previous
price, so its return is `NULL`, and the aggregates below skip it.

## 2. Measure Risk Per Symbol

```sql
SELECT symbol,
       round(fin_total_return(r), 4) AS total_return,
       round(fin_volatility(r), 4) AS volatility,
       round(fin_max_drawdown(r ORDER BY day), 4) AS max_drawdown
FROM daily
GROUP BY symbol
ORDER BY symbol;
```

| symbol | total_return | volatility | max_drawdown |
|---|---:|---:|---:|
| AAA | 0.03 | 0.5699 | -0.0294 |
| BBB | 0.0 | 0.2709 | -0.0196 |

Two habits to keep:

- **Risk functions take returns.** `fin_volatility(close)` runs but its result
  means nothing.
- **A drawdown depends on row order**, so `ORDER BY` goes inside the call.

Volatility is annualized for 252 trading days a year. For monthly returns, use
`fin_volatility(r, annualization := 12)`.

## 3. Get One Value Per Row

Add `OVER` to turn the same aggregate into a rolling metric:

```sql
SELECT symbol, day,
       round(fin_volatility(r) OVER (
         PARTITION BY symbol ORDER BY day ROWS BETWEEN 2 PRECEDING AND CURRENT ROW
       ), 4) AS rolling_volatility
FROM daily
ORDER BY symbol, day;
```

The first two rows of each symbol are `NULL` because volatility needs two
returns. AAA ends at `0.5699`.

## 4. Price An Option

```sql
WITH priced AS (
  SELECT fin_bsm_all('call', 100, 100, 1, 0.05, 0.20) AS risk
)
SELECT risk.price, risk.delta,
       fin_bsm_implied_vol('call', risk.price, 100, 100, 1, 0.05) AS implied_vol
FROM priced;
```

The inputs are kind, spot, strike, years to expiry, annual rate and annual
volatility. Expect a price near `10.450584`, a delta near `0.636831`, and the
implied volatility back at `0.20`.

At expiry or zero volatility use `fin_bsm_price`. `fin_bsm_all` returns `NULL`
there because the full set of Greeks is undefined.

## 5. Value A Bond And A Cash-Flow Schedule

```sql
SELECT round(fin_bond_price(coupon_rate := 0.05, ytm := 0.04, maturity := 5), 4) AS bond_price;

SELECT round(fin_xirr(list(amount ORDER BY d), list(d ORDER BY d)), 4) AS xirr
FROM (VALUES
  (DATE '2026-01-01', -1000.0), (DATE '2026-07-01', 50.0), (DATE '2027-01-01', 1050.0)
) AS flows(d, amount);
```

The bond price is per 100 of face value, near `104.4913`. The cash flows return
`0.1025`, or 10.25% a year. Cash-flow functions take lists, so `list(...)`
collects the rows first.

## 6. Find The Next Function

```sql
SELECT name, signature, example FROM fin_help('value at risk');
```

`fin_help` was added after 0.3.4. In older versions, search the
[Function Reference]({{ '/function-reference/' | relative_url }}).

## When A Result Looks Wrong

| Symptom | Usual cause |
|---|---|
| `NULL` | Too few rows, a NaN or infinite input, or an input outside the model's domain, such as a negative volatility. |
| A volatility or price that is far too large | Percentages instead of decimals. Write `0.05`, not `5`. |
| `rows reached the aggregate in an undefined order` | `ORDER BY` is missing inside the call. |
| `No function matches the given name and argument types` | The candidates in the message list the parameters and defaults. |
| `unknown ...` followed by a list | A misspelled option, such as a day count. The message lists the accepted values. |

## What To Read Next

- [Installation]({{ '/installation/' | relative_url }}) for community extension
  installs and local source builds.
- [Function Reference]({{ '/function-reference/' | relative_url }}) for every
  registered `fin_*` function.
- [Quant Developer Guide]({{ '/quant-developer-guide/' | relative_url }}) for
  model boundaries, units, and risk aggregation conventions.
- [Finance SQL Playbooks]({{ '/playbooks/' | relative_url }}) for complete
  desk-style workflows.
- [Function Cookbook]({{ '/function-cookbook/' | relative_url }}) for task-based
  examples.
- [Best Practices]({{ '/best-practices/' | relative_url }}) for units,
  validation, and aggregation guidance.
