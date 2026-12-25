//===--------------------------------------------------------------------===//
// Option-chain aggregates: implied forward, variance swap strike, smile fits and max pain
//===--------------------------------------------------------------------===//

// Chain rows are (strike, call value, put value). Rows with the same strike are merged, so both a wide chain (one
// row per strike) and a long one (one row per contract, NULL on the other side) work.
struct ChainStrike {
	double strike;
	double call;
	double put;
	double calls;
	double puts;
};

struct ChainBase : public StatHistoryBase {
	static constexpr idx_t REQUIRED_ARGS = 1;
	static constexpr idx_t CONFIG_START = 3;

	static bool NullableArgument(idx_t column) {
		return column == 1 || column == 2;
	}

	template <class STATE>
	static void AddRow(STATE &state, const FinRow &row) {
		if (!row.valid[1] && !row.valid[2]) {
			return;
		}
		for (idx_t c = 0; c < 3; c++) {
			if (row.valid[c] && !(std::isfinite(row.v[c]) && row.v[c] >= 0.0)) {
				state.invalid = true;
				return;
			}
		}
		state.data->insert(state.data->end(), {row.v[0], row.v[1], row.v[2]});
	}

	//! Strikes in ascending order with the sum and count of each side.
	static vector<ChainStrike> Merge(const vector<double> &data) {
		vector<ChainStrike> rows;
		rows.reserve(data.size() / 3);
		for (idx_t i = 0; i + 2 < data.size(); i += 3) {
			const bool has_call = !std::isnan(data[i + 1]);
			const bool has_put = !std::isnan(data[i + 2]);
			rows.push_back({data[i], has_call ? data[i + 1] : 0.0, has_put ? data[i + 2] : 0.0, double(has_call),
			                double(has_put)});
		}
		// Sorting on every field keeps the sums independent of the input order.
		std::sort(rows.begin(), rows.end(), [](const ChainStrike &l, const ChainStrike &r) {
			return std::tie(l.strike, l.call, l.put, l.calls) < std::tie(r.strike, r.call, r.put, r.calls);
		});
		vector<ChainStrike> merged;
		for (auto &row : rows) {
			if (merged.empty() || merged.back().strike != row.strike) {
				merged.push_back(row);
				continue;
			}
			auto &last = merged.back();
			last.call += row.call;
			last.put += row.put;
			last.calls += row.calls;
			last.puts += row.puts;
		}
		return merged;
	}
};

static void ChainRequirePositive(const char *name, const char *parameter, double value, bool valid) {
	if (!valid || !std::isfinite(value) || value <= 0.0) {
		throw InvalidInputException("%s: %s must be a positive number", name, parameter);
	}
}

// Put-call parity C - P = D (F - K) as a least-squares line in K: D = -slope, F = intercept / D.
struct ImpliedForwardOperation : public ChainBase {
	static void ValidateParameter(idx_t column, double value, bool valid) {
		if (column == 3) {
			ChainRequirePositive("fin_implied_forward", "ttm", value, valid);
		}
	}
	static vector<string> FieldNames() {
		return {"forward", "discount_factor", "rate", "strikes"};
	}
	static LogicalType ReturnType() {
		return StatStructType<ImpliedForwardOperation>();
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		if (input_count > 3) {
			ValidateParameter(3, row.v[3], row.valid[3]);
			SetParams(state, row.v + 3, 1, "fin_implied_forward");
		}
		AddRow(state, row);
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		vector<std::pair<double, double>> points;
		for (auto &row : Merge(*state.data)) {
			if (row.calls > 0.0 && row.puts > 0.0) {
				points.emplace_back(row.strike, row.call / row.calls - row.put / row.puts);
			}
		}
		if (points.size() < 2) {
			return false;
		}
		const double n = double(points.size());
		double mean_k = 0.0;
		double mean_y = 0.0;
		for (auto &point : points) {
			mean_k += point.first / n;
			mean_y += point.second / n;
		}
		double sxx = 0.0;
		double sxy = 0.0;
		for (auto &point : points) {
			sxx += (point.first - mean_k) * (point.first - mean_k);
			sxy += (point.first - mean_k) * (point.second - mean_y);
		}
		const double discount = -sxy / sxx;
		if (!(discount > 0.0) || !std::isfinite(discount)) {
			return false;
		}
		out[0] = mean_k + mean_y / discount;
		out[1] = discount;
		out[2] = state.params_set ? -std::log(discount) / state.params[0] : StatNaN();
		out[3] = n;
		return true;
	}
};

// Variance swap strike by static replication, discretized as in the Cboe VIX methodology:
// 2 exp(rT) / T sum(dK / K^2 Q(K)) - (F / K0 - 1)^2 / T.
struct VarianceSwapOperation : public ChainBase {
	static void ValidateParameter(idx_t column, double value, bool valid) {
		if (column == 3 || column == 4) {
			ChainRequirePositive("fin_variance_swap_strike", column == 3 ? "forward" : "ttm", value, valid);
		} else if (column == 5 && (!valid || !std::isfinite(value))) {
			throw InvalidInputException("fin_variance_swap_strike: rate must be a finite number");
		}
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		for (idx_t c = 3; c < input_count; c++) {
			ValidateParameter(c, row.v[c], row.valid[c]);
		}
		double params[3] = {row.v[3], row.v[4], input_count > 5 ? row.v[5] : 0.0};
		SetParams(state, params, 3, "fin_variance_swap_strike");
		AddRow(state, row);
	}
	template <class STATE>
	static bool ComputeScalar(STATE &state, double &out) {
		if (!state.params_set) {
			return false;
		}
		const double forward = state.params[0];
		const double ttm = state.params[1];
		const double growth = std::exp(state.params[2] * ttm);
		auto rows = Merge(*state.data);
		// K0 is the highest strike at or below the forward.
		idx_t atm = rows.size();
		for (idx_t i = 0; i < rows.size() && rows[i].strike <= forward; i++) {
			atm = i;
		}
		if (atm == rows.size()) {
			return false;
		}
		vector<std::pair<double, double>> quotes;
		for (idx_t i = 0; i < rows.size(); i++) {
			auto &row = rows[i];
			const double call = row.calls > 0.0 ? row.call / row.calls : StatNaN();
			const double put = row.puts > 0.0 ? row.put / row.puts : StatNaN();
			double price = i < atm ? put : call;
			if (i == atm) {
				// Mean of call and put; parity fills in a missing side.
				const double parity = (forward - row.strike) / growth;
				price = std::isnan(call) ? put + 0.5 * parity
				                         : std::isnan(put) ? call - 0.5 * parity : 0.5 * (call + put);
			}
			if (std::isnan(price)) {
				continue;
			}
			if (!(row.strike > 0.0)) {
				return false;
			}
			quotes.emplace_back(row.strike, price);
		}
		if (quotes.size() < 2) {
			return false;
		}
		double sum = 0.0;
		for (idx_t i = 0; i < quotes.size(); i++) {
			const double below = i > 0 ? quotes[i - 1].first : quotes[i].first;
			const double above = i + 1 < quotes.size() ? quotes[i + 1].first : quotes[i].first;
			const double width = i > 0 && i + 1 < quotes.size() ? 0.5 * (above - below) : above - below;
			sum += width / (quotes[i].first * quotes[i].first) * quotes[i].second;
		}
		const double gap = forward / rows[atm].strike - 1.0;
		out = (2.0 * growth * sum - gap * gap) / ttm;
		return out >= 0.0;
	}
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		StatScalarFinalizeMixin::FinalizeWith<T, STATE, VarianceSwapOperation>(state, target, finalize_data);
	}
};

// Strike at which the open contracts pay out least in total. The payout is piecewise linear in the settlement price,
// so its minimum is at a strike; ties go to the lowest one.
struct MaxPainOperation : public ChainBase {
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t) {
		AddRow(state, row);
	}
	template <class STATE>
	static bool ComputeScalar(STATE &state, double &out) {
		auto rows = Merge(*state.data);
		double puts_above = 0.0;
		double total = 0.0;
		for (auto &row : rows) {
			puts_above += row.put;
			total += row.call + row.put;
		}
		if (!(total > 0.0) || !std::isfinite(total)) {
			return false;
		}
		// Moving the settlement up past a strike adds calls below and removes puts above to the slope of the payout.
		double calls_below = 0.0;
		for (auto &row : rows) {
			calls_below += row.call;
			puts_above -= row.put;
			out = row.strike;
			if (calls_below >= puts_above) {
				return true;
			}
		}
		return true;
	}
	template <class T, class STATE>
	static void Finalize(STATE &state, T &target, AggregateFinalizeData &finalize_data) {
		StatScalarFinalizeMixin::FinalizeWith<T, STATE, MaxPainOperation>(state, target, finalize_data);
	}
};

//! Nelder-Mead minimizer for the smile fits.
template <idx_t N, class FUNC>
static double SmileMinimize(FUNC &&objective, array<double, N> &x, const array<double, N> &step, idx_t max_iter) {
	array<array<double, N>, N + 1> points;
	array<double, N + 1> values;
	for (idx_t i = 0; i <= N; i++) {
		points[i] = x;
		if (i > 0) {
			points[i][i - 1] += step[i - 1];
		}
		values[i] = objective(points[i]);
	}
	array<idx_t, N + 1> order;
	for (idx_t iteration = 0; iteration < max_iter; iteration++) {
		for (idx_t i = 0; i <= N; i++) {
			order[i] = i;
		}
		std::sort(order.begin(), order.end(), [&](idx_t l, idx_t r) {
			return values[l] < values[r] || (values[l] == values[r] && l < r);
		});
		const idx_t best = order[0];
		const idx_t worst = order[N];
		double spread = 0.0;
		for (idx_t i = 0; i <= N; i++) {
			for (idx_t d = 0; d < N; d++) {
				spread = std::max(spread, std::fabs(points[i][d] - points[best][d]));
			}
		}
		if (spread < 1e-10) {
			break;
		}
		array<double, N> center;
		center.fill(0.0);
		for (idx_t i = 0; i < N; i++) {
			for (idx_t d = 0; d < N; d++) {
				center[d] += points[order[i]][d] / double(N);
			}
		}
		auto move = [&](double factor, array<double, N> &out) {
			for (idx_t d = 0; d < N; d++) {
				out[d] = center[d] + factor * (points[worst][d] - center[d]);
			}
			return objective(out);
		};
		array<double, N> trial;
		double value = move(-1.0, trial);
		if (value < values[best]) {
			array<double, N> further;
			const double further_value = move(-2.0, further);
			if (further_value < value) {
				trial = further;
				value = further_value;
			}
		} else if (!(value < values[order[N - 1]])) {
			value = move(value < values[worst] ? -0.5 : 0.5, trial);
			if (!(value < values[worst])) {
				for (idx_t i = 1; i <= N; i++) {
					auto &point = points[order[i]];
					for (idx_t d = 0; d < N; d++) {
						point[d] = 0.5 * (point[d] + points[best][d]);
					}
					values[order[i]] = objective(point);
				}
				continue;
			}
		}
		points[worst] = trial;
		values[worst] = value;
	}
	const auto best = idx_t(std::min_element(values.begin(), values.end()) - values.begin());
	x = points[best];
	return values[best];
}

struct SmilePoint {
	double x;
	double y;
	double weight;
};

struct SmileBase : public StatHistoryBase {
	template <class STATE>
	static void AddPoint(STATE &state, double x, double y, double weight, bool valid) {
		if (!valid || !std::isfinite(x) || !(std::isfinite(y) && y > 0.0) || !(std::isfinite(weight) && weight >= 0.0)) {
			state.invalid = true;
			return;
		}
		if (weight > 0.0) {
			state.data->insert(state.data->end(), {x, y, weight});
		}
	}

	//! Points in ascending order with weights that sum to one, and the number of distinct x values.
	static vector<SmilePoint> Points(const vector<double> &data, idx_t &distinct) {
		vector<SmilePoint> points;
		points.reserve(data.size() / 3);
		for (idx_t i = 0; i + 2 < data.size(); i += 3) {
			points.push_back({data[i], data[i + 1], data[i + 2]});
		}
		std::sort(points.begin(), points.end(), [](const SmilePoint &l, const SmilePoint &r) {
			return std::tie(l.x, l.y, l.weight) < std::tie(r.x, r.y, r.weight);
		});
		double total = 0.0;
		distinct = 0;
		for (idx_t i = 0; i < points.size(); i++) {
			total += points[i].weight;
			distinct += i == 0 || points[i].x != points[i - 1].x;
		}
		for (auto &point : points) {
			point.weight /= total;
		}
		return points;
	}
};

// Raw SVI fit with the Zeliade split: for fixed (m, sigma) the model is linear in (a, d = b rho sigma, c = b sigma),
// which leaves a two-dimensional search.
struct SviFitOperation : public SmileBase {
	static constexpr idx_t REQUIRED_ARGS = 2;
	static constexpr idx_t CONFIG_START = 3;
	static constexpr double MAX_RHO = 0.999;

	static vector<string> FieldNames() {
		return {"a", "b", "rho", "m", "sigma", "rmse"};
	}
	static LogicalType ReturnType() {
		return StatStructType<SviFitOperation>();
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		AddPoint(state, row.v[0], row.v[1], input_count > 2 ? row.v[2] : 1.0, true);
	}

	struct Linear {
		double a;
		double d;
		double c;
		double error;
	};

	//! Weighted least squares of y on 1 and u.
	template <class U>
	static void FitLine(const vector<SmilePoint> &points, U &&u, double &intercept, double &slope) {
		double mean_u = 0.0;
		double mean_y = 0.0;
		for (auto &point : points) {
			mean_u += point.weight * u(point);
			mean_y += point.weight * point.y;
		}
		double suu = 0.0;
		double suy = 0.0;
		for (auto &point : points) {
			const double du = u(point) - mean_u;
			suu += point.weight * du * du;
			suy += point.weight * du * (point.y - mean_y);
		}
		slope = suu > 0.0 ? suy / suu : 0.0;
		intercept = mean_y - slope * mean_u;
	}

	static Linear Inner(const vector<SmilePoint> &points, double m, double sigma) {
		auto y_of = [&](const SmilePoint &point) {
			return (point.x - m) / sigma;
		};
		auto measure = [&](double a, double d, double c) {
			Linear fit {a, d, c, 0.0};
			for (auto &point : points) {
				const double y = y_of(point);
				const double residual = a + d * y + c * std::sqrt(y * y + 1.0) - point.y;
				fit.error += point.weight * residual * residual;
			}
			return fit;
		};
		// Best slice for a given rho whose lowest variance is 0: a = -c sqrt(1 - rho^2), linear in c.
		auto touching = [&](double rho) {
			// The tiny margin keeps the evaluated minimum from rounding below 0.
			const double floor = std::sqrt(1.0 - rho * rho) * (1.0 - 1e-12);
			double numerator = 0.0;
			double denominator = 0.0;
			for (auto &point : points) {
				const double y = y_of(point);
				const double shape = rho * y + std::sqrt(y * y + 1.0) - floor;
				numerator += point.weight * shape * point.y;
				denominator += point.weight * shape * shape;
			}
			const double c = denominator > 0.0 ? numerator / denominator : 0.0;
			return measure(-c * floor, rho * c, c);
		};
		// Slices that would dip below 0 are replaced by the best one that touches 0.
		auto evaluate = [&](double a, double d, double c) {
			if (a + std::sqrt(std::max(c * c - d * d, 0.0)) >= 0.0) {
				return measure(a, d, c);
			}
			constexpr double GOLDEN = 0.6180339887498949;
			double low = -MAX_RHO;
			double high = MAX_RHO;
			auto left = touching(high - GOLDEN * (high - low));
			auto right = touching(low + GOLDEN * (high - low));
			for (idx_t i = 0; i < 40; i++) {
				if (left.error <= right.error) {
					high = low + GOLDEN * (high - low);
					right = left;
					left = touching(high - GOLDEN * (high - low));
				} else {
					low = high - GOLDEN * (high - low);
					left = right;
					right = touching(low + GOLDEN * (high - low));
				}
			}
			auto fit = left.error <= right.error ? left : right;
			auto projected = touching(c > 0.0 ? std::min(std::max(d / c, -MAX_RHO), MAX_RHO) : 0.0);
			return projected.error < fit.error ? projected : fit;
		};
		double my = 0.0, mz = 0.0, mw = 0.0;
		for (auto &point : points) {
			const double y = y_of(point);
			my += point.weight * y;
			mz += point.weight * std::sqrt(y * y + 1.0);
			mw += point.weight * point.y;
		}
		double syy = 0.0, syz = 0.0, szz = 0.0, syw = 0.0, szw = 0.0;
		for (auto &point : points) {
			const double y = y_of(point);
			const double dy = y - my;
			const double dz = std::sqrt(y * y + 1.0) - mz;
			const double dw = point.y - mw;
			syy += point.weight * dy * dy;
			syz += point.weight * dy * dz;
			szz += point.weight * dz * dz;
			syw += point.weight * dy * dw;
			szw += point.weight * dz * dw;
		}
		const double determinant = syy * szz - syz * syz;
		if (determinant > 1e-14 * syy * szz) {
			const double d = (szz * syw - syz * szw) / determinant;
			const double c = (syy * szw - syz * syw) / determinant;
			if (c >= 0.0 && std::fabs(d) <= MAX_RHO * c) {
				return evaluate(mw - d * my - c * mz, d, c);
			}
		}
		// The constrained optimum of a convex problem is on a face: rho = +-MAX_RHO or a flat slice.
		Linear best = evaluate(mw, 0.0, 0.0);
		for (double rho : {-MAX_RHO, MAX_RHO}) {
			double a, c;
			FitLine(
			    points,
			    [&](const SmilePoint &point) {
				    const double y = y_of(point);
				    return rho * y + std::sqrt(y * y + 1.0);
			    },
			    a, c);
			if (c > 0.0) {
				auto fit = evaluate(a, rho * c, c);
				if (fit.error < best.error) {
					best = fit;
				}
			}
		}
		return best;
	}

	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		idx_t distinct;
		auto points = Points(*state.data, distinct);
		if (distinct < 5) {
			return false;
		}
		const double low = points.front().x;
		const double width = points.back().x - low;
		// Search over the position of m in the quoted range and ln(sigma / range).
		auto objective = [&](const array<double, 2> &p) {
			const double excess = std::max(std::max(-1.0 - p[0], p[0] - 2.0), 0.0) +
			                      std::max(std::max(-7.0 - p[1], p[1] - 2.5), 0.0);
			const double position = std::min(std::max(p[0], -1.0), 2.0);
			const double log_sigma = std::min(std::max(p[1], -7.0), 2.5);
			return Inner(points, low + position * width, width * std::exp(log_sigma)).error * (1.0 + excess) +
			       1e-12 * excess;
		};
		vector<std::pair<double, array<double, 2>>> starts;
		for (idx_t i = 0; i <= 8; i++) {
			for (idx_t j = 0; j < 7; j++) {
				array<double, 2> start {{0.125 * double(i), -5.0 + double(j)}};
				starts.emplace_back(objective(start), start);
			}
		}
		std::sort(starts.begin(), starts.end());
		double best_error = std::numeric_limits<double>::infinity();
		array<double, 2> best {{0.0, 0.0}};
		for (idx_t i = 0; i < 3; i++) {
			auto x = starts[i].second;
			const double error = SmileMinimize<2>(objective, x, array<double, 2> {{0.06, 0.4}}, 400);
			if (error < best_error) {
				best_error = error;
				best = x;
			}
		}
		const double m = low + std::min(std::max(best[0], -1.0), 2.0) * width;
		const double sigma = width * std::exp(std::min(std::max(best[1], -7.0), 2.5));
		auto fit = Inner(points, m, sigma);
		out[0] = fit.a;
		out[1] = fit.c / sigma;
		out[2] = fit.c > 0.0 ? fit.d / fit.c : 0.0;
		out[3] = m;
		out[4] = sigma;
		out[5] = std::sqrt(fit.error);
		return true;
	}
};

struct SabrFitOperation : public SmileBase {
	static constexpr idx_t REQUIRED_ARGS = 2;
	static constexpr idx_t CONFIG_START = 2;
	//! A mean squared volatility error below this needs no further starting points.
	static constexpr double EXACT_FIT = 1e-20;

	//! Levenberg-Marquardt with a forward-difference Jacobian; moves x to the minimum and returns the error there.
	template <class EVALUATE>
	static double LeastSquares(const EVALUATE &evaluate, array<double, 3> &x, vector<double> &residuals) {
		static constexpr double LOWER[3] = {-10.0, -4.0, -12.0};
		static constexpr double UPPER[3] = {10.0, 4.0, 4.0};
		static constexpr double STEP = 1e-7;
		const idx_t count = residuals.size();
		vector<double> trial(count);
		vector<double> jacobian(3 * count);
		double error = evaluate(x, residuals);
		double damping = 1e-3;
		for (idx_t iteration = 0; iteration < 60 && std::isfinite(error); iteration++) {
			double normal[3][3] = {{0.0}};
			double gradient[3] = {0.0};
			for (idx_t c = 0; c < 3; c++) {
				auto shifted = x;
				const double step = x[c] + STEP > UPPER[c] ? -STEP : STEP;
				shifted[c] += step;
				if (!std::isfinite(evaluate(shifted, trial))) {
					return error;
				}
				for (idx_t i = 0; i < count; i++) {
					jacobian[c * count + i] = (trial[i] - residuals[i]) / step;
				}
			}
			for (idx_t r = 0; r < 3; r++) {
				for (idx_t i = 0; i < count; i++) {
					gradient[r] += jacobian[r * count + i] * residuals[i];
				}
				for (idx_t c = 0; c < 3; c++) {
					for (idx_t i = 0; i < count; i++) {
						normal[r][c] += jacobian[r * count + i] * jacobian[c * count + i];
					}
				}
			}
			bool improved = false;
			double gain = 0.0;
			for (; !improved && damping < 1e12; damping *= improved ? 0.1 : 8.0) {
				double m[3][3];
				for (idx_t r = 0; r < 3; r++) {
					for (idx_t c = 0; c < 3; c++) {
						m[r][c] = normal[r][c] + (r == c ? damping * (normal[r][r] + 1e-12) : 0.0);
					}
				}
				const double c00 = m[1][1] * m[2][2] - m[1][2] * m[2][1];
				const double c01 = m[1][2] * m[2][0] - m[1][0] * m[2][2];
				const double c02 = m[1][0] * m[2][1] - m[1][1] * m[2][0];
				const double det = m[0][0] * c00 + m[0][1] * c01 + m[0][2] * c02;
				if (!(det > 0.0)) {
					continue;
				}
				const double inverse[3][3] = {
				    {c00, m[0][2] * m[2][1] - m[0][1] * m[2][2], m[0][1] * m[1][2] - m[0][2] * m[1][1]},
				    {c01, m[0][0] * m[2][2] - m[0][2] * m[2][0], m[0][2] * m[1][0] - m[0][0] * m[1][2]},
				    {c02, m[0][1] * m[2][0] - m[0][0] * m[2][1], m[0][0] * m[1][1] - m[0][1] * m[1][0]}};
				auto candidate = x;
				for (idx_t r = 0; r < 3; r++) {
					double move = 0.0;
					for (idx_t c = 0; c < 3; c++) {
						move -= inverse[r][c] / det * gradient[c];
					}
					candidate[r] = MinValue(MaxValue(x[r] + MinValue(MaxValue(move, -1.0), 1.0), LOWER[r]), UPPER[r]);
				}
				const double next = evaluate(candidate, trial);
				if (next < error) {
					gain = error - next;
					improved = true;
					error = next;
					x = candidate;
					residuals.swap(trial);
				}
			}
			if (!improved || gain <= 1e-13 * error || error < EXACT_FIT * 1e-6) {
				break;
			}
		}
		return error;
	}

	static void ValidateParameter(idx_t column, double value, bool valid) {
		if (column == 2 || column == 3) {
			ChainRequirePositive("fin_sabr_fit", column == 2 ? "forward" : "ttm", value, valid);
		} else if (column == 4 && !(valid && value >= 0.0 && value <= 1.0)) {
			throw InvalidInputException("fin_sabr_fit: beta must be between 0 and 1");
		}
	}
	static vector<string> FieldNames() {
		return {"alpha", "beta", "rho", "nu", "rmse"};
	}
	static LogicalType ReturnType() {
		return StatStructType<SabrFitOperation>();
	}
	template <class STATE>
	static void UpdateRow(STATE &state, const FinRow &row, idx_t input_count) {
		for (idx_t c = 2; c < input_count; c++) {
			ValidateParameter(c, row.v[c], row.valid[c]);
		}
		double params[3] = {row.v[2], row.v[3], input_count > 4 ? row.v[4] : 1.0};
		SetParams(state, params, 3, "fin_sabr_fit");
		AddPoint(state, row.v[0], row.v[1], 1.0, row.v[0] > 0.0);
	}
	template <class STATE>
	static bool Compute(STATE &state, double *out) {
		idx_t distinct;
		auto points = Points(*state.data, distinct);
		if (distinct < 3) {
			return false;
		}
		const double forward = state.params[0];
		const double ttm = state.params[1];
		const double beta = state.params[2];
		auto nearest = std::min_element(points.begin(), points.end(), [&](const SmilePoint &l, const SmilePoint &r) {
			return std::fabs(l.x - forward) < std::fabs(r.x - forward);
		});
		const double log_alpha = std::log(nearest->y * std::pow(forward, 1.0 - beta));
		// Search over (ln alpha - ln alpha_0, atanh rho, ln nu).
		vector<double> residuals(points.size());
		auto evaluate = [&](const array<double, 3> &p, vector<double> &out_residuals) {
			double error = 0.0;
			for (idx_t i = 0; i < points.size(); i++) {
				const double vol = SABRVol(forward, points[i].x, ttm, std::exp(log_alpha + p[0]), beta,
				                           std::tanh(p[1]), std::exp(p[2]), 0.0);
				out_residuals[i] = std::sqrt(points[i].weight) * (vol - points[i].y);
				error += out_residuals[i] * out_residuals[i];
			}
			return std::isfinite(error) ? error : std::numeric_limits<double>::infinity();
		};
		double best_error = std::numeric_limits<double>::infinity();
		array<double, 3> best {{0.0, 0.0, 0.0}};
		for (double rho : {0.0, -0.6, 0.6}) {
			for (double log_nu : {-1.2, 0.3}) {
				array<double, 3> x {{0.0, rho, log_nu}};
				const double error = LeastSquares(evaluate, x, residuals);
				if (error < best_error) {
					best_error = error;
					best = x;
				}
			}
			if (best_error < EXACT_FIT) {
				break;
			}
		}
		if (!std::isfinite(best_error)) {
			return false;
		}
		out[0] = std::exp(log_alpha + best[0]);
		out[1] = beta;
		out[2] = std::tanh(best[1]);
		out[3] = std::exp(best[2]);
		out[4] = std::sqrt(best_error);
		return true;
	}
};

static void RegisterOptionSurfaceAggregates(ExtensionLoader &loader) {
	FinRegisterSet(loader, "fin_implied_forward",
	               {StatStructAggregate<StatHistoryState, ImpliedForwardOperation>("fin_implied_forward", FinDoubles(3)),
	                StatStructAggregate<StatHistoryState, ImpliedForwardOperation>("fin_implied_forward", FinDoubles(4))});
	FinRegisterSet(
	    loader, "fin_variance_swap_strike",
	    {StatScalarAggregate<StatHistoryState, VarianceSwapOperation>("fin_variance_swap_strike", FinDoubles(5)),
	     StatScalarAggregate<StatHistoryState, VarianceSwapOperation>("fin_variance_swap_strike", FinDoubles(6))});
	FinRegisterSet(loader, "fin_max_pain",
	               {StatScalarAggregate<StatHistoryState, MaxPainOperation>("fin_max_pain", FinDoubles(3))});
	FinRegisterSet(loader, "fin_svi_fit",
	               {StatStructAggregate<StatHistoryState, SviFitOperation>("fin_svi_fit", FinDoubles(2)),
	                StatStructAggregate<StatHistoryState, SviFitOperation>("fin_svi_fit", FinDoubles(3))});
	FinRegisterSet(loader, "fin_sabr_fit",
	               {StatStructAggregate<StatHistoryState, SabrFitOperation>("fin_sabr_fit", FinDoubles(4)),
	                StatStructAggregate<StatHistoryState, SabrFitOperation>("fin_sabr_fit", FinDoubles(5))});
}
