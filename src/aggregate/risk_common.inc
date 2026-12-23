// Shared machinery for the returns/risk native aggregates.
//
// Operations implemented on top of this file see every input row as a FinRow of
// doubles. BOOLEAN inputs arrive as 0/1, integer inputs are widened, and VARCHAR
// configuration inputs (method names) are parsed by OP::ParseText once per
// distinct string pointer, so a constant method is parsed once per chunk rather
// than once per row.

constexpr idx_t FIN_MAX_AGGREGATE_ARGS = 8;

// Order-dependent aggregates consume one ordered stream per group: an ordered
// call `fin_x(v ORDER BY ts)` feeds a single state in order, and window frames
// are evaluated by the window callback. Two non-empty partial states therefore
// mean the rows reached the aggregate in an undefined order (an unordered call
// split across threads, or a window over the whole partition without ORDER BY),
// so Combine rejects the merge instead of returning a thread-dependent result.
static void FinRejectUnorderedCombine(const char *name) {
	throw InvalidInputException("%s: rows reached the aggregate in an undefined order. Use an ordered call such as "
	                            "%s(... ORDER BY ts) or a window with ORDER BY and a frame that ends at the current row",
	                            name, name);
}

struct FinRow {
	double v[FIN_MAX_AGGREGATE_ARGS];
	bool valid[FIN_MAX_AGGREGATE_ARGS];
};

struct FinTextCache {
	bool set[FIN_MAX_AGGREGATE_ARGS] = {false};
	string text[FIN_MAX_AGGREGATE_ARGS];
	double code[FIN_MAX_AGGREGATE_ARGS] = {0.0};
};

static bool FinTextEquals(string_t text, const char *literal) {
	auto size = text.GetSize();
	if (size != strlen(literal)) {
		return false;
	}
	auto data = text.GetData();
	for (idx_t i = 0; i < size; i++) {
		if (std::tolower(static_cast<unsigned char>(data[i])) != literal[i]) {
			return false;
		}
	}
	return true;
}

// Text configuration is compared against the previous row's value and parsed
// only when it changes, so a constant method costs one short comparison per row.
template <class OP>
static double FinParseCachedText(FinTextCache &cache, idx_t column, string_t text) {
	auto size = text.GetSize();
	if (cache.set[column] && cache.text[column].size() == size &&
	    (size == 0 || memcmp(cache.text[column].data(), text.GetData(), size) == 0)) {
		return cache.code[column];
	}
	cache.code[column] = OP::ParseText(column, text);
	cache.text[column].assign(text.GetData(), size);
	cache.set[column] = true;
	return cache.code[column];
}

// Order keys are only compared, never used as numbers. Casting nanosecond epochs or 64-bit ids to DOUBLE would
// round neighbouring keys above 2^53 to the same value, so integer keys map to the double with the same rank
// instead: a strictly increasing function onto the normal doubles. It is exact up to 9.21e18; keys beyond that
// share the last value.
static double FinOrderKey(int64_t key) {
	constexpr uint64_t FIRST_NORMAL = uint64_t(1) << 52;
	constexpr uint64_t LAST_FINITE = 0x7FEFFFFFFFFFFFFFULL;
	const auto magnitude = key < 0 ? uint64_t(0) - static_cast<uint64_t>(key) : static_cast<uint64_t>(key);
	const auto bits = std::min(magnitude + FIRST_NORMAL, LAST_FINITE);
	double result;
	memcpy(&result, &bits, sizeof(result));
	return key < 0 ? -result : result;
}

static double FinOrderKey(hugeint_t key) {
	int64_t value;
	if (!Hugeint::TryCast<int64_t>(key, value)) {
		value = key.upper < 0 ? NumericLimits<int64_t>::Minimum() : NumericLimits<int64_t>::Maximum();
	}
	return FinOrderKey(value);
}

template <class OP>
static void FinReadValue(const_data_ptr_t base, PhysicalType type, idx_t index, FinRow &row, idx_t column,
                         FinTextCache &cache) {
	switch (type) {
	case PhysicalType::DOUBLE:
		row.v[column] = reinterpret_cast<const double *>(base)[index];
		break;
	case PhysicalType::BOOL:
		row.v[column] = reinterpret_cast<const bool *>(base)[index] ? 1.0 : 0.0;
		break;
	case PhysicalType::INT32:
		row.v[column] = static_cast<double>(reinterpret_cast<const int32_t *>(base)[index]);
		break;
	case PhysicalType::INT64: {
		const auto value = reinterpret_cast<const int64_t *>(base)[index];
		row.v[column] = OP::IsOrderKey(column) ? FinOrderKey(value) : static_cast<double>(value);
		break;
	}
	case PhysicalType::INT128:
		row.v[column] = FinOrderKey(reinterpret_cast<const hugeint_t *>(base)[index]);
		break;
	case PhysicalType::INTERVAL: {
		// Intervals (e.g. half-lives) are read as microseconds; months count as 30 days.
		int64_t micros;
		auto interval = reinterpret_cast<const interval_t *>(base)[index];
		row.v[column] = Interval::TryGetMicro(interval, micros) ? static_cast<double>(micros)
		                                                       : std::numeric_limits<double>::quiet_NaN();
		break;
	}
	case PhysicalType::VARCHAR: {
		// Point at the string_t header and parse once per distinct string.
		auto text = reinterpret_cast<const string_t *>(base)[index];
		row.v[column] = FinParseCachedText<OP>(cache, column, text);
		break;
	}
	default:
		throw InternalException("Unsupported finance aggregate argument type");
	}
}

// A row counts when its leading value columns are non-NULL and every other
// argument is non-NULL unless the operation accepts NULL for it (for example a
// NULL GARCH seed meaning "use the sample variance"). This matches DuckDB's
// default of skipping rows with any NULL argument.
template <class OP>
static bool FinRowCounts(const FinRow &row, idx_t input_count) {
	for (idx_t c = 0; c < input_count; c++) {
		if (!row.valid[c] && (c < OP::REQUIRED_ARGS || !OP::NullableArgument(c))) {
			return false;
		}
	}
	return true;
}

template <class STATE, class OP, class STATE_ACCESS>
static void FinUpdateLoop(Vector inputs[], idx_t input_count, idx_t count, STATE_ACCESS &&state_for_row) {
	D_ASSERT(input_count <= FIN_MAX_AGGREGATE_ARGS);
	UnifiedVectorFormat formats[FIN_MAX_AGGREGATE_ARGS];
	PhysicalType types[FIN_MAX_AGGREGATE_ARGS];
	bool all_valid_doubles = true;
	for (idx_t c = 0; c < input_count; c++) {
		FinanceToUnifiedFormat(inputs[c], count, formats[c]);
		types[c] = inputs[c].GetType().InternalType();
		all_valid_doubles = all_valid_doubles && types[c] == PhysicalType::DOUBLE && !formats[c].validity.CanHaveNull();
	}
	FinRow row;
	if (all_valid_doubles) {
		// Common numeric chunks need neither per-row NULL checks nor type
		// dispatch. Still follow each selection vector for constants and slices.
		std::fill_n(row.valid, input_count, true);
		for (idx_t i = 0; i < count; i++) {
			for (idx_t c = 0; c < input_count; c++) {
				auto &format = formats[c];
				row.v[c] = UnifiedVectorFormat::GetData<double>(format)[format.sel->get_index(i)];
			}
			OP::UpdateRow(state_for_row(i), row, input_count);
		}
		return;
	}
	FinTextCache cache;
	idx_t indexes[FIN_MAX_AGGREGATE_ARGS];
	for (idx_t i = 0; i < count; i++) {
		for (idx_t c = 0; c < input_count; c++) {
			indexes[c] = formats[c].sel->get_index(i);
			row.valid[c] = formats[c].validity.RowIsValid(indexes[c]);
		}
		if (!FinRowCounts<OP>(row, input_count)) {
			continue;
		}
		for (idx_t c = 0; c < input_count; c++) {
			if (row.valid[c]) {
				FinReadValue<OP>(formats[c].data, types[c], indexes[c], row, c, cache);
			} else {
				row.v[c] = std::numeric_limits<double>::quiet_NaN();
			}
		}
		OP::UpdateRow(state_for_row(i), row, input_count);
	}
}

template <class STATE, class OP>
static void FinScatterUpdate(Vector inputs[], AggregateInputData &, idx_t input_count, Vector &states, idx_t count) {
	UnifiedVectorFormat sdata;
	FinanceToUnifiedFormat(states, count, sdata);
	auto state_values = UnifiedVectorFormat::GetData<STATE *>(sdata);
	FinUpdateLoop<STATE, OP>(inputs, input_count, count,
	                         [&](idx_t i) -> STATE & { return *state_values[sdata.sel->get_index(i)]; });
}

template <class STATE, class OP>
static void FinSimpleUpdate(Vector inputs[], AggregateInputData &, idx_t input_count, data_ptr_t state_ptr,
                            idx_t count) {
	auto &state = *reinterpret_cast<STATE *>(state_ptr);
	FinUpdateLoop<STATE, OP>(inputs, input_count, count, [&](idx_t) -> STATE & { return state; });
}

//===--------------------------------------------------------------------===//
// Window support
//===--------------------------------------------------------------------===//
// A frame-by-frame window evaluator. Running frames (fixed start, growing end)
// are updated incrementally; any other frame is rebuilt from the frame rows into
// the same local state, so no per-row history copies are made and memory stays
// bounded by one frame.
struct FinWindowAux {
	const ColumnDataCollection *inputs = nullptr;
	ColumnDataScanState scan;
	unique_ptr<DataChunk> page;
	bool has_prev = false;
	idx_t prev_start = 0;
	idx_t prev_end = 0;
	FinTextCache cache;
	// Decoded rows of the current single frame, kept so that a sliding frame
	// only reads the rows entering it from the collection.
	struct CachedRow {
		idx_t index;
		FinRow row;
	};
	std::deque<CachedRow> rows;
	bool rows_valid = false;
	idx_t rows_start = 0;
	idx_t rows_end = 0;

	void Initialize(const WindowPartitionInput &partition) {
		if (page && inputs == partition.inputs) {
			return;
		}
		D_ASSERT(partition.inputs);
		inputs = partition.inputs;
		scan = ColumnDataScanState();
		page = make_uniq<DataChunk>();
		inputs->InitializeScan(scan, partition.column_ids);
		inputs->InitializeScanChunk(scan, *page);
		has_prev = false;
		cache = FinTextCache();
		rows.clear();
		rows_valid = false;
	}

	idx_t Seek(idx_t row_idx) {
		if (!(row_idx < scan.next_row_index && scan.current_row_index <= row_idx)) {
			inputs->Seek(row_idx, scan, *page);
		}
		return row_idx - scan.current_row_index;
	}

	// Decodes one row; returns false (without decoding) when the row does not count.
	template <class OP>
	bool Read(idx_t row_idx, FinRow &row) {
		auto offset = Seek(row_idx);
		const auto column_count = page->ColumnCount();
		for (idx_t c = 0; c < column_count; c++) {
			row.valid[c] = FlatVector::Validity(page->data[c]).RowIsValid(offset);
		}
		if (!FinRowCounts<OP>(row, column_count)) {
			return false;
		}
		for (idx_t c = 0; c < column_count; c++) {
			auto &vector = page->data[c];
			if (row.valid[c]) {
				FinReadValue<OP>(FlatVector::GetData(vector), vector.GetType().InternalType(), offset, row, c, cache);
			} else {
				row.v[c] = std::numeric_limits<double>::quiet_NaN();
			}
		}
		return true;
	}
};

template <class OP, bool VALUE_REPLAY>
struct FinReplayer {
	template <class STATE, class ROWS>
	static void Run(STATE &state, const ROWS &rows, idx_t input_count) {
		for (const auto &cached : rows) {
			OP::UpdateRow(state, cached.row, input_count);
		}
	}
};

template <class OP>
struct FinReplayer<OP, true> {
	template <class STATE, class ROWS>
	static void Run(STATE &state, const ROWS &rows, idx_t input_count) {
		if (rows.empty()) {
			return;
		}
		const auto &first = rows.front().row;
		OP::UpdateRow(state, first, input_count);
		for (auto it = rows.begin() + 1; it != rows.end(); ++it) {
			const auto &row = it->row;
			bool same = true;
			for (idx_t c = 1; c < input_count; c++) {
				same = same && row.valid[c] == first.valid[c] &&
				       (row.v[c] == first.v[c] || (std::isnan(row.v[c]) && std::isnan(first.v[c])));
			}
			if (same) {
				OP::AddValue(state, row.v[0]);
			} else {
				OP::UpdateRow(state, row, input_count);
			}
		}
	}
};

template <class STATE, class OP, class RESULT_TYPE>
static void FinWindow(AggregateInputData &aggr_input_data, const WindowPartitionInput &partition, const_data_ptr_t,
                      data_ptr_t l_state, const SubFrames &frames, Vector &result, idx_t rid) {
	auto &state = *reinterpret_cast<STATE *>(l_state);
	if (!state.window) {
		state.window = new FinWindowAux();
	}
	auto &aux = *state.window;
	aux.Initialize(partition);
	const auto input_count = partition.column_ids.size();
	const auto &filter_mask = partition.filter_mask;
	FinRow row;
	auto feed = [&](idx_t begin, idx_t end) {
		for (idx_t i = begin; i < end; i++) {
			if (!filter_mask.RowIsValid(i)) {
				continue;
			}
			if (aux.template Read<OP>(i, row)) {
				OP::UpdateRow(state, row, input_count);
			}
		}
	};
	const bool incremental = OP::WINDOW_INCREMENTAL && aux.has_prev && frames.size() == 1 &&
	                         frames[0].start == aux.prev_start && frames[0].end >= aux.prev_end;
	if (incremental) {
		// Running frame: append the rows that entered the frame.
		feed(aux.prev_end, frames[0].end);
		aux.rows_valid = false;
	} else if (frames.size() == 1) {
		// Any other single frame: slide the decoded row cache, then rebuild the
		// state from the cached frame rows.
		const auto start = frames[0].start;
		const auto end = frames[0].end;
		if (!aux.rows_valid || start < aux.rows_start || end < aux.rows_end || start > aux.rows_end) {
			aux.rows.clear();
			aux.rows_start = aux.rows_end = start;
		}
		while (!aux.rows.empty() && aux.rows.front().index < start) {
			aux.rows.pop_front();
		}
		for (idx_t i = aux.rows_end; i < end; i++) {
			if (!filter_mask.RowIsValid(i)) {
				continue;
			}
			if (aux.template Read<OP>(i, row)) {
				aux.rows.push_back({i, row});
			}
		}
		aux.rows_start = start;
		aux.rows_end = end;
		aux.rows_valid = true;
		OP::WindowReset(state);
		FinReplayer<OP, OP::VALUE_REPLAY>::Run(state, aux.rows, input_count);
	} else {
		aux.rows_valid = false;
		OP::WindowReset(state);
		for (const auto &frame : frames) {
			feed(frame.start, frame.end);
		}
	}
	aux.has_prev = frames.size() == 1;
	if (aux.has_prev) {
		aux.prev_start = frames[0].start;
		aux.prev_end = frames[0].end;
	}
	AggregateFinalizeInputData finalize_input(aggr_input_data.function, aggr_input_data.bind_data,
	                                          aggr_input_data.allocator);
	AggregateFinalizeData finalize_data(result, finalize_input);
	finalize_data.result_idx = rid;
	auto rdata = FlatVector::GetDataMutable<RESULT_TYPE>(result);
	OP::template Finalize<RESULT_TYPE, STATE>(state, rdata[rid], finalize_data);
}

//===--------------------------------------------------------------------===//
// Bind: constant validation
//===--------------------------------------------------------------------===//
template <class OP>
static unique_ptr<FunctionData> FinValidatingBind(BindAggregateFunctionInput &input) {
	auto &argument_types = input.GetBoundFunction().GetArguments();
	// Constant configuration is validated once at bind so invalid settings fail
	// even on empty input. Non-constant configuration (for example macro
	// parameters) is validated by UpdateRow.
	for (idx_t c = OP::REQUIRED_ARGS; c < input.GetArguments().size(); c++) {
		auto constant = input.TryGetConstant(c);
		if (!constant) {
			continue;
		}
		auto &value = *constant;
		if (value.IsNull()) {
			OP::ValidateParameter(c, std::numeric_limits<double>::quiet_NaN(), false);
			continue;
		}
		if (argument_types[c].id() == LogicalTypeId::VARCHAR) {
			auto text = StringValue::Get(value.DefaultCastAs(LogicalType::VARCHAR));
			OP::ValidateParameter(c, OP::ParseText(c, string_t(text.c_str(), static_cast<uint32_t>(text.size()))), true);
		} else if (argument_types[c].id() == LogicalTypeId::BOOLEAN) {
			OP::ValidateParameter(c, BooleanValue::Get(value.DefaultCastAs(LogicalType::BOOLEAN)) ? 1.0 : 0.0, true);
		} else {
			OP::ValidateParameter(c, DoubleValue::Get(value.DefaultCastAs(LogicalType::DOUBLE)), true);
		}
	}
	return nullptr;
}

// Default hooks for operations without text or extra parameter validation.
struct FinOperationDefaults {
	//! Whether a column only orders the rows (see FinOrderKey).
	static bool IsOrderKey(idx_t) {
		return false;
	}
	// True when the state is a plain value history: window replay then validates
	// the configuration once and appends the remaining values directly.
	static constexpr bool VALUE_REPLAY = false;
	static bool NullableArgument(idx_t) {
		return false;
	}

	static double ParseText(idx_t, string_t) {
		throw InternalException("finance aggregate has no text parameter");
	}
	static void ValidateParameter(idx_t, double, bool) {
	}
	static bool RankFrames(const SubFrames &) {
		return true;
	}
};

template <class STATE, class OP, class RESULT_TYPE = double>
static AggregateFunction FinAggregate(const string &name, vector<LogicalType> arguments,
                                      const LogicalType &return_type = LogicalType(LogicalTypeId::DOUBLE)) {
	AggregateFunction result(std::move(arguments), return_type, AggregateFunction::StateSize<STATE>,
	                         AggregateFunction::StateInitialize<STATE, OP, AggregateDestructorType::LEGACY>,
	                         FinScatterUpdate<STATE, OP>, AggregateFunction::StateCombine<STATE, OP>,
	                         AggregateFunction::StateFinalize<STATE, RESULT_TYPE, OP>,
	                         FunctionNullHandling::DEFAULT_NULL_HANDLING,
	                         FinClusterUpdate<FinSimpleUpdate<STATE, OP>, FinScatterUpdate<STATE, OP>>);
	result.SetStateDestructorCallback(AggregateFunction::StateDestroy<STATE, OP>);
	result.SetBindCallback(FinValidatingBind<OP>);
	result.SetOrderDependent(OP::ORDER_DEPENDENT ? AggregateOrderDependent::ORDER_DEPENDENT
	                                             : AggregateOrderDependent::NOT_ORDER_DEPENDENT);
	result.name = FinanceFunctionName(name);
	return result;
}

// History-keeping aggregates also get a frame-by-frame window callback.
template <class STATE, class OP, class RESULT_TYPE = double>
static AggregateFunction FinWindowAggregate(const string &name, vector<LogicalType> arguments,
                                            const LogicalType &return_type = LogicalType(LogicalTypeId::DOUBLE)) {
	auto result = FinAggregate<STATE, OP, RESULT_TYPE>(name, std::move(arguments), return_type);
	result.SetWindowCallback(FinWindow<STATE, OP, RESULT_TYPE>);
	return result;
}

static vector<LogicalType> FinDoubles(idx_t count) {
	return vector<LogicalType>(count, LogicalType(LogicalTypeId::DOUBLE));
}

static void FinRegisterSet(ExtensionLoader &loader, const string &name, vector<AggregateFunction> functions) {
	AggregateFunctionSet set(FinanceFunctionName(name));
	for (auto &function : functions) {
		set.AddFunction(std::move(function));
	}
	FinanceRegisterFunction(loader, std::move(set));
}

//===--------------------------------------------------------------------===//
// Numeric helpers
//===--------------------------------------------------------------------===//
// Geometric de-annualization of an annual rate: (1 + rate)^(1 / periods) - 1.
static double FinPeriodicRate(double annual_rate, double annualization) {
	if (annual_rate == 0.0) {
		return 0.0;
	}
	if (!std::isfinite(annual_rate) || annual_rate <= -1.0) {
		return std::numeric_limits<double>::quiet_NaN();
	}
	return std::expm1(std::log1p(annual_rate) / annualization);
}

struct FinPeriodicRateCache {
	double rate = 0.0;
	double annualization = 0.0;
	double periodic = 0.0;
	bool set = false;

	double Get(double annual_rate, double periodicity) {
		if (!set || rate != annual_rate || annualization != periodicity) {
			rate = annual_rate;
			annualization = periodicity;
			periodic = FinPeriodicRate(annual_rate, periodicity);
			set = true;
		}
		return periodic;
	}
};

// Welford running moments with Chan et al. pairwise merging.
struct FinMoments {
	double count;
	double mean;
	double m2;

	void Reset() {
		count = 0.0;
		mean = 0.0;
		m2 = 0.0;
	}

	void Add(double value) {
		count += 1.0;
		auto delta = value - mean;
		mean += delta / count;
		m2 += delta * (value - mean);
	}

	void Merge(const FinMoments &other) {
		if (other.count == 0.0) {
			return;
		}
		if (count == 0.0) {
			*this = other;
			return;
		}
		auto total = count + other.count;
		auto delta = other.mean - mean;
		mean += delta * (other.count / total);
		m2 += other.m2 + delta * delta * (count * other.count / total);
		count = total;
	}
};

// Neumaier-compensated sum.
struct FinSum {
	double sum;
	double correction;

	void Reset() {
		sum = 0.0;
		correction = 0.0;
	}

	void Add(double value) {
		auto next = sum + value;
		correction += std::abs(sum) >= std::abs(value) ? (sum - next) + value : (value - next) + sum;
		sum = next;
	}

	void Merge(const FinSum &other) {
		Add(other.sum);
		Add(other.correction);
	}

	double Value() const {
		return sum + correction;
	}
};

// Standard normal quantile: Acklam's rational approximation refined by one
// Halley step against erfc, accurate to about 1e-15 relative.
static double FinNormalQuantile(double p) {
	if (!(p > 0.0 && p < 1.0)) {
		return std::numeric_limits<double>::quiet_NaN();
	}
	static const double a[] = {-3.969683028665376e+01, 2.209460984245205e+02, -2.759285104469687e+02,
	                           1.383577518672690e+02,  -3.066479806614716e+01, 2.506628277459239e+00};
	static const double b[] = {-5.447609879822406e+01, 1.615858368580409e+02, -1.556989798598866e+02,
	                           6.680131188771972e+01,  -1.328068155288572e+01};
	static const double c[] = {-7.784894002430293e-03, -3.223964580411365e-01, -2.400758277161838e+00,
	                           -2.549732539343734e+00, 4.374664141464968e+00,  2.938163982698783e+00};
	static const double d[] = {7.784695709041462e-03, 3.224671290700398e-01, 2.445134137142996e+00,
	                           3.754408661907416e+00};
	double x;
	if (p < 0.02425) {
		auto q = std::sqrt(-2.0 * std::log(p));
		x = (((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) /
		    ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1.0);
	} else if (p > 1.0 - 0.02425) {
		auto q = std::sqrt(-2.0 * std::log1p(-p));
		x = -(((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) /
		    ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1.0);
	} else {
		auto q = p - 0.5;
		auto r = q * q;
		x = (((((a[0] * r + a[1]) * r + a[2]) * r + a[3]) * r + a[4]) * r + a[5]) * q /
		    (((((b[0] * r + b[1]) * r + b[2]) * r + b[3]) * r + b[4]) * r + 1.0);
	}
	constexpr double SQRT_2PI = 2.50662827463100050242;
	constexpr double SQRT_HALF = 0.70710678118654752440;
	for (int iteration = 0; iteration < 2; iteration++) {
		auto e = 0.5 * std::erfc(-x * SQRT_HALF) - p;
		auto u = e * SQRT_2PI * std::exp(0.5 * x * x);
		x = x - u / (1.0 + 0.5 * x * u);
	}
	return x;
}

static double FinNormalPdf(double x) {
	constexpr double INV_SQRT_2PI = 0.39894228040143267794;
	return INV_SQRT_2PI * std::exp(-0.5 * x * x);
}

// Linear-interpolation quantile position (quantile_cont / numpy 'linear').
// Positions within 1e-9 of an order statistic snap to it so that 1 - 0.9 =
// 0.09999999999999998 does not exclude the order statistic it names.
static double FinQuantilePosition(double quantile, idx_t n) {
	auto position = quantile * static_cast<double>(n - 1);
	auto rounded = std::round(position);
	if (std::abs(position - rounded) <= 1e-9 * std::max(1.0, rounded)) {
		position = rounded;
	}
	return std::min(std::max(position, 0.0), static_cast<double>(n - 1));
}

// Continuous quantile; partially reorders values.
static double FinContinuousQuantile(vector<double> &values, double quantile) {
	D_ASSERT(!values.empty());
	if (values.size() == 1) {
		return values[0];
	}
	auto position = FinQuantilePosition(quantile, values.size());
	auto lower = static_cast<idx_t>(std::floor(position));
	auto fraction = position - static_cast<double>(lower);
	std::nth_element(values.begin(), values.begin() + lower, values.end());
	auto lower_value = values[lower];
	if (fraction == 0.0 || lower + 1 >= values.size()) {
		return lower_value;
	}
	auto upper_value = *std::min_element(values.begin() + lower + 1, values.end());
	return ConvexCombination(lower_value, upper_value, fraction);
}

//===--------------------------------------------------------------------===//
// Rank-indexed window frames
//===--------------------------------------------------------------------===//
// History aggregates whose result depends only on order statistics and sums
// over value ranges evaluate windows from a partition-wide rank index instead of
// rescanning every frame. Window init decodes the partition once and sorts its
// entries; each thread's local state keeps Fenwick trees of per-rank counts and
// compensated mass sums for the rows inside its current frame. Moving a frame
// costs O(log n) per row entering or leaving it, so running and sliding frames
// are O(n log n) per partition instead of O(n^2) or O(n w).
//
// An operation using the index provides:
//   RANK_CONFIG_COLUMN    first argument that is configuration (constant per frame)
//   RANK_SCALE_MASSES     scale masses by a power of two so the largest is below 1
//   RankEntry(row, context, key, mass) -> FinRankEntry: how a counted row enters
//                         a frame; context carries a running value across the
//                         partition's counted rows in order and starts at 1
//   RankConfigure(state, parameters) copies a validated configuration
//   RankWindow(parameters) whether that configuration uses the index
//   RankFrames(frames)    whether this frame can be read from the index
//   RankFinalize(parameters, frame, target, finalize_data)
enum class FinRankEntry : uint8_t { SKIP, ENTRY, INVALID };

static uint64_t FinNextRankPartitionId() {
	static std::atomic<uint64_t> next_id {0};
	return ++next_id;
}

struct FinRankPartition {
	static constexpr uint32_t SKIP = std::numeric_limits<uint32_t>::max(); // row does not enter frames
	static constexpr uint32_t INVALID = SKIP - 1;                         // row makes its frames NULL

	uint64_t id = 0;
	idx_t columns = 0;
	vector<double> keys;    // entry keys in ascending (key, mass) order; equal entries share a rank
	vector<double> masses;  // the mass one row of each rank adds to the frame sums
	vector<uint32_t> ranks; // per partition row: rank, SKIP or INVALID
	FinRow configuration;   // the first counted row; every counted row shares its configuration
	bool counted = false;
	// False when the configuration varies across rows (frames are then validated
	// one at a time by the generic evaluator) or when mass sums could overflow or
	// lose precision.
	bool usable = true;

	template <class OP>
	void Build(const WindowPartitionInput &partition) {
		id = FinNextRankPartitionId();
		columns = partition.column_ids.size();
		FinWindowAux aux;
		aux.Initialize(partition);
		const auto count = partition.count;
		if (count >= INVALID) {
			usable = false;
			return;
		}
		ranks.assign(count, SKIP);
		struct Entry {
			double key;
			double mass;
			uint32_t row;
		};
		vector<Entry> entries;
		entries.reserve(count);
		FinRow row;
		double max_mass = 0.0;
		double min_mass = std::numeric_limits<double>::infinity();
		double context = 1.0;
		for (idx_t i = 0; i < count; i++) {
			if (!partition.filter_mask.RowIsValid(i) || !aux.Read<OP>(i, row)) {
				continue;
			}
			if (!counted) {
				configuration = row;
				counted = true;
			} else if (!SameConfiguration(row, OP::RANK_CONFIG_COLUMN)) {
				usable = false;
				return;
			}
			double key, mass;
			auto kind = OP::RankEntry(row, context, key, mass);
			if (kind == FinRankEntry::INVALID) {
				ranks[i] = INVALID;
			} else if (kind == FinRankEntry::ENTRY) {
				max_mass = std::max(max_mass, std::fabs(mass));
				if (mass != 0.0) {
					min_mass = std::min(min_mass, std::fabs(mass));
				}
				entries.push_back({key, mass, static_cast<uint32_t>(i)});
			}
		}
		int exponent = 0;
		if (OP::RANK_SCALE_MASSES && max_mass > 0.0) {
			// Exact power-of-two scaling keeps equal or integral weights exact.
			std::frexp(max_mass, &exponent);
			if (std::ldexp(min_mass, -exponent) < std::numeric_limits<double>::min()) {
				usable = false;
				return;
			}
			max_mass = std::ldexp(max_mass, -exponent);
		}
		if (max_mass > std::numeric_limits<double>::max() / (4.0 * static_cast<double>(entries.size() + 1))) {
			usable = false;
			return;
		}
		std::sort(entries.begin(), entries.end(), [](const Entry &lhs, const Entry &rhs) {
			return lhs.key < rhs.key || (lhs.key == rhs.key && lhs.mass < rhs.mass);
		});
		for (const auto &entry : entries) {
			if (keys.empty() || keys.back() != entry.key || masses.back() != std::ldexp(entry.mass, -exponent)) {
				keys.push_back(entry.key);
				masses.push_back(std::ldexp(entry.mass, -exponent));
			}
			ranks[entry.row] = static_cast<uint32_t>(keys.size() - 1);
		}
	}

	bool SameConfiguration(const FinRow &row, idx_t first_column) const {
		for (idx_t c = first_column; c < columns; c++) {
			if (row.valid[c] != configuration.valid[c] ||
			    (row.valid[c] && memcmp(&row.v[c], &configuration.v[c], sizeof(double)) != 0)) {
				return false;
			}
		}
		return true;
	}
};

struct FinRankFrame {
	const FinRankPartition *partition = nullptr;
	uint64_t partition_id = 0;
	vector<int64_t> counts; // Fenwick trees over ranks, 1-based
	vector<FinSum> sums;
	idx_t step = 0; // highest power of two <= number of keys
	bool enabled = false; // the partition's configuration uses the index
	double parameters[4] = {0.0, 0.0, 0.0, 0.0};
	int64_t total = 0;
	int64_t invalid = 0;
	idx_t start = 0;
	idx_t end = 0;

	// Returns true when the frame was (re)attached to a new partition.
	bool Attach(const FinRankPartition &shared) {
		if (partition == &shared && partition_id == shared.id) {
			return false;
		}
		partition = &shared;
		partition_id = shared.id;
		const auto size = shared.keys.size();
		counts.assign(size + 1, 0);
		sums.assign(size + 1, FinSum {0.0, 0.0});
		step = 1;
		while (step * 2 <= size) {
			step *= 2;
		}
		total = invalid = 0;
		start = end = 0;
		return true;
	}

	void Toggle(idx_t row, int64_t sign) {
		auto rank = partition->ranks[row];
		if (rank == FinRankPartition::SKIP) {
			return;
		}
		if (rank == FinRankPartition::INVALID) {
			invalid += sign;
			return;
		}
		total += sign;
		const auto value = sign > 0 ? partition->masses[rank] : -partition->masses[rank];
		for (idx_t i = rank + 1; i < counts.size(); i += i & (~i + 1)) {
			counts[i] += sign;
			sums[i].Add(value);
		}
	}

	void Toggle(idx_t begin, idx_t finish, int64_t sign) {
		for (idx_t i = begin; i < finish; i++) {
			Toggle(i, sign);
		}
	}

	// Moves the frame to [new_start, new_end), touching only rows that leave or enter it.
	void Move(idx_t new_start, idx_t new_end) {
		Toggle(start, std::min(end, new_start), -1);
		Toggle(std::max(start, new_end), end, -1);
		Toggle(new_start, std::min(new_end, start), 1);
		Toggle(std::max(new_start, end), new_end, 1);
		start = new_start;
		end = new_end;
	}

	// Moves the frame to cover the subframes: the hull is kept incrementally and
	// the gaps between subframes (EXCLUDE) are removed until Restore().
	void Move(const SubFrames &frames) {
		idx_t hull_start = 0, hull_end = 0;
		bool any = false;
		for (const auto &frame : frames) {
			if (frame.start >= frame.end) {
				continue;
			}
			hull_start = any ? std::min(hull_start, frame.start) : frame.start;
			hull_end = any ? std::max(hull_end, frame.end) : frame.end;
			any = true;
		}
		if (!any) {
			hull_start = hull_end = start;
		}
		Move(hull_start, hull_end);
		ToggleGaps(frames, -1);
	}

	void Restore(const SubFrames &frames) {
		ToggleGaps(frames, 1);
	}

	void ToggleGaps(const SubFrames &frames, int64_t sign) {
		bool any = false;
		idx_t previous_end = 0;
		for (const auto &frame : frames) {
			if (frame.start >= frame.end) {
				continue;
			}
			if (any && frame.start > previous_end) {
				Toggle(previous_end, frame.start, sign);
			}
			previous_end = any ? std::max(previous_end, frame.end) : frame.end;
			any = true;
		}
	}

	// The k-th smallest value (0-based) in the frame; requires k < total.
	double Select(idx_t k) const {
		idx_t position = 0;
		auto remaining = static_cast<int64_t>(k) + 1;
		for (auto bit = step; bit > 0; bit >>= 1) {
			auto next = position + bit;
			if (next < counts.size() && counts[next] < remaining) {
				position = next;
				remaining -= counts[next];
			}
		}
		return partition->keys[position];
	}

	// Linear-interpolation quantile of the frame values, as FinContinuousQuantile.
	double Quantile(double quantile) const {
		const auto n = static_cast<idx_t>(total);
		if (n == 1) {
			return Select(0);
		}
		auto position = FinQuantilePosition(quantile, n);
		auto lower = static_cast<idx_t>(std::floor(position));
		auto fraction = position - static_cast<double>(lower);
		auto lower_value = Select(lower);
		if (fraction == 0.0 || lower + 1 >= n) {
			return lower_value;
		}
		return ConvexCombination(lower_value, Select(lower + 1), fraction);
	}

	// Rank of the first key >= value (Below) or > value (AtMost).
	idx_t RankBelow(double value) const {
		return std::lower_bound(partition->keys.begin(), partition->keys.end(), value) - partition->keys.begin();
	}
	idx_t RankAtMost(double value) const {
		return std::upper_bound(partition->keys.begin(), partition->keys.end(), value) - partition->keys.begin();
	}

	// Number of frame values with rank < rank.
	int64_t PrefixCount(idx_t rank) const {
		int64_t result = 0;
		for (idx_t i = rank; i > 0; i -= i & (~i + 1)) {
			result += counts[i];
		}
		return result;
	}

	FinSum PrefixSum(idx_t rank) const {
		FinSum result {0.0, 0.0};
		for (idx_t i = rank; i > 0; i -= i & (~i + 1)) {
			result.Merge(sums[i]);
		}
		return result;
	}

	// Sum of frame values with rank in [lower, upper).
	double RangeSum(idx_t lower, idx_t upper) const {
		if (lower >= upper) {
			return 0.0;
		}
		auto high = PrefixSum(upper);
		auto low = PrefixSum(lower);
		return (high.sum - low.sum) + (high.correction - low.correction);
	}

	// The first rank whose cumulative frame mass reaches target, or the number of
	// keys when none does; before receives the mass of the frame ranks below it.
	idx_t SearchMass(double target, FinSum &before) const {
		idx_t position = 0;
		before = FinSum {0.0, 0.0};
		for (auto bit = step; bit > 0; bit >>= 1) {
			auto next = position + bit;
			if (next >= counts.size()) {
				continue;
			}
			auto trial = before;
			trial.Merge(sums[next]);
			if (trial.Value() < target) {
				position = next;
				before = trial;
			}
		}
		return position;
	}
};

template <class STATE, class OP>
static void FinRankWindowInit(AggregateInputData &, const WindowPartitionInput &partition, data_ptr_t g_state) {
	auto &state = *reinterpret_cast<STATE *>(g_state);
	delete state.rank_partition;
	state.rank_partition = new FinRankPartition();
	state.rank_partition->template Build<OP>(partition);
}

// Window evaluation with a rank-indexed frame. A partition whose configuration
// varies by row, whose configuration needs the full sample, or whose sums could
// overflow falls back to the frame-by-frame evaluator.
template <class STATE, class OP, class RESULT_TYPE>
static void FinRankWindow(AggregateInputData &aggr_input_data, const WindowPartitionInput &partition,
                          const_data_ptr_t g_state, data_ptr_t l_state, const SubFrames &frames, Vector &result,
                          idx_t rid) {
	auto shared = g_state ? reinterpret_cast<const STATE *>(g_state)->rank_partition : nullptr;
	auto &state = *reinterpret_cast<STATE *>(l_state);
	if (!shared || !shared->usable) {
		FinWindow<STATE, OP, RESULT_TYPE>(aggr_input_data, partition, g_state, l_state, frames, result, rid);
		return;
	}
	if (!state.rank_frame) {
		state.rank_frame = new FinRankFrame();
	}
	auto &frame = *state.rank_frame;
	if (frame.Attach(*shared)) {
		frame.enabled = true;
		if (shared->counted) {
			// Validate the shared configuration exactly as a row update would, in a
			// separate state: the frame-by-frame evaluator owns the local state.
			STATE configuration;
			OP::Initialize(configuration);
			try {
				OP::UpdateRow(configuration, shared->configuration, shared->columns);
				OP::RankConfigure(configuration, frame.parameters);
			} catch (...) {
				OP::Destroy(configuration, aggr_input_data);
				throw;
			}
			OP::Destroy(configuration, aggr_input_data);
			frame.enabled = OP::RankWindow(frame.parameters);
		}
	}
	if (!frame.enabled || !OP::RankFrames(frames)) {
		// The rank path never changes the state after attaching, so the
		// frame-by-frame evaluator can continue from its own previous frame.
		FinWindow<STATE, OP, RESULT_TYPE>(aggr_input_data, partition, g_state, l_state, frames, result, rid);
		return;
	}
	frame.Move(frames);
	AggregateFinalizeInputData finalize_input(aggr_input_data.function, aggr_input_data.bind_data,
	                                          aggr_input_data.allocator);
	AggregateFinalizeData finalize_data(result, finalize_input);
	finalize_data.result_idx = rid;
	if (frame.invalid > 0 || frame.total == 0) {
		finalize_data.ReturnNull();
	} else {
		OP::RankFinalize(frame.parameters, frame, FlatVector::GetDataMutable<RESULT_TYPE>(result)[rid],
		                 finalize_data);
	}
	frame.Restore(frames);
}

template <class STATE, class OP, class RESULT_TYPE = double>
static AggregateFunction FinRankWindowAggregate(const string &name, vector<LogicalType> arguments,
                                                const LogicalType &return_type = LogicalType(LogicalTypeId::DOUBLE)) {
	auto result = FinAggregate<STATE, OP, RESULT_TYPE>(name, std::move(arguments), return_type);
	result.SetWindowCallback(FinRankWindow<STATE, OP, RESULT_TYPE>);
	result.SetWindowInitCallback(FinRankWindowInit<STATE, OP>);
	return result;
}
