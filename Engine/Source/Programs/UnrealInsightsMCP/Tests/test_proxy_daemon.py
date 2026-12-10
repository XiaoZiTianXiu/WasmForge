"""Proxy and daemon end to end: batch order, lifecycle, cold/warm start, conversations, per-connection
settings, hello checks, a daemon killed mid-request, orphaned proxies, single-process mode, edge cases.
Sections that need a trace file are skipped without one (UIMCP_TEST_TRACE, UIMCP_TEST_MEMORY_TRACE)."""
import json
import os
import socket
import subprocess
import time

from common import (EXE, INIT, IS_LINUX, IS_WINDOWS, MEMORY_TRACE, PY, SMALL_TRACE, STATE_ROOT, Proxy, check, daemon_log,
                    daemon_state, delete_file, env_for, exited_pid, fatal, fresh_state, have_trace, info, is_running,
                    json_lines, kill_server, need, need_daemon_state, parse_line, private_mb, process_start_time,
                    readline, report, require_exe, run_exe, section, session_info, stop_daemons, tool_json, wait_until,
                    working_set_mb, write_state_file)

require_exe()
# The grace of the daemons below that do not set one: env_for's default.
GRACE = 3


def tools_listed(response):
    """The number of tools in a tools/list response; None for no response or an error."""
    return len(response["result"].get("tools", [])) if response and "result" in response else None

section("A. piped batch through the proxy: order, exit code, initialize answered locally")
state_a = state = fresh_state("proxy_daemon_a")
batch = (json.dumps({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": INIT}) + "\nnot json\n"
         + json.dumps({"jsonrpc": "2.0", "id": 2, "method": "tools/list"}) + "\n" + json.dumps({"jsonrpc": "2.0", "id": 3, "method": "ping"}) + "\n")
p = run_exe([EXE, "-mcp-proxy"], input=batch.encode(), env=env_for(state, "a-conv", grace=2), timeout=120, cwd=str(STATE_ROOT))
lines, not_json = json_lines(p.stdout)
check(not not_json, f"stdout carries only JSON-RPC lines (others: {not_json[:2]})")
check(p.returncode == 0, f"proxy exit code 0 (got {p.returncode})")
check([m.get("id") for m in lines] == [1, None, 2, 3], f"responses in order 1, parse error, 2, 3 (got {[m.get('id') for m in lines]})")
check(len(lines) > 2 and lines[1].get("error", {}).get("code") == -32700, "parse error -32700 from the daemon")
check(len(lines) > 2 and tools_listed(lines[2]) == 4, "tool-search tools/list: 4 tools")
no_session = env_for(state, None, grace=2)
run_exe([EXE, "-mcp-proxy"], input=batch.encode(), env=no_session, timeout=120)
run_exe([EXE, "-mcp-proxy"], input=batch.encode(), env=dict(no_session, CLAUDE_PROJECT_DIR="/proj/demo"), timeout=120)
# The last proxy has exited: the daemon's grace runs from here.
last_proxy_exited = time.monotonic()
log = daemon_log(state)
check("conversation 'a-conv', workspace ''" in log, "conversation from CLAUDE_CODE_SESSION_ID, no workspace")
check("conversation 'proxy-" in log, "no workspace and no session id: a conversation key of the proxy's own")
check("conversation '/proj/demo', workspace '/proj/demo'" in log, "workspace from CLAUDE_PROJECT_DIR; the conversation falls back to it")

section("B. daemon lifecycle: grace expiry, exit, state file removed")
st = need_daemon_state(state)
started = process_start_time(st["pid"])
# Neither before its grace is over nor long after.
time.sleep(max(0.0, last_proxy_exited + 1.0 - time.monotonic()))
check(is_running(st["pid"], started), "daemon still running 1 s after the last proxy exited (grace 2 s)")
gone = wait_until(lambda: not is_running(st["pid"], started), 2 + 4, 0.05)
exited_after = time.monotonic() - last_proxy_exited
# The grace starts when the proxy closes its connection, a little before the proxy has exited and been reaped.
check(gone and exited_after >= 1.2, f"daemon exited after its 2 s grace ({exited_after:.2f} s after the last proxy exited)")
check(daemon_state(state) is None, "state file removed")
check("no connection for 2 s; shutting down" in daemon_log(state) and "Daemon stopped" in daemon_log(state), "daemon log: grace shutdown")
# Until a proxy connects, a daemon waits at least 10 s, so that the proxy that started it can connect: also with a
# grace of 1 s. A daemon that lost the start race exits 0 at once, so the time and its log line tell the two apart.
daemons_started = daemon_log(state).count("Daemon started")
t0 = time.monotonic()
d = subprocess.Popen([EXE, "-mcp-daemon"], env=env_for(state, "x", grace=1), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    code = d.wait(30)
except subprocess.TimeoutExpired:
    d.kill()
    d.wait(10)
    code = None
elapsed = time.monotonic() - t0
check(code == 0 and 9.5 <= elapsed < 20 and daemon_log(state).count("Daemon started") == daemons_started + 1,
      f"a daemon started directly, which no proxy connects to, waits 10 s, then exits 0 ({elapsed:.1f} s, exit {code})")

section("C. cold and warm start: initialize latency, daemon reuse, memory")
state = fresh_state("proxy_daemon_c")
p1 = Proxy(env_for(state, "c1"))
t0 = time.monotonic(); r = p1.rpc(1, "initialize", INIT)
latency = time.monotonic() - t0
check(r is not None and latency < 1.0, f"initialize answered in {latency:.3f} s with no daemon running")
t0 = time.monotonic(); r = p1.rpc(2, "ping")
cold_start = time.monotonic() - t0
# The daemon's result: a proxy that cannot reach a daemon answers with an error of its own (-32000), and quickly.
need("result" in (r or {}), f"first forwarded request answered by the daemon (cold start, {cold_start:.2f} s; {str(r)[:100]})")
info(f"first forwarded request answered {cold_start:.2f} s after it was sent (daemon cold start)")
dpid = need_daemon_state(state)["pid"]
p2 = Proxy(env_for(state, "c2"))
t0 = time.monotonic(); r = p2.rpc(1, "ping")
latency = time.monotonic() - t0
check(r is not None and "result" in r and latency < 1.0, f"second proxy: the daemon's ping result in {latency:.3f} s (warm daemon; {str(r)[:100]})")
check((daemon_state(state) or {}).get("pid") == dpid and daemon_log(state).count("Daemon started") == 1, "both proxies share one daemon")
# The proxy answers initialize itself, so it does not wait for a daemon: with none reachable at all (the state
# directory is a file), initialize still gets its result, and a forwarded request an error.
not_a_directory = os.path.join(state, "not_a_directory")
open(not_a_directory, "w").close()
p = run_exe([EXE, "-mcp-proxy"], input=(json.dumps({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": INIT}) + "\n"
                                        + json.dumps({"jsonrpc": "2.0", "id": 2, "method": "ping"}) + "\n").encode(),
            env=env_for(not_a_directory, "c-no-daemon"), timeout=60)
answers = {m.get("id"): m for m in json_lines(p.stdout)[0]}
check("serverInfo" in answers.get(1, {}).get("result", {}) and answers.get(2, {}).get("error", {}).get("code") == -32000,
      f"with no daemon reachable, the proxy answers initialize itself and the ping with -32000 (exit {p.returncode}, {list(answers.values())})")
time.sleep(1)
ws_p, ws_d = working_set_mb(p1.proc.pid), working_set_mb(dpid)
if ws_p is not None and ws_d is not None:
    info(f"working set: proxy {ws_p:.1f} MB, idle daemon {ws_d:.1f} MB; private: proxy {private_mb(p1.proc.pid) or 0:.1f} MB, daemon {private_mb(dpid) or 0:.1f} MB")
if ws_p is not None:
    check(ws_p < 40, f"proxy working set under 40 MB ({ws_p:.1f} MB)")
elif IS_WINDOWS or IS_LINUX:
    check(False, f"the proxy's working set read (pid {p1.proc.pid})")
else:
    info("skipped: the proxy's working set; it is read on Windows and Linux only")

section("D. conversations: isolated sessions, reconnect within grace, expiry after grace")
if not have_trace(SMALL_TRACE):
    info("skipped: set UIMCP_TEST_TRACE to a small trace file")
else:
    r = p1.tool(10, "trace_open", {"file_path": SMALL_TRACE}, timeout=300)
    check(r is not None and "error" not in tool_json(r), "conversation c1 opened the trace")
    check("No trace loaded" in json.dumps(session_info(p2, 11)), "conversation c2 sees no trace")
    info1 = session_info(p1, 12)
    check(isinstance(info1, dict) and "error" not in info1, "conversation c1 still has its trace")
    # A second client of conversation c1 at the same time, as in an overlapping /mcp reconnect: the session stays
    # while either is connected, also past the grace of the one that left.
    c1b = Proxy(env_for(state, "c1"))
    need(c1b.ping_latency(1, timeout=30) is not None, "a second proxy of conversation c1 answered")
    check(p1.close() == 0, "proxy c1 exits 0")
    time.sleep(GRACE + 1.5)
    info1c = session_info(c1b, 2)
    check(isinstance(info1c, dict) and "error" not in info1c and "opened by conversation 'c1': no conversation used it" not in daemon_log(state),
          "c1's session stays past the grace while its second client is connected")
    c1b.close()
    p1 = Proxy(env_for(state, "c1"))
    info1b = session_info(p1, 1)
    check(isinstance(info1b, dict) and "error" not in info1b, "reconnected c1 within the grace: trace still loaded, no trace_open")
    p1.close()
    # p2 keeps the daemon alive while c1's session expires.
    time.sleep(GRACE + 1.5)
    p2.rpc(20, "ping")  # lets the daemon's pump run
    time.sleep(0.3)
    check("opened by conversation 'c1': no conversation used it" in daemon_log(state), "c1's session freed after the grace while c2 stays connected")
    p1 = Proxy(env_for(state, "c1"))
    check("No trace loaded" in json.dumps(session_info(p1, 1)), "c1 reconnecting after the grace: no trace")
p1.close()

section("E. per-connection settings on one daemon: eager vs tool-search")
pe = Proxy(env_for(state, "e1", UNREAL_INSIGHTS_MCP_EAGER_TOOLS="1"))
re_ = pe.rpc(1, "tools/list"); rt = p2.rpc(21, "tools/list")
single = Proxy(env_for(state, "e-single", UNREAL_INSIGHTS_MCP_EAGER_TOOLS="1"), mode_args=())
rs = single.rpc(1, "tools/list")
single.close()
all_tools = tools_listed(rs)
check(all_tools is not None and tools_listed(re_) == all_tools,
      f"eager proxy lists every tool, as the eager single-process server does ({all_tools}; got {tools_listed(re_)})")
check(tools_listed(rt) == 4, "tool-search proxy on the same daemon lists 4")
# What a connection may call follows its own setting, not one of the daemon's: toolset tools directly only when
# eager, the meta-tools only in tool-search mode.
direct = pe.tool(2, "trace_session_info", {}, timeout=60)
check(direct is not None and "result" in direct and "No trace loaded" in json.dumps(direct),
      "eager proxy: trace_session_info called directly")
direct = p2.tool(22, "trace_session_info", {}, timeout=60)
check(direct is not None and direct.get("error", {}).get("code") == -32602, f"tool-search proxy: trace_session_info directly is an unknown tool ({str(direct)[:100]})")
meta = pe.tool(3, "call_tool", {"toolset_name": "trace-cpu", "tool_name": "trace_session_info", "arguments": {}}, timeout=60)
check(meta is not None and meta.get("error", {}).get("code") == -32602, f"eager proxy: call_tool is an unknown tool ({str(meta)[:100]})")
pe.close()

section("F. hello checks: wrong token, other build, other protocol")
st = need_daemon_state(state)


def raw_hello(obj):
    """The daemon's reply to a hello, as an object; {} if it sent none (closed, reset, or nothing within 15 s)."""
    data = b""
    try:
        with socket.create_connection(("127.0.0.1", st["port"]), timeout=15) as s:
            s.sendall((json.dumps(obj) + "\n").encode())
            while not data.endswith(b"\n"):
                chunk = s.recv(4096)
                if not chunk:
                    break
                data += chunk
    except OSError:
        pass
    return parse_line(data)


good = {"uimcp": "hello", "protocol": 1, "token": st["token"], "build": st["build"], "pid": 1, "workspace": "w", "conversation": "f", "eager_tools": False}
check(raw_hello(dict(good, token="bad")).get("uimcp") == "rejected", "wrong token rejected")
check(raw_hello(dict(good, build="0000000000000000")).get("uimcp") == "rejected", "other build rejected")
check(raw_hello(dict(good, protocol=99)).get("uimcp") == "rejected", "other hello protocol rejected")
r = raw_hello(good)
check(r.get("uimcp") == "welcome" and r.get("pid") == st["pid"] and r.get("daemon_token") == st["daemon_token"], "valid hello welcomed, with the daemon token")
check("invalid token" in daemon_log(state), "daemon log: rejection reason")

section("G. daemon killed during a request: error for the request, next request starts a new daemon")
if not have_trace(MEMORY_TRACE):
    info("skipped: set UIMCP_TEST_MEMORY_TRACE to a large memory trace (its trace_open must take a few seconds)")
else:
    pk = Proxy(env_for(state, "g1"))
    need("result" in (pk.rpc(1, "ping") or {}), "a new proxy on the daemon got the daemon's ping result")
    old = need_daemon_state(state)["pid"]
    old_started = process_start_time(old)
    pk.call(2, "trace_open", {"file_path": MEMORY_TRACE, "include_memory": True})
    # The daemon is killed 2 s into the trace_open: a trace that opens sooner gives nothing to interrupt. A quick error
    # (a trace it cannot open, no daemon reachable) is not that.
    early = pk.wait_for(2, 2)
    if early is not None:
        opened = tool_json(early[1])
        if check("error" not in opened, f"the trace_open of UIMCP_TEST_MEMORY_TRACE succeeded ({str(opened)[:120]})"):
            info("skipped: the trace_open of UIMCP_TEST_MEMORY_TRACE ended within 2 s; set it to a larger trace")
    else:
        kill_server(old, old_started)
        r = pk.wait_for(2, 30)
        check(r is not None and r[1].get("error", {}).get("code") == -32000, f"in-flight trace_open got error -32000 ({r[1].get('error', {}).get('message', '')[:70] if r else None})")
        r = pk.rpc(3, "ping", timeout=60)
        st2 = daemon_state(state)
        # A result: the proxy answers with an error of its own when it cannot reach the new daemon.
        check(r is not None and "result" in r and st2 is not None and st2["pid"] != old,
              f"next request: new daemon started and answered ({json.dumps(r)[:90] if r else None})")
        check(any("lost the connection" in e for e in pk.err), "proxy stderr: connection lost")
    pk.close()
p2.close()

section("H. orphaned proxy: parent gone, stdin still open")
state_h = fresh_state("proxy_daemon_h")
# The orphaned proxy's stderr, which says why it exits.
orphan_log = STATE_ROOT / "proxy_daemon_h_proxy_stderr.log"
try:
    orphan_log.unlink(missing_ok=True)
except OSError as e:
    fatal(f"{orphan_log} deleted (a proxy of an earlier run may still have it open: {e})")
r_fd, w_fd = os.pipe()
# The launcher starts the proxy with the pipe as its stdin, then exits when the test writes a line to its own stdin.
if IS_WINDOWS:
    import msvcrt
    handle = msvcrt.get_osfhandle(r_fd)
    os.set_handle_inheritable(handle, True)
    launcher = ("import msvcrt, os, subprocess, sys\n"
                "fd = msvcrt.open_osfhandle(int(sys.argv[1]), os.O_RDONLY)\n"
                "p = subprocess.Popen([sys.argv[2], '-mcp-proxy'], stdin=fd, stdout=subprocess.DEVNULL, stderr=open(sys.argv[3], 'wb'))\n"
                "print(p.pid, flush=True)\n"
                "sys.stdin.readline(); os._exit(0)\n")
    lp = subprocess.Popen([PY, "-c", launcher, str(handle), EXE, str(orphan_log)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True, close_fds=False, env=env_for(state_h, "h1"))
else:
    launcher = ("import os, subprocess, sys\n"
                "fd = int(sys.argv[1])\n"
                "p = subprocess.Popen([sys.argv[2], '-mcp-proxy'], stdin=fd, stdout=subprocess.DEVNULL, stderr=open(sys.argv[3], 'wb'))\n"
                "print(p.pid, flush=True)\n"
                "sys.stdin.readline(); os._exit(0)\n")
    lp = subprocess.Popen([PY, "-c", launcher, str(r_fd), EXE, str(orphan_log)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True, pass_fds=(r_fd,), env=env_for(state_h, "h1"))
orphan_line = (readline(lp.stdout, 30) or "").strip()
if not orphan_line.isdigit():
    lp.kill()
    fatal(f"the launcher started the proxy and printed its pid within 30 s (got {orphan_line!r}, exit {lp.wait(10)})")
orphan = int(orphan_line)
orphan_started = process_start_time(orphan)
# The proxy starts a daemon first, which can take a few seconds (cold start).
connected = wait_until(lambda: f"pid {orphan}] Connected" in daemon_log(state_h), 20, 0.2)
check(connected and is_running(orphan, orphan_started), "proxy running and connected while its parent lives")
lp.stdin.write("\n")
lp.stdin.flush()
try:
    lp.wait(10)
except subprocess.TimeoutExpired:
    lp.kill()
    check(False, "the launcher exited when told to")
# Its start time too: once the launcher is gone, no handle keeps the proxy's pid from going to another process.
check(wait_until(lambda: not is_running(orphan, orphan_started), 6, 0.2), "orphaned proxy exited within 6 s although its stdin is still open")
kill_server(orphan, orphan_started)
# Any early exit, a crash too, would pass the check above; the proxy says why it exited.
logged = orphan_log.read_text(errors="replace") if orphan_log.exists() else ""
check("the process that started it is gone" in logged, f"the proxy exited because its parent was gone (its stderr: {logged.strip()[-200:]!r})")
delete_file(str(orphan_log))
os.close(w_fd); os.close(r_fd)

section("I. no arguments: single-process server")
state_i = fresh_state("proxy_daemon_i")
p = run_exe([EXE], input=batch.encode(), env=env_for(state_i, "i1"), timeout=120)
lines, not_json = json_lines(p.stdout)
check(p.returncode == 0 and not not_json and [m.get("id") for m in lines] == [1, None, 2, 3],
      "single-process: same batch, same responses, only JSON-RPC on stdout, exit 0")
check(daemon_state(state_i) is None, "single-process: no daemon started")

section("K. edge cases: grace 0, oversized hello, stale state file")
state_k = fresh_state("proxy_daemon_k")
p = run_exe([EXE, "-mcp-proxy"], input=batch.encode(), env=env_for(state_k, "k1", grace=0), timeout=60)
lines, not_json = json_lines(p.stdout)
check(p.returncode == 0 and not not_json and [m.get("id") for m in lines] == [1, None, 2, 3], "grace 0: the starting daemon waits for its proxy")
check(wait_until(lambda: daemon_state(state_k) is None and "no connection for 0 s" in daemon_log(state_k), 3), "grace 0: daemon exits as soon as the proxy is gone")
pk2 = Proxy(env_for(state_k, "k2"))
need("result" in (pk2.rpc(1, "ping") or {}), "a daemon answered a proxy after grace 0")
st = need_daemon_state(state_k)


def oversized_hello_reply():
    """The daemon's reply to 200 KB without a newline; b"" if it sent none (closed, reset, or nothing within 15 s)."""
    data = b""
    try:
        with socket.create_connection(("127.0.0.1", st["port"]), timeout=15) as s:
            try:
                s.sendall(b"x" * (200 * 1024))
            except OSError:
                pass
            while not data.endswith(b"\n"):
                chunk = s.recv(4096)
                if not chunk:
                    break
                data += chunk
    except OSError:
        pass
    return data


# The daemon closes the connection with most of the line unread, so the close is a reset, which on Windows can discard
# the reply before it is read (as in test_auth.py). An empty reply is tried again; a welcome, or no reply every time,
# fails.
replies = []
for attempt in range(3):
    replies.append(oversized_hello_reply())
    if replies[-1]:
        break
kinds = [parse_line(r).get("uimcp") for r in replies]
check("rejected" in kinds and "welcome" not in kinds, f"hello line over 64 KB rejected ({kinds})")
build = st["build"]
pk2.close()
if not wait_until(lambda: daemon_state(state_k) is None, GRACE + 3):
    # The stale state file below would replace the state file of this daemon, which still runs.
    stop_daemons(state_k)
    fatal(f"the daemon exited after its grace, before the stale-file test (it still ran {GRACE + 3} s after its last proxy left)")
# A stale state file, as a crashed daemon leaves it: its pid is dead, and its port has a listener that never answers. A
# proxy that tried the port would wait there for the hello reply; one that checks the pid first never connects.
silent = socket.socket()
silent.bind(("127.0.0.1", 0))
silent.listen(4)
write_state_file(state_k, {"pid": exited_pid(), "port": silent.getsockname()[1], "token": "x", "daemon_token": "y", "build": build})
pk3 = Proxy(env_for(state_k, "k3"))
t0 = time.monotonic(); r = pk3.rpc(1, "ping", timeout=30)
elapsed = time.monotonic() - t0
silent.settimeout(0.5)
try:
    connection, _ = silent.accept()
    connection.close()
    connected = True
except socket.timeout:
    connected = False
silent.close()
check(r is not None and "result" in r and not connected,
      f"stale state file (dead pid): the proxy never connected to its port, and a new daemon answered ({elapsed:.2f} s)")
pk3.close()
# The same with a live pid (this script's), as when other processes got a crashed daemon's pid and its port: the
# proxy waits out one hello timeout (10 s) on the port, starts a daemon, and then waits for that daemon's state file,
# not on the port again (which took another 10 s, and the new daemon's startup grace could run out meanwhile).
state_s = fresh_state("proxy_daemon_stale_live")
silent = socket.socket()
silent.bind(("127.0.0.1", 0))
silent.listen(4)
write_state_file(state_s, {"pid": os.getpid(), "port": silent.getsockname()[1], "token": "x", "daemon_token": "y", "build": build})
pk4 = Proxy(env_for(state_s, "k4"))
t0 = time.monotonic(); r = pk4.rpc(1, "ping", timeout=60)
elapsed = time.monotonic() - t0
# The connections wait in the listener's backlog.
connections = 0
silent.settimeout(0.5)
try:
    while True:
        connection, _ = silent.accept()
        connection.close()
        connections += 1
except socket.timeout:
    pass
silent.close()
check(r is not None and "result" in r and connections == 1 and 9 <= elapsed < 16,
      f"stale state file (live pid, silent listener): one hello timeout on its port, then a new daemon answered ({elapsed:.1f} s, "
      f"{connections} connections to the listener)")
pk4.close()
# A daemon that cannot write its state file serves nobody, and fails like the other start errors. A directory holds the
# file's name; the state directory itself is private, so the daemon does not stop at that check instead.
state_w = fresh_state("proxy_daemon_w")
os.makedirs(state_w, 0o700)
os.mkdir(os.path.join(state_w, f"daemon-{build}.json"))
d = run_exe([EXE, "-mcp-daemon"], env=env_for(state_w, None), timeout=60)
reason = [l for l in daemon_log(state_w).splitlines() if "Daemon:" in l]
check(d.returncode == 1 and any("cannot write the state file" in l for l in reason),
      f"a daemon that cannot write its state file exits 1 and says why (exit {d.returncode}, log {reason[-1:]})")

section("L. CLI mode next to the server modes")
if have_trace(SMALL_TRACE):
    p = run_exe([EXE, SMALL_TRACE, "-logger=Regions"], timeout=300)
    # Not the session record, which the CLI writes for any logger.
    recs = [l for l in p.stdout.decode(errors="replace").splitlines() if l.startswith('{"type":"region"')]
    check(p.returncode == 0 and len(recs) > 0, f"CLI export works: {len(recs)} region records, exit {p.returncode}")
else:
    info("skipped: the CLI export; set UIMCP_TEST_TRACE")
p = run_exe([EXE, os.path.join(state_k, "no_such_file.utrace")], timeout=30)
check(p.returncode == 2, f"CLI: missing trace file exits 2 (got {p.returncode})")

section("J. cleanup: daemons exit after the grace")
def daemons_left():
    """State directories of sections C to G, H and K that still have a daemon; their last clients just left."""
    return [d for d in (state, state_h, state_k, state_s) if daemon_state(d) is not None]


check(wait_until(lambda: not daemons_left(), GRACE + 5, 0.25), f"no daemon left in the test's state directories ({daemons_left()})")
# Any daemon that outlived its grace (the failure above).
stop_daemons(state_a, state, state_h, state_k, state_s)

report()
