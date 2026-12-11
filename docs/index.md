---
layout: default
title: DuckDB Finance Extension
description: SQL-native quant analytics for DuckDB.
permalink: /
nav_order: 1
---

# DuckDB Finance

<p class="lead">Price options, calculate drawdowns and measure portfolio risk in DuckDB.
Each of the 383 functions runs locally on the inputs you supply.</p>

<form class="catalog-search" action="{{ '/function-reference/' | relative_url }}" role="search">
  <label for="catalog-query">Find a function or SQL example</label>
  <input type="search" name="q" id="catalog-query" placeholder="Try implied vol or drawdown">
  <button type="submit">Search</button>
</form>

Install it from DuckDB Community Extensions:

```sql
INSTALL finance FROM community;
LOAD finance;
```

```sql
-- After loading finance:

SELECT risk.price, risk.delta, risk.vega / 100 AS vega_per_point
FROM (SELECT fin_bsm_all('call', 100, 100, 1, 0.05, 0.20) AS risk);
```

This one-year call has a strike of 100, a 5% rate and 20% volatility.
Expect a price near 10.4506 and a delta near 0.6368.

## Explore The Docs

<div class="doc-grid">
  <a class="doc-link" href="{{ '/getting-started/' | relative_url }}">
    <strong>Getting Started</strong>
    <span>Run a controlled first set of pricing, risk, fixed-income, portfolio, and table-function queries.</span>
  </a>
  <a class="doc-link" href="{{ '/agent-guide/' | relative_url }}">
    <strong>Agent Guide</strong>
    <span>Lookup commands, conventions, pitfalls, and checklists for agents that write SQL or change the extension.</span>
  </a>
  <a class="doc-link" href="{{ '/installation/' | relative_url }}">
    <strong>Installation</strong>
    <span>Install from DuckDB Community Extensions or build from source for development.</span>
  </a>
  <a class="doc-link" href="{{ '/function-cookbook/' | relative_url }}">
    <strong>Function Cookbook</strong>
    <span>Choose functions by task with small runnable SQL examples.</span>
  </a>
  <a class="doc-link" href="{{ '/function-reference/' | relative_url }}">
    <strong>Function Reference</strong>
    <span>Search every registered <code>fin_*</code> function by usage, purpose, and return shape.</span>
  </a>
  <a class="doc-link" href="{{ '/data-source-compatibility/' | relative_url }}">
    <strong>Data Source Compatibility</strong>
    <span>Normalize CSV, Parquet, MotherDuck, or vendor-shaped tables into canonical finance inputs.</span>
  </a>
  <a class="doc-link" href="{{ '/playbooks/' | relative_url }}">
    <strong>Finance SQL Playbooks</strong>
    <span>Run desk-style workflows for options, scenario PnL, rates, portfolios, factors, and ticks.</span>
  </a>
  <a class="doc-link" href="{{ '/best-practices/' | relative_url }}">
    <strong>Best Practices</strong>
    <span>Keep units, assumptions, validation, and aggregation explicit.</span>
  </a>
  <a class="doc-link" href="{{ '/quant-developer-guide/' | relative_url }}">
    <strong>Quant Developer Guide</strong>
    <span>Read the units, model boundaries, risk conventions, and reconciliation guidance.</span>
  </a>
  <a class="doc-link" href="{{ '/performance-testing/' | relative_url }}">
    <strong>Performance Testing</strong>
    <span>Profile the full function surface and run focused hot-path benchmarks.</span>
  </a>
  <a class="doc-link" href="{{ '/release/' | relative_url }}">
    <strong>Release</strong>
    <span>Tag releases, build artifacts, and prepare the community extension manifest.</span>
  </a>
  <a class="doc-link" href="{{ '/development/' | relative_url }}">
    <strong>Development Guide</strong>
    <span>Build, test, document, and extend the out-of-tree extension.</span>
  </a>
</div>

## API Areas

| Area | What It Covers |
|---|---|
| Numerical helpers and distributions | Normal, Student-t, chi-square, safe division, basis-point conversion, clipping, and tick rounding. |
| Returns and risk | Simple/log returns, total return, annualization, volatility, Sharpe, Sortino, EWMA, drawdown, VaR/CVaR-style helpers, capture ratios, outliers, and data quality. |
| Options and volatility | BSM, Black-76, Bachelier, binomial, digital, Asian geometric, barrier, SABR, SVI, Greeks, higher-order Greeks, and implied-vol solvers. |
| Fixed income and cash flows | Day count, discount factors, forward rates, PV/FV, NPV/IRR/XIRR/MIRR, annuities, bond price/YTM/duration/convexity/DV01, and curve helpers. |
| Portfolio analytics | Vector and matrix helpers, table-shaped portfolio return/variance workflows, optimizer table functions, HRP fallback weights, efficient-frontier points, and rebalance trades. |
| Time series and technical indicators | Rolling aggregate macros, OHLC/OHLCV, TA-style indicators, grid functions, and bars. |
| Market microstructure | Mid, spread, spread bps, microprice, order imbalance, trade sign, VWAP/TWAP, bar construction, and impact proxies. |
| Validation and schema helpers | OHLC validation, return validation, finite/price checks, convention parsers, source normalization, schema templates, and schema validation scaffolding. |

## Stability Notes

Native C++ functions are used where numerical control, nested list output,
custom aggregate state, or table-function bind-time SQL generation matters.
SQL macros are used where DuckDB already has the right primitive, such as `avg`,
`stddev_samp`, `corr`, `quantile_cont`, or `fsum`.

Every function documents its model, units, and conventions in the function
reference. Functions that are not yet recommended for production are listed on
the [Experimental Functions]({{ '/experimental-functions/' | relative_url }})
page, which is empty in this release.

Because this is pre-1.0 OSS software, users should pin a release version for production
research workflows and reconcile model outputs against their official analytics
stack before relying on them for trading, valuation, or risk sign-off.

## Repository Map

| Path | Purpose |
|---|---|
| `src/scalar.cpp` | Native scalar registration unit; implementation lives in `src/scalar/*.inc`. |
| `src/aggregate.cpp` | Native aggregate registration unit; implementation lives in `src/aggregate/*.inc`. |
| `src/macros.cpp` | SQL macro registration unit; macro groups live in `src/macros/*.inc`. |
| `src/table_functions.cpp` | Table-function registration unit; implementation lives in `src/table_functions/*.inc`. |
| `test/sql/gold_dataset.sql` and `test/sql/gold_tests.sql` | Deterministic behavior coverage for the function surface. |
| `docs/function_reference.md` | Function reference: one row per function with usage, purpose, and return notes. |
| `docs/function_examples.sql` | One runnable example per function. |
| `docs/function_catalog.jsonl` | The reference as JSON Lines for agents and tools. |
| `docs/llms.txt` | Plain-text documentation index for agents. |

## Playbooks

[Finance SQL Playbooks](playbooks.md) contains runnable examples for option desk
snapshots, cross-asset portfolio rollups, scenario PnL explain, rates curve
shifts, factor tear sheets, and market microstructure diagnostics. The companion
SQL is available at `examples/playbooks.sql`.

## Development And Contribution

Use [Development Guide](development.md) for local setup. Public contributions
should include focused SQL tests, updated docs, and a passing `make check`.
Synthetic fixtures are preferred; do not contribute proprietary market data,
vendor marks, credentials, or entitlement-dependent examples.

## Verification

Run the complete local verification before handing off source or docs changes:

```sh
make check
```
