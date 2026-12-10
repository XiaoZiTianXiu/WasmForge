"""A client that stops reading its responses must not stall the daemon for the other clients. Any platform."""
import json
import time

from common import (Proxy, check, daemon_log, daemon_state, env_for, fatal, fresh_state, has_unread, is_running,
                    kill_server, need, need_daemon_state, process_start_time, raw_connection, report, require_exe,
                    section, stop_daemons, wait_until)

require_exe()
state = fresh_state("stalled_client")
# B's ping takes about 1 ms; a daemon whose main thread waits on A's full socket answers late or never.
MAX_LATENCY_SECONDS = 1.0

section("client A stops reading; client B is still served")
b = Proxy(env_for(state, "stall-b"))
need(b.rpc(1, "ping", timeout=30), "client B answered before the stall")
st = need_daemon_state(state)
# The exit check below and the cleanup kill need it.
started = need(process_start_time(st["pid"]), f"the start time of the daemon (pid {st['pid']})")
a, reply = raw_connection(st, "stall-a", eager_tools=True)
# Without A, nothing would stall the daemon, and B's check below would pass without testing anything.
if b"welcome" not in reply:
    fatal(f"client A welcomed (reply: {reply[:80]!r})")
# About 1200 x 30 KB of responses that A never reads: far more than the sockets hold, so A's socket is full. The daemon
# builds them in about a second.
a.settimeout(30)
try:
    a.sendall("".join(json.dumps({"jsonrpc": "2.0", "id": 1000 + i, "method": "tools/list"}) + "\n" for i in range(1200)).encode())
except OSError as e:
    fatal(f"client A's requests were sent ({e!r})")
time.sleep(3)
need(has_unread(a), "responses wait unread at client A")
need("not read by the client" not in daemon_log(state), "the daemon has not dropped client A")
# The daemon serves requests in the order they arrive, so on a slow machine this ping can wait for A's last requests;
# a daemon that waits on A's full socket never answers it. The next one is timed.
need("result" in (b.rpc(2, "ping", timeout=60) or {}), "client B answered at all while A is stalled")
latency = b.ping_latency(3, timeout=15)
check(latency is not None and latency < MAX_LATENCY_SECONDS,
      f"client B answered within {MAX_LATENCY_SECONDS:.0f} s while A is stalled ({latency if latency is None else round(latency, 3)} s)")
# By the daemon that A stalls, not by a new one that B's proxy started after a crash.
serving = daemon_state(state) or {}
check(is_running(st["pid"], started) and serving.get("pid") == st["pid"],
      f"the daemon that serves A still serves B (pid {st['pid']}; the state file names {serving.get('pid')})")
b.close()

section("both clients gone: the daemon exits after its grace")
a.close()
check(wait_until(lambda: not is_running(st["pid"], started), 15, 0.25), "daemon exited after both clients left")
kill_server(st["pid"], started)
# A daemon that B's proxy started after a crash.
stop_daemons(state)

report()
