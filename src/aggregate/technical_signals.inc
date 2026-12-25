//===--------------------------------------------------------------------===//
// Trend, channel and signal indicators beyond TA-Lib
//===--------------------------------------------------------------------===//
// These kernels use the technical indicator driver (technical.inc) and the
// TA-Lib building blocks, so ATR and EMA seeding match fin_atr and fin_ema.

// Supertrend: bands (H + L) / 2 +/- multiplier * ATR(period) that only tighten
// while the previous close stays inside them. The direction starts at -1 and
// flips when the close crosses the active band.
struct TechSupertrendOp {
	static constexpr const char *NAME = "fin_supertrend";
	static constexpr idx_t INPUTS = 3;
	static constexpr idx_t PARAM_COUNT = 2;
	static constexpr idx_t FIELD_COUNT = 4;
	static const char *const *Fields() {
		static const char *const fields[] = {"supertrend", "direction", "lower", "upper"};
		return fields;
	}
	static const TechParamSpec *Params() {
		static const TechParamSpec specs[] = {TECH_PERIOD_PARAM("period", 10),
		                                      {"multiplier", 3.0, TechParamKind::REAL, 0.0, 1e300, true}};
		return specs;
	}
	static void Validate(const char *, const double *) {
	}
	static idx_t Memory(const double *) {
		return 0;
	}
	struct Kernel {
		TechAtrOp<false>::Kernel atr;
		double multiplier;
		bool ready;
		double direction;
		double lower;
		double upper;
		void Init(const double *p, idx_t &cursor) {
			atr.Init(p, cursor);
			multiplier = p[1];
		}
		void Reset() {
			atr.Reset();
			ready = false;
			direction = -1.0;
			lower = upper = 0.0;
		}
		void Push(double *buffer, const double *in) {
			auto previous_close = atr.previous_close;
			atr.Push(buffer, in);
			double range;
			if (!atr.Value(buffer, &range)) {
				return;
			}
			auto middle = (in[0] + in[1]) / 2.0;
			auto basic_lower = middle - multiplier * range;
			auto basic_upper = middle + multiplier * range;
			if (!ready) {
				ready = true;
				lower = basic_lower;
				upper = basic_upper;
				return;
			}
			if (basic_lower > lower || previous_close < lower) {
				lower = basic_lower;
			}
			if (basic_upper < upper || previous_close > upper) {
				upper = basic_upper;
			}
			if (direction < 0.0) {
				direction = in[2] > upper ? 1.0 : -1.0;
			} else {
				direction = in[2] < lower ? -1.0 : 1.0;
			}
		}
		bool Value(const double *, double *out) const {
			out[0] = direction > 0.0 ? lower : upper;
			out[1] = direction;
			out[2] = lower;
			out[3] = upper;
			return ready;
		}
	};
};

// Ichimoku lines at the current row: each line is the midpoint of the highest
// high and lowest low of its period. The spans are not displaced.
struct TechIchimokuOp {
	static constexpr const char *NAME = "fin_ichimoku";
	static constexpr idx_t INPUTS = 2;
	static constexpr idx_t PARAM_COUNT = 3;
	static constexpr idx_t FIELD_COUNT = 4;
	static const char *const *Fields() {
		static const char *const fields[] = {"tenkan", "kijun", "senkou_a", "senkou_b"};
		return fields;
	}
	static const TechParamSpec *Params() {
		static const TechParamSpec specs[] = {TECH_PERIOD_PARAM("tenkan_period", 9), TECH_PERIOD_PARAM("kijun_period", 26),
		                                      TECH_PERIOD_PARAM("senkou_period", 52)};
		return specs;
	}
	static void Validate(const char *, const double *) {
	}
	static idx_t Memory(const double *p) {
		return TechPeriod(std::max(p[0], std::max(p[1], p[2])));
	}
	struct Kernel {
		TechRange range;
		idx_t periods[3];
		void Init(const double *p, idx_t &cursor) {
			for (idx_t i = 0; i < 3; i++) {
				periods[i] = TechPeriod(p[i]);
			}
			range.Init(cursor, Memory(p));
		}
		void Reset() {
			range.Reset();
		}
		void Push(double *buffer, const double *in) {
			range.Push(buffer, in[0], in[1]);
		}
		double Midpoint(const double *buffer, idx_t period) const {
			auto skip = range.high.size - period;
			auto highest = TechExtreme(range.high.Values(buffer) + skip, period,
			                           [](double candidate, double current) { return candidate > current; });
			auto lowest = TechExtreme(range.low.Values(buffer) + skip, period,
			                          [](double candidate, double current) { return candidate < current; });
			return (highest + lowest) / 2.0;
		}
		bool Value(const double *buffer, double *out) const {
			if (!range.Full()) {
				return false;
			}
			out[0] = Midpoint(buffer, periods[0]);
			out[1] = Midpoint(buffer, periods[1]);
			out[2] = (out[0] + out[1]) / 2.0;
			out[3] = Midpoint(buffer, periods[2]);
			return true;
		}
	};
};

// Chaikin money flow: sum of money-flow volume / sum of volume over `period` rows.
struct TechCmfOp {
	static constexpr const char *NAME = "fin_cmf";
	static constexpr idx_t INPUTS = 4;
	static constexpr idx_t PARAM_COUNT = 1;
	TECH_NO_FIELDS
	static const TechParamSpec *Params() {
		static const TechParamSpec specs[] = {TECH_PERIOD_PARAM("period", 20)};
		return specs;
	}
	static void Validate(const char *, const double *) {
	}
	static idx_t Memory(const double *p) {
		return TechPeriod(p[0]);
	}
	struct Kernel {
		TechRing flow;
		TechRing volume;
		void Init(const double *p, idx_t &cursor) {
			flow.Init(cursor, TechPeriod(p[0]));
			volume.Init(cursor, TechPeriod(p[0]));
		}
		void Reset() {
			flow.Clear();
			volume.Clear();
		}
		void Push(double *buffer, const double *in) {
			flow.Push(buffer, TechMoneyFlowVolume(in[0], in[1], in[2], in[3]));
			volume.Push(buffer, in[3]);
		}
		bool Value(const double *buffer, double *out) const {
			if (!volume.Full()) {
				return false;
			}
			auto total = volume.Sum(buffer);
			out[0] = flow.Sum(buffer) / total;
			return total > 0.0;
		}
	};
};

// Vortex indicator: VI+ = sum |H - L[-1]| / sum TR, VI- = sum |L - H[-1]| / sum
// TR over the last `period` bar changes.
struct TechVortexOp {
	static constexpr const char *NAME = "fin_vortex";
	static constexpr idx_t INPUTS = 3;
	static constexpr idx_t PARAM_COUNT = 1;
	static constexpr idx_t FIELD_COUNT = 2;
	static const char *const *Fields() {
		static const char *const fields[] = {"plus", "minus"};
		return fields;
	}
	static const TechParamSpec *Params() {
		static const TechParamSpec specs[] = {TECH_PERIOD_PARAM("period", 14)};
		return specs;
	}
	static void Validate(const char *, const double *) {
	}
	static idx_t Memory(const double *p) {
		return TechPeriod(p[0]) + 1;
	}
	struct Kernel {
		TechRing plus;
		TechRing minus;
		TechRing range;
		bool has_previous;
		double previous[3];
		void Init(const double *p, idx_t &cursor) {
			plus.Init(cursor, TechPeriod(p[0]));
			minus.Init(cursor, TechPeriod(p[0]));
			range.Init(cursor, TechPeriod(p[0]));
		}
		void Reset() {
			plus.Clear();
			minus.Clear();
			range.Clear();
			has_previous = false;
		}
		void Push(double *buffer, const double *in) {
			if (has_previous) {
				plus.Push(buffer, std::abs(in[0] - previous[1]));
				minus.Push(buffer, std::abs(in[1] - previous[0]));
				range.Push(buffer, TechTrueRange(in[0], in[1], previous[2]));
			}
			has_previous = true;
			std::copy(in, in + 3, previous);
		}
		bool Value(const double *buffer, double *out) const {
			if (!range.Full()) {
				return false;
			}
			auto total = range.Sum(buffer);
			out[0] = plus.Sum(buffer) / total;
			out[1] = minus.Sum(buffer) / total;
			return total > 0.0;
		}
	};
};

// Choppiness index: 100 * log10(sum TR / (highest high - lowest low)) /
// log10(period) over the last `period` bars, each true range using its previous close.
struct TechChoppinessOp {
	static constexpr const char *NAME = "fin_choppiness";
	TECH_HLC_PERIOD_OP(2.0, 14)
	static idx_t Memory(const double *p) {
		return TechPeriod(p[0]) + 1;
	}
	struct Kernel {
		TechRange bars;
		TechRing range;
		bool has_close;
		double previous_close;
		void Init(const double *p, idx_t &cursor) {
			bars.Init(cursor, TechPeriod(p[0]));
			range.Init(cursor, TechPeriod(p[0]));
		}
		void Reset() {
			bars.Reset();
			range.Clear();
			has_close = false;
		}
		void Push(double *buffer, const double *in) {
			bars.Push(buffer, in[0], in[1]);
			if (has_close) {
				range.Push(buffer, TechTrueRange(in[0], in[1], previous_close));
			}
			has_close = true;
			previous_close = in[2];
		}
		bool Value(const double *buffer, double *out) const {
			if (!range.Full()) {
				return false;
			}
			auto span = bars.high.Max(buffer) - bars.low.Min(buffer);
			out[0] = 100.0 * std::log10(range.Sum(buffer) / span) / std::log10(static_cast<double>(range.capacity));
			return span > 0.0;
		}
	};
};

// True strength index: 100 * EMA(EMA(change, slow), fast) / EMA(EMA(|change|,
// slow), fast) and its signal EMA, every EMA seeded as fin_ema. 0 without moves.
struct TechTsiOp {
	static constexpr const char *NAME = "fin_tsi";
	static constexpr idx_t INPUTS = 1;
	static constexpr idx_t PARAM_COUNT = 3;
	static constexpr idx_t FIELD_COUNT = 2;
	static const char *const *Fields() {
		static const char *const fields[] = {"tsi", "signal"};
		return fields;
	}
	static const TechParamSpec *Params() {
		static const TechParamSpec specs[] = {TECH_PERIOD_PARAM("slow_period", 25), TECH_PERIOD_PARAM("fast_period", 13),
		                                      TECH_PERIOD_PARAM("signal_period", 13)};
		return specs;
	}
	static void Validate(const char *, const double *) {
	}
	static idx_t Memory(const double *) {
		return 0;
	}
	struct Kernel {
		TechEmaStage change_slow;
		TechEmaStage change_fast;
		TechEmaStage size_slow;
		TechEmaStage size_fast;
		TechEmaStage signal;
		bool has_previous;
		double previous;
		double tsi;
		void Init(const double *p, idx_t &) {
			change_slow.Init(TechPeriod(p[0]));
			size_slow.Init(TechPeriod(p[0]));
			change_fast.Init(TechPeriod(p[1]));
			size_fast.Init(TechPeriod(p[1]));
			signal.Init(TechPeriod(p[2]));
		}
		void Reset() {
			change_slow.Reset();
			change_fast.Reset();
			size_slow.Reset();
			size_fast.Reset();
			signal.Reset();
			has_previous = false;
			previous = tsi = 0.0;
		}
		void Push(double *, const double *in) {
			auto change = in[0] - previous;
			previous = in[0];
			if (!has_previous) {
				has_previous = true;
				return;
			}
			// Both averages see the same number of rows, so they become ready together.
			double numerator, denominator, ignored;
			change_slow.Push(change, numerator);
			if (!size_slow.Push(std::abs(change), denominator)) {
				return;
			}
			change_fast.Push(numerator, numerator);
			if (!size_fast.Push(denominator, denominator)) {
				return;
			}
			tsi = denominator != 0.0 ? 100.0 * (numerator / denominator) : 0.0;
			signal.Push(tsi, ignored);
		}
		bool Value(const double *, double *out) const {
			out[0] = tsi;
			out[1] = signal.value;
			return signal.Ready();
		}
	};
};

// Heikin-Ashi bar: close = (O + H + L + C) / 4, open = midpoint of the previous
// Heikin-Ashi body (first bar: (O + C) / 2), high and low include the body.
struct TechHeikinAshiOp {
	static constexpr const char *NAME = "fin_heikin_ashi";
	static constexpr idx_t INPUTS = 4;
	static constexpr idx_t PARAM_COUNT = 0;
	static constexpr idx_t FIELD_COUNT = 4;
	static const char *const *Fields() {
		static const char *const fields[] = {"open", "high", "low", "close"};
		return fields;
	}
	static const TechParamSpec *Params() {
		return nullptr;
	}
	static void Validate(const char *, const double *) {
	}
	static idx_t Memory(const double *) {
		return 0;
	}
	struct Kernel {
		bool seen;
		double bar[4];
		void Init(const double *, idx_t &) {
		}
		void Reset() {
			seen = false;
		}
		void Push(double *, const double *in) {
			auto open = seen ? (bar[0] + bar[3]) / 2.0 : (in[0] + in[3]) / 2.0;
			auto close = (in[0] + in[1] + in[2] + in[3]) / 4.0;
			bar[0] = open;
			bar[1] = std::max(in[1], std::max(open, close));
			bar[2] = std::min(in[2], std::min(open, close));
			bar[3] = close;
			seen = true;
		}
		bool Value(const double *, double *out) const {
			if (seen) {
				std::copy(bar, bar + 4, out);
			}
			return seen;
		}
	};
};

// Crossing of two series: +1 on the row where `a` moves above `b`, -1 where it
// moves below, 0 otherwise. Rows where they touch keep the previous side, so a
// touch without a change of side is no crossing.
struct TechCrossOp {
	static constexpr const char *NAME = "fin_cross";
	static constexpr idx_t INPUTS = 2;
	static constexpr idx_t PARAM_COUNT = 0;
	TECH_NO_FIELDS
	static const TechParamSpec *Params() {
		return nullptr;
	}
	static void Validate(const char *, const double *) {
	}
	static idx_t Memory(const double *) {
		return 0;
	}
	struct Kernel {
		double side;
		double crossed;
		void Init(const double *, idx_t &) {
		}
		void Reset() {
			side = crossed = 0.0;
		}
		void Push(double *, const double *in) {
			auto current = in[0] > in[1] ? 1.0 : (in[0] < in[1] ? -1.0 : side);
			crossed = side != 0.0 && current != side ? current : 0.0;
			side = current;
		}
		bool Value(const double *, double *out) const {
			out[0] = crossed;
			return true;
		}
	};
};

static void RegisterTechnicalSignals(ExtensionLoader &loader) {
	RegisterTechnicalIndicator<TechSupertrendOp>(loader);
	RegisterTechnicalIndicator<TechIchimokuOp>(loader);
	RegisterTechnicalIndicator<TechCmfOp>(loader);
	RegisterTechnicalIndicator<TechVortexOp>(loader);
	RegisterTechnicalIndicator<TechChoppinessOp>(loader);
	RegisterTechnicalIndicator<TechTsiOp>(loader);
	RegisterTechnicalIndicator<TechHeikinAshiOp>(loader);
	RegisterTechnicalIndicator<TechCrossOp>(loader);
}
