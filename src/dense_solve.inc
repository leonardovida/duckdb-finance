// Dense linear algebra on row-major matrices, shared by the matrix functions and the portfolio optimizers. The loops
// use raw pointers: duckdb::vector checks every index, which keeps the compiler from vectorizing them.

// Gaussian elimination with partial pivoting on a row-major n x n matrix; `rhs` holds the solution on success.
// False when (numerically) singular.
static bool DenseSolve(vector<double> &matrix, vector<double> &rhs, double tolerance) {
	const auto n = rhs.size();
	double scale = 0.0;
	for (auto v : matrix) {
		scale = std::max(scale, std::fabs(v));
	}
	if (!(scale > 0.0) || !std::isfinite(scale)) {
		return false;
	}
	auto m = matrix.data();
	auto x = rhs.data();
	for (idx_t col = 0; col < n; col++) {
		idx_t pivot = col;
		for (idx_t r = col + 1; r < n; r++) {
			if (std::fabs(m[r * n + col]) > std::fabs(m[pivot * n + col])) {
				pivot = r;
			}
		}
		if (!(std::fabs(m[pivot * n + col]) > tolerance * scale)) {
			return false;
		}
		if (pivot != col) {
			std::swap_ranges(m + col * n, m + (col + 1) * n, m + pivot * n);
			std::swap(x[pivot], x[col]);
		}
		const auto pivot_row = m + col * n;
		for (idx_t r = col + 1; r < n; r++) {
			const auto row = m + r * n;
			const auto factor = row[col] / pivot_row[col];
			if (factor == 0.0) {
				continue;
			}
			for (idx_t k = col; k < n; k++) {
				row[k] -= factor * pivot_row[k];
			}
			x[r] -= factor * x[col];
		}
	}
	for (idx_t i = n; i-- > 0;) {
		double sum = x[i];
		for (idx_t k = i + 1; k < n; k++) {
			sum -= m[i * n + k] * x[k];
		}
		x[i] = sum / m[i * n + i];
	}
	return true;
}

// Lower Cholesky factor of a symmetric row-major matrix, row by row so that the inner loops vectorize.
// `min_pivot(j)` is the smallest accepted pivot; false when a pivot is not above it.
template <class MIN_PIVOT>
static bool DenseCholeskyFactor(vector<double> &matrix, idx_t n, const MIN_PIVOT &min_pivot) {
	auto a = matrix.data();
	for (idx_t j = 0; j < n; j++) {
		const auto pivot = a[j * n + j];
		if (!(pivot > min_pivot(j))) {
			return false;
		}
		// The upper triangle of row j holds column j of the trailing matrix.
		const auto source = a + j * n;
		const auto root = std::sqrt(pivot);
		source[j] = root;
		for (idx_t k = j + 1; k < n; k++) {
			source[k] /= root;
		}
		for (idx_t i = j + 1; i < n; i++) {
			const auto target = a + i * n;
			const auto factor = source[i];
			if (factor == 0.0) {
				continue;
			}
			for (idx_t k = i; k < n; k++) {
				target[k] -= factor * source[k];
			}
		}
	}
	for (idx_t i = 0; i < n; i++) {
		for (idx_t k = 0; k < i; k++) {
			a[i * n + k] = a[k * n + i];
		}
	}
	for (idx_t i = 0; i < n; i++) {
		for (idx_t k = i + 1; k < n; k++) {
			a[i * n + k] = 0.0;
		}
	}
	return true;
}
