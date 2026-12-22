#pragma once

#include "duckdb.hpp"
#include "duckdb/common/identifier.hpp"
#include "duckdb/common/vector/flat_vector.hpp"
#include "duckdb/common/vector/list_vector.hpp"
#include "duckdb/common/vector/string_vector.hpp"
#include "duckdb/common/vector/struct_vector.hpp"
#include "duckdb/function/function_set.hpp"
#include "duckdb/main/extension/extension_loader.hpp"

namespace duckdb {

class FinanceExtension : public Extension {
public:
	void Load(ExtensionLoader &loader) override;
	std::string Name() override;
	std::string Version() const override;
};

//! The documentation of one fin_* function, generated from docs/ into src/function_metadata.inc.
struct FinanceFunctionMetadata {
	const char *name;
	//! scalar, aggregate, macro, or table
	const char *kind;
	const char *category;
	//! Every signature with its defaults, as shown by fin_help.
	const char *usage;
	const char *description;
	//! Return type, units, NULL and error behavior.
	const char *returns;
	const char *example;
	//! Extra search words for fin_help.
	const char *keywords;
	//! Documented parameters, `name[:TYPE][=default],...` per signature, signatures separated by ';'. A trailing `/`
	//! makes a signature positional-only. Empty for SQL macros, which declare their own.
	const char *signatures;
};

//! All function documentation, ordered as in docs/function_reference.md and terminated by an entry without a name.
const FinanceFunctionMetadata *FinanceFunctionDocumentation();

void RegisterFinanceScalars(ExtensionLoader &loader);
void RegisterFinanceMacros(ExtensionLoader &loader);
void RegisterFinanceAggregates(ExtensionLoader &loader);
void RegisterFinanceTableFunctions(ExtensionLoader &loader);
//! Throws InvalidInputException "<function_name>: unknown calendar ..." for a calendar name the scalar
//! calendar functions do not support.
void FinanceValidateCalendar(const string &function_name, const string &calendar);

//! Register a native fin_* function under its documented signature (see docs/function_examples.sql): name its
//! parameters, merge overloads that leave out trailing arguments into one with default values, and mark it fallible.
//! DuckDB 2.0 turns an execution error thrown by a function that is not marked fallible into an internal error, and
//! finance functions reject invalid input at execution time.
void FinanceRegisterFunction(ExtensionLoader &loader, ScalarFunction function);
void FinanceRegisterFunction(ExtensionLoader &loader, ScalarFunctionSet function);
void FinanceRegisterFunction(ExtensionLoader &loader, AggregateFunction function);
void FinanceRegisterFunction(ExtensionLoader &loader, AggregateFunctionSet function);
void FinanceRegisterFunction(ExtensionLoader &loader, TableFunction function);
void FinanceRegisterFunction(ExtensionLoader &loader, TableFunctionSet function);

inline Identifier FinanceFunctionName(const string &name) {
	return Identifier(name);
}

inline void FinanceToUnifiedFormat(Vector &vector, idx_t, UnifiedVectorFormat &format) {
	vector.ToUnifiedFormat(format);
}

inline LogicalType FinanceLogicalType(LogicalTypeId id) {
	return LogicalType(id);
}

} // namespace duckdb
