#include "finance/finance_extension.hpp"

#include "duckdb/catalog/catalog.hpp"
#include "duckdb/catalog/catalog_entry/aggregate_function_catalog_entry.hpp"
#include "duckdb/catalog/catalog_entry/function_entry.hpp"
#include "duckdb/catalog/catalog_entry/scalar_function_catalog_entry.hpp"
#include "duckdb/catalog/catalog_entry/table_function_catalog_entry.hpp"
#include "duckdb/common/string_util.hpp"
#include "duckdb/planner/expression.hpp"

namespace duckdb {
namespace {

struct FinanceParameter {
	string name;
	string type_hint;
	//! SQL literal of the documented default, empty for a required parameter.
	string default_literal;
};

struct FinanceSignature {
	vector<FinanceParameter> parameters;
	//! Callers cannot name the parameters: another overload accepts the same names.
	bool positional_only = false;
};

#include "function_metadata.inc"

static const FinanceFunctionMetadata *FindFinanceFunctionMetadata(const string &name) {
	for (idx_t i = 0; FINANCE_FUNCTION_METADATA[i].name != nullptr; i++) {
		if (name == FINANCE_FUNCTION_METADATA[i].name) {
			return &FINANCE_FUNCTION_METADATA[i];
		}
	}
	return nullptr;
}

static vector<FinanceSignature> ParseFinanceSignatures(const char *text) {
	vector<FinanceSignature> signatures;
	if (!text || !*text) {
		return signatures;
	}
	for (auto &signature_text : StringUtil::Split(string(text), ';')) {
		FinanceSignature signature;
		for (auto parameter_text : StringUtil::Split(signature_text, ',')) {
			if (parameter_text == "/") {
				signature.positional_only = true;
				continue;
			}
			FinanceParameter parameter;
			auto equals = parameter_text.find('=');
			if (equals != string::npos) {
				parameter.default_literal = parameter_text.substr(equals + 1);
				parameter_text = parameter_text.substr(0, equals);
			}
			auto colon = parameter_text.find(':');
			parameter.name = parameter_text.substr(0, colon);
			if (colon != string::npos) {
				parameter.type_hint = parameter_text.substr(colon + 1);
			}
			signature.parameters.push_back(std::move(parameter));
		}
		signatures.push_back(std::move(signature));
	}
	return signatures;
}

static vector<FinanceSignature> DocumentedSignatures(const string &function_name) {
	auto metadata = FindFinanceFunctionMetadata(function_name);
	return ParseFinanceSignatures(metadata ? metadata->signatures : nullptr);
}

//! Whether the positional arguments can be the leading parameters of a documented signature.
static bool MatchesSignature(const FinanceSignature &signature, const vector<LogicalType> &arguments) {
	if (signature.parameters.size() < arguments.size()) {
		return false;
	}
	for (idx_t i = 0; i < arguments.size(); i++) {
		auto &hint = signature.parameters[i].type_hint;
		if (!hint.empty() && arguments[i].id() != LogicalTypeId::ANY &&
		    !StringUtil::CIEquals(arguments[i].ToString(), hint)) {
			return false;
		}
	}
	return true;
}

//! The value of a documented default: NULL, a boolean, a quoted string, or a number.
static Value ParseDefaultLiteral(const string &literal, const LogicalType &type) {
	if (literal == "NULL") {
		return Value(type);
	}
	auto quoted = literal.size() >= 2 && literal.front() == '\'' && literal.back() == '\'';
	return Value(quoted ? literal.substr(1, literal.size() - 2) : literal).DefaultCastAs(type);
}

//! The types of the parameters a caller passes by position; duckdb_functions() matches descriptions on these.
static vector<LogicalType> PositionalParameterTypes(const FunctionSignature &signature) {
	vector<LogicalType> types;
	for (idx_t i = 0; i < signature.GetPositionalParameterCount(); i++) {
		types.push_back(signature.GetParameter(i).GetType());
	}
	return types;
}

// duckdb_functions() picks the description whose parameter_types equal the overload's positional parameter types,
// so every overload gets its own description. Parameter names come from the function signature.
template <class ENTRY>
static vector<FunctionDescription> DescribeFinanceOverloads(CatalogEntry &entry, const FunctionDescription &base) {
	vector<FunctionDescription> descriptions;
	auto &functions = entry.Cast<ENTRY>().functions;
	for (idx_t i = 0; i < functions.Size(); i++) {
		FunctionDescription description = base;
		description.parameter_types = PositionalParameterTypes(functions.GetFunctionByOffset(i)->GetSignature());
		descriptions.push_back(std::move(description));
	}
	return descriptions;
}

static void ApplyFinanceFunctionMetadata(CatalogEntry &entry) {
	auto &name = entry.name.GetIdentifierName();
	if (!StringUtil::StartsWith(name, "fin_")) {
		return;
	}
	auto metadata = FindFinanceFunctionMetadata(name);
	if (!metadata) {
		return;
	}
	FunctionDescription description;
	description.description = metadata->description;
	description.examples.push_back(metadata->example);
	description.categories.push_back(metadata->category);
	vector<FunctionDescription> descriptions;
	switch (entry.type) {
	case CatalogType::SCALAR_FUNCTION_ENTRY:
		descriptions = DescribeFinanceOverloads<ScalarFunctionCatalogEntry>(entry, description);
		break;
	case CatalogType::AGGREGATE_FUNCTION_ENTRY:
		descriptions = DescribeFinanceOverloads<AggregateFunctionCatalogEntry>(entry, description);
		break;
	case CatalogType::TABLE_FUNCTION_ENTRY:
		descriptions = DescribeFinanceOverloads<TableFunctionCatalogEntry>(entry, description);
		break;
	default:
		// Macros report their own parameter names.
		break;
	}
	if (descriptions.empty()) {
		descriptions.push_back(std::move(description));
	}
	entry.Cast<FunctionEntry>().descriptions = std::move(descriptions);
}

static void RegisterFinanceFunctionMetadata(ExtensionLoader &loader) {
	auto &db = loader.GetDatabaseInstance();
	auto &catalog = Catalog::GetSystemCatalog(db);
	auto transaction = CatalogTransaction::GetSystemTransaction(db);
	auto &schema = catalog.GetSchema(transaction, Identifier(DEFAULT_SCHEMA));
	for (auto type : {CatalogType::SCALAR_FUNCTION_ENTRY, CatalogType::AGGREGATE_FUNCTION_ENTRY,
	                  CatalogType::TABLE_FUNCTION_ENTRY, CatalogType::MACRO_ENTRY}) {
		schema.Scan(type, ApplyFinanceFunctionMetadata);
	}
}

static void LoadInternal(ExtensionLoader &loader) {
	loader.SetDescription("SQL-native quant finance functions for DuckDB");
	RegisterFinanceScalars(loader);
	RegisterFinanceMacros(loader);
	RegisterFinanceAggregates(loader);
	RegisterFinanceTableFunctions(loader);
	RegisterFinanceFunctionMetadata(loader);
}

//===--------------------------------------------------------------------===//
// Default arguments
//===--------------------------------------------------------------------===//
// A documented default (`-- fin_volatility(r, annualization := 252, ddof := 1)`) becomes a DuckDB default value, so
// callers can name any subset of the optional parameters. DuckDB passes a default like any other constant. The bind
// callbacks below drop trailing constants that equal their default again: the kernels then see only the arguments
// that matter and keep their fast path.

struct FinanceDefaults {
	//! The number of parameters without a default.
	idx_t required = 0;
	vector<Value> values;

	//! The number of arguments left after dropping trailing constants that equal their default.
	idx_t TrimmedCount(const BindFunctionInput &input) const {
		auto count = input.GetArguments().size();
		while (count > required) {
			auto constant = input.TryGetConstant(count - 1);
			auto &expected = values[count - 1];
			auto value = constant ? constant->DefaultTryCastAs(expected.type()) : optional<Value>();
			if (!value || !Value::NotDistinctFrom(*value, expected)) {
				break;
			}
			count--;
		}
		return count;
	}
};

struct ScalarDefaultsInfo : public ScalarFunctionInfo {
	FinanceDefaults defaults;
};

//! Scalar kernels read their optional arguments from the column count, so one implementation serves every count.
static unique_ptr<FunctionData> BindScalarDefaults(BindScalarFunctionInput &input) {
	auto &function = input.GetBoundFunction();
	auto count = function.GetExtraFunctionInfo().Cast<ScalarDefaultsInfo>().defaults.TrimmedCount(input);
	input.GetArguments().resize(count);
	function.GetArguments().resize(count);
	return nullptr;
}

struct AggregateDefaultsInfo : public AggregateFunctionInfo {
	FinanceDefaults defaults;
	//! The implementation to run for each argument count.
	unordered_map<idx_t, AggregateFunction> kernels;
};

static unique_ptr<FunctionData> BindAggregateDefaults(BindAggregateFunctionInput &input) {
	auto &function = input.GetBoundFunction();
	// Replacing the implementation below also replaces the function info, so keep it alive.
	auto function_info = function.GetFunctionInfo();
	auto &info = function_info->Cast<AggregateDefaultsInfo>();
	auto count = info.defaults.TrimmedCount(input);
	while (info.kernels.find(count) == info.kernels.end()) {
		count++;
	}
	function.ReplaceImplementation(info.kernels.at(count));
	input.GetArguments().resize(count);
	return function.HasBindCallback() ? function.GetBindCallback()(input) : nullptr;
}

static void SetDefaultsBind(ScalarFunction &function, FinanceDefaults defaults,
                            const vector<shared_ptr<const ScalarFunction>> &) {
	if (function.HasBindCallback()) {
		return;
	}
	auto info = make_shared_ptr<ScalarDefaultsInfo>();
	info->defaults = std::move(defaults);
	function.SetExtraFunctionInfo(std::move(info));
	function.SetBindCallback(BindScalarDefaults);
}

static void SetDefaultsBind(AggregateFunction &function, FinanceDefaults defaults,
                            const vector<shared_ptr<const AggregateFunction>> &shorter) {
	if (shorter.empty()) {
		return;
	}
	auto info = make_shared_ptr<AggregateDefaultsInfo>();
	for (auto &kernel : shorter) {
		info->kernels.emplace(kernel->GetSignature().GetPositionalParameterCount(), *kernel);
	}
	info->kernels.emplace(defaults.values.size(), function);
	info->defaults = std::move(defaults);
	function.SetExtraFunctionInfo(std::move(info));
	function.SetBindCallback(BindAggregateDefaults);
}

static void SetDefaultsBind(TableFunction &, FinanceDefaults, const vector<shared_ptr<const TableFunction>> &) {
	// Table functions bind once per query, so there is nothing to gain from dropping arguments.
}

//! Describes an overload with its documented signature: parameter names, so duckdb_functions() reports them and
//! callers can pass `name := value`, and the defaults when the overload takes every documented parameter. `shorter`
//! lists the overloads that the defaults replace.
template <class FUNCTION>
static void ApplySignature(const FinanceSignature &documented, FUNCTION &function,
                           const vector<shared_ptr<const FUNCTION>> &shorter) {
	auto &signature = function.GetSignature();
	const auto count = signature.GetPositionalParameterCount();
	const bool complete = count == documented.parameters.size();
	const auto kind =
	    documented.positional_only ? FunctionParameterKind::POSITIONAL_ONLY : FunctionParameterKind::STANDARD;
	FinanceDefaults defaults;
	for (idx_t i = 0; i < count; i++) {
		auto &parameter = signature.GetParameter(i);
		auto &described = documented.parameters[i];
		parameter = FunctionParameter(Identifier(described.name), parameter.GetType(), {}, kind);
		if (!complete || described.default_literal.empty()) {
			defaults.required = i + 1;
			defaults.values.emplace_back();
			continue;
		}
		defaults.values.push_back(ParseDefaultLiteral(described.default_literal, parameter.GetType()));
		parameter.SetDefaultValue(defaults.values.back());
	}
	if (defaults.required < count) {
		SetDefaultsBind(function, std::move(defaults), shorter);
	}
}

//! The documented signature of an overload: one that lists exactly its parameters, or else the first that starts
//! with them.
static const FinanceSignature *FindSignature(const vector<FinanceSignature> &signatures,
                                             const vector<LogicalType> &arguments) {
	const FinanceSignature *result = nullptr;
	for (auto &signature : signatures) {
		if (!MatchesSignature(signature, arguments)) {
			continue;
		}
		if (signature.parameters.size() == arguments.size()) {
			return &signature;
		}
		if (!result) {
			result = &signature;
		}
	}
	return result;
}

template <class FUNCTION>
static void SetFinanceProperties(FUNCTION &function) {
	function.SetFallible();
}

static void SetFinanceProperties(TableFunction &) {
}

template <class FUNCTION>
static void PrepareFinanceFunction(FUNCTION &function) {
	auto signatures = DocumentedSignatures(function.name.GetIdentifierName());
	auto signature = FindSignature(signatures, PositionalParameterTypes(function.GetSignature()));
	if (signature) {
		ApplySignature(*signature, function, {});
	}
	SetFinanceProperties(function);
}

static bool IsLeadingTypes(const vector<LogicalType> &prefix, const vector<LogicalType> &types) {
	return prefix.size() < types.size() && std::equal(prefix.begin(), prefix.end(), types.begin());
}

template <class SET>
static void PrepareFinanceFunctionSet(SET &set) {
	auto name = set.name;
	auto signatures = DocumentedSignatures(name.GetIdentifierName());
	set.ApplyToFunctions([&](auto &function) {
		function.SetName(name);
		SetFinanceProperties(function);
	});
	const auto overloads = set.functions;
	auto replaced = [&](const vector<LogicalType> &types) {
		// Whether an overload with more parameters covers this one through its defaults.
		for (auto &other : overloads) {
			auto other_types = PositionalParameterTypes(other->GetSignature());
			auto signature = FindSignature(signatures, other_types);
			if (signature && signature->parameters.size() == other_types.size() && IsLeadingTypes(types, other_types) &&
			    !signature->parameters[types.size()].default_literal.empty()) {
				return true;
			}
		}
		return false;
	};
	set.functions.clear();
	for (auto &overload : overloads) {
		auto types = PositionalParameterTypes(overload->GetSignature());
		if (replaced(types)) {
			continue;
		}
		auto function = *overload;
		if (auto signature = FindSignature(signatures, types)) {
			decltype(set.functions) shorter;
			for (auto &other : overloads) {
				if (IsLeadingTypes(PositionalParameterTypes(other->GetSignature()), types)) {
					shorter.push_back(other);
				}
			}
			ApplySignature(*signature, function, shorter);
		}
		set.AddFunction(std::move(function));
	}
}

} // namespace

const FinanceFunctionMetadata *FinanceFunctionDocumentation() {
	return FINANCE_FUNCTION_METADATA;
}

void FinanceRegisterFunction(ExtensionLoader &loader, ScalarFunction function) {
	PrepareFinanceFunction(function);
	loader.RegisterFunction(std::move(function));
}

void FinanceRegisterFunction(ExtensionLoader &loader, ScalarFunctionSet function) {
	PrepareFinanceFunctionSet(function);
	loader.RegisterFunction(std::move(function));
}

void FinanceRegisterFunction(ExtensionLoader &loader, AggregateFunction function) {
	PrepareFinanceFunction(function);
	loader.RegisterFunction(std::move(function));
}

void FinanceRegisterFunction(ExtensionLoader &loader, AggregateFunctionSet function) {
	PrepareFinanceFunctionSet(function);
	loader.RegisterFunction(std::move(function));
}

void FinanceRegisterFunction(ExtensionLoader &loader, TableFunction function) {
	PrepareFinanceFunction(function);
	loader.RegisterFunction(std::move(function));
}

void FinanceRegisterFunction(ExtensionLoader &loader, TableFunctionSet function) {
	PrepareFinanceFunctionSet(function);
	loader.RegisterFunction(std::move(function));
}

void FinanceExtension::Load(ExtensionLoader &loader) {
	LoadInternal(loader);
}

std::string FinanceExtension::Name() {
	return "finance";
}

std::string FinanceExtension::Version() const {
#ifdef EXT_VERSION_FINANCE
	return EXT_VERSION_FINANCE;
#else
	return "";
#endif
}

} // namespace duckdb

extern "C" {

DUCKDB_CPP_EXTENSION_ENTRY(finance, loader) {
	duckdb::LoadInternal(loader);
}
}
