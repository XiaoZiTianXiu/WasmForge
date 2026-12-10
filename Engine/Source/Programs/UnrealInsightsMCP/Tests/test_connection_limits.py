"""Connections without a valid hello: they neither keep the daemon alive nor pile up (at most 16 wait for their
hello; a new one closes the oldest). A client's requests queued behind a long one are bounded: past 256, or past 16 MB of
lines in UTF-8, a request gets a -32000 error at once (a line that is not JSON, the parse error), and the queue takes
requests again once it drains; a request line over 4 MB ends the client's connection, not the daemon. The
single-process server's one client, the host that started it, is not bounded (with UIMCP_TEST_TRACE, whose load the
requests wait behind). Any platform (thread counts need Windows or Linux)."""
import json
import queue
import socket
import threading
import time

from common import (IS_LINUX, IS_WINDOWS, SMALL_TRACE, Proxy, check, daemon_log, daemon_state, env_for, fatal, fresh_state,
                    have_trace, info, is_running, kill_server, need, need_daemon_state, process_start_time, report,
                    require_exe, section, stop_daemons, thread_count, wait_until)

require_exe()
# The daemon's documented limit, and the connections this test opens.
MAX_PENDING = 16
NUM_RAW = 40

section("connections without a hello do not keep the daemon alive")
state = fresh_state("limits_idle")
p = Proxy(env_for(state, "limits-idle"))
need(p.rpc(1, "ping"), "proxy answered")
st = need_daemon_state(state)
started = process_start_time(st["pid"])
stop_churn = threading.Event()
# When each connection without a hello was made.
opened = []


def churn():
    held = []
    while not stop_churn.is_set():
        try:
            held.append((time.monotonic(), socket.create_connection(("127.0.0.1", st["port"]), timeout=2)))
            opened.append(held[-1][0])
        except OSError:
            pass
        while held and time.monotonic() - held[0][0] > 9:
            held.pop(0)[1].close()
        time.sleep(1)
    for _, sock in held:
        sock.close()


threading.Thread(target=churn, daemon=True).start()
time.sleep(1.5)
p.close()
# The last proxy has exited: the daemon's grace runs from here.
t0 = time.monotonic()
# Neither before its grace is over (a daemon that crashed, or ignored the grace, would pass the bound below) nor long
# after.
time.sleep(max(0.0, t0 + 2.0 - time.monotonic()))
check(is_running(st["pid"], started), "daemon still running 2 s after the last proxy exited (grace 3 s)")
gone = wait_until(lambda: not is_running(st["pid"], started), 13, 0.25)
t_gone = time.monotonic()
check(gone and t_gone - t0 >= 2.5,
      f"daemon exited after its 3 s grace while a connection without a hello opened every second ({round(t_gone - t0, 1)} s)")
stop_churn.set()
# Otherwise the daemon had nothing to ignore, and the check above tested only the grace.
during_grace = sum(t0 <= t <= t_gone for t in opened)
check(during_grace >= 2, f"connections without a hello were made during the grace ({during_grace}; {len(opened)} in all)")
if not gone:
    kill_server(st["pid"], started)

section("connections waiting for their hello are capped; a proxy still gets in")
state = fresh_state("limits_pending")
p = Proxy(env_for(state, "limits-pending", grace=5))
need(p.rpc(1, "ping"), "proxy answered")
st = need_daemon_state(state)
started = process_start_time(st["pid"])
base_threads = thread_count(st["pid"])
raw = []
for i in range(NUM_RAW):
    try:
        # A daemon that stopped accepting would otherwise keep a connect waiting through the SYN retries.
        raw.append(socket.create_connection(("127.0.0.1", st["port"]), timeout=5))
    except OSError as e:
        fatal(f"connection {i + 1} of {NUM_RAW} without a hello accepted ({e!r})")
    time.sleep(0.01)  # accepted in order, so "the oldest" is well defined
closed = set()


def poll_closed():
    """Whether the daemon closed enough connections. A connection is closed at its end or on an error; anything the
    daemon sent before the end (a rejection line, say) is read here, so it never makes a closed connection look open."""
    for i, sock in enumerate(raw):
        if i in closed:
            continue
        sock.settimeout(0.01)
        try:
            while sock.recv(65536):
                pass
            closed.add(i)
        except socket.timeout:
            pass
        except OSError:
            closed.add(i)
    return len(closed) >= NUM_RAW - MAX_PENDING


# Well within the 10 s hello timeout, after which every waiting connection is closed.
wait_until(poll_closed, 5, 0.1)
threads = thread_count(st["pid"])
still_open = sorted(set(range(NUM_RAW)) - closed)
check(still_open == list(range(NUM_RAW - MAX_PENDING, NUM_RAW)),
      f"the daemon closed the {NUM_RAW - MAX_PENDING} oldest waiting connections and kept the newest {MAX_PENDING} (open: {still_open})")
if threads is not None and base_threads is not None:
    info(f"daemon threads: {base_threads} before, {threads} with {NUM_RAW} connections opened without a hello")
    # A connection has a reader and a writer thread, so the cap allows 32 more; without it, 40 connections took 80 more.
    check(threads - base_threads <= 2 * MAX_PENDING + 4, f"threads for waiting connections bounded by the cap ({threads - base_threads} more)")
elif IS_WINDOWS or IS_LINUX:
    check(False, f"the daemon's thread count read ({base_threads} before, {threads} after)")
else:
    info("skipped: the daemon's thread count; it is read on Windows and Linux only")
p2 = Proxy(env_for(state, "limits-pending-2", grace=5))
t0 = time.monotonic()
answer = p2.rpc(1, "ping", timeout=20)
seconds = time.monotonic() - t0
# By the daemon that capped the connections, not by a new one that p2 started after a crash.
serving = daemon_state(state) or {}
check(answer is not None and "result" in answer and is_running(st["pid"], started) and serving.get("pid") == st["pid"],
      f"a new proxy still connected to the same daemon and was answered ({seconds:.2f} s; daemon pid {st['pid']}, the "
      f"state file names {serving.get('pid')})")
for sock in raw:
    sock.close()
p.close()
p2.close()
gone = wait_until(lambda: not is_running(st["pid"], started), 15, 0.25)
check(gone, "daemon exited after its 5 s grace once the proxies left")
if not gone:
    kill_server(st["pid"], started)
# A daemon that p2 started after a crash.
stop_daemons(state)


def collect_responses(proxy, rids, timeout, unmatched=None):
    """{rid: (time received, message)} of the responses to rids that arrive within timeout; unmatched, when given, gets
    (time received, message) of each other message that arrives meanwhile."""
    pending = set(rids)
    got = {}
    for msg in list(proxy.others):
        if msg.get("id") in pending:
            got[msg["id"]] = (0.0, msg)
            pending.discard(msg["id"])
            proxy.others.remove(msg)
    deadline = time.monotonic() + timeout
    while pending and time.monotonic() < deadline:
        try:
            received, msg = proxy.out.get(timeout=max(0.01, deadline - time.monotonic()))
        except queue.Empty:
            break
        if msg.get("id") in pending:
            got[msg["id"]] = (received, msg)
            pending.discard(msg["id"])
        else:
            proxy.others.append(msg)
            if unmatched is not None:
                unmatched.append((received, msg))
    return got


def split_answers(answers, rids):
    """(rids refused as busy with -32000, rids answered with a result)."""
    refused = [rid for rid in rids if rid in answers and (answers[rid][1].get("error") or {}).get("code") == -32000
               and "Server busy" in str(answers[rid][1]["error"].get("message"))]
    return refused, [rid for rid in rids if rid in answers and "result" in answers[rid][1]]


def long_trace_targets(proxy, rid):
    """Sends trace_targets, which waits 5 s for answers on the bus, and gives the daemon's main thread, which handles one
    request at a time, a moment to take it."""
    proxy.call(rid, "call_tool", {"toolset_name": "trace-live", "tool_name": "trace_targets", "arguments": {"wait_s": 5}})
    time.sleep(0.5)


section("a client's requests queued behind a long one are bounded: past 256, a request gets a -32000 error at once")
state = fresh_state("limits_queue")
p = Proxy(env_for(state, "limits-queue", grace=3))
need(p.rpc(1, "ping"), "proxy answered")
long_trace_targets(p, 2)
PINGS = list(range(100, 400))
for rid in PINGS:
    p.request(rid, "ping")
# Not JSON, sent once the queue is full: refused too, with the parse error a queued one gets.
p.proc.stdin.write(b"{not json\n")
p.proc.stdin.flush()
unmatched = []
answers = collect_responses(p, [2] + PINGS, 120, unmatched)
long_done = answers.get(2, (None, {}))[0]
refused, answered = split_answers(answers, PINGS)
check(long_done is not None and "result" in answers[2][1], f"the long request, trace_targets for 5 s, was answered ({str(answers.get(2))[:160]})")
# 255 if the main thread had not yet taken trace_targets off the queue when the pings came.
check(255 <= len(answered) <= 256 and len(refused) + len(answered) == len(PINGS)
      and long_done is not None and all(answers[rid][0] < long_done for rid in refused),
      f"of {len(PINGS)} pings sent meanwhile, 256 were queued and answered, and the rest refused with -32000 before the "
      f"long request ended ({len(answered)} answered, {len(refused)} refused, {len(PINGS) - len(answers.keys() & set(PINGS))} unanswered)")
parse_errors = [(received, msg) for received, msg in unmatched
                if msg.get("id") is None and (msg.get("error") or {}).get("code") == -32700]
check(len(parse_errors) == 1 and long_done is not None and parse_errors[0][0] < long_done,
      f"a line that is not JSON, sent after them, got the parse error before the long request ended ({str(unmatched)[:200]})")
check("the most a client may queue; refusing its requests" in daemon_log(state), "the daemon log says it refused requests")
pong = p.rpc(1000, "ping")
check(isinstance(pong, dict) and "result" in pong, f"once the queue drained, a request is queued again ({str(pong)[:120]})")

section("past 16 MB of queued lines, counted in UTF-8, a request gets a -32000 error at once")
long_trace_targets(p, 3)
# Each line is a little over 1 MB in UTF-8 (U+00E9 takes 2 bytes) and half that in characters: 15 fit in 16 MB.
PADDED = list(range(500, 540))
for rid in PADDED:
    line = json.dumps({"jsonrpc": "2.0", "id": rid, "method": "ping", "params": {"padding": chr(0xE9) * (512 * 1024)}},
                      ensure_ascii=False)
    p.proc.stdin.write(line.encode("utf-8") + b"\n")
p.proc.stdin.flush()
answers = collect_responses(p, [3] + PADDED, 120)
long_done = answers.get(3, (None, {}))[0]
refused, answered = split_answers(answers, PADDED)
check(len(answered) == 15 and len(refused) == len(PADDED) - 15 and long_done is not None
      and all(answers[rid][0] < long_done for rid in refused),
      f"of {len(PADDED)} pings of 1 MB sent behind trace_targets, 15 were queued and answered, and the rest refused with "
      f"-32000 before it ended ({len(answered)} answered, {len(refused)} refused, "
      f"{len(PADDED) - len(answers.keys() & set(PADDED))} unanswered; trace_targets: {str(answers.get(3))[:120]})")

section("a request line over 4 MB ends the client's connection, not the daemon")
st = need_daemon_state(state)
started = process_start_time(st["pid"])
# Connected first, so that the daemon keeps a client once the first proxy's connection ends (its grace is 3 s).
p2 = Proxy(env_for(state, "limits-queue-2", grace=3))
need(p2.rpc(1, "ping"), "a second proxy answered")
p.request(2000, "ping", {"padding": "x" * (5 * 1024 * 1024)})
big = collect_responses(p, [2000], 30).get(2000, (None, None))[1]
check(isinstance(big, dict) and (big.get("error") or {}).get("code") == -32000
      and "closed the connection before answering" in str(big["error"].get("message")),
      f"the request got the proxy's error that the daemon closed the connection ({str(big)[:160]})")
check(wait_until(lambda: "A request line over 4 MB; closing the connection" in daemon_log(state), 10),
      "the daemon log says it closed the connection")
pong = p2.rpc(2, "ping")
check(isinstance(pong, dict) and "result" in pong and is_running(st["pid"], started)
      and (daemon_state(state) or {}).get("pid") == st["pid"],
      f"the daemon still runs, and answers the second proxy ({str(pong)[:120]})")
p.close()
p2.close()
stop_daemons(state)

section("the single-process server queues every request of its one client, the host that started it")
if have_trace(SMALL_TRACE):
    s = Proxy(env_for(fresh_state("limits_single"), "limits-single"), mode_args=())
    need(s.rpc(1, "ping"), "the single-process server answered")
    # trace_targets runs in the daemon only; loading the trace keeps the main thread busy for a few seconds instead.
    s.call(2, "trace_open", {"file_path": SMALL_TRACE})
    for rid in PINGS:
        s.request(rid, "ping")
    answers = collect_responses(s, [2] + PINGS, 300)
    refused, answered = split_answers(answers, PINGS)
    loaded = answers.get(2, (None, {}))
    check(loaded[0] is not None and "result" in loaded[1] and len(answered) == len(PINGS)
          and all(answers[rid][0] >= loaded[0] for rid in answered),
          f"of {len(PINGS)} pings sent behind trace_open, all were queued and answered after it ({len(answered)} "
          f"answered, {len(refused)} refused; trace_open: {str(loaded[1])[:120]})")
    s.close()
else:
    info("skipped: the single-process server's queue; set UIMCP_TEST_TRACE")

report()
