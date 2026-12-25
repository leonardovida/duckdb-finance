//===--------------------------------------------------------------------===//
// Covariance transforms, concentration measures, Kelly weights and p-value adjustment. Shape errors, NULL elements
// and non-finite input return NULL for that row.
//===--------------------------------------------------------------------===//

enum class ShrinkTarget : uint8_t { DIAGONAL, IDENTITY, CONSTANT_CORRELATION };

static ShrinkTarget ParseShrinkTarget(const string &target) {
	auto normalized = NormalizeCompact(target);
	if (normalized == "diagonal") {
		return ShrinkTarget::DIAGONAL;
	}
	if (normalized == "identity") {
		return ShrinkTarget::IDENTITY;
	}
	if (normalized == "constantcorrelation") {
		return ShrinkTarget::CONSTANT_CORRELATION;
	}
	throw InvalidInputException("unknown target '%s'; expected 'diagonal', 'identity' or 'constant_correlation'", target);
}

//! Square, symmetric (to 1e-10 relative) and finite, with a non-negative diagonal.
static bool ReadSymmetricMatrix(const MatrixArg &arg, const PreparedInputs &input, idx_t row, idx_t &n,
                                vector<double> &out) {
	idx_t cols;
	if (!PortfolioReadMatrix(arg, input, row, n, cols, out) || n == 0 || n != cols || !IsSymmetric(out, n, 1e-10)) {
		return false;
	}
	for (idx_t i = 0; i < n; i++) {
		if (out[i * n + i] < 0.0) {
			return false;
		}
	}
	return true;
}

//! Runs `kernel(row, matrix, n)`, which changes the symmetric matrix of argument 0 in place, for every row.
template <class KERNEL>
static void SymmetricMatrixFunction(DataChunk &args, Vector &result, const PreparedInputs &input, KERNEL kernel) {
	const auto count = args.size();
	const auto constant = AllInputsConstant(args);
	const auto row_count = constant && count > 0 ? idx_t(1) : count;
	MatrixArg matrix_arg(args, input, 0);
	MatrixResultWriter writer(result, constant);
	vector<double> matrix;
	for (idx_t row = 0; row < row_count; row++) {
		idx_t n;
		if (input.HasNull(row) || !ReadSymmetricMatrix(matrix_arg, input, row, n, matrix) || !kernel(row, matrix, n) ||
		    !AllFinite(matrix)) {
			writer.SetNull(row, count);
			continue;
		}
		writer.Write(row, matrix.data(), n, n);
	}
	writer.Finish();
}

static void CovToCorrFunction(DataChunk &args, ExpressionState &, Vector &result) {
	PreparedInputs input(args);
	SymmetricMatrixFunction(args, result, input, [](idx_t, vector<double> &matrix, idx_t n) {
		vector<double> vol(n);
		for (idx_t i = 0; i < n; i++) {
			vol[i] = std::sqrt(matrix[i * n + i]);
			if (!(vol[i] > 0.0)) {
				return false;
			}
		}
		for (idx_t i = 0; i < n; i++) {
			for (idx_t j = 0; j < n; j++) {
				auto &value = matrix[i * n + j];
				value = i == j ? 1.0 : std::max(-1.0, std::min(1.0, value / vol[i] / vol[j]));
			}
		}
		return true;
	});
}

static void CorrToCovFunction(DataChunk &args, ExpressionState &, Vector &result) {
	PreparedInputs input(args);
	DoubleListArg vol_arg(args, input, 1);
	vector<double> vol;
	SymmetricMatrixFunction(args, result, input, [&](idx_t row, vector<double> &matrix, idx_t n) {
		if (!PortfolioReadVector(vol_arg, input, row, vol) || vol.size() != n) {
			return false;
		}
		for (auto value : vol) {
			if (value < 0.0) {
				return false;
			}
		}
		for (idx_t i = 0; i < n; i++) {
			for (idx_t j = 0; j < n; j++) {
				// The product of the volatilities first, so that the result is exactly symmetric.
				matrix[i * n + j] *= vol[i] * vol[j];
			}
		}
		return true;
	});
}

//! (1 - intensity) cov + intensity target.
static void ShrinkCovFunction(DataChunk &args, ExpressionState &, Vector &result) {
	PreparedInputs input(args);
	ConfigArg<ShrinkTarget> target_arg(args, 2, ParseShrinkTarget, ShrinkTarget::DIAGONAL);
	vector<double> vol;
	SymmetricMatrixFunction(args, result, input, [&](idx_t row, vector<double> &matrix, idx_t n) {
		const auto target = target_arg.Get(input, row);
		const double intensity = OptionalDouble(input, 1, row, 0.1);
		if (!(intensity >= 0.0 && intensity <= 1.0)) {
			throw InvalidInputException("intensity must be between 0 and 1");
		}
		double trace = 0.0, correlations = 0.0;
		vol.resize(n);
		for (idx_t i = 0; i < n; i++) {
			trace += matrix[i * n + i];
			vol[i] = std::sqrt(matrix[i * n + i]);
			if (target == ShrinkTarget::CONSTANT_CORRELATION && !(vol[i] > 0.0)) {
				return false;
			}
			for (idx_t j = 0; j < i && target == ShrinkTarget::CONSTANT_CORRELATION; j++) {
				correlations += matrix[i * n + j] / vol[i] / vol[j];
			}
		}
		const double average = n > 1 ? correlations / (0.5 * double(n) * double(n - 1)) : 0.0;
		for (idx_t i = 0; i < n; i++) {
			for (idx_t j = 0; j < n; j++) {
				auto &value = matrix[i * n + j];
				double shrunk = 0.0;
				if (i == j) {
					shrunk = target == ShrinkTarget::IDENTITY ? trace / double(n) : value;
				} else if (target == ShrinkTarget::CONSTANT_CORRELATION) {
					shrunk = average * (vol[i] * vol[j]);
				}
				value = (1.0 - intensity) * value + intensity * shrunk;
			}
		}
		return true;
	});
}

//! Weighted average volatility over portfolio volatility.
static void DiversificationRatioFunction(DataChunk &args, ExpressionState &, Vector &result) {
	PreparedInputs input(args);
	DoubleListArg weights(args, input, 0);
	MatrixArg matrix(args, input, 1);
	vector<double> cov;
	ExecuteDouble(args, result, [&](const PreparedInputs &in, idx_t row) {
		const auto entry = weights.Entry(in, row);
		const double vol = PortfolioVolatility(PortfolioVariance(weights, entry, matrix, matrix.Entry(in, row)));
		idx_t rows, cols;
		if (!(vol > 0.0) || !matrix.Read(matrix.Entry(in, row), rows, cols, cov)) {
			return FIN_NAN;
		}
		double sum = 0.0;
		for (idx_t i = 0; i < rows; i++) {
			sum += std::fabs(weights.values[entry.offset + i]) * std::sqrt(cov[i * cols + i]);
		}
		return sum / vol;
	});
}

//! Inverse Herfindahl index of the absolute weights: (sum |w|)^2 / sum w^2.
static void EffectivePositionsFunction(DataChunk &args, ExpressionState &, Vector &result) {
	PreparedInputs input(args);
	DoubleListArg weights(args, input, 0);
	ExecuteDouble(args, result, [&](const PreparedInputs &in, idx_t row) {
		const auto entry = weights.Entry(in, row);
		if (weights.HasNullElement(entry)) {
			return FIN_NAN;
		}
		double largest = 0.0;
		for (idx_t i = 0; i < entry.length; i++) {
			const double weight = std::fabs(weights.values[entry.offset + i]);
			if (!IsFinite(weight)) {
				return FIN_NAN;
			}
			largest = std::max(largest, weight);
		}
		double sum = 0.0, squares = 0.0;
		for (idx_t i = 0; i < entry.length; i++) {
			const double weight = std::fabs(weights.values[entry.offset + i]) / largest;
			sum += weight;
			squares += weight * weight;
		}
		return sum * sum / squares;
	});
}

//! fraction * inverse(cov) (mu - risk_free): growth-optimal weights, which need not sum to one.
static void KellyWeightsFunction(DataChunk &args, ExpressionState &, Vector &result) {
	PreparedInputs input(args);
	const auto count = args.size();
	const auto constant = AllInputsConstant(args);
	const auto row_count = constant && count > 0 ? idx_t(1) : count;
	DoubleListArg mu_arg(args, input, 0);
	MatrixArg cov_arg(args, input, 1);
	ListResultWriter writer(result, constant);
	vector<double> mu, cov, factor;
	for (idx_t row = 0; row < row_count; row++) {
		idx_t n;
		if (input.HasNull(row) || !PortfolioReadVector(mu_arg, input, row, mu) ||
		    !ReadSymmetricMatrix(cov_arg, input, row, n, cov) || mu.size() != n || !PortfolioCholesky(cov, n, factor)) {
			writer.SetNull(row, count);
			continue;
		}
		const double risk_free = OptionalDouble(input, 2, row, 0.0);
		const double fraction = OptionalDouble(input, 3, row, 1.0);
		for (auto &value : mu) {
			value = fraction * (value - risk_free);
		}
		const auto weights = PortfolioCholeskySolve(factor, n, mu);
		if (!AllFinite(weights)) {
			writer.SetNull(row, count);
			continue;
		}
		std::copy(weights.begin(), weights.end(), writer.Begin(n));
		writer.Commit(row, n);
	}
	writer.Finish();
}

enum class PValueAdjustment : uint8_t { BENJAMINI_HOCHBERG, HOLM, BONFERRONI };

static PValueAdjustment ParsePValueAdjustment(const string &method) {
	auto normalized = NormalizeCompact(method);
	if (normalized == "bh" || normalized == "fdrbh" || normalized == "benjaminihochberg") {
		return PValueAdjustment::BENJAMINI_HOCHBERG;
	}
	if (normalized == "holm") {
		return PValueAdjustment::HOLM;
	}
	if (normalized == "bonferroni") {
		return PValueAdjustment::BONFERRONI;
	}
	throw InvalidInputException("unknown method '%s'; expected 'bh', 'holm' or 'bonferroni'", method);
}

static void AdjustPValuesFunction(DataChunk &args, ExpressionState &, Vector &result) {
	PreparedInputs input(args);
	const auto count = args.size();
	const auto constant = AllInputsConstant(args);
	const auto row_count = constant && count > 0 ? idx_t(1) : count;
	DoubleListArg pvalue_arg(args, input, 0);
	ConfigArg<PValueAdjustment> method_arg(args, 1, ParsePValueAdjustment, PValueAdjustment::BENJAMINI_HOCHBERG);
	ListResultWriter writer(result, constant);
	vector<double> pvalues;
	vector<idx_t> order;
	for (idx_t row = 0; row < row_count; row++) {
		bool ok = !input.HasNull(row) && PortfolioReadVector(pvalue_arg, input, row, pvalues);
		for (idx_t i = 0; ok && i < pvalues.size(); i++) {
			ok = pvalues[i] >= 0.0 && pvalues[i] <= 1.0;
		}
		if (!ok) {
			writer.SetNull(row, count);
			continue;
		}
		const auto method = method_arg.Get(input, row);
		const idx_t n = pvalues.size();
		order.resize(n);
		for (idx_t i = 0; i < n; i++) {
			order[i] = i;
		}
		std::sort(order.begin(), order.end(), [&](idx_t l, idx_t r) { return pvalues[l] < pvalues[r]; });
		auto out = writer.Begin(n);
		double bound = method == PValueAdjustment::BENJAMINI_HOCHBERG ? 1.0 : 0.0;
		for (idx_t step = 0; step < n; step++) {
			if (method == PValueAdjustment::BENJAMINI_HOCHBERG) {
				const idx_t rank = n - step;
				bound = std::min(bound, pvalues[order[rank - 1]] * double(n) / double(rank));
				out[order[rank - 1]] = bound;
			} else if (method == PValueAdjustment::HOLM) {
				bound = std::max(bound, std::min(1.0, pvalues[order[step]] * double(n - step)));
				out[order[step]] = bound;
			} else {
				out[step] = std::min(1.0, pvalues[step] * double(n));
			}
		}
		writer.Commit(row, n);
	}
	writer.Finish();
}

static void RegisterPortfolioAnalyticsScalars(ExtensionLoader &loader) {
	const auto number = FinanceLogicalType(LogicalTypeId::DOUBLE);
	const auto varchar = FinanceLogicalType(LogicalTypeId::VARCHAR);
	const auto numbers = LogicalType::LIST(number);
	const auto matrix = LogicalType::LIST(numbers);
	AddScalar(loader, "fin_cov_to_corr", {matrix}, matrix, CovToCorrFunction);
	AddScalar(loader, "fin_corr_to_cov", {matrix, numbers}, matrix, CorrToCovFunction);
	AddScalar(loader, "fin_shrink_cov", {matrix, number, varchar}, matrix, ShrinkCovFunction);
	AddScalar(loader, "fin_diversification_ratio", {numbers, matrix}, number, DiversificationRatioFunction);
	AddScalar(loader, "fin_effective_positions", {numbers}, number, EffectivePositionsFunction);
	AddScalar(loader, "fin_kelly_weights", {numbers, matrix, number, number}, numbers, KellyWeightsFunction);
	AddScalar(loader, "fin_adjust_pvalues", {numbers, varchar}, numbers, AdjustPValuesFunction);
}
