// Bounded mean-variance portfolio optimizer shared by fin_portfolio_optimize
// (table function) and fin_portfolio_optimize_table (via a scalar kernel).
//
// All problems are convex quadratic programs over fully invested weights
// (sum w = 1) with per-asset bounds lb <= w <= ub, solved exactly by a primal
// active-set method (Nocedal & Wright, Numerical Optimization, Algorithm 16.3)
// from a constructed feasible point. The covariance must be symmetric positive
// definite, so every subproblem has a unique solution.

struct PortfolioQPConfig {
	string objective = "min_variance";
	double risk_free = 0.0;
	bool long_only = true;
	double min_weight = std::numeric_limits<double>::quiet_NaN(); // NaN = not given
	double max_weight = std::numeric_limits<double>::quiet_NaN();
	double target_return = std::numeric_limits<double>::quiet_NaN();
	double target_vol = std::numeric_limits<double>::quiet_NaN();
	double risk_aversion = 1.0;
	// Optional feasible weights to start target_return from, used when they return no more than the target.
	vector<double> start;
	// Units that PortfolioOptimizeSolve divided out; error messages multiply them back.
	double return_unit = 1.0;
	double vol_unit = 1.0;
};

// Optional optimizer arguments after (mu, cov); NULL means the default.
static PortfolioQPConfig ReadPortfolioQPConfig(const vector<Value> &inputs, idx_t first, const string &function_name) {
	PortfolioQPConfig config;
	auto arg = [&](idx_t offset) -> const Value * {
		auto index = first + offset;
		return index < inputs.size() && !inputs[index].IsNull() ? &inputs[index] : nullptr;
	};
	auto read_double = [&](idx_t offset, double &target) {
		if (auto value = arg(offset)) {
			target = value->GetValue<double>();
			if (!std::isfinite(target)) {
				throw InvalidInputException("%s: optimizer parameters must be finite", function_name);
			}
		}
	};
	if (auto value = arg(0)) {
		config.objective = StringUtil::Lower(value->GetValue<string>());
		StringUtil::Trim(config.objective);
		if (config.objective == "mean_variance") {
			// The name fin_optimizer_spec also accepts.
			config.objective = "max_utility";
		}
	}
	read_double(1, config.risk_free);
	if (auto value = arg(2)) {
		config.long_only = value->GetValue<bool>();
	}
	read_double(3, config.min_weight);
	read_double(4, config.max_weight);
	read_double(5, config.target_return);
	read_double(6, config.target_vol);
	read_double(7, config.risk_aversion);
	return config;
}

// Checks that do not depend on the data, so callers can run them at bind time.
static void ValidatePortfolioQPConfig(const PortfolioQPConfig &config, const string &function_name) {
	auto &objective = config.objective;
	if (objective != "min_variance" && objective != "max_sharpe" && objective != "target_return" &&
	    objective != "target_vol" && objective != "max_utility" && objective != "risk_parity") {
		throw InvalidInputException("%s: unknown objective '%s' (expected min_variance, max_sharpe, target_return, "
		                            "target_vol, max_utility, or risk_parity)",
		                            function_name, objective);
	}
	if (!std::isfinite(config.risk_free)) {
		throw InvalidInputException("%s: risk_free must be finite", function_name);
	}
	if (std::isinf(config.min_weight) || std::isinf(config.max_weight)) {
		throw InvalidInputException("%s: min_weight and max_weight must be finite or NULL", function_name);
	}
	if (config.long_only && config.min_weight < 0.0) {
		throw InvalidInputException("%s: min_weight must be non-negative when long_only is true", function_name);
	}
	if (config.min_weight > config.max_weight || (config.long_only && config.max_weight < 0.0)) {
		throw InvalidInputException("%s: min_weight must not exceed max_weight", function_name);
	}
	if (objective == "target_return" && !std::isfinite(config.target_return)) {
		throw InvalidInputException("%s: target_return must be finite for the target_return objective",
		                            function_name);
	}
	if (objective == "target_vol" && (!std::isfinite(config.target_vol) || config.target_vol <= 0.0)) {
		throw InvalidInputException("%s: target_vol must be positive and finite for the target_vol objective",
		                            function_name);
	}
	if (objective == "max_utility" && (!std::isfinite(config.risk_aversion) || config.risk_aversion <= 0.0)) {
		throw InvalidInputException("%s: risk_aversion must be positive and finite", function_name);
	}
}

struct PortfolioQP {
	idx_t n = 0;
	vector<vector<double>> g;
	vector<double> c;
	vector<vector<double>> a_eq;
	vector<double> b_eq;
	// Inequalities a_in[i]' x >= b_in[i].
	vector<vector<double>> a_in;
	vector<double> b_in;
};

static double PortfolioQPDot(const vector<double> &a, const vector<double> &b) {
	const auto left = a.data(), right = b.data();
	double sum = 0.0;
	for (idx_t i = 0; i < a.size(); i++) {
		sum += left[i] * right[i];
	}
	return sum;
}

// A start point for min y'Sy s.t. a'y = 1, y >= 0: solve without the bounds, drop every negative asset and repeat.
// The result is feasible and usually only a few changes away from the optimal set of assets, while a single-asset
// start needs one solve per asset that enters. False when the clipped problem has no solution.
static bool PortfolioClippedStart(const vector<double> &cov, const vector<double> &a, idx_t n, vector<double> &y) {
	vector<idx_t> kept(n);
	std::iota(kept.begin(), kept.end(), 0);
	while (!kept.empty()) {
		const auto m = kept.size();
		vector<double> factor(m * m);
		vector<double> z(m);
		for (idx_t r = 0; r < m; r++) {
			const auto row = cov.data() + kept[r] * n;
			for (idx_t s = 0; s < m; s++) {
				factor[r * m + s] = row[kept[s]];
			}
			z[r] = a[kept[r]];
		}
		double scale = 0.0;
		for (idx_t r = 0; r < m; r++) {
			scale = std::max(scale, factor[r * m + r]);
		}
		if (!DenseCholeskyFactor(factor, m, [&](idx_t) { return 1e-14 * scale; })) {
			return false;
		}
		const auto l = factor.data();
		for (idx_t i = 0; i < m; i++) {
			for (idx_t p = 0; p < i; p++) {
				z[i] -= l[i * m + p] * z[p];
			}
			z[i] /= l[i * m + i];
		}
		for (idx_t i = m; i-- > 0;) {
			z[i] /= l[i * m + i];
			for (idx_t p = 0; p < i; p++) {
				z[p] -= l[i * m + p] * z[i];
			}
		}
		double total = 0.0;
		for (idx_t r = 0; r < m; r++) {
			total += a[kept[r]] * z[r];
		}
		if (!(total > 0.0) || !std::isfinite(total)) {
			return false;
		}
		vector<idx_t> positive;
		for (idx_t r = 0; r < m; r++) {
			if (z[r] > 0.0) {
				positive.push_back(kept[r]);
			}
		}
		if (positive.size() == m) {
			y.assign(n, 0.0);
			for (idx_t r = 0; r < m; r++) {
				y[kept[r]] = z[r] / total;
			}
			return true;
		}
		kept = std::move(positive);
	}
	return false;
}

// Primal active-set QP: min 1/2 x'Gx + c'x subject to the equalities and
// inequalities of `qp`. `x` must be feasible on entry and holds the solution
// on success. `working` lists inequality indices to start from (they must be
// active at x and linearly independent of the equalities); it holds the final
// active set, so consecutive solves over the same feasible set warm start.
static bool PortfolioQPSolveFrom(const PortfolioQP &qp, vector<double> &x, vector<idx_t> &working);

static bool PortfolioQPSolve(const PortfolioQP &qp, vector<double> &x, vector<idx_t> &working) {
	if (working.empty()) {
		// Start points are usually vertices of the feasible set (the maximum-return LP solution) with most
		// bounds active. Seeding the working set with them saves one dense KKT solve per bound; an empty start
		// adds them one zero-length step at a time. A seed that is linearly dependent on the equalities makes
		// the first KKT system singular, so fall back to the empty start in that case.
		vector<idx_t> seed;
		const auto capacity = qp.n > qp.a_eq.size() ? qp.n - qp.a_eq.size() : 0;
		for (idx_t i = 0; i < qp.a_in.size() && seed.size() < capacity; i++) {
			if (std::fabs(PortfolioQPDot(qp.a_in[i], x) - qp.b_in[i]) <= 1e-12 * (1.0 + std::fabs(qp.b_in[i]))) {
				seed.push_back(i);
			}
		}
		if (!seed.empty()) {
			auto seeded_x = x;
			if (PortfolioQPSolveFrom(qp, seeded_x, seed)) {
				x = std::move(seeded_x);
				working = std::move(seed);
				return true;
			}
		}
	}
	return PortfolioQPSolveFrom(qp, x, working);
}

static bool PortfolioQPSolveFrom(const PortfolioQP &qp, vector<double> &x, vector<idx_t> &working) {
	auto n = qp.n;
	auto n_eq = qp.a_eq.size();
	vector<double> in_norm(qp.a_in.size());
	// The asset of an inequality that bounds a single weight. A working bound fixes its weight, so the KKT system
	// only needs the free weights.
	vector<idx_t> bound_asset(qp.a_in.size(), DConstants::INVALID_INDEX);
	for (idx_t i = 0; i < qp.a_in.size(); i++) {
		double s = 0.0;
		idx_t nonzero = 0;
		for (idx_t k = 0; k < n; k++) {
			const auto v = qp.a_in[i][k];
			s += std::fabs(v);
			if (v != 0.0) {
				nonzero++;
				bound_asset[i] = k;
			}
		}
		in_norm[i] = s;
		if (nonzero != 1) {
			bound_asset[i] = DConstants::INVALID_INDEX;
		}
	}
	auto constraint_dot = [&](idx_t i, const vector<double> &values) {
		const auto asset = bound_asset[i];
		return asset == DConstants::INVALID_INDEX ? PortfolioQPDot(qp.a_in[i], values)
		                                          : qp.a_in[i][asset] * values[asset];
	};
	vector<bool> in_working(qp.a_in.size(), false);
	vector<idx_t> filtered;
	for (auto i : working) {
		if (i < qp.a_in.size() && !in_working[i] &&
		    std::fabs(constraint_dot(i, x) - qp.b_in[i]) <= 1e-12 * (1.0 + std::fabs(qp.b_in[i]))) {
			in_working[i] = true;
			filtered.push_back(i);
		}
	}
	working = std::move(filtered);
	idx_t max_iterations = 200 + 20 * (n + qp.a_in.size());
	// Set after a full unblocked Newton step: x is then the minimizer on the working face even when the
	// recomputed step is roundoff larger than the stationarity tolerance (ill-conditioned covariances).
	bool at_face_minimum = false;
	for (idx_t iteration = 0; iteration < max_iterations; iteration++) {
		vector<double> grad(n);
		for (idx_t r = 0; r < n; r++) {
			grad[r] = PortfolioQPDot(qp.g[r], x) + qp.c[r];
		}
		auto m = n_eq + working.size();
		// Split the working set into fixed weights and general rows.
		vector<bool> fixed(n, false);
		vector<const vector<double> *> rows;
		for (auto &row : qp.a_eq) {
			rows.push_back(&row);
		}
		for (auto i : working) {
			const auto asset = bound_asset[i];
			if (asset == DConstants::INVALID_INDEX) {
				rows.push_back(&qp.a_in[i]);
			} else if (fixed[asset]) {
				return false; // both bounds of one weight are linearly dependent
			} else {
				fixed[asset] = true;
			}
		}
		vector<idx_t> free_assets;
		for (idx_t k = 0; k < n; k++) {
			if (!fixed[k]) {
				free_assets.push_back(k);
			}
		}
		const auto n_free = free_assets.size();
		const auto size = n_free + rows.size();
		vector<double> kkt(size * size, 0.0);
		vector<double> solution(size, 0.0);
		for (idx_t r = 0; r < n_free; r++) {
			const auto source = qp.g[free_assets[r]].data();
			const auto target = kkt.data() + r * size;
			for (idx_t k = 0; k < n_free; k++) {
				target[k] = source[free_assets[k]];
			}
			solution[r] = -grad[free_assets[r]];
		}
		for (idx_t j = 0; j < rows.size(); j++) {
			const auto row = rows[j]->data();
			for (idx_t k = 0; k < n_free; k++) {
				kkt[(n_free + j) * size + k] = row[free_assets[k]];
				kkt[k * size + n_free + j] = -row[free_assets[k]];
			}
		}
		if (!DenseSolve(kkt, solution, 1e-14)) {
			return false;
		}
		vector<double> step(n, 0.0);
		for (idx_t k = 0; k < n_free; k++) {
			step[free_assets[k]] = solution[k];
		}
		double p_norm = 0.0;
		double x_norm = 1.0;
		for (idx_t k = 0; k < n; k++) {
			p_norm = std::max(p_norm, std::fabs(step[k]));
			x_norm = std::max(x_norm, std::fabs(x[k]));
		}
		if (at_face_minimum || m >= n || p_norm <= 1e-13 * x_norm) {
			at_face_minimum = false;
			// Stationary on the working face: drop the most negative multiplier.
			double grad_norm = 1e-300;
			for (auto v : grad) {
				grad_norm = std::max(grad_norm, std::fabs(v));
			}
			idx_t drop = DConstants::INVALID_INDEX;
			double most_negative = -1e-11 * grad_norm;
			idx_t general = n_free + n_eq;
			for (idx_t j = 0; j < working.size(); j++) {
				double lambda;
				const auto asset = bound_asset[working[j]];
				if (asset == DConstants::INVALID_INDEX) {
					lambda = solution[general++];
				} else {
					// Row `asset` of G p - A' lambda = -grad.
					lambda = grad[asset] + PortfolioQPDot(qp.g[asset], step);
					for (idx_t r = 0; r < rows.size(); r++) {
						lambda -= (*rows[r])[asset] * solution[n_free + r];
					}
					lambda /= qp.a_in[working[j]][asset];
				}
				if (lambda < most_negative) {
					most_negative = lambda;
					drop = j;
				}
			}
			if (drop == DConstants::INVALID_INDEX) {
				return true;
			}
			in_working[working[drop]] = false;
			working.erase(working.begin() + NumericCast<int64_t>(drop));
			continue;
		}
		double alpha = 1.0;
		idx_t blocking = DConstants::INVALID_INDEX;
		for (idx_t i = 0; i < qp.a_in.size(); i++) {
			if (in_working[i]) {
				continue;
			}
			const auto ap = constraint_dot(i, step);
			// A constraint that is linearly dependent on the working set has a'p = 0 up to roundoff; treating
			// it as blocking would add a dependent row and make the next KKT system singular.
			if (ap >= -1e-10 * in_norm[i] * p_norm) {
				continue;
			}
			auto ratio = std::max(0.0, (qp.b_in[i] - constraint_dot(i, x)) / ap);
			if (ratio < alpha) {
				alpha = ratio;
				blocking = i;
			}
		}
		for (idx_t k = 0; k < n; k++) {
			x[k] += alpha * step[k];
		}
		if (blocking != DConstants::INVALID_INDEX) {
			in_working[blocking] = true;
			working.push_back(blocking);
		}
		at_face_minimum = blocking == DConstants::INVALID_INDEX;
	}
	return false;
}

struct PortfolioBounds {
	vector<double> lb;
	vector<double> ub;
};

// Budget-constrained QP over w: sum w = 1 (plus optional extra equalities)
// and the finite bounds.
static PortfolioQP PortfolioBudgetQP(const vector<vector<double>> &g, const vector<double> &c,
                                     const PortfolioBounds &bounds) {
	PortfolioQP qp;
	qp.n = c.size();
	qp.g = g;
	qp.c = c;
	qp.a_eq.push_back(vector<double>(qp.n, 1.0));
	qp.b_eq.push_back(1.0);
	for (idx_t i = 0; i < qp.n; i++) {
		if (std::isfinite(bounds.lb[i])) {
			vector<double> row(qp.n, 0.0);
			row[i] = 1.0;
			qp.a_in.push_back(std::move(row));
			qp.b_in.push_back(bounds.lb[i]);
		}
		if (std::isfinite(bounds.ub[i])) {
			vector<double> row(qp.n, 0.0);
			row[i] = -1.0;
			qp.a_in.push_back(std::move(row));
			qp.b_in.push_back(-bounds.ub[i]);
		}
	}
	return qp;
}

// Linear program max mu'w subject to sum w = 1, lb <= w <= ub. The optimum
// (when bounded) fills assets in descending mu order to their upper bounds,
// one asset taking the remainder. Returns true with `w` set when bounded;
// false when unbounded, with `up`/`down` the assets of an improving ray.
static bool PortfolioMaxReturnLP(const vector<double> &mu, const PortfolioBounds &bounds, vector<double> &w,
                                 idx_t &up, idx_t &down) {
	auto n = mu.size();
	up = DConstants::INVALID_INDEX;
	down = DConstants::INVALID_INDEX;
	for (idx_t i = 0; i < n; i++) {
		if (!std::isfinite(bounds.ub[i]) && (up == DConstants::INVALID_INDEX || mu[i] > mu[up])) {
			up = i;
		}
		if (!std::isfinite(bounds.lb[i]) && (down == DConstants::INVALID_INDEX || mu[i] < mu[down])) {
			down = i;
		}
	}
	if (up != DConstants::INVALID_INDEX && down != DConstants::INVALID_INDEX && mu[up] > mu[down]) {
		return false;
	}
	vector<idx_t> order(n);
	std::iota(order.begin(), order.end(), 0);
	std::stable_sort(order.begin(), order.end(), [&](idx_t a, idx_t b) { return mu[a] > mu[b]; });
	for (idx_t k = 0; k < n; k++) {
		bool finite = true;
		double others = 0.0;
		for (idx_t j = 0; j < n && finite; j++) {
			if (j == k) {
				continue;
			}
			auto value = j < k ? bounds.ub[order[j]] : bounds.lb[order[j]];
			finite = std::isfinite(value);
			others += value;
		}
		if (!finite) {
			continue;
		}
		auto pivot = order[k];
		auto remainder = 1.0 - others;
		auto tol = 1e-12 * (1.0 + std::fabs(remainder));
		if (remainder < bounds.lb[pivot] - tol || remainder > bounds.ub[pivot] + tol) {
			continue;
		}
		w.assign(n, 0.0);
		for (idx_t j = 0; j < n; j++) {
			w[order[j]] = j < k ? bounds.ub[order[j]] : bounds.lb[order[j]];
		}
		w[pivot] = std::min(std::max(remainder, bounds.lb[pivot]), bounds.ub[pivot]);
		return true;
	}
	// Only exact mu ties between assets with infinite bounds leave no finite
	// vertex; every feasible point is then optimal along those assets. Build one
	// by starting from the bounds nearest zero and absorbing the remainder in an
	// asset with unlimited room.
	w.assign(n, 0.0);
	double total = 0.0;
	for (idx_t i = 0; i < n; i++) {
		w[i] = std::min(std::max(0.0, bounds.lb[i]), bounds.ub[i]);
		total += w[i];
	}
	auto remainder = 1.0 - total;
	for (idx_t i = 0; i < n && remainder != 0.0; i++) {
		auto room = remainder > 0.0 ? bounds.ub[i] - w[i] : bounds.lb[i] - w[i];
		auto move = remainder > 0.0 ? std::min(remainder, room) : std::max(remainder, room);
		w[i] += move;
		remainder -= move;
	}
	return true;
}

// Any feasible fully invested portfolio.
static vector<double> PortfolioFeasiblePoint(const vector<double> &mu, const PortfolioBounds &bounds) {
	vector<double> w;
	idx_t up, down;
	if (PortfolioMaxReturnLP(mu, bounds, w, up, down)) {
		return w;
	}
	auto n = mu.size();
	w.assign(n, 0.0);
	double others = 0.0;
	for (idx_t i = 0; i < n; i++) {
		if (i != up) {
			w[i] = std::min(std::max(0.0, bounds.lb[i]), bounds.ub[i]);
			others += w[i];
		}
	}
	w[up] = 1.0 - others;
	if (w[up] < bounds.lb[up]) {
		w[down] -= bounds.lb[up] - w[up];
		w[up] = bounds.lb[up];
	}
	return w;
}

static double PortfolioQPVariance(const vector<vector<double>> &cov, const vector<double> &w) {
	double variance = 0.0;
	for (idx_t r = 0; r < w.size(); r++) {
		variance += w[r] * PortfolioQPDot(cov[r], w);
	}
	return std::max(variance, 0.0);
}

static bool PortfolioMuIsConstant(const vector<double> &mu) {
	auto minmax = std::minmax_element(mu.begin(), mu.end());
	return *minmax.second - *minmax.first <= 1e-15 * std::max(1.0, std::fabs(*minmax.second));
}

static vector<double> PortfolioQPRun(const PortfolioQP &qp, vector<double> x, vector<idx_t> &working,
                                     const string &function_name) {
	if (!PortfolioQPSolve(qp, x, working)) {
		throw InvalidInputException("%s: optimizer did not converge", function_name);
	}
	return x;
}

static vector<double> PortfolioMinVarianceAtReturn(const vector<vector<double>> &cov, const vector<double> &mu,
                                                   const PortfolioBounds &bounds, double target,
                                                   const vector<double> &start, const string &function_name) {
	auto qp = PortfolioBudgetQP(cov, vector<double>(mu.size(), 0.0), bounds);
	if (!PortfolioMuIsConstant(mu)) {
		qp.a_eq.push_back(mu);
		qp.b_eq.push_back(target);
	}
	vector<idx_t> working;
	return PortfolioQPRun(qp, start, working, function_name);
}

static bool PortfolioNormalizeWeights(vector<double> &w) {
	double sum = 0.0;
	for (auto value : w) {
		sum += value;
	}
	if (!(std::fabs(sum) > 0.0) || !std::isfinite(sum)) {
		return false;
	}
	for (auto &value : w) {
		value /= sum;
		if (!std::isfinite(value)) {
			return false;
		}
	}
	return true;
}

//! Long-only risk budgeting by cyclical coordinate descent on
//! 0.5 y'Sy - sum b_i ln y_i (Griveau-Billion, Richard and Roncalli 2013).
//! Converged when every risk-contribution share is within tol of its budget.
static bool PortfolioRiskParity(const vector<double> &cov, idx_t n, const vector<double> &budgets, double tol,
                                int64_t max_iter, vector<double> &w) {
	for (idx_t i = 0; i < n; i++) {
		if (!(cov[i * n + i] > 0.0)) {
			return false;
		}
	}
	vector<double> y(n);
	for (idx_t i = 0; i < n; i++) {
		y[i] = 1.0 / std::sqrt(cov[i * n + i]);
	}
	vector<double> sy(n);
	// Coordinate descent converges in a few sweeps for positively correlated assets and slowly for hedged books, where
	// damped Newton steps on the same self-concordant objective take over.
	constexpr int64_t DESCENT_SWEEPS = 50;
	const double min_budget = *std::min_element(budgets.begin(), budgets.end());
	vector<double> hessian, step;
	for (int64_t iteration = 0; iteration < max_iter; iteration++) {
		if (iteration >= DESCENT_SWEEPS) {
			hessian = cov;
			step.assign(n, 0.0);
			for (idx_t i = 0; i < n; i++) {
				double gradient = -budgets[i] / y[i];
				for (idx_t j = 0; j < n; j++) {
					gradient += cov[i * n + j] * y[j];
				}
				step[i] = -gradient;
				hessian[i * n + i] += budgets[i] / (y[i] * y[i]);
			}
			const vector<double> descent = step;
			if (!DenseSolve(hessian, step, 0.0)) {
				return false;
			}
			double decrement = 0.0;
			for (idx_t i = 0; i < n; i++) {
				decrement += descent[i] * step[i];
			}
			decrement = std::sqrt(std::max(decrement, 0.0) / min_budget);
			const double damping = decrement < 0.25 ? 1.0 : 1.0 / (1.0 + decrement);
			for (idx_t i = 0; i < n; i++) {
				y[i] += damping * step[i];
				if (!(y[i] > 0.0) || !std::isfinite(y[i])) {
					return false;
				}
			}
		}
		for (idx_t i = 0; i < n && iteration < DESCENT_SWEEPS; i++) {
			double c = 0.0;
			for (idx_t j = 0; j < n; j++) {
				if (j != i) {
					c += cov[i * n + j] * y[j];
				}
			}
			const double s = cov[i * n + i];
			y[i] = (-c + std::sqrt(c * c + 4.0 * s * budgets[i])) / (2.0 * s);
			if (!(y[i] > 0.0) || !std::isfinite(y[i])) {
				return false;
			}
		}
		w = y;
		if (!PortfolioNormalizeWeights(w)) {
			return false;
		}
		double variance = 0.0;
		for (idx_t i = 0; i < n; i++) {
			double sum = 0.0;
			for (idx_t j = 0; j < n; j++) {
				sum += cov[i * n + j] * w[j];
			}
			sy[i] = sum;
			variance += w[i] * sum;
		}
		if (!(variance > 0.0)) {
			return false;
		}
		double error = 0.0;
		for (idx_t i = 0; i < n; i++) {
			error = std::max(error, std::fabs(w[i] * sy[i] / variance - budgets[i]));
		}
		if (error <= tol) {
			return true;
		}
	}
	return false;
}

static vector<double> PortfolioOptimizeSolveRaw(const vector<double> &mu, const vector<vector<double>> &cov,
                                                const PortfolioQPConfig &config, const string &function_name) {
	ValidatePortfolioQPConfig(config, function_name);
	auto n = mu.size();
	if (n == 0) {
		throw InvalidInputException("%s: mu must not be empty", function_name);
	}
	if (cov.size() != n) {
		throw InvalidInputException("%s: covariance must be %llu x %llu to match mu", function_name,
		                            static_cast<unsigned long long>(n), static_cast<unsigned long long>(n));
	}
	for (idx_t i = 0; i < n; i++) {
		if (!std::isfinite(mu[i])) {
			throw InvalidInputException("%s: mu values must be finite", function_name);
		}
		if (cov[i].size() != n) {
			throw InvalidInputException("%s: covariance must be square", function_name);
		}
		for (idx_t j = 0; j < n; j++) {
			if (!std::isfinite(cov[i][j])) {
				throw InvalidInputException("%s: covariance values must be finite", function_name);
			}
			if (std::fabs(cov[i][j] - cov[j][i]) >
			    1e-10 * std::max(1.0, std::max(std::fabs(cov[i][j]), std::fabs(cov[j][i])))) {
				throw InvalidInputException("%s: covariance must be symmetric", function_name);
			}
		}
	}
	vector<double> flat_cov(n * n);
	for (idx_t i = 0; i < n; i++) {
		std::copy(cov[i].begin(), cov[i].end(), flat_cov.begin() + NumericCast<int64_t>(i * n));
	}
	{
		auto factor = flat_cov;
		if (!DenseCholeskyFactor(factor, n, [&](idx_t j) {
			    return 1e-14 * std::max(1e-300, std::fabs(flat_cov[j * n + j]));
		    })) {
			throw InvalidInputException("%s: covariance must be positive definite", function_name);
		}
	}
	auto &objective = config.objective;
	auto inf = std::numeric_limits<double>::infinity();
	double lb = std::isnan(config.min_weight) ? (config.long_only ? 0.0 : -inf) : config.min_weight;
	double ub = std::isnan(config.max_weight) ? inf : config.max_weight;
	if (lb * double(n) > 1.0 + 1e-12 || ub * double(n) < 1.0 - 1e-12) {
		throw InvalidInputException("%s: no fully invested portfolio satisfies min_weight and max_weight for %llu "
		                            "assets",
		                            function_name, static_cast<unsigned long long>(n));
	}
	PortfolioBounds bounds {vector<double>(n, lb), vector<double>(n, ub)};
	vector<double> zero(n, 0.0);
	const bool only_long_bounds = lb == 0.0 && std::isinf(ub);

	if (objective == "min_variance") {
		auto qp = PortfolioBudgetQP(cov, zero, bounds);
		vector<idx_t> working;
		vector<double> start;
		if (!only_long_bounds || !PortfolioClippedStart(flat_cov, vector<double>(n, 1.0), n, start)) {
			start = PortfolioFeasiblePoint(mu, bounds);
		}
		return PortfolioQPRun(qp, std::move(start), working, function_name);
	}
	if (objective == "risk_parity") {
		// Same settings as the defaults of fin_risk_parity_weights.
		vector<double> w;
		if (!PortfolioRiskParity(flat_cov, n, vector<double>(n, 1.0 / double(n)), 1e-8, 1000, w)) {
			throw InvalidInputException("%s: risk_parity did not converge", function_name);
		}
		for (idx_t i = 0; i < n; i++) {
			if (w[i] < lb - 1e-12 || w[i] > ub + 1e-12) {
				throw InvalidInputException("%s: the risk_parity weight %g of asset %llu is outside min_weight and "
				                            "max_weight",
				                            function_name, w[i], static_cast<unsigned long long>(i));
			}
		}
		return w;
	}
	if (objective == "max_utility") {
		if (!std::isfinite(config.risk_aversion) || config.risk_aversion <= 0.0) {
			throw InvalidInputException("%s: risk_aversion must be positive and finite", function_name);
		}
		vector<vector<double>> g(n, vector<double>(n));
		vector<double> c(n);
		for (idx_t i = 0; i < n; i++) {
			for (idx_t j = 0; j < n; j++) {
				g[i][j] = config.risk_aversion * cov[i][j];
			}
			c[i] = -mu[i];
		}
		auto qp = PortfolioBudgetQP(g, c, bounds);
		vector<idx_t> working;
		return PortfolioQPRun(qp, PortfolioFeasiblePoint(mu, bounds), working, function_name);
	}
	if (objective == "target_return") {
		if (!std::isfinite(config.target_return)) {
			throw InvalidInputException("%s: target_return must be finite for the target_return objective",
			                            function_name);
		}
		auto target = config.target_return;
		vector<double> hi, lo;
		idx_t up_hi, down_hi, up_lo, down_lo;
		auto neg_mu = mu;
		for (auto &v : neg_mu) {
			v = -v;
		}
		bool hi_bounded = PortfolioMaxReturnLP(mu, bounds, hi, up_hi, down_hi);
		bool lo_bounded = PortfolioMaxReturnLP(neg_mu, bounds, lo, up_lo, down_lo);
		auto ret_tol = 1e-12 * std::max(1.0, std::fabs(target));
		if ((hi_bounded && target > PortfolioQPDot(mu, hi) + ret_tol) ||
		    (lo_bounded && target < PortfolioQPDot(mu, lo) - ret_tol) ||
		    (PortfolioMuIsConstant(mu) && std::fabs(target - mu[0]) > ret_tol)) {
			throw InvalidInputException("%s: target_return %g is not attainable with these bounds", function_name,
			                            target * config.return_unit);
		}
		auto start = lo_bounded ? lo : (hi_bounded ? hi : PortfolioFeasiblePoint(mu, bounds));
		if (config.start.size() == n && PortfolioQPDot(mu, config.start) <= target) {
			start = config.start;
		}
		auto start_return = PortfolioQPDot(mu, start);
		if (std::fabs(start_return - target) > ret_tol) {
			if (target > start_return) {
				if (hi_bounded) {
					auto t = (target - start_return) / (PortfolioQPDot(mu, hi) - start_return);
					for (idx_t i = 0; i < n; i++) {
						start[i] += std::min(1.0, t) * (hi[i] - start[i]);
					}
				} else {
					auto t = (target - start_return) / (mu[up_hi] - mu[down_hi]);
					start[up_hi] += t;
					start[down_hi] -= t;
				}
			} else {
				// Only reachable when the minimum return is unbounded: move along the
				// ray that lowers mu'w (up_lo has the lower mu and no upper bound).
				auto t = (start_return - target) / (mu[down_lo] - mu[up_lo]);
				start[up_lo] += t;
				start[down_lo] -= t;
			}
		}
		return PortfolioMinVarianceAtReturn(cov, mu, bounds, target, start, function_name);
	}
	if (objective == "target_vol") {
		if (!std::isfinite(config.target_vol) || config.target_vol <= 0.0) {
			throw InvalidInputException("%s: target_vol must be positive and finite for the target_vol objective",
			                            function_name);
		}
		auto target = config.target_vol;
		auto min_var_qp = PortfolioBudgetQP(cov, zero, bounds);
		vector<idx_t> working;
		auto start = PortfolioFeasiblePoint(mu, bounds);
		auto w_mv = PortfolioQPRun(min_var_qp, start, working, function_name);
		auto vol_mv = std::sqrt(PortfolioQPVariance(cov, w_mv));
		if (target < vol_mv * (1.0 - 1e-12)) {
			throw InvalidInputException("%s: target_vol %g is below the minimum attainable volatility %g",
			                            function_name, target * config.vol_unit, vol_mv * config.vol_unit);
		}
		if (target <= vol_mv * (1.0 + 1e-12) || PortfolioMuIsConstant(mu)) {
			return w_mv;
		}
		vector<double> hi;
		idx_t up, down;
		if (PortfolioMaxReturnLP(mu, bounds, hi, up, down)) {
			// Least-variance portfolio among those with the maximum return.
			auto top = PortfolioMinVarianceAtReturn(cov, mu, bounds, PortfolioQPDot(mu, hi), hi, function_name);
			if (std::sqrt(PortfolioQPVariance(cov, top)) <= target) {
				return top;
			}
		}
		// Otherwise the answer is the efficient portfolio max mu'w - lambda/2 w'Sw
		// whose volatility equals the target; volatility falls as lambda grows.
		auto solve_lambda = [&](double lambda, vector<double> &x, vector<idx_t> &active) {
			vector<vector<double>> g(n, vector<double>(n));
			vector<double> c(n);
			for (idx_t i = 0; i < n; i++) {
				for (idx_t j = 0; j < n; j++) {
					g[i][j] = lambda * cov[i][j];
				}
				c[i] = -mu[i];
			}
			auto qp = PortfolioBudgetQP(g, c, bounds);
			x = PortfolioQPRun(qp, x, active, function_name);
			return std::sqrt(PortfolioQPVariance(cov, x));
		};
		vector<double> x = w_mv;
		vector<idx_t> active = working;
		double lambda_hi = 1.0; // volatility <= target
		double lambda_lo = 1.0; // volatility >= target
		auto vol = solve_lambda(1.0, x, active);
		vector<double> best = x;
		if (vol > target) {
			while (vol > target) {
				lambda_lo = lambda_hi;
				lambda_hi *= 4.0;
				if (lambda_hi > 1e300) {
					return w_mv;
				}
				vol = solve_lambda(lambda_hi, x, active);
			}
			best = x;
		} else {
			best = x;
			while (vol <= target) {
				lambda_hi = lambda_lo;
				best = x;
				lambda_lo /= 4.0;
				if (lambda_lo < 1e-300) {
					return best;
				}
				vol = solve_lambda(lambda_lo, x, active);
			}
		}
		for (idx_t iteration = 0; iteration < 200 && lambda_hi / lambda_lo > 1.0 + 1e-15; iteration++) {
			auto mid = std::sqrt(lambda_hi * lambda_lo);
			if (mid <= lambda_lo || mid >= lambda_hi) {
				break;
			}
			vol = solve_lambda(mid, x, active);
			if (vol <= target) {
				lambda_hi = mid;
				best = x;
				if (vol >= target * (1.0 - 1e-15)) {
					break;
				}
			} else {
				lambda_lo = mid;
			}
		}
		return best;
	}
	// max_sharpe: max (mu - rf)'w / sqrt(w'Sw) via the homogenized problem
	// min y'Sy s.t. (mu - rf)'y = 1 and the bounds scaled by k = sum y >= 0,
	// with w = y / k (Cornuejols & Tutuncu, Optimization Methods in Finance, 8.2).
	vector<double> excess(n);
	for (idx_t i = 0; i < n; i++) {
		excess[i] = mu[i] - config.risk_free;
	}
	vector<double> w0;
	idx_t up, down;
	if (PortfolioMaxReturnLP(excess, bounds, w0, up, down)) {
		if (PortfolioQPDot(excess, w0) <= 1e-15 * std::max(1.0, std::fabs(config.risk_free))) {
			throw InvalidInputException("%s: no feasible portfolio has expected return above risk_free", function_name);
		}
	} else {
		w0 = PortfolioFeasiblePoint(excess, bounds);
		auto gap = PortfolioQPDot(excess, w0);
		auto t = std::max(0.0, -gap) / (excess[up] - excess[down]) + 1.0;
		w0[up] += t;
		w0[down] -= t;
	}
	auto scale = PortfolioQPDot(excess, w0);
	PortfolioQP qp;
	qp.n = n;
	qp.g = cov;
	qp.c = zero;
	qp.a_eq.push_back(excess);
	qp.b_eq.push_back(1.0);
	for (idx_t i = 0; i < n; i++) {
		if (std::isfinite(lb)) {
			vector<double> row(n, -lb);
			row[i] += 1.0;
			qp.a_in.push_back(std::move(row));
			qp.b_in.push_back(0.0);
		}
		if (std::isfinite(ub)) {
			vector<double> row(n, ub);
			row[i] -= 1.0;
			qp.a_in.push_back(std::move(row));
			qp.b_in.push_back(0.0);
		}
	}
	qp.a_in.push_back(vector<double>(n, 1.0));
	qp.b_in.push_back(0.0);
	// Drop all-zero rows (a bound equal to 1 with a single asset).
	for (idx_t i = qp.a_in.size(); i-- > 0;) {
		bool zero_row = true;
		for (auto v : qp.a_in[i]) {
			zero_row = zero_row && v == 0.0;
		}
		if (zero_row) {
			qp.a_in.erase(qp.a_in.begin() + NumericCast<int64_t>(i));
			qp.b_in.erase(qp.b_in.begin() + NumericCast<int64_t>(i));
		}
	}
	vector<double> y(n);
	if (!only_long_bounds || !PortfolioClippedStart(flat_cov, excess, n, y)) {
		for (idx_t i = 0; i < n; i++) {
			y[i] = w0[i] / scale;
		}
	}
	vector<idx_t> working;
	y = PortfolioQPRun(qp, y, working, function_name);
	double kappa = 0.0;
	double y_norm = 0.0;
	for (auto v : y) {
		kappa += v;
		y_norm = std::max(y_norm, std::fabs(v));
	}
	if (!(kappa > 1e-12 * y_norm)) {
		throw InvalidInputException("%s: the maximum Sharpe ratio is not attained by a fully invested portfolio "
		                            "(add weight bounds)",
		                            function_name);
	}
	for (auto &v : y) {
		v /= kappa;
	}
	return y;
}

// The power of two at or below a positive finite value, 1 otherwise.
static double PortfolioBinaryUnit(double value) {
	return value > 0.0 && std::isfinite(value) ? std::ldexp(1.0, std::ilogb(value)) : 1.0;
}

static vector<double> PortfolioOptimizeSolve(vector<double> mu, vector<vector<double>> cov, PortfolioQPConfig config,
                                             const string &function_name) {
	// The KKT systems mix covariances and returns with unit constraint rows, so their pivot tolerances need
	// inputs of order one: returns in percent or profits in currency would otherwise look singular. The weights
	// do not depend on the units, and powers of two divide out without rounding.
	double largest_return = 0.0;
	for (auto value : mu) {
		largest_return = std::max(largest_return, std::fabs(value));
	}
	double largest_vol = 0.0;
	for (idx_t i = 0; i < cov.size(); i++) {
		if (i < cov[i].size() && cov[i][i] > 0.0) {
			largest_vol = std::max(largest_vol, std::sqrt(cov[i][i]));
		}
	}
	config.return_unit = PortfolioBinaryUnit(largest_return);
	config.vol_unit = PortfolioBinaryUnit(largest_vol);
	for (auto &value : mu) {
		value /= config.return_unit;
	}
	for (auto &row : cov) {
		for (auto &value : row) {
			value = value / config.vol_unit / config.vol_unit;
		}
	}
	config.risk_free /= config.return_unit;
	config.target_return /= config.return_unit;
	config.target_vol /= config.vol_unit;
	config.risk_aversion = config.risk_aversion * config.vol_unit / config.return_unit * config.vol_unit;
	auto weights = PortfolioOptimizeSolveRaw(mu, cov, config, function_name);
	// Snap rounding residue onto the bounds (for example 1e-17 for an excluded asset).
	auto lb = std::isnan(config.min_weight) ? (config.long_only ? 0.0 : -std::numeric_limits<double>::infinity())
	                                        : config.min_weight;
	auto ub = std::isnan(config.max_weight) ? std::numeric_limits<double>::infinity() : config.max_weight;
	for (auto &w : weights) {
		if (std::fabs(w - lb) <= 1e-14) {
			w = lb;
		} else if (std::fabs(w - ub) <= 1e-14) {
			w = ub;
		}
	}
	return weights;
}
