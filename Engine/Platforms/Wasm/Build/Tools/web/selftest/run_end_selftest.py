"""Self-test of how run_page.py ends a run (no engine, no wasm, no GPU): a fake page (run_end/index.html, driven by its
?plan=) whose main thread is busy or hung at chosen times, served over HTTP on 127.0.0.1, run by run_page.py in headless
Chrome with --disable-gpu (or headed with --headed). Each case checks run_page.py's exit code and its result.json:

  - a run times out (124) only when its deadline came before its earliest end (a DONE, an abort, a renderer crash, a stop
    instant or a stop=1 step's due time), whatever pass of the run loop sees it;
  - no input step starts after the run's end (a reload or a checked probe due in the pass that sees a DONE);
  - a hang after the run ended reads as a hang (126, "stalled: the harness hung after the run ended (...)"), not as a
    timeout; a watchdog that fires before any end still reads 124;
  - one writer for the last files: with the watchdog's kill made as slow as on Windows (slow-kill-*: the test wraps
    kill_profile_processes), the main thread unblocked by the kill writes nothing, so result.json matches the exit code;
  - Ctrl+C (Linux and macOS: SIGINT to run_page.py's process group, in its own session) ends the run's Chrome and exits 130,
    or 124 when the run had already timed out.

  python run_end_selftest.py [--run-page <run_page.py>] [--out <dir>] [--headed] [--only <case,...>] [--jobs <n>]

Exit 0 when every case passes. The watchdog cases take about 70 s each (the run's timeout plus 60 s); cases run in
parallel (--jobs, default 6). Needs Python 3.10+, Playwright and Chrome (requirements.txt).
"""

from __future__ import annotations

import argparse
import concurrent.futures
import http.server
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
PAGE_DIR = HERE / "run_end"

# name: (page plan, run_page.py arguments, expected exit code, checks on result.json, what it guards)
# Plans: seconds after the page's script starts (about 0.3 s after run_page.py's clock starts); busy<s> keeps the main
# thread busy, hang for good; a key= step on a busy page blocks the step loop until the page takes the key.
CASES = {
    "done": ("0.3:ready;1:done0", ["--timeout", "20"], 0, {"timed_out": False}, "a plain DONE 0 passes"),
    "done-then-hang": ("0.3:ready;0.6:done0;0.65:hang", ["--timeout", "8"], 126,
                       {"timed_out": False, "stalled": "the harness hung after the run ended (run ended by DONE)"},
                       "DONE 0, then the page's main thread busy for good: the harness hangs after the run ended"),
    "done-in-blocked-step": ("0.2:wdone0@4.8;0.3:ready;0.5:hang", ["--timeout", "8", "--input", "1:key=a"], 126,
                             {"timed_out": False, "stalled": "(run ended by DONE)"},
                             "a worker's DONE 0 before the deadline while a step is blocked for good: the watchdog sees the end"),
    "watchdog-before-end": ("0.3:ready;0.5:hang", ["--timeout", "8", "--input", "1:key=a"], 124,
                            {"timed_out": True, "stalled": None},
                            "a step blocked in a call with no time limit before any end: still a timeout"),
    "done-before-deadline-late-pass": ("0.2:wdone0@4.8;0.3:ready;0.5:busy9", ["--timeout", "8", "--input", "1:shot=early"],
                                       0, {"timed_out": False, "exit": 0},
                                       "a DONE 0 before the deadline seen in the pass where the deadline passes"),
    "stop-after-ready-past-deadline": ("0.3:ready;0.8:busy11.5", ["--timeout", "8", "--stop-after-ready", "10",
                                       "--input-anchor", "READY", "--input", "1:shot=early"], 124,
                                       {"timed_out": True, "stopped": False},
                                       "a --stop-after-ready instant after the deadline, seen after a long page call"),
    "stop-step-past-deadline": ("0.3:ready;0.5:busy11.5", ["--timeout", "8", "--input", "1:key=a;9:stop=1"], 124,
                                {"timed_out": True, "stopped": False},
                                "a stop=1 step due after the deadline that the step loop still reaches"),
    "stop-step-before-deadline": ("0.3:ready;0.5:busy11.5", ["--timeout", "8", "--input", "1:key=a;6:stop=1"], 0,
                                  {"timed_out": False, "stopped": True},
                                  "a stop=1 step due before the deadline, reached after it: stopped, as a stop instant"),
    "stop-instant-before-deadline": ("0.3:ready;0.5:busy11.5", ["--timeout", "8", "--stop-after-ready", "5",
                                     "--input", "1:key=a"], 0, {"timed_out": False, "stopped": True},
                                     "a --stop-after-ready instant before the deadline, seen after it: stopped"),
    "no-reload-after-done": ("0.3:ready;0.5:busy2.4,done0,busy0.6", ["--timeout", "20", "--input", "1:key=a;2.5:reload=hard"],
                             0, {"timed_out": False, "reloads": 0, "!console": "HARNESS RELOAD"},
                             "a reload due in the pass that sees DONE does not start a second load"),
    "no-probe-after-done": ("0.3:ready;0.5:busy2.4,done0,busy0.6", ["--timeout", "20", "--input", "1:key=a;2.5:probe=p!"],
                            0, {"timed_out": False, "abort": None, "!console": "harness input: probe"},
                            "a checked probe due in the pass that sees DONE does not check a game that has ended"),
    # The watchdog's kill as slow as on Windows (Stop-Process takes about a second): the test wraps run_page.py's
    # kill_profile_processes with a 3 s wait after the kill, so the main thread, unblocked by the kill, reaches its own
    # end-of-run writes before the watchdog exits. One writer: the files stay the watchdog's and match the exit code.
    "slow-kill-done-in-blocked-step": ("0.2:wdone0@4.8;0.3:ready;0.5:hang", ["--timeout", "8", "--input", "1:key=a"], 126,
                                       {"timed_out": False, "stalled": "(run ended by DONE)",
                                        "console_tail": "[harness] killed by the watchdog"},
                                       "slow kill: the main thread writes nothing after the watchdog's kill (hang)"),
    "slow-kill-watchdog-before-end": ("0.3:ready;0.5:hang", ["--timeout", "8", "--input", "1:key=a"], 124,
                                      {"timed_out": True, "console_tail": "[harness] killed by the watchdog"},
                                      "slow kill: the main thread writes nothing after the watchdog's kill (timeout)"),
}
SLOW_KILL = """import importlib.util, sys, time
spec = importlib.util.spec_from_file_location("run_page", sys.argv[1])
run_page = importlib.util.module_from_spec(spec)
spec.loader.exec_module(run_page)
kill = run_page.kill_profile_processes
def slow_kill(profile):
    kill(profile)
    time.sleep(3)
run_page.kill_profile_processes = slow_kill
sys.exit(run_page.main(sys.argv[2:]))
"""
# Ctrl+C cases (not on Windows): (plan, run_page.py arguments, seconds after the page's ping to send SIGINT, exit, checks)
SIGINT_CASES = {
    "sigint-running": ("0.3:ready,ping", ["--timeout", "60"], 1.5, 130,
                       {"timed_out": False, "killed": "interrupted (Ctrl+C)", "abort": "interrupted (Ctrl+C)", "pass": False}),
    "sigint-after-timeout": ("0.3:ready,ping;0.5:hang", ["--timeout", "4", "--input", "1:key=a"], 6.0, 124,
                             {"timed_out": True, "killed": "interrupted (Ctrl+C)", "pass": False}),
}


class Server:
    """The fake page over HTTP on 127.0.0.1; GET /__ping?case=<name> records that the page got there."""

    def __init__(self):
        pings: dict[str, float] = {}
        self.pings = pings

        class Handler(http.server.SimpleHTTPRequestHandler):
            def __init__(self, *a, **k):
                super().__init__(*a, directory=str(PAGE_DIR), **k)

            def do_GET(self):
                if self.path.startswith("/__ping"):
                    case = self.path.partition("case=")[2]
                    pings.setdefault(case, time.monotonic())
                    self.send_response(204)
                    self.end_headers()
                    return
                super().do_GET()

            def log_message(self, *a):
                pass

        self.httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.port = self.httpd.server_address[1]
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()

    def url(self, case: str, plan: str) -> str:
        return f"http://127.0.0.1:{self.port}/index.html?case={case}&plan={plan}"


def chrome_left(profile: Path) -> bool:
    if os.name == "nt":
        return False
    found = subprocess.run(["pgrep", "-f", str(profile)], capture_output=True, text=True)
    return bool(found.stdout.strip())


def judge(name: str, code: int, run: Path, want_code: int, checks: dict, wall: float) -> list[str]:
    bad = [] if code == want_code else [f"exit {code} (want {want_code})"]
    try:
        result = json.loads((run / "result.json").read_text(encoding="utf-8"))
    except Exception as error:
        return bad + [f"no result.json ({type(error).__name__})"]
    console = (run / "console.log").read_text(encoding="utf-8", errors="replace") if (run / "console.log").is_file() else ""
    if result.get("exit_code") not in (None, code):
        bad.append(f"result.json exit_code {result.get('exit_code')} but the process exited {code}")
    for key, want in checks.items():
        if key == "!console":
            if want in console:
                bad.append(f"console.log has {want!r}")
            continue
        if key == "console_tail":
            if not console.rstrip().endswith(want):
                bad.append(f"console.log ends {console.rstrip()[-80:]!r} (want {want!r}: another writer after the watchdog)")
            continue
        got = result.get(key)
        if key == "reloads":
            got = got or 0
        if key == "stalled" and isinstance(want, str):
            if not isinstance(got, str) or want not in got:
                bad.append(f"stalled {got!r} (want {want!r})")
            elif not any(r.startswith("stalled: ") and want in r for r in result.get("reasons") or []):
                bad.append(f"reasons {result.get('reasons')} (want a 'stalled: ...' reason)")
        elif key == "stopped":
            if bool(got) is not want:
                bad.append(f"stopped {got!r} (want {want})")
        elif got != want:
            bad.append(f"{key} {got!r} (want {want!r})")
    return bad


def run_case(name: str, server: Server, run_page: Path, out: Path, headed: bool) -> tuple[str, list[str], float, int]:
    plan, extra, want, checks, _ = CASES[name]
    run = out / name
    shutil.rmtree(run, ignore_errors=True)
    command = [sys.executable, *(["-c", SLOW_KILL] if name.startswith("slow-kill") else []), str(run_page),
               "--url", server.url(name, plan), "--out", str(run), "--chrome-arg=--disable-gpu",
               *(["--headed"] if headed else []), *extra]
    begin = time.monotonic()
    with open(out / f"{name}.stdout.txt", "w", encoding="utf-8") as log:
        code = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=600).returncode
    wall = time.monotonic() - begin
    return name, judge(name, code, run, want, checks, wall), wall, code


def run_sigint(name: str, server: Server, run_page: Path, out: Path, headed: bool) -> tuple[str, list[str], float, int]:
    plan, extra, after, want, checks = SIGINT_CASES[name]
    run = out / name
    shutil.rmtree(run, ignore_errors=True)
    command = [sys.executable, str(run_page), "--url", server.url(name, plan), "--out", str(run),
               "--chrome-arg=--disable-gpu", *(["--headed"] if headed else []), *extra]
    begin = time.monotonic()
    with open(out / f"{name}.stdout.txt", "w", encoding="utf-8") as log:
        proc = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        while name not in server.pings and proc.poll() is None and time.monotonic() - begin < 60:
            time.sleep(0.05)
        bad = []
        if name not in server.pings:
            bad.append("the page never pinged (no READY)")
        else:
            time.sleep(max(0.0, server.pings[name] + after - time.monotonic()))
            if proc.poll() is None:
                os.killpg(proc.pid, signal.SIGINT)
            else:
                bad.append(f"run_page.py had exited ({proc.returncode}) before the SIGINT")
        try:
            code = proc.wait(timeout=30)
        except subprocess.TimeoutExpired:
            os.killpg(proc.pid, signal.SIGKILL)
            code = proc.wait()
            bad.append("no exit within 30 s of the SIGINT")
    wall = time.monotonic() - begin
    time.sleep(1.0)
    if chrome_left(run / "profile"):
        bad.append("Chrome of this run still running after the exit")
        subprocess.run(["pkill", "-9", "-f", str(run / "profile")], capture_output=True)
    return name, bad + judge(name, code, run, want, checks, wall), wall, code


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--run-page", default=str(HERE.parent / "run_page.py"), help="the run_page.py under test")
    parser.add_argument("--out", default="")
    parser.add_argument("--headed", action="store_true")
    parser.add_argument("--only", default="")
    parser.add_argument("--jobs", type=int, default=6)
    args = parser.parse_args(argv)
    out = Path(args.out).resolve() if args.out else Path(tempfile.mkdtemp(prefix="ue59-run-end-selftest-"))
    out.mkdir(parents=True, exist_ok=True)
    only = set(filter(None, args.only.split(",")))
    unknown = only - set(CASES) - set(SIGINT_CASES)
    if unknown:
        parser.error(f"unknown cases: {', '.join(sorted(unknown))}")
    server = Server()
    run_page = Path(args.run_page).resolve()
    jobs = [(run_case, name) for name in CASES if not only or name in only]
    if os.name != "nt":
        jobs += [(run_sigint, name) for name in SIGINT_CASES if not only or name in only]
    else:
        print("sigint cases: skipped on Windows (no process-group SIGINT)")
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        futures = [pool.submit(fn, name, server, run_page, out, args.headed) for fn, name in jobs]
        for future in concurrent.futures.as_completed(futures):
            name, bad, wall, code = future.result()
            failed += bool(bad)
            print(f"{name:32} {'PASS' if not bad else 'FAIL ' + '; '.join(bad)} (exit {code}, {wall:.1f} s)", flush=True)
    print(f"run_page end-of-run selftest: {'all ' + str(len(jobs)) + ' passed' if not failed else str(failed) + ' FAILED'} ({out})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
