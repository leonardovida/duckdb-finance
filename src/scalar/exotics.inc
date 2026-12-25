//===--------------------------------------------------------------------===//
// Exotic options: averages, extremes, spreads, double barriers and Heston
//===--------------------------------------------------------------------===//

//! Arithmetic-average Asian option by conditioning on the geometric average (Curran 1994, Rogers and Shi 1995).
//! `observations` equally spaced fixings end at expiry; 0 averages continuously.
static double AsianPrice(const OptionRow &o, int64_t observations) {
	if (!ValidBSMInputs(o)) {
		return FIN_NAN;
	}
	if (o.ttm == 0.0) {
		return OptionPayoff(o.call, o.spot, o.strike);
	}
	constexpr idx_t CONTINUOUS_NODES = 32;
	static const GaussLegendreRule<CONTINUOUS_NODES> rule;
	const bool continuous = observations == 0;
	const idx_t count = continuous ? CONTINUOUS_NODES : idx_t(observations);
	const double n = double(observations);
	const double carry = o.rate - o.dividend_yield;
	const double discount = std::exp(-o.rate * o.ttm);
	// Variance of the average of the Brownian path, per unit of time.
	const double variance = continuous ? 1.0 / 3.0 : (n + 1.0) * (2.0 * n + 1.0) / (6.0 * n * n);
	const double scale = o.vol * std::sqrt(o.ttm / variance);
	// Calls func(weight, forward, loading) for every fixing; `loading` is the exposure of the log spot at that fixing
	// to the standardized geometric average.
	auto for_each = [&](auto func) {
		for (idx_t i = 0; i < count; i++) {
			const double x = continuous ? rule.nodes[i] : double(i + 1) / n;
			const double weight = continuous ? rule.weights[i] : 1.0 / n;
			const double covariance = continuous ? x - 0.5 * x * x : x * (1.0 - 0.5 * x) + 0.5 * x / n;
			func(weight, o.spot * std::exp(carry * o.ttm * x), scale * covariance);
		}
	};
	double forward = 0.0;
	for_each([&](double weight, double fixing, double) { forward += weight * fixing; });
	if (!IsFinite(forward)) {
		return FIN_NAN;
	}
	if (!(scale > 0.0)) {
		return discount * OptionPayoff(o.call, forward, o.strike);
	}
	// Solve E[average | x] = strike for the standardized geometric average x; the left side increases in x.
	auto conditional = [&](double x) {
		double value = 0.0;
		double slope = 0.0;
		for_each([&](double weight, double fixing, double loading) {
			const double term = weight * fixing * std::exp(loading * x - 0.5 * loading * loading);
			value += term;
			slope += loading * term;
		});
		return std::make_pair(value, slope);
	};
	// Past the limit, exercise is certain or impossible and the limit itself prices it.
	constexpr double LIMIT = 1e6;
	double lo = -1.0;
	double hi = 1.0;
	while (lo > -LIMIT && conditional(lo).first > o.strike) {
		lo *= 2.0;
	}
	while (hi < LIMIT && conditional(hi).first < o.strike) {
		hi *= 2.0;
	}
	const bool bounded = lo > -LIMIT && hi < LIMIT;
	double x = bounded ? 0.5 * (lo + hi) : lo > -LIMIT ? hi : lo;
	for (idx_t i = 0; bounded && i < 200; i++) {
		auto value = conditional(x);
		(value.first < o.strike ? lo : hi) = x;
		// Newton on the logarithm, which is close to linear in x.
		double next = x - std::log(value.first / o.strike) * value.first / value.second;
		if (!(next > lo && next < hi)) {
			next = 0.5 * (lo + hi);
		}
		const bool done = std::fabs(next - x) <= 1e-13 * std::max(1.0, std::fabs(x));
		x = next;
		if (done) {
			break;
		}
	}
	const double sign = o.call ? 1.0 : -1.0;
	double value = -sign * o.strike * NormCDF(-sign * x);
	for_each([&](double weight, double fixing, double loading) {
		value += sign * weight * fixing * NormCDF(sign * (loading - x));
	});
	return discount * std::max(value, 0.0);
}

//! Floating-strike lookback (Goldman, Sosin and Gatto 1979): a call pays spot - minimum, a put maximum - spot.
static double FloatingLookbackPrice(const OptionRow &o) {
	const double extreme = o.strike;
	if (!ValidBSMInputs(o) || (o.call ? extreme > o.spot : extreme < o.spot)) {
		return FIN_NAN;
	}
	if (o.ttm == 0.0) {
		return std::fabs(o.spot - extreme);
	}
	const double carry = o.rate - o.dividend_yield;
	const double df_r = std::exp(-o.rate * o.ttm);
	const double df_q = std::exp(-o.dividend_yield * o.ttm);
	const double st = o.vol * std::sqrt(o.ttm);
	if (st < 1e-12) {
		const double terminal = o.spot * std::exp(carry * o.ttm);
		return df_r * (o.call ? terminal - std::min(extreme, terminal) : std::max(extreme, terminal) - terminal);
	}
	const double var = o.vol * o.vol;
	const double sign = o.call ? 1.0 : -1.0;
	const double log_ratio = std::log(o.spot / extreme);
	const double d1 = (log_ratio + (carry + 0.5 * var) * o.ttm) / st;
	const double d2 = d1 - st;
	const double vanilla = sign * (o.spot * df_q * NormCDF(sign * d1) - extreme * df_r * NormCDF(sign * d2));
	if (std::fabs(carry) <= 1e-8 * var) {
		// Limit of the last term at zero carry, where it becomes 0 / 0.
		return std::max(vanilla + o.spot * df_r * st * (NormPDF(d1) - sign * d1 * NormCDF(-sign * d1)), 0.0);
	}
	const double d3 = (log_ratio + (0.5 * var - carry) * o.ttm) / st;
	const double ratio = var / (2.0 * carry);
	const double log_power = -2.0 * (carry - 0.5 * var) * log_ratio / var;
	const double reset =
	    sign * ratio * (extreme * df_r * ScaledNormCDF(log_power, -sign * d3) - o.spot * df_q * NormCDF(-sign * d1));
	return std::max(vanilla + reset, 0.0);
}

//! Fixed-strike lookback: a call pays max(maximum - strike, 0), a put max(strike - minimum, 0).
static double FixedLookbackPrice(const OptionRow &o, double extreme) {
	if (!ValidBSMInputs(o) || !IsFinite(extreme) || !(extreme > 0.0) ||
	    (o.call ? extreme < o.spot : extreme > o.spot)) {
		return FIN_NAN;
	}
	OptionRow floating = o;
	floating.call = !o.call;
	floating.strike = o.call ? std::max(extreme, o.strike) : std::min(extreme, o.strike);
	const double forward = o.spot * std::exp(-o.dividend_yield * o.ttm) - o.strike * std::exp(-o.rate * o.ttm);
	return std::max(FloatingLookbackPrice(floating) + (o.call ? forward : -forward), 0.0);
}

//! European option on forward1 - forward2 with correlated lognormal forwards: Margrabe's formula at strike 0,
//! otherwise Black-Scholes conditional on the second forward, integrated numerically.
static double SpreadOptionPrice(bool call, double forward1, double forward2, double strike, double ttm, double rate,
                                double vol1, double vol2, double correlation) {
	if (!IsFinite(forward1) || !IsFinite(forward2) || !IsFinite(strike) || !IsFinite(ttm) || !IsFinite(rate) ||
	    !IsFinite(vol1) || !IsFinite(vol2) || !(forward1 > 0.0) || !(forward2 > 0.0) || ttm < 0.0 || vol1 < 0.0 ||
	    vol2 < 0.0 || !(std::fabs(correlation) <= 1.0)) {
		return FIN_NAN;
	}
	if (strike < 0.0) {
		// max(F1 - F2 - K, 0) is a put on F2 - F1 struck at -K.
		return SpreadOptionPrice(!call, forward2, forward1, -strike, ttm, rate, vol2, vol1, correlation);
	}
	const double discount = std::exp(-rate * ttm);
	const double root_time = std::sqrt(ttm);
	const double sign = call ? 1.0 : -1.0;
	if (strike == 0.0) {
		const double variance = vol1 * vol1 - 2.0 * correlation * vol1 * vol2 + vol2 * vol2;
		return Black76Price(call, forward1, forward2, ttm, rate, std::sqrt(std::max(variance, 0.0)));
	}
	const double st2 = vol2 * root_time;
	const double common = correlation * vol1 * root_time;
	const double residual = vol1 * root_time * std::sqrt((1.0 - correlation) * (1.0 + correlation));
	if (st2 == 0.0 && common == 0.0) {
		return Black76Price(call, forward1, forward2 + strike, ttm, rate, vol1);
	}
	// The conditional payoff bends over a range of z of about residual / slope; keep the panels finer than that.
	static const GaussLegendreRule<16> rule;
	constexpr double RANGE = 9.0;
	// Each forward weights the normal density by its own exponential, which moves the mass by its loading on z.
	const double low = -RANGE + std::min(common, 0.0);
	const double high = RANGE + std::max(common, st2);
	const double slope = std::fabs(common) + st2;
	const auto panels = idx_t(std::min(std::max(std::ceil(0.5 * (high - low) * slope / std::max(residual, 1e-300)), 12.0), 400.0));
	const double width = (high - low) / double(panels);
	double value = 0.0;
	for (idx_t panel = 0; panel < panels; panel++) {
		for (idx_t i = 0; i < 16; i++) {
			const double z = low + width * (double(panel) + rule.nodes[i]);
			const double first = forward1 * std::exp(common * z - 0.5 * common * common);
			const double level = strike + forward2 * std::exp(st2 * z - 0.5 * st2 * st2);
			double payoff;
			if (residual > 0.0) {
				const double d1 = std::log(first / level) / residual + 0.5 * residual;
				payoff = sign * (first * NormCDF(sign * d1) - level * NormCDF(sign * (d1 - residual)));
			} else {
				payoff = std::max(sign * (first - level), 0.0);
			}
			value += width * rule.weights[i] * NormPDF(z) * payoff;
		}
	}
	return discount * std::max(value, 0.0);
}

//! exp(log_scale) * (N(high) - N(low)) without losing the difference in the upper tail.
static double ScaledNormInterval(double log_scale, double low, double high) {
	return low > 0.0 ? ScaledNormCDF(log_scale, -low) - ScaledNormCDF(log_scale, -high)
	                 : ScaledNormCDF(log_scale, high) - ScaledNormCDF(log_scale, low);
}

//! European double knock-out by the method of images.
static double DoubleKnockOutPrice(const OptionRow &o, double lower, double upper) {
	const double low = o.call ? std::max(lower, o.strike) : lower;
	const double high = o.call ? upper : std::min(upper, o.strike);
	if (!(low < high)) {
		return 0.0;
	}
	const double st = o.vol * std::sqrt(o.ttm);
	if (st < 1e-12) {
		// The deterministic path is monotone, so it stays inside when both ends do.
		const double terminal = o.spot * std::exp((o.rate - o.dividend_yield) * o.ttm);
		return terminal <= lower || terminal >= upper ? 0.0 : std::exp(-o.rate * o.ttm) * OptionPayoff(o.call, terminal, o.strike);
	}
	const double drift = (o.rate - o.dividend_yield - 0.5 * o.vol * o.vol) * o.ttm;
	const double y_low = std::log(low / o.spot);
	const double y_high = std::log(high / o.spot);
	const double log_upper = std::log(upper / o.spot);
	const double width = std::log(upper / lower);
	// Leading eigenvalue bound on the log survival probability. Below it the option is worth nothing; above it few images
	// are needed.
	const double pull = std::fabs(drift) / st;
	const double decay = FIN_PI * st / width;
	if (pull * (width / st - 0.5 * pull) - 0.5 * decay * decay < -45.0) {
		return 0.0;
	}
	// Integral of exp(k y) over the payoff range against the density started from an image at `center`.
	auto integral = [&](double center, double k) {
		const double exponent = (drift / (st * st) + k) * center + k * drift + 0.5 * k * k * st * st;
		const double mean = center + drift + k * st * st;
		return ScaledNormInterval(exponent, (y_low - mean) / st, (y_high - mean) / st);
	};
	double cash = 0.0;
	double asset = 0.0;
	constexpr int64_t MAX_IMAGES = 1000;
	for (int64_t n = 0; n <= MAX_IMAGES; n++) {
		double change = 0.0;
		for (int64_t side = n == 0 ? 1 : -1; side <= 1; side += 2) {
			const double shift = 2.0 * double(side * n) * width;
			const double cash_term = integral(shift, 0.0) - integral(2.0 * log_upper + shift, 0.0);
			const double asset_term = integral(shift, 1.0) - integral(2.0 * log_upper + shift, 1.0);
			cash += cash_term;
			asset += asset_term;
			change = std::max(change, std::fabs(cash_term) + std::fabs(asset_term));
		}
		if (!IsFinite(change)) {
			return FIN_NAN;
		}
		if (n > 1 && change < 1e-16) {
			const double value = std::exp(-o.rate * o.ttm) * (o.spot * asset - o.strike * cash);
			return std::max(o.call ? value : -value, 0.0);
		}
	}
	return FIN_NAN;
}

static double DoubleBarrierPrice(const OptionRow &o, bool knock_in, double lower, double upper) {
	if (!ValidBSMInputs(o) || !IsFinite(lower) || !IsFinite(upper) || !(lower > 0.0) || !(upper > lower)) {
		return FIN_NAN;
	}
	const bool touched = o.spot <= lower || o.spot >= upper;
	const double out = touched ? 0.0 : DoubleKnockOutPrice(o, lower, upper);
	return knock_in ? std::max(BSMPrice(o) - out, 0.0) : out;
}

struct HestonParameters {
	double initial_variance;
	double mean_reversion;
	double long_variance;
	double vol_of_variance;
	double correlation;
};

//! European option under Heston (1993): Lewis' single integral minus the same integral for a Black-Scholes option with
//! the expected variance, whose price is added back in closed form.
static double HestonPrice(const OptionRow &o, const HestonParameters &h) {
	OptionRow control = o;
	control.vol = 0.0;
	if (!ValidBSMInputs(control) || !IsFinite(h.initial_variance) || !IsFinite(h.mean_reversion) ||
	    !IsFinite(h.long_variance) || !IsFinite(h.vol_of_variance) || h.initial_variance < 0.0 ||
	    h.mean_reversion < 0.0 || h.long_variance < 0.0 || h.vol_of_variance < 0.0 ||
	    !(std::fabs(h.correlation) <= 1.0)) {
		return FIN_NAN;
	}
	if (o.ttm == 0.0) {
		return OptionPayoff(o.call, o.spot, o.strike);
	}
	const double kt = h.mean_reversion * o.ttm;
	const double decay = kt > 1e-8 ? -std::expm1(-kt) / kt : 1.0 - 0.5 * kt;
	const double total_variance = (h.long_variance + (h.initial_variance - h.long_variance) * decay) * o.ttm;
	control.vol = std::sqrt(total_variance / o.ttm);
	const double control_price = BSMPrice(control);
	const double sigma = h.vol_of_variance;
	if (sigma < 1e-6 || total_variance == 0.0) {
		return control_price;
	}
	using complex = std::complex<double>;
	const double sigma2 = sigma * sigma;
	// ln E[exp(i z X)] for X = ln(S_T / F), in the form that keeps the complex logarithm continuous.
	auto log_characteristic = [&](complex z) {
		const complex iz(-z.imag(), z.real());
		const complex beta = h.mean_reversion - h.correlation * sigma * iz;
		const complex quadratic = iz + z * z;
		const complex d = std::sqrt(beta * beta + sigma2 * quadratic);
		// (beta - d) / sigma^2 without subtracting nearly equal values when sigma is small.
		const complex root = -quadratic / (beta + d);
		const complex g = sigma2 * root / (beta + d);
		const complex e = std::exp(-d * o.ttm);
		const complex b = root * (1.0 - e) / (1.0 - g * e);
		// ln((1 - g e) / (1 - g)) as ln(1 + growth).
		const complex growth = sigma2 * root * (1.0 - e) / (2.0 * d);
		const complex log_growth(0.5 * std::log1p(2.0 * growth.real() + std::norm(growth)),
		                         std::atan2(growth.imag(), 1.0 + growth.real()));
		const complex a = h.mean_reversion * h.long_variance * (root * o.ttm - 2.0 * log_growth / sigma2);
		return a + b * h.initial_variance;
	};
	const double log_moneyness = std::log(o.spot / o.strike) + (o.rate - o.dividend_yield) * o.ttm;
	auto integrand = [&](double u) {
		const complex z(u, -0.5);
		const double weight = u * u + 0.25;
		const complex difference = std::exp(complex(0.0, u * log_moneyness)) *
		                           (std::exp(-0.5 * total_variance * weight) - std::exp(log_characteristic(z)));
		return difference.real() / weight;
	};
	static const GaussLegendreRule<16> rule;
	// Panels grow with u but never span more than about one oscillation of exp(i u log_moneyness).
	const double max_width = 6.0 / std::max(std::fabs(log_moneyness), 1e-3);
	double width = std::min(1.0 / std::sqrt(total_variance + 1e-4), max_width);
	double start = 0.0;
	double sum = 0.0;
	idx_t quiet = 0;
	for (idx_t panel = 0; panel < 2000 && quiet < 2; panel++) {
		double part = 0.0;
		double size = 0.0;
		for (idx_t i = 0; i < 16; i++) {
			const double value = width * rule.weights[i] * integrand(start + width * rule.nodes[i]);
			part += value;
			size += std::fabs(value);
		}
		if (!IsFinite(part)) {
			return FIN_NAN;
		}
		sum += part;
		quiet = size < 1e-13 ? quiet + 1 : 0;
		start += width;
		width = std::min(1.4 * width, max_width);
	}
	const double spot_pv = o.spot * std::exp(-o.dividend_yield * o.ttm);
	const double strike_pv = o.strike * std::exp(-o.rate * o.ttm);
	const double price = control_price + std::sqrt(spot_pv * strike_pv) * sum / FIN_PI;
	const double intrinsic = std::max(o.call ? spot_pv - strike_pv : strike_pv - spot_pv, 0.0);
	return IsFinite(price) ? std::max(price, intrinsic) : FIN_NAN;
}

static int64_t ReadObservations(const PreparedInputs &input, idx_t column, idx_t row) {
	constexpr int64_t MAX_OBSERVATIONS = 100000;
	const int64_t observations = column < input.formats.size() ? input.GetInteger(column, row) : 0;
	if (observations < 0 || observations > MAX_OBSERVATIONS) {
		throw InvalidInputException("observations must be between 0 and %lld, got %lld", (long long)MAX_OBSERVATIONS,
		                            (long long)observations);
	}
	return observations;
}

static void AsianPriceFunction(DataChunk &args, ExpressionState &state, Vector &result) {
	ExecuteOption(args, state, result, [](const OptionRow &o, const PreparedInputs &input, idx_t row, idx_t extra) {
		return AsianPrice(o, ReadObservations(input, extra, row));
	});
}

//! (kind, spot, extreme, ttm, rate, vol[, dividend_yield])
static void LookbackFloatingPriceFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ConfigArg<bool> kind(args, 0, ParseCallKind, true);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		return FloatingLookbackPrice({kind.Get(input, row), input.GetDouble(1, row), input.GetDouble(2, row),
		                              input.GetDouble(3, row), input.GetDouble(4, row), input.GetDouble(5, row),
		                              OptionalDouble(input, 6, row, 0.0)});
	});
}

//! (kind, spot, strike, extreme, ttm, rate, vol[, dividend_yield])
static void LookbackFixedPriceFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ConfigArg<bool> kind(args, 0, ParseCallKind, true);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		return FixedLookbackPrice({kind.Get(input, row), input.GetDouble(1, row), input.GetDouble(2, row),
		                           input.GetDouble(4, row), input.GetDouble(5, row), input.GetDouble(6, row),
		                           OptionalDouble(input, 7, row, 0.0)},
		                          input.GetDouble(3, row));
	});
}

static void SpreadOptionPriceFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ConfigArg<bool> kind(args, 0, ParseCallKind, true);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		return SpreadOptionPrice(kind.Get(input, row), input.GetDouble(1, row), input.GetDouble(2, row),
		                         input.GetDouble(3, row), input.GetDouble(4, row), input.GetDouble(5, row),
		                         input.GetDouble(6, row), input.GetDouble(7, row), input.GetDouble(8, row));
	});
}

static bool ParseDoubleBarrierKnockIn(const string &kind) {
	auto normalized = NormalizeCompact(kind);
	if (normalized == "knockin" || normalized == "in") {
		return true;
	}
	if (normalized == "knockout" || normalized == "out") {
		return false;
	}
	throw InvalidInputException("unknown double barrier kind '%s'; expected knock-in or knock-out", kind);
}

//! (kind, barrier_type, spot, strike, lower, upper, ttm, rate, vol[, dividend_yield])
static void DoubleBarrierPriceFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ConfigArg<bool> kind(args, 0, ParseCallKind, true);
	ConfigArg<bool> knock_in(args, 1, ParseDoubleBarrierKnockIn, false);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		return DoubleBarrierPrice({kind.Get(input, row), input.GetDouble(2, row), input.GetDouble(3, row),
		                           input.GetDouble(6, row), input.GetDouble(7, row), input.GetDouble(8, row),
		                           OptionalDouble(input, 9, row, 0.0)},
		                          knock_in.Get(input, row), input.GetDouble(4, row), input.GetDouble(5, row));
	});
}

//! (kind, spot, strike, ttm, rate, v0, kappa, theta, sigma, rho[, dividend_yield])
static void HestonPriceFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ConfigArg<bool> kind(args, 0, ParseCallKind, true);
	ExecuteDouble(args, result, [&](const PreparedInputs &input, idx_t row) {
		return HestonPrice({kind.Get(input, row), input.GetDouble(1, row), input.GetDouble(2, row),
		                    input.GetDouble(3, row), input.GetDouble(4, row), 0.0, OptionalDouble(input, 10, row, 0.0)},
		                   {input.GetDouble(5, row), input.GetDouble(6, row), input.GetDouble(7, row),
		                    input.GetDouble(8, row), input.GetDouble(9, row)});
	});
}

//! Broadie, Glasserman and Kou (1997): the continuous barrier that prices one observed every `interval` years.
static void BarrierDiscreteLevelFunction(DataChunk &args, ExpressionState &, Vector &result) {
	ExecuteDouble(args, result, [](const PreparedInputs &input, idx_t row) {
		constexpr double SHIFT = 0.5825971579390107; // -zeta(1/2) / sqrt(2 pi)
		const double spot = input.GetDouble(0, row);
		const double barrier = input.GetDouble(1, row);
		const double vol = input.GetDouble(2, row);
		const double interval = input.GetDouble(3, row);
		if (!(spot > 0.0) || !(barrier > 0.0) || !IsFinite(spot) || !(vol >= 0.0) || !(interval >= 0.0)) {
			return FIN_NAN;
		}
		const double direction = barrier >= spot ? 1.0 : -1.0;
		return barrier * std::exp(direction * SHIFT * vol * std::sqrt(interval));
	});
}
