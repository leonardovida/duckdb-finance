static void FinanceVersionFunction(DataChunk &args, ExpressionState &state, Vector &result) {
	result.SetVectorType(VectorType::CONSTANT_VECTOR);
#ifdef EXT_VERSION_FINANCE
	string version = "finance ";
	version += EXT_VERSION_FINANCE;
#else
	string version = "finance-dev";
#endif
	ConstantVector::GetData<string_t>(result)[0] = StringVector::AddString(result, version);
}

static void UnaryDoubleFunction(DataChunk &args, ExpressionState &, Vector &result, double (*func)(double)) {
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		return func(input.GetDouble(0, row));
	});
}

static void BinaryDoubleFunction(DataChunk &args, ExpressionState &, Vector &result,
                                 double (*func)(double, double)) {
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		return func(input.GetDouble(0, row), input.GetDouble(1, row));
	});
}

static void NormPDFFunction(DataChunk &args, ExpressionState &state, Vector &result) {
	UnaryDoubleFunction(args, state, result, NormPDF);
}
static void NormCDFFunction(DataChunk &args, ExpressionState &state, Vector &result) {
	UnaryDoubleFunction(args, state, result, NormCDF);
}
static void NormInvFunction(DataChunk &args, ExpressionState &state, Vector &result) {
	UnaryDoubleFunction(args, state, result, NormInv);
}
static void StudentTCdfFunction(DataChunk &args, ExpressionState &state, Vector &result) {
	BinaryDoubleFunction(args, state, result, StudentTCDF);
}
static void StudentTInvFunction(DataChunk &args, ExpressionState &state, Vector &result) {
	BinaryDoubleFunction(args, state, result, StudentTInv);
}
static void Chi2CdfFunction(DataChunk &args, ExpressionState &state, Vector &result) {
	BinaryDoubleFunction(args, state, result, Chi2CDF);
}
static void Chi2InvFunction(DataChunk &args, ExpressionState &state, Vector &result) {
	BinaryDoubleFunction(args, state, result, Chi2Inv);
}

static void SafeDivFunction(DataChunk &args, ExpressionState &, Vector &result) {
	// A NULL fallback only matters when the denominator is zero.
	auto divide = [&](const PreparedInputs &input, idx_t row) {
		double den = input.GetDouble(1, row);
		if (den == 0.0) {
			if (args.ColumnCount() == 3 && !input.IsNull(2, row)) {
				return input.GetDouble(2, row);
			}
			return std::numeric_limits<double>::quiet_NaN();
		}
		return input.GetDouble(0, row) / den;
	};
	ExecuteDouble(args, result, divide, 2);
}

static void BpsFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteDouble(args, result, [](const PreparedInputs &input, idx_t row) { return input.GetDouble(0, row) * 10000.0; });
}

static void FromBpsFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteDouble(args, result, [](const PreparedInputs &input, idx_t row) { return input.GetDouble(0, row) / 10000.0; });
}

static void ClipFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteDouble(args, result, [](const PreparedInputs &input, idx_t row) {
		double x = input.GetDouble(0, row);
		double lower = input.GetDouble(1, row);
		double upper = input.GetDouble(2, row);
		if (!(lower <= upper)) {
			return FIN_NAN;
		}
		return std::min(std::max(x, lower), upper);
	});
}

//! Allow for floating-point error at grid boundaries, without ever rounding
//! away a substantial fraction of a tick on fine grids.
static double RoundToTick(double price, double tick, TickMode mode) {
	if (!IsFinite(price) || !IsFinite(tick) || !(tick > 0.0)) {
		return FIN_NAN;
	}
	double inverse = std::round(1.0 / tick);
	bool reciprocal = IsFinite(inverse) && inverse >= 1.0 && 1.0 / inverse == tick;
	double scaled = reciprocal ? price * inverse : price / tick;
	if (!IsFinite(scaled)) {
		// The tick is smaller than the spacing between representable prices.
		return price;
	}
	double boundary = mode == TickMode::NEAREST ? std::round(scaled * 2.0) * 0.5 : std::round(scaled);
	double tolerance = std::min(0.125, 2.0 * std::numeric_limits<double>::epsilon() * std::fabs(scaled));
	if (std::fabs(scaled - boundary) <= tolerance) {
		scaled = boundary;
	}
	double steps;
	switch (mode) {
	case TickMode::UP:
		steps = std::ceil(scaled);
		break;
	case TickMode::DOWN:
		steps = std::floor(scaled);
		break;
	default:
		steps = std::round(scaled);
		break;
	}
	// Divide by the integer reciprocal for decimal ticks (0.01, 0.05, 0.25) so 113 ticks of 0.01 is exactly 1.13.
	return reciprocal ? steps / inverse : steps * tick;
}

static void RoundToTickFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ConfigArg<TickMode> mode(args, 2, ParseTickMode, TickMode::NEAREST);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		return RoundToTick(input.GetDouble(0, row), input.GetDouble(1, row), mode.Get(input, row));
	});
}
