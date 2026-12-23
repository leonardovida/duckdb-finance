DUCKDB_ROOT ?= $(abspath $(CURDIR)/../duckdb)
EXTENSION_CONFIG ?= $(CURDIR)/extension_config.cmake
BUILD_DIR ?= $(DUCKDB_ROOT)/build/debug
DUCKDB ?= $(BUILD_DIR)/duckdb
EXTENSION_PATH ?= $(BUILD_DIR)/extension/finance/finance.duckdb_extension
EXT_NAME ?= finance
EXT_CONFIG ?= $(EXTENSION_CONFIG)
SMOKE_SQL ?= test/sql/smoke_queries.sql
SQLLOGIC_TESTS ?= $(wildcard test/sql/*.test)
GOLD_DATASET_SQL ?= test/sql/gold_dataset.sql
GOLD_TEST_SQL ?= test/sql/gold_tests.sql
PERF_OUTPUT ?= /tmp/duckdb-finance-profile.json
BENCH_OUTPUT ?= /tmp/duckdb-finance-benchmark.json
BENCH_SCALE ?= 1
BENCH_REPEATS ?= 5
RELEASE_BUILD_DIR ?= $(DUCKDB_ROOT)/build/release
GOLD_TRACE_SQL ?= /tmp/duckdb-finance-gold.sql
COVARIANCE_TRACE_SQL ?= /tmp/duckdb-finance-covariance-workflow.sql
DUCKDB_EXTRA_CMAKE_VARIABLES ?= -DBUILD_EXTENSIONS=
SQL_TEST_PREAMBLE = printf ".bail on\nLOAD '$(EXTENSION_PATH)';\n"
SQL_TEST_CLI = "$(DUCKDB)" -no-agent -init /dev/null -unsigned

.PHONY: debug release query lookup test smoke smoke-quiet sqllogictest gold gold-quiet function-examples check-function-defaults perf benchmark check-yaml check-docs check-docs-site check-tests check-perf-tests check-function-surface check-function-metadata check-function-catalog check-function-examples check-function-usability check-release-metadata check ci-static ci-duckdb-smoke ci-duckdb ci clean

debug:
	$(MAKE) -C $(DUCKDB_ROOT) debug EXTENSION_CONFIGS="$(EXTENSION_CONFIG)" EXTRA_CMAKE_VARIABLES="$(DUCKDB_EXTRA_CMAKE_VARIABLES)"

release:
	$(MAKE) -C $(DUCKDB_ROOT) release EXTENSION_CONFIGS="$(EXTENSION_CONFIG)" EXTRA_CMAKE_VARIABLES="$(DUCKDB_EXTRA_CMAKE_VARIABLES)"

# Run one statement against the built extension: make query SQL="SELECT fin_version()"
query: debug
	@{ $(SQL_TEST_PREAMBLE); printf '%s\n' "$$SQL"; } | $(SQL_TEST_CLI)

# Search checked-in documentation without a DuckDB build or a network connection.
lookup:
	@python3 scripts/lookup_function.py "$$Q"

smoke: debug
	{ $(SQL_TEST_PREAMBLE); cat $(SMOKE_SQL); } | $(SQL_TEST_CLI)

smoke-quiet: debug
	python3 scripts/run_sql_with_trace.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)" "$(SMOKE_SQL)" >/dev/null

# Run the sqllogictest records (test/sql/*.test) through the CLI; the release
# pipeline skips DuckDB's own unittest runner.
sqllogictest: debug
	python3 scripts/run_sqllogictest.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)" $(SQLLOGIC_TESTS)

gold: debug
	{ $(SQL_TEST_PREAMBLE); cat $(GOLD_DATASET_SQL); printf "\n"; cat $(GOLD_TEST_SQL); } | $(SQL_TEST_CLI)

gold-quiet: debug
	{ cat $(GOLD_DATASET_SQL); printf "\n"; cat $(GOLD_TEST_SQL); } > "$(GOLD_TRACE_SQL)"
	python3 scripts/run_sql_with_trace.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)" "$(GOLD_TRACE_SQL)" >/dev/null

# Run every docs/function_examples.sql example against the built extension and
# check the duckdb_functions() metadata (description, example, parameter names).
function-examples: debug
	python3 scripts/check_function_examples.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)"

# Check that every documented default (`name := value`) is what the function uses when the argument is left out.
check-function-defaults: debug
	python3 scripts/check_function_defaults.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)"

perf: debug
	{ cat $(GOLD_DATASET_SQL); printf "\n"; cat $(GOLD_TEST_SQL); } > "$(GOLD_TRACE_SQL)"
	python3 scripts/run_sql_with_trace.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)" --profile-output "$(PERF_OUTPUT)" "$(GOLD_TRACE_SQL)"

benchmark: release
	python3 scripts/benchmark_functions.py --duckdb "$(RELEASE_BUILD_DIR)/duckdb" --extension "$(RELEASE_BUILD_DIR)/extension/finance/finance.duckdb_extension" --scale "$(BENCH_SCALE)" --repeats "$(BENCH_REPEATS)" --output "$(BENCH_OUTPUT)"

# Run every SQL block of the README and the documentation pages.
.PHONY: doc-examples
doc-examples: debug
	python3 scripts/check_doc_examples.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)"

.PHONY: covariance-example
covariance-example: debug
	{ cat examples/pairwise_covariance.sql; printf "\n"; cat test/sql/covariance_workflow_tests.sql; } > "$(COVARIANCE_TRACE_SQL)"
	python3 scripts/run_sql_with_trace.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)" "$(COVARIANCE_TRACE_SQL)" >/dev/null

test: smoke sqllogictest gold function-examples check-function-defaults doc-examples covariance-example

check-yaml:
	ruby -e 'require "yaml"; Dir[".github/workflows/*.yml", ".github/ISSUE_TEMPLATE/*.yml"].each { |f| YAML.load_file(f); puts "ok #{f}" }'

check-docs:
	python3 scripts/check_function_docs.py

check-docs-site:
	python3 scripts/check_docs_site.py

check-tests:
	python3 scripts/check_function_tests.py

check-perf-tests:
	python3 scripts/check_function_perf_tests.py

check-function-surface:
	python3 scripts/check_function_surface.py

check-function-metadata:
	python3 scripts/generate_function_metadata.py --check

check-function-catalog:
	python3 scripts/generate_function_catalog.py --check

check-function-examples:
	python3 scripts/check_function_examples.py

check-function-usability:
	python3 scripts/check_function_usability.py

check-release-metadata:
	python3 scripts/check_release_metadata.py

.PHONY: check-sql-runner
check-sql-runner:
	python3 -m unittest discover -s scripts -p 'test_*.py'

.PHONY: check-aggregate-numerics
check-aggregate-numerics: debug
	python3 scripts/verify_aggregate_numerics.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)"

check: check-yaml check-docs check-docs-site check-tests check-perf-tests check-function-surface check-function-metadata check-function-catalog check-function-examples check-function-usability check-release-metadata check-sql-runner test check-aggregate-numerics

ci-static: check-yaml check-docs check-docs-site check-tests check-perf-tests check-function-surface check-function-metadata check-function-catalog check-function-examples check-function-usability check-release-metadata check-sql-runner

ci-duckdb-smoke: smoke-quiet

ci-duckdb: gold-quiet sqllogictest check-aggregate-numerics function-examples check-function-defaults doc-examples covariance-example

ci: ci-static ci-duckdb

clean:
	cmake --build $(BUILD_DIR) --target clean

ifneq ("$(wildcard $(CURDIR)/extension-ci-tools/makefiles/duckdb_extension.Makefile)","")
include extension-ci-tools/makefiles/duckdb_extension.Makefile

set_duckdb_version:
	if [ ! -d duckdb/.git ]; then \
		git clone --depth=1 --branch "$(DUCKDB_GIT_VERSION)" https://github.com/duckdb/duckdb.git duckdb; \
	else \
		cd duckdb && git fetch --tags --depth=1 origin "$(DUCKDB_GIT_VERSION)" && git checkout "$(DUCKDB_GIT_VERSION)"; \
	fi
endif
