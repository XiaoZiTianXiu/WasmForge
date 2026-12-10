"""A client that never reads and never closes its socket: over 1 GB of unread responses makes the daemon drop its
connection, and the daemon still shuts down after its grace once the other clients leave, although that client's
socket stays open (before the sockets were non-blocking, ending such a connection could hang on Windows). Heavy: the
daemon holds about 1.2 GB, which is checked on Windows and Linux. Any platform."""
import json
import time

from common import (IS_LINUX, IS_WINDOWS, Proxy, check, daemon_log, daemon_state, env_for, fatal, fresh_state, info,
                    is_running, kill_server, need, need_daemon_state, peak_working_set_mb, process_start_time,
                    raw_connection, report, require_exe, section, stop_daemons, wait_until, working_set_mb)

require_exe()
state = fresh_state("unread_cap")

b = Proxy(env_for(state, "cap-b"))
need(b.rpc(1, "ping", timeout=30), "client B answered")
st = need_daemon_state(state)
# The survival check below and the cleanup kill need it.
started = need(process_start_time(st["pid"]), f"the start time of the daemon (pid {st['pid']})")

section("client A requests far more than 1 GB of responses and never reads them")
a, reply = raw_connection(st, "cap-a", eager_tools=True)
if b"welcome" not in reply:
    fatal(f"client A welcomed (reply: {reply[:80]!r})")
t0 = time.monotonic()
# The daemon reads A's requests while it builds the responses; it may also drop A before it has read them all.
a.settimeout(120)
try:
    for start in range(0, 48000, 1000):
        a.sendall("".join(json.dumps({"jsonrpc": "2.0", "id": 100000 + i, "method": "tools/list"}) + "\n" for i in range(start, start + 1000)).encode())
except OSError as e:
    info(f"sending A's requests stopped after {round(time.monotonic() - t0, 1)} s: {e!r}")
dropped = wait_until(lambda: "not read by the client" in daemon_log(state), 300, 1)
peak = peak_working_set_mb(st["pid"])
check(dropped, f"connection A dropped over the cap after {round(time.monotonic() - t0, 1)} s (daemon peak working set {peak and round(peak)} MB)")
if peak is not None:
    # The cap is 1 GB of queued responses: a much smaller one drops A early, a larger one (or none) holds far more.
    check(900 <= peak <= 1600, f"the daemon held about the cap before it dropped A (peak working set {round(peak)} MB, expected 900 to 1600)")
elif IS_WINDOWS or IS_LINUX:
    check(False, f"the daemon's peak working set read (pid {st['pid']})")
else:
    info("skipped: the size of the cap; the daemon's peak working set is read on Windows and Linux only")
time.sleep(5)
ws = working_set_mb(st["pid"])
info(f"daemon working set 5 s after the drop: {ws and round(ws)} MB")
latency = b.ping_latency(2, timeout=60)
check(latency is not None, f"client B answered after the drop ({latency if latency is None else round(latency, 3)} s)")
# By the daemon that dropped A. One that crashed while it ended A's connection would be replaced by a new daemon, which
# would answer B and exit after its grace below, as if nothing had happened.
serving = daemon_state(state) or {}
check(is_running(st["pid"], started) and serving.get("pid") == st["pid"],
      f"the daemon that dropped A survived it (pid {st['pid']}; the state file names {serving.get('pid')})")
b.close()

section("A, dropped by the daemon, keeps its socket open: the daemon still shuts down after its grace")
t1 = time.monotonic()
gone = wait_until(lambda: not is_running(st["pid"], started), 20, 0.25)
check(gone, f"daemon exited with A's socket still open ({round(time.monotonic() - t1, 1)} s after B left, grace 3 s)")
if not gone:
    kill_server(st["pid"], started)
a.close()
# A daemon that B's proxy started after a crash.
stop_daemons(state)

report()
