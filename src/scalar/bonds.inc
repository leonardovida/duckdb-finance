//===--------------------------------------------------------------------===//
// Bonds between calendar dates, and bonds discounted on a zero curve
//===--------------------------------------------------------------------===//

//! Longest coupon schedule that is enumerated payment by payment.
constexpr int64_t MAX_LISTED_COUPONS = 100000;

//! Coupon dates run backward from maturity in whole months. A maturity on the last day of a month keeps every
//! coupon on the last day of its month.
struct CouponSchedule {
	int32_t year;
	int32_t month;
	int32_t day;
	bool end_of_month;
	int64_t months_per_period;

	CouponSchedule(date_t maturity, int64_t frequency) : months_per_period(12 / frequency) {
		Date::Convert(maturity, year, month, day);
		end_of_month = day == Date::MonthDays(year, month);
	}

	//! Coupon date `periods` coupon periods before maturity.
	bool Before(int64_t periods, date_t &result) const {
		int64_t index = int64_t(year) * 12 + (month - 1) - periods * months_per_period;
		int64_t coupon_year = index >= 0 ? index / 12 : (index - 11) / 12;
		auto coupon_month = int32_t(index - coupon_year * 12) + 1;
		auto last_day = Date::MonthDays(int32_t(coupon_year), coupon_month);
		return Date::TryFromDate(int32_t(coupon_year), coupon_month, end_of_month ? last_day : std::min(day, last_day),
		                         result);
	}
};

//! A settlement date placed in the coupon schedule of a bond.
struct BondPosition {
	date_t previous;
	date_t next;
	//! Coupons after settlement, including the one at maturity.
	int64_t coupons;
};

static bool LocateBond(date_t settlement, date_t maturity, int64_t frequency, BondPosition &position) {
	if (!settlement.IsFinite() || !maturity.IsFinite() || settlement >= maturity || frequency < 1 || frequency > 12 ||
	    12 % frequency != 0) {
		return false;
	}
	CouponSchedule schedule(maturity, frequency);
	int32_t year, month, day;
	Date::Convert(settlement, year, month, day);
	int64_t months = (int64_t(schedule.year) - year) * 12 + (schedule.month - month);
	// The coupon in the settlement month or the nearest earlier one is on or before settlement, up to one period.
	int64_t periods = months / schedule.months_per_period;
	date_t previous;
	if (!schedule.Before(periods, previous)) {
		return false;
	}
	while (previous > settlement) {
		if (!schedule.Before(++periods, previous)) {
			return false;
		}
	}
	date_t next;
	while (true) {
		if (periods < 1 || !schedule.Before(periods - 1, next)) {
			return false;
		}
		if (next > settlement) {
			break;
		}
		previous = next;
		periods--;
	}
	position = {previous, next, periods};
	return true;
}

//! Fraction of a coupon period from settlement to the next coupon (DSC / E in spreadsheet terms).
static double FractionToNextCoupon(date_t settlement, const BondPosition &position, int64_t frequency,
                                   DayCount day_count) {
	switch (day_count) {
	case DayCount::ACT_360:
	case DayCount::ACT_365F:
		return double(frequency) * YearFrac(settlement, position.next, day_count);
	case DayCount::ACT_ACT_ISDA:
	case DayCount::ACT_ACT_ICMA:
		return double(position.next.days - settlement.days) / double(position.next.days - position.previous.days);
	default:
		return std::max(0.0, 1.0 - double(frequency) * YearFrac(position.previous, settlement, day_count));
	}
}

//! A regular fixed-coupon bond seen from its settlement date.
struct DatedBond {
	BondPosition position;
	double coupon_rate;
	double frequency;
	double face;
	//! Coupon periods from settlement to the next coupon.
	double fraction;
	double accrued;

	bool Init(double rate, date_t settlement, date_t maturity, int64_t periods_per_year, double face_p,
	          DayCount day_count) {
		if (!IsFinite(rate) || !IsFinite(face_p) || !(face_p > 0.0) ||
		    !LocateBond(settlement, maturity, periods_per_year, position)) {
			return false;
		}
		coupon_rate = rate;
		frequency = double(periods_per_year);
		face = face_p;
		fraction = FractionToNextCoupon(settlement, position, periods_per_year, day_count);
		if (day_count == DayCount::ACT_ACT_ICMA) {
			// The coupon frequency is known here, so it is not inferred from the length of the period.
			accrued = face * rate / frequency * (1.0 - fraction);
		} else {
			accrued = AccruedInterest(settlement, position.previous, position.next, rate, face, day_count);
		}
		return IsFinite(fraction) && IsFinite(accrued);
	}

	//! In the final coupon period the market discounts with simple interest.
	bool FinalPeriod() const {
		return position.coupons == 1;
	}

	double DirtyPrice(double ytm) const {
		double period_rate = ytm / frequency;
		if (!IsFinite(ytm) || !(1.0 + period_rate > 0.0)) {
			return FIN_NAN;
		}
		if (FinalPeriod()) {
			double growth = 1.0 + fraction * period_rate;
			return growth > 0.0 ? face * (1.0 + coupon_rate / frequency) / growth : FIN_NAN;
		}
		return BondPriceForPeriods(coupon_rate, ytm, position.coupons, int64_t(frequency), face) *
		       std::exp((1.0 - fraction) * std::log1p(period_rate));
	}

	//! Macaulay duration in years, modified duration and convexity of the dirty price.
	void Risk(double ytm, double &macaulay, double &modified, double &convexity) const {
		if (FinalPeriod()) {
			double growth = 1.0 + fraction * ytm / frequency;
			macaulay = fraction / frequency;
			modified = macaulay / growth;
			convexity = 2.0 * modified * modified;
			return;
		}
		// Payment i of n is due after i - elapsed periods, so the moments of the whole-period bond shift by `elapsed`.
		double discount = 1.0 / (1.0 + ytm / frequency);
		double elapsed = 1.0 - fraction;
		auto sums = SumBondDiscounts(discount, position.coupons);
		double coupon = coupon_rate / frequency;
		double n = double(position.coupons);
		double price = coupon * sums.sum + sums.discount;
		double first = coupon * sums.first + n * sums.discount;
		double second = coupon * sums.second + n * (n + 1.0) * sums.discount;
		macaulay = (first / price - elapsed) / frequency;
		modified = macaulay * discount;
		convexity = (second / price - 2.0 * elapsed * first / price + elapsed * (elapsed - 1.0)) * discount * discount /
		            (frequency * frequency);
	}

	double Yield(double clean_price) const {
		double dirty = clean_price + accrued;
		if (!IsFinite(clean_price) || !(clean_price > 0.0) || !(dirty > 0.0) || coupon_rate < 0.0) {
			return FIN_NAN;
		}
		if (FinalPeriod()) {
			double growth_minus_one = face * (1.0 + coupon_rate / frequency) / dirty - 1.0;
			double yield = growth_minus_one / fraction * frequency;
			return yield > -frequency ? yield : FIN_NAN;
		}
		// ln(price) is convex and decreasing in u = ln(1 + ytm / frequency), so Newton converges from any start.
		double u = std::log1p(coupon_rate / frequency);
		for (idx_t i = 0; i < 100; i++) {
			double ytm = frequency * std::expm1(u);
			double price = DirtyPrice(ytm);
			if (!IsFinite(price) || !(price > 0.0)) {
				return FIN_NAN;
			}
			double macaulay, modified, convexity;
			Risk(ytm, macaulay, modified, convexity);
			double step = LogRatio(price, dirty) / (macaulay * frequency);
			if (!IsFinite(step)) {
				return FIN_NAN;
			}
			u += step;
			if (std::fabs(step) <= 1e-15 * std::max(1.0, std::fabs(u))) {
				break;
			}
		}
		double yield = frequency * std::expm1(u);
		return yield > -frequency ? yield : FIN_NAN;
	}
};

//! Reads (rate, x, settlement, maturity[, frequency[, face[, day_count]]]) where `rate_column` holds the coupon rate.
class DatedBondReader {
public:
	DatedBondReader(DataChunk &args, idx_t rate_column_p)
	    : day_count(args, 6, ParseDayCountEnum, DayCount::ACT_ACT_ICMA), columns(args.ColumnCount()),
	      rate_column(rate_column_p) {
	}
	bool Read(const PreparedInputs &input, idx_t row, DatedBond &bond) {
		int64_t frequency = columns >= 5 ? input.GetInteger(4, row) : 2;
		double face = columns >= 6 ? input.GetDouble(5, row) : 100.0;
		return bond.Init(input.GetDouble(rate_column, row), input.GetDate(2, row), input.GetDate(3, row), frequency,
		                 face, day_count.Get(input, row));
	}

private:
	ConfigArg<DayCount> day_count;
	idx_t columns;
	idx_t rate_column;
};

static void BondPriceDatesFunction(DataChunk &args, ExpressionState &, Vector &result) {
	DatedBondReader reader(args, 0);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		DatedBond bond;
		return reader.Read(input, row, bond) ? bond.DirtyPrice(input.GetDouble(1, row)) - bond.accrued : FIN_NAN;
	});
}

static void BondYTMDatesFunction(DataChunk &args, ExpressionState &, Vector &result) {
	DatedBondReader reader(args, 1);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		DatedBond bond;
		return reader.Read(input, row, bond) ? bond.Yield(input.GetDouble(0, row)) : FIN_NAN;
	});
}

static LogicalType BondAnalyticsType() {
	return FinanceStructType({{"clean_price", LogicalTypeId::DOUBLE},
	                          {"accrued_interest", LogicalTypeId::DOUBLE},
	                          {"dirty_price", LogicalTypeId::DOUBLE},
	                          {"macaulay_duration", LogicalTypeId::DOUBLE},
	                          {"modified_duration", LogicalTypeId::DOUBLE},
	                          {"convexity", LogicalTypeId::DOUBLE},
	                          {"dv01", LogicalTypeId::DOUBLE},
	                          {"previous_coupon", LogicalTypeId::DATE},
	                          {"next_coupon", LogicalTypeId::DATE},
	                          {"coupons_remaining", LogicalTypeId::BIGINT}});
}

static void BondAnalyticsFunction(DataChunk &args, ExpressionState &, Vector &result) {
	constexpr idx_t MEASURES = 7;
	auto constant = AllInputsConstant(args);
	SetResultVectorType(result, constant);
	PreparedInputs input(args);
	DatedBondReader reader(args, 0);
	auto &children = StructVector::GetEntries(result);
	array<double *, MEASURES> measures;
	for (idx_t i = 0; i < MEASURES; i++) {
		measures[i] = FlatVector::GetDataMutable<double>(children[i]);
	}
	auto previous = FlatVector::GetDataMutable<date_t>(children[MEASURES]);
	auto next = FlatVector::GetDataMutable<date_t>(children[MEASURES + 1]);
	auto coupons = FlatVector::GetDataMutable<int64_t>(children[MEASURES + 2]);
	auto row_count = constant && args.size() > 0 ? idx_t(1) : args.size();
	for (idx_t row = 0; row < row_count; row++) {
		DatedBond bond;
		array<double, MEASURES> values;
		bool ok = !input.HasNull(row) && reader.Read(input, row, bond);
		if (ok) {
			double ytm = input.GetDouble(1, row);
			double dirty = bond.DirtyPrice(ytm);
			double macaulay = FIN_NAN, modified = FIN_NAN, convexity = FIN_NAN;
			if (IsFinite(dirty)) {
				bond.Risk(ytm, macaulay, modified, convexity);
			}
			values = {dirty - bond.accrued, bond.accrued, dirty, macaulay, modified, convexity, modified * dirty * 1e-4};
			ok = std::all_of(values.begin(), values.end(), [](double value) { return IsFinite(value); });
		}
		if (!ok) {
			SetResultNull(result, row, args.size(), constant);
			continue;
		}
		for (idx_t i = 0; i < MEASURES; i++) {
			measures[i][row] = values[i];
		}
		previous[row] = bond.position.previous;
		next[row] = bond.position.next;
		coupons[row] = bond.position.coupons;
	}
}

static LogicalType BondCashflowsType() {
	return LogicalType::LIST(FinanceStructType({{"date", LogicalTypeId::DATE},
	                                            {"coupon", LogicalTypeId::DOUBLE},
	                                            {"principal", LogicalTypeId::DOUBLE},
	                                            {"amount", LogicalTypeId::DOUBLE}}));
}

//! (coupon_rate, settlement, maturity[, frequency[, face]])
static void BondCashflowsFunction(DataChunk &args, ExpressionState &, Vector &result) {
	auto constant = AllInputsConstant(args);
	SetResultVectorType(result, constant);
	auto entries = GetResultData<list_entry_t>(result, constant);
	PreparedInputs input(args);
	idx_t offset = 0;
	auto row_count = constant && args.size() > 0 ? idx_t(1) : args.size();
	for (idx_t row = 0; row < row_count; row++) {
		entries[row] = list_entry_t(offset, 0);
		if (input.HasNull(row)) {
			SetResultNull(result, row, args.size(), constant);
			continue;
		}
		double rate = input.GetDouble(0, row);
		auto maturity = input.GetDate(2, row);
		int64_t frequency = args.ColumnCount() >= 4 ? input.GetInteger(3, row) : 2;
		double face = args.ColumnCount() >= 5 ? input.GetDouble(4, row) : 100.0;
		double coupon = face * rate / double(frequency);
		BondPosition position;
		if (!IsFinite(rate) || !IsFinite(face) || !(face > 0.0) ||
		    !LocateBond(input.GetDate(1, row), maturity, frequency, position) || !IsFinite(coupon + face) ||
		    position.coupons > MAX_LISTED_COUPONS) {
			SetResultNull(result, row, args.size(), constant);
			continue;
		}
		auto count = idx_t(position.coupons);
		ListVector::Reserve(result, offset + count);
		auto &children = StructVector::GetEntries(ListVector::GetChildMutable(result));
		auto dates = FlatVector::GetDataMutable<date_t>(children[0]) + offset;
		auto coupons = FlatVector::GetDataMutable<double>(children[1]) + offset;
		auto principals = FlatVector::GetDataMutable<double>(children[2]) + offset;
		auto amounts = FlatVector::GetDataMutable<double>(children[3]) + offset;
		CouponSchedule schedule(maturity, frequency);
		for (idx_t i = 0; i < count; i++) {
			// Every date lies between the next coupon and maturity, which are both valid.
			schedule.Before(int64_t(count - 1 - i), dates[i]);
			coupons[i] = coupon;
			principals[i] = i + 1 == count ? face : 0.0;
			amounts[i] = coupon + principals[i];
		}
		entries[row] = list_entry_t(offset, count);
		offset += count;
	}
	ListVector::SetListSize(result, offset);
}

//===--------------------------------------------------------------------===//
// Zero-curve pricing
//===--------------------------------------------------------------------===//

//! Continuously compounded zero curve from two LIST(DOUBLE) arguments, interpolated like fin_curve_zero_rate.
class ZeroCurveArg {
public:
	ZeroCurveArg(DataChunk &args, const PreparedInputs &input, idx_t column)
	    : times(args, input, column), rates(args, input, column + 1),
	      constant(args.data[column].GetVectorType() == VectorType::CONSTANT_VECTOR &&
	               args.data[column + 1].GetVectorType() == VectorType::CONSTANT_VECTOR) {
	}

	//! Selects the curve of a row. A constant curve is validated once per chunk.
	bool Load(const PreparedInputs &input, idx_t row) {
		if (constant && loaded) {
			return valid;
		}
		loaded = true;
		auto time_entry = times.Entry(input, row);
		auto rate_entry = rates.Entry(input, row);
		size = time_entry.length;
		x = times.values + time_entry.offset;
		y = rates.values + rate_entry.offset;
		valid = size > 0 && size == rate_entry.length && !times.HasNullElement(time_entry) &&
		        !rates.HasNullElement(rate_entry);
		for (idx_t i = 0; valid && i < size; i++) {
			valid = IsFinite(x[i]) && IsFinite(y[i]) && (i == 0 || x[i] > x[i - 1]);
		}
		return valid;
	}

	//! First node at or after t, searched forward from `node`: payment times only grow.
	idx_t Advance(double t, idx_t node) const {
		while (node < size && x[node] < t) {
			node++;
		}
		return node;
	}

	//! Weight of node `node` at t; node - 1 has the remaining weight. Flat beyond both ends.
	double Weight(double t, idx_t node) const {
		return node == 0 || node == size ? 1.0 : (t - x[node - 1]) / (x[node] - x[node - 1]);
	}

	double Rate(double t, idx_t node) const {
		if (node == 0 || node == size) {
			return y[node == 0 ? 0 : size - 1];
		}
		double weight = Weight(t, node);
		return (1.0 - weight) * y[node - 1] + weight * y[node];
	}

	idx_t size = 0;

private:
	DoubleListArg times;
	DoubleListArg rates;
	const double *x = nullptr;
	const double *y = nullptr;
	bool constant;
	bool loaded = false;
	bool valid = false;
};

//! Coupon bond with payments every 1 / frequency years back from maturity, valued on a zero curve.
struct CurveBond {
	double coupon;
	double face;
	double maturity;
	double frequency;
	int64_t payments;

	bool Init(double coupon_rate, double maturity_years, int64_t periods_per_year, double face_p) {
		if (!IsFinite(coupon_rate) || !IsFinite(maturity_years) || !(maturity_years > 0.0) || periods_per_year < 1 ||
		    !IsFinite(face_p) || !(face_p > 0.0)) {
			return false;
		}
		frequency = double(periods_per_year);
		face = face_p;
		maturity = maturity_years;
		coupon = face * coupon_rate / frequency;
		double periods = maturity * frequency;
		if (!(periods <= double(MAX_LISTED_COUPONS))) {
			return false;
		}
		// A coupon that rounding puts at settlement has already been paid.
		double whole = std::round(periods);
		payments = int64_t(std::fabs(periods - whole) <= 1e-9 * std::max(1.0, periods) ? whole : std::ceil(periods));
		payments = std::max(payments, int64_t(1));
		return true;
	}

	template <class FUNC>
	void ForEachPayment(const ZeroCurveArg &curve, FUNC func) const {
		idx_t node = 0;
		for (int64_t i = 1; i <= payments; i++) {
			double t = maturity - double(payments - i) / frequency;
			node = curve.Advance(t, node);
			func(t, i == payments ? coupon + face : coupon, node);
		}
	}

	//! Price, and the sum of t * present value, for a spread added to every zero rate.
	void Value(const ZeroCurveArg &curve, double spread, double &price, double &weighted) const {
		CompensatedAccumulator total;
		weighted = 0.0;
		ForEachPayment(curve, [&](double t, double amount, idx_t node) {
			double pv = amount * std::exp(-(curve.Rate(t, node) + spread) * t);
			total.Add(pv);
			weighted += t * pv;
		});
		price = total.Value();
	}
};

//! (coupon_rate, maturity, maturities, zero_rates[, spread[, frequency[, face]]])
static bool ReadCurveBond(DataChunk &args, const PreparedInputs &input, idx_t row, ZeroCurveArg &curve, CurveBond &bond,
                          double &spread) {
	spread = args.ColumnCount() >= 5 ? input.GetDouble(4, row) : 0.0;
	int64_t frequency = args.ColumnCount() >= 6 ? input.GetInteger(5, row) : 2;
	double face = args.ColumnCount() >= 7 ? input.GetDouble(6, row) : 100.0;
	return IsFinite(spread) && curve.Load(input, row) &&
	       bond.Init(input.GetDouble(0, row), input.GetDouble(1, row), frequency, face);
}

static void BondPriceCurveFunction(DataChunk &args, ExpressionState &, Vector &result) {
	PreparedInputs lists(args);
	ZeroCurveArg curve(args, lists, 2);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		CurveBond bond;
		double spread;
		if (!ReadCurveBond(args, input, row, curve, bond, spread)) {
			return FIN_NAN;
		}
		double price, weighted;
		bond.Value(curve, spread, price, weighted);
		return price;
	});
}

//! (price, coupon_rate, maturity, maturities, zero_rates[, frequency[, face]])
static void ZSpreadFunction(DataChunk &args, ExpressionState &, Vector &result) {
	PreparedInputs lists(args);
	ZeroCurveArg curve(args, lists, 3);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		double target = input.GetDouble(0, row);
		int64_t frequency = args.ColumnCount() >= 6 ? input.GetInteger(5, row) : 2;
		double face = args.ColumnCount() >= 7 ? input.GetDouble(6, row) : 100.0;
		CurveBond bond;
		if (!IsFinite(target) || !(target > 0.0) || !curve.Load(input, row) ||
		    !bond.Init(input.GetDouble(1, row), input.GetDouble(2, row), frequency, face) || bond.coupon < 0.0) {
			return FIN_NAN;
		}
		// ln(price) is convex and decreasing in the spread, so Newton converges from any start.
		double spread = 0.0;
		for (idx_t i = 0; i < 100; i++) {
			double price, weighted;
			bond.Value(curve, spread, price, weighted);
			if (!IsFinite(price) || !(price > 0.0) || !(weighted > 0.0)) {
				return FIN_NAN;
			}
			double step = LogRatio(price, target) * price / weighted;
			spread += step;
			if (!(std::fabs(step) > 1e-15 * std::max(1.0, std::fabs(spread)))) {
				return spread;
			}
		}
		return spread;
	});
}

static void KeyRateDurationsFunction(DataChunk &args, ExpressionState &, Vector &result) {
	auto constant = AllInputsConstant(args);
	PreparedInputs input(args);
	ZeroCurveArg curve(args, input, 2);
	ListResultWriter writer(result, constant);
	auto row_count = constant && args.size() > 0 ? idx_t(1) : args.size();
	for (idx_t row = 0; row < row_count; row++) {
		CurveBond bond;
		double spread;
		if (input.HasNull(row) || !ReadCurveBond(args, input, row, curve, bond, spread)) {
			writer.SetNull(row, args.size());
			continue;
		}
		auto output = writer.Begin(curve.size);
		std::fill(output, output + curve.size, 0.0);
		CompensatedAccumulator price;
		bond.ForEachPayment(curve, [&](double t, double amount, idx_t node) {
			double pv = amount * std::exp(-(curve.Rate(t, node) + spread) * t);
			double weight = curve.Weight(t, node);
			price.Add(pv);
			output[std::min(node, curve.size - 1)] += weight * t * pv;
			if (weight < 1.0) {
				output[node - 1] += (1.0 - weight) * t * pv;
			}
		});
		bool ok = price.Value() > 0.0;
		for (idx_t i = 0; i < curve.size; i++) {
			output[i] /= price.Value();
			ok = ok && IsFinite(output[i]);
		}
		if (!ok) {
			writer.SetNull(row, args.size());
			continue;
		}
		writer.Commit(row, curve.size);
	}
	writer.Finish();
}

//! Nelson-Siegel zero rate; a second hump (beta3, tau2) makes it Svensson.
static void NelsonSiegelFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		double t = input.GetDouble(0, row);
		double tau1 = input.GetDouble(4, row);
		double beta3 = args.ColumnCount() >= 6 ? input.GetDouble(5, row) : 0.0;
		double tau2 = args.ColumnCount() >= 7 ? input.GetDouble(6, row) : 1.0;
		if (!IsFinite(t) || t < 0.0 || !IsFinite(tau1) || !(tau1 > 0.0) || !IsFinite(tau2) || !(tau2 > 0.0)) {
			return FIN_NAN;
		}
		auto slope = [](double x) { return x == 0.0 ? 1.0 : -std::expm1(-x) / x; };
		double x1 = t / tau1;
		double x2 = t / tau2;
		return input.GetDouble(1, row) + input.GetDouble(2, row) * slope(x1) +
		       input.GetDouble(3, row) * (slope(x1) - std::exp(-x1)) + beta3 * (slope(x2) - std::exp(-x2));
	});
}
