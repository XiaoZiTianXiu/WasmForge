# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import contextlib
import importlib.util
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

SPEC = importlib.util.spec_from_file_location("run_automation_tests", Path(__file__).resolve().parents[1] / "run_automation_tests.py")
runner = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(runner)



class RunnerTestFixture(unittest.TestCase):
    def setUp(self):
        self.temporary_directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary_directory.cleanup)
        self.root = Path(self.temporary_directory.name)
        self.project = self.root / "Test.uproject"
        self.project.write_text("{}", encoding="utf-8")
        self.output = io.StringIO()
        self.enterContext(contextlib.redirect_stdout(self.output))

    def run_main(self, extra_arguments=()):
        with patch.object(runner, "find_engine_root", return_value=self.root), \
                patch.object(runner, "find_editor", return_value=Path(sys.executable)), \
                patch.object(runner, "find_project", return_value=self.project), \
                patch.object(sys, "argv", ["run_automation_tests.py", *extra_arguments]):
            return runner.main()


class ReportReadingAndRunStartupTests(RunnerTestFixture):
    def test_default_filter_targets_core_tests(self):
        log_file = self.root / "AutomationTests.log"
        with patch.object(runner, "run_editor", return_value=(0, log_file)) as run_editor, \
                patch.object(runner, "summarize_report", return_value=True):
            self.assertEqual(self.run_main(), 0)
        self.assertEqual(run_editor.call_args.args[3], "^Animation.AnimGenOffline.Core.")

    # 1. Read an empty report directory.
    # 2. Verify that the missing report returns no result.
    def test_missing_report_is_unavailable(self):
        self.assertIsNone(runner.summarize_report(self.root))

    # 1. Write incomplete report JSON and summarize it.
    # 2. Verify an unavailable result and a readable report error.
    def test_truncated_report_is_unavailable(self):
        (self.root / "index.json").write_text('{"tests": [', encoding="utf-8")
        self.assertIsNone(runner.summarize_report(self.root))
        self.assertIn("Could not read test report", self.output.getvalue())

    # 1. Write invalid UTF-8 bytes as the report.
    # 2. Verify that decoding failure returns no result.
    def test_invalid_encoding_is_unavailable(self):
        (self.root / "index.json").write_bytes(b"\xff")
        self.assertIsNone(runner.summarize_report(self.root))

    # 1. Create a directory where index.json should be.
    # 2. Verify that the unreadable report returns no result.
    def test_unreadable_report_is_unavailable(self):
        (self.root / "index.json").mkdir()
        self.assertIsNone(runner.summarize_report(self.root))

    # 1. Write success and failure reports with a UTF-8 BOM.
    # 2. Verify that summarization preserves each result.
    def test_valid_reports_preserve_results(self):
        for state, expected in (("Success", True), ("Fail", False)):
            with self.subTest(state=state):
                report = {"tests": [{"state": state, "fullTestPath": "Example"}],
                          "succeeded": int(expected), "failed": int(not expected)}
                (self.root / "index.json").write_text(json.dumps(report), encoding="utf-8-sig")
                self.assertEqual(runner.summarize_report(self.root), expected)

    # 1. Force report-directory creation to raise PermissionError.
    # 2. Verify exit code 2 and a startup diagnostic.
    def test_unwritable_report_root_returns_run_error(self):
        with patch.object(runner.tempfile, "mkdtemp", side_effect=PermissionError("denied")):
            self.assertEqual(self.run_main(), 2)
        self.assertIn("Could not start the test run", self.output.getvalue())

    # 1. Force subprocess launch to raise OSError.
    # 2. Verify that the runner returns error code 2.
    def test_process_launch_failure_returns_run_error(self):
        with patch.object(runner.subprocess, "run", side_effect=OSError("launch failed")):
            self.assertEqual(self.run_main(), 2)


class RunnerIntegrationFixture(RunnerTestFixture):
    def setUp(self):
        super().setUp()
        self.project = self.root / "fake_editor.py"
        self.project.write_text(
            "import sys\nfrom pathlib import Path\n"
            "report_dir = Path(next(value.split('=', 1)[1] for value in sys.argv if value.startswith('-ReportExportPath=')))\n"
            "payload = next(value.split('=', 1)[1] for value in sys.argv if value.startswith('-FakeReport='))\n"
            "(report_dir / 'index.json').write_text(payload, encoding='utf-8')\n",
            encoding="utf-8")


class SubprocessReportHandlingTests(RunnerIntegrationFixture):
    # 1. Run the fake editor with truncated report JSON.
    # 2. Verify exit code 2 and a missing-readable-report diagnostic.
    def test_subprocess_with_truncated_report_returns_run_error(self):
        self.assertEqual(self.run_main(["--editor-arg=-FakeReport={"]), 2)
        self.assertIn("no readable test report", self.output.getvalue())

    # 1. Freeze the timestamp and launch two fake editor subprocesses.
    # 2. Verify that both succeed and retain separate readable reports.
    def test_same_second_subprocess_runs_preserve_both_reports(self):
        payload = json.dumps({"tests": [{"state": "Success"}], "succeeded": 1})
        with patch.object(runner.time, "strftime", return_value="20260907-120000-"):
            self.assertEqual(self.run_main([f"--editor-arg=-FakeReport={payload}"]), 0)
            self.assertEqual(self.run_main([f"--editor-arg=-FakeReport={payload}"]), 0)
        reports = list((self.root / runner.REPORT_SUBDIR).glob("*/index.json"))
        self.assertEqual(len(reports), 2)
        for report in reports:
            self.assertEqual(json.loads(report.read_text(encoding="utf-8"))["succeeded"], 1)


class TimeoutAndProjectSelectionTests(RunnerTestFixture):
    # 1. Simulate a timeout with no report and with a passing report.
    # 2. Verify error code 2 and a timeout message without a pass or shutdown-crash result.
    def test_timeout_never_reports_passed(self):
        for report in (None, {"tests": [{"state": "Success"}], "succeeded": 1}):
            with self.subTest(report=report):
                self.output.seek(0)
                self.output.truncate()

                def time_out(editor, project, report_dir, *arguments):
                    if report is not None:
                        (report_dir / "index.json").write_text(json.dumps(report), encoding="utf-8")
                    return None, report_dir / "AutomationTests.log"

                with patch.object(runner, "run_editor", side_effect=time_out):
                    self.assertEqual(self.run_main(), 2)
                self.assertIn("RESULT: TIMED OUT", self.output.getvalue())
                self.assertNotIn("RESULT: PASSED", self.output.getvalue())
                self.assertNotIn("crash on shutdown", self.output.getvalue())

    # 1. Place two project files in the discovery directory.
    # 2. Verify that discovery and the runner require explicit selection.
    def test_multiple_projects_request_explicit_selection(self):
        (self.root / "Other.uproject").write_text("{}", encoding="utf-8")
        with patch.object(Path, "cwd", return_value=self.root):
            self.assertIsNone(runner.find_project(None))
        self.project = None
        self.assertEqual(self.run_main(), 2)
        self.assertIn("exactly one project", self.output.getvalue())
        self.assertNotIn("No .uproject found", self.output.getvalue())


class SubprocessTimeoutTests(RunnerIntegrationFixture):
    # 1. Make the fake editor write a passing report and then sleep past its timeout.
    # 2. Verify error code 2 and a timeout result while preserving the report.
    def test_timeout_after_passing_report_is_a_run_error(self):
        with self.project.open("a", encoding="utf-8") as editor_file:
            editor_file.write("import time\ntime.sleep(10)\n")
        payload = json.dumps({"tests": [{"state": "Success"}], "succeeded": 1})
        self.assertEqual(self.run_main([f"--editor-arg=-FakeReport={payload}", "--timeout=1"]), 2)
        self.assertIn("RESULT: TIMED OUT", self.output.getvalue())
        self.assertNotIn("RESULT: PASSED", self.output.getvalue())
        reports = list((self.root / runner.REPORT_SUBDIR).glob("*/index.json"))
        self.assertEqual(len(reports), 1)
        self.assertEqual(json.loads(reports[0].read_text(encoding="utf-8"))["succeeded"], 1)


class MemoryReportTests(RunnerTestFixture):
    def test_named_memory_reports_keep_final_cleanup_and_negative_growth(self):
        log = self.root / "AutomationTests.log"
        measurements = (
            "PhysicalStartMiB=100 PhysicalBeforeCleanupMiB=140 PhysicalAfterMiB=110 "
            "PrivateStartMiB=200 PrivateBeforeCleanupMiB=250 PrivateAfterMiB=210 PrivateGrowthMiB=10 "
            "ObjectsStart=50 ObjectsBeforeCleanup=70 ObjectsAfter=51 CleanupSeconds=0.125"
        )
        log.write_text("Test asset purge: Path={Example} PrivateBeforeMiB=300 PrivateAfterMiB=200 "
                       "ObjectsBefore=90 ObjectsAfter=50 CleanupSeconds=0.5\n"
                       "Test memory: Path={Example} " + measurements + "\n"
                       "Test memory: Path={Example} " + measurements.replace("PrivateGrowthMiB=10", "PrivateGrowthMiB=-5"),
                       encoding="utf-8")
        rows = runner.write_memory_report(log, self.root)
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["PrivateGrowthMiB"], -5)
        self.assertEqual(rows[0]["ObjectsStart"], 50)
        self.assertEqual(rows[0]["ObjectsBeforeCleanup"], 70)
        self.assertEqual(rows[0]["ObjectsAfter"], 51)
        self.assertAlmostEqual(rows[0]["CleanupSeconds"], 0.25)
        purges = json.loads((self.root / "asset-purges.json").read_text(encoding="utf-8"))
        self.assertEqual(len(purges), 1)
        self.assertEqual(purges[0]["before_test"], "Example")
        self.assertEqual(purges[0]["ObjectsAfter"], 50)
        self.assertEqual(purges[0]["CleanupSeconds"], 0.5)
        self.assertEqual(json.loads((self.root / "memory.json").read_text(encoding="utf-8")), rows)
        self.assertIn("Example", (self.root / "memory.csv").read_text(encoding="utf-8"))

    def test_repeated_test_passes_are_reported_separately(self):
        log = self.root / "AutomationTests.log"
        log.write_text("Test Started. Name={Example} Path={Example}\n"
                       "Test memory cleanup: 100 MiB before, 90 MiB after.\n"
                       "Test Started. Name={Example} Path={Example}\n"
                       "Test memory cleanup: 120 MiB before, 110 MiB after.\n", encoding="utf-8")
        rows = runner.write_memory_report(log, self.root)
        self.assertEqual([row["run"] for row in rows], [1, 2])
        self.assertEqual(rows[1]["PhysicalGrowthMiB"], 20)

    def test_legacy_cleanup_boundaries_report_physical_growth(self):
        log = self.root / "AutomationTests.log"
        log.write_text("Test Started. Name={First} Path={First}\n"
                       "Test memory cleanup: 100 MiB before, 90 MiB after.\n"
                       "Test Started. Name={Second} Path={Second}\n"
                       "Test memory cleanup: 120 MiB before, 110 MiB after.\n", encoding="utf-8")
        rows = runner.write_memory_report(log, self.root)
        self.assertIsNone(rows[0]["PhysicalGrowthMiB"])
        self.assertEqual(rows[1]["PhysicalGrowthMiB"], 20)
        self.assertNotIn("PrivateGrowthMiB", rows[1])

    def test_missing_or_incomplete_memory_log_does_not_invent_measurements(self):
        log = self.root / "AutomationTests.log"
        self.assertEqual(runner.write_memory_report(log, self.root), [])
        log.write_text("Test memory: Path={Example} PrivateGrowthMiB=9", encoding="utf-8")
        self.assertEqual(runner.write_memory_report(log, self.root), [])
        self.assertFalse((self.root / "memory.json").exists())


class WorkerCancellationAndShutdownTests(RunnerTestFixture):
    def run_worker(self, reason, has_request=True):
        spec = importlib.util.spec_from_file_location("test_worker", Path(__file__).with_name("animgenoffline_test_worker.py"))
        worker = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(worker)
        control = [0] * 16
        control[worker.CTRL_REQUEST_ID] = int(has_request)
        control[worker.CTRL_STATUS] = worker.STATUS_RUNNING
        control[worker.CTRL_EXIT] = int(reason == "already_shutdown")
        elapsed = 0.0

        def sleep(interval):
            nonlocal elapsed
            if control[worker.CTRL_STATUS] == worker.STATUS_CANCELLED or reason == "shutdown":
                control[worker.CTRL_EXIT] = 1
            elif reason == "cancel":
                control[worker.CTRL_CANCEL] = 1
            else:
                elapsed += 121.0

        handles = [SimpleNamespace(buf=bytearray(), close=Mock()) for unused in range(4)]
        numpy = SimpleNamespace(int32="int32", float32="float32", uint8="uint8",
                                dtype=Mock(return_value=SimpleNamespace(itemsize=4)),
                                ndarray=Mock(side_effect=[control, [], [], []]))
        shared_memory = SimpleNamespace(SharedMemory=Mock(side_effect=handles))
        config = {"LearningCorePythonPath": str(self.root), "ControlGuid": "control", "ControlNum": 16,
                  "OutPosGuid": "positions", "OutRotGuid": "rotations", "OutContactGuid": "contacts",
                  "MaxFrames": 1, "MaxBones": 1, "MaxContactPoints": 1,
                  "RequestJsonPath": str(self.root / "request.json")}
        config_path = self.root / "config.json"
        config_path.write_text(json.dumps(config), encoding="utf-8")
        (self.root / "request.json").write_text('{"test_mode": "cancel"}', encoding="utf-8")
        with patch.dict(sys.modules, {"numpy": numpy, "learning_core.communicators.shared_memory": shared_memory}), \
                patch.object(worker, "time", SimpleNamespace(monotonic=lambda: elapsed, sleep=sleep)), \
                patch.object(worker, "sys", SimpleNamespace(argv=["worker", str(config_path)], path=list(sys.path), stderr=self.output)):
            result = worker.main()
        for handle in handles:
            handle.close.assert_called_once()
        self.assertEqual(control[worker.CTRL_WORKER_STARTED], int(has_request))
        return result, control[worker.CTRL_STATUS]

    # 1. Run the fake worker with an explicit cancellation request.
    # 2. Verify successful shutdown and the canceled protocol status.
    def test_only_explicit_cancellation_publishes_cancelled(self):
        self.assertEqual(self.run_worker("cancel"), (0, 4))

    # 1. Shut down the fake worker while it waits for cancellation.
    # 2. Verify successful exit without publishing canceled status.
    def test_shutdown_during_cancel_wait_is_not_cancellation(self):
        self.assertEqual(self.run_worker("shutdown"), (0, 1))

    # 1. Let the fake worker's cancellation wait expire.
    # 2. Verify failure exit, unchanged non-canceled status, and a timeout diagnostic.
    def test_cancel_wait_deadline_is_a_failure(self):
        self.assertEqual(self.run_worker("timeout"), (1, 1))
        self.assertIn("timed out waiting for cancellation", self.output.getvalue())

    # 1. Start the fake worker without a request and expire its inactivity deadline.
    # 2. Verify failure exit and an inactivity diagnostic without canceled status.
    def test_inactivity_deadline_is_a_failure(self):
        self.assertEqual(self.run_worker("timeout", has_request=False), (1, 1))
        self.assertIn("inactivity deadline expired", self.output.getvalue())

    # 1. Start the fake worker with shutdown already requested and no pending work.
    # 2. Verify successful exit without canceled status.
    def test_orderly_shutdown_succeeds(self):
        self.assertEqual(self.run_worker("already_shutdown", has_request=False), (0, 1))


if __name__ == "__main__":
    unittest.main()
