# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Run editor automation tests headless and summarize the result.

Works from any workspace that has this plugin synced: the engine root is found by walking up from this
file, and the host project is the .uproject in the current directory unless --project names one. The
default filter runs the AnimGenOffline tests. Generator plugins built on AnimGenOffline add their own
test prefix to the filter. The empty Entry map avoids loading unrelated project assets.
Each run saves memory.csv, memory.json, and asset-purges.json when diagnostics are present.

    python run_automation_tests.py                                   # every AnimGenOffline test
    python run_automation_tests.py "^Animation.AnimGenOffline.Core.+^MyGenerator"    # this plugin plus a generator plugin
    python run_automation_tests.py "AddCharacter" --rhi              # real RHI instead of -nullrhi
    python run_automation_tests.py --project D:/Work/MyGame/MyGame.uproject

The filter follows the "Automation RunTests" rules: substring match, a leading "^" anchors at the start of the
test name, "$" at the end, and "+" separates several filters. Exit code 0 means every matched test passed, 1
means tests failed, were incomplete, matched no tests, or the editor exited unsuccessfully. Exit code 2
means the run could not start, timed out, or produced no readable report.
"""

import argparse
import csv
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

DEFAULT_FILTER = "^Animation.AnimGenOffline.Core."
REPORT_SUBDIR = Path("Saved") / "Automation" / "AnimGenOfflineTests"

# Each run keeps a full editor log plus a report JSON, so only the most recent runs are retained.
MAX_RETAINED_REPORT_DIRS = 20
REPORT_DIR_PATTERN = re.compile(r"^\d{8}-\d{6}-")


def find_engine_root(start):
    """The directory that contains Engine/Binaries and Engine/Build, searching upward from start."""
    for candidate in [start] + list(start.parents):
        engine_dir = candidate / "Engine"
        if (engine_dir / "Binaries").is_dir() and (engine_dir / "Build").is_dir():
            return candidate
    return None


def find_editor(engine_root):
    system = platform.system()
    if system == "Windows":
        return engine_root / "Engine" / "Binaries" / "Win64" / "UnrealEditor-Cmd.exe"
    if system == "Darwin":
        return engine_root / "Engine" / "Binaries" / "Mac" / "UnrealEditor-Cmd"
    return engine_root / "Engine" / "Binaries" / "Linux" / "UnrealEditor-Cmd"


def find_project(explicit_project):
    """The .uproject to host the run: the explicit one, or the single .uproject in the current directory."""
    if explicit_project:
        return Path(explicit_project).resolve()
    candidates = sorted(Path.cwd().glob("*.uproject"))
    if len(candidates) == 1:
        return candidates[0].resolve()
    return None


def prune_old_report_dirs(report_root, keep_dir=None, max_retained=MAX_RETAINED_REPORT_DIRS):
    """Delete the oldest timestamped report directories until at most max_retained remain, keep_dir included."""
    try:
        candidates = sorted(entry for entry in report_root.iterdir()
                            if entry.is_dir() and REPORT_DIR_PATTERN.match(entry.name) and entry != keep_dir)
    except OSError as error:
        print(f"Could not list old report directories in {report_root}: {error}")
        return

    retained = max_retained - 1 if keep_dir is not None else max_retained
    num_to_remove = max(0, len(candidates) - max(retained, 0))
    for stale_dir in candidates[:num_to_remove]:
        try:
            shutil.rmtree(stale_dir)
        except OSError as error:
            print(f"Could not remove old report directory {stale_dir}: {error}")


def run_editor(editor, uproject, report_dir, test_filter, use_rhi, timeout_seconds,
               editor_args=(), map_path="/Engine/Maps/Entry"):
    log_file = report_dir / "AutomationTests.log"

    command = [
        str(editor),
        str(uproject),
        f"-ExecCmds=Automation RunTests {test_filter}; Quit",
        "-unattended",
        "-nopause",
        "-nosplash",
        "-NoSound",
        f"-abslog={log_file}",
        f"-ReportExportPath={report_dir}",
    ]
    if map_path:
        command.insert(2, map_path)
    command.extend(editor_args)
    if not use_rhi:
        command.append("-nullrhi")

    print(f"Project: {uproject}")
    print(f"Filter:  {test_filter}")
    print(f"Log:     {log_file}")
    print(f"Report:  {report_dir / 'index.json'}")
    print("Running the editor, this takes a few minutes...", flush=True)

    start = time.time()
    try:
        completed = subprocess.run(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=timeout_seconds)
        exit_code = completed.returncode
    except subprocess.TimeoutExpired:
        print(f"The editor did not finish within {timeout_seconds} seconds and was killed.")
        exit_code = None
    print(f"Editor finished in {time.time() - start:.0f} s with exit code {exit_code}.")
    return exit_code, log_file


def print_log_tail(log_file, num_lines=40):
    if not log_file.exists():
        print("No log file was written.")
        return
    lines = log_file.read_text(encoding="utf-8", errors="replace").splitlines()
    print(f"Last {min(num_lines, len(lines))} log lines:")
    for line in lines[-num_lines:]:
        print("  " + line)


def summarize_report(report_dir):
    """Print test outcomes and return True when all passed, or None without a readable JSON report."""
    index_file = report_dir / "index.json"
    if not index_file.exists():
        return None

    try:
        report = json.loads(index_file.read_text(encoding="utf-8-sig"))
    except (OSError, UnicodeError, json.JSONDecodeError) as error:
        print(f"Could not read test report {index_file}: {error}")
        return None
    tests = report.get("tests", [])
    succeeded = report.get("succeeded", 0) + report.get("succeededWithWarnings", 0)
    failed = report.get("failed", 0)
    not_run = report.get("notRun", 0) + report.get("inProcess", 0)

    print()
    print(f"Tests: {len(tests)}  passed: {succeeded}  failed: {failed}  not run: {not_run}")
    for test in tests:
        state = test.get("state", "Unknown")
        name = test.get("fullTestPath") or test.get("testDisplayName", "?")
        print(f"  [{state}] {name}")
        if state == "Success":
            continue
        for entry in test.get("entries", []):
            event = entry.get("event", {})
            event_type = event.get("type", "")
            if event_type not in ("Error", "Warning"):
                continue
            location = ""
            if entry.get("filename"):
                location = f"  ({entry['filename']}:{entry.get('lineNumber', 0)})"
            print(f"      {event_type}: {event.get('message', '')}{location}")

    if not tests:
        if succeeded or failed or not_run:
            print(f"The report counts {succeeded + failed + not_run} tests but lists none, so the report cannot be trusted.")
        else:
            print("The filter matched no tests.")
        return False

    # The per-test states are the authoritative signal. The top-level counters are cross-checked against them
    # so that a renamed or dropped counter cannot turn a run with failing tests into a pass.
    unsuccessful_states = sorted({test.get("state", "Unknown") for test in tests if test.get("state") != "Success"})
    failure_reasons = []
    if failed:
        failure_reasons.append(f"the report counts {failed} failed")
    if not_run:
        failure_reasons.append(f"the report counts {not_run} not run or still in process")
    if unsuccessful_states:
        failure_reasons.append(f"tests report the states {', '.join(unsuccessful_states)}")
    if failure_reasons:
        print("Failing signals: " + "; ".join(failure_reasons) + ".")
        return False
    return True


def write_memory_report(log_file, report_dir):
    """Save per-test process memory and rank retained growth from the editor log."""
    if not log_file.exists():
        return []
    measurements = {}
    asset_purges = []
    cleanup_totals = {}
    current_test = None
    occurrences = {}
    previous_after = None
    for line in log_file.read_text(encoding="utf-8", errors="replace").splitlines():
        purge = re.search(r"(?:^|LogAnimGenOffline: Display: )Test asset purge: Path=\{([^}]+)\} (.*)", line)
        if purge:
            values = dict(re.findall(r"([A-Za-z]+)=(-?\d+(?:\.\d+)?)", purge.group(2)))
            required = ("PrivateBeforeMiB", "PrivateAfterMiB", "ObjectsBefore", "ObjectsAfter", "CleanupSeconds")
            if all(key in values for key in required):
                asset_purges.append({"before_test": purge.group(1),
                                     **{key: float(values[key]) for key in required}})
            continue
        started = re.search(r"Test Started\. Name=\{[^}]+\} Path=\{([^}]+)\}", line)
        if started:
            current_test = started.group(1)
            occurrences[current_test] = occurrences.get(current_test, 0) + 1
        named = re.search(r"Test memory: Path=\{([^}]+)\} (.*)", line)
        if named:
            values = dict(re.findall(r"([A-Za-z]+)=(-?\d+(?:\.\d+)?)", named.group(2)))
            required = ("PhysicalStartMiB", "PhysicalBeforeCleanupMiB", "PhysicalAfterMiB",
                        "PrivateStartMiB", "PrivateBeforeCleanupMiB", "PrivateAfterMiB",
                        "PrivateGrowthMiB")
            if all(key in values for key in required):
                row = {"test": named.group(1), "run": occurrences.get(named.group(1), 1),
                       "measurement": "start_end"}
                row.update({key: float(values[key]) for key in required})
                measurement_key = (named.group(1), row["run"])
                for key in ("ObjectsStart", "ObjectsBeforeCleanup", "ObjectsAfter"):
                    if key in values:
                        row[key] = int(values[key])
                if "CleanupSeconds" in values:
                    cleanup_totals[measurement_key] = (
                        cleanup_totals.get(measurement_key, 0.0) + float(values["CleanupSeconds"])
                    )
                    row["CleanupSeconds"] = cleanup_totals[measurement_key]
                measurements[measurement_key] = row
            continue
        legacy = re.search(r"Test memory cleanup: (\d+(?:\.\d+)?) MiB before, "
                           r"(\d+(?:\.\d+)?) MiB after\.", line)
        if legacy and current_test:
            before, after = map(float, legacy.groups())
            measurements[(current_test, occurrences[current_test])] = {
                "test": current_test,
                "run": occurrences[current_test],
                "measurement": "cleanup_boundaries",
                "PhysicalBeforeCleanupMiB": before,
                "PhysicalAfterMiB": after,
                "PhysicalGrowthMiB": round(after - previous_after, 1) if previous_after is not None else None,
            }
            previous_after = after
    if asset_purges:
        try:
            (report_dir / "asset-purges.json").write_text(json.dumps(asset_purges, indent=2), encoding="utf-8")
        except OSError as error:
            print(f"Could not save asset purge report: {error}")
    rows = list(measurements.values())
    if not rows:
        return rows
    fields = list(dict.fromkeys(key for row in rows for key in row))
    try:
        (report_dir / "memory.json").write_text(json.dumps(rows, indent=2), encoding="utf-8")
        with (report_dir / "memory.csv").open("w", encoding="utf-8", newline="") as output:
            writer = csv.DictWriter(output, fieldnames=fields)
            writer.writeheader()
            writer.writerows(rows)
    except OSError as error:
        print(f"Could not save memory report: {error}")
        return rows
    print(f"Memory:  {report_dir / 'memory.csv'} ({len(rows)} test executions)")
    ranked = sorted(rows, key=lambda row: row.get("PrivateGrowthMiB", row.get("PhysicalGrowthMiB")) or 0,
                    reverse=True)
    for row in ranked[:10]:
        field = "PrivateGrowthMiB" if "PrivateGrowthMiB" in row else "PhysicalGrowthMiB"
        growth = row.get(field)
        if growth is not None:
            print(f"  {growth:+.1f} MiB {field}: {row['test']} (run {row['run']})")
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("filter", nargs="?", default=DEFAULT_FILTER, help="Automation RunTests filter")
    parser.add_argument("--project", help=".uproject to host the run, defaults to the one in the current directory")
    parser.add_argument("--rhi", action="store_true", help="run with a real RHI instead of -nullrhi")
    parser.add_argument("--map", default="/Engine/Maps/Entry",
                        help="startup map; an empty value uses the project default")
    parser.add_argument("--timeout", type=int, default=3600, help="seconds before the editor is killed")
    parser.add_argument("--editor-arg", action="append", default=[], help="extra editor argument, repeat as needed")
    args = parser.parse_args()

    engine_root = find_engine_root(Path(__file__).resolve().parent)
    if not engine_root:
        print("No engine root with Engine/Binaries and Engine/Build above this script.")
        return 2
    editor = find_editor(engine_root)
    if not editor.exists():
        print(f"Missing editor binary {editor}. Build the editor target first.")
        return 2
    uproject = find_project(args.project)
    if not uproject or not uproject.exists():
        print("Could not select an existing .uproject. Run from a directory with exactly one project or pass --project <path>.")
        return 2

    try:
        report_root = uproject.parent / REPORT_SUBDIR
        report_root.mkdir(parents=True, exist_ok=True)
        report_dir = Path(tempfile.mkdtemp(prefix=time.strftime("%Y%m%d-%H%M%S-"), dir=report_root))
        prune_old_report_dirs(report_root, report_dir)
        exit_code, log_file = run_editor(editor, uproject, report_dir, args.filter, args.rhi, args.timeout, args.editor_arg, args.map)
    except OSError as error:
        print(f"Could not start the test run: {error}")
        return 2
    write_memory_report(log_file, report_dir)
    all_passed = summarize_report(report_dir)
    if exit_code is None:
        print("RESULT: TIMED OUT. The editor was killed before the run completed.")
        print_log_tail(log_file)
        return 2
    if all_passed is None:
        print("The editor wrote no readable test report.")
        print_log_tail(log_file)
        return 2

    print()
    if all_passed and exit_code == 0:
        print("RESULT: PASSED")
        return 0
    if all_passed:
        print(f"RESULT: PASSED, but the editor exited with code {exit_code}. Check the log for a crash on shutdown.")
        print_log_tail(log_file, 20)
        return 1
    print("RESULT: FAILED")
    return 1


if __name__ == "__main__":
    sys.exit(main())
