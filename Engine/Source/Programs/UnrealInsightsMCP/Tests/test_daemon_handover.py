"""Handover between daemons: a new daemon waits for the single-instance lock of one that is going away, and replaces
a state file that a proxy holds open. Any platform; the second check matters on Windows, where a file that is open
without FILE_SHARE_DELETE cannot be replaced."""
import ctypes
import os
import signal
import threading
import time

from common import (IS_WINDOWS, Proxy, check, current_build_id, daemon_log, daemon_state, env_for, exited_pid, fatal,
                    fresh_state, info, is_running, kill_at_exit, kill_server, need, need_daemon_state,
                    process_start_time, report, require_exe, section, signal_server, state_files, stop_daemons,
                    wait_until, write_state_file)

require_exe()
# The old daemon is killed this long after the new proxy starts; the new daemon cannot answer before.
KILL_AFTER_SECONDS = 3.0


def suspend(pid, started):
    """Suspends the old daemon, pid that started at started (its process_start_time), never a process that got its pid
    since."""
    if IS_WINDOWS:
        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.OpenProcess.restype = ctypes.c_void_p
        handle = kernel32.OpenProcess(0x0800, False, pid)  # PROCESS_SUSPEND_RESUME
        if not handle:
            fatal(f"OpenProcess of the old daemon (error {ctypes.get_last_error()})")
        try:
            # The handle keeps the pid from going to another process, so this checks the process that it opened.
            if not is_running(pid, started):
                fatal(f"the old daemon (pid {pid}) still ran when it was to be suspended")
            status = ctypes.WinDLL("ntdll").NtSuspendProcess(ctypes.c_void_p(handle))
        finally:
            kernel32.CloseHandle(ctypes.c_void_p(handle))
        if status != 0:
            fatal(f"NtSuspendProcess suspended the old daemon (NTSTATUS 0x{status & 0xFFFFFFFF:08x})")
    elif not signal_server(pid, started, signal.SIGSTOP):
        fatal(f"the old daemon (pid {pid}) still ran when it was to be suspended")


section("a new daemon waits for the lock of a daemon that is going away")
state_lock = state = fresh_state("handover_lock")
p = Proxy(env_for(state, "handover", grace=30))
need(p.rpc(1, "ping"), "proxy answered")
old = need_daemon_state(state)
# Without it nothing could end the daemon once it is suspended: kill_at_exit, the timer and stop_daemons all need it.
old_started = need(process_start_time(old["pid"]), f"the start time of the old daemon (pid {old['pid']})")
files = need(state_files(state), f"the old daemon's state file in {state}")
p.close()
# The old daemon has deleted its state file but still holds the lock (here: suspended in that state). Nothing but the
# timer below would end a suspended daemon, so it is also killed when the script exits, however it exits.
kill_at_exit(old["pid"])
suspend(old["pid"], old_started)
os.remove(os.path.join(state, files[0]))
p = Proxy(env_for(state, "handover-2"))
t0 = time.monotonic()
threading.Timer(KILL_AFTER_SECONDS, lambda: kill_server(old["pid"], old_started)).start()
answer = p.rpc(1, "ping", timeout=25)
elapsed = time.monotonic() - t0
new = daemon_state(state) or {}
check(answer is not None and "result" in answer and KILL_AFTER_SECONDS - 0.5 <= elapsed < 10,
      f"ping answered once the old daemon released the lock ({round(elapsed, 1)} s; the old one was killed after {KILL_AFTER_SECONDS:.0f} s)")
check(new.get("pid") not in (None, old["pid"]), f"by a new daemon (pid {new.get('pid')}, the old one was {old['pid']})")
p.close()

section("the state file is replaced while a proxy holds the old one open")
state = fresh_state("handover_replace")
build = current_build_id()
stale = write_state_file(state, {"pid": exited_pid(), "port": 1, "token": "A" * 64, "daemon_token": "C" * 64, "build": build})
held = open(stale, "rb")  # no FILE_SHARE_DELETE on Windows, like UE's readers
replacing = []
answered = threading.Event()


def close_when_replacing():
    # The new daemon writes daemon-<build>.json.<pid>.tmp and renames it over the held file; on Windows that waits
    # for the handle, so the handle is closed only once the daemon is trying. Elsewhere the rename does not wait.
    replacing.append(wait_until(lambda: answered.is_set() or any(f.endswith(".tmp") for f in os.listdir(state)), 30, 0.01)
                     and not answered.is_set())
    time.sleep(0.3)
    held.close()


closer = threading.Thread(target=close_when_replacing)
closer.start()
p = Proxy(env_for(state, "handover-replace"))
t0 = time.monotonic()
answer = p.rpc(1, "ping", timeout=25)
answered.set()
check(answer is not None and "result" in answer, f"ping answered ({round(time.monotonic() - t0, 1)} s)")
check("cannot write the state file" not in daemon_log(state), "daemon log: no state-file write failure")
closer.join(35)
if IS_WINDOWS:
    check(replacing == [True], "the daemon tried to replace the state file while it was still held")
else:
    info(f"the replacement waited for the held file: {replacing == [True]} (only Windows makes it wait)")
p.close()
# The new daemons of both sections.
stop_daemons(state_lock, state)

report()
