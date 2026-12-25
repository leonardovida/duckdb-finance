import tempfile
import unittest
from pathlib import Path
from subprocess import CompletedProcess
from unittest.mock import patch

from run_sqllogictest import BATCH_MARKER, Record, batch_problem, can_share_session, parse, run, run_batch


def parse_text(text: str):
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "case.test"
        path.write_text(text)
        return parse(path)


class SqlLogicTestParsingTests(unittest.TestCase):
    def test_records_and_expected_output(self):
        records = parse_text(
            "require finance\n\n"
            "statement ok\nLOAD finance\n\n"
            "# comment\n"
            "statement error\nSELECT fin_mid(1.0)\n----\nNo function matches\n\n"
            "query IR rowsort\nSELECT 1,\n  2.0\n----\n1\t2.0\n0\t1.0\n"
        )
        self.assertEqual([record.kind for record in records], ["ok", "error", "query"])
        self.assertEqual(records[0].sql, "LOAD finance")
        self.assertEqual(records[1].expected, ["No function matches"])
        self.assertEqual(records[2].sql, "SELECT 1,\n  2.0")
        self.assertEqual(records[2].expected, ["1\t2.0", "0\t1.0"])
        self.assertEqual(records[2].sort, "rowsort")
        self.assertEqual(records[2].line, 12)
        self.assertEqual(records[2].columns, 2)

    def test_unsupported_records_are_rejected(self):
        for text in ("query I valuesort\nSELECT 1\n----\n1\n", "loop i 0 2\n", "statement ok\nSELECT 1\n----\n1\n"):
            with self.subTest(text=text), self.assertRaises(ValueError):
                parse_text(text)


class SqlLogicTestExecutionTests(unittest.TestCase):
    @patch("run_sqllogictest.subprocess.run")
    def test_expected_error_requires_a_loaded_extension_and_normal_exit(self, execute):
        record = Record(7, "error", "SELECT error('expected')", ["expected"])
        execute.return_value = CompletedProcess([], 1, "", "expected")
        self.assertIn("could not load", run("duckdb", "missing", record))
        execute.return_value = CompletedProcess([], -11, "finance_ready\n", "expected")
        self.assertIn("status -11", run("duckdb", "finance", record))
        execute.return_value = CompletedProcess([], 1, "finance_ready\n", "expected")
        self.assertIsNone(run("duckdb", "finance", record))

    @patch("run_sqllogictest.subprocess.run")
    def test_query_preserves_first_row_after_load_marker(self, execute):
        execute.return_value = CompletedProcess([], 0, "finance_ready\n42\n", "")
        self.assertIsNone(run("duckdb", "finance", Record(1, "query", "SELECT 42", ["42"], columns=1)))
        self.assertIn("-init", execute.call_args.args[0])


class SqlLogicTestBatchTests(unittest.TestCase):
    records = [
        Record(1, "error", "SELECT bad()", ["bad does not exist"]),
        Record(5, "query", "SELECT 42", ["42"], columns=1),
        Record(9, "error", "SELECT worse()", ["worse does not exist"]),
    ]
    stdout = f"{BATCH_MARKER}\n{BATCH_MARKER}\n42\n{BATCH_MARKER}\n"
    stderr = "Catalog Error: bad does not exist\nLINE 1\nCatalog Error: worse does not exist\n"

    def problem(self, code=1, stdout=stdout, stderr=stderr):
        with patch("run_sqllogictest.subprocess.run", return_value=CompletedProcess([], code, stdout, stderr)):
            return batch_problem("duckdb", "finance", self.records)

    def test_only_the_exact_outcome_passes(self):
        self.assertIsNone(self.problem())
        self.assertIn("status -11", self.problem(code=-11))
        self.assertIn("incomplete", self.problem(stdout=f"{BATCH_MARKER}\n"))
        self.assertIn("expected 2 errors, got 1", self.problem(stderr="Catalog Error: bad does not exist\n"))
        self.assertIn("line 1", self.problem(stderr=self.stderr.replace("bad", "other")))
        self.assertIn("line 5", self.problem(stdout=self.stdout.replace("42", "43")))
        self.assertIn("expected 2 errors", self.problem(stderr="==1==ERROR: AddressSanitizer\n" + self.stderr))

    @patch("run_sqllogictest.run", return_value=None)
    @patch("run_sqllogictest.batch_problem", return_value="crashed")
    def test_a_failed_batch_fails_even_if_each_record_passes_alone(self, _batch, _run):
        results = run_batch("duckdb", "finance", self.records)
        self.assertEqual(len(results), 3)
        self.assertIn("crashed", results[0])

    def test_only_single_queries_share_a_session(self):
        self.assertTrue(can_share_session(self.records[0]))
        self.assertFalse(can_share_session(Record(1, "ok", "SELECT 1")))
        self.assertFalse(can_share_session(Record(1, "error", "CREATE TABLE t (i INT)")))
        self.assertFalse(can_share_session(Record(1, "error", "SELECT 1; SELECT bad()")))


if __name__ == "__main__":
    unittest.main()
