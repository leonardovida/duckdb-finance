# DuckDB Finance

[![CI](https://github.com/leonardovida/duckdb-finance/actions/workflows/ci.yml/badge.svg)](https://github.com/leonardovida/duckdb-finance/actions/workflows/ci.yml)
[![DuckDB checks](https://github.com/leonardovida/duckdb-finance/actions/workflows/duckdb-check.yml/badge.svg)](https://github.com/leonardovida/duckdb-finance/actions/workflows/duckdb-check.yml)

Calculate returns and risk, price options and bonds, and analyze portfolios
directly in DuckDB. The `finance` community extension adds **420 SQL functions**
that run locally on your data. You supply prices, cash flows and model inputs.
The extension makes no network calls.

[Search functions](https://leonardovida.github.io/duckdb-finance/function-reference/) ·
[Cookbook](docs/function_cookbook.md) · [Agent guide](docs/agent_guide.md) ·
[Release notes](https://github.com/leonardovida/duckdb-finance/releases)

## Install and try it

Install once, then run `LOAD finance` in each new session. Check both versions
when reproducing results. This source tree targets DuckDB **v2.0.1**.

```sql
INSTALL finance FROM community;
LOAD finance;
SELECT version() AS duckdb_version, fin_version() AS finance_version;
```

### From closing prices to drawdown

Start with three daily closes. Use `lag` to pair each price with its predecessor,
then aggregate the two returns. The first row has no previous price and contributes
no return.

```sql
WITH prices(day, close) AS (
  VALUES (DATE '2026-01-05', 100), (DATE '2026-01-06', 110), (DATE '2026-01-07', 99)
), daily AS (
  SELECT day, fin_simple_return(close, lag(close) OVER (ORDER BY day)) AS r
  FROM prices
)
SELECT round(fin_total_return(r), 4) AS total_return,
       round(fin_max_drawdown(r ORDER BY day), 4) AS max_drawdown
FROM daily;
```

| Total return | Maximum drawdown |
|---:|---:|
| −1% | −10% |

The gain and loss compound to `1.10 × 0.90 − 1 = −0.01`. The drawdown measures
the fall from 110 to 99. For multiple assets, partition the window by symbol
and group the final query by symbol. Break timestamp ties with a sequence number.

### Price a European call and get its Greeks

```sql
WITH priced AS (
  SELECT fin_bsm_all('call', 100, 100, 1, 0.05, 0.20) AS risk
)
SELECT round(risk.price, 6) AS price, round(risk.delta, 6) AS delta,
       round(risk.vega / 100, 6) AS vega_per_point
FROM priced;
```

| Price | Delta | Vega per volatility point |
|---:|---:|---:|
| 10.450584 | 0.636831 | 0.375240 |

The call has one year to expiry, a 5% rate and 20% volatility. The struct
returns raw vega, so divide by 100 for a move from 20% to 21% volatility.
At expiry or zero volatility use `fin_bsm_price` alone. The combined result
is `NULL` when the full set of Greeks is undefined.

## Choose a calculation

| Task | Start with | What to check |
|---|---|---|
| Compare investment performance | [`fin_sharpe`](https://leonardovida.github.io/duckdb-finance/function-reference/#fin_sharpe), `fin_volatility` | Use decimal returns. Annualization defaults to 252. Use 12 for monthly observations. |
| Solve for a return | [`fin_xirr`](https://leonardovida.github.io/duckdb-finance/function-reference/#fin_xirr), `fin_irr` | XIRR uses actual dates and a 365-day year. IRR returns a rate per equal period. |
| Value a bond | [`fin_bond_price`](https://leonardovida.github.io/duckdb-finance/function-reference/#fin_bond_price), `fin_bond_ytm`, `fin_dv01` | Match coupon frequency, face value and the regular payment schedule. |
| Measure portfolio risk | [`fin_portfolio_vol`](https://leonardovida.github.io/duckdb-finance/function-reference/#fin_portfolio_vol), `fin_cov_matrix` | Align weights with matrix labels. See the [complete covariance workflow](examples/pairwise_covariance.sql). |
| Test a signal | `fin_cs_zscore`, `fin_cs_weight`, `fin_backtest`, `fin_performance` | One CTE per `fin_cs_*` step. Weights earn the next date's return. See [playbook 7](docs/playbooks.md). |
| Build a time series | [`fin_rsi`](https://leonardovida.github.io/duckdb-finance/function-reference/#fin_rsi), `fin_ema`, `fin_vwap` | Use an ordered window for a series and an ordered aggregate for the last indicator value. |
| Adapt source data | [`fin_normalize_ohlcv`](https://leonardovida.github.io/duckdb-finance/function-reference/#fin_normalize_ohlcv), `fin_calendar` | Call table functions in `FROM`. See [input schemas](docs/data_source_compatibility.md). |

A numeric domain failure can produce `NULL`. An unknown configuration string
raises an error. Check [units and model assumptions](docs/quant_developer_guide.md)
and reconcile outputs against your reference calculations before relying on
them for valuation or risk reporting. This project is pre-1.0.

## Find functions and examples

Search by task from inside DuckDB. An exact name returns the full contract:
signature with defaults, units, `NULL` and error behavior, and an example to run.

```sql
SELECT name, signature, description FROM fin_help('expected shortfall');
SELECT example FROM fin_help('fin_bond_price');
```

Optional parameters have defaults and can be named in any combination, such as
`fin_volatility(r, ddof := 0)`.

> `fin_help` and skipping an earlier optional parameter need **0.3.5** or
> later. On 0.3.4, query `duckdb_functions()` for `parameters`,
> `description` and `examples`, and name optional parameters from the left:
> `fin_volatility(r, 252, ddof := 0)`.

| You are | Start here |
|---|---|
| New to DuckDB or finance SQL | [Getting started](docs/getting_started.md) goes from prices to risk per symbol, with expected results. |
| Looking for a query to adapt | [Cookbook](docs/function_cookbook.md), [playbooks](examples/playbooks.sql) and [one tested query per function](docs/function_examples.sql). |
| Checking a model | [Quant developer guide](docs/quant_developer_guide.md) for units and model boundaries, and the [function reference](https://leonardovida.github.io/duckdb-finance/function-reference/). |
| An agent, or setting one up | [Agent guide](docs/agent_guide.md), [llms.txt](docs/llms.txt) and the [JSON Lines catalog](docs/function_catalog.jsonl). |
| Installing or updating | [Installation](docs/installation.md) covers community packages, restricted environments and Quack clients. |

### Set up an agent

Paste this into your project's `AGENTS.md` or `CLAUDE.md`:

```text
Use the DuckDB `finance` extension for finance calculations: INSTALL finance FROM community; LOAD finance;
Look functions up before writing SQL: FROM fin_help('<name or keywords>'). If fin_help is missing, query
duckdb_functions() for names that start with fin_.
Rates, returns and volatilities are decimals (0.05 is 5%). Risk functions take returns, not prices.
Put ORDER BY inside drawdowns and indicators: fin_max_drawdown(r ORDER BY ts).
Rules and pitfalls: https://leonardovida.github.io/duckdb-finance/agent-guide/
```

## Build and contribute

From this repository, with a sibling DuckDB checkout, run

```sh
git clone --depth 1 --branch v2.0.1 https://github.com/duckdb/duckdb.git ../duckdb
make query SQL="SELECT fin_version()"
make check
```

To look up a function without building DuckDB, run `make lookup Q=fin_xirr`
or `make lookup Q="bond duration"`. It ranks results the same way as `fin_help`.
For machine-readable output, run
`python3 scripts/lookup_function.py fin_xirr --json`.

Set `DUCKDB_ROOT=/path/to/duckdb` if DuckDB lives elsewhere. `make ci-static`
checks documentation and generated metadata without compiling. `make check`
also runs the DuckDB suites and numerical comparisons. Use `make benchmark`
for [release benchmarks](docs/performance_testing.md).

[Contributing](CONTRIBUTING.md) · [Development](docs/development.md) ·
[Repository instructions](AGENTS.md) · [Release process](docs/release.md) · [MIT license](LICENSE)
