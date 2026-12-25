//===--------------------------------------------------------------------===//
// Annuities and loans
//===--------------------------------------------------------------------===//

//! Longest amortization schedule that is listed payment by payment.
constexpr double MAX_LISTED_PAYMENTS = 100000.0;

//! Present value of 1 paid at the end of each of n periods, (1 - (1 + r)^-n) / r, and its derivative in r.
struct AnnuityFactor {
	double value;
	double derivative;
	//! (1 + r)^-n
	double discount;

	AnnuityFactor(double rate, double periods) {
		double exponent = -periods * std::log1p(rate);
		discount = std::exp(exponent);
		if (std::fabs(rate) * std::max(1.0, periods) < 1e-5) {
			// Both quotients lose their digits next to a zero rate.
			value = rate == 0.0 ? periods : -std::expm1(exponent) / rate;
			derivative = periods * (periods + 1.0) * (-0.5 + (periods + 2.0) * rate / 3.0);
			return;
		}
		value = -std::expm1(exponent) / rate;
		derivative = (periods * discount / (1.0 + rate) - value) / rate;
	}
};

static bool ValidPeriodRate(double rate) {
	return IsFinite(rate) && rate > -1.0;
}

//! (rate, payment, present_value[, future_value[, timing]]), spreadsheet NPER.
static void AnnuityPeriodsFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ConfigArg<AnnuityTiming> timing(args, 4, ParseAnnuityTiming, AnnuityTiming::END);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		double rate = input.GetDouble(0, row);
		double payment = input.GetDouble(1, row);
		double pv = input.GetDouble(2, row);
		double fv = args.ColumnCount() >= 4 ? input.GetDouble(3, row) : 0.0;
		bool due = timing.Get(input, row) == AnnuityTiming::BEGIN;
		if (!ValidPeriodRate(rate) || !IsFinite(payment) || !IsFinite(pv) || !IsFinite(fv)) {
			return FIN_NAN;
		}
		double periods;
		if (rate == 0.0) {
			periods = -(pv + fv) / payment;
		} else {
			double level = due ? payment * (1.0 + rate) : payment;
			// The balance moves from pv * r + level to level - fv * r at the growth rate.
			periods = std::log1p(-rate * (pv + fv) / (level + pv * rate)) / std::log1p(rate);
		}
		return periods >= 0.0 ? periods : FIN_NAN;
	});
}

//! (periods, payment, present_value[, future_value[, timing]]), spreadsheet RATE.
static void AnnuityRateFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ConfigArg<AnnuityTiming> timing(args, 4, ParseAnnuityTiming, AnnuityTiming::END);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		double periods = input.GetDouble(0, row);
		double payment = input.GetDouble(1, row);
		double pv = input.GetDouble(2, row);
		double fv = args.ColumnCount() >= 4 ? input.GetDouble(3, row) : 0.0;
		double due = timing.Get(input, row) == AnnuityTiming::BEGIN ? 1.0 : 0.0;
		if (!IsFinite(periods) || !(periods > 0.0) || !IsFinite(payment) || !IsFinite(pv) || !IsFinite(fv)) {
			return FIN_NAN;
		}
		auto scale = std::max(std::fabs(pv), std::max(std::fabs(fv), std::fabs(payment)));
		if (!(scale > 0.0)) {
			return FIN_NAN;
		}
		payment /= scale;
		pv /= scale;
		fv /= scale;
		return SolveRate(
		    [&](double rate) {
			    AnnuityFactor factor(rate, periods);
			    double level = payment * (1.0 + rate * due);
			    double value = pv + level * factor.value + fv * factor.discount;
			    double derivative = payment * due * factor.value + level * factor.derivative -
			                        periods * fv * factor.discount / (1.0 + rate);
			    double gross = std::fabs(pv) + std::fabs(level * factor.value) + std::fabs(fv * factor.discount);
			    return RateEvaluation {value, derivative, gross};
		    },
		    0.01);
	});
}

//! (rate, periods, payment[, future_value[, timing]]), spreadsheet PV.
static void AnnuityPresentValueFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ConfigArg<AnnuityTiming> timing(args, 4, ParseAnnuityTiming, AnnuityTiming::END);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		double rate = input.GetDouble(0, row);
		double periods = input.GetDouble(1, row);
		double fv = args.ColumnCount() >= 4 ? input.GetDouble(3, row) : 0.0;
		double due = timing.Get(input, row) == AnnuityTiming::BEGIN ? 1.0 : 0.0;
		if (!ValidPeriodRate(rate) || !IsFinite(periods) || !(periods > 0.0)) {
			return FIN_NAN;
		}
		AnnuityFactor factor(rate, periods);
		return -(input.GetDouble(2, row) * (1.0 + rate * due) * factor.value + fv * factor.discount);
	});
}

//! A loan repaid with level payments at the end of each period, down to an optional balloon.
struct LevelLoan {
	double principal;
	double rate;
	double periods;
	double balloon;
	double payment;

	bool Init(double principal_p, double rate_p, double periods_p, double balloon_p) {
		principal = principal_p;
		rate = rate_p;
		periods = periods_p;
		balloon = balloon_p;
		if (!IsFinite(principal) || !ValidPeriodRate(rate) || !IsFinite(balloon) || !(periods >= 1.0) ||
		    !(periods <= 1e15)) {
			return false;
		}
		AnnuityFactor factor(rate, periods);
		payment = (principal - balloon * factor.discount) / factor.value;
		return IsFinite(payment);
	}

	//! Balance after `paid` payments: the value of the payments that remain.
	double Balance(double paid) const {
		if (paid == 0.0) {
			return principal;
		}
		if (paid == periods) {
			return balloon;
		}
		AnnuityFactor factor(rate, periods - paid);
		return payment * factor.value + balloon * factor.discount;
	}
};

//! (principal, rate, periods, period[, balloon])
static void LoanBalanceFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		auto periods = double(input.GetInteger(2, row));
		auto paid = double(input.GetInteger(3, row));
		LevelLoan loan;
		if (!loan.Init(input.GetDouble(0, row), input.GetDouble(1, row), periods,
		               args.ColumnCount() >= 5 ? input.GetDouble(4, row) : 0.0) ||
		    paid < 0.0 || paid > periods) {
			return FIN_NAN;
		}
		return loan.Balance(paid);
	});
}

static LogicalType LoanScheduleType() {
	return LogicalType::LIST(FinanceStructType({{"period", LogicalTypeId::BIGINT},
	                                            {"payment", LogicalTypeId::DOUBLE},
	                                            {"interest", LogicalTypeId::DOUBLE},
	                                            {"principal", LogicalTypeId::DOUBLE},
	                                            {"balance", LogicalTypeId::DOUBLE}}));
}

//! (principal, rate, periods[, balloon])
static void LoanScheduleFunction(DataChunk &args, ExpressionState &, Vector &result) {
	auto constant = AllInputsConstant(args);
	SetResultVectorType(result, constant);
	auto entries = GetResultData<list_entry_t>(result, constant);
	PreparedInputs input(args);
	idx_t offset = 0;
	auto row_count = constant && args.size() > 0 ? idx_t(1) : args.size();
	for (idx_t row = 0; row < row_count; row++) {
		entries[row] = list_entry_t(offset, 0);
		LevelLoan loan;
		if (input.HasNull(row) ||
		    !loan.Init(input.GetDouble(0, row), input.GetDouble(1, row), double(input.GetInteger(2, row)),
		               args.ColumnCount() >= 4 ? input.GetDouble(3, row) : 0.0) ||
		    loan.periods > MAX_LISTED_PAYMENTS) {
			SetResultNull(result, row, args.size(), constant);
			continue;
		}
		auto count = idx_t(loan.periods);
		ListVector::Reserve(result, offset + count);
		auto &children = StructVector::GetEntries(ListVector::GetChildMutable(result));
		auto period = FlatVector::GetDataMutable<int64_t>(children[0]) + offset;
		auto payment = FlatVector::GetDataMutable<double>(children[1]) + offset;
		auto interest = FlatVector::GetDataMutable<double>(children[2]) + offset;
		auto principal = FlatVector::GetDataMutable<double>(children[3]) + offset;
		auto balance = FlatVector::GetDataMutable<double>(children[4]) + offset;
		double open = loan.principal;
		for (idx_t i = 0; i < count; i++) {
			double close = loan.Balance(double(i + 1));
			period[i] = int64_t(i + 1);
			interest[i] = open * loan.rate;
			principal[i] = open - close;
			payment[i] = loan.payment;
			balance[i] = close;
			open = close;
		}
		entries[row] = list_entry_t(offset, count);
		offset += count;
	}
	ListVector::SetListSize(result, offset);
}

//===--------------------------------------------------------------------===//
// Company valuation and deals
//===--------------------------------------------------------------------===//

static LogicalType DCFType() {
	return FinanceStructType({{"enterprise_value", LogicalTypeId::DOUBLE},
	                          {"equity_value", LogicalTypeId::DOUBLE},
	                          {"pv_cashflows", LogicalTypeId::DOUBLE},
	                          {"terminal_value", LogicalTypeId::DOUBLE},
	                          {"pv_terminal_value", LogicalTypeId::DOUBLE}});
}

//! (cashflows, discount_rate[, terminal_growth[, terminal_value[, net_debt[, mid_year]]]]). A NULL growth rate or
//! terminal value means that it is not given.
static void DCFFunction(DataChunk &args, ExpressionState &, Vector &result) {
	constexpr idx_t FIELDS = 5;
	auto constant = AllInputsConstant(args);
	SetResultVectorType(result, constant);
	PreparedInputs input(args);
	DoubleListArg cashflows(args, input, 0);
	auto &children = StructVector::GetEntries(result);
	array<double *, FIELDS> out;
	for (idx_t i = 0; i < FIELDS; i++) {
		out[i] = FlatVector::GetDataMutable<double>(children[i]);
	}
	auto columns = args.ColumnCount();
	auto given = [&](idx_t column, idx_t row) { return columns > column && !input.IsNull(column, row); };
	auto missing = [&](idx_t column, idx_t row) { return columns > column && input.IsNull(column, row); };
	auto evaluate = [&](idx_t row, array<double, FIELDS> &v) {
		if (input.IsNull(0, row) || input.IsNull(1, row) || missing(4, row) || missing(5, row)) {
			return false;
		}
		if (given(2, row) && given(3, row)) {
			throw InvalidInputException("give either terminal_growth or terminal_value, not both");
		}
		auto entry = cashflows.Entry(input, row);
		double rate = input.GetDouble(1, row);
		if (entry.length == 0 || cashflows.HasNullElement(entry) || !ValidPeriodRate(rate)) {
			return false;
		}
		bool mid_year = columns > 5 && input.GetBool(5, row);
		double log_growth = std::log1p(rate);
		double shift = mid_year ? 0.5 : 0.0;
		CompensatedAccumulator total;
		for (idx_t i = 0; i < entry.length; i++) {
			total.Add(cashflows.values[entry.offset + i] * std::exp(-log_growth * (double(i + 1) - shift)));
		}
		double terminal = 0.0;
		double terminal_time = double(entry.length);
		if (given(2, row)) {
			double growth = input.GetDouble(2, row);
			if (!(growth > -1.0) || !(rate > growth)) {
				return false;
			}
			terminal = cashflows.values[entry.offset + entry.length - 1] * (1.0 + growth) / (rate - growth);
			// The perpetuity's own cash flows also arrive mid-year.
			terminal_time -= shift;
		} else if (given(3, row)) {
			terminal = input.GetDouble(3, row);
		}
		double pv_terminal = terminal * std::exp(-log_growth * terminal_time);
		double net_debt = columns > 4 ? input.GetDouble(4, row) : 0.0;
		double enterprise = total.Value() + pv_terminal;
		v = {enterprise, enterprise - net_debt, total.Value(), terminal, pv_terminal};
		return std::all_of(v.begin(), v.end(), [](double value) { return IsFinite(value); });
	};
	auto row_count = constant && args.size() > 0 ? idx_t(1) : args.size();
	for (idx_t row = 0; row < row_count; row++) {
		array<double, FIELDS> values;
		if (!evaluate(row, values)) {
			SetResultNull(result, row, args.size(), constant);
			continue;
		}
		for (idx_t i = 0; i < FIELDS; i++) {
			out[i][row] = values[i];
		}
	}
}

//! (equity_value, debt_value, cost_of_equity, cost_of_debt[, tax_rate])
static void WACCFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		double equity = input.GetDouble(0, row);
		double debt = input.GetDouble(1, row);
		double tax = args.ColumnCount() >= 5 ? input.GetDouble(4, row) : 0.0;
		if (!(equity >= 0.0) || !(debt >= 0.0) || !(equity + debt > 0.0)) {
			return FIN_NAN;
		}
		double weight = equity / (equity + debt);
		return weight * input.GetDouble(2, row) + (1.0 - weight) * input.GetDouble(3, row) * (1.0 - tax);
	});
}

//! Hamada: (beta, debt_to_equity[, tax_rate])
template <bool RELEVER>
static void LeverBetaFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		double leverage = input.GetDouble(1, row);
		double tax = args.ColumnCount() >= 3 ? input.GetDouble(2, row) : 0.0;
		double factor = 1.0 + (1.0 - tax) * leverage;
		if (!IsFinite(leverage) || !(leverage >= 0.0) || !IsFinite(factor) || !(factor > 0.0)) {
			return FIN_NAN;
		}
		return RELEVER ? input.GetDouble(0, row) * factor : input.GetDouble(0, row) / factor;
	});
}

//! Treasury stock method: (basic_shares, share_price, units, strikes)
static void DilutedSharesFunction(DataChunk &args, ExpressionState &, Vector &result) {
	PreparedInputs lists(args);
	DoubleListArg units(args, lists, 2);
	DoubleListArg strikes(args, lists, 3);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		double basic = input.GetDouble(0, row);
		double price = input.GetDouble(1, row);
		auto unit_entry = units.Entry(input, row);
		auto strike_entry = strikes.Entry(input, row);
		if (!(basic >= 0.0) || !IsFinite(price) || !(price > 0.0) || unit_entry.length != strike_entry.length ||
		    units.HasNullElement(unit_entry) || strikes.HasNullElement(strike_entry)) {
			return FIN_NAN;
		}
		CompensatedAccumulator total;
		total.Add(basic);
		for (idx_t i = 0; i < unit_entry.length; i++) {
			double count = units.values[unit_entry.offset + i];
			double strike = strikes.values[strike_entry.offset + i];
			if (!(count >= 0.0) || !(strike >= 0.0)) {
				return FIN_NAN;
			}
			if (strike < price) {
				total.Add(count * ((price - strike) / price));
			}
		}
		return total.Value();
	});
}

static LogicalType AccretionType() {
	return FinanceStructType({{"standalone_eps", LogicalTypeId::DOUBLE},
	                          {"pro_forma_eps", LogicalTypeId::DOUBLE},
	                          {"accretion", LogicalTypeId::DOUBLE},
	                          {"accretion_pct", LogicalTypeId::DOUBLE},
	                          {"breakeven_adjustment", LogicalTypeId::DOUBLE}});
}

//! (acquirer_net_income, acquirer_shares, target_net_income, new_shares[, after_tax_adjustment])
static void AccretionDilutionFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteStructRows<5>(args, result, [&](const PreparedInputs &input, idx_t row, array<double, 5> &v) {
		double income = input.GetDouble(0, row);
		double shares = input.GetDouble(1, row);
		double target = input.GetDouble(2, row);
		double issued = input.GetDouble(3, row);
		double adjustment = args.ColumnCount() >= 5 ? input.GetDouble(4, row) : 0.0;
		if (!(shares > 0.0) || !(issued >= 0.0) || income == 0.0) {
			return false;
		}
		double standalone = income / shares;
		double pro_forma = (income + target + adjustment) / (shares + issued);
		double accretion = pro_forma - standalone;
		v = {standalone, pro_forma, accretion, accretion / std::fabs(standalone), standalone * issued - target};
		return true;
	});
}

//===--------------------------------------------------------------------===//
// Credit
//===--------------------------------------------------------------------===//

//! Merton (1974): equity is a call on the assets, struck at the debt due in t years.
struct MertonFirm {
	double equity;
	double equity_vol;
	double discounted_debt;
	double sqrt_t;

	double assets = 0.0;
	double d1 = 0.0;
	double d2 = 0.0;

	//! Solves the asset value for a given asset volatility and returns assets * N(d1) * vol / equity - equity_vol.
	double Evaluate(double asset_vol) {
		double stddev = asset_vol * sqrt_t;
		// The call is convex and increasing in the assets, and assets = equity + debt overstates it: Newton descends.
		assets = equity + discounted_debt;
		for (idx_t i = 0; i < 100; i++) {
			SetMoneyness(stddev);
			double call = assets * NormCDF(d1) - discounted_debt * NormCDF(d2);
			double step = (call - equity) / NormCDF(d1);
			if (!(std::fabs(step) > 1e-15 * assets)) {
				break;
			}
			assets -= step;
		}
		SetMoneyness(stddev);
		return assets / equity * NormCDF(d1) * asset_vol - equity_vol;
	}

	void SetMoneyness(double stddev) {
		d1 = LogRatio(assets, discounted_debt) / stddev + 0.5 * stddev;
		d2 = d1 - stddev;
	}
};

static LogicalType MertonType() {
	return FinanceStructType({{"asset_value", LogicalTypeId::DOUBLE},
	                          {"asset_vol", LogicalTypeId::DOUBLE},
	                          {"distance_to_default", LogicalTypeId::DOUBLE},
	                          {"default_probability", LogicalTypeId::DOUBLE},
	                          {"credit_spread", LogicalTypeId::DOUBLE}});
}

//! (equity_value, equity_vol, debt, rate[, t])
static void MertonCreditFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteStructRows<5>(args, result, [&](const PreparedInputs &input, idx_t row, array<double, 5> &v) {
		double debt = input.GetDouble(2, row);
		double rate = input.GetDouble(3, row);
		double t = args.ColumnCount() >= 5 ? input.GetDouble(4, row) : 1.0;
		MertonFirm firm;
		firm.equity = input.GetDouble(0, row);
		firm.equity_vol = input.GetDouble(1, row);
		firm.discounted_debt = debt * std::exp(-rate * t);
		firm.sqrt_t = std::sqrt(t);
		if (!IsFinite(firm.equity) || !(firm.equity > 0.0) || !IsFinite(firm.equity_vol) || !(firm.equity_vol > 0.0) ||
		    !IsFinite(t) || !(t > 0.0) || !IsFinite(firm.discounted_debt) || !(firm.discounted_debt > 0.0)) {
			return false;
		}
		// N(d1) * assets >= equity, so the equity volatility is an upper bound. The assets are worth at most equity
		// plus debt, so the de-levered volatility is a lower bound. False position with the Illinois step.
		double lo = firm.equity_vol * (firm.equity / (firm.equity + firm.discounted_debt));
		double hi = firm.equity_vol;
		double flo = firm.Evaluate(lo);
		double fhi = firm.Evaluate(hi);
		double vol = flo >= 0.0 ? lo : hi;
		if (flo < 0.0 && fhi > 0.0) {
			int side = 0;
			for (idx_t i = 0; i < 200; i++) {
				vol = (lo * fhi - hi * flo) / (fhi - flo);
				if (!(vol > lo && vol < hi)) {
					vol = 0.5 * (lo + hi);
				}
				double value = firm.Evaluate(vol);
				if (std::fabs(value) <= 1e-14 * firm.equity_vol || hi - lo <= 1e-15 * hi) {
					break;
				}
				if (value < 0.0) {
					lo = vol;
					flo = value;
					fhi *= side == -1 ? 0.5 : 1.0;
					side = -1;
				} else {
					hi = vol;
					fhi = value;
					flo *= side == 1 ? 0.5 : 1.0;
					side = 1;
				}
			}
		}
		firm.Evaluate(vol);
		double default_probability = NormCDF(-firm.d2);
		// Log of the debt value over its riskless value, from whichever side keeps the digits.
		double recovered = firm.assets / firm.discounted_debt * NormCDF(-firm.d1);
		double log_ratio = default_probability < 0.5 ? std::log1p(recovered - default_probability)
		                                             : std::log(recovered + NormCDF(firm.d2));
		v = {firm.assets, vol, firm.d2, default_probability, std::max(0.0, -log_ratio / t)};
		return true;
	});
}

//! Constant hazard rate from a credit spread: (spread, t[, recovery])
static void DefaultProbabilityFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		double spread = input.GetDouble(0, row);
		double t = input.GetDouble(1, row);
		double recovery = args.ColumnCount() >= 3 ? input.GetDouble(2, row) : 0.4;
		if (!IsFinite(spread) || !(spread >= 0.0) || !IsFinite(t) || !(t >= 0.0) || !(recovery >= 0.0) ||
		    !(recovery < 1.0)) {
			return FIN_NAN;
		}
		return -std::expm1(-spread * t / (1.0 - recovery));
	});
}

enum class AltmanModel : uint8_t { MANUFACTURER, PRIVATE, NON_MANUFACTURER };

static AltmanModel ParseAltmanModel(const string &model) {
	auto normalized = NormalizeCompact(model);
	if (normalized == "public" || normalized == "z" || normalized == "original") {
		return AltmanModel::MANUFACTURER;
	}
	if (normalized == "private" || normalized == "z'") {
		return AltmanModel::PRIVATE;
	}
	if (normalized == "nonmanufacturing" || normalized == "nonmanufacturer" || normalized == "z''" ||
	    normalized == "service") {
		return AltmanModel::NON_MANUFACTURER;
	}
	throw InvalidInputException("unknown Altman model '%s'; expected 'public', 'private', or 'non-manufacturing'",
	                            model);
}

//! (working_capital, retained_earnings, ebit, equity_value, sales, total_assets, total_liabilities[, model])
static void AltmanZFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ConfigArg<AltmanModel> model(args, 7, ParseAltmanModel, AltmanModel::MANUFACTURER);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		double assets = input.GetDouble(5, row);
		double liabilities = input.GetDouble(6, row);
		if (!(assets > 0.0) || !(liabilities > 0.0) || !IsFinite(assets) || !IsFinite(liabilities)) {
			return FIN_NAN;
		}
		double x1 = input.GetDouble(0, row) / assets;
		double x2 = input.GetDouble(1, row) / assets;
		double x3 = input.GetDouble(2, row) / assets;
		double x4 = input.GetDouble(3, row) / liabilities;
		double x5 = input.GetDouble(4, row) / assets;
		switch (model.Get(input, row)) {
		case AltmanModel::MANUFACTURER:
			return 1.2 * x1 + 1.4 * x2 + 3.3 * x3 + 0.6 * x4 + 0.999 * x5;
		case AltmanModel::PRIVATE:
			return 0.717 * x1 + 0.847 * x2 + 3.107 * x3 + 0.420 * x4 + 0.998 * x5;
		default:
			return 6.56 * x1 + 3.26 * x2 + 6.72 * x3 + 1.05 * x4;
		}
	});
}
