"""Request cancellation: notifications/cancelled for running and queued requests, string ids, the
trace_export_stream child, cancels of another client, idle CPU and EOF. Needs UIMCP_TEST_MEMORY_TRACE (memory queries
long enough to cancel). Through the proxy by default; pass --single-process to test the server started with no
arguments, which checks how a cancel arrives there and leaves the growth, export and other-client cancels to the proxy
run: once a cancel has arrived, it reaches a query or the export child through the same server code in both modes."""
import json
import os
import sys
import time

from common import (EXE, IS_LINUX, IS_WINDOWS, MEMORY_TRACE, INIT, Proxy, check, cpu_seconds, daemon_log, env_for,
                    fresh_state, has_failures,
                    have_trace, info, json_lines, kill_server, need, need_daemon_state, parse_line, process_start_time,
                    processes_with, raw_connection, report, require_exe, run_exe, same_id, section, skip, stop_daemons,
                    tool_json, wait_until)

require_exe()
if not have_trace(MEMORY_TRACE):
    skip("set UIMCP_TEST_MEMORY_TRACE to a trace with memory events (about 1 GB)")
SINGLE_PROCESS = "--single-process" in sys.argv[1:]
MODE_ARGS = [] if SINGLE_PROCESS else ["-mcp-proxy"]
# A query that ends sooner can finish before its cancel arrives, which the cancel checks would report as a failure. On
# the 1 GB memory trace the growth query takes about 1.1 s on Linux; one that ignored its cancel, sent once the query
# runs, would still answer more than max(0.5 s, half its run time) after it, which the checks catch.
MIN_CANCELLABLE_SECONDS = 1.0
STATE = fresh_state("cancel_single" if SINGLE_PROCESS else "cancel_proxy")
# The export (section H) goes here. Private, as the server requires.
os.makedirs(STATE, 0o700, exist_ok=True)
EXPORT_PATH = os.path.join(STATE, "cancel_export.jsonl")
ENV = env_for(STATE, "cancel-test", grace=5, UNREAL_INSIGHTS_MCP_EAGER_TOOLS="1")
info("mode: " + ("single process (no arguments)" if SINGLE_PROCESS else "proxy + daemon (-mcp-proxy)"))
# The sections whose cancel checks ran; without any, the script tested no cancellation.
cancel_sections = []


def server_log(server):
    """Where the server logs requests: the daemon log, or the single-process server's stderr."""
    return list(server.err) if SINGLE_PROCESS else daemon_log(STATE).splitlines()


def logged(server, text, also=(), timeout=2):
    """Whether a line of the server log (or of also) contains text; waits for it, since stderr arrives on its own thread."""
    return wait_until(lambda: any(text in e for e in server_log(server) + list(also)), timeout, 0.05)


def wait_running(pid, fallback_seconds):
    """Waits until the request that was just sent runs: the server's CPU time grows. Where CPU times are not
    available, waits fallback_seconds instead."""
    start = cpu_seconds(pid)
    if start is None:
        time.sleep(fallback_seconds)
        return
    if not wait_until(lambda: (cpu_seconds(pid) or start) - start >= 0.05, 10, 0.02):
        info("NOTE the server's CPU time did not grow within 10 s; cancelling anyway")


section("A. piped batch: stdin closed right after the requests")
p = run_exe([EXE, *MODE_ARGS], input=(
    json.dumps({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": INIT}) + "\n"
    + "not json\n"
    + json.dumps({"jsonrpc": "2.0", "id": 2, "method": "tools/list"}) + "\n"
    + json.dumps({"jsonrpc": "2.0", "id": 3, "method": "ping"}) + "\n").encode(),
    env=ENV, timeout=60)
lines, not_json = json_lines(p.stdout)
check(not not_json, f"stdout carries only JSON-RPC lines (others: {not_json[:2]})")
check(p.returncode == 0, f"exit code 0 (got {p.returncode})")
check([m.get("id") for m in lines] == [1, None, 2, 3], f"responses in order 1, parse error, 2, 3 (got {[m.get('id') for m in lines]})")
check(len(lines) > 1 and lines[1].get("error", {}).get("code") == -32700, "parse error -32700 for the bad line")

section("B. memory trace")
s = Proxy(ENV, mode_args=MODE_ARGS)
s.request(1, "initialize", INIT)
check(s.wait_for(1, 10) is not None, "initialize answered")
t0 = time.monotonic()
s.call(2, "trace_open", {"file_path": MEMORY_TRACE, "include_memory": True})
r = s.wait_for(2, 900)
open_seconds = time.monotonic() - t0
opened = tool_json(r[1] if r else None)
if not check(bool(opened.get("has_memory_data")), f"trace_open with memory ({open_seconds:.1f} s; {str(opened)[:120]})"):
    report()  # the sections below need the trace
# The process that runs the requests: the daemon, or the single-process server.
SERVER_PID = s.proc.pid if SINGLE_PROCESS else need_daemon_state(STATE)["pid"]


def run_uncancelled(rid, query, timeout, name):
    """Runs query to its end: (its result, None if it failed; how long it took; why the checks that cancel the query
    are skipped, None if they run). A query that did not answer in time is cancelled, so that it does not hold up the
    requests after it. Also checks that the server works through the query instead of waiting between its results."""
    cpu_start = cpu_seconds(SERVER_PID)
    t0 = time.monotonic()
    s.call(rid, *query)
    r = s.wait_for(rid, timeout)
    seconds = time.monotonic() - t0
    cpu_end = cpu_seconds(SERVER_PID)
    result = tool_json(r[1]) if r else None
    ok = result is not None and "error" not in result
    check(ok, f"uncancelled {name} completes ({seconds:.2f} s)")
    if ok and cpu_start is not None and cpu_end is not None:
        # A sleep after each of the query's results (one per allocation cell) once left the server idle for most of
        # the query: a tenth of it on Windows, where a 1 ms sleep lasts a 15.6 ms timer tick.
        check(cpu_end - cpu_start >= 0.8 * seconds,
              f"the server works through the {name}: {cpu_end - cpu_start:.2f} s of CPU time in {seconds:.2f} s")
    elif ok and (IS_WINDOWS or IS_LINUX):
        check(False, f"CPU times read around the {name} ({cpu_start}, {cpu_end})")
    if r is None:
        s.cancel(rid)
    if not ok:
        return None, seconds, f"skipped: the uncancelled {name} failed (above)"
    if seconds < MIN_CANCELLABLE_SECONDS:
        return result, seconds, (f"skipped: the {name} takes {seconds:.2f} s on this trace, under "
                                 f"{MIN_CANCELLABLE_SECONDS} s; set UIMCP_TEST_MEMORY_TRACE to a larger trace")
    return result, seconds, None


LONG = ("trace_memory_timeline", {"tag_filter": "", "include_heaps": True, "include_allocs": True})
baseline, full_seconds, LONG_SKIPPED = run_uncancelled(3, LONG, 300, "long query")

section("C. cancel the running request; a queued ping still answers; cancel a queued request")
if LONG_SKIPPED:
    info(LONG_SKIPPED)
else:
    cancel_sections.append("C")
    s.others = []
    t_start = s.call(10, *LONG)
    wait_running(SERVER_PID, min(0.5, full_seconds / 4))
    if not SINGLE_PROCESS:
        # A proxy is welcomed while the daemon runs a long request: another chat's /mcp reconnect never waits for it.
        t_hello = time.monotonic()
        hello_socket, reply = raw_connection(need_daemon_state(STATE), "cancel-busy-hello")
        hello_seconds = time.monotonic() - t_hello
        hello_socket.close()
        check(parse_line(reply).get("uimcp") == "welcome" and hello_seconds < 1.0,
              f"a hello while the long request runs welcomed within 1 s ({hello_seconds:.3f} s; reply {reply[:60]!r})")
    s.request(11, "ping")
    s.request(12, "ping")
    s.cancel(12)                      # queued: dropped
    t_cancel = s.cancel(10)           # running: cancelled
    r11 = s.wait_for(11, 60)
    check(r11 is not None, "ping 11 (queued behind the cancelled request) answered")
    if r11:
        info(f"ping 11 answered {r11[0] - t_cancel:.3f} s after the cancel ({r11[0] - t_start:.2f} s after the long request; full run {full_seconds:.2f} s)")
        check(r11[0] - t_cancel < max(0.5, full_seconds / 2), "cancel stopped the query early")
    ids = [m.get("id") for m in s.others + s.collect(1.0)]
    check(10 not in ids, f"no response for cancelled running request 10 (saw ids {ids})")
    check(12 not in ids, "no response for cancelled queued request 12")
    check(logged(s, "request 10: cancelled the running request"), "log: running request cancelled")
    check(logged(s, "request 12: dropped the", also=s.err), "log: queued request dropped (by the daemon or the proxy)")
    check(logged(s, "response not sent"), "log: response not sent")

section("D. unknown id and missing requestId are ignored")
s.cancel(999)
s.send({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {}})
s.request(13, "ping")
check(s.wait_for(13, 10) is not None, "ping after bogus cancels answered")
check(logged(s, "request 999: no such request"), "log: unknown id ignored")
check(logged(s, "without a requestId"), "log: missing requestId ignored")

section("E. string ids match exactly: in case, and in type")
if LONG_SKIPPED:
    info(LONG_SKIPPED)
else:
    cancel_sections.append("E")
    s.others = []
    s.call("abc", *LONG)
    wait_running(SERVER_PID, min(0.3, full_seconds / 4))
    s.cancel("ABC")
    t_cancel = s.cancel("abc")
    s.request(14, "ping")
    r14 = s.wait_for(14, 60)
    check(r14 is not None and r14[0] - t_cancel < max(0.5, full_seconds / 2), "string id cancelled early")
    check("abc" not in [m.get("id") for m in s.others + s.collect(0.5)], "no response for cancelled 'abc'")
    check(logged(s, "request ABC: no such request"), "'ABC' did not match 'abc'")
    # The number 77 reads like the string "77" in the log, but must not match it.
    s.others = []
    s.call("77", *LONG)
    wait_running(SERVER_PID, min(0.3, full_seconds / 4))
    s.cancel(77)
    check(logged(s, "request 77: no such request"), "the number 77 did not match the string id '77'")
    t_cancel = s.cancel("77")
    s.request(21, "ping")
    r21 = s.wait_for(21, 60)
    check(r21 is not None and r21[0] - t_cancel < max(0.5, full_seconds / 2)
          and logged(s, "request 77: cancelled the running request"), "the string '77' cancelled it early")
    check("77" not in [m.get("id") for m in s.others + s.collect(0.5)], "no response for cancelled '77'")

# Section I runs the same query to its end after more cancels and compares the result with the baseline, so F runs only
# where I does not: in single-process mode, or when the query ends too soon to cancel.
if SINGLE_PROCESS or LONG_SKIPPED:
    section("F. the same query after the cancels gives the baseline result")
    if baseline is None:
        info("skipped: the uncancelled long query failed (above), so there is no result to compare with")
    else:
        s.call(15, *LONG)
        r = s.wait_for(15, 300)
        check(r is not None and tool_json(r[1]) == baseline, "result identical to the uncancelled run")
        if r is None:
            # Else a later request would wait for it.
            s.cancel(15)

# Through the proxy only (see the docstring), as I is.
if not SINGLE_PROCESS:
    section("G. growth query cancel")
    GROWTH = ("trace_memory_growth", {"time_a": 0, "time_b": 1e9, "rule": "Aaf", "include_heaps": True, "timeout_ms": 900000})
    _, growth_seconds, GROWTH_SKIPPED = run_uncancelled(16, GROWTH, 900, "growth query")
    if GROWTH_SKIPPED:
        info(GROWTH_SKIPPED)
    else:
        cancel_sections.append("G")
        s.others = []
        s.call(17, *GROWTH)
        wait_running(SERVER_PID, min(0.3, growth_seconds / 4))
        t_cancel = s.cancel(17)
        s.request(18, "ping")
        r18 = s.wait_for(18, 120)
        check(r18 is not None and r18[0] - t_cancel < max(0.5, growth_seconds / 2),
              f"ping after the growth cancel answered early ({round(r18[0] - t_cancel, 3) if r18 else None} s after the cancel; full run {growth_seconds:.2f} s)")
        check(17 not in [m.get("id") for m in s.others + s.collect(0.5)], "no response for cancelled growth 17")
        check(logged(s, "request 17: cancelled the running request"), "log: running growth query cancelled")

    section("H. trace_export_stream cancel terminates the child and deletes the partial file")
    if os.path.exists(EXPORT_PATH):
        os.remove(EXPORT_PATH)
    CHILD_MARKER = "-logger=MemoryTimeline"

    def export_children():
        """The server's export children: not the exports of a real MCP client's server."""
        return processes_with(CHILD_MARKER, SERVER_PID)

    def written():
        """Bytes in the export file. The server creates it before it starts the child, so only data shows the export."""
        return os.path.getsize(EXPORT_PATH) if os.path.exists(EXPORT_PATH) else 0

    s.others = []
    s.call(19, "trace_export_stream", {"logger": "MemoryTimeline", "output_path": EXPORT_PATH})
    # The child starts, opens the 1 GB trace, then writes; cancel once it writes. An export that ends first is too short
    # to cancel.
    finished = []
    # The export children seen writing: the cancel goes out right after, without another process query (about a second
    # on Windows), in which a short export could end.
    seen = []

    def running_or_finished():
        children = export_children()
        if len(children) == 1 and written() > 0:
            seen[:] = children
            return True
        r = s.wait_for(19, 0.05)
        if r:
            finished.append(r)
        return bool(finished)

    # The child analyses the whole trace before it writes, about as long as the trace_open above took.
    started = wait_until(running_or_finished, max(120, 3 * open_seconds), 0.2)
    if finished:
        exported = tool_json(finished[0][1])
        check("error" not in exported, f"the export completed ({str(exported)[:120]})")
        info("skipped: the export ends before it can be cancelled on this trace; set UIMCP_TEST_MEMORY_TRACE to a larger trace")
    else:
        children, bytes_written = list(seen), written()
        t_cancel = s.cancel(19)
        s.request(20, "ping")
        r20 = s.wait_for(20, 60)
        # The server logs whether the cancel found the export still running: one that had just ended was too short.
        if not logged(s, "request 19: cancelled the running request") and logged(s, "request 19: no such request", timeout=0):
            info("skipped: the export ended before its cancel arrived; set UIMCP_TEST_MEMORY_TRACE to a larger trace")
        else:
            cancel_sections.append("H")
            check(started and len(children) == 1 and bytes_written > 0,
                  f"export child was running and writing ({len(children)} children with {CHILD_MARKER}, {bytes_written} bytes written)")
            check(r20 is not None and r20[0] - t_cancel < 2.0,
                  f"ping after export cancel answered within 2 s ({round(r20[0] - t_cancel, 3) if r20 else None} s after the cancel)")
            gone = wait_until(lambda: not export_children(), 10, 0.25)
            check(gone, "export child terminated")
            for pid in export_children():
                # A child that the cancel did not end would run until its export is done.
                kill_server(pid, process_start_time(pid))
            check(not os.path.exists(EXPORT_PATH), f"partial output deleted ({bytes_written} bytes were written)")
            check(19 not in [m.get("id") for m in s.others + s.collect(0.5)], "no response for cancelled export 19")

    section("I. a cancel from another client never reaches this client's requests, which use the same ids")
    if LONG_SKIPPED:
        info(LONG_SKIPPED)
    else:
        # Another chat on the same daemon: MCP clients number their requests alike, so ids collide all the time.
        other = Proxy(env_for(STATE, "cancel-other", grace=5))
        need(other.ping_latency(1, timeout=60) is not None, "the other client's proxy answered a ping")
        s.others = []
        s.call(30, *LONG)
        wait_running(SERVER_PID, min(0.5, full_seconds / 4))
        s.request(31, "ping")  # queued behind 30
        # The two clients' connections are not ordered: the daemon reads 31 within milliseconds, so after a second it
        # waits in the queue before the other client's cancel of 31 arrives.
        time.sleep(1)
        other.cancel(30)
        t_cancels = other.cancel(31)
        r31 = s.wait_for(31, 300)
        check(r31 is not None, "this client's queued ping 31 answered")
        # 31 is answered once 30 ends. The cancels reach the daemon in milliseconds, so an answer this much later shows
        # that both requests were still there when they came.
        after_cancels = r31[0] - t_cancels if r31 else None
        mine = [m for m in s.others + s.collect(1.0) if same_id(m.get("id"), 30)]
        finished = len(mine) == 1 and tool_json(mine[0]) == baseline
        # Sooner, a 30 that ran to its end may simply have ended first. One that the other client's cancel stopped,
        # the failure this section is for, ends sooner too, but without its response: that is never skipped.
        if after_cancels is not None and after_cancels < 0.5 and finished:
            info(f"skipped: request 30 ended {after_cancels:.2f} s after the other client's cancels were sent, too soon "
                 "to tell that they came while it ran; set UIMCP_TEST_MEMORY_TRACE to a larger trace")
        else:
            cancel_sections.append("I")
            ended = "?" if after_cancels is None else f"{after_cancels:.2f}"
            check(finished,
                  f"this client's running request 30 ran to its end, with the baseline result (it ended {ended} s after "
                  "the other client's cancels)")
            name = f"pid {other.proc.pid}] Notification: notifications/cancelled for request"
            check(logged(s, f"{name} 30: no such request") and logged(s, f"{name} 31: no such request"),
                  "log: the other client's cancels of 30 and 31 found no request of its own")
        other.close()

section("J. idle CPU and clean exit on EOF")
# The server that ran and cancelled the queries, and in proxy mode also the proxy.
pids = {"server": SERVER_PID} if SINGLE_PROCESS else {"daemon": SERVER_PID, "proxy": s.proc.pid}
c0 = {name: cpu_seconds(pid) for name, pid in pids.items()}
time.sleep(5)
c1 = {name: cpu_seconds(pid) for name, pid in pids.items()}
if None not in c0.values() and None not in c1.values():
    used = {name: c1[name] - c0[name] for name in pids}
    info("idle CPU over 5 s: " + ", ".join(f"{name} {seconds:.3f} s" for name, seconds in used.items()))
    check(all(seconds < 0.25 for seconds in used.values()), "idle CPU is small")
elif IS_WINDOWS or IS_LINUX:
    check(False, f"CPU times read ({c0}, {c1})")
else:
    info("skipped: idle CPU; CPU times are read on Windows and Linux only")
t0 = time.monotonic()
code = s.close(60)
check(code == 0, f"exit code 0 after EOF ({time.monotonic() - t0:.2f} s)")
stop_daemons(STATE)

if not cancel_sections and not has_failures():
    skip("no cancel check could run: the queries and the export of this trace end too soon to cancel")
report()
