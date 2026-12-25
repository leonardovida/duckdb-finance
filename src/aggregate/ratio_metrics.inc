// Single aggregates behind the ratio macros (fin_alpha, fin_information_ratio,
// fin_cagr, fin_profit_factor, ...). A macro can only run over a window frame
// when its body holds one aggregate, so each of these keeps everything its macro
// needs in one fixed-size state. The macros validate rates and parameters.

// A value that an aggregate reads from a column but that must not change within a group.
struct FinGroupConstant {
	double value;
	bool set;

	void Reset() {
		value = 0.0;
		set = false;
	}

	void Set(double next, const char *name) {
		if (set && value != next) {
			throw InvalidInputException("%s must be constant within a group", name);
		}
		value = next;
		set = true;
	}
};

// Base for aggregates over rows with NULLs: a non-finite value makes the result
// NULL even when another column of the row is NULL.
struct RatioOperationBase : public FinOperationDefaults {
	static constexpr idx_t REQUIRED_ARGS = 0;
	static constexpr bool ORDER_DEPENDENT = false;

	static bool NullableArgument(idx_t) {
		return true;
	}

	static bool NonFinite(const FinRow &row, idx_t column) {
		return row.valid[column] && !std::isfinite(row.v[column]);
	}

	static void SetResult(double value, double &target, AggregateFinalizeData &finalize_data) {
		if (std::isfinite(value)) {
			target = value;
		} else {
			finalize_data.ReturnNull();
		}
	}

	template <class STATE>
	static void Destroy(STATE &, AggregateInputData &) {
	}
};

//===--------------------------------------------------------------------===//
// Alpha, alpha with beta, Treynor
//===--------------------------------------------------------------------===//
struct BetaRatioState {
	BetaState pairs;
	FinSum excess_y;
	FinSum excess_x;
	double excess_count;
	FinGroupConstant annualization;
	bool invalid;
};

// Arguments (r, benchmark_r, periodic_rate). Beta uses every complete pair and
// the mean excess returns use the pairs with a rate.
struct BetaRatioBase : public RatioOperationBase {
	template <class STATE>
	static void Initialize(STATE &state) {
		BetaOperation::Initialize(state.pairs);
		state.excess_y.Reset();
		state.excess_x.Reset();
		state.excess_count = 0.0;
		state.annualization.Reset();
		state.invalid = false;
	}

	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		if (input_count > 3 && row.valid[3]) {
			state.annualization.Set(row.v[3], "annualization");
		}
		if (NonFinite(row, 0) || NonFinite(row, 1)) {
			state.invalid = true;
		}
		if (!row.valid[0] || !row.valid[1]) {
			return;
		}
		BetaOperation::UpdateRow(state.pairs, row, input_count);
		if (!row.valid[2]) {
			return;
		}
		state.excess_y.Add(row.v[0] - row.v[2]);
		state.excess_x.Add(row.v[1] - row.v[2]);
		state.excess_count += 1.0;
	}

	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &input) {
		BetaOperation::Combine<BetaState, BetaOperation>(source.pairs, target.pairs, input);
		target.excess_y.Merge(source.excess_y);
		target.excess_x.Merge(source.excess_x);
		target.excess_count += source.excess_count;
		if (source.annualization.set) {
			target.annualization.Set(source.annualization.value, "annualization");
		}
		target.invalid = target.invalid || source.invalid;
	}

	static double Beta(const BetaRatioState &state) {
		const auto &pairs = state.pairs;
		if (pairs.invalid || pairs.count < 2.0 || !(pairs.m2x > 0.0)) {
			return std::numeric_limits<double>::quiet_NaN();
		}
		return pairs.cxy / pairs.m2x;
	}

	static double Alpha(const BetaRatioState &state) {
		return state.invalid ? std::numeric_limits<double>::quiet_NaN()
		                     : (state.excess_y.Value() - Beta(state) * state.excess_x.Value()) / state.excess_count;
	}
};

struct AlphaOperation : public BetaRatioBase {
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		SetResult(Alpha(state), target, finalize_data);
	}
};

struct TreynorOperation : public BetaRatioBase {
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		const auto beta = state.invalid ? 0.0 : Beta(state);
		SetResult(beta == 0.0 || !std::isfinite(beta) ? std::numeric_limits<double>::quiet_NaN()
		                      : state.excess_y.Value() / state.excess_count / beta,
		          target, finalize_data);
	}
};

struct AlphaBetaOperation : public BetaRatioBase {
	static LogicalType ReturnType() {
		child_list_t<LogicalType> children;
		children.emplace_back("alpha", LogicalType::DOUBLE);
		children.emplace_back("beta", LogicalType::DOUBLE);
		return LogicalType::STRUCT(std::move(children));
	}

	static Value ToValue(double value) {
		return std::isfinite(value) ? Value::DOUBLE(value) : Value(LogicalType::DOUBLE);
	}

	static void FinalizeStates(Vector &states, AggregateFinalizeInputData &, Vector &result, idx_t count,
	                           idx_t offset) {
		UnifiedVectorFormat sdata;
		FinanceToUnifiedFormat(states, count, sdata);
		auto state_ptrs = UnifiedVectorFormat::GetData<BetaRatioState *>(sdata);
		for (idx_t i = 0; i < count; i++) {
			const auto &state = *state_ptrs[sdata.sel->get_index(i)];
			child_list_t<Value> children;
			children.emplace_back("alpha", ToValue(Alpha(state) * state.annualization.value));
			children.emplace_back("beta", ToValue(Beta(state)));
			result.SetValue(i + offset, Value::STRUCT(std::move(children)));
		}
	}

	template <class T, class STATE>
	static void Finalize(STATE &, T &, AggregateFinalizeData &) {
		throw InternalException("fin_alpha_beta is finalized as a STRUCT");
	}
};

//===--------------------------------------------------------------------===//
// Information ratio, sample variance
//===--------------------------------------------------------------------===//
struct RatioMomentsState {
	FinMoments moments;
	FinGroupConstant ddof;
	bool invalid;
};

struct RatioMomentsBase : public RatioOperationBase {
	template <class STATE>
	static void Initialize(STATE &state) {
		state.moments.Reset();
		state.ddof.Reset();
		state.invalid = false;
	}

	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &) {
		target.moments.Merge(source.moments);
		if (source.ddof.set) {
			target.ddof.Set(source.ddof.value, "ddof");
		}
		target.invalid = target.invalid || source.invalid;
	}
};

// Mean over sample standard deviation of r - benchmark_r.
struct InformationRatioOperation : public RatioMomentsBase {
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		if (NonFinite(row, 0) || NonFinite(row, 1)) {
			state.invalid = true;
		} else if (row.valid[0] && row.valid[1]) {
			state.moments.Add(row.v[0] - row.v[1]);
		}
	}

	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		const auto &moments = state.moments;
		if (state.invalid || moments.count < 2.0 || !(moments.m2 > 0.0) || !std::isfinite(moments.m2)) {
			finalize_data.ReturnNull();
			return;
		}
		SetResult(moments.mean / std::sqrt(moments.m2 / (moments.count - 1.0)), target, finalize_data);
	}
};

// Arguments (x, ddof). A NULL, negative or non-finite ddof gives NULL.
struct SampleVarianceOperation : public RatioMomentsBase {
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		if (!row.valid[1] || !std::isfinite(row.v[1]) || row.v[1] < 0.0 || NonFinite(row, 0)) {
			state.invalid = true;
		} else if (row.valid[0]) {
			state.ddof.Set(row.v[1], "ddof");
			state.moments.Add(row.v[0]);
		}
	}

	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		const auto &moments = state.moments;
		if (state.invalid || moments.count == 0.0 || moments.count <= state.ddof.value) {
			finalize_data.ReturnNull();
			return;
		}
		// Rounding can leave m2 just below zero, but an overflowed m2 must give NULL.
		const auto m2 = std::isfinite(moments.m2) ? std::max(0.0, moments.m2) : moments.m2;
		SetResult(m2 / (moments.count - state.ddof.value), target, finalize_data);
	}
};

//===--------------------------------------------------------------------===//
// Sums of gains and losses, up and down capture
//===--------------------------------------------------------------------===//
struct GainLossState {
	FinSum gains;
	FinSum losses;
	FinSum total;
	double gain_count;
	double loss_count;
	bool invalid;
};

struct GainLossBase : public RatioOperationBase {
	template <class STATE>
	static void Initialize(STATE &state) {
		state.gains.Reset();
		state.losses.Reset();
		state.total.Reset();
		state.gain_count = state.loss_count = 0.0;
		state.invalid = false;
	}

	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &) {
		target.gains.Merge(source.gains);
		target.losses.Merge(source.losses);
		target.total.Merge(source.total);
		target.gain_count += source.gain_count;
		target.loss_count += source.loss_count;
		target.invalid = target.invalid || source.invalid;
	}

	// NULL without a denominator.
	static void SetRatio(const GainLossState &state, double numerator, double denominator, double &target,
	                     AggregateFinalizeData &finalize_data) {
		SetResult(state.invalid || denominator == 0.0 ? std::numeric_limits<double>::quiet_NaN()
		                                              : numerator / denominator,
		          target, finalize_data);
	}
};

// Arguments (r, benchmark_r): mean r over mean benchmark_r in periods where the benchmark rose (or fell).
template <bool UP>
struct CaptureOperation : public GainLossBase {
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		if (NonFinite(row, 0) || NonFinite(row, 1)) {
			state.invalid = true;
		} else if (row.valid[0] && row.valid[1] && (UP ? row.v[1] > 0.0 : row.v[1] < 0.0)) {
			state.gains.Add(row.v[0]);
			state.losses.Add(row.v[1]);
		}
	}

	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		SetRatio(state, state.gains.Value(), state.losses.Value(), target, finalize_data);
	}
};

//===--------------------------------------------------------------------===//
// Omega, profit factor, payoff ratio, gain to pain
//===--------------------------------------------------------------------===//
enum class GainLossKind : uint8_t { PROFIT_FACTOR, PAYOFF, GAIN_TO_PAIN };

template <GainLossKind KIND>
struct GainLossOperation : public GainLossBase {
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		if (!row.valid[0]) {
			return;
		}
		const auto value = row.v[0];
		if (!std::isfinite(value)) {
			state.invalid = true;
			return;
		}
		state.total.Add(value);
		if (value > 0.0) {
			state.gains.Add(value);
			state.gain_count += 1.0;
		} else if (value < 0.0) {
			state.losses.Add(-value);
			state.loss_count += 1.0;
		}
	}

	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		const auto losses = state.losses.Value();
		switch (KIND) {
		case GainLossKind::PROFIT_FACTOR:
			SetRatio(state, state.gains.Value(), losses, target, finalize_data);
			break;
		case GainLossKind::PAYOFF:
			// Without a gain 0 / 0 gives NULL.
			SetRatio(state, state.gains.Value() / state.gain_count, losses / state.loss_count, target, finalize_data);
			break;
		default:
			SetRatio(state, state.total.Value(), losses, target, finalize_data);
			break;
		}
	}
};

//===--------------------------------------------------------------------===//
// Compound growth of simple returns
//===--------------------------------------------------------------------===//
enum class GrowthKind : uint8_t { FACTOR, LOG, ANNUALIZED };

struct GrowthState {
	FinSum log_sum;
	double count;
	FinGroupConstant annualization;
	bool total_loss;
	bool invalid;
};

// FACTOR is prod(1 + r), LOG its logarithm (NULL after a total loss) and
// ANNUALIZED, with arguments (r, annualization), prod(1 + r)^(annualization / n) - 1.
template <GrowthKind KIND>
struct GrowthOperation : public RatioOperationBase {
	template <class STATE>
	static void Initialize(STATE &state) {
		state.log_sum.Reset();
		state.count = 0.0;
		state.annualization.Reset();
		state.total_loss = false;
		state.invalid = false;
	}

	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		if (!row.valid[0]) {
			return;
		}
		if (input_count > 1) {
			state.annualization.Set(row.v[1], "annualization");
		}
		const auto value = row.v[0];
		state.count += 1.0;
		if (!std::isfinite(value) || value < -1.0) {
			state.invalid = true;
		} else if (value == -1.0) {
			state.total_loss = true;
		} else {
			state.log_sum.Add(std::log1p(value));
		}
	}

	template <class STATE, class OP>
	static void Combine(const STATE &source, STATE &target, AggregateInputData &) {
		target.log_sum.Merge(source.log_sum);
		target.count += source.count;
		if (source.annualization.set) {
			target.annualization.Set(source.annualization.value, "annualization");
		}
		target.total_loss = target.total_loss || source.total_loss;
		target.invalid = target.invalid || source.invalid;
	}

	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		if (state.invalid || state.count == 0.0 || (state.total_loss && KIND == GrowthKind::LOG)) {
			finalize_data.ReturnNull();
			return;
		}
		if (state.total_loss) {
			target = KIND == GrowthKind::FACTOR ? 0.0 : -1.0;
			return;
		}
		const auto log_sum = state.log_sum.Value();
		if (KIND == GrowthKind::ANNUALIZED) {
			SetResult(std::expm1(log_sum * state.annualization.value / state.count), target, finalize_data);
		} else {
			SetResult(KIND == GrowthKind::FACTOR ? std::exp(log_sum) : log_sum, target, finalize_data);
		}
	}
};

template <class STATE, class OP>
static void RegisterRatioAggregate(ExtensionLoader &loader, const string &name, idx_t argument_count) {
	auto function = FinAggregate<STATE, OP>(name, FinDoubles(argument_count));
	function.SetNullHandling(FunctionNullHandling::SPECIAL_HANDLING);
	FinRegisterSet(loader, name, {std::move(function)});
}

static void RegisterRatioAggregates(ExtensionLoader &loader) {
	RegisterRatioAggregate<BetaRatioState, AlphaOperation>(loader, "finance_alpha_ratio_internal", 3);
	RegisterRatioAggregate<BetaRatioState, TreynorOperation>(loader, "finance_treynor_internal", 3);
	RegisterRatioAggregate<RatioMomentsState, InformationRatioOperation>(loader, "finance_information_internal", 2);
	RegisterRatioAggregate<RatioMomentsState, SampleVarianceOperation>(loader, "finance_variance_internal", 2);
	RegisterRatioAggregate<GainLossState, CaptureOperation<true>>(loader, "finance_up_capture_internal", 2);
	RegisterRatioAggregate<GainLossState, CaptureOperation<false>>(loader, "finance_down_capture_internal", 2);
	RegisterRatioAggregate<GainLossState, GainLossOperation<GainLossKind::PROFIT_FACTOR>>(
	    loader, "finance_profit_factor_internal", 1);
	RegisterRatioAggregate<GainLossState, GainLossOperation<GainLossKind::PAYOFF>>(loader, "finance_payoff_internal",
	                                                                             1);
	RegisterRatioAggregate<GainLossState, GainLossOperation<GainLossKind::GAIN_TO_PAIN>>(
	    loader, "finance_gain_to_pain_internal", 1);
	RegisterRatioAggregate<GrowthState, GrowthOperation<GrowthKind::FACTOR>>(loader, "finance_growth_internal", 1);
	RegisterRatioAggregate<GrowthState, GrowthOperation<GrowthKind::LOG>>(loader, "finance_log_growth_internal", 1);
	RegisterRatioAggregate<GrowthState, GrowthOperation<GrowthKind::ANNUALIZED>>(
	    loader, "finance_annualized_growth_internal", 2);

	auto alpha_beta = FinAggregate<BetaRatioState, AlphaBetaOperation>("finance_alpha_beta_internal", FinDoubles(4),
	                                                                  AlphaBetaOperation::ReturnType());
	alpha_beta.SetStateFinalizeCallback(AlphaBetaOperation::FinalizeStates);
	alpha_beta.SetNullHandling(FunctionNullHandling::SPECIAL_HANDLING);
	FinRegisterSet(loader, "finance_alpha_beta_internal", {std::move(alpha_beta)});
}
