// Matrix helpers used by the portfolio table functions. Problem sizes are the number of assets (typically < 1000).

using FinanceMatrix = vector<vector<double>>;

// Optimizer settings in the order of ReadPortfolioQPConfig, with the field names of fin_optimizer_spec.
struct PortfolioSetting {
	const char *name;
	LogicalTypeId type;
};

static constexpr PortfolioSetting PORTFOLIO_SETTINGS[] = {
    {"objective", LogicalTypeId::VARCHAR},     {"risk_free", LogicalTypeId::DOUBLE},
    {"long_only", LogicalTypeId::BOOLEAN},     {"min_weight", LogicalTypeId::DOUBLE},
    {"max_weight", LogicalTypeId::DOUBLE},     {"target_return", LogicalTypeId::DOUBLE},
    {"target_vol", LogicalTypeId::DOUBLE},     {"risk_aversion", LogicalTypeId::DOUBLE}};
static constexpr idx_t PORTFOLIO_SETTING_COUNT = sizeof(PORTFOLIO_SETTINGS) / sizeof(PORTFOLIO_SETTINGS[0]);

// Reads the settings after the `first` leading arguments, listed one by one or packed in a spec struct.
// Settings that were not given are NULL.
static vector<Value> ReadPortfolioSettings(const TableFunctionBindInput &input, idx_t first,
                                           const string &function_name) {
	vector<Value> settings(PORTFOLIO_SETTING_COUNT);
	auto set = [&](idx_t index, const Value &value) {
		auto &setting = PORTFOLIO_SETTINGS[index];
		string error;
		auto converted = value.DefaultTryCastAs(FinanceLogicalType(setting.type), &error);
		if (!converted) {
			throw InvalidInputException("%s: invalid %s: %s", function_name, setting.name, error);
		}
		settings[index] = *converted;
	};
	auto &inputs = input.inputs;
	if (inputs.size() <= first || inputs[first].type().id() != LogicalTypeId::STRUCT) {
		for (idx_t i = first; i < inputs.size(); i++) {
			set(i - first, inputs[i]);
		}
		return settings;
	}
	auto &spec = inputs[first];
	if (spec.IsNull()) {
		throw BinderException("%s: spec cannot be NULL", function_name);
	}
	auto &fields = StructType::GetChildTypes(spec.type());
	auto &values = StructValue::GetChildren(spec);
	for (idx_t i = 0; i < fields.size(); i++) {
		auto &name = fields[i].first.GetIdentifierName();
		idx_t index = 0;
		while (index < PORTFOLIO_SETTING_COUNT && !StringUtil::CIEquals(name, PORTFOLIO_SETTINGS[index].name)) {
			index++;
		}
		if (index == PORTFOLIO_SETTING_COUNT) {
			throw InvalidInputException("%s: unknown spec field '%s' (expected objective, risk_free, long_only, "
			                            "min_weight, max_weight, target_return, target_vol, or risk_aversion)",
			                            function_name, name);
		}
		set(index, values[i]);
	}
	return settings;
}

static void ValidateSymmetric(const FinanceMatrix &cov, const string &function_name) {
	for (idx_t i = 0; i < cov.size(); i++) {
		for (idx_t j = 0; j < i; j++) {
			auto tolerance = 1e-12 * std::max({1.0, std::fabs(cov[i][j]), std::fabs(cov[j][i])});
			if (std::fabs(cov[i][j] - cov[j][i]) > tolerance) {
				throw InvalidInputException("%s: covariance matrix must be symmetric", function_name);
			}
		}
	}
}

// Hierarchical risk parity (Lopez de Prado 2016, "Building Diversified Portfolios
// that Outperform Out-of-Sample"), following PyPortfolioOpt's HRPOpt: correlation
// distance sqrt((1 - rho) / 2) as the condensed distance, agglomerative
// clustering (Lance-Williams updates as in scipy.cluster.hierarchy.linkage),
// leaf order from the dendrogram, then recursive bisection with
// inverse-variance cluster variances.
static vector<double> HierarchicalRiskParityWeights(const FinanceMatrix &cov, const string &linkage,
                                                    const string &function_name) {
	auto n = cov.size();
	if (n == 1) {
		return {1.0};
	}
	for (idx_t i = 0; i < n; i++) {
		if (!(cov[i][i] > 0.0)) {
			throw InvalidInputException("%s: covariance diagonal must be positive", function_name);
		}
	}
	// Cluster distances, indexed by cluster id (leaves 0..n-1, merges n..2n-2).
	auto total = 2 * n - 1;
	FinanceMatrix dist(total, vector<double>(total, 0.0));
	for (idx_t i = 0; i < n; i++) {
		for (idx_t j = 0; j < n; j++) {
			auto rho = cov[i][j] / std::sqrt(cov[i][i] * cov[j][j]);
			dist[i][j] = i == j ? 0.0 : std::sqrt(std::min(1.0, std::max(0.0, (1.0 - rho) / 2.0)));
		}
	}
	vector<idx_t> size(total, 1);
	vector<bool> active(total, false);
	for (idx_t i = 0; i < n; i++) {
		active[i] = true;
	}
	vector<std::pair<idx_t, idx_t>> children(total);
	for (idx_t step = 0; step < n - 1; step++) {
		idx_t best_i = 0, best_j = 0;
		double best = std::numeric_limits<double>::infinity();
		for (idx_t i = 0; i < n + step; i++) {
			if (!active[i]) {
				continue;
			}
			for (idx_t j = i + 1; j < n + step; j++) {
				if (active[j] && dist[i][j] < best) {
					best = dist[i][j];
					best_i = i;
					best_j = j;
				}
			}
		}
		auto merged = n + step;
		children[merged] = {best_i, best_j};
		active[best_i] = false;
		active[best_j] = false;
		size[merged] = size[best_i] + size[best_j];
		for (idx_t k = 0; k < merged; k++) {
			if (!active[k]) {
				continue;
			}
			auto di = dist[best_i][k];
			auto dj = dist[best_j][k];
			double d;
			if (linkage == "single") {
				d = std::min(di, dj);
			} else if (linkage == "complete") {
				d = std::max(di, dj);
			} else if (linkage == "average") {
				d = (double(size[best_i]) * di + double(size[best_j]) * dj) / double(size[merged]);
			} else {
				// Ward (Lance-Williams form used by scipy for non-Euclidean input).
				auto t = double(size[best_i] + size[best_j] + size[k]);
				d = std::sqrt(std::max(0.0, (double(size[best_i] + size[k]) * di * di +
				                             double(size[best_j] + size[k]) * dj * dj - double(size[k]) * best * best) /
				                                t));
			}
			dist[merged][k] = d;
			dist[k][merged] = d;
		}
		active[merged] = true;
	}
	// Leaf order: pre-order traversal, lower cluster id first.
	vector<idx_t> order;
	vector<idx_t> stack = {total - 1};
	while (!stack.empty()) {
		auto node = stack.back();
		stack.pop_back();
		if (node < n) {
			order.push_back(node);
			continue;
		}
		stack.push_back(children[node].second);
		stack.push_back(children[node].first);
	}
	auto cluster_variance = [&](const vector<idx_t> &items) {
		double inverse_sum = 0.0;
		for (auto i : items) {
			inverse_sum += 1.0 / cov[i][i];
		}
		double variance = 0.0;
		for (auto i : items) {
			for (auto j : items) {
				variance += (1.0 / cov[i][i] / inverse_sum) * cov[i][j] * (1.0 / cov[j][j] / inverse_sum);
			}
		}
		return variance;
	};
	vector<double> weights(n, 1.0);
	vector<vector<idx_t>> clusters = {order};
	while (!clusters.empty()) {
		vector<vector<idx_t>> next;
		for (auto &cluster : clusters) {
			if (cluster.size() <= 1) {
				continue;
			}
			auto half = cluster.size() / 2;
			vector<idx_t> left(cluster.begin(), cluster.begin() + half);
			vector<idx_t> right(cluster.begin() + half, cluster.end());
			auto left_variance = cluster_variance(left);
			auto right_variance = cluster_variance(right);
			auto alpha = 1.0 - left_variance / (left_variance + right_variance);
			for (auto i : left) {
				weights[i] *= alpha;
			}
			for (auto i : right) {
				weights[i] *= 1.0 - alpha;
			}
			next.push_back(std::move(left));
			next.push_back(std::move(right));
		}
		clusters = std::move(next);
	}
	return weights;
}
