"""Boot UnrealConsole under each mode, run startup_regression.py, and diff the behaviour against a baseline.

Meant for startup-order changes: capture a baseline from the code before the change, make the change, rebuild,
and compare. Each run gets a fresh throwaway project, so every boot sees the same empty /Game and nothing is
written into the depot.

    python run_startup_regression.py baseline --out D:/tmp/ucreg/base
    (change startup, rebuild)
    python run_startup_regression.py compare --baseline D:/tmp/ucreg/base --out D:/tmp/ucreg/cand

--exe picks the host. It defaults to the monolithic UnrealConsole.exe; pass UnrealEditor-Cmd.exe to boot the editor
with -unrealconsole instead. Compare runs of the same host only.

A boot that dies inside a check is relaunched with that check recorded as "crash" and not rerun, so one crash
doesn't hide every check after it; a crash is then just another result to compare.

The baseline boots every mode more than once (--repeat) and records any check or log line that differs between
those boots as noise, which compare then ignores. Compared per mode:
  - each check's status and value
  - the set of normalized Error/Warning log lines (digits, hex and paths masked) and ensure/fatal markers
  - whether the script reached the end (a crash mid-run shows the check it was in)
  - the exit code of the final boot, so a crash after the last check still shows
Boot phase timings (-profilejson=) are reported side by side, never compared.

Exit code 0 = no differences, 1 = differences, 2 = usage or setup error. Run it with a normal Python 3, not the
engine's.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time

TESTS_DIR = os.path.dirname(os.path.abspath(__file__))
ENGINE_DIR = os.path.normpath(os.path.join(TESTS_DIR, "..", "..", "..", ".."))
DEFAULT_EXE = os.path.join(ENGINE_DIR, "Binaries", "Win64", "UnrealConsole.exe")
SCRIPT = os.path.join(TESTS_DIR, "startup_regression.py")

MODES = {
    "default": [],
}

LOG_LINE = re.compile(r"^(?:\[[^\]]*\]\[\s*\d+\])?(?P<cat>\w+): (?P<verb>Error|Warning): (?P<msg>.*)$")
# A crash past the last check, such as one in ShutdownModule, shows only as an exit request: the editor host exits 0 then.
MARKERS = ("Ensure condition failed", "=== Handled ensure", "Fatal error", "Assertion failed", "Unhandled Exception",
           "FPlatformMisc::RequestExit(1,")


def fwd(path):
    # The PythonScript argument parser processes backslash escapes, so engine-facing paths use forward slashes
    return os.path.abspath(path).replace("\\", "/")


def normalize(message, run_dir):
    message = message.replace(fwd(run_dir), "<RUN>").replace(run_dir, "<RUN>")
    message = re.sub(r"[A-Za-z]:[\\/][^\s'\"]*", "<PATH>", message)
    message = re.sub(r"0x[0-9A-Fa-f]+", "<HEX>", message)
    message = re.sub(r"\d+(\.\d+)?", "#", message)
    return message.strip()


def summarize_log(log_path, run_dir):
    lines, markers = set(), {}
    if not os.path.exists(log_path):
        return {"lines": [], "markers": {}}
    with open(log_path, encoding="utf-8", errors="replace") as f:
        for raw in f:
            raw = raw.rstrip("\n")
            for marker in MARKERS:
                if marker in raw:
                    markers[marker] = markers.get(marker, 0) + 1
            match = LOG_LINE.match(raw)
            if match:
                lines.add(f"{match['cat']}: {match['verb']}: {normalize(match['msg'], run_dir)}")
    return {"lines": sorted(lines), "markers": markers}


def boot(exe, mode, attempt_dir, crashed, extra_args, timeout):
    # A fresh project per attempt, so a relaunch doesn't see what the crashed attempt saved
    shutil.rmtree(attempt_dir, ignore_errors=True)
    project = os.path.join(attempt_dir, "Project")
    os.makedirs(os.path.join(project, "Content"))
    with open(os.path.join(project, "Regression.uproject"), "w", encoding="utf-8") as f:
        json.dump({"FileVersion": 3, "EngineAssociation": "", "Category": "", "Description": ""}, f)

    results_path = os.path.join(attempt_dir, "results.json")
    log_path = os.path.join(attempt_dir, "run.log")
    profile_path = os.path.join(attempt_dir, "profile.json")
    env = dict(os.environ, UC_REGRESSION_OUT=results_path, UC_REGRESSION_SRC=os.path.join(attempt_dir, "Sources"),
               UC_REGRESSION_CRASHED=",".join(crashed))
    host_args = [f"-projectdir={fwd(project)}/"]
    if os.path.basename(exe).lower().startswith("unrealeditor"):
        # The editor host ignores -projectdir and would map /Game to the engine directory
        host_args = [fwd(os.path.join(project, "Regression.uproject")), "-unrealconsole"]
    args = [exe] + host_args + ["-run=PythonScript", f"-Script={fwd(SCRIPT)}",
            f"-abslog={fwd(log_path)}", f"-profilejson={fwd(profile_path)}", "-unattended", "-nosplash",
            "-nopause", "-stdout"] + MODES[mode] + extra_args
    try:
        exit_code = subprocess.run(args, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=timeout).returncode
    except subprocess.TimeoutExpired:
        exit_code = "timeout"

    results = {"complete": False, "current": None, "checks": []}
    if os.path.exists(results_path):
        with open(results_path, encoding="utf-8") as f:
            results = json.load(f)
    profile = None
    if os.path.exists(profile_path):
        with open(profile_path, encoding="utf-8") as f:
            profile = json.load(f)
    return exit_code, results, profile, log_path


def run_mode(exe, mode, out_dir, index, extra_args, timeout):
    run_dir = os.path.join(out_dir, f"{mode}.{index}")
    shutil.rmtree(run_dir, ignore_errors=True)
    started = time.time()
    crashed, lines, markers, first_profile = [], set(), {}, None
    # Ends because every relaunch adds a different check to crashed, and a repeat or a death outside a check stops it.
    attempt = 0
    while True:
        attempt_dir = os.path.join(run_dir, f"attempt{attempt}")
        exit_code, results, profile, log_path = boot(exe, mode, attempt_dir, crashed, extra_args, timeout)
        first_profile = first_profile or profile
        summary = summarize_log(log_path, attempt_dir)
        lines |= set(summary["lines"])
        # Every relaunch reruns the checks before the crash, so summing would count their markers once per attempt.
        for marker, count in summary["markers"].items():
            markers[marker] = max(markers.get(marker, 0), count)
        died_in = results.get("current")
        if results.get("complete") or not died_in or died_in in crashed:
            break
        crashed.append(died_in)
        attempt += 1
    elapsed = time.time() - started

    run = {
        "mode": mode,
        "exit_code": exit_code,
        "seconds": round(elapsed, 1),
        "complete": results.get("complete", False),
        "died_in": None if results.get("complete") else (results.get("current") or "<before the script ran>"),
        "crashed": crashed,
        "checks": {c["name"]: {"status": c["status"], "value": c.get("value")} for c in results.get("checks", [])},
        "failures": {c["name"]: c.get("traceback") for c in results.get("checks", []) if c["status"] == "fail"},
        "log": {"lines": sorted(lines), "markers": markers},
        "phases": [[p["phase"], p["deltaMs"]] for p in (first_profile or {}).get("phases", [])],
    }
    status = "complete" if run["complete"] else f"INCOMPLETE (died in {run['died_in']})"
    if crashed:
        status += f", crashed in {crashed}"
    counts = {}
    for check in run["checks"].values():
        counts[check["status"]] = counts.get(check["status"], 0) + 1
    print(f"  {mode} #{index}: {status}, exit {exit_code}, {elapsed:.0f}s, checks {counts}, "
          f"{len(run['log']['lines'])} distinct warning/error lines, markers {run['log']['markers']}")
    return run


def merge_repeats(runs):
    """Fold repeated boots of one mode into a reference run plus the keys that varied between them."""
    reference = runs[0]
    noise = {"checks": [], "lines": [], "exit_code": False, "markers": False}
    for other in runs[1:]:
        noise["exit_code"] |= reference.get("exit_code") != other.get("exit_code")
        noise["markers"] |= reference["log"]["markers"] != other["log"]["markers"]
        for name in set(reference["checks"]) | set(other["checks"]):
            if reference["checks"].get(name) != other["checks"].get(name):
                noise["checks"].append(name)
        noise["lines"] += sorted(set(reference["log"]["lines"]) ^ set(other["log"]["lines"]))
    reference["noise"] = {"checks": sorted(set(noise["checks"])), "lines": sorted(set(noise["lines"])),
                          "exit_code": noise["exit_code"], "markers": noise["markers"]}
    return reference


def capture(args):
    exe = os.path.abspath(args.exe)
    if not os.path.exists(exe):
        print(f"No executable at {exe}", file=sys.stderr)
        sys.exit(2)
    os.makedirs(args.out, exist_ok=True)
    summary = {"exe": exe, "exe_mtime": os.path.getmtime(exe), "modes": {}}
    for mode in args.modes:
        print(f"{mode}:")
        runs = [run_mode(exe, mode, args.out, i, args.extra, args.timeout) for i in range(args.repeat)]
        summary["modes"][mode] = merge_repeats(runs)
    with open(os.path.join(args.out, "summary.json"), "w", encoding="utf-8") as f:
        json.dump(summary, f, indent=1, sort_keys=True)
    return summary


def compare(baseline, candidate):
    differences = 0
    for mode, cand in candidate["modes"].items():
        base = baseline["modes"].get(mode)
        if base is None:
            print(f"[{mode}] not in baseline, so not compared")
            differences += 1
            continue
        noise = base.get("noise", {"checks": [], "lines": []})
        header_printed = False

        def report(text):
            nonlocal differences, header_printed
            if not header_printed:
                print(f"[{mode}]")
                header_printed = True
            print("  " + text)
            differences += 1

        if base.get("crashed") != cand.get("crashed"):
            report(f"crashes: baseline {base.get('crashed')} -> candidate {cand.get('crashed')}")
        if base["complete"] != cand["complete"] or base["died_in"] != cand["died_in"]:
            report(f"completion: baseline {base['complete']} (died in {base['died_in']}) -> "
                   f"candidate {cand['complete']} (died in {cand['died_in']})")
        if "exit_code" in base and not noise.get("exit_code") and base["exit_code"] != cand.get("exit_code"):
            report(f"exit code: baseline {base['exit_code']} -> candidate {cand.get('exit_code')}")
        for name in sorted(set(base["checks"]) | set(cand["checks"])):
            if name in noise["checks"]:
                continue
            before, after = base["checks"].get(name), cand["checks"].get(name)
            if before != after:
                report(f"check {name}:\n      baseline:  {json.dumps(before)}\n      candidate: {json.dumps(after)}")
                if after and after["status"] == "fail" and cand["failures"].get(name):
                    print("      " + "\n      ".join(cand["failures"][name]))
        base_lines, cand_lines = set(base["log"]["lines"]) - set(noise["lines"]), set(cand["log"]["lines"]) - set(noise["lines"])
        for line in sorted(cand_lines - base_lines):
            report(f"new log line:  {line}")
        for line in sorted(base_lines - cand_lines):
            report(f"gone log line: {line}")
        if not noise.get("markers") and base["log"]["markers"] != cand["log"]["markers"]:
            report(f"markers: {base['log']['markers']} -> {cand['log']['markers']}")

        for run in (base, cand):
            if isinstance(run["phases"], dict):
                run["phases"] = list(run["phases"].items())
        before_ms, after_ms = dict(base["phases"]), dict(cand["phases"])
        timing = [(p, before_ms.get(p), after_ms.get(p)) for p in dict.fromkeys([n for n, _ in base["phases"]] + [n for n, _ in cand["phases"]])]
        if timing:
            print(f"[{mode}] phase deltaMs (baseline -> candidate):")
            for phase, before, after in timing:
                fmt = lambda v: "-" if v is None else f"{v:8.1f}"
                print(f"    {phase:40s} {fmt(before)} -> {fmt(after)}")
    return differences


def positive_int(text):
    value = int(text)
    if value < 1:
        raise argparse.ArgumentTypeError("must be at least 1")
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("baseline", "compare"):
        p = sub.add_parser(name)
        p.add_argument("--out", required=True, help="directory for this capture's runs and summary.json")
        p.add_argument("--exe", default=DEFAULT_EXE)
        p.add_argument("--modes", nargs="+", default=list(MODES), choices=list(MODES))
        p.add_argument("--repeat", type=positive_int, default=2 if name == "baseline" else 1)
        p.add_argument("--timeout", type=int, default=900, help="seconds per boot")
        p.add_argument("--extra", nargs=argparse.REMAINDER, default=[], help="extra arguments for every boot")
        if name == "compare":
            p.add_argument("--baseline", required=True, help="a baseline capture's --out directory")
    args = parser.parse_args()

    if args.command == "baseline":
        capture(args)
        print(f"Baseline written to {os.path.join(args.out, 'summary.json')}")
        return 0

    baseline_path = os.path.join(args.baseline, "summary.json")
    if not os.path.exists(baseline_path):
        print(f"No baseline at {baseline_path}", file=sys.stderr)
        return 2
    with open(baseline_path, encoding="utf-8") as f:
        baseline = json.load(f)
    missing = [mode for mode in args.modes if mode not in baseline["modes"]]
    if missing:
        print(f"Baseline has no {', '.join(missing)} runs; recapture it or pass --modes", file=sys.stderr)
        return 2
    candidate = capture(args)
    differences = compare(baseline, candidate)
    print(f"{differences} difference(s)" if differences else "No behavioural differences")
    return 1 if differences else 0


if __name__ == "__main__":
    sys.exit(main())
