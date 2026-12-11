# DuckDB Finance

[![CI](https://github.com/leonardovida/duckdb-finance/actions/workflows/ci.yml/badge.svg)](https://github.com/leonardovida/duckdb-finance/actions/workflows/ci.yml)

`finance` brings quant finance analytics into DuckDB. It gives you SQL-native
pricing, risk, returns, portfolio math, market microstructure helpers, and
validation checks without sending data to a pricing service or hiding model
assumptions behind an SDK session.

It is built for quant developers, desk strategists, risk engineers, and finance
users who want deterministic local analytics close to the data. `finance` is
available from DuckDB Community Extensions and can be installed with DuckDB's
standard community extension flow:

```sql
INSTALL finance FROM community;
LOAD finance;
```

```sql
-- After loading finance:

WITH priced AS (
  SELECT fin_bsm_all('call', 100, 100, 1, 0.05, 0.20) AS option_risk
)
SELECT option_risk.price, option_risk.delta,
       fin_bsm_implied_vol('call', option_risk.price, 100, 100, 1, 0.05) AS iv
FROM priced;
```

## Why It Exists

Finance workflows often start in SQL but detour into notebooks, services, or
vendor libraries for basic analytics. DuckDB Finance keeps that work inside
DuckDB:

- Price options, bonds, swaps, forwards, and cash flows.
- Calculate returns, volatility, drawdowns, Sharpe, Sortino, beta, VaR-style
  metrics, and data-quality checks.
- Aggregate portfolios with explicit caller-owned units and assumptions.
- Build table-function workflows for calendars, option chains, efficient
  frontiers, factor reports, bars, and grids.
- Keep analytics local, deterministic, and explicit when moving finance
  workflows into SQL.

All public functions live in the `fin_` namespace and use ordinary DuckDB types:
`DOUBLE`, `DATE`, `TIMESTAMP`, `VARCHAR`, `STRUCT`, `LIST`, and table results.

## 60 Seconds: How To Price And Risk An Option

Prerequisite: DuckDB with the `finance` extension loaded. Install it from DuckDB
Community Extensions or use a source build for local development.

1. Install and load the extension.

   ```sql
   INSTALL finance FROM community;
   LOAD finance;
   SELECT fin_version();
   ```

2. Price a live call and return its Greeks in one calculation.

   ```sql
   SELECT risk.price, risk.delta, risk.vega
   FROM (
     SELECT fin_bsm_all(fin_option_spec('call', 100, 100, 1, 0.05, 0.20)) AS risk
   );
   ```

Expect a price near 10.450584, delta near 0.636831 and raw vega near 37.524035.
Use `fin_bsm_price` alone at expiry or zero volatility. The full set of Greeks
is undefined there.

The [searchable function reference](https://leonardovida.github.io/duckdb-finance/function-reference/)
includes a runnable SQL example for every function. You can also find examples
inside DuckDB after loading the extension.

```sql
SELECT DISTINCT function_name, description, examples[1] AS example_sql
FROM duckdb_functions()
WHERE starts_with(function_name, 'fin_bond_')
ORDER BY function_name;
```

## What Is Included

| Area | Examples |
|---|---|
| Returns and risk | Simple/log returns, annualization, volatility, Sharpe, Sortino, EWMA volatility, drawdowns, outliers, quantile spread, capture ratios, VaR/CVaR-style helpers, and data-quality reports. |
| Options and volatility | Black-Scholes-Merton, Black-76, Bachelier, binomial trees, digital, Asian geometric, barrier, SABR/SVI helpers, Greeks, higher-order Greeks, and implied-volatility solvers. |
| Fixed income and cash flows | Discount factors, forward rates, PV/FV, NPV/IRR/XIRR/MIRR, annuities, bond price/YTM/duration/convexity/DV01, curve interpolation, and curve bootstrapping. |
| Portfolio analytics | Portfolio return, variance, volatility, Sharpe, table-shaped portfolio return/variance helpers, optimizer table functions, HRP fallback weights, efficient-frontier points, and rebalance trades. |
| Technical analysis and microstructure | OHLC/OHLCV helpers, indicators, VWAP/TWAP, spreads, microprice, imbalance, impact proxies, and tick/volume/dollar/imbalance bars. |
| Validation and schemas | Checks for prices, returns, OHLC rows, conventions, calendars, sessions, expected schemas, and source-normalized returns/OHLCV/options. |

See the [Function Reference](docs/function_reference.md) for the complete
registered surface and [Data Source Compatibility](docs/data_source_compatibility.md)
for adapting CSV, Parquet, MotherDuck, or vendor-shaped tables into canonical
finance columns.

## Status And Boundaries

This repository is early-stage OSS and should be treated as pre-1.0. The native
core is covered by deterministic DuckDB SQL tests, function-reference coverage,
golden fixtures, and performance coverage checks, but users should pin a release
version for production research workflows.

The extension is local and deterministic:

- It does not call market-data vendors or remote pricing services.
- Every function documents its model, units and conventions in the
  [Function Reference](docs/function_reference.md). Functions that are not yet
  recommended for production are listed on the
  [Experimental Functions](docs/experimental_functions.md) page; it is empty in
  this release.

## Install

```sql
INSTALL finance FROM community;
LOAD finance;
SELECT fin_version();
```

Community extensions are built and signed by DuckDB's community extension CI.
Locked-down environments can disable community extensions with DuckDB's
`allow_community_extensions` option.

To serve `finance` to other DuckDB 2.0 clients over the Quack remote protocol,
load it in the server process. Clients that `CONNECT` to the server do not need
the extension installed:

```sh
duckdb -cmd "LOAD finance" my_database.duckdb -serve
```

See [Installation: Quack Server](docs/installation.md#quack-server) for client
usage and which queries need the extension loaded on the client.

For development, build from source:

```sh
git clone --branch v2.0.1 https://github.com/duckdb/duckdb.git /path/to/duckdb
git clone https://github.com/leonardovida/duckdb-finance.git /path/to/duckdb-finance
cd /path/to/duckdb-finance
make debug DUCKDB_ROOT=/path/to/duckdb
```

The Makefile also supports an adjacent `../duckdb` checkout by default.

## More Examples

Run the finance playbooks from this repository checkout after loading the
extension:

```sql
INSTALL finance FROM community;
LOAD finance;
.read examples/playbooks.sql
```

For source builds, use `make smoke DUCKDB_ROOT=/path/to/duckdb` or run the same
SQL file from a DuckDB shell that has loaded the local unsigned extension.

Useful starting points:

- [Getting Started](docs/getting_started.md): first pricing and risk queries.
- [Agent Guide](docs/agent_guide.md): routing guide for agents writing SQL or
  changing the extension.
- [Function Cookbook](docs/function_cookbook.md): task-based examples for
  choosing functions.
- [Finance SQL Playbooks](docs/playbooks.md): runnable desk-style workflows.
- [Best Practices](docs/best_practices.md): units, validation, aggregation, and
  reconciliation guidance.
- [Quant Developer Guide](docs/quant_developer_guide.md): units, model
  boundaries, risk conventions, and reconciliation guidance.

## Develop And Verify

Run the full local check:

```sh
make check DUCKDB_ROOT=/path/to/duckdb
```

For CI-style validation without the verbose smoke suite:

```sh
make ci DUCKDB_ROOT=/path/to/duckdb
```

For full-surface profiling:

```sh
make perf DUCKDB_ROOT=/path/to/duckdb
```

## Documentation

GitHub Pages source lives in `docs/` and is published at:

- <https://leonardovida.github.io/duckdb-finance/>

Main docs:

- [Getting Started](docs/getting_started.md)
- [Agent Guide](docs/agent_guide.md)
- [Installation](docs/installation.md)
- [Function Cookbook](docs/function_cookbook.md)
- [Function Reference](docs/function_reference.md)
- [Data Source Compatibility](docs/data_source_compatibility.md)
- [Experimental Functions](docs/experimental_functions.md)
- [Finance SQL Playbooks](docs/playbooks.md)
- [Best Practices](docs/best_practices.md)
- [Quant Developer Guide](docs/quant_developer_guide.md)
- [Performance Testing](docs/performance_testing.md)
- [Release](docs/release.md)
- [Development Guide](docs/development.md)
- [Contributing](CONTRIBUTING.md)

For agents and tools:

- [`docs/llms.txt`](docs/llms.txt): plain-text index of the documentation with
  the conventions that apply to every function.
- [`docs/function_catalog.jsonl`](docs/function_catalog.jsonl): one JSON object
  per function with its kind, parameters, purpose, return notes, and a runnable
  example.
- [`AGENTS.md`](AGENTS.md): repository rules for agents that change the
  extension.
- In a session, `duckdb_functions()` carries the same description, parameter
  names, and example for every `fin_*` function.

## Design Principles

- Keep inputs explicit and caller-owned.
- Use normal DuckDB types rather than hidden external objects.
- Prefer deterministic local formulas over network-dependent behavior.
- Make units and model assumptions visible in SQL and docs.
- Cover edge cases with executable DuckDB tests.
- Keep golden datasets small, synthetic, and auditable.

## License

MIT. See [LICENSE](LICENSE).
