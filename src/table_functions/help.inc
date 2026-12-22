// fin_help: search the documentation compiled into the extension. scripts/lookup_function.py ranks the same way, so
// a session and a checkout give the same answers.

struct HelpBindData : public FunctionData {
	explicit HelpBindData(vector<const FinanceFunctionMetadata *> entries_p) : entries(std::move(entries_p)) {
	}

	vector<const FinanceFunctionMetadata *> entries;

	unique_ptr<FunctionData> Copy() const override {
		return make_uniq<HelpBindData>(entries);
	}

	bool Equals(const FunctionData &other_p) const override {
		return entries == other_p.Cast<HelpBindData>().entries;
	}
};

static constexpr idx_t HELP_PARTIAL_MATCHES = 10;

//! Lower-case words without punctuation, filler words, or a plural s.
static vector<string> HelpTerms(const string &query) {
	static const unordered_set<string> FILLER = {"a",  "an",  "and", "at", "by",  "calculate", "compute", "fin",
	                                             "for", "from", "how", "in", "of", "on",        "the",     "to",
	                                             "with"};
	vector<string> terms;
	string word;
	for (idx_t i = 0; i <= query.size(); i++) {
		auto c = i < query.size() ? query[i] : ' ';
		if (StringUtil::CharacterIsAlphaNumeric(c)) {
			word += StringUtil::CharacterToLower(c);
			continue;
		}
		if (word.size() > 3 && word.back() == 's' && word[word.size() - 2] != 's') {
			word.pop_back();
		}
		if (!word.empty() && !FILLER.count(word)) {
			terms.push_back(word);
		}
		word.clear();
	}
	return terms;
}

//! Whether the text contains the term. Terms of up to three letters must be whole words: "iv" is not in "dividend".
static bool HelpContains(const string &text, const string &term) {
	auto lower = StringUtil::Lower(text);
	for (auto start = lower.find(term); start != string::npos; start = lower.find(term, start + 1)) {
		auto end = start + term.size();
		if (term.size() > 3 || ((start == 0 || !StringUtil::CharacterIsAlphaNumeric(lower[start - 1])) &&
		                        (end == lower.size() || !StringUtil::CharacterIsAlphaNumeric(lower[end])))) {
			return true;
		}
	}
	return false;
}

//! How well one word describes a function: a part of its name, then its keywords and description, then its notes.
static idx_t HelpScore(const FinanceFunctionMetadata &entry, const string &term) {
	auto name = string(entry.name).substr(4);
	auto parts = StringUtil::Split(name, '_');
	if (std::find(parts.begin(), parts.end(), term) != parts.end()) {
		return 8;
	}
	if (HelpContains(name, term)) {
		return 5;
	}
	if (HelpContains(entry.keywords, term)) {
		return 6;
	}
	if (HelpContains(entry.description, term) || HelpContains(entry.category, term)) {
		return 3;
	}
	return HelpContains(entry.returns, term) ? 1 : 0;
}

//! Whether the whole query appears as a phrase, for example "value at risk".
static bool HelpContainsPhrase(const FinanceFunctionMetadata &entry, const string &phrase) {
	for (auto text : {string(entry.name), string(entry.keywords), string(entry.description)}) {
		if (StringUtil::Contains(StringUtil::Lower(StringUtil::Replace(text, "_", " ")), phrase)) {
			return true;
		}
	}
	return false;
}

static vector<const FinanceFunctionMetadata *> SearchHelp(const string &query) {
	vector<const FinanceFunctionMetadata *> all;
	for (auto entry = FinanceFunctionDocumentation(); entry->name; entry++) {
		all.push_back(entry);
	}
	auto exact = StringUtil::Lower(query);
	StringUtil::Trim(exact);
	for (auto entry : all) {
		if (exact == entry->name || "fin_" + exact == entry->name) {
			return {entry};
		}
	}
	auto terms = HelpTerms(query);
	if (terms.empty()) {
		return exact.empty() ? all : vector<const FinanceFunctionMetadata *>();
	}
	struct Match {
		const FinanceFunctionMetadata *entry;
		idx_t matched;
		idx_t score;
	};
	vector<Match> matches;
	idx_t most_matched = 0;
	for (auto entry : all) {
		Match match {entry, 0, 0};
		for (auto &term : terms) {
			auto score = HelpScore(*entry, term);
			match.matched += score > 0;
			match.score += score;
		}
		if (terms.size() > 1 && HelpContainsPhrase(*entry, exact)) {
			match.score += 10;
		}
		if (match.matched > 0) {
			matches.push_back(match);
			most_matched = std::max(most_matched, match.matched);
		}
	}
	std::sort(matches.begin(), matches.end(), [](const Match &l, const Match &r) {
		if (l.matched != r.matched) {
			return l.matched > r.matched;
		}
		if (l.score != r.score) {
			return l.score > r.score;
		}
		return string(l.entry->name) < string(r.entry->name);
	});
	// Without a function that matches every word of a question, show the closest ones.
	const bool complete = most_matched == terms.size();
	vector<const FinanceFunctionMetadata *> result;
	for (auto &match : matches) {
		if (!complete && !StringUtil::Contains(exact, " ")) {
			break;
		}
		if (match.matched < most_matched || (!complete && result.size() >= HELP_PARTIAL_MATCHES)) {
			break;
		}
		result.push_back(match.entry);
	}
	if (!result.empty()) {
		return result;
	}
	// A misspelled name: suggest the closest names.
	vector<string> names;
	for (auto entry : all) {
		names.push_back(string(entry->name).substr(4));
	}
	auto target = StringUtil::StartsWith(exact, "fin_") ? exact.substr(4) : exact;
	const auto max_distance = target.size() / 4;
	for (auto &name : StringUtil::TopNLevenshtein(names, target, 5, max_distance)) {
		// DuckDB always returns at least one candidate.
		if (StringUtil::LevenshteinDistance(name, target) > max_distance) {
			break;
		}
		auto index = std::find(names.begin(), names.end(), name) - names.begin();
		result.push_back(all[NumericCast<idx_t>(index)]);
	}
	return result;
}

static unique_ptr<FunctionData> HelpBind(ClientContext &, TableFunctionBindInput &input,
                                         vector<LogicalType> &return_types, vector<Identifier> &names) {
	names = {"name", "kind", "signature", "description", "returns", "example", "category"};
	return_types = vector<LogicalType>(names.size(), FinanceLogicalType(LogicalTypeId::VARCHAR));
	return make_uniq<HelpBindData>(SearchHelp(HasArgument(input, 0) ? input.inputs[0].ToString() : string()));
}

static void HelpFunction(ClientContext &, TableFunctionInput &data, DataChunk &output) {
	auto &entries = data.bind_data->Cast<HelpBindData>().entries;
	auto &state = data.global_state->Cast<RowsGlobalState>();
	idx_t count = 0;
	while (state.offset < entries.size() && count < STANDARD_VECTOR_SIZE) {
		auto &entry = *entries[state.offset++];
		idx_t column = 0;
		for (auto text : {entry.name, entry.kind, entry.usage, entry.description, entry.returns, entry.example,
		                  entry.category}) {
			output.data[column++].SetValue(count, Value(text));
		}
		count++;
	}
	SetOutputCardinality(output, count);
}
