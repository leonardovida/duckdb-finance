//===--------------------------------------------------------------------===//
// Order flow and spread estimators
//===--------------------------------------------------------------------===//
// Order-dependent aggregates on the technical indicator driver (technical.inc).

// Order flow imbalance (Cont, Kukanov and Stoikov 2014) from best quotes: the
// sum over quote updates of the change in bid depth minus the change in ask
// depth, counting a whole queue when its price moves. The first quote adds 0.
struct TechOrderFlowImbalanceOp {
	static constexpr const char *NAME = "fin_order_flow_imbalance";
	static constexpr idx_t INPUTS = 4;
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
		bool seen;
		bool invalid;
		double previous[4];
		double imbalance;
		void Init(const double *, idx_t &) {
		}
		void Reset() {
			seen = invalid = false;
			imbalance = 0.0;
		}
		void Push(double *, const double *in) {
			auto bid = in[0], bid_size = in[1], ask = in[2], ask_size = in[3];
			if (bid_size < 0.0 || ask_size < 0.0) {
				invalid = true;
				return;
			}
			if (seen) {
				auto bid_flow = (bid >= previous[0] ? bid_size : 0.0) - (bid <= previous[0] ? previous[1] : 0.0);
				auto ask_flow = (ask <= previous[2] ? ask_size : 0.0) - (ask >= previous[2] ? previous[3] : 0.0);
				imbalance += bid_flow - ask_flow;
			}
			seen = true;
			std::copy(in, in + 4, previous);
		}
		bool Value(const double *, double *out) const {
			out[0] = imbalance;
			return !invalid;
		}
	};
};

// Tick rule: the sign of the last price change that was not zero; 0 before one.
struct TechTickSignOp {
	static constexpr const char *NAME = "fin_tick_sign";
	static constexpr idx_t INPUTS = 1;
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
		bool seen;
		double previous;
		double sign;
		void Init(const double *, idx_t &) {
		}
		void Reset() {
			seen = false;
			sign = 0.0;
		}
		void Push(double *, const double *in) {
			if (seen && in[0] != previous) {
				sign = in[0] > previous ? 1.0 : -1.0;
			}
			seen = true;
			previous = in[0];
		}
		bool Value(const double *, double *out) const {
			out[0] = sign;
			return true;
		}
	};
};

// Corwin and Schultz (2012) high-low spread: the mean over consecutive bar pairs
// of S = 2 (e^a - 1) / (1 + e^a), with negative pair estimates set to 0. A bar
// that gaps away from the previous close is shifted back to it first.
struct TechCorwinSchultzOp {
	static constexpr const char *NAME = "fin_corwin_schultz_spread";
	static constexpr idx_t INPUTS = 3;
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
		bool seen;
		bool invalid;
		double previous[3];
		double sum;
		idx_t pairs;
		void Init(const double *, idx_t &) {
		}
		void Reset() {
			seen = invalid = false;
			sum = 0.0;
			pairs = 0;
		}
		static double SquaredRange(double high, double low) {
			auto range = std::log(high / low);
			return range * range;
		}
		void Push(double *, const double *in) {
			auto high = in[0], low = in[1], close = in[2];
			if (!(low > 0.0) || !(close > 0.0) || high < low) {
				invalid = true;
				return;
			}
			if (seen) {
				auto gap = low > previous[2] ? low - previous[2] : (high < previous[2] ? high - previous[2] : 0.0);
				high -= gap;
				low -= gap;
				auto beta = SquaredRange(previous[0], previous[1]) + SquaredRange(high, low);
				auto gamma = SquaredRange(std::max(previous[0], high), std::min(previous[1], low));
				const double k = 3.0 - 2.0 * std::sqrt(2.0);
				auto alpha = (std::sqrt(2.0 * beta) - std::sqrt(beta)) / k - std::sqrt(gamma / k);
				// 2 (e^a - 1) / (1 + e^a) = 2 tanh(a / 2)
				sum += std::max(0.0, 2.0 * std::tanh(alpha / 2.0));
				pairs++;
			}
			seen = true;
			std::copy(in, in + 3, previous);
		}
		bool Value(const double *, double *out) const {
			out[0] = sum / static_cast<double>(pairs);
			return !invalid && pairs > 0;
		}
	};
};

static void RegisterOrderFlowIndicators(ExtensionLoader &loader) {
	RegisterTechnicalIndicator<TechOrderFlowImbalanceOp>(loader);
	RegisterTechnicalIndicator<TechTickSignOp>(loader);
	RegisterTechnicalIndicator<TechCorwinSchultzOp>(loader);
}
