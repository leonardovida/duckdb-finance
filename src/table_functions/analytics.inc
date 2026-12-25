static unique_ptr<TableRef> PortfolioOptimizeTableBindReplace(ClientContext &context, TableFunctionBindInput &input) {
	const string function_name = "fin_portfolio_optimize_table";
	auto table = SqlSourceArg(input, 0, function_name);
	auto asset = SqlColumnArg(input, 1, function_name, "asset_col");
	auto date = SqlColumnArg(input, 2, function_name, "date_col");
	auto ret = SqlColumnArg(input, 3, function_name, "return_col");
	// Validate constant optimizer parameters at bind time (the solve itself runs on the data).
	ValidatePortfolioQPConfig(ReadPortfolioQPConfig(input.inputs, 4, function_name), function_name);
	static const char *const TYPES[] = {"VARCHAR", "DOUBLE", "BOOLEAN", "DOUBLE", "DOUBLE", "DOUBLE", "DOUBLE", "DOUBLE"};
	string params;
	for (idx_t i = 0; i < 8; i++) {
		auto index = 4 + i;
		auto literal = index < input.inputs.size() ? SqlLiteral(input.inputs[index]) : string("NULL");
		params += ", CAST(" + literal + " AS " + TYPES[i] + ")";
	}
	// Sample mean returns and the pairwise-complete sample covariance per asset,
	// in fin_cov_matrix label order, feed the shared bounded QP optimizer.
	auto query = StringUtil::Format(
	    "WITH __finance_src AS ("
	    "  SELECT %s AS __finance_asset, %s AS __finance_date, %s::DOUBLE AS __finance_ret FROM %s "
	    "  WHERE %s IS NOT NULL AND %s IS NOT NULL"
	    "), __finance_cov AS ("
	    "  SELECT fin_cov_matrix(__finance_date, __finance_asset, __finance_ret) AS m FROM __finance_src"
	    "), __finance_labels AS ("
	    "  SELECT unnest(m.labels) AS label, generate_subscripts(m.labels, 1) AS idx FROM __finance_cov"
	    "), __finance_mu AS ("
	    "  SELECT __finance_asset::VARCHAR AS label, avg(__finance_ret) AS mu, any_value(__finance_asset) AS asset "
	    "  FROM __finance_src GROUP BY 1"
	    "), __finance_inputs AS ("
	    "  SELECT list(mu.mu ORDER BY l.idx) AS mu, list(mu.asset ORDER BY l.idx) AS assets "
	    "  FROM __finance_labels l JOIN __finance_mu mu USING (label)"
	    "), __finance_w AS ("
	    "  SELECT i.assets, finance_portfolio_optimize_internal(i.mu, c.m.matrix%s) AS w "
	    "  FROM __finance_cov c LEFT JOIN __finance_inputs i ON true"
	    ") "
	    "SELECT unnest(assets) AS asset, unnest(generate_series(0, len(assets) - 1)) AS asset_idx, "
	    "unnest(CASE WHEN w IS NULL THEN error('fin_portfolio_optimize_table: covariance is undefined (needs "
	    "finite returns, unique (date, asset) rows and at least two shared dates for every asset pair)') "
	    "ELSE w END) AS weight FROM __finance_w ORDER BY asset_idx",
	    asset, date, ret, table, asset, date, params);
	return ParseSubquery(context, query);
}

static unique_ptr<TableRef> PortfolioReturnTableBindReplace(ClientContext &context, TableFunctionBindInput &input) {
	const string function_name = "fin_portfolio_return_table";
	RequireInputCountBetween(input, 4, 5,
	                         "fin_portfolio_return_table expects table_name, asset_col, weight_col, return_col[, "
	                         "date_col]");
	auto table = SqlSourceArg(input, 0, function_name);
	auto asset = SqlColumnArg(input, 1, function_name, "asset_col");
	auto weight = SqlColumnArg(input, 2, function_name, "weight_col");
	auto ret = SqlColumnArg(input, 3, function_name, "return_col");
	auto date = HasArgument(input, 4) ? SqlColumnArg(input, 4, function_name, "date_col") : string();
	auto date_select = date.empty() ? string() : date + " AS __finance_date, ";
	auto date_group = date.empty() ? string() : string("__finance_date, ");
	auto date_output = date.empty() ? string() : "__finance_date AS " + date + ", ";
	auto query = StringUtil::Format(
	    "WITH __finance_positions AS ("
	    "  SELECT %s__finance_asset, "
	    "    CASE WHEN count(*) > 1 THEN error('fin_portfolio_return_table: duplicate asset ' || "
	    "      __finance_asset || ' (one row per asset%s is required)') END AS __finance_check, "
	    "    any_value(__finance_weight) AS __finance_weight, any_value(__finance_return) AS __finance_return "
	    "  FROM (SELECT %s%s::VARCHAR AS __finance_asset, %s::DOUBLE AS __finance_weight, "
	    "    %s::DOUBLE AS __finance_return FROM %s WHERE %s IS NOT NULL) "
	    "  GROUP BY %s__finance_asset"
	    ") "
	    "SELECT %sfsum(__finance_weight * __finance_return) AS portfolio_return, fsum(__finance_weight) AS weight_sum, "
	    "count(__finance_asset) AS asset_count, "
	    "count(*) FILTER (WHERE __finance_weight IS NULL OR (__finance_weight <> 0 AND __finance_return IS NULL)) "
	    "AS missing_count "
	    "FROM __finance_positions WHERE __finance_check IS NULL%s%s",
	    date_group, date.empty() ? "" : " and date", date_select, asset, weight, ret, table, asset, date_group,
	    date_output,
	    date.empty() ? "" : " GROUP BY __finance_date ORDER BY __finance_date", "");
	return ParseSubquery(context, query);
}

static unique_ptr<TableRef> PortfolioVarianceTableBindReplace(ClientContext &context, TableFunctionBindInput &input) {
	const string function_name = "fin_portfolio_variance_table";
	RequireInputCountExactly(input, 7,
	                         "fin_portfolio_variance_table expects weights_table, asset_col, weight_col, "
	                         "covariance_table, asset_i_col, asset_j_col, covariance_col");
	auto weights_table = SqlSourceArg(input, 0, function_name, "weights_table");
	auto weight_asset = SqlColumnArg(input, 1, function_name, "asset_col");
	auto weight = SqlColumnArg(input, 2, function_name, "weight_col");
	auto covariance_table = SqlSourceArg(input, 3, function_name, "covariance_table");
	auto asset_i = SqlColumnArg(input, 4, function_name, "asset_i_col");
	auto asset_j = SqlColumnArg(input, 5, function_name, "asset_j_col");
	auto covariance = SqlColumnArg(input, 6, function_name, "covariance_col");
	auto query = StringUtil::Format(
	    "WITH __finance_weights AS ("
	    "  SELECT %s::VARCHAR AS asset_id, CASE WHEN count(*) > 1 THEN "
	    "    error('fin_portfolio_variance_table: duplicate weight for asset ' || %s::VARCHAR) "
	    "    WHEN count(%s) = 0 THEN error('fin_portfolio_variance_table: weight is NULL for asset ' || %s::VARCHAR) "
	    "    ELSE any_value(%s::DOUBLE) END AS weight "
	    "  FROM %s WHERE %s IS NOT NULL GROUP BY 1"
	    "), __finance_cov_input AS ("
	    "  SELECT %s::VARCHAR AS asset_i, %s::VARCHAR AS asset_j, CASE WHEN count(*) > 1 THEN "
	    "    error('fin_portfolio_variance_table: duplicate covariance for pair ' || %s::VARCHAR || ', ' || "
	    "    %s::VARCHAR) ELSE any_value(%s::DOUBLE) END AS covariance "
	    "  FROM %s WHERE %s IS NOT NULL AND %s IS NOT NULL GROUP BY 1, 2"
	    "), __finance_cov AS ("
	    "  SELECT asset_i, asset_j, covariance FROM __finance_cov_input "
	    "  UNION ALL "
	    "  SELECT c.asset_j, c.asset_i, c.covariance FROM __finance_cov_input c "
	    "  WHERE c.asset_i <> c.asset_j AND NOT EXISTS ("
	    "    SELECT 1 FROM __finance_cov_input m WHERE m.asset_i = c.asset_j AND m.asset_j = c.asset_i)"
	    "), __finance_missing AS ("
	    "  SELECT min(w.asset_id) AS asset_id FROM __finance_weights w "
	    "  LEFT JOIN __finance_cov_input c ON c.asset_i = w.asset_id AND c.asset_j = w.asset_id "
	    "  WHERE w.weight <> 0 AND c.covariance IS NULL"
	    "), __finance_risk AS ("
	    "  SELECT fsum(CASE WHEN wi.weight = 0 OR wj.weight = 0 THEN 0.0 WHEN c.covariance IS NULL THEN "
	    "    error('fin_portfolio_variance_table: covariance is NULL for pair ' || c.asset_i || ', ' || c.asset_j) "
	    "    ELSE wi.weight * c.covariance * wj.weight END) AS portfolio_variance "
	    "  FROM __finance_cov c "
	    "  JOIN __finance_weights wi ON wi.asset_id = c.asset_i "
	    "  JOIN __finance_weights wj ON wj.asset_id = c.asset_j"
	    ") "
	    "SELECT portfolio_variance, CASE WHEN portfolio_variance IS NOT NULL THEN sqrt(greatest(portfolio_variance, "
	    "0.0)) END AS portfolio_volatility FROM ("
	    "  SELECT CASE "
	    "    WHEN (SELECT asset_id FROM __finance_missing) IS NOT NULL THEN "
	    "      error('fin_portfolio_variance_table: missing variance (diagonal covariance) for asset ' || "
	    "      (SELECT asset_id FROM __finance_missing)) "
	    "    WHEN (SELECT count(*) FROM __finance_weights) = 0 THEN NULL "
	    "    ELSE coalesce(portfolio_variance, 0.0) END::DOUBLE AS portfolio_variance "
	    "  FROM __finance_risk)",
	    weight_asset, weight_asset, weight, weight_asset, weight, weights_table, weight_asset, asset_i, asset_j, asset_i,
	    asset_j, covariance,
	    covariance_table, asset_i, asset_j);
	return ParseSubquery(context, query);
}

static unique_ptr<TableRef> PortfolioRiskTableBindReplace(ClientContext &context, TableFunctionBindInput &input) {
	const string function_name = "fin_portfolio_risk_table";
	auto weights_table = SqlSourceArg(input, 0, function_name, "weights_table");
	auto asset = SqlColumnArg(input, 1, function_name, "asset_col");
	auto weight = SqlColumnArg(input, 2, function_name, "weight_col");
	auto returns_table = SqlSourceArg(input, 3, function_name, "returns_table");
	auto date = SqlColumnArg(input, 4, function_name, "date_col");
	auto ret = SqlColumnArg(input, 5, function_name, "return_col");
	const auto annualization =
	    input.inputs.size() > 6 ? RequireFiniteDouble(input.inputs[6], function_name, "annualization") : 252.0;
	if (!(annualization > 0.0)) {
		throw InvalidInputException("%s: annualization must be positive and finite", function_name);
	}
	auto returns_asset = OptionalNamedColumn(input, "returns_asset_col", function_name);
	if (returns_asset.empty()) {
		returns_asset = asset;
	}
	// The covariance only covers held assets, and weights are matched to it by asset name.
	auto query = StringUtil::Format(
	    "WITH __finance_weights AS ("
	    "  SELECT %s::VARCHAR AS label, any_value(%s) AS asset, CASE WHEN count(*) > 1 THEN "
	    "    error('fin_portfolio_risk_table: duplicate weight for asset ' || %s::VARCHAR) "
	    "    ELSE coalesce(any_value(%s::DOUBLE), 0.0) END AS weight "
	    "  FROM %s WHERE %s IS NOT NULL GROUP BY 1"
	    "), __finance_cov AS ("
	    "  SELECT fin_cov_matrix(%s, %s, %s::DOUBLE) AS m FROM %s "
	    "  WHERE %s::VARCHAR IN (SELECT label FROM __finance_weights WHERE weight <> 0) AND %s IS NOT NULL"
	    "), __finance_labels AS ("
	    "  SELECT unnest(m.labels) AS label, generate_subscripts(m.labels, 1) AS idx, "
	    "    unnest(list_transform(m.matrix, lambda x: list_count(x) = len(x))) AS complete FROM __finance_cov"
	    "), __finance_vector AS ("
	    // The check is a filter because the optimizer drops output columns that a query does not select.
	    "  SELECT list(weight ORDER BY idx) AS w FROM __finance_weights LEFT JOIN __finance_labels USING (label) "
	    "  WHERE weight <> 0 HAVING coalesce(bool_and(CASE WHEN complete THEN true ELSE "
	    "    error('fin_portfolio_risk_table: covariance is undefined for asset ' || label || ' (needs finite returns, "
	    "unique (date, asset) rows and at least two dates shared with every other held asset)') END), true)"
	    "), __finance_risk AS ("
	    "  SELECT unnest(m.labels) AS label, unnest(list_transform(m.matrix, lambda x, i: x[i])) AS variance, "
	    "    fin_portfolio_vol(w, m.matrix) AS vol, unnest(fin_marginal_risk(w, m.matrix)) / nullif(vol, 0) AS marginal_vol "
	    "  FROM __finance_cov, __finance_vector"
	    ") "
	    "SELECT asset AS %s, weight AS %s, sqrt(variance * %s) AS volatility, marginal_vol * sqrt(%s) AS marginal_vol, "
	    "  CASE WHEN weight = 0 OR vol = 0 THEN 0.0 ELSE weight * marginal_vol END * sqrt(%s) AS component_vol, "
	    "  CASE WHEN weight = 0 THEN 0.0 ELSE weight * marginal_vol END / "
	    "    nullif(fsum(weight * marginal_vol) OVER (), 0) AS risk_share "
	    "FROM __finance_weights LEFT JOIN __finance_risk USING (label) ORDER BY asset",
	    asset, asset, asset, weight, weights_table, asset, date, returns_asset, ret, returns_table, returns_asset, ret,
	    asset, weight, DoubleLiteral(annualization), DoubleLiteral(annualization), DoubleLiteral(annualization));
	return ParseSubquery(context, query);
}

static unique_ptr<TableRef> BacktestBindReplace(ClientContext &context, TableFunctionBindInput &input) {
	const string function_name = "fin_backtest";
	auto table = SqlSourceArg(input, 0, function_name);
	auto date = SqlColumnArg(input, 1, function_name, "date_col");
	auto asset = SqlColumnArg(input, 2, function_name, "asset_col");
	auto weight = SqlColumnArg(input, 3, function_name, "weight_col");
	auto ret = SqlColumnArg(input, 4, function_name, "return_col");
	const auto cost_bps = input.inputs.size() > 5 ? RequireFiniteDouble(input.inputs[5], function_name, "cost_bps") : 0.0;
	const auto lag = input.inputs.size() > 6 ? RequireInteger(input.inputs[6], function_name, "lag") : 1;
	if (cost_bps < 0.0) {
		throw InvalidInputException("%s: cost_bps must be non-negative", function_name);
	}
	if (lag < 0 || lag > 1000000) {
		throw InvalidInputException("%s: lag must be between 0 and 1000000", function_name);
	}
	// A weight opens its position lag dates later and closes it one date after that, so an asset
	// that leaves the table is sold and a gap in one asset does not stretch its holding period.
	auto query = StringUtil::Format(
	    "WITH __finance_src AS ("
	    "  SELECT %s AS d, %s AS a, coalesce(%s::DOUBLE, 0.0) AS w, %s::DOUBLE AS r FROM %s "
	    "  WHERE %s IS NOT NULL AND %s IS NOT NULL"
	    "), __finance_dates AS MATERIALIZED ("
	    "  SELECT d, row_number() OVER (ORDER BY d) AS i FROM (SELECT DISTINCT d FROM __finance_src)"
	    "), __finance_rows AS ("
	    "  SELECT i, a, w, r FROM __finance_src JOIN __finance_dates USING (d)"
	    "), __finance_events AS ("
	    "  SELECT i + %lld AS i, a, w AS held, w AS traded, NULL::DOUBLE AS r, 1 AS n FROM __finance_rows "
	    "  UNION ALL SELECT i + %lld + 1, a, 0.0, -w, NULL, 0 FROM __finance_rows "
	    "  UNION ALL SELECT i, a, 0.0, 0.0, r, 0 FROM __finance_rows"
	    "), __finance_positions AS ("
	    "  SELECT i, CASE WHEN sum(n) > 1 THEN error('fin_backtest: duplicate row for asset ' || a::VARCHAR || "
	    "    ' on one date') ELSE sum(held) END AS held, sum(traded) AS traded, any_value(r) AS r "
	    "  FROM __finance_events GROUP BY i, a"
	    "), __finance_days AS ("
	    "  SELECT i, coalesce(fsum(held * r) FILTER (WHERE held <> 0), 0.0) AS gross_return, "
	    "    fsum(abs(traded)) AS traded, "
	    "    coalesce(fsum(held) FILTER (WHERE held > 0), 0.0) AS long_exposure, "
	    "    coalesce(fsum(held) FILTER (WHERE held < 0), 0.0) AS short_exposure, "
	    "    count(*) FILTER (WHERE held <> 0) AS positions, "
	    "    count(*) FILTER (WHERE held <> 0 AND r IS NULL) AS missing_returns "
	    "  FROM __finance_positions GROUP BY i"
	    "), __finance_net AS ("
	    "  SELECT d, i, gross_return, traded / 2 AS turnover, traded * %s AS cost, "
	    "    gross_return - traded * %s AS net_return, long_exposure, short_exposure, positions, missing_returns "
	    "  FROM __finance_dates JOIN __finance_days USING (i) "
	    "  WHERE i >= (SELECT min(i) FROM __finance_days WHERE positions > 0)"
	    ") "
	    "SELECT d AS %s, finance_finite_internal(gross_return) AS gross_return, "
	    "  finance_finite_internal(turnover) AS turnover, finance_finite_internal(cost) AS cost, "
	    "  finance_finite_internal(net_return) AS net_return, fin_nav(net_return) OVER __finance_running AS nav, "
	    "  fin_drawdown(net_return) OVER __finance_running AS drawdown, "
	    "  finance_finite_internal(long_exposure) AS long_exposure, "
	    "  finance_finite_internal(short_exposure) AS short_exposure, positions, missing_returns "
	    "FROM __finance_net WINDOW __finance_running AS (ORDER BY i ROWS UNBOUNDED PRECEDING) ORDER BY i",
	    date, asset, weight, ret, table, date, asset, static_cast<long long>(lag), static_cast<long long>(lag),
	    DoubleLiteral(cost_bps / 10000.0), DoubleLiteral(cost_bps / 10000.0), date);
	return ParseSubquery(context, query);
}

static unique_ptr<TableRef> FactorReportBindReplace(ClientContext &context, TableFunctionBindInput &input) {
	const string function_name = "fin_factor_report";
	auto table = SqlSourceArg(input, 0, function_name);
	auto date = SqlColumnArg(input, 1, function_name, "date_col");
	auto asset = SqlColumnArg(input, 2, function_name, "asset_col");
	auto factor = SqlColumnArg(input, 3, function_name, "factor_col");
	auto ret = SqlColumnArg(input, 4, function_name, "return_col");
	int64_t buckets = 5;
	if (input.inputs.size() >= 6) {
		buckets = RequireInteger(input.inputs[5], function_name, "buckets");
	}
	if (buckets < 2 || buckets > 1000) {
		throw InvalidInputException("%s: buckets must be between 2 and 1000", function_name);
	}
	// Cross-sectional statistics per date, then time-series averages across dates.
	auto query = StringUtil::Format(
	    "WITH __finance_factor_source AS ("
	    "  SELECT %s AS __finance_date, %s AS __finance_asset, %s::DOUBLE AS __finance_factor, "
	    "    %s::DOUBLE AS __finance_ret FROM %s "
	    "  WHERE %s IS NOT NULL AND %s IS NOT NULL AND isfinite(%s::DOUBLE) AND isfinite(%s::DOUBLE)"
	    "), __finance_factor_ranked AS ("
	    "  SELECT *, "
	    "    ntile(%lld) OVER (PARTITION BY __finance_date ORDER BY __finance_factor, __finance_asset) AS __finance_bucket, "
	    // Assets with equal factors share their mean return, so a tie across a bucket edge does not depend on names.
	    "    avg(__finance_ret) OVER (PARTITION BY __finance_date, __finance_factor) AS __finance_tied_ret "
	    "  FROM __finance_factor_source"
	    "), __finance_factor_dates AS ("
	    "  SELECT __finance_date, "
	    "    CASE WHEN isfinite(corr(__finance_factor, __finance_ret)) THEN corr(__finance_factor, __finance_ret) END AS ic, "
	    "    fin_rank_ic(__finance_factor, __finance_ret) AS rank_ic, avg(__finance_ret) AS mean_return, "
	    "    avg(__finance_tied_ret) FILTER (WHERE __finance_bucket = %lld) "
	    "      - avg(__finance_tied_ret) FILTER (WHERE __finance_bucket = 1) AS quantile_spread, count(*) AS n "
	    "  FROM __finance_factor_ranked GROUP BY 1"
	    ") "
	    "SELECT avg(ic) AS ic, stddev_samp(ic) AS ic_std, avg(ic) / nullif(stddev_samp(ic), 0) AS ic_ir, "
	    "avg(ic) / nullif(stddev_samp(ic) / sqrt(count(ic)), 0) AS ic_tstat, avg(rank_ic) AS rank_ic, "
	    "avg(mean_return) AS mean_return, avg(quantile_spread) AS quantile_spread, count(ic) AS n_dates, "
	    "sum(n)::BIGINT AS n_obs "
	    "FROM __finance_factor_dates",
	    date, asset, factor, ret, table, date, asset, factor, ret, static_cast<long long>(buckets),
	    static_cast<long long>(buckets));
	return ParseSubquery(context, query);
}

static unique_ptr<TableRef> GarchFitBindReplace(ClientContext &context, TableFunctionBindInput &input) {
	const string function_name = "fin_garch_fit";
	auto table = SqlSourceArg(input, 0, function_name);
	auto ret = SqlColumnArg(input, 1, function_name, "return_col");
	auto order = SqlColumnArg(input, 2, function_name, "order_col");
	if (input.inputs.size() >= 4 && RequireInteger(input.inputs[3], function_name, "p") != 1) {
		throw InvalidInputException("%s: only p = 1 is supported", function_name);
	}
	if (input.inputs.size() >= 5 && RequireInteger(input.inputs[4], function_name, "q") != 1) {
		throw InvalidInputException("%s: only q = 1 is supported", function_name);
	}
	if (input.inputs.size() >= 6) {
		auto distribution = StringUtil::Lower(RequireString(input.inputs[5], function_name, "distribution"));
		StringUtil::Trim(distribution);
		if (distribution != "normal") {
			throw InvalidInputException("%s: unknown distribution '%s' (only 'normal' is supported)", function_name,
			                            distribution);
		}
	}
	// Zero-mean GARCH(1,1) maximum likelihood over the rows ordered by order_col.
	auto query = StringUtil::Format(
	    "SELECT 1::BIGINT AS p, 1::BIGINT AS q, f.omega AS omega, f.alpha AS alpha, f.beta AS beta, "
	    // Next to persistence 1 the ratio is rounding noise, not a variance.
	    "f.alpha + f.beta AS persistence, CASE WHEN f.alpha + f.beta <= 0.9999 THEN "
	    "f.omega / (1.0 - f.alpha - f.beta) END AS unconditional_variance, "
	    "sqrt(252.0 * unconditional_variance) AS annualized_vol, f.loglik AS loglik, "
	    "f.nobs::BIGINT AS nobs "
	    "FROM (SELECT finance_garch11_fit_internal(%s::DOUBLE, %s) AS f FROM %s)",
	    ret, order, table);
	return ParseSubquery(context, query);
}

static unique_ptr<TableRef> CalendarBindReplace(ClientContext &context, TableFunctionBindInput &input) {
	const string function_name = "fin_calendar";
	RequireInputCountBetween(input, 1, 3, "fin_calendar expects calendar, start_date, end_date");
	auto calendar_name = RequireString(input.inputs[0], function_name, "calendar");
	// Validate here so an unknown calendar names fin_calendar, not the generated fin_is_business_day call.
	FinanceValidateCalendar(function_name, calendar_name);
	auto calendar = SqlStringLiteral(calendar_name);
	auto start_date = HasArgument(input, 1) ? SqlLiteral(input.inputs[1]) : CurrentDateSql(context);
	auto end_date = HasArgument(input, 2) ? SqlLiteral(input.inputs[2]) : start_date;
	auto query = StringUtil::Format(
	    "SELECT %s::VARCHAR AS calendar, CAST(generate_series AS DATE) AS date, "
	    "fin_is_business_day(CAST(generate_series AS DATE), %s::VARCHAR) AS is_business_day, "
	    "fin_is_business_day(CAST(generate_series AS DATE), %s::VARCHAR) AS is_regular_session "
	    "FROM generate_series(%s::DATE, %s::DATE, INTERVAL '1 day') ORDER BY date",
	    calendar, calendar, calendar, start_date, end_date);
	return ParseSubquery(context, query);
}

static string NamedColumnOr(const TableFunctionBindInput &input, const string &name, const string &fallback,
                            const string &function_name) {
	auto column = OptionalNamedColumn(input, name, function_name);
	return column.empty() ? SqlIdentifier(fallback) : column;
}

static unique_ptr<TableRef> RebalanceTradesBindReplace(ClientContext &context, TableFunctionBindInput &input) {
	const string function_name = "fin_rebalance_trades";
	auto current_table = SqlSourceArg(input, 0, function_name, "current_table");
	auto target_table = SqlSourceArg(input, 1, function_name, "target_table");
	auto price_table = SqlSourceArg(input, 2, function_name, "price_table");
	double portfolio_value = 1.0;
	if (input.inputs.size() >= 4) {
		portfolio_value = RequireFiniteDouble(input.inputs[3], function_name, "portfolio_value");
	}
	auto asset = NamedColumnOr(input, "asset_col", "asset", function_name);
	auto weight = NamedColumnOr(input, "weight_col", "weight", function_name);
	auto price = NamedColumnOr(input, "price_col", "price", function_name);
	// Only an absent asset has weight 0: reading a NULL weight as 0 would sell the whole position.
	auto weight_check = [&](const string &label) {
		return StringUtil::Format(" WHEN count(%s) = 0 OR NOT bool_and(isfinite(%s::DOUBLE)) THEN "
		                          "error('fin_rebalance_trades: weight must be a finite number, but it is NULL or "
		                          "non-finite for asset ' || %s::VARCHAR || ' in %s')",
		                          weight, weight, asset, label);
	};
	const auto price_check = StringUtil::Format(
	    " WHEN bool_or(%s::DOUBLE < 0) THEN error('fin_rebalance_trades: price must not be negative, but it is for asset ' "
	    "|| %s::VARCHAR)",
	    price, asset);
	auto unique_rows = [&](const string &label, const string &check, const string &value_column, const string &table) {
		return StringUtil::Format(
		    "SELECT %s AS asset, CASE WHEN count(*) > 1 THEN error('fin_rebalance_trades: duplicate asset ' || "
		    "%s::VARCHAR || ' in %s')%s ELSE any_value(%s::DOUBLE) END AS value FROM %s WHERE %s IS NOT NULL "
		    "GROUP BY 1",
		    asset, asset, label, check, value_column, table, asset);
	};
	auto value_literal = DoubleLiteral(portfolio_value);
	auto query = StringUtil::Format(
	    "WITH __finance_current_w AS (%s), __finance_target_w AS (%s), __finance_prices AS (%s), "
	    "__finance_joined AS ("
	    "  SELECT coalesce(c.asset, t.asset) AS asset, coalesce(c.value, 0.0) AS current_weight, "
	    "         coalesce(t.value, 0.0) AS target_weight "
	    "  FROM __finance_current_w c FULL OUTER JOIN __finance_target_w t ON c.asset = t.asset"
	    ") "
	    "SELECT j.asset AS %s, current_weight, target_weight, p.value AS %s, "
	    "       (target_weight - current_weight) * %s AS notional_delta, "
	    "       ((target_weight - current_weight) * %s) / nullif(p.value, 0) AS quantity_delta "
	    "FROM __finance_joined j LEFT JOIN __finance_prices p ON j.asset = p.asset ORDER BY j.asset",
	    unique_rows("current weights", weight_check("current weights"), weight, current_table),
	    unique_rows("target weights", weight_check("target weights"), weight, target_table),
	    unique_rows("prices", price_check, price, price_table), asset, price, value_literal, value_literal);
	return ParseSubquery(context, query);
}

static unique_ptr<TableRef> FamaMacbethBindReplace(ClientContext &context, TableFunctionBindInput &input) {
	const string function_name = "fin_fama_macbeth";
	auto table = SqlSourceArg(input, 0, function_name);
	auto date_col = SqlColumnArg(input, 1, function_name, "date_col");
	auto asset_col = SqlColumnArg(input, 2, function_name, "asset_col");
	auto y_col = SqlColumnArg(input, 3, function_name, "y_col");
	auto &x_list = RequireArgument(input, 4, function_name, "x_cols");
	auto &x_children = ListValue::GetChildren(x_list);
	if (x_children.empty()) {
		throw InvalidInputException("%s: x_cols requires at least one column", function_name);
	}
	string x_values;
	string terms = "['intercept'";
	for (auto &child : x_children) {
		x_values += (x_values.empty() ? "" : ", ") + SqlColumn(child, function_name, "x_cols element") + "::DOUBLE";
		terms += ", " + SqlStringLiteral(RequireString(child, function_name, "x_cols element"));
	}
	terms += "]";
	int64_t lags = -1;
	if (HasArgument(input, 5)) {
		lags = RequireInteger(input.inputs[5], function_name, "lags");
		if (lags < 0 || lags > 100000) {
			throw InvalidInputException("%s: lags must be between 0 and 100000", function_name);
		}
	}
	// Stage 1: per-date OLS of y on all x columns with an intercept (fin_ols).
	// Stage 2: time-series mean of each coefficient; the standard error is the
	// classic Fama-MacBeth s / sqrt(T) (lags omitted or NULL) or Newey-West with
	// Bartlett weights 1 - j / (lags + 1) and no small-sample correction.
	string stderr_sql;
	string extra_cte;
	if (lags < 0) {
		stderr_sql = "stddev_samp(v) / sqrt(count(v))";
	} else {
		extra_cte = StringUtil::Format(
		    ", __finance_fm_nw AS ("
		    // Join the lagged periods directly: a range(0, lags + 1) cross product materializes lags that
		    // exceed the number of periods and contribute nothing.
		    "  SELECT a.k, sum(CASE WHEN a.t = b.t THEN 1.0 ELSE 2.0 * (1.0 - (a.t - b.t) / (%lld + 1.0)) END * a.e * b.e) AS s "
		    "  FROM __finance_fm_dev a "
		    "  JOIN __finance_fm_dev b ON b.k = a.k AND b.t <= a.t AND b.t >= a.t - %lld GROUP BY a.k"
		    ")",
		    static_cast<long long>(lags), static_cast<long long>(lags));
		stderr_sql = "CASE WHEN count(v) >= 2 THEN sqrt(greatest(any_value(nw.s), 0.0)) / count(v) END";
	}
	auto query = StringUtil::Format(
	    "WITH __finance_fm_src AS ("
	    "  SELECT %s AS __finance_date, %s AS __finance_asset, %s::DOUBLE AS __finance_y, [%s] AS __finance_x "
	    "  FROM %s WHERE %s IS NOT NULL"
	    "), __finance_fm_stage1 AS ("
	    "  SELECT __finance_date, fin_ols(__finance_y, __finance_x) AS fit FROM __finance_fm_src GROUP BY 1"
	    "), __finance_fm_coef AS ("
	    "  SELECT row_number() OVER (ORDER BY __finance_date) AS t, [fit.intercept] || fit.beta AS b "
	    "  FROM __finance_fm_stage1 WHERE fit IS NOT NULL AND fit.beta IS NOT NULL"
	    "), __finance_fm_long AS ("
	    "  SELECT t, unnest(generate_series(1, len(b))) AS k, unnest(b) AS v FROM __finance_fm_coef"
	    "), __finance_fm_dev AS ("
	    "  SELECT t, k, v, v - avg(v) OVER (PARTITION BY k) AS e FROM __finance_fm_long"
	    ")%s "
	    "SELECT (%s)[d.k] AS term, avg(d.v) AS estimate, %s AS stderr, "
	    "avg(d.v) / nullif(%s, 0) AS tstat, count(d.v)::BIGINT AS n_periods "
	    "FROM __finance_fm_dev d%s GROUP BY d.k ORDER BY d.k",
	    date_col, asset_col, y_col, x_values, table, date_col, extra_cte, terms, stderr_sql, stderr_sql,
	    lags < 0 ? "" : " LEFT JOIN __finance_fm_nw nw ON nw.k = d.k");
	return ParseSubquery(context, query);
}
