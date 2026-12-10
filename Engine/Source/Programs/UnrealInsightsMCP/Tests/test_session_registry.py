"""The session registry: trace_open returns a session_id and leaves the earlier traces loaded; trace_sessions lists them;
a session_id names the trace a tool works on, also for a tool with a closed parameter set; trace_close frees one trace
by id; trace_compare_frames compares two traces; two conversations of one workspace share the loaded traces while each
keeps its own current trace; the only loaded trace of a workspace serves a conversation without a current trace and
becomes its current trace once a tool has worked on it (not when a call only reports or is rejected), and several make
it an error that names them; the session caps (by count, and by resident memory, absolute or as a percentage of the
physical memory) free the least recently used trace that no live conversation has as its current one, before a trace
loads and again once it is loaded, and a trace_open of a file that is missing or not a trace, or a trace that ends
inside or with its header, frees nothing; a trace with a header and no complete event is an error too, as is one with
an unknown transport version, naming the analysis engine's error, and a trace cut short loads what it holds; a trace
damaged after its first scope loads what the analysis read, with the engine's warning; a trace that nobody holds is freed after the grace, unless calls keep naming it. Needs UIMCP_TEST_TRACE, which must add 200 MB
to the server's resident memory. Any platform."""
import json
import os
import re
import struct
import time

from common import (IS_WINDOWS, SMALL_TRACE, Proxy, check, daemon_log, env_for, fresh_state, have_trace, need, report,
                    require_exe, section, skip, stop_daemons, wait_until)
from trace_writer import THREAD_TID, UINT32, UINT8_ARRAY, WIDE_STRING, TraceWriter, varint

require_exe()
if not have_trace(SMALL_TRACE):
    skip("set UIMCP_TEST_TRACE to a small trace file")


def call(proxy, rid, toolset, name, args, timeout=300):
    """A toolset tool through call_tool (the tool-search default): its JSON result, {"error": ...} for a tool error, or
    the raw response for a protocol error."""
    return proxy.tool_result(rid, "call_tool", {"toolset_name": toolset, "tool_name": name, "arguments": args}, timeout=timeout)


def open_trace(proxy, rid, **args):
    result = proxy.tool_result(rid, "trace_open", {"file_path": SMALL_TRACE, **args}, timeout=300)
    return result if isinstance(result, dict) else {"error": str(result)}


def sessions(proxy, rid, **args):
    result = call(proxy, rid, "trace-session", "trace_sessions", args, timeout=60)
    return result if isinstance(result, dict) else {"error": str(result)}


def ids(listing):
    return [s.get("session_id") for s in listing.get("sessions", [])]


def error_of(result):
    """The error text of a result: a tool error's text, a protocol error's message, "" if there is no error."""
    err = result.get("error", "") if isinstance(result, dict) else str(result)
    return err.get("message", json.dumps(err)) if isinstance(err, dict) else str(err)


class DamagingTraceWriter(TraceWriter):
    def raw(self, data):
        """Writes bytes as they are, in a packet of their own on the thread's stream."""
        self._switch(THREAD_TID)
        self._flush()
        self._append(bytes(data))
        self._flush()


def write_scope_trace(path, damage=None):
    """A synthetic trace with one CPU scope, from 1.0 to 1.5 s; damage(trace), if given, writes more after it."""
    with DamagingTraceWriter(path) as trace:
        trace.declare("CpuProfiler", "EventSpec", [("Id", UINT32), ("Name", WIDE_STRING)])
        trace.declare("CpuProfiler", "EventBatchV3", [("Data", UINT8_ARRAY)])
        trace.event("CpuProfiler", "EventSpec", Id=1, Name="SynthTick")
        trace.event("CpuProfiler", "EventBatchV3", Data=varint((trace.cycle(1.0) << 2) | 1) + varint(1 << 1)
                    + varint(trace.cycle(1.5) << 2))
        if damage:
            damage(trace)


def unknown_event_between_scopes(trace):
    # An event of uid 12, below the uids events are declared with and not one the analysis engine knows, which stops
    # the analysis; then a second scope, from 2.0 s.
    trace.raw(struct.pack("<H", (12 << 1) | 1))
    trace.event("CpuProfiler", "EventBatchV3", Data=varint((trace.cycle(2.0) << 2) | 1) + varint(1 << 1)
                + varint(trace.cycle(2.5) << 2))


def write_cut_traces(directory):
    """Files cut from or damaged after a synthetic trace with one CPU scope: {what: path}. A "TRC2" header is the magic,
    a 16-bit metadata size, the metadata, and the transport and protocol versions, a byte each. Packets follow, each a
    16-bit size (its 4-byte header included), a 16-bit thread id and the thread's data: event declarations first, then
    the first event, $Trace.NewTrace, in the first packet of the important events (thread 1)."""
    whole = os.path.join(directory, "whole.utrace")
    write_scope_trace(whole)
    with open(whole, "rb") as f:
        data = f.read()
    header = 4 + 2 + struct.unpack_from("<H", data, 4)[0] + 2
    packet = header
    while struct.unpack_from("<H", data, packet + 2)[0] != 1:
        packet += struct.unpack_from("<H", data, packet)[0]
    first_event = packet + 4
    cuts = {"after its magic": data[:4], "inside its header": data[:header - 1], "with its header": data[:header],
            "inside its first packet's header": data[:header + 3], "inside its first event": data[:first_event + 8],
            "with an unknown transport version": data[:header - 2] + bytes([0x7F]) + data[header - 1:]}
    paths = {}
    for number, (what, content) in enumerate(cuts.items()):
        paths[what] = os.path.join(directory, f"cut{number}.utrace")
        with open(paths[what], "wb") as f:
            f.write(content)
    paths["with an unknown event between two scopes"] = os.path.join(directory, "unknown_event.utrace")
    write_scope_trace(paths["with an unknown event between two scopes"], unknown_event_between_scopes)
    paths["with bytes after its events"] = os.path.join(directory, "bytes_after.utrace")
    write_scope_trace(paths["with bytes after its events"], lambda trace: trace.raw(b"\xff\xff\xff"))
    return paths


def same_path(a, b):
    a, b = os.path.realpath(a or ""), os.path.realpath(b or "")
    return a.lower() == b.lower() if IS_WINDOWS else a == b


section("single process: trace_open returns a session_id, and the earlier trace stays loaded")
state = fresh_state("registry_single")
p = Proxy(env_for(state, "registry-single"), mode_args=())
first = open_trace(p, 1)
check(first.get("session_id") == "s1", f"the first trace_open is s1 ({str(first)[:100]})")
second = open_trace(p, 2)
check(second.get("session_id") == "s2" and "evicted" not in second, f"the second is s2, nothing evicted ({str(second)[:100]})")
listed = sessions(p, 3)
check(ids(listed) == ["s1", "s2"] and listed.get("current_session_id") == "s2" and listed.get("count") == 2,
      f"trace_sessions lists s1 and s2, current s2 ({str(listed)[:160]})")
current = next((s for s in listed.get("sessions", []) if s.get("session_id") == "s2"), {})
check(current.get("current") is True and same_path(current.get("file"), SMALL_TRACE) and "covered_s" in current
      and current.get("include_memory") is False and isinstance(current.get("opened_seconds_ago"), (int, float)),
      f"a listing carries current, file, coverage, the open options and the age ({str(current)[:160]})")

section("session_id names the trace a tool works on; the default is the current trace")
info_default = call(p, 4, "trace-cpu", "trace_session_info", {})
info_s1 = call(p, 5, "trace-cpu", "trace_session_info", {"session_id": "s1"})
check(not error_of(info_default) and not error_of(info_s1), f"trace_session_info works with and without session_id ({str(info_s1)[:80]})")
regions = call(p, 6, "trace-cpu", "trace_regions", {"session_id": "s1", "name_filter": "zzz-no-such-region"})
check(not error_of(regions), f"trace_regions, whose parameter set is closed, accepts session_id ({str(regions)[:100]})")
unknown = call(p, 7, "trace-cpu", "trace_session_info", {"session_id": "s9"})
check("Unknown session_id 's9'" in error_of(unknown), f"an unknown session_id is an error that names it ({str(unknown)[:120]})")
bad = p.tool(8, "call_tool", {"toolset_name": "trace-cpu", "tool_name": "trace_session_info", "arguments": {"session_id": 5}}, timeout=60)
check(bad is not None and bad.get("error", {}).get("code") == -32602, f"a session_id that is not a string is a -32602 error ({str(bad)[:120]})")
server = call(p, 9, "trace-session", "server_info", {})
check(server.get("session_id") == "s2" and server.get("loaded_traces") == 2, f"server_info: session_id s2, loaded_traces 2 ({str(server)[:100]})")
check(call(p, 10, "trace-session", "server_info", {"session_id": "s1"}).get("session_id") == "s1", "server_info with session_id s1 reports s1")

section("trace_compare_frames compares two traces")
ranges = {"range_a_start": 0, "range_a_end": 4, "range_b_start": 0, "range_b_end": 4}
across = call(p, 11, "trace-cpu", "trace_compare_frames", dict(ranges, session_id_b="s1"))
check(across.get("session_id_a") == "s2" and across.get("session_id_b") == "s1", f"the result names both traces ({str(across)[:160]})")
timers = across.get("timers", []) if isinstance(across, dict) else []
# A timer without metadata is listed per trace, as Timer_<id> (<session id>), so it matches nothing on the other side
# and its delta is its whole total; every named timer must come out equal.
named = [t for t in timers if not re.fullmatch(r"Timer_\d+ \(s[12]\)", t.get("name", ""))]
check(bool(named) and all(abs(t.get("delta_ms", 1.0)) < 1e-6 for t in named),
      f"the same frames of the same file: every named timer's delta is 0 ({len(named)} named timers; {len(timers) - len(named)} without metadata, listed per trace)")
within = call(p, 12, "trace-cpu", "trace_compare_frames", ranges)
check("session_id_a" not in within and "timers" in within, "within one trace the result is as before, without session ids")
unknown_b = call(p, 13, "trace-cpu", "trace_compare_frames", dict(ranges, session_id_b="s7"))
check("Unknown session_id_b 's7'" in error_of(unknown_b), f"an unknown session_id_b is an error that names it ({str(unknown_b)[:120]})")
bad_b = p.tool(21, "call_tool", {"toolset_name": "trace-cpu", "tool_name": "trace_compare_frames", "arguments": dict(ranges, session_id_b=7)}, timeout=60)
check(bad_b is not None and bad_b.get("error", {}).get("code") == -32602,
      f"a session_id_b that is not a string is a -32602 error, not a comparison within one trace ({str(bad_b)[:120]})")

section("trace_close frees one trace by id; the current trace stays")
closed = call(p, 14, "trace-session", "trace_close", {"session_id": "s1"})
check(closed.get("status") == "closed" and closed.get("session_id") == "s1" and same_path(closed.get("file"), SMALL_TRACE),
      f"closed s1 ({str(closed)[:120]})")
listed = sessions(p, 15)
check(ids(listed) == ["s2"] and listed.get("current_session_id") == "s2", f"s2 remains, current ({str(listed)[:120]})")
check("Unknown session_id 's1'" in error_of(call(p, 16, "trace-cpu", "trace_session_info", {"session_id": "s1"})), "s1 is unknown afterwards")
closed_current = call(p, 17, "trace-session", "trace_close", {})
check(closed_current.get("status") == "closed" and closed_current.get("session_id") == "s2", f"trace_close without an id closes the current trace ({str(closed_current)[:100]})")
check("No trace loaded" in json.dumps(call(p, 18, "trace-cpu", "trace_session_info", {})), "then no trace is loaded")
check(call(p, 19, "trace-session", "trace_close", {}).get("status") == "not_loaded", "another trace_close: not_loaded")
check(sessions(p, 20).get("count") == 0, "trace_sessions lists nothing")
p.close()

section("the session cap frees the least recently used trace that no live conversation has as its current one")
state = fresh_state("registry_cap")
p = Proxy(env_for(state, "registry-cap", UNREAL_INSIGHTS_MCP_MAX_SESSIONS="2"), mode_args=())
need(open_trace(p, 1).get("session_id") == "s1", "s1 opened")
need(open_trace(p, 2).get("session_id") == "s2", "s2 opened")
need(not error_of(call(p, 3, "trace-cpu", "trace_session_info", {"session_id": "s1"})), "s1 used after s2")
third = open_trace(p, 4)
evicted = third.get("evicted", [])
check(third.get("session_id") == "s3" and [e.get("session_id") for e in evicted] == ["s2"] and same_path((evicted or [{}])[0].get("file"), SMALL_TRACE),
      f"the third open frees s2, the least recently used, and reports it ({str(third.get('evicted'))[:120]})")
check(ids(sessions(p, 5)) == ["s1", "s3"], "s1 and s3 remain")
check("Freed trace session s2" in "\n".join(p.err) and "evicted, 3 trace sessions loaded, cap 2" in "\n".join(p.err), "the server logged the eviction and its reason")
missing = p.tool_result(6, "trace_open", {"file_path": SMALL_TRACE + ".missing"}, timeout=60)
check("Trace file not found" in error_of(missing if isinstance(missing, dict) else {"error": str(missing)}),
      f"a trace_open of a file that does not exist is an error ({str(missing)[:120]})")
check(ids(sessions(p, 7)) == ["s1", "s3"] and "Freed trace session s1" not in "\n".join(p.err),
      "and frees no loaded trace, although the cap would have made room for the new one")
os.makedirs(state, exist_ok=True)
empty_file = os.path.join(state, "empty.utrace")
open(empty_file, "wb").close()
garbage_file = os.path.join(state, "garbage.utrace")
with open(garbage_file, "wb") as f:
    f.write(b"not a trace file at all, just text long enough to hold a header")
not_trace = p.tool_result(8, "trace_open", {"file_path": empty_file}, timeout=60)
check("Not a trace file" in error_of(not_trace if isinstance(not_trace, dict) else {"error": str(not_trace)}),
      f"an empty file is an error too, not a trace with no data ({str(not_trace)[:120]})")
not_trace = p.tool_result(9, "trace_open", {"file_path": garbage_file}, timeout=60)
check("Not a trace file" in error_of(not_trace if isinstance(not_trace, dict) else {"error": str(not_trace)}),
      f"so is a file without the trace header ({str(not_trace)[:120]})")
cut_traces = write_cut_traces(state)
for rid, what in enumerate(("after its magic", "inside its header", "with its header"), start=20):
    cut = p.tool_result(rid, "trace_open", {"file_path": cut_traces[what]}, timeout=60)
    check("Not a trace file" in error_of(cut if isinstance(cut, dict) else {"error": str(cut)}),
          f"so is a trace that ends {what}, before any event ({str(cut)[:160]})")
check(ids(sessions(p, 10)) == ["s1", "s3"] and "Freed trace session s1" not in "\n".join(p.err), "and none frees a loaded trace")
p.close()

section("the memory cap frees the least recently used trace once the new trace is loaded and its memory counts")
state = fresh_state("registry_memcap")
# The server's resident memory before and after one trace sizes a cap between one and two loaded traces.
p = Proxy(env_for(state, "registry-measure", UNREAL_INSIGHTS_MCP_MAX_MEMORY_MB="0"), mode_args=())
before = call(p, 1, "trace-session", "server_info", {}).get("memory_used_bytes")
need(open_trace(p, 2).get("session_id") == "s1", "s1 opened")
after = call(p, 3, "trace-session", "server_info", {}).get("memory_used_bytes")
p.close()
trace_mb = ((after or 0) - (before or 0)) // 2**20
# A cap between one and two loaded traces needs a trace footprint well above the noise of the resident memory, so a
# trace that adds less fails this check instead of skipping the eviction checks unnoticed.
if check(trace_mb >= 200, f"the trace adds {trace_mb} MB to the server's resident memory, at least the 200 MB a cap between one and two traces needs (UIMCP_TEST_TRACE)"):
    cap_mb = (after // 2**20) + trace_mb // 2
    p = Proxy(env_for(state, "registry-memcap", UNREAL_INSIGHTS_MCP_MAX_MEMORY_MB=str(cap_mb)), mode_args=())
    check(wait_until(lambda: any(f"trace session caps: 4 traces, {cap_mb} MB resident" in line for line in p.err), timeout=10),
          f"the server logs its caps when it starts (cap {cap_mb} MB; one trace adds about {trace_mb} MB)")
    first = open_trace(p, 1)
    check(first.get("session_id") == "s1" and "evicted" not in first, f"s1 loads under the cap, nothing evicted ({str(first.get('evicted'))[:80]})")
    second = open_trace(p, 2)
    check(second.get("session_id") == "s2" and [e.get("session_id") for e in second.get("evicted", [])] == ["s1"],
          f"s2 takes the resident memory over the cap, so s1, held by nobody, is freed once s2 is loaded ({str(second.get('evicted'))[:100]})")
    check(any("evicted, " in line and f"MB resident, cap {cap_mb} MB" in line for line in p.err), "the log gives the resident memory and the cap in MB")
    check(ids(sessions(p, 3)) == ["s2"], "s2 alone remains")
    p.close()

section("a memory cap under the server's own footprint, the cap as a percentage of the physical memory, and both caps set")
p = Proxy(env_for(state, "registry-memcap-1", UNREAL_INSIGHTS_MCP_MAX_MEMORY_MB="1"), mode_args=())
need(open_trace(p, 1).get("session_id") == "s1", "s1 opened")
check(any("over the cap of 1 MB: each loaded trace is the current trace of a live conversation" in line for line in p.err),
      "s1, the current trace, is not freed although the cap is exceeded, and the log says why")
second = open_trace(p, 2)
check([e.get("session_id") for e in second.get("evicted", [])] == ["s1"], f"the second open frees s1 ({str(second.get('evicted'))[:100]})")
p.close()
p = Proxy(env_for(state, "registry-pct", UNREAL_INSIGHTS_MCP_MAX_MEMORY_PERCENT="10"), mode_args=())
check(wait_until(lambda: any("MB resident (10% of the physical memory)" in line for line in p.err), timeout=10),
      "UNREAL_INSIGHTS_MCP_MAX_MEMORY_PERCENT=10: the server logs a cap of 10% of the physical memory")
p.close()
p = Proxy(env_for(state, "registry-both", UNREAL_INSIGHTS_MCP_MAX_MEMORY_PERCENT="10", UNREAL_INSIGHTS_MCP_MAX_MEMORY_MB="0"), mode_args=())
check(wait_until(lambda: any("trace session caps: 4 traces, no cap by memory" in line for line in p.err), timeout=10),
      "with both set, UNREAL_INSIGHTS_MCP_MAX_MEMORY_MB wins (0: no cap by memory)")
p.close()

section("daemon: two conversations of one workspace share the loaded traces, each with its own current trace")
state = fresh_state("registry_daemon")
ws = dict(UNREAL_INSIGHTS_MCP_WORKSPACE="ws-one")
a = Proxy(env_for(state, "registry-a", **ws))
b = Proxy(env_for(state, "registry-b", **ws))
other = Proxy(env_for(state, "registry-other", UNREAL_INSIGHTS_MCP_WORKSPACE="ws-two"))
need(open_trace(a, 1).get("session_id") == "s1", "A opened s1")
listed_b = sessions(b, 1)
check(ids(listed_b) == ["s1"] and listed_b.get("current_session_id") is None, f"B lists s1, which is not B's current trace ({str(listed_b)[:120]})")
server_b = call(b, 11, "trace-session", "server_info", {})
check(server_b.get("session_id") == "s1" and sessions(b, 12).get("current_session_id") is None,
      f"server_info tells B that its calls work on s1 by default, without making s1 B's current trace ({str(server_b.get('session_id'))})")
b.tool_result(13, "list_toolsets", {})
b.tool_result(14, "describe_toolset", {"toolset_name": "trace-cpu"})
check(sessions(b, 15).get("current_session_id") is None, "nor do list_toolsets and describe_toolset, which use no trace")
rejected = call(b, 16, "trace-cpu", "trace_timing_calltree", {})
check(isinstance(rejected, dict) and isinstance(rejected.get("error"), dict) and rejected["error"].get("code") == -32602
      and sessions(b, 17).get("current_session_id") is None,
      f"nor does a call rejected as invalid params, trace_timing_calltree without timer_name ({str(rejected)[:100]})")
check(not error_of(call(b, 2, "trace-cpu", "trace_session_info", {})), "B's query without session_id uses the workspace's only trace")
check(sessions(b, 3).get("current_session_id") == "s1", "which became B's current trace")
need(open_trace(b, 4).get("session_id") == "s2", "B opened s2")
check(sessions(a, 2).get("current_session_id") == "s1" and ids(sessions(a, 3)) == ["s1", "s2"], "A's current trace is still s1, and A lists both")
check(sessions(b, 5).get("current_session_id") == "s2", "B's current trace is s2")
listed_other = sessions(other, 1)
check(ids(listed_other) == [] and listed_other.get("count") == 0 and listed_other.get("workspace") == "ws-two", f"another workspace lists nothing ({str(listed_other)[:120]})")
check(ids(sessions(other, 2, all_workspaces=True)) == ["s1", "s2"], "all_workspaces=true lists both")
check("No trace loaded" in json.dumps(call(other, 3, "trace-cpu", "trace_session_info", {})), "a query there without session_id: no trace loaded")
bad_b_no_trace = other.tool(31, "call_tool", {"toolset_name": "trace-cpu", "tool_name": "trace_compare_frames", "arguments": dict(ranges, session_id_b=7)}, timeout=60)
check(bad_b_no_trace is not None and isinstance(bad_b_no_trace.get("error"), dict) and bad_b_no_trace["error"].get("code") == -32602,
      f"and a session_id_b that is not a string is a -32602 error there too, with no trace loaded ({str(bad_b_no_trace)[:120]})")
check(not error_of(call(other, 4, "trace-cpu", "trace_session_info", {"session_id": "s1"})), "with session_id s1 it works from any workspace")
check(sessions(other, 5).get("current_session_id") is None, "which does not make s1 its current trace")

section("a conversation without a current trace, in a workspace with several loaded, is told to pass session_id")
c = Proxy(env_for(state, "registry-c", **ws))
ambiguous = error_of(call(c, 1, "trace-cpu", "trace_session_info", {}))
check("pass session_id" in ambiguous and "s1 (" in ambiguous and "s2 (" in ambiguous, f"the error names s1 and s2 ({ambiguous[:160]})")
check(not error_of(call(c, 2, "trace-cpu", "trace_session_info", {"session_id": "s2"})), "with session_id it works")
check(sessions(c, 3).get("current_session_id") is None, "and C still has no current trace")
c.close()

section("daemon: a trace that nobody holds is freed after the grace; a connected conversation's current trace is not")
a.close()
check(not wait_until(lambda: "Freed trace session s1" in daemon_log(state), timeout=1.5), "s1 is still loaded 1.5 s after A left")
check(wait_until(lambda: "Freed trace session s1" in daemon_log(state), timeout=15), "and freed after the grace (3 s), since no conversation holds or uses it")
check(ids(sessions(b, 6)) == ["s2"], "B lists s2 only")
time.sleep(4)
check(ids(sessions(b, 7)) == ["s2"], "B's current trace stays loaded while B is connected, however idle B is")
# Two conversations, so that each trace is its conversation's current one while the other loads: had one conversation
# opened both, the first would be held by nobody from the second trace_open on, and a load slower than the grace would
# free it before B's first call.
d = Proxy(env_for(state, "registry-d", **ws))
need(open_trace(d, 1).get("session_id") == "s3", "D opened s3")
d2 = Proxy(env_for(state, "registry-d2", **ws))
need(open_trace(d2, 1).get("session_id") == "s4", "D2 opened s4")
d.close()
d2.close()
# D and D2 are gone: their conversations hold s3 and s4 for the grace, then nobody does. On every call B names s3 with
# session_id and s4 as the trace range B of a compare comes from, which keeps both, for 8 s after both are let go.
started = time.monotonic()
unheld_since = None
rid = 100
while (unheld_since is None and time.monotonic() - started < 15) or (unheld_since is not None and time.monotonic() - unheld_since < 8):
    call(b, rid, "trace-cpu", "trace_session_info", {"session_id": "s3"}, timeout=30)
    call(b, rid + 1, "trace-cpu", "trace_compare_frames", dict(ranges, session_id_b="s4"), timeout=30)
    rid += 2
    log = daemon_log(state)
    if unheld_since is None and "'registry-d' let go of trace session s3" in log and "'registry-d2' let go of trace session s4" in log:
        unheld_since = time.monotonic()
    time.sleep(1)
log = daemon_log(state)
loaded = ids(sessions(b, rid))
need(unheld_since is not None, "the conversations of D and D2 let go of s3 and s4 within 15 s")
check("Freed trace session s3" not in log and "s3" in loaded, "s3, held by nobody, survives 8 s of use by session_id from B")
check("Freed trace session s4" not in log and "s4" in loaded, "s4, held by nobody, survives 8 s as the range B trace of B's compares")
check(wait_until(lambda: "Freed trace session s3" in daemon_log(state) and "Freed trace session s4" in daemon_log(state), timeout=15),
      "and both are freed after the grace once that use stops")
# Loading a trace uses it: the grace of a trace that nobody holds runs from the end of its load, not from the start.
e = Proxy(env_for(state, "registry-e", **ws))
need(open_trace(e, 1).get("session_id") == "s5", "E opened s5")
opened_s5 = time.monotonic()
need(open_trace(e, 2).get("session_id") == "s6", "E opened s6, so nobody holds s5")
loaded_s6 = time.monotonic() - opened_s5
freed = wait_until(lambda: "Freed trace session s5" in daemon_log(state), timeout=15)
held_for = time.monotonic() - opened_s5
check(freed and held_for >= 2.9, f"s5 is freed {held_for:.1f} s after its trace_open returned, no sooner than the grace, although the load of s6 took {loaded_s6:.1f} s of that time")
e.close()
b.close()
other.close()
stop_daemons(state)

section("daemon: the cap never frees a live conversation's current trace")
state = fresh_state("registry_daemon_cap")
cap = dict(UNREAL_INSIGHTS_MCP_WORKSPACE="ws-cap", UNREAL_INSIGHTS_MCP_MAX_SESSIONS="2")
a = Proxy(env_for(state, "cap-a", **cap))
b = Proxy(env_for(state, "cap-b", **cap))
need(open_trace(a, 1).get("session_id") == "s1", "A opened s1")
need(open_trace(b, 1).get("session_id") == "s2", "B opened s2")
third = open_trace(a, 2)
check([e.get("session_id") for e in third.get("evicted", [])] == ["s1"], f"A's next open frees A's previous trace s1, not B's current trace s2 ({str(third.get('evicted'))[:100]})")
check(ids(sessions(a, 3)) == ["s2", "s3"], "s2 and s3 remain")
check(not error_of(call(b, 2, "trace-cpu", "trace_session_info", {})), "B still works on s2")
a.close()
b.close()
stop_daemons(state)

section("a trace with a header and no complete event is an error; a trace cut short or damaged loads what it holds")
state = fresh_state("registry_cut")
os.makedirs(state, exist_ok=True)
cut_traces = write_cut_traces(state)
p = Proxy(env_for(state, "registry-cut"), mode_args=())
for rid, what in enumerate(("inside its first packet's header", "inside its first event"), start=10):
    cut = p.tool_result(rid, "trace_open", {"file_path": cut_traces[what]}, timeout=60)
    check("The trace holds no event" in error_of(cut if isinstance(cut, dict) else {"error": str(cut)}),
          f"a trace that ends {what} is an error, not a trace with no data ({str(cut)[:200]})")
    listed = sessions(p, rid + 10)
    check("sessions" in listed and ids(listed) == [], f"and leaves no session ({str(listed)[:120]})")
cut = p.tool_result(4, "trace_open", {"file_path": cut_traces["with an unknown transport version"]}, timeout=60)
check("The trace holds no event (Unknown transport version: 127" in error_of(cut if isinstance(cut, dict) else {"error": str(cut)}),
      f"a trace with an unknown transport version is an error that names the analysis engine's ({str(cut)[:200]})")
damaged = p.tool_result(5, "trace_open", {"file_path": cut_traces["with an unknown event between two scopes"]}, timeout=60)
damaged = damaged if isinstance(damaged, dict) else {}
check(damaged.get("status") == "ok" and abs((damaged.get("duration_seconds") or 0) - 1.5) < 1e-6
      and any(w.startswith("The trace analysis reported a warning, so the trace's data may be incomplete: An unknown event UID (12)")
              for w in damaged.get("warnings", [])),
      f"a trace with an event of an unknown uid between two scopes loads up to it, the first scope (to 1.5 s), with the "
      f"analysis engine's warning, at which it stops ({str(damaged)[:300]})")
damaged = p.tool_result(6, "trace_open", {"file_path": cut_traces["with bytes after its events"]}, timeout=60)
damaged = damaged if isinstance(damaged, dict) else {}
check(damaged.get("status") == "ok" and damaged.get("timer_count") == 1
      and any("may be incomplete: Transport buffers are not empty at end of analysis" in w for w in damaged.get("warnings", [])),
      f"a trace with bytes after its events loads its scope, with the analysis engine's warning that data was left "
      f"({str(damaged)[:300]})")
short_trace = os.path.join(state, "short.utrace")
with open(SMALL_TRACE, "rb") as source, open(short_trace, "wb") as f:
    f.write(source.read(4 * 1024 * 1024))
short = p.tool_result(3, "trace_open", {"file_path": short_trace}, timeout=300)
check(isinstance(short, dict) and short.get("status") == "ok" and (short.get("timer_count") or 0) > 0,
      f"the first 4 MB of UIMCP_TEST_TRACE load, with their timers ({str(short)[:200]})")
p.close()

report()
