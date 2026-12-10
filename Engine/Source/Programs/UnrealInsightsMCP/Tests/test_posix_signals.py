"""Linux and Mac: the state file is readable by the user only, and SIGTERM stops the daemon even while a client that
never reads is connected."""
import json
import os
import signal
import stat
import time

from common import (Proxy, check, daemon_log, env_for, fatal, fresh_state, has_unread, is_running, kill_server, need,
                    need_daemon_state, process_start_time, raw_connection, report, require_exe, require_platform,
                    section, signal_server, state_files, wait_until)

require_platform("Linux", "Mac")
require_exe()
state = fresh_state("posix_signals")

section("the state file")
p = Proxy(env_for(state, "posix-b"))
need(p.rpc(1, "ping", timeout=60), "the proxy started the daemon and answered a ping")
files = need(state_files(state), f"the daemon's state file in {state}")
mode = stat.S_IMODE(os.stat(os.path.join(state, files[0])).st_mode)
check(mode == 0o600, f"state file mode 0600 (got {oct(mode)})")
check(stat.S_IMODE(os.stat(state).st_mode) == 0o700, "state directory mode 0700")

section("SIGTERM with a client that never reads still connected")
st = need_daemon_state(state)
started = process_start_time(st["pid"])
a, reply = raw_connection(st, "posix-a", eager_tools=True)
if b"welcome" not in reply:
    fatal(f"raw client welcomed (reply: {reply[:80]!r})")
# The daemon reads the requests while it builds the responses that A never reads, so the send can take a while.
a.settimeout(60)
try:
    a.sendall("".join(json.dumps({"jsonrpc": "2.0", "id": 200000 + i, "method": "tools/list"}) + "\n" for i in range(4000)).encode())
except OSError as e:
    fatal(f"the requests of the client that never reads were sent ({e!r})")
time.sleep(3)
# About 120 MB of responses, far more than the sockets hold and under the daemon's 1 GB cap: A's socket is full, and
# the daemon has not dropped A. Without that, this would be a SIGTERM test like any other.
need(has_unread(a), "responses wait unread at the client that never reads")
need("not read by the client" not in daemon_log(state), "the daemon has not dropped the client that never reads")
need(signal_server(st["pid"], started, signal.SIGTERM), f"the daemon (pid {st['pid']}) still ran and got the SIGTERM")
t0 = time.monotonic()
stopped = wait_until(lambda: not is_running(st["pid"], started), 10)
check(stopped, f"SIGTERM stopped the daemon ({round(time.monotonic() - t0, 2)} s)")
log = daemon_log(state)
check("termination requested" in log and log.rstrip().endswith("Daemon stopped"), "daemon log: termination requested, then stopped")
# Otherwise the next proxy would find a state file whose daemon is gone.
check(not state_files(state), "the daemon removed its state file")
if not stopped:
    kill_server(st["pid"], started)
a.close()
p.close()

report()
