"""Runs the UnrealInsightsMCP tests by tier, or the ones named on the command line. See README.md.

    python run_tests.py                      # tier "quick"
    python run_tests.py --tier standard      # quick + standard
    python run_tests.py --tier full          # everything
    python run_tests.py test_auth.py test_cancel.py
    python run_tests.py --list
    python run_tests.py --timeout 300        # stop and fail a script after 300 s (default 1800)
"""
import argparse
import contextlib
import os
import signal
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
# No __pycache__ in the source tree.
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE))
from common import (ASSET_MEMORY_TRACE, EXE, GPU_TRACE, IS_WINDOWS, LIVE_TARGET, LOADTIME_TRACE, MEMORY_TRACE,  # noqa: E402
                    PLATFORM, SKIPPED_EXIT_CODE, SMALL_TRACE, STATE_ROOT, delete_file, ensure_state_root, kill_server,
                    process_start_time, stop_daemons, wait_until)

TIERS = ["quick", "standard", "full"]
# A backstop for a script that hangs: the longest script normally takes about 3 minutes. Each wait of a script allows
# for a much slower machine or a larger trace, but all of them together do not fit in this; a script that is slow
# rather than hung then needs a larger --timeout.
DEFAULT_TIMEOUT_SECONDS = 1800
# What stops the run. On Linux and Mac none of these reaches a script, which runs in a session of its own. One that
# this process inherited as ignored stays ignored: nohup ignores SIGHUP, so that a run outlives its terminal.
STOP_SIGNALS = [sig for sig in ([signal.SIGINT] if IS_WINDOWS else [signal.SIGINT, signal.SIGTERM, signal.SIGHUP])
                if signal.getsignal(sig) is not signal.SIG_IGN]

# (script and arguments, tier, what it needs besides the executable)
TESTS = [
    ("test_cli_usage.py", "quick", ""),
    ("test_auth.py", "quick", ""),
    ("test_connection_limits.py", "quick", ""),
    ("test_daemon_handover.py", "quick", ""),
    ("test_stalled_client.py", "quick", ""),
    ("test_log_rotation.py", "quick", ""),
    ("test_performance.py", "quick", ""),
    ("test_orphan.py", "quick", "Windows"),
    ("test_state_dir_privacy.py", "quick", "Linux or Mac"),
    ("test_state_dir_existing.py", "quick", "Linux or Mac"),
    ("test_posix_signals.py", "quick", "Linux or Mac"),
    ("test_requests.py", "standard", "UIMCP_TEST_TRACE for one section"),
    ("test_proxy_daemon.py", "standard", "UIMCP_TEST_TRACE, UIMCP_TEST_MEMORY_TRACE for some sections"),
    ("test_session_tools.py", "standard", "UIMCP_TEST_TRACE for the sections with a trace"),
    ("test_session_registry.py", "standard", "UIMCP_TEST_TRACE"),
    ("test_tool_fixes.py", "standard", "UIMCP_TEST_TRACE"),
    ("test_asset_load_requests.py", "standard", "UIMCP_TEST_LOADTIME_TRACE"),
    ("test_export_stream.py", "standard", "UIMCP_TEST_TRACE"),
    ("test_live_tools.py", "standard", ""),
    ("test_gpu_data.py", "standard", "UIMCP_TEST_GPU_TRACE for the sections with GPU data"),
    ("test_gpu_tools.py", "standard", "UIMCP_TEST_GPU_TRACE for the sections with GPU data, UIMCP_TEST_TRACE (no GPU events) for one section"),
    ("test_unread_cap.py", "full", "about 1.5 GB of free memory"),
    ("test_cancel.py", "full", "UIMCP_TEST_MEMORY_TRACE"),
    ("test_cancel.py --single-process", "full", "UIMCP_TEST_MEMORY_TRACE"),
    ("test_memory_by_package.py", "full", "UIMCP_TEST_ASSET_MEMORY_TRACE"),
    ("test_live_target.py", "full", "UIMCP_TEST_LIVE_TARGET"),
]


if IS_WINDOWS:
    import ctypes
    from ctypes import wintypes

    class _BasicLimits(ctypes.Structure):
        _fields_ = [("PerProcessUserTimeLimit", ctypes.c_int64), ("PerJobUserTimeLimit", ctypes.c_int64),
                    ("LimitFlags", wintypes.DWORD), ("MinimumWorkingSetSize", ctypes.c_size_t),
                    ("MaximumWorkingSetSize", ctypes.c_size_t), ("ActiveProcessLimit", wintypes.DWORD),
                    ("Affinity", ctypes.c_size_t), ("PriorityClass", wintypes.DWORD), ("SchedulingClass", wintypes.DWORD)]

    class _ExtendedLimits(ctypes.Structure):
        _fields_ = [("BasicLimitInformation", _BasicLimits), ("IoInfo", ctypes.c_uint64 * 6),
                    ("ProcessMemoryLimit", ctypes.c_size_t), ("JobMemoryLimit", ctypes.c_size_t),
                    ("PeakProcessMemoryUsed", ctypes.c_size_t), ("PeakJobMemoryUsed", ctypes.c_size_t)]

    _kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    _kernel32.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
    _kernel32.CreateJobObjectW.restype = wintypes.HANDLE
    _kernel32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    _kernel32.OpenProcess.restype = wintypes.HANDLE
    _kernel32.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
    _kernel32.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
    _kernel32.TerminateJobObject.argtypes = [wintypes.HANDLE, wintypes.UINT]
    _kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
    _ntdll = ctypes.WinDLL("ntdll")
    _ntdll.NtResumeProcess.argtypes = [wintypes.HANDLE]
    _ntdll.NtResumeProcess.restype = ctypes.c_long  # NTSTATUS


def start_script(args, **kwargs):
    """(the script's process, its job object or None, a note for the run's output or None). On Windows the script
    starts suspended, goes into a job object of its own, and only then runs: everything it starts is in the job, also
    the daemons, which cannot break away from it, and nothing else is. Closing the job ends them all, also when this
    process is killed. If the job object cannot be used, the script runs without one, and the note says so. Elsewhere
    the script runs in a session of its own, so that a timeout can stop it with its children. OSError if the script
    cannot be started (on Windows also if it cannot be resumed, so that it never waits suspended until the timeout)."""
    if not IS_WINDOWS:
        return subprocess.Popen(args, start_new_session=True, **kwargs), None, None
    proc = subprocess.Popen(args, creationflags=0x00000004, **kwargs)  # CREATE_SUSPENDED
    job = _kernel32.CreateJobObjectW(None, None)
    job_error = None if job else f"CreateJobObject failed with error {ctypes.get_last_error()}"
    limits = _ExtendedLimits()
    limits.BasicLimitInformation.LimitFlags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    # PROCESS_SET_QUOTA | PROCESS_TERMINATE | PROCESS_SUSPEND_RESUME
    process = _kernel32.OpenProcess(0x0100 | 0x0001 | 0x0800, False, proc.pid)
    error = None if process else f"OpenProcess failed with error {ctypes.get_last_error()}"
    in_job = False
    if job and process:
        if not _kernel32.SetInformationJobObject(job, 9, ctypes.byref(limits), ctypes.sizeof(limits)):  # extended limits
            job_error = f"SetInformationJobObject failed with error {ctypes.get_last_error()}"
        elif not _kernel32.AssignProcessToJobObject(job, process):
            job_error = f"AssignProcessToJobObject failed with error {ctypes.get_last_error()}"
        else:
            in_job = True
    if process:
        status = _ntdll.NtResumeProcess(process)
        if status < 0:  # not NT_SUCCESS
            error = f"NtResumeProcess failed with NTSTATUS {status & 0xFFFFFFFF:#010x}"
        _kernel32.CloseHandle(process)
    if job and (error or not in_job):
        _kernel32.CloseHandle(job)
    if error:
        proc.kill()
        try:
            proc.wait(30)
        except subprocess.TimeoutExpired:
            pass
        raise OSError(f"the suspended script could not be resumed: {error}")
    if in_job:
        return proc, job, None
    return proc, None, f"not run in a job object ({job_error}): the processes it starts are not stopped with it"


def close_job(job):
    """Ends what is still running in the script's job (the daemons in their grace, say)."""
    if job:
        _kernel32.CloseHandle(job)


def interrupt(signum, frame):
    raise KeyboardInterrupt


@contextlib.contextmanager
def deferred_stop_signals():
    """Holds back the stop signals while the block cleans up; yields a list that has an entry for each that arrived."""
    received = []
    previous = {sig: signal.signal(sig, lambda signum, frame: received.append(signum)) for sig in STOP_SIGNALS}
    try:
        yield received
    finally:
        for sig, handler in previous.items():
            signal.signal(sig, handler)


def stop_script(proc, job):
    """Stops a script that ran past its timeout or was interrupted, with the processes it started: on Windows its job
    (with the daemons), elsewhere its process group (its proxies; the daemons have process groups of their own, and
    clean_up_after stops them)."""
    if job:
        _kernel32.TerminateJobObject(job, 1)
    elif IS_WINDOWS:
        # Without a job: the script itself.
        proc.kill()
    else:
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except OSError:
            pass
    try:
        proc.wait(30)
    except subprocess.TimeoutExpired:
        # Its job or its group was not stopped: the script itself at least.
        proc.kill()
        try:
            proc.wait(30)
        except subprocess.TimeoutExpired:
            pass


def clean_up_after(cleanup_path):
    """Does what the script registered with kill_at_exit, delete_at_exit and fresh_state (the daemons of its state
    directories), in case its exit handlers did not run: it was stopped, crashed or got a signal. After a normal exit,
    nothing is left to do."""
    # Only complete lines: a script killed while it wrote one leaves a part of it, maybe a part of a path or of a
    # character, so the lines are split before they are decoded.
    data = cleanup_path.read_bytes() if cleanup_path.exists() else b""
    lines = [line.decode("utf-8", "replace") for line in data.split(b"\n")[:-1]]
    states, files = [], []
    for line in lines:
        kind, _, rest = line.partition(" ")
        if kind == "pid":
            pid, _, started = rest.partition(" ")
            try:
                kill_server(int(pid), float(started))
            except ValueError:
                pass
        elif kind == "state":
            states.append(rest)
        elif kind == "file":
            files.append(rest)
    # Before the files: a registered file may be the copy of the executable that one of these daemons runs.
    stop_daemons(*states)
    for path in files:
        # On Windows a process that was just killed can hold its executable for a moment.
        wait_until(lambda: delete_file(path), 10, 0.5)
    cleanup_path.unlink(missing_ok=True)


def wait_for_exit(proc, timeout):
    """proc.wait(timeout), in short waits: on Windows a wait cannot be interrupted, so Ctrl+C would only be handled once
    the script exits."""
    deadline = time.monotonic() + timeout
    while True:
        try:
            return proc.wait(max(0.0, min(0.5, deadline - time.monotonic())))
        except subprocess.TimeoutExpired:
            if time.monotonic() >= deadline:
                raise


def script_path_of(script):
    """A bare name is a script of this folder; a path (absolute, or with a directory, also ./) is used as given."""
    if os.path.isabs(script) or os.path.dirname(script):
        return Path(script).resolve()
    return HERE / script


def section_times(log_lines):
    """(seconds, section title) of each section of a script's log: common.section prints "== <title>", and the time
    the section took ("  took <seconds> s") once it ends."""
    times = []
    title = None
    for line in log_lines:
        if line.startswith("== "):
            title = line[3:].strip()
        elif title is not None and line.startswith("  took ") and line.endswith(" s"):
            try:
                times.append((float(line[len("  took "):-2]), title))
            except ValueError:
                pass
            title = None
    return times


def read_log(path):
    """The lines of a script's log, none if it cannot be read: one failed script never ends the run."""
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read().splitlines()
    except OSError:
        return []


def main():
    parser = argparse.ArgumentParser(description="Runs the UnrealInsightsMCP tests.")
    parser.add_argument("tests", nargs="*",
                        help="test scripts to run (default: the tier's); a test with arguments in quotes, as --list prints it")
    parser.add_argument("--tier", choices=TIERS, default="quick", help="run this tier and the ones below it")
    parser.add_argument("--list", action="store_true", help="list the tests and exit")
    parser.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT_SECONDS,
                        help=f"seconds after which a script is stopped and fails (default {DEFAULT_TIMEOUT_SECONDS})")
    args = parser.parse_args()

    if args.list:
        for name, tier, needs in TESTS:
            # Quoted, so that it can be passed as it is printed: two words would make an option of the argument.
            label = f'"{name}"' if " " in name else name
            print(f"{tier:9} {label:36} {needs}")
        return 0

    # Characters that the console cannot show (when the output goes to a file or a pipe) never end the run.
    sys.stdout.reconfigure(errors="backslashreplace")
    if not os.path.isfile(EXE):
        print(f"no executable at {EXE}: build UnrealInsightsMCP or set UIMCP_TEST_EXE")
        return 1

    if args.tests:
        selected = [(t, None, None) for t in args.tests]
    else:
        level = TIERS.index(args.tier)
        selected = [t for t in TESTS if TIERS.index(t[1]) <= level]

    print(f"executable: {EXE}")
    print(f"platform:   {PLATFORM}")
    print(f"trace:      {SMALL_TRACE or '(UIMCP_TEST_TRACE not set)'}")
    print(f"memory:     {MEMORY_TRACE or '(UIMCP_TEST_MEMORY_TRACE not set)'}")
    print(f"loadtime:   {LOADTIME_TRACE or '(UIMCP_TEST_LOADTIME_TRACE not set)'}")
    print(f"asset mem:  {ASSET_MEMORY_TRACE or '(UIMCP_TEST_ASSET_MEMORY_TRACE not set)'}")
    print(f"live:       {LIVE_TARGET or '(UIMCP_TEST_LIVE_TARGET not set)'}")
    print(f"gpu:        {GPU_TRACE or '(UIMCP_TEST_GPU_TRACE not set)'}")
    ensure_state_root()
    logs = STATE_ROOT / "logs"
    logs.mkdir(mode=0o700, exist_ok=True)
    print(f"logs:       {logs}")
    print()

    # The servers must not inherit the calling Claude Code conversation (see README.md, "Isolation").
    env = {k: v for k, v in os.environ.items() if k not in ("CLAUDE_CODE_SESSION_ID", "CLAUDE_PROJECT_DIR")}
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    # The logs in UTF-8 on every platform: read_log reads them so.
    env["PYTHONIOENCODING"] = "utf-8"
    # The paths absolute (see common._path_setting), since the scripts run in this folder; the live target is a command
    # line, passed as given.
    env.update(UIMCP_TEST_EXE=EXE, UIMCP_TEST_TRACE=SMALL_TRACE, UIMCP_TEST_MEMORY_TRACE=MEMORY_TRACE,
               UIMCP_TEST_LOADTIME_TRACE=LOADTIME_TRACE, UIMCP_TEST_ASSET_MEMORY_TRACE=ASSET_MEMORY_TRACE,
               UIMCP_TEST_LIVE_TARGET=LIVE_TARGET, UIMCP_TEST_GPU_TRACE=GPU_TRACE, UIMCP_TEST_STATE_ROOT=str(STATE_ROOT))
    # A script cleans up after itself and exits once this process is gone (see common._watch_runner): a SIGKILL cannot
    # be caught here.
    env["UIMCP_TEST_RUNNER"] = f"{os.getpid()} {process_start_time(os.getpid())!r}"
    # SIGINT already raises KeyboardInterrupt.
    for sig in STOP_SIGNALS:
        if sig != signal.SIGINT:
            signal.signal(sig, interrupt)
    results = []
    # (seconds, test, section title) of every section that ran.
    sections = []
    registered = {name for name, _, _ in TESTS}
    log_names = set()
    for name, _, _ in selected:
        # A registered name may carry arguments ("test_cancel.py --single-process"); any other name is one script, whose
        # path may contain spaces.
        script, *script_args = name.split() if name in registered else [name]
        script_path = script_path_of(script)
        # A log of its own also for a script named twice, or for two scripts of the same name in different folders.
        log_name = base = "_".join([script_path.name, *(a.lstrip("-") for a in script_args)])
        n = 1
        while log_name in log_names:
            n += 1
            log_name = f"{base}_{n}"
        log_names.add(log_name)
        log_path = logs / (log_name + ".log")
        print(f"{name:36} ", end="", flush=True)
        t0 = time.monotonic()
        timed_out = False
        start_error = None
        cleanup_path = log_path.with_suffix(".cleanup")
        # Left by a run that was killed outright (on Windows its job object ended the script before it could clean up).
        clean_up_after(cleanup_path)
        proc = job = job_note = None
        received_while_starting = []
        try:
            try:
                with open(log_path, "w", encoding="utf-8") as log:
                    # Held back while it starts: a script started but not yet returned here could not be stopped.
                    with deferred_stop_signals() as received_while_starting:
                        proc, job, job_note = start_script(
                            [sys.executable, "-u", str(script_path), *script_args], cwd=str(HERE),
                            env=dict(env, UIMCP_TEST_CLEANUP_FILE=str(cleanup_path)), stdout=log, stderr=subprocess.STDOUT)
                    if received_while_starting:
                        raise KeyboardInterrupt
                    code = wait_for_exit(proc, args.timeout)
            except subprocess.TimeoutExpired:
                code, timed_out = None, True
            except OSError as e:
                code, start_error = None, str(e)
                if received_while_starting:
                    raise KeyboardInterrupt
        finally:
            # Also when interrupted (the KeyboardInterrupt goes on to the end of main).
            with deferred_stop_signals() as received:
                if proc is not None and proc.poll() is None:
                    stop_script(proc, job)
                # First, so that a registered file that a process in the job runs (the copy of the executable that
                # its daemon runs) can be deleted.
                close_job(job)
                clean_up_after(cleanup_path)
            if received:
                raise KeyboardInterrupt
        status = "PASS" if code == 0 else ("SKIP" if code == SKIPPED_EXIT_CODE else "FAIL")
        seconds = time.monotonic() - t0
        print(f"{status}  {seconds:6.1f} s")
        if job_note:
            print(f"    note: {job_note}")
        # A script that did not start has no log of this run: one at that path is of an earlier run.
        log_lines = [] if start_error else read_log(log_path)
        sections.extend((took, name, title) for took, title in section_times(log_lines))
        # The sections that did not run, for want of a trace file, say: a PASS without them tested less.
        for line in (l for l in log_lines if l.lstrip().startswith("skipped")):
            print("    " + line.strip())
        if status == "FAIL":
            reasons = [l for l in log_lines if l.startswith("  FAIL") or l.startswith("Traceback") or "Error" in l[:20]]
            last_lines = [l for l in log_lines if l.strip()][-5:]
            for line in reasons:
                print("    " + line.rstrip())
            if start_error:
                print(f"    not started: {start_error}")
            elif timed_out:
                # Where it hung.
                print("    last lines of its log:")
                for line in last_lines:
                    print("      " + line.rstrip())
                print(f"    timed out after {args.timeout:.0f} s and was stopped (a slow machine or a larger trace "
                      "may need a larger --timeout)")
            elif not reasons:
                # The script died before any check, for example a wrong script name: how it ended.
                for line in last_lines:
                    print("    " + line.rstrip())
        elif status == "SKIP":
            skipped = [l for l in log_lines if l.startswith("SKIPPED")]
            if skipped:
                print("    " + skipped[0].rstrip())
        results.append((name, status, seconds))

    failed = [n for n, s, _ in results if s == "FAIL"]
    print()
    print(f"{sum(s == 'PASS' for _, s, _ in results)} passed, {len(failed)} failed, {sum(s == 'SKIP' for _, s, _ in results)} skipped"
          f" in {sum(seconds for _, _, seconds in results):.0f} s")
    # Where the time goes, so that the run can be kept short.
    if len(results) > 1:
        print()
        print("slowest tests:")
        for name, _, seconds in sorted(results, key=lambda r: r[2], reverse=True)[:10]:
            print(f"  {seconds:6.1f} s  {name}")
    if sections:
        print("slowest sections:")
        for took, name, title in sorted(sections, reverse=True)[:10]:
            print(f"  {took:6.1f} s  {name}: {title}")
    return 1 if failed else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        # Ctrl+C (on Linux and Mac also SIGTERM or SIGHUP) anywhere in the run: while a script runs, main stopped it and
        # what it started first; between scripts, nothing runs. On a line of its own: the signal may have come in the
        # middle of one.
        print("\ninterrupted; the running script, if any, and its processes were stopped", flush=True)
        sys.exit(130)
