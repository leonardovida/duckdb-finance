static string SqlIdentifier(const string &name) {
	return "\"" + StringUtil::Replace(name, "\"", "\"\"") + "\"";
}

static string SqlStringLiteral(const string &value) {
	return "'" + StringUtil::Replace(value, "'", "''") + "'";
}

static const Value &RequireArgument(const TableFunctionBindInput &input, idx_t index, const string &function_name,
                                    const string &parameter) {
	if (index >= input.inputs.size()) {
		throw BinderException("%s: missing %s argument", function_name, parameter);
	}
	auto &value = input.inputs[index];
	if (value.IsNull()) {
		throw BinderException("%s: %s cannot be NULL", function_name, parameter);
	}
	return value;
}

//! Whether an optional argument was given. Optional columns and settings default to NULL.
static bool HasArgument(const TableFunctionBindInput &input, idx_t index) {
	return index < input.inputs.size() && !input.inputs[index].IsNull();
}

static string RequireString(const Value &value, const string &function_name, const string &parameter) {
	if (value.IsNull()) {
		throw BinderException("%s: %s cannot be NULL", function_name, parameter);
	}
	auto result = value.ToString();
	if (StringUtil::Replace(result, " ", "").empty()) {
		throw BinderException("%s: %s cannot be empty", function_name, parameter);
	}
	return result;
}

// A table source is either a (possibly qualified) table, view, or CTE name, or a
// parenthesized SELECT query such as '(FROM read_parquet(''trades.parquet''))'.
static string SqlSource(const Value &value, const string &function_name, const string &parameter = "table_name") {
	auto text = RequireString(value, function_name, parameter);
	auto trimmed = text;
	StringUtil::Trim(trimmed);
	if (!trimmed.empty() && trimmed.front() == '(') {
		if (trimmed.back() != ')') {
			throw BinderException("%s: %s query must be wrapped in parentheses", function_name, parameter);
		}
		auto query = trimmed.substr(1, trimmed.size() - 2);
		auto parser = Parser::GetBuiltinParser();
		try {
			parser.ParseQuery(query);
		} catch (std::exception &ex) {
			ErrorData error(ex);
			throw BinderException("%s: %s is not a valid SELECT query: %s", function_name, parameter,
			                      error.RawMessage());
		}
		if (parser.statements.size() != 1 || parser.statements[0]->type != StatementType::SELECT_STATEMENT) {
			throw BinderException("%s: %s must contain exactly one SELECT query", function_name, parameter);
		}
		// Keep the user's SQL text; the newline terminates a trailing line comment.
		return "(" + query + "\n)";
	}
	return QualifiedName::Parse(text).ToString();
}

static string SqlColumn(const Value &value, const string &function_name, const string &parameter) {
	return SqlIdentifier(RequireString(value, function_name, parameter));
}

static string SqlColumnArg(const TableFunctionBindInput &input, idx_t index, const string &function_name,
                           const string &parameter) {
	return SqlColumn(RequireArgument(input, index, function_name, parameter), function_name, parameter);
}

static string SqlSourceArg(const TableFunctionBindInput &input, idx_t index, const string &function_name,
                           const string &parameter = "table_name") {
	return SqlSource(RequireArgument(input, index, function_name, parameter), function_name, parameter);
}

static optional_ptr<const Value> NamedArgument(const TableFunctionBindInput &input, const string &name) {
	for (auto &entry : input.named_parameters) {
		if (StringUtil::CIEquals(entry.first.GetIdentifierName(), name)) {
			return &entry.second;
		}
	}
	return nullptr;
}

// Optional named column argument; returns an empty string when omitted or NULL.
static string OptionalNamedColumn(const TableFunctionBindInput &input, const string &name,
                                  const string &function_name) {
	auto value = NamedArgument(input, name);
	if (!value || value->IsNull()) {
		return string();
	}
	return SqlColumn(*value, function_name, name);
}

static double RequireFiniteDouble(const Value &value, const string &function_name, const string &parameter) {
	if (value.IsNull()) {
		throw BinderException("%s: %s cannot be NULL", function_name, parameter);
	}
	string error;
	auto double_value = value.DefaultTryCastAs(LogicalType::DOUBLE, &error);
	if (!double_value) {
		throw InvalidInputException("%s: %s must be numeric: %s", function_name, parameter, error);
	}
	auto result = double_value->GetValue<double>();
	if (!std::isfinite(result)) {
		throw InvalidInputException("%s: %s must be finite", function_name, parameter);
	}
	return result;
}

static int64_t RequireInteger(const Value &value, const string &function_name, const string &parameter) {
	if (value.IsNull()) {
		throw BinderException("%s: %s cannot be NULL", function_name, parameter);
	}
	string error;
	auto integer_value = value.DefaultTryCastAs(LogicalType::BIGINT, &error);
	if (!integer_value) {
		throw InvalidInputException("%s: %s must be an integer: %s", function_name, parameter, error);
	}
	return integer_value->GetValue<int64_t>();
}

static string DoubleLiteral(double value) {
	return "CAST(" + Value::DOUBLE(value).ToSQLString() + " AS DOUBLE)";
}

static string SqlLiteral(const Value &value) {
	if (value.IsNull()) {
		return "NULL";
	}
	return value.ToSQLString();
}

//! SQL for "today" in the session time zone: current_date when ICU is loaded (it honors the TimeZone setting),
//! otherwise the UTC date, which is DuckDB's time zone without ICU. Never the host's local time zone.
static string CurrentDateSql(ClientContext &context) {
	if (DatabaseInstance::GetDatabase(context).ExtensionIsLoaded("icu")) {
		return "current_date";
	}
	return "DATE '" + Date::ToString(Timestamp::GetDate(Timestamp::GetCurrentTimestamp())) + "'";
}

static void RequireInputCountExactly(const TableFunctionBindInput &input, idx_t expected_count, const string &message) {
	if (input.inputs.size() != expected_count) {
		throw BinderException(message);
	}
}

static void RequireInputCountBetween(const TableFunctionBindInput &input, idx_t min_count, idx_t max_count,
                                     const string &message) {
	auto count = input.inputs.size();
	if (count < min_count || count > max_count) {
		throw BinderException(message);
	}
}

static unique_ptr<TableRef> ParseSubquery(ClientContext &context, const string &query) {
	Parser parser(context);
	parser.ParseQuery(query);
	if (parser.statements.size() != 1 || parser.statements[0]->type != StatementType::SELECT_STATEMENT) {
		throw ParserException("Finance table function generated an invalid SELECT statement");
	}
	auto select_stmt = unique_ptr_cast<SQLStatement, SelectStatement>(std::move(parser.statements[0]));
	return make_uniq<SubqueryRef>(std::move(select_stmt));
}

//! Register a function that rewrites itself into SQL. Trailing parameters are optional when docs/function_examples.sql
//! documents a default for them.
static void RegisterBindReplace(ExtensionLoader &loader, const string &name, vector<LogicalType> args,
                                table_function_bind_replace_t bind_replace,
                                const vector<string> &named_varchar_parameters = {}) {
	TableFunction function(FinanceFunctionName(name), std::move(args), nullptr, nullptr);
	function.bind_replace = bind_replace;
	if (!named_varchar_parameters.empty()) {
		function.GetSignature().WithTypedKwargs("options", [&](TypedKwargs &options) {
			for (auto &parameter : named_varchar_parameters) {
				options.Add(Identifier(parameter), LogicalType::VARCHAR);
			}
		});
	}
	FinanceRegisterFunction(loader, std::move(function));
}

static void RegisterGridFunction(ExtensionLoader &loader, const string &name, table_function_bind_replace_t bind_replace) {
	auto varchar = FinanceLogicalType(LogicalTypeId::VARCHAR);
	auto timestamp = FinanceLogicalType(LogicalTypeId::TIMESTAMP);
	auto interval = FinanceLogicalType(LogicalTypeId::INTERVAL);
	RegisterBindReplace(loader, name, {varchar, varchar, varchar, timestamp, timestamp, interval, varchar, interval},
	                    bind_replace, {"asset_col", "seq_col"});
}
