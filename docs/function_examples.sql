-- Runnable example for every registered fin_* function.
--
-- scripts/generate_function_metadata.py copies each example into the
-- duckdb_functions() `examples` column, and `make function-examples` runs every
-- example against a fresh in-memory database with only the extension loaded.
-- Examples must therefore be self-contained: inline VALUES, range(), literals
-- or CTEs, no fixture tables, files, or network access.
--
-- Format: one block per function, in docs/function_reference.md order.
--   -- fin_name                              header for SQL macros (their
--                                            parameter names come from DuckDB)
--   -- fin_name(arg, arg, ...)               header for native functions: the
--                                            parameter names shown by
--                                            duckdb_functions(); repeat the
--                                            line for overload shapes that
--                                            differ, shortest first
--   SELECT ...;                              exactly one statement
-- An overload with N positional arguments takes the first N names of the first
-- signature that has at least N names and whose `name:TYPE` hints (optional)
-- match its argument types.

-- fin_book_sweep(prices, sizes, quantity)
SELECT fin_book_sweep([100.02, 100.03, 100.05], [300, 500, 1000], 1000) AS fill;

-- fin_bps(x)
SELECT fin_bps(0.0125) AS bps;

-- fin_cents_to_money
SELECT fin_cents_to_money(12345, 2) AS amount;

-- fin_chi2_cdf(x, df)
SELECT fin_chi2_cdf(11.0705, 5.0) AS p;

-- fin_chi2_inv(p, df)
SELECT fin_chi2_inv(0.95, 5.0) AS x;

-- fin_choppiness(high, low, close, period := 14)
SELECT fin_choppiness(high, low, close, 14 ORDER BY ts) AS choppiness
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, close + 0.5 AS open, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_clip(x, lower, upper)
SELECT fin_clip(12.0, 0.0, 10.0) AS clipped;

-- fin_cmf(high, low, close, volume, period := 20)
SELECT fin_cmf(high, low, close, volume, 20 ORDER BY ts) AS cmf
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, close + 0.5 AS open, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_corwin_schultz_spread(high, low, close)
SELECT fin_corwin_schultz_spread(high, low, close ORDER BY d) AS spread
FROM (VALUES (DATE '2026-01-05', 101.0, 99.0, 100.0), (DATE '2026-01-06', 101.2, 99.1, 100.4), (DATE '2026-01-07', 101.1, 99.3, 99.8)) t(d, high, low, close);

-- fin_cross(a, b)
WITH averages AS (
  SELECT ts, fin_ema(close, 5) OVER w AS fast, fin_ema(close, 20) OVER w AS slow
  FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) AS close FROM range(60) t(i))
  WINDOW w AS (ORDER BY ts ROWS BETWEEN UNBOUNDED PRECEDING AND CURRENT ROW)
)
SELECT ts, fin_cross(fast, slow) OVER (ORDER BY ts ROWS BETWEEN UNBOUNDED PRECEDING AND CURRENT ROW) AS signal
FROM averages
QUALIFY signal <> 0
ORDER BY ts;

-- fin_effective_spread_bps(side, price, mid)
SELECT fin_effective_spread_bps(1, 100.05, 100.0) AS effective_bps;

-- fin_from_bps(bps)
SELECT fin_from_bps(125.0) AS decimal_rate;

-- fin_heikin_ashi(open, high, low, close)
SELECT fin_heikin_ashi(open, high, low, close ORDER BY ts) AS bar
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, close + 0.5 AS open, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_ichimoku(high, low, tenkan_period := 9, kijun_period := 26, senkou_period := 52)
SELECT fin_ichimoku(high, low, 9, 26, 52 ORDER BY ts) AS ichimoku
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, close + 0.5 AS open, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_money_round
SELECT fin_money_round(2.345, 2, 'half_even') AS rounded;

-- fin_money_sum
SELECT fin_money_sum(amount) AS total
FROM (VALUES (10.10::DECIMAL(18, 2)), (20.20), (0.05)) t(amount);

-- fin_money_to_cents
SELECT fin_money_to_cents(12.345, 'nearest') AS cents;

-- fin_money_weighted_sum
SELECT fin_money_weighted_sum(amount, weight) AS weighted
FROM (VALUES (100.0, 0.5), (200.0, 0.25)) t(amount, weight);

-- fin_norm_cdf(x)
SELECT fin_norm_cdf(1.96) AS p;

-- fin_norm_inv(p)
SELECT fin_norm_inv(0.975) AS z;

-- fin_norm_pdf(x)
SELECT fin_norm_pdf(0.0) AS density;

-- fin_ohlcv_rollup
SELECT time_bucket(INTERVAL 5 MINUTE, ts) AS bar_ts, fin_ohlcv_rollup(open, high, low, close, volume, ts) AS bar
FROM (SELECT TIMESTAMP '2026-01-02 09:30:00' + to_minutes(i) AS ts, 100 + i AS open, 102 + i AS high, 99 + i AS low, 101 + i AS close, 1000 AS volume FROM range(10) t(i))
GROUP BY bar_ts
ORDER BY bar_ts;

-- fin_order_flow_imbalance(bid, bid_size, ask, ask_size)
SELECT fin_order_flow_imbalance(bid, bid_size, ask, ask_size ORDER BY ts) AS ofi
FROM (VALUES (1, 100.00, 500.0, 100.02, 400.0), (2, 100.00, 700.0, 100.02, 300.0), (3, 100.01, 200.0, 100.03, 600.0)) t(ts, bid, bid_size, ask, ask_size);

-- fin_pivot_points
SELECT fin_pivot_points(105.0, 99.0, 102.0, 'camarilla') AS levels;

-- fin_price_impact_bps(side, mid, later_mid)
SELECT fin_price_impact_bps(1, 100.0, 100.02) AS impact_bps;

-- fin_realized_spread_bps(side, price, mid, later_mid)
SELECT fin_realized_spread_bps(1, 100.05, 100.0, 100.02) AS realized_bps;

-- fin_round_to_tick(price, tick, mode := 'nearest')
SELECT fin_round_to_tick(100.037, 0.05, 'nearest') AS price;

-- fin_safe_div(numerator, denominator, fallback := NULL)
SELECT fin_safe_div(1.0, 0.0, 0.0) AS ratio;

-- fin_slippage_bps(side, price, benchmark)
SELECT fin_slippage_bps(1, 100.05, 100.0) AS slippage_bps;

-- fin_student_t_cdf(x, df)
SELECT fin_student_t_cdf(2.228139, 10.0) AS p;

-- fin_student_t_inv(p, df)
SELECT fin_student_t_inv(0.975, 10.0) AS t;

-- fin_active_return
SELECT fin_active_return(r, benchmark_r, 252) AS active_return
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, benchmark_r);

-- fin_aggregate_return
SELECT month, fin_aggregate_return(r, 'simple') AS monthly_return
FROM (VALUES (1, 0.01), (1, 0.02), (2, -0.01), (2, 0.03)) t(month, r)
GROUP BY month ORDER BY month;

-- fin_alpha
SELECT fin_alpha(r, benchmark_r, 0.02, 252) AS alpha
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, benchmark_r);

-- fin_alpha_beta
SELECT fin_alpha_beta(r, benchmark_r, 0.02, 252) AS capm
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, benchmark_r);

-- fin_annual_return
SELECT fin_annual_return(r, 252) AS annual_return
FROM (VALUES (0.001), (0.002), (-0.001), (0.0015)) t(r);

-- fin_anova_oneway
SELECT fin_anova_oneway(value, grp) AS anova
FROM (VALUES (1.0, 'a'), (2.0, 'a'), (3.0, 'a'), (4.0, 'b'), (5.0, 'b'), (7.0, 'b')) t(value, grp);

-- fin_arithmetic_return
SELECT fin_arithmetic_return(r) AS mean_return
FROM (VALUES (0.01), (-0.02), (0.015)) t(r);

-- fin_avg_drawdown(r, initial_nav := 1)
SELECT fin_avg_drawdown(r ORDER BY ts) AS avg_drawdown
FROM (VALUES (1, 0.05), (2, -0.10), (3, 0.02), (4, -0.03), (5, 0.08)) t(ts, r);

-- fin_beta(r, benchmark_r)
SELECT fin_beta(r, benchmark_r) AS beta
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, benchmark_r);

-- fin_calmar
SELECT fin_calmar(r, ts, 252) AS calmar
FROM (VALUES (1, 0.05), (2, -0.10), (3, 0.02), (4, -0.03), (5, 0.08)) t(ts, r);

-- fin_christoffersen_test
SELECT fin_christoffersen_test(r, 0.0085, ts) AS coverage
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_conditional_drawdown_at_risk(r, confidence := 0.95)
SELECT fin_conditional_drawdown_at_risk(r, 0.8 ORDER BY ts) AS cdar
FROM (VALUES (1, 0.05), (2, -0.10), (3, 0.02), (4, -0.03), (5, 0.08)) t(ts, r);

-- fin_cramers_v
SELECT fin_cramers_v(x, y, false) AS cramers_v
FROM (VALUES ('a', 'u'), ('a', 'u'), ('b', 'v'), ('b', 'v'), ('a', 'v'), ('b', 'u'), ('a', 'u')) t(x, y);

-- fin_cs_demean
WITH signals AS (SELECT * FROM (VALUES (1, 'AAA', 0.04), (1, 'BBB', 0.01), (1, 'CCC', -0.02), (2, 'AAA', 0.03), (2, 'BBB', -0.01), (2, 'CCC', 0.01)) t(d, asset, x))
SELECT d, asset, fin_cs_demean(x, d) AS neutral FROM signals ORDER BY d, asset;

-- fin_cs_rank
WITH signals AS (SELECT * FROM (VALUES (1, 'AAA', 0.04), (1, 'BBB', 0.01), (1, 'CCC', -0.02), (2, 'AAA', 0.03), (2, 'BBB', -0.01), (2, 'CCC', 0.01)) t(d, asset, x))
SELECT d, asset, fin_cs_rank(x, d) AS pct_rank FROM signals ORDER BY d, asset;

-- fin_cs_weight
WITH signals AS (SELECT * FROM (VALUES (1, 'AAA', 0.04), (1, 'BBB', 0.01), (1, 'CCC', -0.02), (2, 'AAA', 0.03), (2, 'BBB', -0.01), (2, 'CCC', 0.01)) t(d, asset, x))
SELECT d, asset, fin_cs_weight(z, d) AS weight FROM (SELECT d, asset, fin_cs_zscore(x, d) AS z FROM signals) ORDER BY d, asset;

-- fin_cs_winsorize
WITH signals AS (SELECT * FROM (VALUES (1, 'AAA', 0.04), (1, 'BBB', 0.01), (1, 'CCC', -0.02), (2, 'AAA', 0.03), (2, 'BBB', -0.01), (2, 'CCC', 0.01)) t(d, asset, x))
SELECT d, asset, fin_cs_winsorize(x, d, 0.05, 0.95) AS clipped FROM signals ORDER BY d, asset;

-- fin_cs_zscore
WITH signals AS (SELECT * FROM (VALUES (1, 'AAA', 0.04), (1, 'BBB', 0.01), (1, 'CCC', -0.02), (2, 'AAA', 0.03), (2, 'BBB', -0.01), (2, 'CCC', 0.01)) t(d, asset, x))
SELECT d, asset, fin_cs_zscore(x, d) AS z FROM signals ORDER BY d, asset;

-- fin_cum_return
SELECT fin_cum_return(r, 'simple') AS cumulative_return
FROM (VALUES (0.01), (0.02), (-0.01)) t(r);

-- fin_cvar(r, confidence := 0.95, method := 'historical', loss_positive := true)
SELECT fin_cvar(r, 0.8, 'historical', true) AS cvar
FROM (VALUES (0.01), (-0.04), (0.02), (-0.01), (0.03), (-0.02), (0.005), (0.015), (-0.03), (0.01)) t(r);

-- fin_data_quality_report
SELECT fin_data_quality_report(x) AS report
FROM (VALUES (1.0), (NULL), ('nan'::DOUBLE), (2.0)) t(x);

-- fin_deflated_sharpe
SELECT fin_deflated_sharpe(r, 20, 0.5) AS probability
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_down_capture
SELECT fin_down_capture(r, benchmark_r) AS down_capture
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (-0.004, -0.006)) t(r, benchmark_r);

-- fin_downside_beta
SELECT fin_downside_beta(r, b) AS beta
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_downside_deviation(r, mar := 0, annualization := 252)
SELECT fin_downside_deviation(r, 0.0, 252) AS downside_deviation
FROM (VALUES (0.01), (-0.02), (0.015), (-0.005), (0.012)) t(r);

-- fin_drawdown(r, initial_nav := 1)
SELECT fin_drawdown(r ORDER BY ts) AS current_drawdown
FROM (VALUES (1, 0.05), (2, -0.10), (3, 0.02)) t(ts, r);

-- fin_drawdown_at_risk(r, confidence := 0.95)
SELECT fin_drawdown_at_risk(r, 0.8 ORDER BY ts) AS dar
FROM (VALUES (1, 0.05), (2, -0.10), (3, 0.02), (4, -0.03), (5, 0.08)) t(ts, r);

-- fin_drawdown_duration(r, initial_nav := 1)
SELECT fin_drawdown_duration(r ORDER BY ts) AS longest_drawdown_rows
FROM (VALUES (1, 0.05), (2, -0.10), (3, 0.02), (4, -0.03), (5, 0.20)) t(ts, r);

-- fin_entropy
SELECT fin_entropy(x) AS entropy_bits
FROM (VALUES ('a'), ('a'), ('b'), ('c')) t(x);

-- fin_ewma_variance(r, lambda := 0.94, annualization := 252)
SELECT fin_ewma_variance(r, 0.94, 252.0 ORDER BY ts) AS ewma_variance
FROM (VALUES (1, 0.01), (2, -0.02), (3, 0.015), (4, -0.005)) t(ts, r);

-- fin_excess_return
SELECT fin_excess_return(0.001, 0.05, 252, 'annual') AS excess_return;

-- fin_expectancy
SELECT fin_expectancy(r) AS expectancy
FROM (VALUES (0.02), (-0.01), (0.03), (-0.015)) t(r);

-- fin_from_log_return
SELECT fin_from_log_return(0.05) AS simple_return;

-- fin_gain_to_pain
SELECT fin_gain_to_pain(r) AS gain_to_pain
FROM (VALUES (0.02), (-0.01), (0.03), (-0.015)) t(r);

-- fin_garch11_forecast(r, omega, alpha, beta, initial_var := NULL, annualization := 252)
SELECT fin_garch11_forecast(r, 0.000002, 0.08, 0.9 ORDER BY ts) AS annualized_variance
FROM (VALUES (1, 0.01), (2, -0.02), (3, 0.015), (4, -0.005), (5, 0.007)) t(ts, r);

-- fin_geometric_return
SELECT fin_geometric_return(r) AS geometric_mean
FROM (VALUES (0.10), (-0.05), (0.08)) t(r);

-- fin_gross_return
SELECT fin_gross_return(r) AS gross_return
FROM (VALUES (0.10), (-0.05), (0.08)) t(r);

-- fin_hill_tail_index(r, tail_fraction := 0.05)
SELECT fin_hill_tail_index(r, 0.1) AS tail_index
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_hit_ratio
SELECT fin_hit_ratio(r, 0.0, 252) AS hit_ratio
FROM (VALUES (0.02), (-0.01), (0.03), (-0.015)) t(r);

-- fin_information_ratio
SELECT fin_information_ratio(r, benchmark_r, 252) AS information_ratio
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, benchmark_r);

-- fin_is_decimal_return
SELECT fin_is_decimal_return(0.05) AS decimal_ok, fin_is_decimal_return(5.0) AS percent_like;

-- fin_is_outlier_zscore(x, mean, stddev, threshold := 3)
SELECT fin_is_outlier_zscore(3.1, 0.0, 1.0, 3.0) AS is_outlier;

-- fin_iv_percentile(iv)
SELECT fin_iv_percentile(iv ORDER BY quote_date) AS iv_percentile
FROM (VALUES (DATE '2026-01-02', 0.20), (DATE '2026-01-05', 0.25), (DATE '2026-01-06', 0.18), (DATE '2026-01-07', 0.22)) t(quote_date, iv);

-- fin_iv_rank(iv)
SELECT fin_iv_rank(iv ORDER BY quote_date) AS iv_rank
FROM (VALUES (DATE '2026-01-02', 0.20), (DATE '2026-01-05', 0.25), (DATE '2026-01-06', 0.18), (DATE '2026-01-07', 0.22)) t(quote_date, iv);

-- fin_jarque_bera(x)
SELECT fin_jarque_bera(r) AS normality
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_jensen_alpha
SELECT fin_jensen_alpha(r, benchmark_r, 0.02, 252) AS jensen_alpha
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, benchmark_r);

-- fin_kahan_sum
SELECT fin_kahan_sum(0.1::DOUBLE) AS total
FROM range(10);

-- fin_ks_test(x, y)
SELECT fin_ks_test(x, y) AS ks
FROM (VALUES (0.1, 0.4), (0.2, 0.5), (0.3, 0.6), (0.35, 0.7), (NULL, 0.8)) t(x, y);

-- fin_kupiec_test(r, var, confidence := 0.95)
SELECT fin_kupiec_test(r, 0.0085, 0.95) AS backtest
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_log_return
SELECT fin_log_return(105.0, 100.0) AS log_return;

-- fin_loss_rate
SELECT fin_loss_rate(r) AS loss_rate
FROM (VALUES (0.02), (-0.01), (0.03), (-0.015)) t(r);

-- fin_m2
SELECT fin_m2(r, b, 0.02) AS m2
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_mad
SELECT fin_mad(x) AS mad
FROM (VALUES (1.0), (2.0), (2.0), (4.0), (10.0)) t(x);

-- fin_mann_whitney_u(x, y)
SELECT fin_mann_whitney_u(x, y) AS mwu
FROM (VALUES (1.0, 4.0), (2.0, 5.0), (3.0, 6.0), (3.5, 7.0)) t(x, y);

-- fin_martin_ratio
SELECT fin_martin_ratio(r, ts, 0.02) AS martin
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_max_drawdown(r, initial_nav := 1)
SELECT fin_max_drawdown(r ORDER BY ts) AS max_drawdown
FROM (VALUES (1, 0.05), (2, -0.10), (3, 0.02), (4, -0.03), (5, 0.08)) t(ts, r);

-- fin_min_track_record
SELECT fin_min_track_record(r) AS observations_needed
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_missing_count
SELECT fin_missing_count(x) AS missing
FROM (VALUES (1.0), (NULL), ('nan'::DOUBLE), (2.0)) t(x);

-- fin_mutual_information
SELECT fin_mutual_information(x, y, 2) AS mutual_information_nats
FROM (VALUES (1.0, 1.1), (2.0, 2.2), (3.0, 2.9), (4.0, 4.2), (5.0, 5.1), (6.0, 5.8)) t(x, y);

-- fin_omega_ratio
SELECT fin_omega_ratio(r, 0.0, 252) AS omega
FROM (VALUES (0.02), (-0.01), (0.03), (-0.015)) t(r);

-- fin_outlier_count(x, threshold:DOUBLE, /)
-- fin_outlier_count(x, method := 'zscore', threshold := 3)
SELECT fin_outlier_count(x, 'zscore', 2.0) AS outliers
FROM (VALUES (1.0), (1.1), (0.9), (1.0), (1.2), (0.8), (1.0), (9.0)) t(x);

-- fin_parametric_cvar
SELECT fin_parametric_cvar(0.0005, 0.02, 0.99, 10.0, 'normal', NULL) AS cvar_10d;

-- fin_parse_return_method(method)
SELECT fin_parse_return_method('LOG') AS method;

-- fin_payoff_ratio
SELECT fin_payoff_ratio(r) AS payoff_ratio
FROM (VALUES (0.02), (-0.01), (0.03), (-0.015)) t(r);

-- fin_performance
SELECT unnest(fin_performance(r, d, benchmark_r, risk_free := 0.02))
FROM (VALUES (1, 0.010, 0.008), (2, -0.020, -0.012), (3, 0.015, 0.011), (4, 0.004, 0.006), (5, -0.006, -0.002)) t(d, r, benchmark_r);

-- fin_price_from_return
SELECT fin_price_from_return(100.0, 0.05, 'simple') AS price;

-- fin_probabilistic_sharpe
SELECT fin_probabilistic_sharpe(r, 1.0) AS probability
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_rank_corr
SELECT fin_rank_corr(x, y, 'kendall') AS kendall_tau
FROM (VALUES (1.0, 2.0), (2.0, 1.0), (3.0, 4.0), (4.0, 3.0), (5.0, 5.0)) t(x, y);

-- fin_realized_beta
SELECT fin_realized_beta(r, benchmark_r) AS beta
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, benchmark_r);

-- fin_realized_corr
SELECT fin_realized_corr(r1, r2) AS corr
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r1, r2);

-- fin_realized_cov
SELECT fin_realized_cov(r1, r2) AS cov
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r1, r2);

-- fin_realized_quarticity
SELECT fin_realized_quarticity(log_r, 252) AS quarticity
FROM (VALUES (0.001), (-0.002), (0.0015), (-0.0005)) t(log_r);

-- fin_realized_variance
SELECT fin_realized_variance(log_r, 252) AS realized_variance
FROM (VALUES (0.001), (-0.002), (0.0015), (-0.0005)) t(log_r);

-- fin_realized_vol
SELECT fin_realized_vol(log_r, 252) AS realized_vol
FROM (VALUES (0.001), (-0.002), (0.0015), (-0.0005)) t(log_r);

-- fin_return
SELECT fin_return(105.0, 100.0, 'log') AS log_return;

-- fin_rolling_beta(r, factor_r)
SELECT ts, fin_rolling_beta(r, factor_r) OVER (ORDER BY ts ROWS BETWEEN 2 PRECEDING AND CURRENT ROW) AS beta_3
FROM (VALUES (1, 0.010, 0.008), (2, -0.020, -0.015), (3, 0.015, 0.010), (4, 0.004, 0.002)) t(ts, r, factor_r)
ORDER BY ts;

-- fin_rolling_zscore(x, ts)
SELECT ts, fin_rolling_zscore(x, ts) OVER (ORDER BY ts ROWS BETWEEN 3 PRECEDING AND CURRENT ROW) AS zscore_4
FROM (VALUES (1, 10.0), (2, 11.0), (3, 9.5), (4, 12.0), (5, 10.5)) t(ts, x)
ORDER BY ts;

-- fin_semivariance
SELECT fin_semivariance(r, 0.0, 252) AS semivariance
FROM (VALUES (0.01), (-0.02), (0.015), (-0.005)) t(r);

-- fin_sharpe(r, risk_free := 0, annualization := 252)
SELECT fin_sharpe(r, 0.02, 252) AS sharpe
FROM (VALUES (0.010), (-0.004), (0.006), (0.002), (0.008)) t(r);

-- fin_simple_return
SELECT fin_simple_return(105.0, 100.0) AS simple_return;

-- fin_sortino(r, mar := 0, annualization := 252)
SELECT fin_sortino(r, 0.0, 252) AS sortino
FROM (VALUES (0.010), (-0.004), (0.006), (-0.002), (0.008)) t(r);

-- fin_stability(r)
SELECT fin_stability(r ORDER BY ts) AS stability
FROM (VALUES (1, 0.010), (2, 0.004), (3, 0.006), (4, -0.002), (5, 0.008)) t(ts, r);

-- fin_stable_corr
SELECT fin_stable_corr(y, x) AS corr
FROM (VALUES (1.0, 1.0), (2.1, 2.0), (2.9, 3.0), (4.2, 4.0)) t(y, x);

-- fin_stable_cov
SELECT fin_stable_cov(y, x) AS cov
FROM (VALUES (1.0, 1.0), (2.1, 2.0), (2.9, 3.0), (4.2, 4.0)) t(y, x);

-- fin_stable_mean
SELECT fin_stable_mean(x) AS mean
FROM (VALUES (1e9 + 1.0), (1e9 + 2.0), (1e9 + 3.0)) t(x);

-- fin_stable_stddev
SELECT fin_stable_stddev(x, 1) AS stddev
FROM (VALUES (1.0), (2.0), (4.0)) t(x);

-- fin_stable_var
SELECT fin_stable_var(x, 0) AS population_variance
FROM (VALUES (1.0), (2.0), (4.0)) t(x);

-- fin_supertrend(high, low, close, period := 10, multiplier := 3)
SELECT fin_supertrend(high, low, close, 10, 3.0 ORDER BY ts) AS trend
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, close + 0.5 AS open, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_tail_ratio
SELECT fin_tail_ratio(r, 0.9, 0.1) AS tail_ratio
FROM (VALUES (0.01), (-0.04), (0.02), (-0.01), (0.03), (-0.02), (0.005), (0.015)) t(r);

-- fin_theils_u
SELECT fin_theils_u(x, y) AS theils_u
FROM (VALUES ('a', 'u'), ('a', 'u'), ('b', 'v'), ('b', 'v'), ('a', 'v'), ('b', 'u')) t(x, y);

-- fin_tick_sign(price)
SELECT ts, price, fin_tick_sign(price) OVER (ORDER BY ts ROWS BETWEEN UNBOUNDED PRECEDING AND CURRENT ROW) AS side
FROM (VALUES (1, 100.0), (2, 100.1), (3, 100.1), (4, 99.9), (5, 99.9)) t(ts, price)
ORDER BY ts;

-- fin_to_log_return
SELECT fin_to_log_return(0.05) AS log_return;

-- fin_total_return(r, method := 'simple')
SELECT fin_total_return(r, 'simple') AS total_return
FROM (VALUES (0.01), (0.02), (-0.01)) t(r);

-- fin_tracking_error
SELECT fin_tracking_error(r, benchmark_r, 252) AS tracking_error
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, benchmark_r);

-- fin_treynor_ratio
SELECT fin_treynor_ratio(r, benchmark_r, 0.02, 252) AS treynor
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, benchmark_r);

-- fin_trimmed_mean(x, lower_q := 0.05, upper_q := 0.95)
SELECT fin_trimmed_mean(x, 0.1, 0.9) AS trimmed_mean
FROM (VALUES (1.0), (2.0), (3.0), (4.0), (100.0)) t(x);

-- fin_tsi(close, slow_period := 25, fast_period := 13, signal_period := 13)
SELECT fin_tsi(close, 25, 13, 13 ORDER BY ts) AS tsi
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, close + 0.5 AS open, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_ttest_1samp
SELECT fin_ttest_1samp(x, 0.0) AS ttest
FROM (VALUES (0.5), (1.2), (0.8), (1.5), (0.9)) t(x);

-- fin_ttest_2samp
SELECT fin_ttest_2samp(x, y, true) AS ttest
FROM (VALUES (1.0, 2.0), (2.0, 3.0), (3.0, 4.5), (2.5, 3.5)) t(x, y);

-- fin_ulcer_index(r)
SELECT fin_ulcer_index(r ORDER BY ts) AS ulcer_index
FROM (VALUES (1, 0.05), (2, -0.10), (3, 0.02), (4, -0.03), (5, 0.08)) t(ts, r);

-- fin_up_capture
SELECT fin_up_capture(r, benchmark_r) AS up_capture
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, benchmark_r);

-- fin_upside_beta
SELECT fin_upside_beta(r, b) AS beta
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_upside_deviation
SELECT fin_upside_deviation(r, 0.0, 252) AS upside_deviation
FROM (VALUES (0.01), (-0.02), (0.015), (-0.005)) t(r);

-- fin_validate_return(r, max_abs := 1)
SELECT fin_validate_return(0.05) AS ok, fin_validate_return(-1.5) AS below_total_loss;

-- fin_value_area(profile, share := 0.7)
SELECT fin_value_area(fin_volume_profile(price, volume, 10), 0.7) AS area
FROM (SELECT 100 + 2 * sin(i / 7) AS price, 100 + i % 9 AS volume FROM range(200) t(i));

-- fin_volatility(r, annualization := 252, ddof := 1)
SELECT fin_volatility(r, 252, 1) AS volatility
FROM (VALUES (0.010), (-0.004), (0.006), (0.002), (0.008)) t(r);

-- fin_vortex(high, low, close, period := 14)
SELECT fin_vortex(high, low, close, 14 ORDER BY ts) AS vortex
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, close + 0.5 AS open, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_weighted_mean
SELECT fin_weighted_mean(x, w) AS weighted_mean
FROM (VALUES (1.0, 1.0), (2.0, 2.0), (3.0, 1.0)) t(x, w);

-- fin_weighted_quantile(x, w, q, method := 'linear')
SELECT fin_weighted_quantile(x, w, 0.5, 'linear') AS weighted_median
FROM (VALUES (1.0, 1.0), (2.0, 2.0), (3.0, 1.0)) t(x, w);

-- fin_weighted_stddev
SELECT fin_weighted_stddev(x, w, 0) AS weighted_stddev
FROM (VALUES (1.0, 1.0), (2.0, 2.0), (3.0, 1.0)) t(x, w);

-- fin_weighted_var
SELECT fin_weighted_var(x, w, 0) AS weighted_variance
FROM (VALUES (1.0, 1.0), (2.0, 2.0), (3.0, 1.0)) t(x, w);

-- fin_welch_ttest
SELECT fin_welch_ttest(x, y) AS welch
FROM (VALUES (1.0, 2.0), (2.0, 3.0), (3.0, 6.5), (2.5, 3.5)) t(x, y);

-- fin_win_rate
SELECT fin_win_rate(r) AS win_rate
FROM (VALUES (0.02), (-0.01), (0.03), (-0.015)) t(r);

-- fin_winsorized_mean(x, lower_q := 0.05, upper_q := 0.95)
SELECT fin_winsorized_mean(x, 0.1, 0.9) AS winsorized_mean
FROM (VALUES (1.0), (2.0), (3.0), (4.0), (100.0)) t(x);

-- fin_zscore_last
SELECT fin_zscore_last(x, ts) AS zscore
FROM (VALUES (1, 10.0), (2, 11.0), (3, 9.5), (4, 12.0)) t(ts, x);

-- fin_ztest_mean
SELECT fin_ztest_mean(x, 0.0, 1.0) AS ztest
FROM (VALUES (0.5), (1.2), (0.8), (1.5), (0.9)) t(x);

-- fin_accretion_dilution(acquirer_net_income, acquirer_shares, target_net_income, new_shares, after_tax_adjustment := 0)
SELECT unnest(fin_accretion_dilution(500.0, 200.0, 80.0, 40.0, after_tax_adjustment := 15.0));

-- fin_accrued_interest(settlement_date, last_coupon_date, next_coupon_date, coupon_rate, face := 100, day_count := 'ACT/365F')
SELECT fin_accrued_interest(DATE '2026-04-01', DATE '2026-01-01', DATE '2026-07-01', 0.04, 100.0, 'ACT/365F') AS accrued;

-- fin_altman_z(working_capital, retained_earnings, ebit, equity_value, sales, total_assets, total_liabilities, model := 'public')
SELECT fin_altman_z(120.0, 300.0, 150.0, 900.0, 1100.0, 1000.0, 550.0) AS z_score;

-- fin_annuity_payment(rate, periods, present_value, future_value := 0, timing := 'end')
SELECT fin_annuity_payment(0.05 / 12, 360.0, 300000.0, 0.0, 'end') AS monthly_payment;

-- fin_annuity_periods(rate, payment, present_value, future_value := 0, timing := 'end')
SELECT fin_annuity_periods(0.06 / 12, -2000.0, 300000.0) AS months_to_repay;

-- fin_annuity_present_value(rate, periods, payment, future_value := 0, timing := 'end')
SELECT fin_annuity_present_value(0.06 / 12, 360.0, -2000.0) AS affordable_loan;

-- fin_annuity_rate(periods, payment, present_value, future_value := 0, timing := 'end')
SELECT 12 * fin_annuity_rate(360.0, -1800.0, 300000.0) AS annual_rate;

-- fin_bond_analytics(coupon_rate, ytm, settlement_date, maturity_date, frequency := 2, face := 100, day_count := 'ACT/ACT ICMA')
SELECT unnest(fin_bond_analytics(0.045, 0.0425, DATE '2026-03-10', DATE '2036-02-15'));

-- fin_bond_cashflows(coupon_rate, settlement_date, maturity_date, frequency := 2, face := 100)
SELECT unnest(fin_bond_cashflows(0.045, DATE '2026-03-10', DATE '2028-02-15', face := 1000000), recursive := true);

-- fin_bond_convexity(coupon_rate, ytm, maturity, frequency := 2, face := 100)
SELECT fin_bond_convexity(0.05, 0.04, 5.0, 2, 100.0) AS convexity;

-- fin_bond_duration(coupon_rate, ytm, maturity, frequency := 2, face := 100, kind := 'macaulay')
SELECT fin_bond_duration(0.05, 0.04, 5.0, 2, 100.0, 'modified') AS modified_duration;

-- fin_bond_price(coupon_rate, ytm, maturity, frequency := 2, face := 100)
SELECT fin_bond_price(0.05, 0.04, 5.0, 2, 100.0) AS price;

-- fin_bond_price_curve(coupon_rate, maturity, maturities, zero_rates, spread := 0, frequency := 2, face := 100)
SELECT fin_bond_price_curve(0.05, 5.0, [1.0, 2.0, 5.0, 10.0], [0.035, 0.036, 0.038, 0.04], spread := 0.0125) AS dirty_price;

-- fin_bond_price_dates(coupon_rate, ytm, settlement_date, maturity_date, frequency := 2, face := 100, day_count := 'ACT/ACT ICMA')
SELECT fin_bond_price_dates(0.0575, 0.065, DATE '2008-02-15', DATE '2017-11-15', day_count := '30U/360') AS clean_price;

-- fin_bond_ytm(price, coupon_rate, maturity, frequency := 2, face := 100)
SELECT fin_bond_ytm(104.49, 0.05, 5.0, 2, 100.0) AS ytm;

-- fin_bond_ytm_dates(clean_price, coupon_rate, settlement_date, maturity_date, frequency := 2, face := 100, day_count := 'ACT/ACT ICMA')
SELECT fin_bond_ytm_dates(95.04287, 0.0575, DATE '2008-02-15', DATE '2016-11-15', day_count := '30U/360') AS ytm;

-- fin_cashflow_spec
SELECT fin_cashflow_spec(1000.0, DATE '2026-06-30', 'usd') AS cashflow;

-- fin_curve_spec
SELECT fin_curve_spec([0.5, 1.0, 2.0], [0.04, 0.045, 0.05], 'zero_rate', 'linear', 'continuous', 'ACT/365F') AS curve;

-- fin_curve_zero_rate(maturities, zero_rates, t)
SELECT fin_curve_zero_rate([0.5, 1.0, 2.0], [0.04, 0.045, 0.05], 1.5) AS zero_rate;

-- fin_dcf(cashflows, discount_rate, terminal_growth := NULL, terminal_value := NULL, net_debt := 0, mid_year := false)
SELECT unnest(fin_dcf([100.0, 110.0, 120.0, 128.0, 135.0], 0.09, terminal_growth := 0.025, net_debt := 400.0));

-- fin_default_probability(spread, t, recovery := 0.4)
SELECT fin_default_probability(0.0150, 5.0) AS five_year_default_probability;

-- fin_diluted_shares(basic_shares, share_price, units, strikes)
SELECT fin_diluted_shares(100.0, 40.0, [5.0, 3.0, 2.0], [20.0, 45.0, 0.0]) AS diluted_shares;

-- fin_forward_rate(df1, df2, t1, t2, compounding := 'continuous')
SELECT fin_forward_rate(0.9608, 0.8869, 1.0, 2.0, 'continuous') AS forward_rate;

-- fin_fra_rate(r1, r2, t1, t2)
SELECT fin_fra_rate(0.04, 0.05, 1.0, 2.0) AS forward_rate;

-- fin_future_value(present_value, rate, t, compounding := 'continuous')
SELECT fin_future_value(100.0, 0.05, 2.0, 'annual') AS future_value;

-- fin_interpolate_curve(maturities, values, t)
SELECT fin_interpolate_curve([0.5, 1.0, 2.0], [0.04, 0.045, 0.05], 1.5) AS value;

-- fin_irr(cashflows, guess := 0.1)
SELECT fin_irr([-100.0, 60.0, 60.0]) AS irr;

-- fin_irr_agg
SELECT deal, fin_irr_agg(amount, year) AS irr
FROM (VALUES ('A', 0, -100.0), ('A', 1, 30.0), ('A', 2, 90.0), ('B', 0, -50.0), ('B', 1, 0.0), ('B', 2, 70.0)) t(deal, year, amount)
GROUP BY deal ORDER BY deal;

-- fin_key_rate_durations(coupon_rate, maturity, maturities, zero_rates, spread := 0, frequency := 2, face := 100)
SELECT fin_key_rate_durations(0.05, 7.0, [1.0, 2.0, 5.0, 10.0], [0.035, 0.036, 0.038, 0.04]) AS key_rate_durations;

-- fin_loan_balance(principal, rate, periods, period, balloon := 0)
SELECT fin_loan_balance(300000.0, 0.06 / 12, 360, 60) AS balance_after_five_years;

-- fin_loan_schedule(principal, rate, periods, balloon := 0)
SELECT unnest(fin_loan_schedule(10000.0, 0.06 / 12, 4), recursive := true);

-- fin_merton_credit(equity_value, equity_vol, debt, rate, t := 1)
SELECT unnest(fin_merton_credit(3.0, 0.8, 10.0, 0.05));

-- fin_mirr(cashflows, finance_rate, reinvest_rate)
SELECT fin_mirr([-100.0, 60.0, 60.0], 0.1, 0.05) AS mirr;

-- fin_nelson_siegel(t, beta0, beta1, beta2, tau1, beta3 := 0, tau2 := 1)
SELECT t, fin_nelson_siegel(t, 0.04, -0.01, -0.005, 1.8, beta3 := 0.01, tau2 := 9.0) AS zero_rate
FROM (VALUES (0.5), (2.0), (10.0)) maturities(t);

-- fin_npv(rate, cashflows)
-- fin_npv(cashflows, times, rate, compounding := 'annual')
SELECT fin_npv(0.1, [-100.0, 60.0, 60.0]) AS npv;

-- fin_present_value(future_value, rate, t, compounding := 'continuous')
SELECT fin_present_value(110.25, 0.05, 2.0, 'annual') AS present_value;

-- fin_rate_from_discount(discount_factor, t, compounding := 'continuous', frequency := 1)
SELECT fin_rate_from_discount(0.9512, 1.0, 'continuous') AS zero_rate;

-- fin_relever_beta(asset_beta, debt_to_equity, tax_rate := 0)
SELECT fin_relever_beta(0.9, 0.6, 0.25) AS equity_beta;

-- fin_swap_rate(times, discount_factors)
SELECT fin_swap_rate([1.0, 2.0, 3.0], [0.96, 0.92, 0.88]) AS par_rate;

-- fin_unlever_beta(equity_beta, debt_to_equity, tax_rate := 0)
SELECT fin_unlever_beta(1.3, 0.5, 0.25) AS asset_beta;

-- fin_validate_curve_spec
SELECT fin_validate_curve_spec(fin_curve_spec([1.0, 0.5], [0.04, 0.05])) AS check;

-- fin_wacc(equity_value, debt_value, cost_of_equity, cost_of_debt, tax_rate := 0)
SELECT fin_wacc(700.0, 300.0, 0.10, 0.06, 0.25) AS wacc;

-- fin_xirr(cashflows, dates, guess := 0.1)
SELECT fin_xirr([-100.0, 50.0, 60.0], [DATE '2026-01-01', DATE '2026-07-01', DATE '2027-01-01']) AS xirr;

-- fin_xirr_agg
SELECT fund, fin_xirr_agg(amount, d) AS irr
FROM (VALUES ('I', DATE '2023-01-15', -100.0), ('I', DATE '2024-06-30', 40.0), ('I', DATE '2026-01-15', 95.0), ('II', DATE '2024-03-01', -80.0), ('II', DATE '2026-03-01', 96.8)) t(fund, d, amount)
GROUP BY fund ORDER BY fund;

-- fin_yearfrac(start_date, end_date, day_count := 'ACT/365F')
SELECT fin_yearfrac(DATE '2026-01-15', DATE '2026-07-15', '30/360') AS year_fraction;

-- fin_american_all(spec)
-- fin_american_all(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_american_all('put', 100.0, 100.0, 1.0, 0.05, 0.2) AS american;

-- fin_american_greeks(spec)
-- fin_american_greeks(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_american_greeks('put', 100.0, 100.0, 1.0, 0.05, 0.2) AS greeks;

-- fin_american_implied_vol(spec, price)
-- fin_american_implied_vol(kind, price, spot, strike, ttm, rate, dividend_yield := 0)
SELECT fin_american_implied_vol('put', 6.09, 100.0, 100.0, 1.0, 0.05) AS implied_vol;

-- fin_american_price(spec)
-- fin_american_price(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_american_price('put', 100.0, 100.0, 1.0, 0.05, 0.2) AS price;

-- fin_z_spread(price, coupon_rate, maturity, maturities, zero_rates, frequency := 2, face := 100)
SELECT fin_bps(fin_z_spread(99.5, 0.05, 5.0, [1.0, 2.0, 5.0, 10.0], [0.035, 0.036, 0.038, 0.04])) AS z_spread_bps;

-- fin_asian_geometric_price(spec)
-- fin_asian_geometric_price(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_asian_geometric_price('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS price;

-- fin_asian_price(spec, observations := 0)
-- fin_asian_price(kind, spot, strike, ttm, rate, vol, dividend_yield := 0, observations := 0)
SELECT fin_asian_price('call', 100.0, 100.0, 1.0, 0.05, 0.2, 0.0, 12) AS price;

-- fin_asset_or_nothing_price(spec)
-- fin_asset_or_nothing_price(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_asset_or_nothing_price('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS price;

-- fin_bachelier_greeks(kind, forward, strike, ttm, rate, normal_vol)
SELECT fin_bachelier_greeks('call', 100.0, 100.0, 1.0, 0.05, 5.0) AS greeks;

-- fin_bachelier_implied_vol(kind, price, forward, strike, ttm, rate, guess, tolerance)
SELECT fin_bachelier_implied_vol('call', 1.9, 100.0, 100.0, 1.0, 0.05) AS normal_vol;

-- fin_bachelier_price(kind, forward, strike, ttm, rate, normal_vol)
SELECT fin_bachelier_price('call', 100.0, 100.0, 1.0, 0.05, 5.0) AS price;

-- fin_barrier_discrete_level(spot, barrier, vol, interval)
SELECT fin_barrier_discrete_level(100.0, 120.0, 0.2, 1.0 / 252) AS shifted_barrier;

-- fin_barrier_price(kind, barrier_type, spot, strike, barrier, ttm, rate, vol)
-- fin_barrier_price(kind, barrier_type, spot, strike, barrier, rebate, ttm, rate, vol, dividend_yield := 0)
SELECT fin_barrier_price('call', 'up-out', 100.0, 100.0, 120.0, 0.0, 1.0, 0.05, 0.2, 0.0) AS price;

-- fin_binomial_price(kind, spot, strike, ttm, rate, vol, dividend_yield := 0, steps := 200, exercise := 'european', tree := 'crr')
SELECT fin_binomial_price('put', 100.0, 100.0, 1.0, 0.05, 0.2, 0.0, 200, 'american', 'crr') AS price;

-- fin_black76_greeks(kind, forward, strike, ttm, rate, vol)
SELECT fin_black76_greeks('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS greeks;

-- fin_black76_implied_vol(kind, price, forward, strike, ttm, rate, guess := 0.2, tolerance := 1e-8)
SELECT fin_black76_implied_vol('call', 7.58, 100.0, 100.0, 1.0, 0.05) AS vol;

-- fin_black76_price(kind, forward, strike, ttm, rate, vol)
SELECT fin_black76_price('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS price;

-- fin_bsm_all(spec)
-- fin_bsm_all(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_all('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS bsm;

-- fin_bsm_charm(spec)
-- fin_bsm_charm(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_charm('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS charm;

-- fin_bsm_color(spec)
-- fin_bsm_color(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_color('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS color;

-- fin_bsm_d1(spec)
-- fin_bsm_d1(spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_d1(100.0, 100.0, 1.0, 0.05, 0.2, 0.0) AS d1;

-- fin_bsm_d2(spec)
-- fin_bsm_d2(spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_d2(100.0, 100.0, 1.0, 0.05, 0.2, 0.0) AS d2;

-- fin_bsm_delta(spec)
-- fin_bsm_delta(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_delta('put', 100.0, 100.0, 1.0, 0.05, 0.2) AS delta;

-- fin_bsm_elasticity(spec)
-- fin_bsm_elasticity(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_elasticity('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS elasticity;

-- fin_bsm_gamma(spec)
-- fin_bsm_gamma(spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_gamma(100.0, 100.0, 1.0, 0.05, 0.2, 0.0) AS gamma;

-- fin_bsm_greeks(spec)
-- fin_bsm_greeks(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_greeks(fin_option_spec('call', 100.0, 100.0, 1.0, 0.05, 0.2)) AS greeks;

-- fin_bsm_implied_vol(spec, price)
-- fin_bsm_implied_vol(kind, price, spot, strike, ttm, rate, dividend_yield := 0, guess := 0.2, tolerance := 1e-8, max_iterations := 100)
SELECT fin_bsm_implied_vol('call', 10.4506, 100.0, 100.0, 1.0, 0.05) AS implied_vol;

-- fin_bsm_price(spec)
-- fin_bsm_price(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_price('call', 100.0, 100.0, 1.0, 0.05, 0.2, 0.01) AS price;

-- fin_bsm_price_dates(kind, spot, strike, valuation_date, expiry_date, rate, vol, dividend_yield := 0, day_count := 'ACT/365F')
SELECT fin_bsm_price_dates('call', 100.0, 100.0, DATE '2026-01-02', DATE '2026-12-18', 0.05, 0.2) AS price;

-- fin_bsm_prob_itm(spec)
-- fin_bsm_prob_itm(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_prob_itm('call', 100.0, 110.0, 0.5, 0.05, 0.25) AS prob_itm;

-- fin_bsm_prob_touch(spec)
-- fin_bsm_prob_touch(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_prob_touch('call', 100.0, 110.0, 0.5, 0.05, 0.25) AS prob_touch;

-- fin_bsm_rho(spec, unit := 'raw')
-- fin_bsm_rho(kind, spot, strike, ttm, rate, vol, dividend_yield := 0, unit := 'raw')
SELECT fin_bsm_rho('call', 100.0, 100.0, 1.0, 0.05, 0.2, 0.0, 'market') AS rho_per_point;

-- fin_bsm_speed(spec)
-- fin_bsm_speed(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_speed('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS speed;

-- fin_bsm_strike_from_delta(kind, delta, spot, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_strike_from_delta('put', -0.25, 100.0, 0.25, 0.05, 0.2) AS strike;

-- fin_bsm_theta(spec, unit := 'year')
-- fin_bsm_theta(kind, spot, strike, ttm, rate, vol, dividend_yield := 0, unit := 'year')
SELECT fin_bsm_theta('call', 100.0, 100.0, 1.0, 0.05, 0.2, 0.0, 'day') AS theta_per_day;

-- fin_bsm_ultima(spec)
-- fin_bsm_ultima(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_ultima('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS ultima;

-- fin_bsm_vanna(spec)
-- fin_bsm_vanna(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_vanna('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS vanna;

-- fin_bsm_vega(spec, unit := 'raw')
-- fin_bsm_vega(kind, spot, strike, ttm, rate, vol, dividend_yield := 0, unit := 'raw')
SELECT fin_bsm_vega('call', 100.0, 100.0, 1.0, 0.05, 0.2, 0.0, 'market') AS vega_per_point;

-- fin_bsm_vomma(spec)
-- fin_bsm_vomma(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_vomma('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS vomma;

-- fin_bsm_zomma(spec)
-- fin_bsm_zomma(kind, spot, strike, ttm, rate, vol, dividend_yield := 0)
SELECT fin_bsm_zomma('call', 100.0, 100.0, 1.0, 0.05, 0.2) AS zomma;

-- fin_digital_price(spec, payout := 1)
-- fin_digital_price(kind, spot, strike, ttm, rate, vol, dividend_yield := 0, payout := 1)
SELECT fin_digital_price('call', 100.0, 100.0, 1.0, 0.05, 0.2, 0.0, 10.0) AS price;

-- fin_double_barrier_price(kind, barrier_type, spot, strike, lower, upper, ttm, rate, vol, dividend_yield := 0)
SELECT fin_double_barrier_price('call', 'knock-out', 100.0, 100.0, 80.0, 120.0, 1.0, 0.05, 0.25) AS price;

-- fin_forward_price(spot, ttm, rate, dividend_yield := 0)
SELECT fin_forward_price(100.0, 1.0, 0.05, 0.02) AS forward;

-- fin_heston_price(kind, spot, strike, ttm, rate, v0, kappa, theta, sigma, rho, dividend_yield := 0)
SELECT fin_heston_price('call', 100.0, 100.0, 1.0, 0.03, 0.04, 1.5, 0.06, 0.7, -0.6) AS price;

-- fin_implied_forward(strike, call_price, put_price)
-- fin_implied_forward(strike, call_price, put_price, ttm)
SELECT fin_implied_forward(strike, call_price, put_price, 0.5) AS implied
FROM (VALUES (90.0, 12.96, 0.74), (100.0, 5.88, 3.41), (110.0, 1.96, 9.24)) t(strike, call_price, put_price);

-- fin_lookback_fixed_price(kind, spot, strike, extreme, ttm, rate, vol, dividend_yield := 0)
SELECT fin_lookback_fixed_price('call', 100.0, 95.0, 105.0, 1.0, 0.05, 0.3) AS price;

-- fin_lookback_floating_price(kind, spot, extreme, ttm, rate, vol, dividend_yield := 0)
SELECT fin_lookback_floating_price('call', 120.0, 100.0, 0.5, 0.05, 0.3) AS price;

-- fin_max_pain(strike, call_open_interest, put_open_interest)
SELECT fin_max_pain(strike, call_oi, put_oi) AS max_pain
FROM (VALUES (90.0, 100, 800), (100.0, 500, 600), (110.0, 900, 50)) t(strike, call_oi, put_oi);

-- fin_sabr_fit(strike, vol, forward, ttm, beta := 1)
SELECT fin_sabr_fit(strike, vol, 100.0, 1.0, 0.5) AS sabr
FROM (VALUES (80.0, 0.262), (90.0, 0.228), (100.0, 0.203), (110.0, 0.189), (120.0, 0.184)) t(strike, vol);

-- fin_spread_option_price(kind, forward1, forward2, strike, ttm, rate, vol1, vol2, correlation)
SELECT fin_spread_option_price('call', 100.0, 96.0, 4.0, 1.0, 0.05, 0.2, 0.1, 0.5) AS price;

-- fin_svi_fit(k, w)
-- fin_svi_fit(k, w, weight)
SELECT fin_svi_fit(ln(strike / 100.0), vol * vol * 0.5) AS svi
FROM (VALUES (80.0, 0.262), (90.0, 0.228), (95.0, 0.214), (100.0, 0.203), (110.0, 0.189), (120.0, 0.184)) t(strike, vol);

-- fin_variance_swap_strike(strike, call_price, put_price, forward, ttm, rate := 0)
SELECT 100 * sqrt(fin_variance_swap_strike(strike, call_price, put_price, 102.5, 0.5, 0.05)) AS vix_style
FROM (VALUES (90.0, 12.96, 0.74), (100.0, 5.88, 3.41), (110.0, 1.96, 9.24)) t(strike, call_price, put_price);

-- fin_option_market_spec
SELECT fin_option_market_spec('call', 100.0, 100.0, DATE '2026-12-18', DATE '2026-01-02', 0.05, 0.2) AS spec;

-- fin_option_payoff(kind, spot, strike)
SELECT fin_option_payoff('put', 95.0, 100.0) AS payoff;

-- fin_option_spec
SELECT fin_bsm_price(fin_option_spec('call', 100.0, 100.0, 1.0, 0.05, 0.2, dividend_yield := 0.01)) AS price;

-- fin_option_spec_dates
SELECT fin_option_spec_dates('put', 100.0, 95.0, DATE '2026-01-02', DATE '2026-07-02', 0.05, 0.25) AS spec;

-- fin_parse_option_kind(kind)
SELECT fin_parse_option_kind('C') AS kind;

-- fin_put_call_parity(call_price, put_price, spot, strike, ttm, rate, dividend_yield := 0)
SELECT fin_put_call_parity(10.4506, 5.5735, 100.0, 100.0, 1.0, 0.05, 0.0) AS parity_gap;

-- fin_sabr_vol(forward, strike, ttm, alpha, beta, rho, nu, shift := 0)
SELECT fin_sabr_vol(100.0, 110.0, 1.0, 2.0, 0.5, -0.2, 0.4) AS implied_vol;

-- fin_svi_total_variance(log_moneyness, a, b, rho, m, sigma)
SELECT fin_svi_total_variance(0.1, 0.02, 0.1, -0.3, 0.0, 0.2) AS total_variance;

-- fin_svi_vol(log_moneyness, ttm, a, b, rho, m, sigma)
SELECT fin_svi_vol(0.1, 0.5, 0.02, 0.1, -0.3, 0.0, 0.2) AS implied_vol;

-- fin_validate_option_spec
SELECT fin_validate_option_spec(fin_option_spec('call', 100.0, 100.0, 0.0, 0.05, 0.2)) AS check;

-- fin_ad_line(high, low, close, volume)
SELECT fin_ad_line(high, low, close, volume) AS ad_line
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_adosc(high, low, close, volume, fast_period := 3, slow_period := 10)
SELECT fin_adosc(high, low, close, volume, 3, 10 ORDER BY ts) AS adosc
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_adx(high, low, close, period := 14)
SELECT fin_adx(high, low, close, 14 ORDER BY ts) AS adx
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_adxr(high, low, close, period := 14)
SELECT fin_adxr(high, low, close, 14 ORDER BY ts) AS adxr
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_amihud_illiquidity(ret, dollar_volume)
SELECT fin_amihud_illiquidity(ret, dollar_volume) AS illiquidity
FROM (VALUES (0.010, 1.0e6), (-0.020, 2.5e6), (0.005, 0.8e6)) t(ret, dollar_volume);

-- fin_apo(close, fast_period := 12, slow_period := 26, ma_type := 'sma')
SELECT fin_apo(close, 12, 26, 'ema' ORDER BY ts) AS apo
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_aroon(high, low, period := 14)
SELECT fin_aroon(high, low, 14 ORDER BY ts) AS aroon
FROM (SELECT i AS ts, 101 + 3 * sin(i / 4) + i / 10 AS high, 99 + 3 * sin(i / 4) + i / 10 AS low FROM range(60) t(i));

-- fin_aroonosc(high, low, period := 14)
SELECT fin_aroonosc(high, low, 14 ORDER BY ts) AS aroon_oscillator
FROM (SELECT i AS ts, 101 + 3 * sin(i / 4) + i / 10 AS high, 99 + 3 * sin(i / 4) + i / 10 AS low FROM range(60) t(i));

-- fin_atr(high, low, close, period := 14)
SELECT fin_atr(high, low, close, 14 ORDER BY ts) AS atr
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_avg_price(open, high, low, close)
SELECT fin_avg_price(100.0, 102.0, 99.0, 101.0) AS avg_price;

-- fin_bbands(close, period := 20, k := 2, ddof := 0)
SELECT fin_bbands(close, 20, 2.0, 0 ORDER BY ts) AS bands
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_bop(open, high, low, close)
SELECT fin_bop(100.0, 102.0, 99.0, 101.0) AS balance_of_power;

-- fin_cci(high, low, close, period := 20, constant := 0.015)
SELECT fin_cci(high, low, close, 20, 0.015 ORDER BY ts) AS cci
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_cmo(close, period := 14)
SELECT fin_cmo(close, 14 ORDER BY ts) AS cmo
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_dema(close, period := 20)
SELECT fin_dema(close, 20 ORDER BY ts) AS dema
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_donchian(high, low, period := 20)
SELECT fin_donchian(high, low, 20 ORDER BY ts) AS channel
FROM (SELECT i AS ts, 101 + 3 * sin(i / 4) + i / 10 AS high, 99 + 3 * sin(i / 4) + i / 10 AS low FROM range(60) t(i));

-- fin_dx(high, low, close, period := 14)
SELECT fin_dx(high, low, close, 14 ORDER BY ts) AS dx
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_hma(close, period := 20)
SELECT fin_hma(close, 16 ORDER BY ts) AS hma
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_kama(close, period := 10, fast_period := 2, slow_period := 30)
SELECT fin_kama(close, 10, 2, 30 ORDER BY ts) AS kama
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_keltner(high, low, close, period := 20, atr_period := 10, multiplier := 2)
SELECT fin_keltner(high, low, close, 20, 10, 2.0 ORDER BY ts) AS channel
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_kyle_lambda(price_change, signed_volume)
SELECT fin_kyle_lambda(price_change, signed_volume) AS kyle_lambda
FROM (VALUES (0.02, 100.0), (-0.01, -60.0), (0.03, 140.0), (-0.02, -90.0)) t(price_change, signed_volume);

-- fin_linearreg(close, period := 14)
SELECT fin_linearreg(close, 14 ORDER BY ts) AS linearreg
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_linearreg_intercept(close, period := 14)
SELECT fin_linearreg_intercept(close, 14 ORDER BY ts) AS intercept
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_linearreg_slope(close, period := 14)
SELECT fin_linearreg_slope(close, 14 ORDER BY ts) AS slope
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_macd(close, fast_period := 12, slow_period := 26, signal_period := 9)
SELECT fin_macd(close, 12, 26, 9 ORDER BY ts) AS macd
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_median_price(high, low)
SELECT fin_median_price(102.0, 99.0) AS median_price;

-- fin_mfi(high, low, close, volume, period := 14)
SELECT fin_mfi(high, low, close, volume, 14 ORDER BY ts) AS mfi
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_microprice(bid, bid_size, ask, ask_size)
SELECT fin_microprice(99.98, 500.0, 100.02, 300.0) AS microprice;

-- fin_mid(bid, ask)
SELECT fin_mid(99.98, 100.02) AS mid;

-- fin_minus_di(high, low, close, period := 14)
SELECT fin_minus_di(high, low, close, 14 ORDER BY ts) AS minus_di
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_minus_dm(high, low, period := 14)
SELECT fin_minus_dm(high, low, 14 ORDER BY ts) AS minus_dm
FROM (SELECT i AS ts, 101 + 3 * sin(i / 4) + i / 10 AS high, 99 + 3 * sin(i / 4) + i / 10 AS low FROM range(60) t(i));

-- fin_mom(close, period := 10)
SELECT fin_mom(close, 10 ORDER BY ts) AS momentum
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_natr(high, low, close, period := 14)
SELECT fin_natr(high, low, close, 14 ORDER BY ts) AS natr
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_obv(close, volume)
SELECT fin_obv(close, volume ORDER BY ts) AS obv
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low, 1000 + 10 * (i % 9) AS volume FROM range(60) t(i));

-- fin_ohlc
SELECT fin_ohlc(price, ts) AS bar
FROM (VALUES (TIMESTAMP '2026-01-02 09:30:00', 100.0), (TIMESTAMP '2026-01-02 09:30:20', 101.5), (TIMESTAMP '2026-01-02 09:30:40', 99.5), (TIMESTAMP '2026-01-02 09:30:59', 100.5)) t(ts, price);

-- fin_ohlcv
SELECT fin_ohlcv(price, volume, ts) AS bar
FROM (VALUES (TIMESTAMP '2026-01-02 09:30:00', 100.0, 200.0), (TIMESTAMP '2026-01-02 09:30:20', 101.5, 100.0), (TIMESTAMP '2026-01-02 09:30:59', 100.5, 300.0)) t(ts, price, volume);

-- fin_order_imbalance(bid_size, ask_size)
SELECT fin_order_imbalance(500.0, 300.0) AS imbalance;

-- fin_plus_di(high, low, close, period := 14)
SELECT fin_plus_di(high, low, close, 14 ORDER BY ts) AS plus_di
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_plus_dm(high, low, period := 14)
SELECT fin_plus_dm(high, low, 14 ORDER BY ts) AS plus_dm
FROM (SELECT i AS ts, 101 + 3 * sin(i / 4) + i / 10 AS high, 99 + 3 * sin(i / 4) + i / 10 AS low FROM range(60) t(i));

-- fin_ppo(close, fast_period := 12, slow_period := 26, ma_type := 'sma')
SELECT fin_ppo(close, 12, 26, 'sma' ORDER BY ts) AS ppo
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_queue_imbalance(bid_size, ask_size)
SELECT fin_queue_imbalance(500.0, 300.0) AS imbalance;

-- fin_roc(close, period := 10)
SELECT fin_roc(close, 10 ORDER BY ts) AS roc_percent
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_rocp(close, period := 10)
SELECT fin_rocp(close, 10 ORDER BY ts) AS roc_fraction
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_rocr(close, period := 10)
SELECT fin_rocr(close, 10 ORDER BY ts) AS roc_ratio
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_rocr100(close, period := 10)
SELECT fin_rocr100(close, 10 ORDER BY ts) AS roc_ratio_percent
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_roll_spread(price)
SELECT fin_roll_spread(price ORDER BY ts) AS roll_spread
FROM (VALUES (1, 100.00), (2, 100.02), (3, 100.00), (4, 100.03), (5, 100.01), (6, 100.03), (7, 100.00)) t(ts, price);

-- fin_rsi(close, period := 14)
SELECT fin_rsi(close, 14 ORDER BY ts) AS rsi
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_sar(high, low, acceleration := 0.02, maximum := 0.2)
SELECT fin_sar(high, low, 0.02, 0.2 ORDER BY ts) AS sar
FROM (SELECT i AS ts, 101 + 3 * sin(i / 4) + i / 10 AS high, 99 + 3 * sin(i / 4) + i / 10 AS low FROM range(60) t(i));

-- fin_sarext(high, low, start_value := 0, offset_on_reverse := 0, af_init_long := 0.02, af_long := 0.02, af_max_long := 0.2, af_init_short := 0.02, af_short := 0.02, af_max_short := 0.2)
SELECT fin_sarext(high, low, 0, 0, 0.02, 0.02, 0.2, 0.02, 0.02, 0.2 ORDER BY ts) AS sar
FROM (SELECT i AS ts, 101 + 3 * sin(i / 4) + i / 10 AS high, 99 + 3 * sin(i / 4) + i / 10 AS low FROM range(60) t(i));

-- fin_sma(close, period := 20)
SELECT fin_sma(close, 20 ORDER BY ts) AS sma
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_spread(bid, ask)
SELECT fin_spread(99.98, 100.02) AS spread;

-- fin_spread_bps(bid, ask)
SELECT fin_spread_bps(99.98, 100.02) AS spread_bps;

-- fin_stddev(close, period := 20, ddof := 0)
SELECT fin_stddev(close, 20, 0 ORDER BY ts) AS stddev
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_stoch(high, low, close, k_period := 14, d_period := 3, smooth_period := 3)
SELECT fin_stoch(high, low, close, 14, 3, 3 ORDER BY ts) AS stoch
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_stochrsi(close, period := 14, k_period := 3, d_period := 3)
SELECT fin_stochrsi(close, 14, 3, 3 ORDER BY ts) AS stochrsi
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_t3(close, period := 20, vfactor := 0.7)
SELECT fin_t3(close, 5, 0.7 ORDER BY ts) AS t3
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_tema(close, period := 20)
SELECT fin_tema(close, 10 ORDER BY ts) AS tema
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_trade_sign(price, bid, ask, prev_price := NULL, method := 'lee_ready')
SELECT fin_trade_sign(100.03, 99.98, 100.02, 100.01, 'lee_ready') AS sign;

-- fin_trima(close, period := 20)
SELECT fin_trima(close, 20 ORDER BY ts) AS trima
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_trix(close, period := 30)
SELECT fin_trix(close, 10 ORDER BY ts) AS trix
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_true_range(high, low, close)
SELECT fin_true_range(high, low, close ORDER BY ts) AS true_range
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_tsf(close, period := 14)
SELECT fin_tsf(close, 14 ORDER BY ts) AS forecast
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_twap(price, ts)
SELECT fin_twap(price, ts ORDER BY ts) AS twap
FROM (VALUES (TIMESTAMP '2026-01-02 09:30:00', 100.0), (TIMESTAMP '2026-01-02 09:30:40', 101.0), (TIMESTAMP '2026-01-02 09:31:00', 100.5)) t(ts, price);

-- fin_typ_price(high, low, close)
SELECT fin_typ_price(102.0, 99.0, 101.0) AS typical_price;

-- fin_ultosc(high, low, close, short_period := 7, medium_period := 14, long_period := 28)
SELECT fin_ultosc(high, low, close, 7, 14, 28 ORDER BY ts) AS ultosc
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_var_indicator(close, period := 20, ddof := 0)
SELECT fin_var_indicator(close, 20, 0 ORDER BY ts) AS variance
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_volume_profile(price, volume, bins := 10)
SELECT fin_volume_profile(price, volume, 3) AS profile
FROM (VALUES (100.0, 200.0), (100.5, 100.0), (101.0, 300.0), (101.5, 50.0), (102.0, 150.0)) t(price, volume);

-- fin_vpin(signed_volume, volume, buckets := 50, bucket_volume := 0)
SELECT fin_vpin(signed_volume, volume, 5, 100.0 ORDER BY ts) AS vpin
FROM (SELECT i AS ts, 50.0 AS volume, CASE WHEN i % 3 = 0 THEN -30.0 ELSE 20.0 END AS signed_volume FROM range(20) t(i));

-- fin_vwap(price, volume)
SELECT fin_vwap(price, volume) AS vwap
FROM (VALUES (100.0, 200.0), (101.0, 100.0), (100.5, 300.0)) t(price, volume);

-- fin_weighted_close(high, low, close)
SELECT fin_weighted_close(102.0, 99.0, 101.0) AS weighted_close;

-- fin_willr(high, low, close, period := 14)
SELECT fin_willr(high, low, close, 14 ORDER BY ts) AS williams_r
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close, close + 1.5 AS high, close - 0.5 AS low FROM range(60) t(i));

-- fin_wma(close, period := 20)
SELECT fin_wma(close, 20 ORDER BY ts) AS wma
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_black_litterman_returns
SELECT fin_black_litterman_returns([0.6, 0.4], [[0.04, 0.006], [0.006, 0.09]], [[1.0, -1.0]], [0.02], 0.05, NULL, 2.5) AS posterior_returns;

-- fin_brinson(portfolio_weight, benchmark_weight, portfolio_return, benchmark_return)
SELECT fin_brinson(wp, wb, rp, rb) AS attribution
FROM (VALUES ('Tech', 0.5, 0.4, 0.05, 0.04), ('Energy', 0.2, 0.3, -0.01, 0.01), ('Health', 0.3, 0.3, 0.02, 0.02)) t(sector, wp, wb, rp, rb);

-- fin_component_risk
SELECT fin_component_risk([0.7, 0.3], [[0.04, 0.006], [0.006, 0.09]]) AS component_vol;

-- fin_corr_matrix(ts, asset, r)
SELECT fin_corr_matrix(ts, asset, r) AS corr
FROM (VALUES (1, 'AAA', 0.010), (1, 'BBB', 0.004), (2, 'AAA', -0.020), (2, 'BBB', -0.006), (3, 'AAA', 0.015), (3, 'BBB', 0.009), (4, 'AAA', 0.003), (4, 'BBB', -0.002)) t(ts, asset, r);

-- fin_corr_to_cov(corr_matrix, vols)
SELECT fin_corr_to_cov([[1.0, 0.1], [0.1, 1.0]], [0.2, 0.3]) AS cov;

-- fin_cov_matrix(ts, asset, r)
SELECT fin_cov_matrix(ts, asset, r) AS cov
FROM (VALUES (1, 'AAA', 0.010), (1, 'BBB', 0.004), (2, 'AAA', -0.020), (2, 'BBB', -0.006), (3, 'AAA', 0.015), (3, 'BBB', 0.009), (4, 'AAA', 0.003), (4, 'BBB', -0.002)) t(ts, asset, r);

-- fin_cov_to_corr(cov_matrix)
SELECT fin_cov_to_corr([[0.04, 0.006], [0.006, 0.09]]) AS corr;

-- fin_curve_discount_factor(maturities, zero_rates, t)
SELECT fin_curve_discount_factor([0.5, 1.0, 2.0], [0.04, 0.045, 0.05], 1.5) AS discount_factor;

-- fin_discount_factor(rate, t, compounding := 'continuous', frequency := 1)
SELECT fin_discount_factor(0.05, 2.0, 'semiannual', 2) AS discount_factor;

-- fin_diversification_ratio(weights, cov_matrix)
SELECT fin_diversification_ratio([0.6, 0.4], [[0.04, 0.006], [0.006, 0.09]]) AS ratio;

-- fin_effective_positions(weights)
SELECT fin_effective_positions([0.5, 0.3, 0.2]) AS positions;

-- fin_equal_weights(n)
SELECT fin_equal_weights(4) AS weights;

-- fin_ex_ante_beta
SELECT fin_ex_ante_beta([0.7, 0.3], [0.5, 0.5], [[0.04, 0.006], [0.006, 0.09]]) AS beta;

-- fin_ex_ante_tracking_error
SELECT fin_ex_ante_tracking_error([0.7, 0.3], [0.5, 0.5], [[0.04, 0.006], [0.006, 0.09]]) AS tracking_error;

-- fin_factor_alpha
SELECT fin_factor_alpha(r, factor_r, 0.02, 252) AS alpha
FROM (VALUES (0.010, 0.008), (-0.020, -0.015), (0.015, 0.010), (0.004, 0.002)) t(r, factor_r);

-- fin_factor_ic
SELECT fin_factor_ic(factor, forward_return, 'spearman') AS ic
FROM (VALUES (1.0, 0.01), (2.0, 0.00), (3.0, 0.02), (4.0, 0.03), (5.0, 0.025)) t(factor, forward_return);

-- fin_factor_turnover
SELECT fin_factor_turnover(ts, asset, factor, 1) AS turnover
FROM (VALUES (1, 'A', 1.0), (1, 'B', 2.0), (1, 'C', 3.0), (2, 'A', 1.0), (2, 'B', 3.0), (2, 'C', 2.0), (3, 'A', 2.0), (3, 'B', 3.0), (3, 'C', 1.0)) t(ts, asset, factor);

-- fin_implied_returns
SELECT fin_implied_returns([0.6, 0.4], [[0.04, 0.006], [0.006, 0.09]]) AS implied;

-- fin_inverse_vol_weights(vols)
SELECT fin_inverse_vol_weights([0.10, 0.20, 0.40]) AS weights;

-- fin_kelly_weights(mu, cov_matrix, risk_free := 0.0, fraction := 1.0)
SELECT fin_kelly_weights([0.08, 0.10], [[0.04, 0.006], [0.006, 0.09]], 0.02, 0.5) AS half_kelly;

-- fin_marginal_risk
SELECT fin_marginal_risk([0.7, 0.3], [[0.04, 0.006], [0.006, 0.09]]) AS cov_times_weights;

-- fin_matrix_cholesky(matrix)
SELECT fin_matrix_cholesky([[4.0, 2.0], [2.0, 3.0]]) AS lower;

-- fin_matrix_is_psd(matrix, tolerance := 1e-10)
SELECT fin_matrix_is_psd([[1.0, 0.9], [0.9, 1.0]]) AS psd, fin_matrix_is_psd([[1.0, 2.0], [2.0, 1.0]]) AS not_psd;

-- fin_matrix_mul(a, b)
SELECT fin_matrix_mul([[1.0, 2.0], [3.0, 4.0]], [[5.0], [6.0]]) AS product;

-- fin_matrix_shape(matrix)
SELECT fin_matrix_shape([[1.0, 2.0, 3.0], [4.0, 5.0, 6.0]]) AS shape;

-- fin_matrix_transpose(matrix)
SELECT fin_matrix_transpose([[1.0, 2.0, 3.0], [4.0, 5.0, 6.0]]) AS transposed;

-- fin_matrix_vecmul(matrix, vector)
SELECT fin_matrix_vecmul([[1.0, 2.0], [3.0, 4.0]], [1.0, 0.5]) AS product;

-- fin_max_sharpe_weights
SELECT fin_max_sharpe_weights([0.08, 0.12], [[0.04, 0.006], [0.006, 0.09]], 0.02, true) AS weights;

-- fin_min_variance_weights
SELECT fin_min_variance_weights([[0.04, 0.006], [0.006, 0.09]], true) AS weights;

-- fin_newey_west_tstat
SELECT fin_newey_west_tstat(y, x, ts, 1) AS hac_tstat
FROM (VALUES (1, 0.9, 1.0), (2, 2.3, 2.0), (3, 2.8, 3.0), (4, 4.4, 4.0), (5, 4.9, 5.0), (6, 6.2, 6.0)) t(ts, y, x);

-- fin_ols(y, x)
SELECT fin_ols(y, [x1, x2]) AS fit
FROM (VALUES (3.1, 1.0, 0.0), (4.9, 2.0, 0.5), (7.2, 3.0, 0.8), (8.8, 4.0, 1.5), (11.1, 5.0, 1.9)) t(y, x1, x2);

-- fin_ols_no_intercept(y, x)
SELECT fin_ols_no_intercept(y, [x]) AS fit
FROM (VALUES (2.1, 1.0), (3.9, 2.0), (6.2, 3.0)) t(y, x);

-- fin_portfolio_expected_return(weights, expected_returns)
SELECT fin_portfolio_expected_return([0.6, 0.4], [0.08, 0.12]) AS expected_return;

-- fin_portfolio_return(weights, returns)
SELECT fin_portfolio_return([0.6, 0.4], [0.010, -0.005]) AS portfolio_return;

-- fin_portfolio_sharpe(weights, mu, cov_matrix, risk_free := 0)
SELECT fin_portfolio_sharpe([0.6, 0.4], [0.08, 0.12], [[0.04, 0.006], [0.006, 0.09]], 0.02) AS sharpe;

-- fin_portfolio_spec
SELECT fin_portfolio_spec(['AAA', 'BBB'], [0.6, 0.4], 'usd') AS spec;

-- fin_portfolio_variance(weights, cov_matrix)
SELECT fin_portfolio_variance([0.6, 0.4], [[0.04, 0.006], [0.006, 0.09]]) AS variance;

-- fin_portfolio_vector
SELECT fin_portfolio_vector([0.6, 0.4], ['AAA', 'BBB']) AS portfolio;

-- fin_portfolio_vol(weights, cov_matrix)
SELECT fin_portfolio_vol([0.6, 0.4], [[0.04, 0.006], [0.006, 0.09]]) AS volatility;

-- fin_profit_factor
SELECT fin_profit_factor(r) AS profit_factor
FROM (VALUES (0.02), (-0.01), (0.03), (-0.015)) t(r);

-- fin_recovery_factor
SELECT fin_recovery_factor(r, ts) AS recovery_factor
FROM (VALUES (1, 0.05), (2, -0.10), (3, 0.02), (4, -0.03), (5, 0.08)) t(ts, r);

-- fin_risk_contribution
SELECT fin_risk_contribution([0.7, 0.3], [[0.04, 0.006], [0.006, 0.09]]) AS risk_shares;

-- fin_risk_parity_weights
SELECT fin_risk_parity_weights([[0.04, 0.006], [0.006, 0.09]]) AS weights;

-- fin_shrink_cov(cov_matrix, intensity := 0.1, target := 'diagonal')
SELECT fin_shrink_cov([[0.04, 0.02], [0.02, 0.09]], 0.2) AS shrunk;

-- fin_turnover(old_weights, new_weights)
SELECT fin_turnover([0.5, 0.3, 0.2], [0.4, 0.4, 0.2]) AS turnover;

-- fin_vector_add(a, b)
SELECT fin_vector_add([1.0, 2.0], [3.0, 4.0]) AS total;

-- fin_vector_mean(x)
SELECT fin_vector_mean([1.0, 2.0, 6.0]) AS mean;

-- fin_vector_normalize_sum(x)
SELECT fin_vector_normalize_sum([2.0, 1.0, 1.0]) AS weights;

-- fin_vector_scale(x, factor)
SELECT fin_vector_scale([1.0, 2.0], 0.5) AS scaled;

-- fin_vector_sub(a, b)
SELECT fin_vector_sub([3.0, 4.0], [1.0, 2.0]) AS difference;

-- fin_vector_sum(x)
SELECT fin_vector_sum([1.0, 2.0, 3.0]) AS total;

-- fin_bar_spec
SELECT fin_bar_spec('volume', 1000.0) AS spec;

-- fin_business_days_between(start_date, end_date, calendar := 'weekday')
SELECT fin_business_days_between(DATE '2026-12-21', DATE '2026-12-28', 'NYSE') AS business_days;

-- fin_calendar_spec
SELECT fin_calendar_spec('NYSE', 'America/New_York', TIME '09:30:00', TIME '16:00:00') AS spec;

-- fin_is_business_day(date, calendar := 'weekday')
SELECT fin_is_business_day(DATE '2026-12-25', 'NYSE') AS is_business_day;

-- fin_is_finite(x)
SELECT fin_is_finite('inf'::DOUBLE) AS finite;

-- fin_is_price(x, allow_zero := true)
SELECT fin_is_price(0.0) AS zero_ok, fin_is_price(0.0, false) AS strictly_positive;

-- fin_is_rate(x, allow_negative := true)
SELECT fin_is_rate(-0.005) AS negative_ok, fin_is_rate(-0.005, false) AS non_negative;

-- fin_is_regular_session(ts, calendar, timezone := 'exchange')
SELECT fin_is_regular_session(TIMESTAMP '2026-11-27 14:00:00', 'NYSE') AS in_session;

-- fin_is_vol(x)
SELECT fin_is_vol(0.2) AS valid_vol;

-- fin_next_business_day(date, days:BIGINT, /)
-- fin_next_business_day(date, calendar := 'weekday', days := 1)
SELECT fin_next_business_day(DATE '2026-12-24', 'NYSE', 1) AS next_day;

-- fin_normalize_currency(code)
SELECT fin_normalize_currency(' usd ') AS currency;

-- fin_optimizer_spec
SELECT fin_optimizer_spec('min_variance', max_weight := 0.6) AS spec;

-- fin_parse_compounding(compounding)
SELECT fin_parse_compounding('Semi-Annually') AS compounding;

-- fin_parse_day_count(day_count)
SELECT fin_parse_day_count('actual/365 fixed') AS day_count;

-- fin_parse_exercise_style(exercise)
SELECT fin_parse_exercise_style('American') AS exercise;

-- fin_prev_business_day(date, days:BIGINT, /)
-- fin_prev_business_day(date, calendar := 'weekday', days := 1)
SELECT fin_prev_business_day(DATE '2026-01-05', 'NYSE', 2) AS previous_day;

-- fin_rate_spec
SELECT fin_rate_spec(0.05, 'semiannual', 2, 'ACT/360') AS spec;

-- fin_risk_spec
SELECT fin_risk_spec(252, 0.02, 0.99) AS spec;

-- fin_session_date(ts, calendar, timezone := 'exchange')
SELECT fin_session_date(TIMESTAMP '2026-05-06 23:30:00', 'NYSE', 'UTC') AS session_date;

-- fin_ts_grid_spec
SELECT fin_ts_grid_spec(TIMESTAMP '2026-01-02 09:30:00', TIMESTAMP '2026-01-02 16:00:00', INTERVAL '5 minutes') AS spec;

-- fin_typeof
SELECT fin_typeof(1.5) AS type_name;

-- fin_validate_ohlc(open, high, low, close)
SELECT fin_validate_ohlc(100.0, 101.0, 99.0, 100.5) AS valid_bar, fin_validate_ohlc(100.0, 99.0, 101.0, 100.5) AS invalid_bar;

-- fin_validate_rate_spec
SELECT fin_validate_rate_spec(fin_rate_spec(0.05)) AS check;

-- fin_var_spec
SELECT fin_var_spec(0.99, 'parametric') AS spec;

-- fin_bootstrap_curve(table_name, type_col, maturity_col, rate_col, compounding := 'continuous')
WITH quotes AS (SELECT * FROM (VALUES ('deposit', 0.25, 0.040, NULL), ('fra', 0.75, 0.042, 0.25), ('swap', 2.0, 0.045, NULL)) t(kind, maturity, rate, start_time))
SELECT * FROM fin_bootstrap_curve('quotes', 'kind', 'maturity', 'rate', 'continuous', start_col := 'start_time', fixed_frequency := 2);

-- fin_backtest(table_name, date_col, asset_col, weight_col, return_col, cost_bps := 0, lag := 1)
WITH signals AS (SELECT * FROM (VALUES (1, 'AAA', 0.5, 0.01), (1, 'BBB', -0.5, 0.00), (2, 'AAA', 0.5, 0.02), (2, 'BBB', -0.5, -0.01), (3, 'AAA', 0.0, -0.01), (3, 'BBB', 0.0, 0.01)) t(d, asset, w, r))
SELECT * FROM fin_backtest('signals', 'd', 'asset', 'w', 'r', cost_bps := 5);

-- fin_calendar(calendar, start_date := NULL, end_date := NULL)
SELECT * FROM fin_calendar('NYSE', DATE '2026-12-23', DATE '2026-12-28');

-- fin_changes_to_grid(table_name, ts_col, value_col, start_ts, end_ts, step, method := 'last', staleness := NULL)
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_changes_to_grid('ticks', 'ts', 'price', TIMESTAMP '2026-01-02 09:30:00', TIMESTAMP '2026-01-02 09:34:00', INTERVAL '1 minute');

-- fin_curve_bootstrap(table_name, type_col, maturity_col, rate_col, compounding := 'continuous')
WITH quotes AS (SELECT * FROM (VALUES ('deposit', 0.5, 0.040), ('swap', 1.0, 0.042), ('swap', 2.0, 0.045)) t(kind, maturity, rate))
SELECT * FROM fin_curve_bootstrap('quotes', 'kind', 'maturity', 'rate', fixed_frequency := 2);

-- fin_delta_to_grid(table_name, ts_col, value_col, start_ts, end_ts, step, method := 'last', staleness := NULL)
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_delta_to_grid('ticks', 'ts', 'price', TIMESTAMP '2026-01-02 09:30:00', TIMESTAMP '2026-01-02 09:34:00', INTERVAL '1 minute');

-- fin_dollar_bars(table_name, ts_col, price_col, volume_col, threshold)
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_dollar_bars('ticks', 'ts', 'price', 'volume', 40000.0);

-- fin_efficient_frontier(mu, cov_matrix, points := 25, allow_short := false)
SELECT * FROM fin_efficient_frontier([0.08, 0.12], [[0.04, 0.006], [0.006, 0.09]], 5, false);

-- fin_factor_report(table_name, date_col, asset_col, factor_col, return_col, buckets := 5)
WITH panel AS (SELECT d, asset, (asset * 7 + d * 3) % 10 AS factor, ((asset * 7 + d * 3) % 10) * 0.002 + ((asset + d) % 3) * 0.001 AS fwd FROM range(1, 5) a(asset), range(1, 4) b(d))
SELECT * FROM fin_factor_report('panel', 'd', 'asset', 'factor', 'fwd', 2);

-- fin_fama_macbeth(table_name, date_col, asset_col, y_col, x_cols, lags := NULL)
WITH panel AS (SELECT d, asset, (asset * 7 + d * 3) % 10 AS factor, ((asset * 7 + d * 3) % 10) * 0.002 + ((asset + d) % 3) * 0.001 AS fwd FROM range(1, 6) a(asset), range(1, 5) b(d))
SELECT * FROM fin_fama_macbeth('panel', 'd', 'asset', 'fwd', ['factor']);

-- fin_garch_fit(table_name, return_col, order_col, p := 1, q := 1, distribution := 'normal')
WITH returns AS (SELECT i AS t, 0.01 * sin(i * 1.7) * (1 + (i % 7) / 3) AS r FROM range(200) t(i))
SELECT * FROM fin_garch_fit('returns', 'r', 't', 1, 1, 'normal');

-- fin_help(query := NULL)
SELECT name, signature, example FROM fin_help('value at risk') LIMIT 3;

-- fin_hrp_weights(cov_matrix, labels := NULL, linkage := 'single')
SELECT * FROM fin_hrp_weights([[0.04, 0.006, 0.01], [0.006, 0.09, 0.02], [0.01, 0.02, 0.0625]], ['AAA', 'BBB', 'CCC'], 'single');

-- fin_imbalance_bars(table_name, ts_col, price_col, volume_col, threshold, method := 'signed')
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_imbalance_bars('ticks', 'ts', 'price', 'volume', 300.0, 'tick_rule');

-- fin_last_to_grid(table_name, ts_col, value_col, start_ts, end_ts, step, method := 'last', staleness := NULL)
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_last_to_grid('ticks', 'ts', 'price', TIMESTAMP '2026-01-02 09:30:00', TIMESTAMP '2026-01-02 09:34:00', INTERVAL '1 minute');

-- fin_normalize_ohlcv(table_name, ts_col, open_col, high_col, low_col, close_col, volume_col, asset_col := NULL)
WITH bars AS (SELECT * FROM (VALUES (TIMESTAMP '2026-01-02 09:30:00', 'AAA', 100, 101, 99, 100.5, 1200)) t(bar_time, symbol, o, h, l, c, v))
SELECT * FROM fin_normalize_ohlcv('bars', 'bar_time', 'o', 'h', 'l', 'c', 'v', 'symbol');

-- fin_normalize_option_chain(table_name, kind_col, underlying_price_col, strike_col, expiry_col, valuation_date_col, rate_col, vol_col, dividend_yield_col := NULL)
WITH quotes AS (SELECT * FROM (VALUES ('C', 100.0, 105.0, DATE '2026-12-18', DATE '2026-06-18', 0.05, 0.22, 0.01)) t(cp, underlying_px, strike_px, expiry_dt, valuation_dt, zero_rate, iv, q))
SELECT * FROM fin_normalize_option_chain('quotes', 'cp', 'underlying_px', 'strike_px', 'expiry_dt', 'valuation_dt', 'zero_rate', 'iv', 'q');

-- fin_normalize_returns(table_name, date_col, asset_col, return_col)
WITH returns AS (SELECT * FROM (VALUES (DATE '2026-01-02', 'AAA', 0.010), (DATE '2026-01-05', 'AAA', -0.004)) t(d, symbol, ret))
SELECT * FROM fin_normalize_returns('returns', 'd', 'symbol', 'ret');

-- fin_option_chain(table_name, kind_col, spot_col, strike_col, ttm_col, rate_col, vol_col, dividend_yield_col := NULL)
WITH chain AS (SELECT * FROM (VALUES ('call', 100.0, 95.0, 0.5, 0.05, 0.2), ('put', 100.0, 105.0, 0.5, 0.05, 0.25)) t(kind, spot, strike, ttm, rate, vol))
SELECT * FROM fin_option_chain('chain', 'kind', 'spot', 'strike', 'ttm', 'rate', 'vol');

-- fin_portfolio_optimize(mu, cov_matrix, objective := 'min_variance', risk_free := 0, long_only := true, min_weight := NULL, max_weight := NULL, target_return := NULL, target_vol := NULL, risk_aversion := 1)
-- fin_portfolio_optimize(mu, cov_matrix, spec)
SELECT * FROM fin_portfolio_optimize([0.08, 0.12, 0.10], [[0.04, 0.006, 0.01], [0.006, 0.09, 0.02], [0.01, 0.02, 0.0625]], 'max_sharpe', 0.02, true, 0.0, 0.6);

-- fin_portfolio_optimize_table(table_name, asset_col, date_col, return_col, objective := 'min_variance', risk_free := 0, long_only := true, min_weight := NULL, max_weight := NULL, target_return := NULL, target_vol := NULL, risk_aversion := 1)
-- fin_portfolio_optimize_table(table_name, asset_col, date_col, return_col, spec)
WITH returns AS (SELECT d, asset, 0.001 * asset + 0.01 * sin(d * asset) AS r FROM range(1, 4) a(asset), range(20) b(d))
SELECT * FROM fin_portfolio_optimize_table('returns', 'asset', 'd', 'r', 'min_variance');

-- fin_portfolio_return_table(table_name, asset_col, weight_col, return_col, date_col := NULL)
WITH holdings AS (SELECT * FROM (VALUES (DATE '2026-01-02', 'AAA', 0.6, 0.010), (DATE '2026-01-02', 'BBB', 0.4, -0.005), (DATE '2026-01-05', 'AAA', 0.6, 0.002), (DATE '2026-01-05', 'BBB', 0.4, 0.004)) t(d, asset, weight, ret))
SELECT * FROM fin_portfolio_return_table('holdings', 'asset', 'weight', 'ret', 'd');

-- fin_portfolio_risk_table(weights_table, asset_col, weight_col, returns_table, date_col, return_col, annualization := 252)
WITH weights AS (SELECT * FROM (VALUES ('AAA', 0.6), ('BBB', 0.4)) t(asset, weight)), returns AS (SELECT * FROM (VALUES (1, 'AAA', 0.010), (1, 'BBB', 0.004), (2, 'AAA', -0.020), (2, 'BBB', 0.002), (3, 'AAA', 0.015), (3, 'BBB', -0.006)) t(d, asset, r))
SELECT * FROM fin_portfolio_risk_table('weights', 'asset', 'weight', 'returns', 'd', 'r');

-- fin_portfolio_variance_table(weights_table, asset_col, weight_col, covariance_table, asset_i_col, asset_j_col, covariance_col)
WITH weights AS (SELECT * FROM (VALUES ('AAA', 0.6), ('BBB', 0.4)) t(asset, weight)), cov AS (SELECT * FROM (VALUES ('AAA', 'AAA', 0.04), ('AAA', 'BBB', 0.006), ('BBB', 'BBB', 0.09)) t(asset_i, asset_j, covariance))
SELECT * FROM fin_portfolio_variance_table('weights', 'asset', 'weight', 'cov', 'asset_i', 'asset_j', 'covariance');

-- fin_predict_linear_to_grid(table_name, ts_col, value_col, start_ts, end_ts, step, lookback, horizon := '0 seconds')
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_predict_linear_to_grid('ticks', 'ts', 'price', TIMESTAMP '2026-01-02 09:30:00', TIMESTAMP '2026-01-02 09:34:00', INTERVAL '1 minute', INTERVAL '2 minutes', INTERVAL '1 minute');

-- fin_rate_to_grid(table_name, ts_col, value_col, start_ts, end_ts, step, method := 'last', staleness := NULL)
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_rate_to_grid('ticks', 'ts', 'price', TIMESTAMP '2026-01-02 09:30:00', TIMESTAMP '2026-01-02 09:34:00', INTERVAL '1 minute');

-- fin_rebalance_trades(current_table, target_table, price_table, portfolio_value := 1)
WITH current_w AS (SELECT * FROM (VALUES ('AAA', 0.7), ('BBB', 0.3)) t(asset, weight)), target_w AS (SELECT * FROM (VALUES ('AAA', 0.5), ('BBB', 0.5)) t(asset, weight)), prices AS (SELECT * FROM (VALUES ('AAA', 50.0), ('BBB', 20.0)) t(asset, price))
SELECT * FROM fin_rebalance_trades('current_w', 'target_w', 'prices', 100000.0);

-- fin_resample_grid(table_name, ts_col, value_col, start_ts, end_ts, step, method := 'last', staleness := NULL)
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_resample_grid('ticks', 'ts', 'price', TIMESTAMP '2026-01-02 09:30:00', TIMESTAMP '2026-01-02 09:34:00', INTERVAL '1 minute', 'last', INTERVAL '30 seconds');

-- fin_resets_to_grid(table_name, ts_col, value_col, start_ts, end_ts, step, method := 'last', staleness := NULL)
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_resets_to_grid('ticks', 'ts', 'price', TIMESTAMP '2026-01-02 09:30:00', TIMESTAMP '2026-01-02 09:34:00', INTERVAL '1 minute');

-- fin_schema_template(kind)
SELECT * FROM fin_schema_template('ohlcv');

-- fin_tick_bars(table_name, ts_col, price_col, threshold := 100)
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_tick_bars('ticks', 'ts', 'price', 4, volume_col := 'volume');

-- fin_validate_schema(table_name, kind)
WITH returns AS (SELECT DATE '2026-01-02' AS date, 'AAA' AS asset_id, 0.01 AS return_decimal)
SELECT * FROM fin_validate_schema('returns', 'returns');

-- fin_volume_bars(table_name, ts_col, price_col, volume_col, threshold)
WITH ticks AS (SELECT TIMESTAMP '2026-01-02 09:30:00' + i * INTERVAL '20 seconds' AS ts, 100 + (i % 5) * 0.1 AS price, 100.0 + 50 * (i % 3) AS volume FROM range(12) t(i))
SELECT * FROM fin_volume_bars('ticks', 'ts', 'price', 'volume', 500.0);

-- fin_adf
SELECT fin_adf(x, ts, 1, 'c') AS adf
FROM (SELECT i AS ts, sin(i * 1.7) + 0.3 * cos(i * 0.9) AS x FROM range(40) t(i));

-- fin_adjust_pvalues(pvalues, method := 'bh')
SELECT fin_adjust_pvalues([0.01, 0.04, 0.03, 0.005]) AS adjusted;

-- fin_arch_lm
SELECT fin_arch_lm(r, ts, 5) AS arch
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_autocorr
SELECT fin_autocorr(x, ts, 1) AS lag1_autocorr
FROM (SELECT i AS ts, sin(i / 3) AS x FROM range(30) t(i));

-- fin_bipower_variation(log_r, annualization := 252)
SELECT fin_bipower_variation(log_r, 252 ORDER BY ts) AS bipower_variation
FROM (VALUES (1, 0.001), (2, -0.002), (3, 0.0015), (4, -0.0005)) t(ts, log_r);

-- fin_cagr
SELECT fin_cagr(r, 12) AS cagr
FROM (VALUES (0.01), (0.02), (-0.01), (0.015)) t(r);

-- fin_changes
SELECT fin_changes(x, ts) AS changes
FROM (VALUES (1, 1.0), (2, 1.0), (3, 2.0), (4, 2.0), (5, 1.0)) t(ts, x);

-- fin_cointegration
SELECT fin_cointegration(y, x, ts) AS pair
FROM (SELECT i AS ts, 50 + i * 0.1 + sin(i * i * 0.7) AS x, 20 + 1.5 * (50 + i * 0.1 + sin(i * i * 0.7)) + sin(i * i * 1.3) AS y FROM range(120) t(i));

-- fin_crosscorr
SELECT fin_crosscorr(x, y, ts, 1) AS lagged_corr
FROM (SELECT i AS ts, sin(i / 3) AS x, sin((i - 1) / 3) AS y FROM range(30) t(i));

-- fin_delta
SELECT fin_delta(x, ts) AS delta
FROM (VALUES (1, 10.0), (2, 12.0), (3, 11.5)) t(ts, x);

-- fin_dot(a, b)
SELECT fin_dot([1.0, 2.0, 3.0], [4.0, 5.0, 6.0]) AS dot;

-- fin_durbin_watson
SELECT fin_durbin_watson(r, ts) AS dw
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_dv01(coupon_rate, ytm, maturity, frequency := 2, face := 100)
SELECT fin_dv01(0.05, 0.04, 5.0, 2, 100.0) AS dv01;

-- fin_ema(close, period := 20)
SELECT fin_ema(close, 10 ORDER BY ts) AS ema
FROM (SELECT i AS ts, 100 + 3 * sin(i / 4) + i / 10 AS close FROM range(60) t(i));

-- fin_ema_halflife(x, ts, halflife)
SELECT fin_ema_halflife(x, ts, INTERVAL '1 day') AS ema
FROM (VALUES (TIMESTAMP '2026-01-01', 10.0), (TIMESTAMP '2026-01-02', 12.0), (TIMESTAMP '2026-01-03', 11.0)) t(ts, x);

-- fin_ewma_vol(r, lambda := 0.94, annualization := 252)
SELECT fin_ewma_vol(r, 0.94, 252.0 ORDER BY ts) AS ewma_vol
FROM (VALUES (1, 0.01), (2, -0.02), (3, 0.015), (4, -0.005)) t(ts, r);

-- fin_exp_decay_avg(x, ts, halflife)
SELECT fin_exp_decay_avg(x, ts, 2.0) AS decayed_mean
FROM (VALUES (1.0, 10.0), (2.0, 12.0), (3.0, 11.0)) t(ts, x);

-- fin_exp_decay_count(ts, halflife)
SELECT fin_exp_decay_count(ts, INTERVAL '1 hour') AS decayed_count
FROM (VALUES (TIMESTAMP '2026-01-02 09:00:00'), (TIMESTAMP '2026-01-02 10:00:00'), (TIMESTAMP '2026-01-02 11:00:00')) t(ts);

-- fin_exp_decay_max(x, ts, halflife)
SELECT fin_exp_decay_max(x, ts, 1.0) AS decayed_max
FROM (VALUES (1.0, 20.0), (2.0, 12.0), (3.0, 11.0)) t(ts, x);

-- fin_exp_decay_sum(x, ts, halflife)
SELECT fin_exp_decay_sum(x, ts, 2.0) AS decayed_sum
FROM (VALUES (1.0, 10.0), (2.0, 12.0), (3.0, 11.0)) t(ts, x);

-- fin_expected_shortfall
SELECT fin_expected_shortfall(r, 0.8, 'historical') AS expected_shortfall
FROM (VALUES (0.01), (-0.04), (0.02), (-0.01), (0.03), (-0.02), (0.005), (0.015), (-0.03), (0.01)) t(r);

-- fin_first_non_null
SELECT fin_first_non_null(x, ts) AS first_value
FROM (VALUES (1, NULL), (2, 12.0), (3, 11.0)) t(ts, x);

-- fin_garman_klass_vol
SELECT fin_garman_klass_vol(open, high, low, close, 252) AS vol
FROM (VALUES (100.0, 102.0, 99.0, 101.0), (101.0, 103.0, 100.5, 102.5), (102.5, 103.0, 100.0, 100.5)) t(open, high, low, close);

-- fin_half_life_mean_reversion
SELECT fin_half_life_mean_reversion(x, ts) AS half_life
FROM (VALUES (1, 1.0), (2, 0.6), (3, 0.5), (4, 0.2), (5, 0.25), (6, 0.05), (7, 0.1), (8, -0.05)) t(ts, x);

-- fin_hurst
SELECT fin_hurst(x, ts) AS hurst
FROM (SELECT i AS ts, sin(i * 1.3) + 0.5 * sin(i * 0.37) AS x FROM range(64) t(i));

-- fin_kpss
SELECT fin_kpss(r, ts) AS kpss
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_last_non_null
SELECT fin_last_non_null(x, ts) AS last_value
FROM (VALUES (1, 10.0), (2, 12.0), (3, NULL)) t(ts, x);

-- fin_linear_trend
SELECT fin_linear_trend(y, x) AS trend
FROM (VALUES (1.0, 1.0), (2.1, 2.0), (2.9, 3.0), (4.2, 4.0)) t(y, x);

-- fin_ljung_box
SELECT fin_ljung_box(x, ts, 5) AS ljung_box
FROM (SELECT i AS ts, sin(i / 3) AS x FROM range(40) t(i));

-- fin_log_nav
SELECT fin_log_nav(r, 100.0) AS log_nav
FROM (VALUES (0.01), (0.02), (-0.01)) t(r);

-- fin_nav
SELECT fin_nav(r, 100.0) AS nav
FROM (VALUES (0.01), (0.02), (-0.01)) t(r);

-- fin_nearest_psd(matrix, method := 'clip')
SELECT fin_nearest_psd([[1.0, 0.9, 0.2], [0.9, 1.0, 0.9], [0.2, 0.9, 1.0]], 'higham') AS nearest_correlation;

-- fin_parametric_var
SELECT fin_parametric_var(0.0005, 0.02, 0.99, 10.0, 't', 5.0) AS var_10d;

-- fin_parkinson_vol
SELECT fin_parkinson_vol(high, low, 252) AS vol
FROM (VALUES (102.0, 99.0), (103.0, 100.5), (103.0, 100.0)) t(high, low);

-- fin_pct_change
SELECT fin_pct_change(x, ts) AS pct_change
FROM (VALUES (1, 100.0), (2, 104.0), (3, 110.0)) t(ts, x);

-- fin_quantile_spread(factor, forward_return, buckets := 5)
SELECT fin_quantile_spread(factor, forward_return, 2) AS top_minus_bottom
FROM (VALUES (1.0, 0.00), (2.0, 0.01), (3.0, 0.02), (4.0, 0.03)) t(factor, forward_return);

-- fin_rank_ic
SELECT fin_rank_ic(factor, forward_return) AS rank_ic
FROM (VALUES (1.0, 0.01), (2.0, 0.00), (3.0, 0.02), (4.0, 0.03), (5.0, 0.025)) t(factor, forward_return);

-- fin_rate
SELECT fin_rate(x, ts, 'minute') AS per_minute
FROM (VALUES (TIMESTAMP '2026-01-02 09:30:00', 100.0), (TIMESTAMP '2026-01-02 09:35:00', 160.0)) t(ts, x);

-- fin_resets
SELECT fin_resets(x, ts) AS resets
FROM (VALUES (1, 5.0), (2, 9.0), (3, 2.0), (4, 4.0), (5, 1.0)) t(ts, x);

-- fin_rogers_satchell_vol
SELECT fin_rogers_satchell_vol(open, high, low, close, 252) AS vol
FROM (VALUES (100.0, 102.0, 99.0, 101.0), (101.0, 103.0, 100.5, 102.5), (102.5, 103.0, 100.0, 100.5)) t(open, high, low, close);

-- fin_var(r, confidence := 0.95, method := 'historical', loss_positive := true)
SELECT fin_var(r, 0.9, 'historical', true) AS var
FROM (VALUES (0.01), (-0.04), (0.02), (-0.01), (0.03), (-0.02), (0.005), (0.015), (-0.03), (0.01)) t(r);

-- fin_variance_ratio
SELECT fin_variance_ratio(r, ts, 5) AS vr
FROM (SELECT i AS ts, 0.0005 + 0.01 * sin(i * i * 0.7) AS r, 0.0003 + 0.008 * sin(i * i * 0.7 + 0.5) AS b FROM range(120) t(i));

-- fin_version()
SELECT fin_version() AS version;

-- fin_vol_of_vol
SELECT fin_vol_of_vol(vol, 252) AS vol_of_vol
FROM (VALUES (0.20), (0.22), (0.19), (0.25)) t(vol);

-- fin_yang_zhang_vol(open, high, low, close, annualization := 252)
SELECT fin_yang_zhang_vol(open, high, low, close, 252 ORDER BY ts) AS vol
FROM (VALUES (1, 100.0, 102.0, 99.0, 101.0), (2, 101.0, 103.0, 100.5, 102.5), (3, 102.5, 103.0, 100.0, 100.5), (4, 100.0, 101.5, 99.0, 101.0)) t(ts, open, high, low, close);
