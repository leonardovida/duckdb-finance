//===--------------------------------------------------------------------===//
// OHLC bar aggregates behind fin_ohlc, fin_ohlcv and fin_ohlcv_rollup
//===--------------------------------------------------------------------===//
// One pass keeps the whole bar in one fixed-size state that merges in any order,
// so bars run in parallel GROUP BYs and over any window frame. Open and close
// are the prices at the first and last key; ties on the key pick the smaller
// open and the larger close. A row with a NULL argument is skipped; a non-finite
// price or volume makes the bar NULL. A group without rows gives a bar of NULLs.
enum class FinBarKind : uint8_t { PRICE, PRICE_VOLUME, BARS };

template <class KEY>
struct FinBarState {
	KEY first_key;
	KEY last_key;
	double open;
	double high;
	double low;
	double close;
	FinCompensatedSum volume;
	FinCompensatedSum notional;
	bool is_set;
	bool invalid;
	bool invalid_vwap;
};

template <class KEY, FinBarKind KIND>
struct FinBarOperation {
	using STATE = FinBarState<KEY>;
	static constexpr idx_t VALUES = KIND == FinBarKind::PRICE ? 1 : (KIND == FinBarKind::PRICE_VOLUME ? 2 : 5);

	template <class S>
	static void Initialize(S &state) {
		state.volume.Clear();
		state.notional.Clear();
		state.is_set = state.invalid = state.invalid_vwap = false;
	}

	static void AddFirst(STATE &state, const KEY &key, double open) {
		if (LessThan::Operation(key, state.first_key)) {
			state.first_key = key;
			state.open = open;
		} else if (open < state.open && Equals::Operation(key, state.first_key)) {
			state.open = open;
		}
	}

	static void AddLast(STATE &state, const KEY &key, double close) {
		if (GreaterThan::Operation(key, state.last_key)) {
			state.last_key = key;
			state.close = close;
		} else if (close > state.close && Equals::Operation(key, state.last_key)) {
			state.close = close;
		}
	}

	static void UpdateRow(STATE &state, const double *row, const KEY &key) {
		for (idx_t c = 0; c < VALUES; c++) {
			if (!std::isfinite(row[c])) {
				state.invalid = true;
				return;
			}
		}
		const bool bars = KIND == FinBarKind::BARS;
		auto open = row[0];
		auto high = bars ? row[1] : open;
		auto low = bars ? row[2] : open;
		auto close = bars ? row[3] : open;
		if (!state.is_set) {
			state.first_key = state.last_key = key;
			state.open = open;
			state.high = high;
			state.low = low;
			state.close = close;
			state.is_set = true;
		} else {
			state.high = std::max(state.high, high);
			state.low = std::min(state.low, low);
			AddFirst(state, key, open);
			AddLast(state, key, close);
		}
		if (KIND != FinBarKind::PRICE) {
			state.volume.Add(row[VALUES - 1]);
		}
		if (KIND == FinBarKind::PRICE_VOLUME) {
			auto notional = row[0] * row[1];
			// As fin_vwap: a negative volume or an overflowing notional has no VWAP.
			if (row[1] < 0.0 || !std::isfinite(notional)) {
				state.invalid_vwap = true;
			} else {
				state.notional.Add(notional);
			}
		}
	}

	template <class S, class OP>
	static void Combine(const S &source, S &target, AggregateInputData &) {
		target.invalid = target.invalid || source.invalid;
		if (!source.is_set) {
			return;
		}
		if (!target.is_set) {
			auto invalid = target.invalid;
			target = source;
			target.invalid = invalid;
			return;
		}
		target.high = std::max(target.high, source.high);
		target.low = std::min(target.low, source.low);
		AddFirst(target, source.first_key, source.open);
		AddLast(target, source.last_key, source.close);
		target.volume.Add(source.volume);
		target.notional.Add(source.notional);
		target.invalid_vwap = target.invalid_vwap || source.invalid_vwap;
	}
};

template <class OP, class STATE_ACCESS>
static void FinBarUpdateRows(Vector inputs[], idx_t count, STATE_ACCESS &&state_for_row) {
	using KEY = decltype(OP::STATE::first_key);
	constexpr idx_t N = OP::VALUES;
	UnifiedVectorFormat formats[N];
	const double *data[N];
	for (idx_t c = 0; c < N; c++) {
		FinanceToUnifiedFormat(inputs[c], count, formats[c]);
		data[c] = UnifiedVectorFormat::GetData<double>(formats[c]);
	}
	UnifiedVectorFormat key_format;
	FinanceToUnifiedFormat(inputs[N], count, key_format);
	auto keys = UnifiedVectorFormat::GetData<KEY>(key_format);
	double row[N];
	for (idx_t i = 0; i < count; i++) {
		auto key_index = key_format.sel->get_index(i);
		if (key_format.validity.RowIsValid(key_index) && FinReadDoubleRow(formats, data, i, row)) {
			OP::UpdateRow(state_for_row(i), row, keys[key_index]);
		}
	}
}

template <class OP>
static void FinBarScatter(Vector inputs[], AggregateInputData &, idx_t, Vector &states, idx_t count) {
	UnifiedVectorFormat sdata;
	FinanceToUnifiedFormat(states, count, sdata);
	auto state_values = UnifiedVectorFormat::GetData<typename OP::STATE *>(sdata);
	FinBarUpdateRows<OP>(inputs, count, [&](idx_t i) -> typename OP::STATE & {
		return *state_values[sdata.sel->get_index(i)];
	});
}

template <class OP>
static void FinBarSimpleUpdate(Vector inputs[], AggregateInputData &, idx_t, data_ptr_t state_ptr, idx_t count) {
	auto &state = *reinterpret_cast<typename OP::STATE *>(state_ptr);
	FinBarUpdateRows<OP>(inputs, count, [&](idx_t) -> typename OP::STATE & { return state; });
}

template <class OP, FinBarKind KIND>
static void FinBarFinalize(Vector &states, AggregateFinalizeInputData &, Vector &result, idx_t count, idx_t offset) {
	UnifiedVectorFormat sdata;
	FinanceToUnifiedFormat(states, count, sdata);
	auto state_values = UnifiedVectorFormat::GetData<typename OP::STATE *>(sdata);
	auto &children = StructVector::GetEntries(result);
	for (idx_t i = 0; i < count; i++) {
		auto &state = *state_values[sdata.sel->get_index(i)];
		auto row = i + offset;
		if (state.invalid) {
			FlatVector::SetNull(result, row, true);
			continue;
		}
		double values[] = {state.open, state.high, state.low, state.close, state.volume.Value(), 0.0};
		if (KIND == FinBarKind::PRICE_VOLUME) {
			values[5] = state.invalid_vwap ? std::numeric_limits<double>::quiet_NaN()
			                               : state.notional.Value() / values[4];
		}
		for (idx_t f = 0; f < children.size(); f++) {
			if (state.is_set && std::isfinite(values[f])) {
				FlatVector::GetDataMutable<double>(children[f])[row] = values[f];
			} else {
				FlatVector::SetNull(children[f], row, true);
			}
		}
	}
}

template <class KEY, FinBarKind KIND>
static void AddBarOverload(AggregateFunctionSet &set, const string &name, LogicalTypeId key_type) {
	using OP = FinBarOperation<KEY, KIND>;
	using STATE = FinBarState<KEY>;
	child_list_t<LogicalType> fields;
	for (auto field : {"open", "high", "low", "close", "volume", "vwap"}) {
		if (fields.size() < (KIND == FinBarKind::PRICE ? 4 : (KIND == FinBarKind::PRICE_VOLUME ? 6 : 5))) {
			fields.emplace_back(field, FinanceLogicalType(LogicalTypeId::DOUBLE));
		}
	}
	vector<LogicalType> arguments(OP::VALUES, FinanceLogicalType(LogicalTypeId::DOUBLE));
	arguments.push_back(FinanceLogicalType(key_type));
	AggregateFunction function(arguments, LogicalType::STRUCT(std::move(fields)), AggregateFunction::StateSize<STATE>,
	                           AggregateFunction::StateInitialize<STATE, OP>, FinBarScatter<OP>,
	                           AggregateFunction::StateCombine<STATE, OP>, FinBarFinalize<OP, KIND>,
	                           FunctionNullHandling::DEFAULT_NULL_HANDLING,
	                           FinClusterUpdate<FinBarSimpleUpdate<OP>, FinBarScatter<OP>>);
	function.SetOrderDependent(AggregateOrderDependent::NOT_ORDER_DEPENDENT);
	set.AddFunction(NamedAggregateFunction(name, std::move(function)));
}

// The same key types as finance_first_by_internal: exact overloads for nanosecond and 128-bit keys.
template <FinBarKind KIND>
static void RegisterBarAggregate(ExtensionLoader &loader, const string &name) {
	AggregateFunctionSet set(FinanceFunctionName(name));
	AddBarOverload<int64_t, KIND>(set, name, LogicalTypeId::BIGINT);
	AddBarOverload<double, KIND>(set, name, LogicalTypeId::DOUBLE);
	AddBarOverload<date_t, KIND>(set, name, LogicalTypeId::DATE);
	AddBarOverload<timestamp_t, KIND>(set, name, LogicalTypeId::TIMESTAMP);
	AddBarOverload<timestamp_tz_t, KIND>(set, name, LogicalTypeId::TIMESTAMP_TZ);
	AddBarOverload<timestamp_ns_t, KIND>(set, name, LogicalTypeId::TIMESTAMP_NS);
	AddBarOverload<hugeint_t, KIND>(set, name, LogicalTypeId::HUGEINT);
	AddBarOverload<uhugeint_t, KIND>(set, name, LogicalTypeId::UHUGEINT);
	FinanceRegisterFunction(loader, std::move(set));
}

static void RegisterBarAggregates(ExtensionLoader &loader) {
	RegisterBarAggregate<FinBarKind::PRICE>(loader, "finance_ohlc_internal");
	RegisterBarAggregate<FinBarKind::PRICE_VOLUME>(loader, "finance_ohlcv_internal");
	RegisterBarAggregate<FinBarKind::BARS>(loader, "finance_ohlcv_rollup_internal");
}
