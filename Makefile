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
# The build that the test targets make first. Set it to an empty value to test the binaries that DUCKDB and
# EXTENSION_PATH already point to.
TEST_BUILD ?= debug
# CI uses the debug build (same sanitizers, assertions and verification), optimized so that the tests run several times
# faster. The extension takes its DuckDB symbols from the shell, so a cached shell is all that it needs.
CI_BUILD_DIR ?= $(DUCKDB_ROOT)/build/ci
CI_CMAKE_FLAGS = -G Ninja -DCMAKE_BUILD_TYPE=Debug "-DCXX_EXTRA=-O1 -g1" -DDEBUG_MOVE=1 -DEXTENSION_STATIC_BUILD=0 -DEXPORT_DYNAMIC_SYMBOLS=1 \
	-DDUCKDB_EXTENSION_CONFIGS="$(EXTENSION_CONFIG)" -DBUILD_EXTENSIONS= -DSKIP_EXTENSIONS=parquet \
	-DLINK_CORE_EXTENSIONS=OFF -DSTATICALLY_LINK_EXTENSIONS= -DDUCKDB_CAPABILITIES= -DBUILD_UNITTESTS=0 \
	-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache
SQL_TEST_PREAMBLE = printf ".bail on\nLOAD '$(EXTENSION_PATH)';\n"
SQL_TEST_CLI = "$(DUCKDB)" -no-agent -init /dev/null -unsigned

.PHONY: debug release query lookup test smoke smoke-quiet sqllogictest gold gold-quiet function-examples check-function-defaults perf benchmark check-yaml check-docs check-docs-site check-tests check-perf-tests check-function-surface check-function-metadata check-function-catalog check-function-examples check-function-usability check-release-metadata check ci-static ci-duckdb-smoke ci-duckdb ci clean

debug:
	$(MAKE) -C $(DUCKDB_ROOT) debug EXTENSION_CONFIGS="$(EXTENSION_CONFIG)" EXTRA_CMAKE_VARIABLES="$(DUCKDB_EXTRA_CMAKE_VARIABLES)"

release:
	$(MAKE) -C $(DUCKDB_ROOT) release EXTENSION_CONFIGS="$(EXTENSION_CONFIG)" EXTRA_CMAKE_VARIABLES="$(DUCKDB_EXTRA_CMAKE_VARIABLES)"

.PHONY: ci-build-id ci-configure ci-build-duckdb ci-build-extension
# Identifies the build options, for cache keys.
ci-build-id:
	@printf '%s\n' '$(CI_CMAKE_FLAGS)'

ci-configure:
	mkdir -p "$(CI_BUILD_DIR)"
	cd "$(DUCKDB_ROOT)" && python3 scripts/sync_out_of_tree_extensions.py --extension-configs "$(EXTENSION_CONFIG)" --output-dir "$(CI_BUILD_DIR)"
	cmake $(CI_CMAKE_FLAGS) -S "$(DUCKDB_ROOT)" -B "$(CI_BUILD_DIR)"

ci-build-duckdb: ci-configure
	cmake --build "$(CI_BUILD_DIR)" --target shell

ci-build-extension: ci-configure
	cmake --build "$(CI_BUILD_DIR)" --target finance_loadable_extension

# Run one statement against the built extension: make query SQL="SELECT fin_version()"
query: $(TEST_BUILD)
	@{ $(SQL_TEST_PREAMBLE); printf '%s\n' "$$SQL"; } | $(SQL_TEST_CLI)

# Search checked-in documentation without a DuckDB build or a network connection.
lookup:
	@python3 scripts/lookup_function.py "$$Q"

smoke: $(TEST_BUILD)
	{ $(SQL_TEST_PREAMBLE); cat $(SMOKE_SQL); } | $(SQL_TEST_CLI)

smoke-quiet: $(TEST_BUILD)
	python3 scripts/run_sql_with_trace.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)" "$(SMOKE_SQL)" >/dev/null

# Run the sqllogictest records (test/sql/*.test) through the CLI; the release
# pipeline skips DuckDB's own unittest runner.
sqllogictest: $(TEST_BUILD)
	python3 scripts/run_sqllogictest.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)" $(SQLLOGIC_TESTS)

gold: $(TEST_BUILD)
	{ $(SQL_TEST_PREAMBLE); cat $(GOLD_DATASET_SQL); printf "\n"; cat $(GOLD_TEST_SQL); } | $(SQL_TEST_CLI)

gold-quiet: $(TEST_BUILD)
	{ cat $(GOLD_DATASET_SQL); printf "\n"; cat $(GOLD_TEST_SQL); } > "$(GOLD_TRACE_SQL)"
	python3 scripts/run_sql_with_trace.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)" "$(GOLD_TRACE_SQL)" >/dev/null

# Run every docs/function_examples.sql example against the built extension and
# check the duckdb_functions() metadata (description, example, parameter names).
function-examples: $(TEST_BUILD)
	python3 scripts/check_function_examples.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)"

# Check that every documented default (`name := value`) is what the function uses when the argument is left out.
check-function-defaults: $(TEST_BUILD)
	python3 scripts/check_function_defaults.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)"

perf: $(TEST_BUILD)
	{ cat $(GOLD_DATASET_SQL); printf "\n"; cat $(GOLD_TEST_SQL); } > "$(GOLD_TRACE_SQL)"
	python3 scripts/run_sql_with_trace.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)" --profile-output "$(PERF_OUTPUT)" "$(GOLD_TRACE_SQL)"

benchmark: release
	python3 scripts/benchmark_functions.py --duckdb "$(RELEASE_BUILD_DIR)/duckdb" --extension "$(RELEASE_BUILD_DIR)/extension/finance/finance.duckdb_extension" --scale "$(BENCH_SCALE)" --repeats "$(BENCH_REPEATS)" --output "$(BENCH_OUTPUT)"

# Run every SQL block of the README and the documentation pages.
.PHONY: doc-examples
doc-examples: $(TEST_BUILD)
	python3 scripts/check_doc_examples.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)"

# The example with each group of its tests; the groups are independent, so `make -j` runs them side by side.
COVARIANCE_CHECKS := $(addprefix covariance-example-,references_and_edits asset_ids_and_returns weights_and_scale)
.PHONY: covariance-example $(COVARIANCE_CHECKS)
covariance-example: $(COVARIANCE_CHECKS)

$(COVARIANCE_CHECKS): covariance-example-%: $(TEST_BUILD)
	{ cat examples/pairwise_covariance.sql; printf "\n"; cat test/sql/covariance/setup.sql test/sql/covariance/$*.sql; } > "$(COVARIANCE_TRACE_SQL).$*"
	python3 scripts/run_sql_with_trace.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)" "$(COVARIANCE_TRACE_SQL).$*" >/dev/null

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
check-aggregate-numerics: $(TEST_BUILD)
	python3 scripts/verify_aggregate_numerics.py --duckdb "$(DUCKDB)" --extension "$(EXTENSION_PATH)"

check: check-yaml check-docs check-docs-site check-tests check-perf-tests check-function-surface check-function-metadata check-function-catalog check-function-examples check-function-usability check-release-metadata check-sql-runner test check-aggregate-numerics

ci-static: check-yaml check-docs check-docs-site check-tests check-perf-tests check-function-surface check-function-metadata check-function-catalog check-function-examples check-function-usability check-release-metadata check-sql-runner

ci-duckdb-smoke: smoke-quiet

# Longest first, so that parallel runs finish together.
ci-duckdb: gold-quiet covariance-example check-aggregate-numerics doc-examples sqllogictest function-examples check-function-defaults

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
