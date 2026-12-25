// Hypothesis tests and ratios that need one pass or one ordered history, each as a single aggregate so that the
// macros in front of them also run over window frames. The policy of statistics.inc applies: NULL rows are skipped,
// non-finite input and degenerate samples give NULL.

// Two-sided p-value of a Student t statistic.
static double StatStudentTwoSided(double t, double df) {
	const double t2 = t * t;
	if (!(df > 0.0) || std::isnan(t2)) {
		return StatNaN();
	}
	if (t2 == 0.0) {
		return 1.0;
	}
	if (df > 1e6) {
		// Wallace's normal transform, accurate to about 1 / df^2.
		return std::erfc((1.0 - 0.25 / df) * std::sqrt(0.5 * df * std::log1p(t2 / df)));
	}
	const double a = 0.5 * df;
	const double x = df / (df + t2), y = t2 / (df + t2);
	if (!(y < 1.0)) {
		return 0.0;
	}
	// log(Gamma(a + 1/2) / Gamma(a)); the difference of two lgamma values loses digits for large a.
	const double log_gamma_ratio = a > 100.0 ? 0.5 * std::log(a) - 1.0 / (8.0 * a) + 1.0 / (192.0 * a * a * a)
	                                         : std::lgamma(a + 0.5) - std::lgamma(a);
	constexpr double LOG_SQRT_PI = 0.57236494292470008707;
	const double front = std::exp(log_gamma_ratio - LOG_SQRT_PI - a * std::log1p(t2 / df) + 0.5 * std::log(y));
	if (x < (a + 1.0) / (a + 2.5)) {
		return front * StatBetaContinuedFraction(a, 0.5, x) / a;
	}
	return 1.0 - 2.0 * front * StatBetaContinuedFraction(0.5, a, y);
}

//===--------------------------------------------------------------------===//
// t and z tests of means
//===--------------------------------------------------------------------===//
struct MeanTestState {
	FinMoments x;
	FinMoments y;
	FinGroupConstant target;
	FinGroupConstant option;
	bool invalid;
};

// Arguments (x, y or mu, option). A non-finite value makes the result NULL.
struct MeanTestBase : public RatioOperationBase {
	static constexpr idx_t CONFIG_START = 3;

	template <class STATE>
	static void Initialize(STATE &state) {
		state.x.Reset();
		state.y.Reset();
		state.target.Reset();
		state.option.Reset();
		state.invalid = false;
	}

	template <class STATE>
	static void AddValue(STATE &state, FinMoments &moments, const FinRow &row, idx_t column) {
		if (NonFinite(row, column)) {
			state.invalid = true;
		} else if (row.valid[column]) {
			moments.Add(row.v[column]);
		}
	}

	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &) {
		target.x.Merge(source.x);
		target.y.Merge(source.y);
		if (source.target.set) {
			target.target.Set(source.target.value, OP::TargetName());
		}
		if (source.option.set) {
			target.option.Set(source.option.value, OP::OptionName());
		}
		target.invalid = target.invalid || source.invalid;
	}

	static double Variance(const FinMoments &moments) {
		return moments.m2 / (moments.count - 1.0);
	}

	static vector<string> FieldNames() {
		return {"stat", "pvalue", "df"};
	}

	static bool SetT(double difference, double error, double df, double *out) {
		out[0] = difference / error;
		if (!(error > 0.0) || !std::isfinite(out[0])) {
			return false;
		}
		out[1] = StatStudentTwoSided(out[0], df);
		out[2] = df;
		return true;
	}
};

struct OneSampleTTestOperation : public MeanTestBase {
	static const char *TargetName() {
		return "fin_ttest_1samp: mu";
	}
	static const char *OptionName() {
		return "";
	}
	static LogicalType ReturnType() {
		return StatStructType<OneSampleTTestOperation>();
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		AddValue(state, state.x, row, 0);
		if (row.valid[1] && std::isfinite(row.v[1])) {
			state.target.Set(row.v[1], TargetName());
		} else {
			state.invalid = true;
		}
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		if (state.x.count < 2.0) {
			return false;
		}
		return SetT(state.x.mean - state.target.value, std::sqrt(Variance(state.x) / state.x.count),
		            state.x.count - 1.0, out);
	}
};

struct TwoSampleTTestOperation : public MeanTestBase {
	static const char *TargetName() {
		return "";
	}
	static const char *OptionName() {
		return "fin_ttest_2samp: equal_var";
	}
	static LogicalType ReturnType() {
		return StatStructType<TwoSampleTTestOperation>();
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		AddValue(state, state.x, row, 0);
		AddValue(state, state.y, row, 1);
		if (row.valid[2]) {
			state.option.Set(row.v[2], OptionName());
		}
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		const double nx = state.x.count, ny = state.y.count;
		if (nx < 2.0 || ny < 2.0) {
			return false;
		}
		const double difference = state.x.mean - state.y.mean;
		if (state.option.value != 0.0) {
			const double pooled = (state.x.m2 + state.y.m2) / (nx + ny - 2.0);
			return SetT(difference, std::sqrt(pooled * (1.0 / nx + 1.0 / ny)), nx + ny - 2.0, out);
		}
		const double ex = Variance(state.x) / nx, ey = Variance(state.y) / ny;
		// Welch-Satterthwaite, written with shares so that tiny or huge variances cannot under- or overflow.
		const double sx = ex / (ex + ey), sy = ey / (ex + ey);
		return SetT(difference, std::sqrt(ex + ey), 1.0 / (sx * sx / (nx - 1.0) + sy * sy / (ny - 1.0)), out);
	}
};

struct ZTestOperation : public MeanTestBase {
	static const char *TargetName() {
		return "fin_ztest_mean: mu";
	}
	static const char *OptionName() {
		return "fin_ztest_mean: sigma";
	}
	static vector<string> FieldNames() {
		return {"stat", "pvalue"};
	}
	static LogicalType ReturnType() {
		return StatStructType<ZTestOperation>();
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		AddValue(state, state.x, row, 0);
		if (row.valid[1] && std::isfinite(row.v[1])) {
			state.target.Set(row.v[1], TargetName());
		} else {
			state.invalid = true;
		}
		if (row.valid[2]) {
			state.option.Set(row.v[2], OptionName());
		}
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		const double n = state.x.count;
		if (n < (state.option.set ? 1.0 : 2.0)) {
			return false;
		}
		const double sigma = state.option.set ? state.option.value : std::sqrt(Variance(state.x));
		out[0] = (state.x.mean - state.target.value) / (sigma / std::sqrt(n));
		if (!(sigma > 0.0) || !std::isfinite(out[0])) {
			return false;
		}
		out[1] = std::erfc(std::fabs(out[0]) / std::sqrt(2.0));
		return true;
	}
};

//===--------------------------------------------------------------------===//
// Linear trend: least squares of y on x with the slope's standard error
//===--------------------------------------------------------------------===//
struct TrendState {
	BetaState pairs;
	FinMoments y;
	bool invalid;
};

struct TrendOperation : public FinOperationDefaults {
	static constexpr idx_t REQUIRED_ARGS = 2;
	static constexpr idx_t CONFIG_START = 2;
	static constexpr bool ORDER_DEPENDENT = false;

	static vector<string> FieldNames() {
		return {"slope", "intercept", "r2", "stderr"};
	}
	static LogicalType ReturnType() {
		return StatStructType<TrendOperation>();
	}
	template <class STATE>
	static void Initialize(STATE &state) {
		BetaOperation::Initialize(state.pairs);
		state.y.Reset();
		state.invalid = false;
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		if (!std::isfinite(row.v[0]) || !std::isfinite(row.v[1])) {
			state.invalid = true;
			return;
		}
		BetaOperation::UpdateRow(state.pairs, row, input_count);
		state.y.Add(row.v[0]);
	}
	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &input) {
		BetaOperation::Combine<BetaState, BetaOperation>(source.pairs, target.pairs, input);
		target.y.Merge(source.y);
		target.invalid = target.invalid || source.invalid;
	}
	template <class STATE>
	static void Destroy(STATE &, AggregateInputData &) {
	}
	// A sample without a fit gives a struct of NULL fields.
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		const auto &pairs = state.pairs;
		if (pairs.count < 2.0 || !(pairs.m2x > 0.0)) {
			return true;
		}
		const double slope = pairs.cxy / pairs.m2x;
		out[0] = slope;
		out[1] = pairs.mean_y - slope * pairs.mean_x;
		if (std::isfinite(state.y.m2)) {
			out[2] = state.y.m2 > 0.0 ? std::min(1.0, slope * (pairs.cxy / state.y.m2)) : 1.0;
		}
		if (pairs.count > 2.0) {
			const double sse = state.y.m2 - slope * pairs.cxy;
			out[3] = std::sqrt((sse < 0.0 ? 0.0 : sse) / (pairs.count - 2.0) / pairs.m2x);
		}
		return true;
	}
};

//===--------------------------------------------------------------------===//
// Skewness and kurtosis: Jarque-Bera and the uncertainty of a Sharpe ratio
//===--------------------------------------------------------------------===//
// Central moments up to order four with pairwise merging (Pebay, 2008).
struct FinFourMoments {
	double count;
	double mean;
	double m2;
	double m3;
	double m4;

	void Reset() {
		count = mean = m2 = m3 = m4 = 0.0;
	}

	void Add(double value) {
		const double n1 = count;
		count += 1.0;
		const double delta = value - mean;
		const double step = delta / count;
		const double term = delta * step * n1;
		mean += step;
		m4 += term * step * step * (count * count - 3.0 * count + 3.0) + 6.0 * step * step * m2 - 4.0 * step * m3;
		m3 += term * step * (count - 2.0) - 3.0 * step * m2;
		m2 += term;
	}

	void Merge(const FinFourMoments &other) {
		if (other.count == 0.0) {
			return;
		}
		if (count == 0.0) {
			*this = other;
			return;
		}
		const double na = count, nb = other.count, n = na + nb;
		const double step = (other.mean - mean) / n;
		const double delta = other.mean - mean;
		const double term = delta * step * na * nb;
		const double next_m4 = m4 + other.m4 + term * step * step * (na * na - na * nb + nb * nb) +
		                       6.0 * step * step * (na * na * other.m2 + nb * nb * m2) +
		                       4.0 * step * (na * other.m3 - nb * m3);
		const double next_m3 = m3 + other.m3 + term * step * (na - nb) + 3.0 * step * (na * other.m2 - nb * m2);
		m2 += other.m2 + term;
		m3 = next_m3;
		m4 = next_m4;
		mean += step * nb;
		count = n;
	}

	//! Population skewness and (not excess) kurtosis; false without dispersion.
	bool Shape(double &skewness, double &kurtosis) const {
		if (count < 2.0 || !(m2 > 0.0)) {
			return false;
		}
		const double variance = m2 / count;
		skewness = m3 / count / (variance * std::sqrt(variance));
		kurtosis = m4 / count / (variance * variance);
		return std::isfinite(skewness) && std::isfinite(kurtosis);
	}
};

struct FourMomentsState {
	FinFourMoments moments;
	FinGroupConstant benchmark;
	bool invalid;
};

struct FourMomentsBase : public RatioOperationBase {
	template <class STATE>
	static void Initialize(STATE &state) {
		state.moments.Reset();
		state.benchmark.Reset();
		state.invalid = false;
	}
	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &) {
		target.moments.Merge(source.moments);
		if (source.benchmark.set) {
			target.benchmark.Set(source.benchmark.value, OP::BenchmarkName());
		}
		target.invalid = target.invalid || source.invalid;
	}
};

struct JarqueBeraOperation : public FourMomentsBase {
	static constexpr idx_t CONFIG_START = 1;
	static const char *BenchmarkName() {
		return "";
	}
	static vector<string> FieldNames() {
		return {"stat", "pvalue", "skewness", "kurtosis"};
	}
	static LogicalType ReturnType() {
		return StatStructType<JarqueBeraOperation>();
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		if (NonFinite(row, 0)) {
			state.invalid = true;
		} else if (row.valid[0]) {
			state.moments.Add(row.v[0]);
		}
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		if (!state.moments.Shape(out[2], out[3])) {
			return false;
		}
		const double excess = out[3] - 3.0;
		out[0] = state.moments.count / 6.0 * (out[2] * out[2] + 0.25 * excess * excess);
		out[1] = std::exp(-0.5 * out[0]);
		return true;
	}
};

// Arguments (r, periodic risk-free rate, benchmark Sharpe ratio per period). With the sample Sharpe ratio s, its
// skewness g3 and kurtosis g4, V = 1 - g3 s + (g4 - 1) / 4 s^2 (Bailey and Lopez de Prado, 2012). The result is
// (s - benchmark) sqrt((n - 1) / V), or with LENGTH the number V / (s - benchmark)^2, NULL unless s > benchmark.
template <bool LENGTH>
struct SharpeUncertaintyOperation : public FourMomentsBase {
	static const char *BenchmarkName() {
		return LENGTH ? "fin_min_track_record: benchmark_sharpe" : "fin_probabilistic_sharpe: benchmark_sharpe";
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		if (NonFinite(row, 0)) {
			state.invalid = true;
		}
		if (!row.valid[0]) {
			return;
		}
		if (!row.valid[1] || !row.valid[2] || !std::isfinite(row.v[2])) {
			state.invalid = true;
			return;
		}
		state.benchmark.Set(row.v[2], BenchmarkName());
		state.moments.Add(row.v[0] - row.v[1]);
	}
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		const auto &moments = state.moments;
		double skewness, kurtosis;
		if (state.invalid || !moments.Shape(skewness, kurtosis)) {
			finalize_data.ReturnNull();
			return;
		}
		const double sharpe = moments.mean / std::sqrt(moments.m2 / (moments.count - 1.0));
		const double variance = 1.0 - skewness * sharpe + 0.25 * (kurtosis - 1.0) * sharpe * sharpe;
		const double distance = sharpe - state.benchmark.value;
		if (!(variance > 0.0) || (LENGTH && !(distance > 0.0))) {
			finalize_data.ReturnNull();
			return;
		}
		SetResult(LENGTH ? variance / (distance * distance) : distance * std::sqrt((moments.count - 1.0) / variance),
		          target, finalize_data);
	}
};

//===--------------------------------------------------------------------===//
// Modigliani risk-adjusted performance
//===--------------------------------------------------------------------===//
struct ModiglianiState {
	FinMoments r;
	FinMoments benchmark;
	bool invalid;
};

// Arguments (r, benchmark_r, periodic risk-free rate): the mean excess return of r, scaled to the volatility of the
// benchmark, per period.
struct ModiglianiOperation : public RatioOperationBase {
	template <class STATE>
	static void Initialize(STATE &state) {
		state.r.Reset();
		state.benchmark.Reset();
		state.invalid = false;
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		if (NonFinite(row, 0) || NonFinite(row, 1)) {
			state.invalid = true;
		} else if (row.valid[0] && row.valid[1] && row.valid[2]) {
			state.r.Add(row.v[0] - row.v[2]);
			state.benchmark.Add(row.v[1] - row.v[2]);
		}
	}
	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &) {
		target.r.Merge(source.r);
		target.benchmark.Merge(source.benchmark);
		target.invalid = target.invalid || source.invalid;
	}
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		if (state.invalid || state.r.count < 2.0 || !(state.r.m2 > 0.0)) {
			finalize_data.ReturnNull();
			return;
		}
		SetResult(state.r.mean * std::sqrt(state.benchmark.m2 / state.r.m2), target, finalize_data);
	}
};

//===--------------------------------------------------------------------===//
// Growth over drawdown: Calmar, recovery factor, Martin
//===--------------------------------------------------------------------===//
enum class DrawdownRatioKind : uint8_t { CALMAR, RECOVERY, MARTIN };

struct DrawdownRatioState {
	DrawdownState path;
	FinWindowAux *window;
	FinSum log_sum;
	double count;
	double annualization;
	double risk_free;
	//! Non-NULL ordering keys: how many, the first one, and whether another value followed.
	double keys;
	double first_key;
	bool keys_differ;
	bool total_loss;
};

// Arguments (r, hash of the ordering key, annualization, annual risk-free rate), in key order.
template <DrawdownRatioKind KIND>
struct DrawdownRatioOperation : public RatioOperationBase {
	static constexpr bool ORDER_DEPENDENT = true;
	static constexpr bool WINDOW_INCREMENTAL = true;

	static const char *Name() {
		return KIND == DrawdownRatioKind::CALMAR     ? "fin_calmar"
		       : KIND == DrawdownRatioKind::RECOVERY ? "fin_recovery_factor"
		                                             : "fin_martin_ratio";
	}
	template <class STATE>
	static void Initialize(STATE &state) {
		state.window = nullptr;
		WindowReset(state);
	}
	template <class STATE>
	static void WindowReset(STATE &state) {
		MaxDrawdownOperation::Initialize(state.path);
		state.log_sum.Reset();
		state.count = state.keys = state.first_key = state.risk_free = 0.0;
		state.annualization = 1.0;
		state.keys_differ = state.total_loss = false;
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		if (row.valid[1]) {
			state.keys_differ = state.keys_differ || (state.keys > 0.0 && row.v[1] != state.first_key);
			state.first_key = state.keys > 0.0 ? state.first_key : row.v[1];
			state.keys += 1.0;
		}
		if (!row.valid[0]) {
			return;
		}
		if (input_count > 2) {
			state.annualization = row.v[2];
		}
		if (input_count > 3) {
			state.risk_free = row.valid[3] ? row.v[3] : StatNaN();
		}
		const auto value = row.v[0];
		MaxDrawdownOperation::UpdateValue(state.path, value);
		if (state.path.invalid) {
			return;
		}
		state.count += 1.0;
		if (value == -1.0) {
			state.total_loss = true;
		} else {
			state.log_sum.Add(std::log1p(value));
		}
	}
	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &) {
		const auto has_rows = [](const STATE &state) {
			return state.keys > 0.0 || MaxDrawdownOperation::HasRows(state.path);
		};
		if (!has_rows(source)) {
			return;
		}
		if (has_rows(target)) {
			FinRejectUnorderedCombine(Name());
		}
		auto window = target.window;
		target = source;
		target.window = window;
	}
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		if (state.keys > 1.0 && !state.keys_differ) {
			throw InvalidInputException("%s: ts must be the column that orders the returns, but it has one value in the "
			                            "group; pass optional parameters by name",
			                            Name());
		}
		if (state.path.invalid || state.count == 0.0) {
			finalize_data.ReturnNull();
			return;
		}
		const double years = KIND == DrawdownRatioKind::RECOVERY ? 1.0 : state.count / state.annualization;
		const double growth = state.total_loss ? -1.0 : std::expm1(state.log_sum.Value() / years);
		const double denominator = KIND == DrawdownRatioKind::MARTIN
		                               ? std::sqrt(state.path.sum_drawdown_sq / static_cast<double>(state.path.count))
		                               : -state.path.min_drawdown;
		if (!(denominator > 0.0)) {
			finalize_data.ReturnNull();
			return;
		}
		SetResult((growth - state.risk_free) / denominator, target, finalize_data);
	}
	template <class STATE>
	static void Destroy(STATE &state, AggregateInputData &) {
		delete state.window;
		state.window = nullptr;
	}
};

template <DrawdownRatioKind KIND>
static void RegisterDrawdownRatio(ExtensionLoader &loader, const string &name, idx_t parameters) {
	vector<LogicalType> arguments = {FinanceLogicalType(LogicalTypeId::DOUBLE), FinanceLogicalType(LogicalTypeId::BIGINT)};
	arguments.resize(2 + parameters, FinanceLogicalType(LogicalTypeId::DOUBLE));
	auto function = FinWindowAggregate<DrawdownRatioState, DrawdownRatioOperation<KIND>>(name, std::move(arguments));
	function.SetNullHandling(FunctionNullHandling::SPECIAL_HANDLING);
	FinRegisterSet(loader, name, {std::move(function)});
}

//===--------------------------------------------------------------------===//
// Order statistics: median absolute deviation, tail ratio, Hill tail index
//===--------------------------------------------------------------------===//
struct ValueHistoryBase : public StatHistoryBase {
	static constexpr idx_t REQUIRED_ARGS = 1;
	static constexpr idx_t CONFIG_START = 1;

	template <class STATE>
	static void AddHistory(STATE &state, double value) {
		if (std::isfinite(value)) {
			state.data->push_back(value);
		} else {
			state.invalid = true;
		}
	}
};

struct MadOperation : public ValueHistoryBase {
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		AddHistory(state, row.v[0]);
	}
	template <class STATE>
	static bool ComputeScalar(STATE &state, double &out) {
		auto values = *state.data;
		if (values.empty()) {
			return false;
		}
		const double median = FinContinuousQuantile(values, 0.5);
		for (auto &value : values) {
			value = std::fabs(value - median);
		}
		out = FinContinuousQuantile(values, 0.5);
		return true;
	}
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		StatScalarFinalizeMixin::FinalizeWith<T, STATE, MadOperation>(state, target, finalize_data);
	}
};

struct TailRatioOperation : public ValueHistoryBase {
	static void ValidateParameter(idx_t, double value, bool valid) {
		if (!valid || !(value >= 0.0 && value <= 1.0)) {
			throw InvalidInputException("fin_tail_ratio: upper_q and lower_q must be between 0 and 1");
		}
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		if (!state.params_set) {
			ValidateParameter(1, row.v[1], row.valid[1]);
			ValidateParameter(2, row.v[2], row.valid[2]);
		}
		SetParams(state, &row.v[1], 2, "fin_tail_ratio");
		AddHistory(state, row.v[0]);
	}
	template <class STATE>
	static bool ComputeScalar(STATE &state, double &out) {
		auto values = *state.data;
		if (values.empty()) {
			return false;
		}
		const double lower = std::fabs(FinContinuousQuantile(values, state.params[1]));
		out = FinContinuousQuantile(values, state.params[0]) / lower;
		return lower > 0.0;
	}
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		StatScalarFinalizeMixin::FinalizeWith<T, STATE, TailRatioOperation>(state, target, finalize_data);
	}
};

// Hill (1975) estimator over the k = floor(tail_fraction n) largest losses: k / sum ln(L_i / L_{k+1}).
struct HillOperation : public ValueHistoryBase {
	static void ValidateParameter(idx_t, double value, bool valid) {
		if (!valid || !(value > 0.0 && value < 1.0)) {
			throw InvalidInputException("fin_hill_tail_index: tail_fraction must be in (0, 1)");
		}
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		const double fraction = input_count > 1 ? row.v[1] : 0.05;
		if (!state.params_set) {
			ValidateParameter(1, fraction, true);
		}
		SetParams(state, &fraction, 1, "fin_hill_tail_index");
		AddHistory(state, row.v[0]);
	}
	template <class STATE>
	static bool ComputeScalar(STATE &state, double &out) {
		auto values = *state.data;
		// 0.07 * 100 is 7.000000000000001 and 0.29 * 100 is 28.999999999999996: both name whole counts.
		const auto k = static_cast<idx_t>(std::floor(state.params[0] * double(values.size()) + 1e-9));
		if (k < 2 || k >= values.size()) {
			return false;
		}
		std::nth_element(values.begin(), values.begin() + k, values.end());
		const double threshold = -values[k];
		if (!(threshold > 0.0)) {
			return false;
		}
		std::sort(values.begin(), values.begin() + k);
		double sum = 0.0;
		for (idx_t i = 0; i < k; i++) {
			sum += std::log(-values[i] / threshold);
		}
		out = double(k) / sum;
		return sum > 0.0;
	}
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		StatScalarFinalizeMixin::FinalizeWith<T, STATE, HillOperation>(state, target, finalize_data);
	}
};

//===--------------------------------------------------------------------===//
// Value-at-risk backtests
//===--------------------------------------------------------------------===//
static double StatXLogY(double x, double y) {
	return x == 0.0 ? 0.0 : x * std::log(y);
}

// Kupiec (1995) likelihood ratio of x exceptions in n days against the rate p.
static double StatKupiec(double n, double x, double p) {
	const double rate = x / n;
	const double ratio = 2.0 * (StatXLogY(x, rate) + StatXLogY(n - x, 1.0 - rate) - StatXLogY(x, p) -
	                            (n - x) * std::log1p(-p));
	return std::max(0.0, ratio);
}

static void StatValidateVarConfidence(const char *name, double value, bool valid) {
	if (!valid || !(value > 0.0 && value < 1.0)) {
		throw InvalidInputException("%s: confidence must be finite and in (0, 1)", name);
	}
}

struct KupiecState {
	double count;
	double exceptions;
	FinGroupConstant confidence;
	bool invalid;
};

// Arguments (r, var, confidence); var is a positive loss, as fin_var returns it.
struct KupiecOperation : public FinOperationDefaults {
	static constexpr idx_t REQUIRED_ARGS = 2;
	static constexpr idx_t CONFIG_START = 2;
	static constexpr bool ORDER_DEPENDENT = false;

	static vector<string> FieldNames() {
		return {"stat", "pvalue", "exceptions", "expected", "observations"};
	}
	static LogicalType ReturnType() {
		return StatStructType<KupiecOperation>();
	}
	static void ValidateParameter(idx_t, double value, bool valid) {
		StatValidateVarConfidence("fin_kupiec_test", value, valid);
	}
	template <class STATE>
	static void Initialize(STATE &state) {
		state.count = state.exceptions = 0.0;
		state.confidence.Reset();
		state.invalid = false;
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		const double confidence = input_count > 2 ? row.v[2] : 0.95;
		if (!state.confidence.set) {
			ValidateParameter(2, confidence, true);
		}
		state.confidence.Set(confidence, "fin_kupiec_test: confidence");
		if (!std::isfinite(row.v[0]) || !std::isfinite(row.v[1])) {
			state.invalid = true;
			return;
		}
		state.count += 1.0;
		state.exceptions += row.v[0] < -row.v[1] ? 1.0 : 0.0;
	}
	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &) {
		target.count += source.count;
		target.exceptions += source.exceptions;
		if (source.confidence.set) {
			target.confidence.Set(source.confidence.value, "fin_kupiec_test: confidence");
		}
		target.invalid = target.invalid || source.invalid;
	}
	template <class STATE>
	static void Destroy(STATE &, AggregateInputData &) {
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		if (state.count == 0.0) {
			return false;
		}
		const double p = 1.0 - state.confidence.value;
		out[0] = StatKupiec(state.count, state.exceptions, p);
		out[1] = StatChiSquareSurvival(out[0], 1.0);
		out[2] = state.exceptions;
		out[3] = state.count * p;
		out[4] = state.count;
		return true;
	}
};

// Christoffersen (1998): independence of the exceptions in time, and conditional coverage, which adds Kupiec's
// test over the same n - 1 days. Arguments (r, var, ts, confidence).
struct ChristoffersenOperation : public OrderedSeriesBase<2> {
	static vector<string> FieldNames() {
		return {"stat", "pvalue", "independence_stat", "independence_pvalue", "exceptions"};
	}
	static LogicalType ReturnType() {
		return StatStructType<ChristoffersenOperation>();
	}
	static void ValidateParameter(idx_t, double value, bool valid) {
		StatValidateVarConfidence("fin_christoffersen_test", value, valid);
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		const double confidence = input_count > 3 ? row.v[3] : 0.95;
		if (!state.params_set) {
			ValidateParameter(3, confidence, true);
		}
		SetParams(state, &confidence, 1, "fin_christoffersen_test");
		Intake(state, row);
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		vector<std::array<double, 3>> rows;
		StatSortedSeries<3>(*state.data, rows);
		if (rows.size() < 2) {
			return false;
		}
		const auto exception = [&](idx_t t) {
			return rows[t][1] < -rows[t][2] ? 1 : 0;
		};
		double transitions[2][2] = {{0.0, 0.0}, {0.0, 0.0}};
		double exceptions = exception(0);
		for (idx_t t = 1; t < rows.size(); t++) {
			transitions[exception(t - 1)][exception(t)] += 1.0;
			exceptions += exception(t);
		}
		const double hits = transitions[0][1] + transitions[1][1];
		const double n = double(rows.size() - 1);
		double independence = 0.0;
		for (idx_t from = 0; from < 2; from++) {
			const double total = transitions[from][0] + transitions[from][1];
			if (total > 0.0) {
				independence += StatXLogY(transitions[from][0], transitions[from][0] / total) +
				                StatXLogY(transitions[from][1], transitions[from][1] / total);
			}
		}
		independence -= StatXLogY(n - hits, (n - hits) / n) + StatXLogY(hits, hits / n);
		out[2] = std::max(0.0, 2.0 * independence);
		out[3] = StatChiSquareSurvival(out[2], 1.0);
		out[0] = out[2] + StatKupiec(n, hits, 1.0 - state.params[0]);
		out[1] = StatChiSquareSurvival(out[0], 2.0);
		out[4] = exceptions;
		return true;
	}
};

//===--------------------------------------------------------------------===//
// Ordered series tests
//===--------------------------------------------------------------------===//
// Durbin-Watson statistic of regression residuals.
struct DurbinWatsonOperation : public OrderedSeriesBase<1> {
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		Intake(state, row);
	}
	template <class STATE>
	static bool ComputeScalar(STATE &state, double &out) {
		vector<std::array<double, 2>> rows;
		StatSortedSeries<2>(*state.data, rows);
		if (rows.size() < 2) {
			return false;
		}
		double numerator = 0.0, denominator = rows[0][1] * rows[0][1];
		for (idx_t t = 1; t < rows.size(); t++) {
			const double change = rows[t][1] - rows[t - 1][1];
			numerator += change * change;
			denominator += rows[t][1] * rows[t][1];
		}
		out = numerator / denominator;
		return denominator > 0.0;
	}
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		StatScalarFinalizeMixin::FinalizeWith<T, STATE, DurbinWatsonOperation>(state, target, finalize_data);
	}
};

// Kwiatkowski, Phillips, Schmidt and Shin (1992) with the Bartlett kernel (statsmodels kpss). Arguments
// (x, ts, regression, lags); a negative lags means ceil(12 (n / 100)^(1/4)).
struct KpssOperation : public OrderedSeriesBase<1> {
	static vector<string> FieldNames() {
		return {"stat", "pvalue", "lags"};
	}
	static LogicalType ReturnType() {
		return StatStructType<KpssOperation>();
	}
	static double ParseText(idx_t, string_t text) {
		if (FinTextEquals(text, "c")) {
			return 0.0;
		}
		if (FinTextEquals(text, "ct")) {
			return 1.0;
		}
		throw InvalidInputException("fin_kpss: unknown regression '%s' (expected 'c' or 'ct')", text.GetString());
	}
	static void ValidateParameter(idx_t column, double value, bool valid) {
		if (!valid) {
			throw InvalidInputException("fin_kpss: regression must not be NULL");
		}
		if (column == 3 && value != -1.0) {
			StatRequireInteger("fin_kpss", "lags", value, valid, 0.0);
		}
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		if (!state.params_set) {
			ValidateParameter(3, row.v[3], true);
		}
		SetParams(state, &row.v[2], 2, "fin_kpss");
		Intake(state, row);
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		vector<std::array<double, 2>> rows;
		StatSortedSeries<2>(*state.data, rows);
		const idx_t n = rows.size();
		if (n < 3) {
			return false;
		}
		const bool trend = state.params[0] == 1.0;
		const auto lags = state.params[1] >= 0.0
		                      ? static_cast<idx_t>(state.params[1])
		                      : std::min(n - 1, static_cast<idx_t>(std::ceil(12.0 * std::pow(double(n) / 100.0, 0.25))));
		if (lags >= n) {
			return false;
		}
		const double mean = StatMean(n, [&](idx_t t) { return rows[t][1]; });
		const double center = 0.5 * double(n - 1);
		double slope = 0.0;
		if (trend) {
			double sxx = 0.0;
			for (idx_t t = 0; t < n; t++) {
				const double x = double(t) - center;
				sxx += x * x;
				slope += x * (rows[t][1] - mean);
			}
			slope /= sxx;
		}
		vector<double> residuals(n);
		double cumulative = 0.0, eta = 0.0, scale = 0.0;
		for (idx_t t = 0; t < n; t++) {
			residuals[t] = rows[t][1] - mean - slope * (double(t) - center);
			cumulative += residuals[t];
			eta += cumulative * cumulative;
			scale = std::max(scale, std::fabs(rows[t][1] - mean));
		}
		double variance = 0.0;
		for (idx_t l = 0; l <= lags; l++) {
			double sum = 0.0;
			for (idx_t t = l; t < n; t++) {
				sum += residuals[t] * residuals[t - l];
			}
			if (l == 0 && !(sum > 1e-24 * scale * scale * double(n))) {
				return false;
			}
			variance += (l == 0 ? 1.0 : 2.0 * (1.0 - double(l) / double(lags + 1))) * sum;
		}
		if (!(variance > 0.0)) {
			return false;
		}
		out[0] = eta / double(n) / variance;
		static const double CRITICAL[2][4] = {{0.347, 0.463, 0.574, 0.739}, {0.119, 0.146, 0.176, 0.216}};
		static const double PVALUES[4] = {0.10, 0.05, 0.025, 0.01};
		const double *critical = CRITICAL[trend ? 1 : 0];
		out[1] = out[0] <= critical[0] ? PVALUES[0] : PVALUES[3];
		for (idx_t i = 0; i < 3; i++) {
			if (out[0] > critical[i] && out[0] <= critical[i + 1]) {
				out[1] = PVALUES[i] +
				         (PVALUES[i + 1] - PVALUES[i]) * (out[0] - critical[i]) / (critical[i + 1] - critical[i]);
			}
		}
		out[2] = double(lags);
		return true;
	}
};

// Lo and MacKinlay (1988) variance ratio of returns with overlapping periods, the small-sample bias corrections and
// the heteroskedasticity-robust statistic. Arguments (r, ts, periods).
struct VarianceRatioOperation : public OrderedSeriesBase<1> {
	static vector<string> FieldNames() {
		return {"ratio", "stat", "pvalue"};
	}
	static LogicalType ReturnType() {
		return StatStructType<VarianceRatioOperation>();
	}
	static void ValidateParameter(idx_t, double value, bool valid) {
		StatRequireInteger("fin_variance_ratio", "periods", value, valid, 2.0);
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		const double periods = input_count > 2 ? row.v[2] : 2.0;
		if (!state.params_set) {
			ValidateParameter(2, periods, true);
		}
		SetParams(state, &periods, 1, "fin_variance_ratio");
		Intake(state, row);
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		vector<std::array<double, 2>> rows;
		StatSortedSeries<2>(*state.data, rows);
		const idx_t n = rows.size();
		if (state.params[0] >= double(n)) {
			return false;
		}
		const auto q = static_cast<idx_t>(state.params[0]);
		const double mean = StatMean(n, [&](idx_t t) { return rows[t][1]; });
		vector<double> deviation(n);
		double total = 0.0;
		for (idx_t t = 0; t < n; t++) {
			deviation[t] = rows[t][1] - mean;
			total += deviation[t] * deviation[t];
		}
		if (!(total > 0.0)) {
			return false;
		}
		double window = 0.0, overlapping = 0.0;
		for (idx_t t = 0; t < n; t++) {
			window += deviation[t] - (t >= q ? deviation[t - q] : 0.0);
			if (t + 1 >= q) {
				overlapping += window * window;
			}
		}
		const double nq = double(n), dq = double(q);
		const double m = dq * (nq - dq + 1.0) * (1.0 - dq / nq);
		out[0] = (overlapping / m) / (total / (nq - 1.0));
		double theta = 0.0;
		for (idx_t k = 1; k < q; k++) {
			double delta = 0.0;
			for (idx_t t = k; t < n; t++) {
				const double product = deviation[t] * deviation[t - k];
				delta += product * product;
			}
			const double weight = 2.0 * (dq - double(k)) / dq;
			theta += weight * weight * (delta / total / total);
		}
		if (theta > 0.0) {
			out[1] = (out[0] - 1.0) / std::sqrt(theta);
			out[2] = std::erfc(std::fabs(out[1]) / std::sqrt(2.0));
		}
		return true;
	}
};

// Engle's (1982) Lagrange multiplier test for volatility clustering: n R^2 of the regression of the squared
// demeaned returns on their own lags (statsmodels het_arch(r - mean, nlags)). Arguments (r, ts, lags).
struct ArchLmOperation : public OrderedSeriesBase<1> {
	static vector<string> FieldNames() {
		return {"stat", "pvalue", "lags"};
	}
	static LogicalType ReturnType() {
		return StatStructType<ArchLmOperation>();
	}
	static void ValidateParameter(idx_t, double value, bool valid) {
		StatRequireInteger("fin_arch_lm", "lags", value, valid, 1.0);
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		const double lags = input_count > 2 ? row.v[2] : 5.0;
		if (!state.params_set) {
			ValidateParameter(2, lags, true);
		}
		SetParams(state, &lags, 1, "fin_arch_lm");
		Intake(state, row);
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		vector<std::array<double, 2>> rows;
		StatSortedSeries<2>(*state.data, rows);
		const idx_t n = rows.size();
		if (2.0 * state.params[0] + 1.0 >= double(n)) {
			return false;
		}
		const auto lags = static_cast<idx_t>(state.params[0]);
		const double mean = StatMean(n, [&](idx_t t) { return rows[t][1]; });
		double scale = 0.0;
		for (auto &row : rows) {
			scale = std::max(scale, std::fabs(row[1] - mean));
		}
		if (!(scale > 0.0)) {
			return false;
		}
		vector<double> squares(n);
		for (idx_t t = 0; t < n; t++) {
			const double e = (rows[t][1] - mean) / scale;
			squares[t] = e * e;
		}
		const idx_t nobs = n - lags, k = lags + 1;
		vector<double> x(nobs * k), y(nobs), beta, se, residuals;
		for (idx_t i = 0; i < nobs; i++) {
			y[i] = squares[i + lags];
			x[i * k] = 1.0;
			for (idx_t l = 1; l <= lags; l++) {
				x[i * k + l] = squares[i + lags - l];
			}
		}
		if (!StatLeastSquares(x, y, nobs, k, beta, se, residuals)) {
			return false;
		}
		const double mean_y = StatMean(nobs, [&](idx_t i) { return y[i]; });
		double ssr = 0.0, sst = 0.0;
		for (idx_t i = 0; i < nobs; i++) {
			ssr += residuals[i] * residuals[i];
			sst += (y[i] - mean_y) * (y[i] - mean_y);
		}
		if (!(sst > 0.0)) {
			return false;
		}
		out[0] = double(nobs) * std::max(0.0, 1.0 - ssr / sst);
		out[1] = StatChiSquareSurvival(out[0], double(lags));
		out[2] = double(lags);
		return true;
	}
};

// Engle-Granger cointegration of y and x (statsmodels coint(y, x, trend='c', maxlag=max_lag, autolag=None)):
// least squares y = a + b x, then a Dickey-Fuller regression of the residuals without deterministic terms, with
// MacKinnon's (1994) p-value for two series. Arguments (y, x, ts, max_lag).
struct CointegrationOperation : public OrderedSeriesBase<2> {
	static vector<string> FieldNames() {
		return {"stat", "pvalue", "hedge_ratio", "intercept", "half_life"};
	}
	static LogicalType ReturnType() {
		return StatStructType<CointegrationOperation>();
	}
	static void ValidateParameter(idx_t, double value, bool valid) {
		StatRequireInteger("fin_cointegration", "max_lag", value, valid, 0.0);
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		const double max_lag = input_count > 3 ? row.v[3] : 1.0;
		if (!state.params_set) {
			ValidateParameter(3, max_lag, true);
		}
		SetParams(state, &max_lag, 1, "fin_cointegration");
		Intake(state, row);
	}
	static double PValue(double stat) {
		if (stat > 0.92) {
			return 1.0;
		}
		if (stat < -18.86) {
			return 0.0;
		}
		return StatNormalCdf(stat <= -2.62
		                         ? 2.92 + stat * (1.5012 + stat * 3.9796e-2)
		                         : 2.1945 + stat * (6.4695e-1 + stat * (-2.9198e-1 + stat * -4.2377e-2)));
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		vector<std::array<double, 3>> rows;
		StatSortedSeries<3>(*state.data, rows);
		const idx_t n = rows.size();
		if (n < 4 || 2.0 * state.params[0] + 3.0 >= double(n)) {
			return false;
		}
		const auto lags = static_cast<idx_t>(state.params[0]);
		vector<double> x(n * 2), y(n), beta, se, spread;
		double scale = 0.0;
		for (idx_t t = 0; t < n; t++) {
			y[t] = rows[t][1];
			x[t * 2] = 1.0;
			x[t * 2 + 1] = rows[t][2];
			scale = std::max(scale, std::fabs(rows[t][1]));
		}
		if (!StatLeastSquares(x, y, n, 2, beta, se, spread)) {
			return false;
		}
		// An exact linear relation leaves only rounding noise to test.
		double largest = 0.0;
		for (auto value : spread) {
			largest = std::max(largest, std::fabs(value));
		}
		if (!(largest > 1e-12 * scale)) {
			return false;
		}
		const idx_t nobs = n - 1 - lags, k = 1 + lags;
		vector<double> design(nobs * k), change(nobs), coefficients, errors, residuals;
		for (idx_t i = 0; i < nobs; i++) {
			const idx_t t = lags + i + 1;
			change[i] = spread[t] - spread[t - 1];
			design[i * k] = spread[t - 1];
			for (idx_t l = 1; l <= lags; l++) {
				design[i * k + l] = spread[t - l] - spread[t - l - 1];
			}
		}
		if (!StatLeastSquares(design, change, nobs, k, coefficients, errors, residuals) || !(errors[0] > 0.0)) {
			return false;
		}
		out[0] = coefficients[0] / errors[0];
		out[1] = PValue(out[0]);
		out[2] = beta[1];
		out[3] = beta[0];
		// AR(1) of the spread, as fin_half_life_mean_reversion fits it.
		vector<double> level((n - 1) * 2), step(n - 1);
		for (idx_t t = 1; t < n; t++) {
			level[(t - 1) * 2] = 1.0;
			level[(t - 1) * 2 + 1] = spread[t - 1];
			step[t - 1] = spread[t] - spread[t - 1];
		}
		if (StatLeastSquares(level, step, n - 1, 2, coefficients, errors, residuals)) {
			const double phi = 1.0 + coefficients[1];
			if (phi > 0.0 && phi < 1.0) {
				out[4] = std::log(0.5) / std::log(phi);
			}
		}
		return true;
	}
};

//===--------------------------------------------------------------------===//
// Brinson-Fachler attribution of one period
//===--------------------------------------------------------------------===//
struct BrinsonState {
	FinSum portfolio;
	FinSum benchmark;
	FinSum active_weight;
	FinSum allocation;
	FinSum selection;
	FinSum interaction;
	double count;
	bool invalid;
};

// Arguments (portfolio_weight, benchmark_weight, portfolio_return, benchmark_return), one row per segment. A NULL
// weight is zero. A segment that the portfolio does not hold needs no portfolio return.
struct BrinsonOperation : public RatioOperationBase {
	static constexpr idx_t CONFIG_START = 4;

	static vector<string> FieldNames() {
		return {"allocation", "selection", "interaction", "active_return"};
	}
	static LogicalType ReturnType() {
		return StatStructType<BrinsonOperation>();
	}
	template <class STATE>
	static void Initialize(STATE &state) {
		for (auto sum : {&state.portfolio, &state.benchmark, &state.active_weight, &state.allocation, &state.selection,
		                 &state.interaction}) {
			sum->Reset();
		}
		state.count = 0.0;
		state.invalid = false;
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		for (idx_t c = 0; c < 4; c++) {
			state.invalid = state.invalid || NonFinite(row, c);
		}
		const double wp = row.valid[0] ? row.v[0] : 0.0;
		const double wb = row.valid[1] ? row.v[1] : 0.0;
		if (wp == 0.0 && wb == 0.0) {
			return;
		}
		if (!row.valid[3] || (!row.valid[2] && wp != 0.0)) {
			state.invalid = true;
			return;
		}
		const double rb = row.v[3];
		const double rp = row.valid[2] && wp != 0.0 ? row.v[2] : rb;
		state.portfolio.Add(wp * rp);
		state.benchmark.Add(wb * rb);
		state.active_weight.Add(wp - wb);
		state.allocation.Add((wp - wb) * rb);
		state.selection.Add(wb * (rp - rb));
		state.interaction.Add((wp - wb) * (rp - rb));
		state.count += 1.0;
	}
	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &) {
		target.portfolio.Merge(source.portfolio);
		target.benchmark.Merge(source.benchmark);
		target.active_weight.Merge(source.active_weight);
		target.allocation.Merge(source.allocation);
		target.selection.Merge(source.selection);
		target.interaction.Merge(source.interaction);
		target.count += source.count;
		target.invalid = target.invalid || source.invalid;
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		if (state.count == 0.0) {
			return false;
		}
		// Weights with equal totals leave no active weight; rounding there must not scale the benchmark return.
		out[0] = state.allocation.Value() - state.active_weight.Value() * state.benchmark.Value();
		out[1] = state.selection.Value();
		out[2] = state.interaction.Value();
		out[3] = state.portfolio.Value() - state.benchmark.Value();
		return true;
	}
};

static void RegisterInferenceAggregates(ExtensionLoader &loader) {
	const auto DOUBLE = FinanceLogicalType(LogicalTypeId::DOUBLE);
	const auto BIGINT = FinanceLogicalType(LogicalTypeId::BIGINT);
	const auto VARCHAR = FinanceLogicalType(LogicalTypeId::VARCHAR);
	const auto BOOLEAN = FinanceLogicalType(LogicalTypeId::BOOLEAN);

	FinanceRegisterFunction(loader, StatStructAggregate<MeanTestState, OneSampleTTestOperation>(
	                                    "finance_ttest_1samp_internal", {DOUBLE, DOUBLE}));
	FinanceRegisterFunction(loader, StatStructAggregate<MeanTestState, TwoSampleTTestOperation>(
	                                    "finance_ttest_2samp_internal", {DOUBLE, DOUBLE, BOOLEAN}));
	FinanceRegisterFunction(loader, StatStructAggregate<MeanTestState, ZTestOperation>("finance_ztest_mean_internal",
	                                                                                 {DOUBLE, DOUBLE, DOUBLE}));
	FinanceRegisterFunction(
	    loader, StatStructAggregate<TrendState, TrendOperation>("finance_linear_trend_internal", {DOUBLE, DOUBLE}));
	FinRegisterSet(loader, "fin_jarque_bera",
	               {StatStructAggregate<FourMomentsState, JarqueBeraOperation>("fin_jarque_bera", {DOUBLE})});
	RegisterRatioAggregate<FourMomentsState, SharpeUncertaintyOperation<false>>(loader, "finance_sharpe_zscore_internal",
	                                                                            3);
	RegisterRatioAggregate<FourMomentsState, SharpeUncertaintyOperation<true>>(loader, "finance_track_record_internal",
	                                                                           3);
	RegisterRatioAggregate<ModiglianiState, ModiglianiOperation>(loader, "finance_m2_internal", 3);
	RegisterDrawdownRatio<DrawdownRatioKind::CALMAR>(loader, "finance_calmar_internal", 1);
	RegisterDrawdownRatio<DrawdownRatioKind::RECOVERY>(loader, "finance_recovery_factor_internal", 0);
	RegisterDrawdownRatio<DrawdownRatioKind::MARTIN>(loader, "finance_martin_ratio_internal", 2);
	FinanceRegisterFunction(loader, StatScalarAggregate<StatHistoryState, MadOperation>("finance_mad_internal", {DOUBLE}));
	FinanceRegisterFunction(loader, StatScalarAggregate<StatHistoryState, TailRatioOperation>(
	                                    "finance_tail_ratio_internal", {DOUBLE, DOUBLE, DOUBLE}));
	FinRegisterSet(loader, "fin_hill_tail_index",
	               {StatScalarAggregate<StatHistoryState, HillOperation>("fin_hill_tail_index", {DOUBLE}),
	                StatScalarAggregate<StatHistoryState, HillOperation>("fin_hill_tail_index", {DOUBLE, DOUBLE})});
	FinRegisterSet(loader, "fin_kupiec_test",
	               {StatStructAggregate<KupiecState, KupiecOperation>("fin_kupiec_test", {DOUBLE, DOUBLE}),
	                StatStructAggregate<KupiecState, KupiecOperation>("fin_kupiec_test", {DOUBLE, DOUBLE, DOUBLE})});
	FinRegisterSet(loader, "fin_brinson",
	               {StatStructAggregate<BrinsonState, BrinsonOperation>("fin_brinson", {DOUBLE, DOUBLE, DOUBLE, DOUBLE})});

	vector<AggregateFunction> christoffersen, durbin_watson, kpss, variance_ratio, arch_lm, cointegration;
	for (auto &key : StatOrderKeyTypes()) {
		christoffersen.push_back(StatStructAggregate<StatHistoryState, ChristoffersenOperation>(
		    "finance_christoffersen_internal", {DOUBLE, DOUBLE, key, DOUBLE}));
		durbin_watson.push_back(StatScalarAggregate<StatHistoryState, DurbinWatsonOperation>(
		    "finance_durbin_watson_internal", {DOUBLE, key}));
		kpss.push_back(
		    StatStructAggregate<StatHistoryState, KpssOperation>("finance_kpss_internal", {DOUBLE, key, VARCHAR, BIGINT}));
		variance_ratio.push_back(StatStructAggregate<StatHistoryState, VarianceRatioOperation>(
		    "finance_variance_ratio_internal", {DOUBLE, key, BIGINT}));
		arch_lm.push_back(
		    StatStructAggregate<StatHistoryState, ArchLmOperation>("finance_arch_lm_internal", {DOUBLE, key, BIGINT}));
		cointegration.push_back(StatStructAggregate<StatHistoryState, CointegrationOperation>(
		    "finance_cointegration_internal", {DOUBLE, DOUBLE, key, BIGINT}));
	}
	FinRegisterSet(loader, "finance_christoffersen_internal", std::move(christoffersen));
	FinRegisterSet(loader, "finance_durbin_watson_internal", std::move(durbin_watson));
	FinRegisterSet(loader, "finance_kpss_internal", std::move(kpss));
	FinRegisterSet(loader, "finance_variance_ratio_internal", std::move(variance_ratio));
	FinRegisterSet(loader, "finance_arch_lm_internal", std::move(arch_lm));
	FinRegisterSet(loader, "finance_cointegration_internal", std::move(cointegration));
}
