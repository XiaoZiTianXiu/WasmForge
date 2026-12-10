"""Windows: a proxy whose parent exited before the proxy started (no handle keeps the parent's process object, so its
pid may even be reused) exits, although its stdin stays open. Windows does not reparent orphans, so the proxy has to
notice this itself. The case of a parent that exits later is in test_proxy_daemon.py, section H."""
import ctypes
import os
import re
import time

from common import (EXE, PY, STATE_ROOT, check, env_for, fatal, fresh_state, is_running, kill_at_exit, kill_server,
                    process_start_time, report, require_exe, require_platform, run_exe, section, stop_daemons, wait_until)

require_platform("Win64")
require_exe()
import msvcrt  # noqa: E402

section("a proxy started after its parent exited")
state = fresh_state("orphan")
proxy_log = STATE_ROOT / "orphan_proxy_stderr.log"
try:
    proxy_log.unlink(missing_ok=True)
except OSError as e:
    fatal(f"{proxy_log} deleted (a proxy of an earlier run may still have it open: {e})")
r_fd, w_fd = os.pipe()
handle = msvcrt.get_osfhandle(r_fd)
os.set_handle_inheritable(handle, True)
# The launcher starts the proxy suspended and exits. subprocess.run drops its handle to the launcher when it returns:
# a handle would keep the launcher's process object, and with it the parent pid, alive.
launcher = ("import msvcrt, os, subprocess, sys\n"
            "fd = msvcrt.open_osfhandle(int(sys.argv[1]), os.O_RDONLY)\n"
            "err = open(sys.argv[3], 'wb')\n"
            "p = subprocess.Popen([sys.argv[2], '-mcp-proxy'], stdin=fd, stdout=subprocess.DEVNULL, stderr=err, creationflags=0x4)\n"
            "print(p.pid, flush=True)\n"
            "os._exit(0)\n")
launched = run_exe([PY, "-c", launcher, str(handle), EXE, str(proxy_log)], text=True, close_fds=False,
                   env=env_for(state, "orphan"), timeout=60)
if launched.returncode != 0 or not launched.stdout.strip().isdigit():
    # The proxy, if the launcher started it, is suspended: nothing else would ever end it.
    printed = re.match(r"\s*(\d+)", launched.stdout)
    if printed:
        kill_server(int(printed.group(1)), process_start_time(int(printed.group(1))))
    fatal(f"the launcher started the proxy (exit {launched.returncode}, stdout {launched.stdout!r}, stderr {launched.stderr.strip()[-300:]!r})")
orphan = int(launched.stdout.strip())
started = process_start_time(orphan)
# Suspended, so nothing but this ends it if the script stops early. Under run_tests.py its job ends it too (the
# launcher and the proxy are in the script's job, although the launcher has exited); a script run on its own has no job.
kill_at_exit(orphan)
time.sleep(1)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.OpenProcess.restype = ctypes.c_void_p
process = kernel32.OpenProcess(0x0800 | 0x1000, False, orphan)  # PROCESS_SUSPEND_RESUME | PROCESS_QUERY_LIMITED_INFORMATION
if not process:
    # Read before kill_server, whose own calls would replace it.
    error = ctypes.get_last_error()
    kill_server(orphan, started)
    fatal(f"OpenProcess of the suspended proxy (error {error})")
status = ctypes.WinDLL("ntdll").NtResumeProcess(ctypes.c_void_p(process))
kernel32.CloseHandle(ctypes.c_void_p(process))
if status != 0:
    kill_server(orphan, started)
    fatal(f"NtResumeProcess resumed the proxy (NTSTATUS 0x{status & 0xFFFFFFFF:08x})")
# By its pid and its start time: no handle keeps the proxy's process object, so its pid can go to another process.
exited = wait_until(lambda: not is_running(orphan, started), 8, 0.2)
check(exited, "the proxy exited within 8 s although its stdin is still open")
if not exited:
    kill_server(orphan, started)
# Any early exit would pass the check above; the proxy says why it exited.
logged = proxy_log.read_text(errors="replace") if proxy_log.exists() else ""
check("the process that started it is gone" in logged, f"the proxy exited because its parent was gone (its stderr: {logged.strip()[-200:]!r})")
os.close(w_fd)
os.close(r_fd)
stop_daemons(state)

report()
