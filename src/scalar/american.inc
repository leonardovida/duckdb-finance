//===--------------------------------------------------------------------===//
// American options under Black-Scholes-Merton
//
// Spectral collocation for the early-exercise boundary (Andersen, Lake and Offengenden 2016, "High-performance
// American option pricing"). Everything is computed for a put with strike 1; calls use the put-call symmetry
// C(S, K, r, q) = P(K, S, q, r). The boundary depends on (ttm, rate, vol, dividend_yield) only, so rows that differ
// in spot or strike share one solve.
//===--------------------------------------------------------------------===//

//! Gauss-Legendre nodes and weights on [0, 1].
template <idx_t N>
struct GaussLegendreRule {
	GaussLegendreRule() {
		for (idx_t i = 0; i < N; i++) {
			double x = std::cos(FIN_PI * (double(i) + 0.75) / (double(N) + 0.5));
			double derivative = 1.0;
			for (idx_t iteration = 0; iteration < 100; iteration++) {
				double p0 = 1.0;
				double p1 = x;
				for (idx_t k = 2; k <= N; k++) {
					double p2 = ((2.0 * double(k) - 1.0) * x * p1 - (double(k) - 1.0) * p0) / double(k);
					p0 = p1;
					p1 = p2;
				}
				derivative = double(N) * (x * p1 - p0) / (x * x - 1.0);
				double step = p1 / derivative;
				x -= step;
				if (std::fabs(step) < 1e-15) {
					break;
				}
			}
			nodes[i] = 0.5 * (1.0 + x);
			weights[i] = 1.0 / ((1.0 - x * x) * derivative * derivative);
		}
	}

	array<double, N> nodes;
	array<double, N> weights;
};

//! Early-exercise boundary of an American put with strike 1.
class AmericanBoundary {
public:
	enum class Regime : uint8_t {
		EUROPEAN, //! early exercise never pays
		BOUNDARY, //! one exercise boundary, solved by collocation
		TREE      //! two boundaries (dividend_yield < rate < 0) or no convergence
	};

	//! Solves for the boundary unless the same parameters were solved last.
	void Prepare(double new_ttm, double new_rate, double new_vol, double new_dividend_yield) {
		if (prepared && new_ttm == ttm && new_rate == rate && new_vol == vol && new_dividend_yield == q) {
			return;
		}
		prepared = true;
		ttm = new_ttm;
		rate = new_rate;
		vol = new_vol;
		q = new_dividend_yield;
		if (rate <= 0.0 && q >= rate) {
			regime = Regime::EUROPEAN;
		} else if (rate < 0.0) {
			regime = Regime::TREE;
		} else {
			regime = Solve(true) || Solve(false) ? Regime::BOUNDARY : Regime::TREE;
		}
	}

	Regime GetRegime() const {
		return regime;
	}

	//! Boundary at full time to expiry, as a fraction of the strike.
	double Critical() const {
		return x_max * std::exp(-std::sqrt(std::max(values[0], 0.0)));
	}

	//! Early-exercise premium of a put with strike 1, for spot above the boundary.
	double Premium(double spot) const {
		static const GaussLegendreRule<PRICE_NODES> rule;
		const double log_spot = std::log(spot);
		double premium = 0.0;
		const idx_t panels = Panels();
		for (idx_t i = 0; i < PRICE_NODES * panels; i++) {
			// u = ttm sin^2(theta) makes both sqrt(u) and sqrt(ttm - u) smooth in theta.
			const double theta = HALF_PI * (double(i / PRICE_NODES) + rule.nodes[i % PRICE_NODES]) / double(panels);
			const double s = std::sin(theta);
			const double c = std::cos(theta);
			const PremiumTerms t(*this, log_spot, s, c);
			const double weight = HALF_PI * rule.weights[i % PRICE_NODES] / double(panels) * 2.0 * ttm * s * c;
			premium += weight * (rate * t.df_r * NormCDF(-t.dm) - q * spot * t.df_q * NormCDF(-t.dp));
		}
		return premium;
	}

	//! First two spot derivatives of Premium.
	void PremiumDerivatives(double spot, double &delta, double &gamma) const {
		static const GaussLegendreRule<GREEK_NODES> rule;
		delta = gamma = 0.0;
		const double log_spot = std::log(spot);
		// Close to the boundary the integrand changes fast where c is about `width`; c = sin(width * sinh(v)) resolves it.
		const double width =
		    std::min(std::max((log_spot - LogBoundary(1.0)) / (vol * std::sqrt(ttm)), 1e-8), 1.0);
		const double v_max = std::asinh(HALF_PI / width);
		const idx_t panels = Panels();
		for (idx_t i = 0; i < GREEK_NODES * panels; i++) {
			const double v = v_max * (double(i / GREEK_NODES) + rule.nodes[i % GREEK_NODES]) / double(panels);
			const double phi = width * std::sinh(v);
			const double s = std::cos(phi);
			const double c = std::sin(phi);
			const PremiumTerms t(*this, log_spot, s, c);
			const double weight = v_max * rule.weights[i % GREEK_NODES] / double(panels) * width * std::cosh(v) * 2.0 * ttm * s * c;
			const double pdf_p = NormPDF(t.dp);
			const double pdf_m = NormPDF(t.dm);
			delta += weight * (-rate * t.df_r * pdf_m / (spot * t.st) - q * t.df_q * (NormCDF(-t.dp) - pdf_p / t.st));
			gamma += weight * (rate * t.df_r * pdf_m * (t.dm / t.st + 1.0) / (spot * spot * t.st) +
			                   q * t.df_q * pdf_p * (1.0 - t.dp / t.st) / (spot * t.st));
		}
	}

private:
	static constexpr idx_t DEGREE = 10;
	static constexpr idx_t SOLVE_NODES = 12;
	static constexpr idx_t PRICE_NODES = 24;
	static constexpr idx_t GREEK_NODES = 64;
	static constexpr idx_t MAX_ITERATIONS = 24;
	static constexpr double TOLERANCE = 1e-5;
	static constexpr double HALF_PI = 0.5 * FIN_PI;

	//! Quadrature panels: the integrands turn into steps when the drift over the life outgrows the volatility.
	idx_t Panels() const {
		return 1 + idx_t(std::min(0.5 * std::fabs(rate - q) * std::sqrt(ttm) / vol, 63.0));
	}

	//! Black-Scholes terms between today and the boundary at time to expiry ttm * s^2, where c^2 + s^2 = 1.
	struct PremiumTerms {
		PremiumTerms(const AmericanBoundary &b, double log_spot, double s, double c) {
			const double time = b.ttm * c * c;
			st = b.vol * std::sqrt(b.ttm) * c;
			dm = (log_spot - b.LogBoundary(s) + (b.rate - b.q) * time) / st - 0.5 * st;
			dp = dm + st;
			df_r = std::exp(-b.rate * time);
			df_q = std::exp(-b.q * time);
		}

		double st;
		double dm;
		double dp;
		double df_r;
		double df_q;
	};

	//! ln B at time to expiry ttm * x^2.
	double LogBoundary(double x) const {
		// Clenshaw recurrence on z = 2x - 1.
		const double z = 2.0 * x - 1.0;
		double b1 = 0.0;
		double b2 = 0.0;
		for (idx_t k = DEGREE; k > 0; k--) {
			double b0 = coefficients[k] + 2.0 * z * b1 - b2;
			b2 = b1;
			b1 = b0;
		}
		double h = coefficients[0] + z * b1 - b2;
		return log_x_max - std::sqrt(std::max(h, 0.0));
	}

	void Interpolate() {
		static const ChebyshevCosines cosines;
		for (idx_t k = 0; k <= DEGREE; k++) {
			double sum = 0.5 * (values[0] + (k % 2 == 0 ? values[DEGREE] : -values[DEGREE]));
			for (idx_t i = 1; i < DEGREE; i++) {
				sum += values[i] * cosines.table[(i * k) % (2 * DEGREE)];
			}
			coefficients[k] = sum * (k == 0 || k == DEGREE ? 1.0 : 2.0) / double(DEGREE);
		}
	}

	struct ChebyshevCosines {
		ChebyshevCosines() {
			for (idx_t i = 0; i < 2 * DEGREE; i++) {
				table[i] = std::cos(FIN_PI * double(i) / double(DEGREE));
			}
		}
		array<double, 2 * DEGREE> table;
	};

	//! Chebyshev polynomials at the quadrature points of every collocation node.
	struct ChebyshevBasis {
		ChebyshevBasis() {
			const GaussLegendreRule<SOLVE_NODES> rule;
			for (idx_t i = 0; i < DEGREE; i++) {
				const double x = 0.5 * (1.0 + std::cos(FIN_PI * double(i) / double(DEGREE)));
				for (idx_t j = 0; j < SOLVE_NODES; j++) {
					const double z = 2.0 * x * std::sin(HALF_PI * rule.nodes[j]) - 1.0;
					for (idx_t k = 0; k <= DEGREE; k++) {
						table[i][k][j] = k == 0 ? 1.0 : k == 1 ? z : 2.0 * z * table[i][k - 1][j] - table[i][k - 2][j];
					}
				}
			}
		}
		array<array<array<double, SOLVE_NODES>, DEGREE + 1>, DEGREE> table;
	};

	//! Bjerksund-Stensland (1993) boundary, used as the starting point.
	double InitialBoundary(double tau) const {
		// Call boundary for swapped rates, mapped back through B_put = 1 / B_call.
		const double carry = q - rate;
		const double var = vol * vol;
		const double half = 0.5 - carry / var;
		const double beta = half + std::sqrt(std::max(half * half + 2.0 * q / var, 0.0));
		const double start = std::max(1.0, 1.0 / x_max);
		if (!(beta > 1.0 + 1e-9)) {
			return x_max * std::exp(-vol * std::sqrt(tau));
		}
		const double perpetual = std::max(beta / (beta - 1.0), start * (1.0 + 1e-12));
		const double h = -(carry * tau + 2.0 * vol * std::sqrt(tau)) * start / (perpetual - start);
		const double boundary = start + (perpetual - start) * (1.0 - std::exp(std::min(h, 0.0)));
		return std::min(x_max, 1.0 / boundary);
	}

	//! Fixed-point iteration for the boundary. The `smooth` equation (FP-B in the paper) converges fastest but can
	//! oscillate when |rate - q| ttm is large against the variance; the other one (FP-A) is slower and stable there.
	bool Solve(bool smooth) {
		static const GaussLegendreRule<SOLVE_NODES> rule;
		static const ChebyshevCosines cosines;
		static const ChebyshevBasis basis;
		x_max = q > rate ? rate / q : 1.0;
		log_x_max = std::log(x_max);
		const double root_ttm = std::sqrt(ttm);
		array<double, DEGREE + 1> x;
		array<array<double, SOLVE_NODES>, DEGREE> growth_r, growth_q;
		for (idx_t i = 0; i <= DEGREE; i++) {
			x[i] = 0.5 * (1.0 + cosines.table[i]);
			double log_ratio = i == DEGREE ? 0.0 : std::log(InitialBoundary(ttm * x[i] * x[i])) - log_x_max;
			values[i] = log_ratio * log_ratio;
		}
		array<double, SOLVE_NODES> sines, cosine, jacobian;
		for (idx_t j = 0; j < SOLVE_NODES; j++) {
			const double theta = HALF_PI * rule.nodes[j];
			sines[j] = std::sin(theta);
			cosine[j] = std::cos(theta);
			jacobian[j] = HALF_PI * rule.weights[j] * 2.0 * sines[j] * cosine[j];
			for (idx_t i = 0; i < DEGREE; i++) {
				const double u = ttm * x[i] * x[i] * sines[j] * sines[j];
				growth_r[i][j] = std::exp(rate * u);
				growth_q[i][j] = std::exp(q * u);
			}
		}
		double last_change = FIN_INF;
		const idx_t max_iterations = smooth ? MAX_ITERATIONS : 10 * MAX_ITERATIONS;
		for (idx_t iteration = 0; iteration < max_iterations; iteration++) {
			Interpolate();
			double change = 0.0;
			array<double, DEGREE + 1> next = values;
			for (idx_t i = 0; i < DEGREE; i++) {
				const double tau = ttm * x[i] * x[i];
				const double log_b = log_x_max - std::sqrt(std::max(values[i], 0.0));
				const double st_full = vol * root_ttm * x[i];
				const double dm_full = (log_b + (rate - q) * tau) / st_full - 0.5 * st_full;
				const double dp_full = dm_full + st_full;
				double numerator = smooth ? NormPDF(dm_full) / st_full : NormCDF(dm_full);
				double denominator = (smooth ? NormPDF(dp_full) / st_full : 0.0) + NormCDF(dp_full);
				array<double, SOLVE_NODES> h;
				h.fill(0.0);
				for (idx_t k = 0; k <= DEGREE; k++) {
					for (idx_t j = 0; j < SOLVE_NODES; j++) {
						h[j] += coefficients[k] * basis.table[i][k][j];
					}
				}
				for (idx_t j = 0; j < SOLVE_NODES; j++) {
					const double st = st_full * cosine[j];
					const double time = tau * cosine[j] * cosine[j];
					const double log_boundary = log_x_max - std::sqrt(std::max(h[j], 0.0));
					const double dm = (log_b - log_boundary + (rate - q) * time) / st - 0.5 * st;
					const double weight = tau * jacobian[j];
					numerator += rate * weight * growth_r[i][j] * (smooth ? NormPDF(dm) / st : NormCDF(dm));
					if (q != 0.0) {
						const double dp = dm + st;
						denominator += q * weight * growth_q[i][j] * (NormCDF(dp) + (smooth ? NormPDF(dp) / st : 0.0));
					}
				}
				double log_next = std::log(numerator / denominator) - (rate - q) * tau;
				if (!IsFinite(log_next)) {
					return false;
				}
				log_next = std::min(log_next, log_x_max);
				change = std::max(change, std::fabs(log_next - log_b));
				next[i] = (log_next - log_x_max) * (log_next - log_x_max);
			}
			values = next;
			if (change < (smooth ? TOLERANCE : 0.01 * TOLERANCE)) {
				Interpolate();
				return true;
			}
			if (smooth && iteration > 3 && change > 0.7 * last_change) {
				return false;
			}
			last_change = change;
		}
		return false;
	}

private:
	bool prepared = false;
	Regime regime = Regime::EUROPEAN;
	double ttm = 0.0;
	double rate = 0.0;
	double vol = 0.0;
	double q = 0.0;
	double x_max = 1.0;
	double log_x_max = 0.0;
	array<double, DEGREE + 1> values;
	array<double, DEGREE + 1> coefficients;
};

//! Value of an American option on a deterministic spot path: the best discounted payoff over all exercise times.
static double AmericanZeroVolPrice(const OptionRow &o) {
	auto value = [&](double t) {
		double diff = o.spot * std::exp(-o.dividend_yield * t) - o.strike * std::exp(-o.rate * t);
		return std::max(o.call ? diff : -diff, 0.0);
	};
	double best = std::max(value(0.0), value(o.ttm));
	const double ratio = (o.dividend_yield * o.spot) / (o.rate * o.strike);
	if (o.rate != 0.0 && ratio > 0.0 && o.dividend_yield != o.rate) {
		const double turning = std::log(ratio) / (o.dividend_yield - o.rate);
		if (turning > 0.0 && turning < o.ttm) {
			best = std::max(best, value(turning));
		}
	}
	return best;
}

struct AmericanValue {
	double price;
	double delta;
	double gamma;
	double european;
	//! Spot at which immediate exercise becomes optimal; NaN when it never does.
	double critical_spot;
	bool exercise_now;
};

//! American option pricer that reuses the exercise boundary while ttm, rate, vol and dividend yield stay the same.
class AmericanPricer {
public:
	//! False for invalid inputs. Without `derivatives`, delta and gamma are left out.
	bool Value(const OptionRow &o, AmericanValue &out, idx_t slot = 0, bool derivatives = true) {
		auto &boundary = boundaries[slot];
		if (!ValidBSMInputs(o)) {
			return false;
		}
		const double intrinsic = OptionPayoff(o.call, o.spot, o.strike);
		out.european = BSMPrice(o);
		out.critical_spot = FIN_NAN;
		out.delta = out.gamma = FIN_NAN;
		out.exercise_now = false;
		if (o.ttm == 0.0 || o.vol == 0.0) {
			out.price = o.ttm == 0.0 ? intrinsic : AmericanZeroVolPrice(o);
			return IsFinite(out.price);
		}
		BSMKernel k;
		if (!MakeBSMKernel(o, k)) {
			return false;
		}
		boundary.Prepare(o.ttm, o.call ? o.dividend_yield : o.rate, o.vol, o.call ? o.rate : o.dividend_yield);
		out.price = out.european;
		out.delta = BSMDeltaFromKernel(o.call, k);
		out.gamma = BSMGammaFromKernel(k);
		if (boundary.GetRegime() == AmericanBoundary::Regime::TREE) {
			return TreeValue(o, out, derivatives);
		}
		if (boundary.GetRegime() == AmericanBoundary::Regime::EUROPEAN) {
			return IsFinite(out.price);
		}
		const double critical = boundary.Critical();
		out.critical_spot = o.call ? o.strike / critical : o.strike * critical;
		const double ratio = o.call ? o.strike / o.spot : o.spot / o.strike;
		if (ratio <= critical) {
			out.exercise_now = true;
			out.price = intrinsic;
			out.delta = o.call ? 1.0 : -1.0;
			out.gamma = 0.0;
			return true;
		}
		const double premium = boundary.Premium(ratio);
		out.price += (o.call ? o.spot : o.strike) * premium;
		if (derivatives) {
			double slope, curvature;
			boundary.PremiumDerivatives(ratio, slope, curvature);
			out.delta += o.call ? premium - ratio * slope : slope;
			out.gamma += o.call ? curvature * ratio * ratio / o.spot : curvature / o.strike;
		}
		// Exercising at the best date known today is a lower bound, whatever the volatility.
		out.price = std::max(out.price, std::max(out.european, AmericanZeroVolPrice(o)));
		return IsFinite(out.price);
	}

	double Price(const OptionRow &o, idx_t slot = 0) {
		AmericanValue value;
		return Value(o, value, slot, false) ? value.price : FIN_NAN;
	}

	//! Fills {delta, gamma, vega, theta, rho} with the conventions of fin_bsm_greeks.
	bool Greeks(const OptionRow &o, const AmericanValue &value, array<double, 5> &greeks) {
		if (!(o.ttm > 0.0) || !(o.vol > 0.0)) {
			return false;
		}
		if (value.exercise_now) {
			greeks = {value.delta, 0.0, 0.0, 0.0, 0.0};
			return true;
		}
		auto difference = [&](double OptionRow::*field, double step, idx_t slot) {
			OptionRow up = o;
			OptionRow down = o;
			up.*field += step;
			down.*field -= step;
			return (Price(up, slot) - Price(down, slot + 1)) / (2.0 * step);
		};
		double vega = std::max(difference(&OptionRow::vol, 0.005 * o.vol, 1), 0.0);
		double rho = difference(&OptionRow::rate, 1e-4, 3);
		// Before exercise the price solves the Black-Scholes equation, which gives theta from delta and gamma. More
		// time never makes an American option worth less, so theta is not positive.
		double theta = o.rate * value.price - (o.rate - o.dividend_yield) * o.spot * value.delta -
		               0.5 * o.vol * o.vol * o.spot * o.spot * value.gamma;
		theta = std::min(theta, 0.0);
		greeks = {value.delta, value.gamma, vega, theta, rho};
		return true;
	}

	double ImpliedVol(const OptionRow &input, double price) {
		OptionRow o = input;
		o.vol = 0.0;
		if (!ValidBSMInputs(o) || !(o.ttm > 0.0) || !IsFinite(price)) {
			return FIN_NAN;
		}
		const double tolerance = 1e-9 * std::max(o.spot, o.strike);
		const double floor_price = AmericanZeroVolPrice(o);
		const double cap = o.call ? o.spot * std::max(1.0, std::exp(-o.dividend_yield * o.ttm))
		                          : o.strike * std::max(1.0, std::exp(-o.rate * o.ttm));
		if (!IsFinite(floor_price) || price < floor_price - tolerance || !(price < cap)) {
			return FIN_NAN;
		}
		if (price <= floor_price + tolerance) {
			return 0.0;
		}
		// An American option is worth at least the European one, so the European volatility is an upper bound.
		double hi = BSMImpliedVol(o, price, 0.2, 1e-8, 100);
		if (!IsFinite(hi) || !(hi > 0.0)) {
			hi = 1.0;
		}
		o.vol = hi;
		double hi_diff = Price(o) - price;
		double lo = 0.0;
		for (idx_t i = 0; i < 32 && hi_diff < -tolerance; i++) {
			lo = hi;
			hi *= 2.0;
			o.vol = hi;
			hi_diff = Price(o) - price;
		}
		if (!IsFinite(hi_diff) || hi_diff < -tolerance) {
			return FIN_NAN;
		}
		if (hi_diff <= tolerance) {
			return hi;
		}
		// Newton step first, then secant steps, inside a bracket.
		double vol = hi;
		double diff = hi_diff;
		BSMKernel k;
		double slope = MakeBSMKernel(o, k) ? BSMVegaFromKernel(k) : 0.0;
		for (idx_t i = 0; i < 100; i++) {
			double next = vol - diff / slope;
			if (!(next > lo && next < hi)) {
				next = 0.5 * (lo + hi);
			}
			o.vol = next;
			double next_diff = Price(o) - price;
			if (!IsFinite(next_diff)) {
				return FIN_NAN;
			}
			if (std::fabs(next_diff) <= tolerance || hi - lo <= 1e-12 * hi) {
				return next;
			}
			(next_diff < 0.0 ? lo : hi) = next;
			slope = (next_diff - diff) / (next - vol);
			vol = next;
			diff = next_diff;
		}
		return FIN_NAN;
	}

private:
	//! Early-exercise premium with two exercise boundaries: American minus European tree, averaged over two step
	//! counts. The trees share their lattice error, so the difference is much smoother in spot than either price.
	double TreePremium(const OptionRow &o, bool &exercise_now) {
		// CRR has no valid probability once the drift of a step outgrows its volatility; the JR tree always has one.
		const bool steep = std::fabs(o.rate - o.dividend_yield) * std::sqrt(o.ttm / double(TREE_STEPS)) > 0.5 * o.vol;
		const auto tree = steep ? BinomialTree::JR : BinomialTree::CRR;
		double american = 0.0;
		double european = 0.0;
		for (int64_t steps : {TREE_STEPS, TREE_STEPS + 1}) {
			american += 0.5 * BinomialPrice(o, steps, ExerciseStyle::AMERICAN, tree, buffer);
			european += 0.5 * BinomialPrice(o, steps, ExerciseStyle::EUROPEAN, tree, buffer);
		}
		const double intrinsic = OptionPayoff(o.call, o.spot, o.strike);
		exercise_now = intrinsic > 0.0 && american <= intrinsic * (1.0 + 1e-12);
		return exercise_now ? intrinsic - BSMPrice(o) : std::max(american - european, 0.0);
	}

	//! Expects the European price, delta and gamma in `out` and adds the early-exercise premium.
	bool TreeValue(const OptionRow &o, AmericanValue &out, bool derivatives) {
		const double premium = TreePremium(o, out.exercise_now);
		if (out.exercise_now) {
			out.price = OptionPayoff(o.call, o.spot, o.strike);
			out.delta = o.call ? 1.0 : -1.0;
			out.gamma = 0.0;
			return true;
		}
		out.price = std::max(out.european + premium, AmericanZeroVolPrice(o));
		if (derivatives) {
			// Wide enough to span several nodes, which are 2 vol sqrt(ttm / TREE_STEPS) apart.
			const double step = std::min(0.2 * o.vol * std::sqrt(o.ttm), 0.25) * o.spot;
			OptionRow up = o;
			OptionRow down = o;
			up.spot += step;
			down.spot -= step;
			bool ignored;
			const double up_premium = TreePremium(up, ignored);
			const double down_premium = TreePremium(down, ignored);
			out.delta += (up_premium - down_premium) / (2.0 * step);
			out.gamma = std::max(out.gamma + (up_premium - 2.0 * premium + down_premium) / (step * step), 0.0);
		}
		return IsFinite(out.price);
	}

	static constexpr int64_t TREE_STEPS = 1000;

	//! Boundaries of the row itself and of the four bumped rows behind vega and rho.
	array<AmericanBoundary, 5> boundaries;
	vector<double> buffer;
};

static LogicalType AmericanAllType() {
	return FinanceStructType({{"price", LogicalTypeId::DOUBLE},
	                          {"delta", LogicalTypeId::DOUBLE},
	                          {"gamma", LogicalTypeId::DOUBLE},
	                          {"vega", LogicalTypeId::DOUBLE},
	                          {"theta", LogicalTypeId::DOUBLE},
	                          {"rho", LogicalTypeId::DOUBLE},
	                          {"european_price", LogicalTypeId::DOUBLE},
	                          {"early_exercise_premium", LogicalTypeId::DOUBLE},
	                          {"exercise_now", LogicalTypeId::BOOLEAN}});
}

static void AmericanPriceFunction(DataChunk &args, ExpressionState &, Vector &result) {
	OptionReader reader(args, "fin_american_price", ExerciseStyle::AMERICAN);
	AmericanPricer pricer;
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		OptionRow o;
		return reader.Read(input, row, o) ? pricer.Price(o) : FIN_NAN;
	});
}

static void AmericanGreeksFunction(DataChunk &args, ExpressionState &, Vector &result) {
	OptionReader reader(args, "fin_american_greeks", ExerciseStyle::AMERICAN);
	AmericanPricer pricer;
	ExecuteStructRows<5>(args, result, [&](const PreparedInputs &input, idx_t row, array<double, 5> &v) {
		OptionRow o;
		AmericanValue value;
		return reader.Read(input, row, o) && pricer.Value(o, value) && pricer.Greeks(o, value, v);
	});
}

static void AmericanAllFunction(DataChunk &args, ExpressionState &, Vector &result) {
	OptionReader reader(args, "fin_american_all", ExerciseStyle::AMERICAN);
	AmericanPricer pricer;
	auto exercise_now = FlatVector::GetDataMutable<bool>(StructVector::GetEntries(result)[8]);
	ExecuteStructRows<8>(args, result, [&](const PreparedInputs &input, idx_t row, array<double, 8> &v) {
		OptionRow o;
		AmericanValue value;
		array<double, 5> greeks;
		if (!reader.Read(input, row, o) || !pricer.Value(o, value) || !pricer.Greeks(o, value, greeks)) {
			return false;
		}
		v = {value.price, greeks[0], greeks[1], greeks[2], greeks[3], greeks[4], value.european,
		     value.price - value.european};
		exercise_now[row] = value.exercise_now;
		return true;
	});
}

//! (kind, price, spot, strike, ttm, rate[, dividend_yield]) or (spec, price).
static void AmericanImpliedVolFunction(DataChunk &args, ExpressionState &, Vector &result) {
	AmericanPricer pricer;
	if (args.data[0].GetType().id() == LogicalTypeId::STRUCT) {
		OptionReader reader(args, "fin_american_implied_vol", ExerciseStyle::AMERICAN);
		ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
			OptionRow o;
			return reader.Read(input, row, o) ? pricer.ImpliedVol(o, input.GetDouble(1, row)) : FIN_NAN;
		});
		return;
	}
	ConfigArg<bool> kind(args, 0, ParseCallKind, true);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		OptionRow o;
		o.call = kind.Get(input, row);
		o.spot = input.GetDouble(2, row);
		o.strike = input.GetDouble(3, row);
		o.ttm = input.GetDouble(4, row);
		o.rate = input.GetDouble(5, row);
		o.vol = 0.0;
		o.dividend_yield = OptionalDouble(input, 6, row, 0.0);
		return pricer.ImpliedVol(o, input.GetDouble(1, row));
	});
}
