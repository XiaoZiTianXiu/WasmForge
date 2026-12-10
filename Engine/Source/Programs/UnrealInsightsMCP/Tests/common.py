"""Shared configuration and helpers for the UnrealInsightsMCP tests. See README.md."""
import atexit
import ctypes
import errno
import json
import os
import queue
import shutil
import signal
import socket
import stat
import subprocess
import sys
import tempfile
import threading
import time
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
IS_WINDOWS = os.name == "nt"
IS_LINUX = sys.platform.startswith("linux")
IS_MAC = sys.platform == "darwin"
PLATFORM = "Win64" if IS_WINDOWS else ("Mac" if IS_MAC else "Linux")

# Exit code of a test that cannot run here (wrong platform, a trace file not configured).
SKIPPED_EXIT_CODE = 77


def _default_exe():
    # Tests -> UnrealInsightsMCP -> Programs -> Source -> Engine
    binaries = HERE.parents[3] / "Binaries" / PLATFORM
    return str(binaries / ("UnrealInsightsMCP.exe" if IS_WINDOWS else "UnrealInsightsMCP"))


def _path_setting(name):
    """The path in the environment variable name, made absolute ("" if it is not set): run_tests.py and the scripts run
    in different directories, and the server takes a relative state directory from its own folder."""
    value = os.environ.get(name, "")
    return os.path.abspath(value) if value else ""


EXE = _path_setting("UIMCP_TEST_EXE") or _default_exe()
# A small trace with CPU and region events (tens of MB). Needed by some sections; they are skipped without it.
SMALL_TRACE = _path_setting("UIMCP_TEST_TRACE")
# A large trace with memory events (about 1 GB), for requests that run long enough to cancel or interrupt.
MEMORY_TRACE = _path_setting("UIMCP_TEST_MEMORY_TRACE")
# A trace captured with the loadtime channel (asset-loading requests); ideally one in which some requests never finished.
LOADTIME_TRACE = _path_setting("UIMCP_TEST_LOADTIME_TRACE")
ASSET_MEMORY_TRACE = _path_setting("UIMCP_TEST_ASSET_MEMORY_TRACE")
# A command line (an executable and its arguments), not a path: kept as given.
LIVE_TARGET = os.environ.get("UIMCP_TEST_LIVE_TARGET", "").strip()
# A trace with GPU events (GPU queues, work and frames), for the GPU data checks; they are skipped without it.
GPU_TRACE = _path_setting("UIMCP_TEST_GPU_TRACE")
# Every test uses its own state directory under this root, so it never meets a daemon of a real MCP client. The temp
# directory is shared on Linux and Mac, so the root there is a directory of the user's own (see ensure_state_root).
STATE_ROOT = Path(_path_setting("UIMCP_TEST_STATE_ROOT")
                  or (Path(tempfile.gettempdir()) / ("uimcp_tests" if IS_WINDOWS else f"uimcp_tests-{os.getuid()}")))
PY = sys.executable
INIT = {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "uimcp-tests", "version": "0"}}

_failures = []
# When the section that runs started (time.monotonic()), or None outside a section.
_section_started = None
# Proxies and fake daemons to close when the script exits, also after an unexpected error.
_open_objects = []


def check(cond, what):
    print(("  PASS " if cond else "  FAIL ") + what, flush=True)
    if not cond:
        _failures.append(what)
    return cond


def fatal(what):
    """A failure that the rest of the script depends on: reports it with the results so far, and exits 1."""
    check(False, what)
    report()


def need(value, what):
    """value, or fatal(what) if it is None, False or empty (an empty string, list or object)."""
    if value is None or value is False or (isinstance(value, (str, bytes, list, dict, tuple, set)) and not value):
        fatal(what)
    return value


def _end_section():
    """Prints how long the section that ran took, under it: run_tests.py lists the slowest sections."""
    global _section_started
    if _section_started is not None:
        print(f"  took {time.monotonic() - _section_started:.1f} s", flush=True)
        _section_started = None


def section(title):
    global _section_started
    _end_section()
    print("== " + title, flush=True)
    _section_started = time.monotonic()


def info(text):
    print("  " + text, flush=True)


def skip(reason):
    # A script may skip after its sections ran (test_cancel.py does when nothing could be cancelled).
    _end_section()
    print("SKIPPED: " + reason, flush=True)
    sys.exit(SKIPPED_EXIT_CODE)


def require_platform(*platforms):
    if PLATFORM not in platforms:
        skip(f"runs on {', '.join(platforms)} only")


def require_exe():
    # A failure, not a skip: a run without the executable would otherwise pass without testing anything.
    if not os.path.isfile(EXE):
        fatal(f"no executable at {EXE} (build UnrealInsightsMCP or set UIMCP_TEST_EXE)")


def have_trace(path):
    return bool(path) and os.path.isfile(path)


def has_failures():
    """Whether a check of this script has failed so far."""
    return bool(_failures)


def report():
    _end_section()
    print()
    print("FAILURES:" if _failures else "ALL PASSED", *_failures, sep="\n  ")
    sys.exit(1 if _failures else 0)


def _report_unexpected_error(kind, value, tb):
    """An exception that no check caught still ends with a FAIL and the summary; the exit code stays 1."""
    traceback.print_exception(kind, value, tb)
    check(False, f"unexpected {kind.__name__}: {value}")
    _end_section()
    print()
    print("FAILURES:", *_failures, sep="\n  ", flush=True)


def _close_open_objects():
    for obj in reversed(_open_objects):
        try:
            obj.close(timeout=5) if isinstance(obj, Proxy) else obj.close()
        except Exception:
            pass


sys.excepthook = _report_unexpected_error
atexit.register(_close_open_objects)

# run_tests.py names a file here. kill_at_exit and delete_at_exit write what they register to it, so that run_tests.py
# can clean up after a script whose own exit handlers did not run (stopped after its timeout, interrupted, killed).
CLEANUP_FILE = os.environ.get("UIMCP_TEST_CLEANUP_FILE")


def _register_cleanup(line):
    if CLEANUP_FILE:
        # Lines end in "\n" also on Windows: run_tests.py splits at it, and a "\r" would end every path.
        with open(CLEANUP_FILE, "a", encoding="utf-8", newline="\n") as f:
            f.write(line + "\n")


class _KillAtExit:
    def __init__(self, pid, started):
        self.pid, self.started = pid, started

    def close(self):
        kill_server(self.pid, self.started)


class _DeleteAtExit:
    def __init__(self, path):
        self.path = path

    def close(self):
        delete_file(self.path)


class _StopDaemonsAtExit:
    def __init__(self, state):
        self.state = state

    def close(self):
        stop_daemons(self.state)


def kill_at_exit(pid):
    """Kills the server process pid when the script exits, if it still runs: for a process that nothing else stops,
    such as a suspended daemon. Also when run_tests.py cleans up after the script. Only the process that has the pid
    now, never one that gets the pid after it exits."""
    started = process_start_time(pid)
    if started is not None:
        _open_objects.append(_KillAtExit(pid, started))
        _register_cleanup(f"pid {pid} {started!r}")


def delete_at_exit(path):
    """Deletes the file at path when the script exits, also when run_tests.py cleans up after the script."""
    _open_objects.append(_DeleteAtExit(path))
    _register_cleanup(f"file {path}")


def delete_file(path):
    """Deletes path if it is a regular file of this user, also a read-only one, never following a link; True once no
    such file is there, False while it cannot be deleted (a running process holds it on Windows). A link, or a file of
    another user, that someone put at the name in a shared directory is left alone."""
    try:
        info = os.lstat(path)
    except FileNotFoundError:
        return True
    except OSError:
        return False
    if not stat.S_ISREG(info.st_mode) or (not IS_WINDOWS and info.st_uid != os.getuid()):
        return True
    try:
        # Only Windows refuses to delete a read-only file; elsewhere the mode is left as it is.
        if IS_WINDOWS and not info.st_mode & stat.S_IWRITE:
            os.chmod(path, stat.S_IMODE(info.st_mode) | stat.S_IWRITE)
        os.remove(path)
    except FileNotFoundError:
        return True
    except OSError:
        return False
    return True


def ensure_state_root():
    """Creates STATE_ROOT. On Linux and Mac it must be a directory of this user, not a link, and is made private, so
    other users can neither read the logs nor plant links where the tests write."""
    try:
        STATE_ROOT.mkdir(mode=0o700, parents=True, exist_ok=True)
        if not IS_WINDOWS:
            st = os.lstat(STATE_ROOT)
            if not stat.S_ISDIR(st.st_mode) or st.st_uid != os.getuid():
                raise OSError(f"{STATE_ROOT} is not a directory of this user")
            os.chmod(STATE_ROOT, 0o700)
    except OSError as e:
        print(f"Cannot use the state root: {e}. Set UIMCP_TEST_STATE_ROOT to a directory of your own.", flush=True)
        sys.exit(1)


def fresh_state(name):
    """A new state directory of the test's own, under STATE_ROOT. The daemons that its state files name are stopped
    when the script exits, also when run_tests.py cleans up after the script: after an early exit, a daemon still busy
    with a request would not exit on its grace."""
    ensure_state_root()
    path = STATE_ROOT / name
    shutil.rmtree(path, ignore_errors=True)
    if path.exists():
        fatal(f"could not clear {path}: a daemon of an earlier run may still have its log open; stop it and run again")
    _open_objects.append(_StopDaemonsAtExit(str(path)))
    _register_cleanup(f"state {path}")
    return str(path)


def run_exe(args, timeout=60, **kwargs):
    """subprocess.run with captured output and a timeout. A process that does not finish in time is killed, and its
    result has returncode None and "(timed out)" at the end of stderr."""
    text = bool(kwargs.get("text"))

    def as_output(data):
        # The partial output of a timed-out process is bytes on Linux and Mac, also with text=True; str on Windows.
        data = data or b""
        if text:
            return data.decode(errors="replace") if isinstance(data, bytes) else data
        return data.encode() if isinstance(data, str) else data

    try:
        return subprocess.run(args, capture_output=True, timeout=timeout, **kwargs)
    except subprocess.TimeoutExpired as e:
        return subprocess.CompletedProcess(args, None, as_output(e.stdout), as_output(e.stderr) + as_output(b"\n(timed out)"))


def json_lines(output):
    """(the JSON objects, the other non-empty lines) of a server's stdout, as bytes or str."""
    text = output.decode(errors="replace") if isinstance(output, bytes) else output
    objects, others = [], []
    # Only at newlines, as the server writes them: a JSON string may hold U+2028 or U+0085 unescaped.
    for line in (l.rstrip("\r") for l in text.split("\n")):
        if line.strip():
            try:
                value = json.loads(line)
            except ValueError:
                value = None
            # By type, not truthiness: {} is a JSON object too.
            if isinstance(value, dict):
                objects.append(value)
            else:
                others.append(line)
    return objects, others


def env_for(state, conversation, grace=3, **extra):
    """Environment of a server process: no inherited UNREAL_INSIGHTS_MCP_* or Claude Code identity."""
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("UNREAL_INSIGHTS_MCP_") and k not in ("CLAUDE_PROJECT_DIR", "CLAUDE_CODE_SESSION_ID")}
    env.update(UNREAL_INSIGHTS_MCP_STATE_DIR=state, UNREAL_INSIGHTS_MCP_IDLE_SHUTDOWN_S=str(grace))
    if conversation is not None:
        env["CLAUDE_CODE_SESSION_ID"] = conversation
    env.update(extra)
    return env


def state_files(state):
    return [f for f in os.listdir(state) if f.startswith("daemon-") and f.endswith(".json")] if os.path.isdir(state) else []


def daemon_state(state):
    files = state_files(state)
    if not files:
        return None
    try:
        with open(os.path.join(state, files[0])) as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def need_daemon_state(state):
    """The daemon's state file content, or fatal: the checks after it need a running daemon."""
    return need(daemon_state(state), f"a readable daemon state file in {state} (did the daemon start?)")


def daemon_log(state):
    path = os.path.join(state, "daemon.log")
    return open(path, encoding="utf-8", errors="replace").read() if os.path.exists(path) else ""


def _output(args, **kwargs):
    """The stdout of a short command (tasklist, ps, powershell); None if it could not run, took over 30 s, or exited
    with an error and printed nothing (as ps -p does for a pid that no process has). Bytes that do not decode become
    U+FFFD: tasklist writes in the OEM code page, so its messages on a localized Windows may not decode with the
    locale's codec, and the callers only look for ASCII (pids, names, times)."""
    try:
        result = subprocess.run(args, capture_output=True, text=True, errors="replace", timeout=30, **kwargs)
    except (OSError, subprocess.TimeoutExpired):
        return None
    return result.stdout if result.returncode == 0 or result.stdout else None


def pid_alive(pid):
    """Whether pid is a running process. An exited process that its parent has not reaped yet (a zombie) is not. If
    tasklist or ps fails, the process counts as running: no check then takes it for gone."""
    if not isinstance(pid, int) or pid <= 0:
        return False
    if IS_WINDOWS:
        out = _output(["tasklist", "/FI", f"PID eq {pid}", "/FO", "CSV", "/NH"])
        return out is None or f'"{pid}"' in out
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    if IS_LINUX:
        try:
            with open(f"/proc/{pid}/stat") as f:
                return f.read().rsplit(")", 1)[1].split()[0] != "Z"
        except OSError:
            return False
    state = _output(["ps", "-o", "stat=", "-p", str(pid)])
    return state is None or (bool(state.strip()) and not state.strip().startswith("Z"))


def is_server_process(pid):
    """Whether pid runs an UnrealInsightsMCP executable (this one or a copy of it); False if that cannot be told. The
    name is the same for the servers of a real MCP client, so cleanup also checks the start time (kill_server)."""
    if IS_WINDOWS:
        out = _output(["tasklist", "/FI", f"PID eq {pid}", "/FO", "CSV", "/NH"]) or ""
        return out.lstrip().lower().startswith('"unrealinsightsmcp')
    if IS_LINUX:
        try:
            with open(f"/proc/{pid}/cmdline", "rb") as f:
                command = f.read().split(b"\0")[0].decode(errors="replace")
        except OSError:
            return False
    else:
        command = (_output(["ps", "-o", "comm=", "-p", str(pid)]) or "").strip()
    return os.path.basename(command).startswith("UnrealInsightsMCP")


def process_start_time(pid):
    """When the process pid started, as a value that identifies it, or None if no process has the pid: one that gets
    the pid after this one exits starts later. Seconds since the epoch on Windows (exact) and Mac (to the second: Mac
    gives a pid again only after its pid counter wraps, at 99,999, so two processes with one pid never start in the
    same second in practice); clock ticks since boot on Linux, which a step of the wall clock does not change. An exited
    process can still have one (a zombie, or on Windows while a handle keeps it): is_running tells."""
    if not isinstance(pid, int) or pid <= 0:
        return None
    if IS_WINDOWS:
        handle = _kernel32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not handle:
            return None
        try:
            return _creation_time(handle)
        finally:
            _kernel32.CloseHandle(ctypes.c_void_p(handle))
    if IS_LINUX:
        try:
            with open(f"/proc/{pid}/stat") as f:
                return int(f.read().rsplit(")", 1)[1].split()[19])
        except (OSError, ValueError, IndexError):
            return None
    out = (_output(["ps", "-o", "lstart=", "-p", str(pid)], env=dict(os.environ, LC_ALL="C")) or "").strip()
    try:
        return time.mktime(time.strptime(out, "%a %b %d %H:%M:%S %Y")) if out else None
    except ValueError:
        return None


def _started_wall_time(started):
    """A process_start_time in seconds since the epoch, None if that cannot be told. On Linux it is counted from the
    boot time as the kernel gives it now, so it is off by any step of the wall clock since the boot."""
    if not IS_LINUX:
        return started
    try:
        with open("/proc/stat") as f:
            boot = next(int(l.split()[1]) for l in f if l.startswith("btime "))
    except (OSError, ValueError, IndexError, StopIteration):
        return None
    return boot + started / os.sysconf("SC_CLK_TCK")


def is_running(pid, started):
    """Whether the process that started at started (its process_start_time) still runs: not a process that got its
    pid later, nor one that exited but is kept by a handle (Windows) or by a parent that has not reaped it (a zombie)."""
    if not isinstance(pid, int) or pid <= 0 or started is None:
        return False
    if IS_WINDOWS:
        handle = _kernel32.OpenProcess(0x00100000 | 0x1000, False, pid)  # SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION
        if not handle:
            return False
        try:
            return (_kernel32.WaitForSingleObject(ctypes.c_void_p(handle), 0) == 0x102  # WAIT_TIMEOUT
                    and _creation_time(handle) == started)
        finally:
            _kernel32.CloseHandle(ctypes.c_void_p(handle))
    return process_start_time(pid) == started and pid_alive(pid)


def kill_server(pid, started):
    """Kills pid if it runs an UnrealInsightsMCP executable (this one or a copy) that started at started, the
    process_start_time of the server when the test knew it (cleanup). So never another process, nor an
    UnrealInsightsMCP process, such as a server of a real MCP client, that got the pid after the server exited. The
    check and the kill use one process handle on Windows and a pidfd on Linux, so the pid cannot pass to another
    process in between. On Mac, and on Linux without pidfds (a kernel before 5.3, WSL 1), the kill goes by the pid,
    which can pass to another process in the short time between the check and the kill (on Mac, two ps runs)."""
    if not isinstance(pid, int) or pid <= 0 or started is None:
        return
    if IS_WINDOWS:
        # PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE
        handle = _kernel32.OpenProcess(0x0001 | 0x1000 | 0x00100000, False, pid)
        if not handle:
            return
        try:
            running = _kernel32.WaitForSingleObject(ctypes.c_void_p(handle), 0) == 0x102  # WAIT_TIMEOUT
            if running and _image_name(handle).lower().startswith("unrealinsightsmcp") and _creation_time(handle) == started:
                _kernel32.TerminateProcess(ctypes.c_void_p(handle), 1)
        finally:
            _kernel32.CloseHandle(ctypes.c_void_p(handle))
        return
    signal_server(pid, started, signal.SIGKILL)


def signal_server(pid, started, sig):
    """Linux and Mac: sends sig to pid if it is the server that kill_server would kill, checked the same way; whether
    it was sent."""
    if not isinstance(pid, int) or pid <= 0 or started is None:
        return False
    pidfd = None
    try:
        # Opened before the checks: if they pass, the pidfd is this server's, whatever happens to the pid later.
        pidfd = os.pidfd_open(pid) if hasattr(os, "pidfd_open") else None
    except OSError as e:
        if e.errno == errno.ESRCH:
            return False
    try:
        if is_running(pid, started) and is_server_process(pid):
            if pidfd is not None:
                signal.pidfd_send_signal(pidfd, sig)
            else:
                os.kill(pid, sig)
            return True
    except OSError:
        pass
    finally:
        if pidfd is not None:
            os.close(pidfd)
    return False


# The processes exited_pid started; on Windows a process's pid is not reused while a handle to it is open.
_exited_processes = []


def exited_pid():
    """The pid of a process that has exited, as after a daemon crash (a fixed pid may name a running process)."""
    proc = subprocess.Popen([sys.executable, "-c", "pass"])
    proc.wait()
    _exited_processes.append(proc)
    return proc.pid


def processes_with(argument, parent):
    """The pids of the running children of parent whose command line contains argument ([] if that cannot be told):
    only the test's own processes, never those of a real MCP client with the same command line. Only children that
    started after parent: on Windows a process keeps the parent pid it started with, so the orphan of a process whose
    pid went to parent would count too."""
    parent_started = process_start_time(parent)
    if parent_started is None:
        return []
    children = []
    for pid in _children_with(argument, parent):
        started = process_start_time(pid)
        if started is not None and started >= parent_started:
            children.append(pid)
    return children


def _children_with(argument, parent):
    """processes_with, by the parent pid alone."""
    if IS_WINDOWS:
        escaped = argument.replace("'", "''")
        script = (f"Get-CimInstance Win32_Process -Filter 'ParentProcessId = {int(parent)}' | "
                  f"Where-Object {{ $_.CommandLine -like '*{escaped}*' }} | ForEach-Object {{ $_.ProcessId }}")
        out = _output(["powershell", "-NoProfile", "-Command", script]) or ""
        return [int(line) for line in out.split() if line.isdigit()]
    if IS_LINUX:
        pids = []
        for pid in os.listdir("/proc"):
            if pid.isdigit():
                try:
                    with open(f"/proc/{pid}/stat") as f:
                        ppid = int(f.read().rsplit(")", 1)[1].split()[1])
                    with open(f"/proc/{pid}/cmdline", "rb") as f:
                        command = f.read().replace(b"\0", b" ")
                except (OSError, ValueError, IndexError):
                    continue
                if ppid == parent and argument.encode() in command:
                    pids.append(int(pid))
        return pids
    out = _output(["ps", "-axo", "pid=,ppid=,command="]) or ""
    pids = []
    for line in out.splitlines():
        fields = line.split(None, 2)
        if len(fields) == 3 and fields[1] == str(parent) and argument in fields[2]:
            pids.append(int(fields[0]))
    return pids


def wait_until(predicate, timeout, interval=0.1):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if predicate():
            return True
        time.sleep(interval)
    return predicate()


def running_daemon_of(path):
    """(pid, process_start_time) of the daemon that the state file at path names, if it still runs: an
    UnrealInsightsMCP process that had started by the time the file was written; otherwise None. A state file may name
    the test itself, another process, or a pid that went to another process after the daemon of a stale file exited.
    On Linux and Mac only a regular file of this user counts, read without following a link or waiting on a FIFO."""
    try:
        if IS_WINDOWS:
            f = open(path)
        else:
            f = os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK))
        with f:
            file_info = os.fstat(f.fileno())
            if not stat.S_ISREG(file_info.st_mode) or (not IS_WINDOWS and file_info.st_uid != os.getuid()):
                return
            pid = json.load(f).get("pid")
    except (OSError, ValueError, AttributeError):
        return None
    started = process_start_time(pid) if pid != os.getpid() else None
    started_at = _started_wall_time(started) if started is not None else None
    # As wall times, start times are exact on Windows and good to about a second on Linux and Mac.
    if (started_at is not None and started_at <= file_info.st_mtime + (0 if IS_WINDOWS else 2)
            and is_running(pid, started) and is_server_process(pid)):
        return pid, started
    return None


def stop_daemon_of(path):
    """Kills the daemon that the state file at path names, if it still runs (running_daemon_of)."""
    daemon = running_daemon_of(path)
    if daemon:
        kill_server(*daemon)


def stop_daemons(*states):
    """Kills the daemons, of every build, of the given state directories that are still running (cleanup), with
    stop_daemon_of. Only for the test's own state directories: in a shared one, anyone can plant a state file that
    names a server of this user."""
    for state in states:
        for name in state_files(state):
            stop_daemon_of(os.path.join(state, name))


def readline(stream, timeout):
    """The next line of a subprocess pipe, or None if none arrives within timeout seconds (a line read later is lost)."""
    line = []
    reader = threading.Thread(target=lambda: line.append(stream.readline()), daemon=True)
    reader.start()
    reader.join(timeout)
    return line[0] if line else None


# Process measurements. Each returns None where the platform has no implementation.

if IS_WINDOWS:
    class _MemoryCounters(ctypes.Structure):
        _fields_ = [("cb", ctypes.c_ulong), ("PageFaultCount", ctypes.c_ulong), ("PeakWorkingSetSize", ctypes.c_size_t),
                    ("WorkingSetSize", ctypes.c_size_t), ("QuotaPeakPagedPoolUsage", ctypes.c_size_t), ("QuotaPagedPoolUsage", ctypes.c_size_t),
                    ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t), ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                    ("PagefileUsage", ctypes.c_size_t), ("PeakPagefileUsage", ctypes.c_size_t)]

    _kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    _kernel32.OpenProcess.restype = ctypes.c_void_p
    _psapi = ctypes.WinDLL("psapi")

    def _creation_time(handle):
        """The creation time of the process of handle, in seconds since the epoch; None on failure."""
        times = [ctypes.c_ulonglong() for _ in range(4)]
        ok = _kernel32.GetProcessTimes(ctypes.c_void_p(handle), *[ctypes.byref(t) for t in times])
        # A FILETIME counts 100 ns intervals since 1601.
        return times[0].value / 1e7 - 11644473600 if ok else None

    def _image_name(handle):
        """The file name of the executable of the process of handle; "" on failure."""
        size = ctypes.c_ulong(32768)
        buffer = ctypes.create_unicode_buffer(size.value)
        ok = _kernel32.QueryFullProcessImageNameW(ctypes.c_void_p(handle), 0, buffer, ctypes.byref(size))
        return os.path.basename(buffer.value) if ok else ""

    def _memory_counters(pid):
        handle = _kernel32.OpenProcess(0x1000 | 0x0010, False, pid)
        if not handle:
            return None
        counters = _MemoryCounters()
        counters.cb = ctypes.sizeof(_MemoryCounters)
        ok = _psapi.GetProcessMemoryInfo(ctypes.c_void_p(handle), ctypes.byref(counters), counters.cb)
        _kernel32.CloseHandle(ctypes.c_void_p(handle))
        return counters if ok else None


def _proc_status(pid, key):
    try:
        with open(f"/proc/{pid}/status") as f:
            for line in f:
                if line.startswith(key + ":"):
                    return int(line.split()[1])
    except OSError:
        pass
    return None


def working_set_mb(pid):
    if IS_WINDOWS:
        counters = _memory_counters(pid)
        return counters.WorkingSetSize / 1048576 if counters else None
    if IS_LINUX:
        kb = _proc_status(pid, "VmRSS")
        return kb / 1024 if kb is not None else None
    return None


def private_mb(pid):
    if IS_WINDOWS:
        counters = _memory_counters(pid)
        return counters.PagefileUsage / 1048576 if counters else None
    return None


def peak_working_set_mb(pid):
    if IS_WINDOWS:
        counters = _memory_counters(pid)
        return counters.PeakWorkingSetSize / 1048576 if counters else None
    if IS_LINUX:
        kb = _proc_status(pid, "VmHWM")
        return kb / 1024 if kb is not None else None
    return None


def thread_count(pid):
    if IS_WINDOWS:
        out = (_output(["powershell", "-NoProfile", "-Command", f"(Get-Process -Id {int(pid)}).Threads.Count"]) or "").strip()
        return int(out) if out.isdigit() else None
    if IS_LINUX:
        return _proc_status(pid, "Threads")
    return None


def cpu_seconds(pid):
    if IS_WINDOWS:
        handle = _kernel32.OpenProcess(0x1000, False, pid)
        if not handle:
            return None
        times = [ctypes.c_ulonglong() for _ in range(4)]
        ok = _kernel32.GetProcessTimes(ctypes.c_void_p(handle), *[ctypes.byref(t) for t in times])
        _kernel32.CloseHandle(ctypes.c_void_p(handle))
        return (times[2].value + times[3].value) / 1e7 if ok else None
    if IS_LINUX:
        try:
            with open(f"/proc/{pid}/stat") as f:
                fields = f.read().rsplit(")", 1)[1].split()
            return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")
        except (OSError, ValueError):
            return None
    return None


class Proxy:
    """An MCP client of `UnrealInsightsMCP -mcp-proxy` (or of the single-process server with mode_args=[])."""

    def __init__(self, env, mode_args=("-mcp-proxy",), exe=None):
        self.proc = subprocess.Popen([exe or EXE, *mode_args], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE, env=env)
        self.out = queue.Queue()
        self.err = []
        self.others = []
        self.pumps = [threading.Thread(target=self._pump, args=(self.proc.stdout, True), daemon=True),
                      threading.Thread(target=self._pump, args=(self.proc.stderr, False), daemon=True)]
        for pump in self.pumps:
            pump.start()
        _open_objects.append(self)

    def _pump(self, stream, is_out):
        for line in stream:
            text = line.decode("utf-8", "replace").rstrip("\r\n")
            if is_out:
                try:
                    value = json.loads(text)
                except ValueError:
                    self.err.append("stdout (not JSON): " + text)
                    continue
                # A JSON-RPC message is an object. Any other value goes with the lines that are not JSON, so that every
                # message in out has .get.
                if isinstance(value, dict):
                    self.out.put((time.monotonic(), value))
                else:
                    self.err.append("stdout (not a JSON object): " + text)
            else:
                self.err.append(text)

    def send(self, obj):
        self.proc.stdin.write((json.dumps(obj) + "\n").encode())
        self.proc.stdin.flush()
        return time.monotonic()

    def request(self, rid, method, params=None):
        msg = {"jsonrpc": "2.0", "id": rid, "method": method}
        if params is not None:
            msg["params"] = params
        return self.send(msg)

    def call(self, rid, name, args):
        return self.request(rid, "tools/call", {"name": name, "arguments": args})

    def cancel(self, rid):
        return self.send({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": rid, "reason": "test"}})

    def wait_for(self, rid, timeout):
        """(time received, message) of the response to rid, or None."""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                received, msg = self.out.get(timeout=max(0.01, deadline - time.monotonic()))
            except queue.Empty:
                break
            if same_id(msg.get("id"), rid):
                return received, msg
            self.others.append(msg)
        return None

    def rpc(self, rid, method, params=None, timeout=60):
        self.request(rid, method, params)
        r = self.wait_for(rid, timeout)
        return r[1] if r else None

    def tool(self, rid, name, args, timeout=600):
        self.call(rid, name, args)
        r = self.wait_for(rid, timeout)
        return r[1] if r else None

    def tool_result(self, rid, name, args, timeout=600):
        """The tool's JSON result, or the raw response (an error) or None."""
        msg = self.tool(rid, name, args, timeout)
        return tool_json(msg) if msg and "result" in msg else msg

    def collect(self, seconds):
        """Every message that arrives within the next seconds."""
        end = time.monotonic() + seconds
        got = []
        while time.monotonic() < end:
            try:
                got.append(self.out.get(timeout=0.05)[1])
            except queue.Empty:
                pass
        return got

    def ping_latency(self, rid, timeout=30):
        """Seconds until the ping was answered with a result; None for no answer or an error."""
        start = time.monotonic()
        answer = self.rpc(rid, "ping", timeout=timeout)
        return time.monotonic() - start if answer is not None and "result" in answer else None

    def close(self, timeout=60):
        """Closes stdin and waits for the exit, then for the last output lines; returns the exit code, None if killed."""
        try:
            self.proc.stdin.close()
        except OSError:
            pass
        try:
            code = self.proc.wait(timeout)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            code = None
        for pump in self.pumps:
            pump.join(5)
        return code


def same_id(a, b):
    """JSON-RPC ids match exactly; in Python True == 1 and 1.0 == 1."""
    return type(a) is type(b) and a == b


def tool_json(msg):
    """The JSON of a tools/call result; {"error": ...} for no response, a JSON-RPC error, or a result that is not JSON."""
    if not msg:
        return {"error": "no response"}
    if "result" not in msg:
        return {"error": msg.get("error", msg)}
    try:
        return json.loads(msg["result"]["content"][0]["text"])
    except (KeyError, IndexError, TypeError, ValueError) as e:
        return {"error": f"unexpected result ({e!r}): {json.dumps(msg)[:200]}"}


def session_info(proxy, rid):
    """trace_session_info through call_tool (the tool-search default)."""
    return proxy.tool_result(rid, "call_tool", {"toolset_name": "trace-cpu", "tool_name": "trace_session_info", "arguments": {}}, timeout=60)


def read_line(sock, timeout=5, limit=1 << 20):
    sock.settimeout(timeout)
    data = b""
    try:
        while not data.endswith(b"\n") and len(data) < limit:
            chunk = sock.recv(65536)
            if not chunk:
                break
            data += chunk
    except OSError:
        pass
    return data


def raw_connection(st, conversation, token=None, eager_tools=False, **fields):
    """A connection to the daemon of state st that sent a hello; returns (socket, reply line). The reply is b"" if the
    daemon closed the connection without one."""
    sock = socket.create_connection(("127.0.0.1", st["port"]), timeout=15)
    hello = {"uimcp": "hello", "protocol": 1, "token": st["token"] if token is None else token, "build": st["build"],
             "pid": os.getpid(), "workspace": "", "conversation": conversation, "eager_tools": eager_tools}
    hello.update(fields)
    try:
        sock.sendall((json.dumps(hello) + "\n").encode())
    except OSError:
        # A daemon that rejects an oversized hello closes the connection before reading all of it.
        pass
    return sock, read_line(sock)


def has_unread(sock):
    """Whether data waits unread in sock, without reading it; False if none, or if the connection is closed."""
    timeout = sock.gettimeout()
    sock.setblocking(False)
    try:
        return bool(sock.recv(1, socket.MSG_PEEK))
    except OSError:
        return False
    finally:
        sock.settimeout(timeout)


def parse_line(line):
    """A JSON object from a reply line; {} for an empty, partial or non-JSON line."""
    try:
        value = json.loads(line)
    except ValueError:
        return {}
    return value if isinstance(value, dict) else {}


class FakeDaemon:
    """A listener on 127.0.0.1 that plays a daemon taken over by another process. For each connection it reads the
    hello, then either sends a welcome with daemon_token and records everything sent after it (mode "welcome"), sends
    flood_mb MB without a newline and holds the connection open (mode "flood"), or sends one byte every 0.5 s without
    a newline (mode "drip")."""

    def __init__(self, mode="welcome", build="", daemon_token="B" * 64, flood_mb=300):
        self.mode, self.build, self.daemon_token, self.flood_mb = mode, build, daemon_token, flood_mb
        self.hellos = []
        self.received = []
        # When the peer closed a connection in mode "drip" (time.monotonic()).
        self.dropped_at = []
        self.conns = []
        self.stop_event = threading.Event()
        self.sock = socket.socket()
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(16)
        self.port = self.sock.getsockname()[1]
        threading.Thread(target=self._accept, daemon=True).start()
        _open_objects.append(self)

    def state(self, token="A" * 64, daemon_token="C" * 64, pid=None):
        """A state file's content that names this listener. The pid is alive (this test's, by default), as it would be
        after a crashed daemon's pid was reused; stop_daemons never kills the test's own pid."""
        return {"pid": pid or os.getpid(), "port": self.port, "token": token, "daemon_token": daemon_token, "build": self.build}

    def _accept(self):
        self.sock.settimeout(0.2)
        while not self.stop_event.is_set():
            try:
                conn, _ = self.sock.accept()
            except OSError:
                continue
            self.conns.append(conn)
            threading.Thread(target=self._serve, args=(conn,), daemon=True).start()

    def _serve(self, conn):
        try:
            # What a proxy sent after its hello without waiting for the welcome counts as forwarded.
            hello, newline, rest = read_line(conn, 5).partition(b"\n")
            self.hellos.append(hello + newline)
            if rest:
                self.received.append(rest)
            if self.mode == "welcome":
                welcome = {"uimcp": "welcome", "protocol": 1, "build": self.build, "pid": os.getpid(), "daemon_token": self.daemon_token}
                conn.sendall((json.dumps(welcome) + "\n").encode())
                conn.settimeout(0.5)
                while not self.stop_event.is_set():
                    try:
                        data = conn.recv(65536)
                    except socket.timeout:
                        continue
                    if not data:
                        break
                    self.received.append(data)
            elif self.mode == "drip":
                # A welcome that never ends, but arrives slowly enough that its size never reaches a limit.
                try:
                    while not self.stop_event.wait(0.5):
                        conn.sendall(b"x")
                except OSError:
                    # The peer closed the connection.
                    self.dropped_at.append(time.monotonic())
            else:
                # Blocks while the proxy does not read, instead of timing out and closing (read_line set a timeout).
                conn.settimeout(None)
                chunk = b"x" * (1024 * 1024)
                for _ in range(self.flood_mb):
                    if self.stop_event.is_set():
                        break
                    conn.sendall(chunk)
                self.stop_event.wait()
        except OSError:
            pass
        conn.close()

    def close(self):
        self.stop_event.set()
        self.sock.close()
        for conn in self.conns:
            try:
                conn.close()
            except OSError:
                pass


def write_state_file(state, content):
    """Writes daemon-<build>.json into state (created private), as a daemon would."""
    os.makedirs(state, exist_ok=True)
    path = os.path.join(state, f"daemon-{content['build']}.json")
    with open(path, "w") as f:
        json.dump(content, f)
    if not IS_WINDOWS:
        os.chmod(state, 0o700)
        os.chmod(path, 0o600)
    return path


def current_build_id():
    """The build id of EXE, from the state file of a daemon started for it in a scratch state directory. Fatal if that
    fails: a state file planted under a wrong name would test nothing."""
    probe = fresh_state("build_id_probe")
    proxy = Proxy(env_for(probe, "build-id-probe", grace=1))
    proxy.rpc(1, "ping", timeout=60)
    st = daemon_state(probe)
    proxy.close()
    return need(st and st.get("build"), "the build id, from the state file of a probe daemon")


def _watch_runner(pid, started):
    """Under run_tests.py: once run_tests.py is gone without having stopped this script (killed with SIGKILL, or
    without its process tree on Windows), cleans up as the exit handlers would, and exits. Gone means not seen
    running 3 times in a row: on Mac a ps that fails once does not count."""
    misses = 0
    while misses < 3:
        time.sleep(1)
        misses = 0 if is_running(pid, started) else misses + 1
    print("run_tests.py is gone: cleaning up and exiting", flush=True)
    _close_open_objects()
    os._exit(1)


# "<pid> <start time>" of run_tests.py, which runs this script.
_RUNNER = os.environ.get("UIMCP_TEST_RUNNER", "").split()
try:
    _runner = (int(_RUNNER[0]), float(_RUNNER[1])) if len(_RUNNER) == 2 else None
except ValueError:
    _runner = None
if _runner:
    threading.Thread(target=_watch_runner, args=_runner, daemon=True).start()
