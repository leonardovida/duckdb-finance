// Parameter names and defaults come from docs/function_examples.sql, so each function registers its full signature.
void RegisterFinanceTableFunctions(ExtensionLoader &loader) {
	const auto varchar = FinanceLogicalType(LogicalTypeId::VARCHAR);
	const auto number = FinanceLogicalType(LogicalTypeId::DOUBLE);
	const auto bigint = FinanceLogicalType(LogicalTypeId::BIGINT);
	const auto boolean = FinanceLogicalType(LogicalTypeId::BOOLEAN);
	const auto date = FinanceLogicalType(LogicalTypeId::DATE);
	const auto timestamp = FinanceLogicalType(LogicalTypeId::TIMESTAMP);
	const auto interval = FinanceLogicalType(LogicalTypeId::INTERVAL);
	const auto numbers = LogicalType::LIST(number);
	const auto matrix = LogicalType::LIST(numbers);
	const auto varchars = LogicalType::LIST(varchar);
	auto varchar_columns = [&](idx_t count) {
		return vector<LogicalType>(count, varchar);
	};
	auto register_table = [&](const string &name, vector<LogicalType> arguments, table_function_t function,
	                          table_function_bind_t bind, table_function_init_global_t init = RowsInit) {
		FinanceRegisterFunction(loader,
		                        TableFunction(FinanceFunctionName(name), std::move(arguments), function, bind, init));
	};

	register_table("fin_help", {varchar}, HelpFunction, HelpBind);

	// Schemas and normalizers
	register_table("fin_schema_template", {varchar}, SchemaTemplateFunction, SchemaTemplateBind);
	RegisterBindReplace(loader, "fin_validate_schema", {varchar, varchar}, ValidateSchemaBindReplace);
	RegisterBindReplace(loader, "fin_normalize_ohlcv", varchar_columns(8), NormalizeOhlcvBindReplace);
	RegisterBindReplace(loader, "fin_normalize_returns", varchar_columns(4), NormalizeReturnsBindReplace);
	RegisterBindReplace(loader, "fin_normalize_option_chain", varchar_columns(9), NormalizeOptionChainBindReplace);
	RegisterBindReplace(loader, "fin_calendar", {varchar, date, date}, CalendarBindReplace);

	// Options and curves
	RegisterBindReplace(loader, "fin_option_chain", varchar_columns(8), OptionChainBindReplace);
	FinanceRegisterFunction(loader, CurveBootstrapAggregate());
	RegisterCurveBootstrap(loader, "fin_bootstrap_curve", BootstrapCurveBindReplace);
	RegisterCurveBootstrap(loader, "fin_curve_bootstrap", CurveBootstrapBindReplace);

	// Portfolios
	const vector<LogicalType> optimizer_settings = {varchar, number, boolean, number, number, number, number, number};
	// The spec parameter is ANY: ReadPortfolioSettings matches the struct fields by name.
	const vector<LogicalType> optimizer_spec = {FinanceLogicalType(LogicalTypeId::ANY)};
	TableFunctionSet optimize(FinanceFunctionName("fin_portfolio_optimize"));
	TableFunctionSet optimize_table(FinanceFunctionName("fin_portfolio_optimize_table"));
	for (auto &settings : {optimizer_settings, optimizer_spec}) {
		vector<LogicalType> arguments = {numbers, matrix};
		arguments.insert(arguments.end(), settings.begin(), settings.end());
		optimize.AddFunction(
		    TableFunction(optimize.name, arguments, PortfolioOptimizeFunction, PortfolioOptimizeBind, RowsInit));
		auto table_arguments = varchar_columns(4);
		table_arguments.insert(table_arguments.end(), settings.begin(), settings.end());
		TableFunction table_function(optimize_table.name, table_arguments, nullptr, nullptr);
		table_function.bind_replace = PortfolioOptimizeTableBindReplace;
		optimize_table.AddFunction(std::move(table_function));
	}
	FinanceRegisterFunction(loader, std::move(optimize));
	FinanceRegisterFunction(loader, std::move(optimize_table));
	register_table("fin_hrp_weights", {matrix, varchars, varchar}, HRPWeightsFunction, HRPWeightsBind);
	register_table("fin_efficient_frontier", {numbers, matrix, bigint, boolean}, EfficientFrontierFunction,
	               EfficientFrontierBind, FrontierInit);
	RegisterBindReplace(loader, "fin_portfolio_return_table", varchar_columns(5), PortfolioReturnTableBindReplace);
	RegisterBindReplace(loader, "fin_portfolio_variance_table", varchar_columns(7), PortfolioVarianceTableBindReplace);
	RegisterBindReplace(loader, "fin_portfolio_risk_table",
	                    {varchar, varchar, varchar, varchar, varchar, varchar, number}, PortfolioRiskTableBindReplace,
	                    {"returns_asset_col"});
	RegisterBindReplace(loader, "fin_backtest", {varchar, varchar, varchar, varchar, varchar, number, bigint},
	                    BacktestBindReplace);
	RegisterBindReplace(loader, "fin_rebalance_trades", {varchar, varchar, varchar, number},
	                    RebalanceTradesBindReplace, {"asset_col", "weight_col", "price_col"});

	// Factors and volatility models
	RegisterBindReplace(loader, "fin_factor_report", {varchar, varchar, varchar, varchar, varchar, bigint},
	                    FactorReportBindReplace);
	RegisterBindReplace(loader, "fin_fama_macbeth", {varchar, varchar, varchar, varchar, varchars, bigint},
	                    FamaMacbethBindReplace);
	RegisterBindReplace(loader, "fin_garch_fit", {varchar, varchar, varchar, bigint, bigint, varchar},
	                    GarchFitBindReplace);

	// Time grids
	RegisterGridFunction(loader, "fin_resample_grid", ResampleGridBindReplace);
	RegisterGridFunction(loader, "fin_last_to_grid", ResampleGridBindReplace);
	RegisterGridFunction(loader, "fin_delta_to_grid", DeltaGridBindReplace);
	RegisterGridFunction(loader, "fin_rate_to_grid", RateGridBindReplace);
	RegisterGridFunction(loader, "fin_changes_to_grid", ChangesGridBindReplace);
	RegisterGridFunction(loader, "fin_resets_to_grid", ResetsGridBindReplace);
	RegisterBindReplace(loader, "fin_predict_linear_to_grid",
	                    {varchar, varchar, varchar, timestamp, timestamp, interval, interval, interval},
	                    PredictLinearGridBindReplace, {"asset_col", "seq_col"});

	// Bars
	FinanceRegisterFunction(loader, BarIndexAggregate());
	RegisterBindReplace(loader, "fin_tick_bars", {varchar, varchar, varchar, number}, TickBarsBindReplace,
	                    {"asset_col", "seq_col", "volume_col"});
	RegisterBindReplace(loader, "fin_volume_bars", {varchar, varchar, varchar, varchar, number}, VolumeBarsBindReplace,
	                    {"asset_col", "seq_col"});
	RegisterBindReplace(loader, "fin_dollar_bars", {varchar, varchar, varchar, varchar, number}, DollarBarsBindReplace,
	                    {"asset_col", "seq_col"});
	RegisterBindReplace(loader, "fin_imbalance_bars", {varchar, varchar, varchar, varchar, number, varchar},
	                    ImbalanceBarsBindReplace, {"asset_col", "seq_col"});
}
