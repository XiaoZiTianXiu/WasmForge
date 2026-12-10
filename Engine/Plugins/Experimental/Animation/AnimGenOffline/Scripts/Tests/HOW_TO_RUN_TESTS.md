# Automation runner and fake worker regression tests

`test_run_automation_tests.py` contains 21 standard-library tests: 13 runner unit tests, three subprocess
integration tests, and five fake-worker unit tests. Use Python 3.11 or newer for `unittest.TestCase.enterContext`.
The engine-bundled Python is sufficient. No Unreal Editor build, model weights, GPU, network, or extra packages are needed.

## Run

From any directory, adjust the workspace path and run:

```powershell
$WorkspaceRoot = 'D:/Path/To/Workspace'
$Tests = "$WorkspaceRoot/Engine/Plugins/Experimental/Animation/AnimGenOffline/Scripts/Tests"
$Python = "$WorkspaceRoot/Engine/Binaries/ThirdParty/Python3/3.13/Win64/python.exe"
& $Python -B -m unittest discover -s $Tests -p test_run_automation_tests.py -v
```

Remove `-v` for compact output. To select a class or individual case, run from the test directory:

```powershell
Push-Location $Tests
try
{
    & $Python -B -m unittest -v test_run_automation_tests.SubprocessReportHandlingTests test_run_automation_tests.SubprocessTimeoutTests
    & $Python -B -m unittest -v test_run_automation_tests.TimeoutAndProjectSelectionTests.test_timeout_never_reports_passed
    & $Python -B -m unittest -v test_run_automation_tests.WorkerCancellationAndShutdownTests
}
finally
{
    Pop-Location
}
```

## Coverage

| Test class | Cases | Checks |
| --- | ---: | --- |
| `ReportReadingAndRunStartupTests` | 7 | Missing, malformed, unreadable, and invalid-encoding reports, valid outcomes, startup errors, and unique same-second report directories |
| `SubprocessReportHandlingTests` | 2 | A real subprocess writing truncated JSON and preservation of reports from same-second runs |
| `TimeoutAndProjectSelectionTests` | 2 | Timeouts never reported as passing, even with a passing report, and ambiguous project selection diagnostics |
| `MemoryReportTests` | 4 | Valid memory measurements, optional fields, and missing or incomplete measurements |
| `SubprocessTimeoutTests` | 1 | A subprocess that writes a passing report and then exceeds the runner timeout returns exit code 2 |
| `WorkerCancellationAndShutdownTests` | 5 | Explicit cancellation, shutdown during cancellation, cancellation deadlines, inactivity deadlines, and orderly shutdown |

The subprocess cases launch a tiny local Python script instead of Unreal Editor. The timeout case kills that
subprocess after one second. Fake-worker tests use a controlled clock and mocked transport buffers, so they
neither wait for the 120-second worker deadlines nor import NumPy or LearningCore. Temporary files are cleaned up.

These are local developer checks. No plugin PR-gating or nightly CI job or source coverage collector is configured.
`unittest` prints the pass/fail summary and returns a nonzero exit code on failure.

For editor suites, runner options, and editor exit codes, see the
[AnimGenOffline editor testing guide](../../Source/AnimGenOffline/Private/Tests/HOW_TO_RUN_TESTS.md).
Concrete worker startup tests live in each generator plugin. Shared runner tests use only the local deterministic worker fixture.
