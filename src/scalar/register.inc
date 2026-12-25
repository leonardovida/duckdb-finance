// Parameter names and defaults come from docs/function_examples.sql, so each function registers its full signature.
// A kernel reads an optional argument only when the column count includes it: calls that use the default drop it.
void RegisterFinanceScalars(ExtensionLoader &loader) {
	const auto number = FinanceLogicalType(LogicalTypeId::DOUBLE);
	const auto varchar = FinanceLogicalType(LogicalTypeId::VARCHAR);
	const auto bigint = FinanceLogicalType(LogicalTypeId::BIGINT);
	const auto boolean = FinanceLogicalType(LogicalTypeId::BOOLEAN);
	const auto date = FinanceLogicalType(LogicalTypeId::DATE);
	const auto timestamp = FinanceLogicalType(LogicalTypeId::TIMESTAMP);
	const auto numbers = LogicalType::LIST(number);
	const auto dates = LogicalType::LIST(date);
	const auto matrix = LogicalType::LIST(numbers);

	FinanceRegisterFunction(loader,
	                        ScalarFunction(FinanceFunctionName("fin_version"), {}, varchar, FinanceVersionFunction));

	AddScalar(loader, "finance_log1p_internal", {number}, number, Log1pFunction);
	AddScalar(loader, "finance_expm1_internal", {number}, number, Expm1Function);
	AddScalar(loader, "finance_simple_return_internal", {number, number}, number,
	          PriceReturnFunction<false>);
	AddScalar(loader, "finance_log_return_internal", {number, number}, number,
	          PriceReturnFunction<true>);

	AddScalar(loader, "fin_norm_pdf", {number}, number, NormPDFFunction);
	AddScalar(loader, "fin_norm_cdf", {number}, number, NormCDFFunction);
	AddScalar(loader, "fin_norm_inv", {number}, number, NormInvFunction);
	AddScalar(loader, "fin_student_t_cdf", {number, number}, number, StudentTCdfFunction);
	AddScalar(loader, "fin_student_t_inv", {number, number}, number, StudentTInvFunction);
	AddScalar(loader, "fin_chi2_cdf", {number, number}, number, Chi2CdfFunction);
	AddScalar(loader, "fin_chi2_inv", {number, number}, number, Chi2InvFunction);

	AddScalar(loader, "fin_safe_div", {number, number, number}, number, SafeDivFunction);
	AddScalar(loader, "fin_bps", {number}, number, BpsFunction);
	AddScalar(loader, "fin_from_bps", {number}, number, FromBpsFunction);
	AddScalar(loader, "fin_clip", {number, number, number}, number, ClipFunction);
	AddScalar(loader, "fin_round_to_tick", {number, number, varchar}, number, RoundToTickFunction);

	AddDateScalar(loader, "fin_yearfrac", {date, date, varchar}, number, YearFracFunction);

	AddScalar(loader, "fin_discount_factor", {number, number, varchar, bigint}, number, DiscountFactorFunction);

	AddScalar(loader, "fin_rate_from_discount", {number, number, varchar, bigint}, number, RateFromDiscountFunction);
	AddScalar(loader, "fin_forward_rate", {number, number, number, number, varchar}, number, ForwardRateFunction);
	AddScalar(loader, "fin_present_value", {number, number, number, varchar}, number, PresentValueFunction);
	AddScalar(loader, "fin_future_value", {number, number, number, varchar}, number, FutureValueFunction);

	AddScalar(loader, "fin_annuity_payment", {number, number, number, number, varchar}, number, AnnuityPaymentFunction);

	AddScalar(loader, "fin_bond_price", {number, number, number, bigint, number}, number, BondPriceFunction);
	AddScalar(loader, "fin_bond_ytm", {number, number, number, bigint, number}, number, BondYTMFunction);
	AddScalar(loader, "fin_bond_duration", {number, number, number, bigint, number, varchar}, number,
	          BondDurationFunction);
	AddScalar(loader, "fin_bond_convexity", {number, number, number, bigint, number}, number, BondConvexityFunction);
	AddScalar(loader, "fin_dv01", {number, number, number, bigint, number}, number, DV01Function);
	AddDateScalar(loader, "fin_accrued_interest", {date, date, date, number, number, varchar}, number, AccruedInterestFunction);
	AddDateScalar(loader, "fin_bond_price_dates", {number, number, date, date, bigint, number, varchar}, number,
	              BondPriceDatesFunction);
	AddDateScalar(loader, "fin_bond_ytm_dates", {number, number, date, date, bigint, number, varchar}, number,
	              BondYTMDatesFunction);
	AddDateScalar(loader, "fin_bond_analytics", {number, number, date, date, bigint, number, varchar},
	              BondAnalyticsType(), BondAnalyticsFunction);
	AddDateScalar(loader, "fin_bond_cashflows", {number, date, date, bigint, number}, BondCashflowsType(),
	              BondCashflowsFunction);
	AddScalar(loader, "fin_bond_price_curve", {number, number, numbers, numbers, number, bigint, number}, number,
	          BondPriceCurveFunction);
	AddScalar(loader, "fin_z_spread", {number, number, number, numbers, numbers, bigint, number}, number,
	          ZSpreadFunction);
	AddScalar(loader, "fin_key_rate_durations", {number, number, numbers, numbers, number, bigint, number}, numbers,
	          KeyRateDurationsFunction);
	AddScalar(loader, "fin_nelson_siegel", {number, number, number, number, number, number, number}, number,
	          NelsonSiegelFunction);
	AddScalar(loader, "fin_annuity_periods", {number, number, number, number, varchar}, number, AnnuityPeriodsFunction);
	AddScalar(loader, "fin_annuity_rate", {number, number, number, number, varchar}, number, AnnuityRateFunction);
	AddScalar(loader, "fin_annuity_present_value", {number, number, number, number, varchar}, number,
	          AnnuityPresentValueFunction);
	AddScalar(loader, "fin_loan_balance", {number, number, bigint, bigint, number}, number, LoanBalanceFunction);
	AddScalar(loader, "fin_loan_schedule", {number, number, bigint, number}, LoanScheduleType(), LoanScheduleFunction);
	AddScalar(loader, "fin_dcf", {numbers, number, number, number, number, boolean}, DCFType(), DCFFunction);
	AddScalar(loader, "fin_wacc", {number, number, number, number, number}, number, WACCFunction);
	AddScalar(loader, "fin_unlever_beta", {number, number, number}, number, LeverBetaFunction<false>);
	AddScalar(loader, "fin_relever_beta", {number, number, number}, number, LeverBetaFunction<true>);
	AddScalar(loader, "fin_diluted_shares", {number, number, numbers, numbers}, number, DilutedSharesFunction);
	AddScalar(loader, "fin_accretion_dilution", {number, number, number, number, number}, AccretionType(),
	          AccretionDilutionFunction);
	AddScalar(loader, "fin_merton_credit", {number, number, number, number, number}, MertonType(),
	          MertonCreditFunction);
	AddScalar(loader, "fin_default_probability", {number, number, number}, number, DefaultProbabilityFunction);
	AddScalar(loader, "fin_altman_z", {number, number, number, number, number, number, number, varchar}, number,
	          AltmanZFunction);
	ScalarFunctionSet npv(FinanceFunctionName("fin_npv"));
	AddOverload(npv, {number, numbers}, number,
	            [](DataChunk &args, ExpressionState &state, Vector &result) { CashflowListFunction(args, state, result, CashflowKind::NPV); });
	AddOverload(npv, {numbers, numbers, number, varchar}, number, NPVWithTimesFunction);
	FinanceRegisterFunction(loader, std::move(npv));
	AddScalar(loader, "fin_irr", {numbers, number}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { CashflowListFunction(args, state, result, CashflowKind::IRR); });
	AddScalar(loader, "fin_mirr", {numbers, number, number}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { CashflowListFunction(args, state, result, CashflowKind::MIRR); });
	AddDateScalar(loader, "fin_xirr", {numbers, dates, number}, number,
	                 [](DataChunk &args, ExpressionState &state, Vector &result) { CashflowListFunction(args, state, result, CashflowKind::XIRR); });
	AddScalar(loader, "fin_interpolate_curve", {numbers, numbers, number}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { CurveListFunction(args, state, result, CurveKind::INTERPOLATE); });
	AddScalar(loader, "fin_curve_zero_rate", {numbers, numbers, number}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { CurveListFunction(args, state, result, CurveKind::ZERO); });
	AddScalar(loader, "fin_curve_discount_factor", {numbers, numbers, number}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { CurveListFunction(args, state, result, CurveKind::DISCOUNT); });
	AddScalar(loader, "fin_swap_rate", {numbers, numbers}, number, SwapRateFunction);
	AddScalar(loader, "fin_fra_rate",
	          {number, number, number, number}, number, [](DataChunk &args, ExpressionState &, Vector &result) {
		          ExecuteDouble(args, result, [](const PreparedInputs &input, idx_t row) {
			          double t1 = input.GetDouble(2, row);
			          double t2 = input.GetDouble(3, row);
			          if (!(t2 > t1)) {
				          return FIN_NAN;
			          }
			          return (input.GetDouble(1, row) * t2 - input.GetDouble(0, row) * t1) / (t2 - t1);
		          });
	          });

	AddScalar(loader, "fin_option_payoff", {varchar, number, number}, number, OptionPayoffFunction);
	AddScalar(loader, "fin_forward_price", {number, number, number, number}, number, ForwardPriceFunction);
	AddScalar(loader, "fin_put_call_parity", {number, number, number, number, number, number, number}, number,
	          PutCallParityFunction);
	ScalarFunctionSet d1(FinanceFunctionName("fin_bsm_d1"));
	AddOverload(d1, {number, number, number, number, number, number}, number, BSMD1Function);
	AddOverload(d1, {OptionSpecType()}, number, BSMD1Function);
	FinanceRegisterFunction(loader, std::move(d1));
	ScalarFunctionSet d2(FinanceFunctionName("fin_bsm_d2"));
	AddOverload(d2, {number, number, number, number, number, number}, number, BSMD2Function);
	AddOverload(d2, {OptionSpecType()}, number, BSMD2Function);
	FinanceRegisterFunction(loader, std::move(d2));
	RegisterOptionFunction(loader, "fin_bsm_price", BSMPriceFunction);
	RegisterOptionFunction(loader, "fin_bsm_delta", BSMDeltaFunction);
	ScalarFunctionSet gamma(FinanceFunctionName("fin_bsm_gamma"));
	AddOverload(gamma, {number, number, number, number, number, number}, number, BSMGammaFunction);
	AddOverload(gamma, {OptionSpecType()}, number, BSMGammaFunction);
	FinanceRegisterFunction(loader, std::move(gamma));
	RegisterOptionFunction(loader, "fin_bsm_vega", BSMVegaFunction, {varchar});
	RegisterOptionFunction(loader, "fin_bsm_theta", BSMThetaFunction, {varchar});
	RegisterOptionFunction(loader, "fin_bsm_rho", BSMRhoFunction, {varchar});
	RegisterOptionFunction(loader, "fin_bsm_greeks", BSMGreeksFunction, {}, GreeksType());
	RegisterOptionFunction(loader, "fin_bsm_all", BSMAllFunction, {}, BSMAllType());
	ScalarFunctionSet iv(FinanceFunctionName("fin_bsm_implied_vol"));
	AddOverload(iv, {varchar, number, number, number, number, number, number, number, number, bigint}, number,
	            BSMImpliedVolFunction);
	AddOverload(iv, {OptionSpecType(), number}, number, BSMImpliedVolFunction);
	FinanceRegisterFunction(loader, std::move(iv));
	AddScalar(loader, "fin_bsm_strike_from_delta", {varchar, number, number, number, number, number, number}, number,
	          BSMStrikeFromDeltaFunction);
	RegisterOptionFunction(loader, "fin_bsm_prob_itm", BSMProbITMFunction);
	RegisterOptionFunction(loader, "fin_bsm_prob_touch", BSMProbTouchFunction);
	RegisterOptionFunction(loader, "fin_bsm_elasticity", BSMElasticityFunction);
	RegisterOptionFunction(loader, "fin_bsm_vanna", BSMHigherGreekScalar(HigherGreek::VANNA));
	RegisterOptionFunction(loader, "fin_bsm_vomma", BSMHigherGreekScalar(HigherGreek::VOMMA));
	RegisterOptionFunction(loader, "fin_bsm_speed", BSMHigherGreekScalar(HigherGreek::SPEED));
	RegisterOptionFunction(loader, "fin_bsm_zomma", BSMHigherGreekScalar(HigherGreek::ZOMMA));
	RegisterOptionFunction(loader, "fin_bsm_ultima", BSMHigherGreekScalar(HigherGreek::ULTIMA));
	RegisterOptionFunction(loader, "fin_bsm_charm", BSMHigherGreekScalar(HigherGreek::CHARM));
	RegisterOptionFunction(loader, "fin_bsm_color", BSMHigherGreekScalar(HigherGreek::COLOR));
	AddDateScalar(loader, "fin_bsm_price_dates", {varchar, number, number, date, date, number, number, number, varchar}, number,
	                 BSMPriceDatesFunction);
	AddScalar(loader, "fin_black76_price", {varchar, number, number, number, number, number}, number,
	          Black76PriceFunction);
	AddScalar(loader, "fin_black76_greeks", {varchar, number, number, number, number, number}, GreeksType(),
	          Black76GreeksFunction);
	AddScalar(loader, "fin_black76_implied_vol", {varchar, number, number, number, number, number, number, number},
	          number, Black76ImpliedVolFunction);
	AddScalar(loader, "fin_bachelier_price", {varchar, number, number, number, number, number}, number,
	          BachelierPriceFunction);
	AddScalar(loader, "fin_bachelier_greeks", {varchar, number, number, number, number, number}, GreeksType(),
	          BachelierGreeksFunction);
	ScalarFunctionSet bach_iv(FinanceFunctionName("fin_bachelier_implied_vol"));
	AddOverload(bach_iv, {varchar, number, number, number, number, number}, number, BachelierImpliedVolFunction);
	AddOverload(bach_iv, {varchar, number, number, number, number, number, number}, number,
	            BachelierImpliedVolFunction);
	AddOverload(bach_iv, {varchar, number, number, number, number, number, number, number}, number,
	            BachelierImpliedVolFunction);
	FinanceRegisterFunction(loader, std::move(bach_iv));
	AddScalar(loader, "fin_binomial_price",
	          {varchar, number, number, number, number, number, number, bigint, varchar, varchar}, number,
	          BinomialPriceFunction);
	RegisterOptionFunction(loader, "fin_american_price", AmericanPriceFunction);
	RegisterOptionFunction(loader, "fin_american_greeks", AmericanGreeksFunction, {}, GreeksType());
	RegisterOptionFunction(loader, "fin_american_all", AmericanAllFunction, {}, AmericanAllType());
	ScalarFunctionSet american_iv(FinanceFunctionName("fin_american_implied_vol"));
	AddOverload(american_iv, {varchar, number, number, number, number, number, number}, number,
	            AmericanImpliedVolFunction);
	AddOverload(american_iv, {OptionSpecType(), number}, number, AmericanImpliedVolFunction);
	FinanceRegisterFunction(loader, std::move(american_iv));
	RegisterOptionFunction(loader, "fin_digital_price", DigitalPriceFunction, {number});
	RegisterOptionFunction(loader, "fin_asset_or_nothing_price", AssetOrNothingPriceFunction);
	RegisterOptionFunction(loader, "fin_asian_geometric_price", AsianGeometricPriceFunction);
	ScalarFunctionSet barrier(FinanceFunctionName("fin_barrier_price"));
	AddOverload(barrier, {varchar, varchar, number, number, number, number, number, number}, number,
	            BarrierPriceFunction);
	AddOverload(barrier, {varchar, varchar, number, number, number, number, number, number, number, number}, number,
	            BarrierPriceFunction);
	FinanceRegisterFunction(loader, std::move(barrier));
	AddScalar(loader, "fin_barrier_discrete_level", {number, number, number, number}, number,
	          BarrierDiscreteLevelFunction);
	RegisterOptionFunction(loader, "fin_asian_price", AsianPriceFunction, {bigint});
	AddScalar(loader, "fin_lookback_floating_price", {varchar, number, number, number, number, number, number}, number,
	          LookbackFloatingPriceFunction);
	AddScalar(loader, "fin_lookback_fixed_price", {varchar, number, number, number, number, number, number, number},
	          number, LookbackFixedPriceFunction);
	AddScalar(loader, "fin_spread_option_price",
	          {varchar, number, number, number, number, number, number, number, number}, number,
	          SpreadOptionPriceFunction);
	AddScalar(loader, "fin_double_barrier_price",
	          {varchar, varchar, number, number, number, number, number, number, number, number}, number,
	          DoubleBarrierPriceFunction);
	AddScalar(loader, "fin_heston_price",
	          {varchar, number, number, number, number, number, number, number, number, number, number}, number,
	          HestonPriceFunction);
	AddScalar(loader, "fin_sabr_vol", {number, number, number, number, number, number, number, number}, number,
	          SABRVolFunction);
	AddScalar(loader, "fin_svi_total_variance", {number, number, number, number, number, number}, number,
	          SviTotalVarianceFunction);
	AddScalar(loader, "fin_svi_vol", {number, number, number, number, number, number, number}, number, SviVolFunction);

	{
		// Price transforms and microstructure scalars: standard NULL propagation.
		auto add_market = [&](const char *name, idx_t arity, scalar_function_t func) {
			vector<LogicalType> arguments(arity, number);
			ScalarFunction function(FinanceFunctionName(name), std::move(arguments), number, std::move(func));
			FinanceRegisterFunction(loader, std::move(function));
		};
		add_market("fin_avg_price", 4, MarketScalarFunction<AvgPriceOp, 4>);
		add_market("fin_typ_price", 3, MarketScalarFunction<TypPriceOp, 3>);
		add_market("fin_median_price", 2, MarketScalarFunction<MedianPriceOp, 2>);
		add_market("fin_weighted_close", 3, MarketScalarFunction<WeightedCloseOp, 3>);
		add_market("fin_bop", 4, MarketScalarFunction<BalanceOfPowerOp, 4>);
		add_market("fin_mid", 2, MarketScalarFunction<MidOp, 2>);
		add_market("fin_spread", 2, MarketScalarFunction<SpreadOp, 2>);
		add_market("fin_spread_bps", 2, MarketScalarFunction<SpreadBpsOp, 2>);
		add_market("fin_microprice", 4, MarketScalarFunction<MicropriceOp, 4>);
		add_market("fin_order_imbalance", 2, MarketScalarFunction<ImbalanceOp, 2>);
		add_market("fin_queue_imbalance", 2, MarketScalarFunction<ImbalanceOp, 2>);
		add_market("fin_slippage_bps", 3, MarketScalarFunction<SlippageBpsOp, 3>);
		add_market("fin_effective_spread_bps", 3, MarketScalarFunction<EffectiveSpreadBpsOp, 3>);
		add_market("fin_realized_spread_bps", 4, MarketScalarFunction<RealizedSpreadBpsOp, 4>);
		add_market("fin_price_impact_bps", 3, MarketScalarFunction<PriceImpactBpsOp, 3>);
		AddScalar(loader, "fin_book_sweep", {numbers, numbers, number},
		          FinanceStructType({{"avg_price", LogicalTypeId::DOUBLE},
		                             {"last_price", LogicalTypeId::DOUBLE},
		                             {"filled", LogicalTypeId::DOUBLE}}),
		          BookSweepFunction);
		AddScalar(loader, "fin_value_area", {VolumeProfileType(), number},
		          FinanceStructType({{"poc", LogicalTypeId::DOUBLE},
		                             {"low", LogicalTypeId::DOUBLE},
		                             {"high", LogicalTypeId::DOUBLE},
		                             {"share", LogicalTypeId::DOUBLE}}),
		          ValueAreaFunction);
		// The previous price may be NULL (tick test unavailable).
		ScalarFunction trade_sign(FinanceFunctionName("fin_trade_sign"), {number, number, number, number, varchar}, number,
		                          TradeSignFunction);
		trade_sign.SetNullHandling(FunctionNullHandling::SPECIAL_HANDLING);
		trade_sign.SetBindCallback(BindTradeSign);
		FinanceRegisterFunction(loader, std::move(trade_sign));
	}

	AddScalar(loader, "finance_vector_multiply_internal", {numbers, numbers}, numbers,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { BinaryListFunction(args, state, result, BinaryListOp::MULTIPLY); });
	AddScalar(loader, "fin_dot", {numbers, numbers}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { BinaryListFunction(args, state, result, BinaryListOp::DOT); });
	AddScalar(loader, "fin_vector_sum", {numbers}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { ListScalarFunction(args, state, result, ListOp::SUM); });
	AddScalar(loader, "fin_vector_mean", {numbers}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { ListScalarFunction(args, state, result, ListOp::MEAN); });
	AddScalar(loader, "fin_vector_scale", {numbers, number}, numbers,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { ListScalarFunction(args, state, result, ListOp::SCALE); });
	AddScalar(loader, "fin_vector_add", {numbers, numbers}, numbers,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { BinaryListFunction(args, state, result, BinaryListOp::ADD); });
	AddScalar(loader, "fin_vector_sub", {numbers, numbers}, numbers,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { BinaryListFunction(args, state, result, BinaryListOp::SUB); });
	AddScalar(loader, "fin_vector_normalize_sum", {numbers}, numbers,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { ListScalarFunction(args, state, result, ListOp::NORMALIZE); });
	AddScalar(loader, "fin_turnover", {numbers, numbers}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { BinaryListFunction(args, state, result, BinaryListOp::TURNOVER); });
	AddScalar(loader, "fin_equal_weights", {bigint}, numbers, EqualWeightsFunction);
	AddScalar(loader, "fin_inverse_vol_weights", {numbers}, numbers,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { ListScalarFunction(args, state, result, ListOp::INVERSE_VOL); });
	child_list_t<LogicalType> shape_children;
	shape_children.emplace_back("rows", bigint);
	shape_children.emplace_back("cols", bigint);
	AddScalar(loader, "fin_matrix_shape", {matrix}, LogicalType::STRUCT(std::move(shape_children)),
	          MatrixShapeFunction);
	AddScalar(loader, "fin_matrix_transpose", {matrix}, matrix,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { MatrixNestedFunction(args, state, result, MatrixOp::TRANSPOSE); });
	AddScalar(loader, "fin_matrix_vecmul", {matrix, numbers}, numbers, MatrixVecMulFunction);
	AddScalar(loader, "fin_matrix_mul", {matrix, matrix}, matrix, MatrixMulFunction);
	AddScalar(loader, "fin_matrix_cholesky", {matrix}, matrix,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { MatrixNestedFunction(args, state, result, MatrixOp::CHOLESKY); });
	AddScalar(loader, "fin_matrix_is_psd", {matrix, number}, boolean, MatrixIsPsdFunction);
	AddScalar(loader, "fin_nearest_psd", {matrix, varchar}, matrix,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { MatrixNestedFunction(args, state, result, MatrixOp::NEAREST_PSD); });
	AddScalar(loader, "fin_portfolio_return", {numbers, numbers}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { BinaryListFunction(args, state, result, BinaryListOp::DOT); });
	AddScalar(loader, "fin_portfolio_expected_return", {numbers, numbers}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { BinaryListFunction(args, state, result, BinaryListOp::DOT); });
	AddScalar(loader, "fin_portfolio_variance", {numbers, matrix}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { PortfolioScalarFunction(args, state, result, PortfolioOp::VARIANCE); });
	AddScalar(loader, "fin_portfolio_vol", {numbers, matrix}, number,
	          [](DataChunk &args, ExpressionState &state, Vector &result) { PortfolioScalarFunction(args, state, result, PortfolioOp::VOL); });
	AddScalar(loader, "fin_portfolio_sharpe", {numbers, numbers, matrix, number}, number,
	          PortfolioSharpeFunction);
	RegisterPortfolioOptimizerScalars(loader);
	RegisterPortfolioAnalyticsScalars(loader);

	AddScalar(loader, "fin_validate_ohlc", {number, number, number, number}, ValidationType(), ValidateOhlcFunction);
	AddScalar(loader, "fin_validate_return", {number, number}, boolean, ValidateReturnFunction);
	AddScalar(loader, "fin_is_finite", {number}, boolean, IsFiniteFunction);
	// Maps NaN and infinity to NULL. Aggregate macros wrap a single aggregate in it instead of a separate
	// bool_or guard, which lets DuckDB also run them as window functions.
	AddScalar(loader, "finance_finite_internal", {number}, number,
	          [](DataChunk &args, ExpressionState &, Vector &result) {
		          ExecuteDouble(args, result, [](const PreparedInputs &input, idx_t row) { return input.GetDouble(0, row); });
	          });
	AddScalar(loader, "fin_is_price", {number, boolean}, boolean, IsPriceFunction);
	AddScalar(loader, "fin_is_rate", {number, boolean}, boolean, IsRateFunction);
	AddScalar(loader, "fin_is_vol", {number}, boolean, IsVolFunction);
	AddScalar(loader, "fin_is_outlier_zscore", {number, number, number, number}, boolean, IsOutlierZScoreFunction);
	AddScalar(loader, "fin_parse_option_kind", {varchar}, varchar, ParseOptionKindFunction);
	AddScalar(loader, "fin_parse_exercise_style", {varchar}, varchar, ParseExerciseStyleFunction);
	AddScalar(loader, "fin_parse_day_count", {varchar}, varchar, ParseDayCountFunction);
	AddScalar(loader, "fin_parse_compounding", {varchar}, varchar, ParseCompoundingFunction);
	AddScalar(loader, "fin_parse_return_method", {varchar}, varchar, ParseReturnMethodFunction);
	AddScalar(loader, "fin_normalize_currency", {varchar}, varchar, NormalizeCurrencyFunction);
	AddDateScalar(loader, "fin_is_business_day", {date, varchar}, boolean, BusinessDayFunction);
	ScalarFunctionSet next_bd(FinanceFunctionName("fin_next_business_day"));
	AddDateOverloads(next_bd, {date, bigint}, date,
	                 [](DataChunk &args, ExpressionState &state, Vector &result) { NextPrevBusinessDayFunction(args, state, result, 1); });
	AddDateOverloads(next_bd, {date, varchar, bigint}, date,
	                 [](DataChunk &args, ExpressionState &state, Vector &result) { NextPrevBusinessDayFunction(args, state, result, 1); });
	FinanceRegisterFunction(loader, std::move(next_bd));
	ScalarFunctionSet prev_bd(FinanceFunctionName("fin_prev_business_day"));
	AddDateOverloads(prev_bd, {date, bigint}, date,
	                 [](DataChunk &args, ExpressionState &state, Vector &result) { NextPrevBusinessDayFunction(args, state, result, -1); });
	AddDateOverloads(prev_bd, {date, varchar, bigint}, date,
	                 [](DataChunk &args, ExpressionState &state, Vector &result) { NextPrevBusinessDayFunction(args, state, result, -1); });
	FinanceRegisterFunction(loader, std::move(prev_bd));
	AddDateScalar(loader, "fin_business_days_between", {date, date, varchar}, bigint, BusinessDaysBetweenFunction);
	ScalarFunctionSet session_date(FinanceFunctionName("fin_session_date"));
	AddInstantOverloads(session_date, {timestamp, varchar}, date, SessionDateFunction);
	AddOverload(session_date, {timestamp, varchar, varchar}, date, SessionDateFunction);
	FinanceRegisterFunction(loader, std::move(session_date));
	ScalarFunctionSet regular_session(FinanceFunctionName("fin_is_regular_session"));
	AddInstantOverloads(regular_session, {timestamp, varchar}, boolean, RegularSessionFunction);
	AddOverload(regular_session, {timestamp, varchar, varchar}, boolean, RegularSessionFunction);
	FinanceRegisterFunction(loader, std::move(regular_session));
}
