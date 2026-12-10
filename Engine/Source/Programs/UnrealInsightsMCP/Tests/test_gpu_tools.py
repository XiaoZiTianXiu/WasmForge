"""The trace-gpu toolset: trace_gpu_queues, the GPU busy, wait and idle time of each GPU queue over a time window. The
toolset and its tool in list_toolsets and describe_toolset; the include_gpu argument of trace_open; trace_gpu_queues
with no trace loaded; unique queue names; adjacent windows that add up (an
interval counts in the window it starts in); windows before and after the GPU data (empty, at the nearest edge of the
GPU data); windows partly outside the GPU data (the range is clamped to it, the same intervals count); argument errors (a time must be a finite JSON number, not out of range); argument names in any case. Values the tool computes from others (idle, percentages, sums) are not checked again.
trace_gpu_frame_summary, the GPU time per GPU frame: its parameters; the keys and the distributions of the whole-trace
answer; the per-queue frames with work against trace_gpu_queues; adjacent windows that add up (a frame counts in the
window it starts in); a window with no frame; the budget counts; the worst frames and top_n; argument errors.
trace_gpu_overview, the one-shot GPU dashboard: its parameter; the keys and the capabilities; the queues of
trace_gpu_queues and the frame values of trace_gpu_frame_summary, equal; its warnings; the GPU counter names, which
trace_counter_values finds; argument errors.
GPU analysis runs only with include_gpu: without it, no GPU keys in the trace_open answer, no GPU counters, and
the trace-gpu tools ask for include_gpu=true; trace_sessions shows the flag of each trace. A trace without GPU events,
opened with include_gpu: has_gpu_data false, the no-GPU-data error, and an overview with only gpu_data "none" and
that text as its warning.
Expected values come from the same run, not from one trace. The sections with GPU data need UIMCP_TEST_GPU_TRACE, a
trace with GPU events (-trace=gpu,frame,cpu); the no-GPU-data section needs UIMCP_TEST_TRACE, a trace with no GPU
events. Any platform."""
import itertools
import json
import os

from common import (GPU_TRACE, SMALL_TRACE, Proxy, check, env_for, fresh_state, have_trace, info, need, report,
                    require_exe, section, tool_json)

require_exe()

# The values of a queue that are 0 when the window has no GPU work.
WINDOW_VALUES = ("work_count", "zero_length_work_count", "busy_ms", "wait_ms", "idle_ms", "busy_pct", "wait_pct",
                 "idle_pct", "avg_busy_ms_per_frame")
# Rounding: ms and % have 2 decimals, so a sum of rounded values can be off by a few hundredths; seconds have 3.
ROUNDING = 0.02
SECONDS = 0.0005
# The fields of a trace_gpu_frame_summary distribution; idle_ms has the first three only. Here and below, the order of
# the keys in an object is not checked: JSON clients read keys by name.
DISTRIBUTION = ("min", "avg", "p50", "p95", "p99", "max")
IDLE_DISTRIBUTION = ("min", "avg", "p50")
# The keys of a trace_gpu_overview answer with GPU work, plus "warnings" when there is a warning. The frame values
# are the ones trace_gpu_frame_summary gives too.
OVERVIEW_KEYS = ("gpu_data", "configuration", "capabilities", "queues", "gpu_frame_count", "first_frame_s",
                 "last_frame_s", "metric", "gpu_time_ms", "max_queue_busy_ms", "budget_ms", "budget_source",
                 "over_budget_count", "over_budget_pct", "max_queue_over_budget_count", "max_queue_over_budget_pct",
                 "gpu_counters")
FRAME_KEYS = OVERVIEW_KEYS[4:16]
CAPABILITIES = ("gpu_work", "gpu_wait", "breadcrumbs", "rdg_pass_name_scopes", "draw_scopes")
# The build configurations of the session metadata.
CONFIGURATIONS = ("Unknown", "Debug", "DebugGame", "Development", "Shipping", "Test")


def gpu_tool(proxy, rid, tool_name, arguments):
    """A trace-gpu tool through call_tool (the tool-search default): (the response, its JSON result or
    {"error": ...}, isError)."""
    msg = proxy.tool(rid, "call_tool", {"toolset_name": "trace-gpu", "tool_name": tool_name, "arguments": arguments},
                     timeout=120)
    return msg, tool_json(msg), bool(msg and msg.get("result", {}).get("isError"))


def gpu_queues(proxy, rid, arguments):
    """trace_gpu_queues through call_tool: as gpu_tool."""
    return gpu_tool(proxy, rid, "trace_gpu_queues", arguments)


def frame_summary(proxy, rid, arguments):
    """trace_gpu_frame_summary through call_tool: as gpu_tool."""
    return gpu_tool(proxy, rid, "trace_gpu_frame_summary", arguments)


def overview(proxy, rid, arguments):
    """trace_gpu_overview through call_tool: as gpu_tool."""
    return gpu_tool(proxy, rid, "trace_gpu_overview", arguments)


def gpu_tool_text(proxy, rid, tool_name, arguments_text):
    """gpu_tool, with the arguments given as JSON text, for the tokens json.dumps does not write (inf, nan, 1e9999):
    the response."""
    text = json.dumps({"jsonrpc": "2.0", "id": rid, "method": "tools/call",
                       "params": {"name": "call_tool", "arguments": {"toolset_name": "trace-gpu",
                                                                    "tool_name": tool_name, "arguments": "ARGS"}}})
    proxy.proc.stdin.write((text.replace('"ARGS"', arguments_text) + "\n").encode())
    proxy.proc.stdin.flush()
    response = proxy.wait_for(rid, 120)
    return response[1] if response else None


def protocol_error_code(msg):
    """The JSON-RPC error code of a response; None for a result or no response."""
    error = msg.get("error") if isinstance(msg, dict) else None
    return error.get("code") if isinstance(error, dict) else None


def open_trace(proxy, rid, path, include_gpu):
    """trace_open path, with include_gpu true or not given: its answer; a status that is not ok fails the test."""
    arguments = {"file_path": path, "include_gpu": True} if include_gpu else {"file_path": path}
    opened = proxy.tool_result(rid, "trace_open", arguments, timeout=300)
    need(isinstance(opened, dict) and opened.get("status") == "ok",
         f"trace_open {os.path.basename(path)} {'with' if include_gpu else 'without'} include_gpu ({str(opened)[:100]})")
    return opened


def listed_include_gpu(proxy, rid, session_id):
    """The include_gpu value of session_id in trace_sessions; None when the session or the field is missing."""
    listed = proxy.tool_result(rid, "call_tool", {"toolset_name": "trace-session", "tool_name": "trace_sessions",
                                                  "arguments": {}}, timeout=60)
    sessions = listed.get("sessions", []) if isinstance(listed, dict) else []
    return next((entry.get("include_gpu") for entry in sessions if entry.get("session_id") == session_id), None)


def queues_of(answer):
    """The queues of a trace_gpu_queues answer, by name."""
    return {queue.get("name"): queue for queue in answer.get("queues", [])}


def near(a, b, tolerance=ROUNDING):
    return isinstance(a, (int, float)) and isinstance(b, (int, float)) and abs(a - b) <= tolerance + 1e-9


def is_distribution(dist, keys):
    """dist has exactly keys, with min <= p50 <= p95 <= p99 <= max (the ones it has) and avg between min and max,
    within rounding."""
    if not isinstance(dist, dict) or set(dist) != set(keys):
        return False
    ordered = [dist[key] for key in ("min", "p50", "p95", "p99", "max") if key in dist]
    return (all(low <= high + ROUNDING for low, high in zip(ordered, ordered[1:]))
            and dist["min"] <= dist["avg"] + ROUNDING and ("max" not in dist or dist["avg"] <= dist["max"] + ROUNDING))


section("registry: list_toolsets lists trace-gpu, with GPU frame time and trace_gpu_overview to start with; "
        "describe_toolset trace-gpu has three tools, trace_gpu_queues, trace_gpu_frame_summary and trace_gpu_overview, "
        "and their parameters; trace_open has the boolean include_gpu, which the three descriptions name")
state = fresh_state("gpu_tools_registry")
p = Proxy(env_for(state, "gpu-tools-registry"), mode_args=())
listed = p.tool(1, "list_toolsets", {}) or {}
catalog = (listed.get("result", {}).get("content") or [{}])[0].get("text", "")
need(catalog, f"the server starts and list_toolsets answers ({str(listed)[:100]})")
gpu_line = next((line for line in catalog.splitlines() if line.startswith("- trace-gpu:")), "")
check(gpu_line, "list_toolsets lists trace-gpu")
# Only a key phrase of the toolset text: the toolset names the frame time once trace_gpu_frame_summary is there.
check("GPU frame time" in gpu_line, f"the trace-gpu toolset text names GPU frame time ({gpu_line[:120]})")
check("trace_gpu_overview" in gpu_line, f"the trace-gpu toolset text names trace_gpu_overview ({gpu_line[:160]})")
described = p.tool_result(2, "describe_toolset", {"toolset_name": "trace-gpu"})
described = described if isinstance(described, dict) else {}
check(set(described) == {"trace_gpu_queues", "trace_gpu_frame_summary", "trace_gpu_overview"},
      f"describe_toolset trace-gpu: trace_gpu_queues, trace_gpu_frame_summary and trace_gpu_overview "
      f"({sorted(described)})")
properties = set(described.get("trace_gpu_queues", {}).get("inputSchema", {}).get("properties", {}))
# session_id is added by the registry to every tool that works on a trace.
check(properties == {"start_time", "end_time", "session_id"},
      f"trace_gpu_queues parameters: start_time, end_time and the registry's session_id ({sorted(properties)})")
summary_schema = described.get("trace_gpu_frame_summary", {}).get("inputSchema", {}).get("properties", {})
check(set(summary_schema) == {"budget_ms", "start_time", "end_time", "top_n", "session_id"},
      f"trace_gpu_frame_summary parameters: budget_ms, start_time, end_time, top_n and session_id "
      f"({sorted(summary_schema)})")
check(summary_schema.get("top_n", {}).get("type") == "integer",
      f"trace_gpu_frame_summary: top_n is an integer ({summary_schema.get('top_n')})")
overview_schema = described.get("trace_gpu_overview", {}).get("inputSchema", {}).get("properties", {})
# No time range and no worst frames: the overview is over the whole trace.
check(set(overview_schema) == {"budget_ms", "session_id"},
      f"trace_gpu_overview parameters: budget_ms and session_id ({sorted(overview_schema)})")
tools = ((p.rpc(3, "tools/list", {}) or {}).get("result") or {}).get("tools", [])
open_schema = next((tool.get("inputSchema", {}) for tool in tools if tool.get("name") == "trace_open"), {})
include_gpu = open_schema.get("properties", {}).get("include_gpu")
check(isinstance(include_gpu, dict) and include_gpu.get("type") == "boolean",
      f"tools/list: trace_open has include_gpu, a boolean ({include_gpu})")
# Only the name of the flag the caller must pass, not the description text.
check("include_gpu" in described.get("trace_gpu_queues", {}).get("description", ""),
      "the trace_gpu_queues description names include_gpu")
check("include_gpu" in described.get("trace_gpu_frame_summary", {}).get("description", ""),
      "the trace_gpu_frame_summary description names include_gpu")
check("include_gpu=true" in described.get("trace_gpu_overview", {}).get("description", ""),
      "the trace_gpu_overview description names include_gpu=true")

section("no trace: before any trace_open, the trace-gpu tools say that no trace is loaded, not that include_gpu is "
        "missing")
for rid, (tool_name, call) in enumerate((("trace_gpu_queues", gpu_queues), ("trace_gpu_frame_summary", frame_summary),
                                         ("trace_gpu_overview", overview)), start=4):
    _, no_trace, is_error = call(p, rid, {})
    check(is_error and "No trace loaded" in no_trace.get("error", "") and "include_gpu" not in no_trace.get("error", ""),
          f"{tool_name}: no trace loaded, no include_gpu in the error ({str(no_trace)[:120]}, isError {is_error})")
p.close()

if not have_trace(GPU_TRACE):
    info("skipped: the sections with GPU data (queues, windows, windows before, after and partly outside the GPU data, "
         "argument errors, argument names in any case, the frame summary sections, the overview sections, the GPU "
         "trace opened without include_gpu); set UIMCP_TEST_GPU_TRACE to a trace with GPU events")
else:
    section("queues: no queue name twice; trace_sessions shows include_gpu true")
    state = fresh_state("gpu_tools_queues")
    rids = itertools.count(1)
    p = Proxy(env_for(state, "gpu-tools-queues"), mode_args=())
    flagged = open_trace(p, next(rids), GPU_TRACE, True)
    listed_flag = listed_include_gpu(p, next(rids), flagged.get("session_id"))
    check(listed_flag is True, f"trace_sessions: include_gpu true for {flagged.get('session_id')} ({listed_flag})")
    _, whole, is_error = gpu_queues(p, next(rids), {})
    need(not is_error and "queues" in whole, f"trace_gpu_queues with no argument answers ({str(whole)[:120]})")
    for queue in whole["queues"]:
        info(str(queue))
    names = [queue.get("name") for queue in whole["queues"]]
    # A queue declared twice would be listed twice.
    check(len(set(names)) == len(names), f"no queue name twice ({names})")

    section("windows: an interval counts in the window it starts in, so two halves add up to the whole window")
    rng = whole.get("range", {})
    start, end = rng.get("start_s"), rng.get("end_s")
    need(isinstance(start, (int, float)) and isinstance(end, (int, float)), f"a range with numbers ({rng})")
    a, c = start + (end - start) / 3, end - (end - start) / 3
    b = (a + c) / 2
    answers = {}
    for key, window in (("ac", (a, c)), ("ab", (a, b)), ("bc", (b, c))):
        _, answer, is_error = gpu_queues(p, next(rids), {"start_time": window[0], "end_time": window[1]})
        need(not is_error and "queues" in answer, f"[{window[0]:.3f}, {window[1]:.3f}] answers ({str(answer)[:100]})")
        answers[key] = queues_of(answer)
    for name in queues_of(whole):
        ac, ab, bc = (answers[key].get(name, {}) for key in ("ac", "ab", "bc"))
        need(ac and ab and bc, f"{name} in every window answer")
        # Each interval is in one half only: the one it starts in.
        check(ab["work_count"] + bc["work_count"] == ac["work_count"],
              f"{name}: work_count [a,b) {ab['work_count']} + [b,c) {bc['work_count']} = [a,c) {ac['work_count']}")
        for key in ("busy_ms", "wait_ms"):
            check(near(ab[key] + bc[key], ac[key]), f"{name}: {key} [a,b) {ab[key]} + [b,c) {bc[key]} = [a,c) {ac[key]}")

    def check_empty_at(answer, is_error, edge, what):
        """A window fully outside the GPU data: no error, start_s = end_s = edge, range_ms 0, every value 0."""
        echoed = answer.get("range", {})
        check(not is_error and echoed.get("start_s") == echoed.get("end_s") == edge and echoed.get("range_ms") == 0,
              f"{what}: start_s = end_s = {edge}, range_ms 0 ({echoed}, isError {is_error})")
        # A range of 0: the percentages must not divide by it.
        for name, queue in queues_of(answer).items():
            nonzero = [key for key in WINDOW_VALUES if queue.get(key) != 0]
            check(not nonzero, f"{what}, {name}: every value and percentage is 0 (not: {nonzero})")

    section("a window before the GPU data: [0, start_s - 0.01) is empty, at the start of the GPU data")
    if start > 0.02:
        _, answer, is_error = gpu_queues(p, next(rids), {"start_time": 0, "end_time": start - 0.01})
        check_empty_at(answer, is_error, start, "[0, start_s - 0.01)")
    else:
        info(f"skipped: a window before the GPU data, the GPU data starts at {start} s")

    section("a window after the GPU data: with start_time only and with both edges, empty, at the end of the GPU data")
    _, answer, is_error = gpu_queues(p, next(rids), {"start_time": end + 10})
    check_empty_at(answer, is_error, end, "start_time only, end_s + 10")
    _, answer, is_error = gpu_queues(p, next(rids), {"start_time": end + 10, "end_time": end + 20})
    check_empty_at(answer, is_error, end, "[end_s + 10, end_s + 20)")

    section("windows partly outside the GPU data: the range is clamped to the GPU data, so the time outside it is not "
            "idle, and the same intervals count")
    mid = (start + end) / 2
    # Each window gives the answer of the other one: the clamp makes its edge outside the data the data edge. The other
    # window has no edge outside the data, so if idle_ms held the time outside the data, the queues would differ. The
    # edge given inside the data is mid, not start_s or end_s: they have 3 decimals and can be rounded past an interval.
    # Expected range edges: None = mid.
    pairs = [("[mid, end_s + 10)", {"start_time": mid, "end_time": end + 10}, "start_time mid", {"start_time": mid},
              None, end)]
    if start > 0.02:
        pairs += [("[0, end_s + 10)", {"start_time": 0, "end_time": end + 10}, "no argument", {}, start, end),
                  ("[0, mid)", {"start_time": 0, "end_time": mid}, "end_time mid", {"end_time": mid}, start, None)]
    else:
        info(f"skipped: the windows that start at 0, the GPU data starts at {start} s")
    for what, arguments, other_what, other_arguments, start_s, end_s in pairs:
        _, answer, is_error = gpu_queues(p, next(rids), arguments)
        _, other, other_is_error = gpu_queues(p, next(rids), other_arguments)
        need(not is_error and not other_is_error and "queues" in answer and "queues" in other,
             f"{what} and {other_what} answer ({str(answer)[:80]}, {str(other)[:80]})")
        check(answer.get("range") == other.get("range") and queues_of(answer) == queues_of(other),
              f"{what}: the same range and queues as {other_what} ({answer.get('range')}, {other.get('range')})")
        echoed = answer["range"]
        check((echoed.get("start_s") == start_s if start_s is not None else near(echoed.get("start_s"), mid, SECONDS))
              and (echoed.get("end_s") == end_s if end_s is not None else near(echoed.get("end_s"), mid, SECONDS)),
              f"{what}: the range is clamped to the GPU data, {'start_s' if start_s is not None else 'mid'} to "
              f"{'end_s' if end_s is not None else 'mid'} ({echoed})")

    section("argument errors: -32602; a time must be a finite JSON number, small enough for the answer's milliseconds")
    # 1e304 s is 1e309 hundredths of a millisecond, past the double range: range_ms could not be rounded.
    for arguments, what in (({"start_time": 5, "end_time": 5}, "start_time = end_time"),
                            ({"start_time": "abc"}, "start_time not a number"),
                            ({"start_time": "5"}, "start_time a numeric string"),
                            ({"start_time": True}, "start_time a boolean"),
                            ({"end_time": False}, "end_time a boolean"),
                            ({"end_time": None}, "end_time null"),
                            ({"start_time": 1e306}, "start_time out of range"),
                            ({"end_time": 1e306}, "end_time out of range"),
                            ({"end_time": 1e304}, "end_time out of range for the rounding"),
                            ({"start_time_s": 1}, "an unknown argument")):
        msg, _, _ = gpu_queues(p, next(rids), arguments)
        check(protocol_error_code(msg) == -32602, f"{what} {arguments}: -32602 ({str(msg)[:120]})")
    # The engine's reader makes infinity of inf and of 1e9999, past the double range, and NaN of nan.
    for arguments_text in ('{"start_time": inf}', '{"start_time": 1e9999}', '{"start_time": nan}', '{"end_time": inf}',
                           '{"end_time": nan}'):
        msg = gpu_tool_text(p, next(rids), "trace_gpu_queues", arguments_text)
        check(protocol_error_code(msg) == -32602, f"{arguments_text}, not finite: -32602 ({str(msg)[:120]})")

    section("argument names in any case: START_TIME and End_Time give the answer of start_time and end_time")
    _, upper_keys, is_error = gpu_queues(p, next(rids), {"START_TIME": a, "End_Time": b})
    check(not is_error and queues_of(upper_keys) == answers["ab"],
          f"[{a:.3f}, {b:.3f}) with START_TIME and End_Time: the same queues as [a,b) (isError {is_error})")

    section("frame summary, whole trace: the keys of the answer; every distribution has its fields, sorted; the "
            "queues of trace_gpu_queues; the default budget and its warning")
    _, summary, is_error = frame_summary(p, next(rids), {})
    need(not is_error and isinstance(summary.get("gpu_frame_count"), int) and summary["gpu_frame_count"] > 0,
         f"trace_gpu_frame_summary with no argument answers with frames ({str(summary)[:120]})")
    count = summary["gpu_frame_count"]
    first, last = summary.get("first_frame_s"), summary.get("last_frame_s")
    check(summary.get("metric") == "gpuwork_union" and isinstance(first, (int, float)) and isinstance(last, (int, float))
          and first <= last and "range" not in summary and "frame_count" not in summary,
          f"metric gpuwork_union, first_frame_s {first} <= last_frame_s {last}, no range or frame_count key")
    distributions = {"gpu_time_ms": summary.get("gpu_time_ms"), "max_queue_busy_ms": summary.get("max_queue_busy_ms")}
    for queue in summary.get("queues", []):
        distributions[f"{queue.get('name')} busy_ms"] = queue.get("busy_ms")
        distributions[f"{queue.get('name')} wait_ms"] = queue.get("wait_ms")
    for what, dist in distributions.items():
        check(is_distribution(dist, DISTRIBUTION), f"{what}: min, avg, p50, p95, p99, max, sorted ({dist})")
    check(is_distribution(summary.get("idle_ms"), IDLE_DISTRIBUTION),
          f"idle_ms: min, avg and p50 only, sorted ({summary.get('idle_ms')})")
    gpu = summary.get("gpu_time_ms") or {}
    check([queue.get("name") for queue in summary.get("queues", [])] == names,
          f"the queues of trace_gpu_queues, in the same order ({[queue.get('name') for queue in summary.get('queues', [])]})")
    warnings = summary.get("warnings", [])
    check(summary.get("budget_source") == "default" and summary.get("budget_ms") == 33.3
          and any("budget_ms not given" in warning for warning in warnings),
          f"no budget_ms: budget_source default, budget_ms 33.3, the default-budget warning ({summary.get('budget_source')}, "
          f"{summary.get('budget_ms')}, {warnings})")
    _, given, is_error = frame_summary(p, next(rids), {"budget_ms": 1000})
    warnings = given.get("warnings")
    # Other warnings depend on the trace (draw events); an empty array is never sent.
    check(not is_error and given.get("budget_source") == "argument" and given.get("budget_ms") == 1000
          and (warnings is None or (warnings and not any("budget_ms not given" in warning for warning in warnings))),
          f"budget_ms 1000: budget_source argument, no default-budget warning, no empty warnings array "
          f"({given.get('budget_source')}, {warnings})")

    section("frame summary per queue: frames with work, the busy time per frame with work and the total busy time, against trace_gpu_queues")
    queue_values = queues_of(whole)
    for queue in summary.get("queues", []):
        name, with_work = queue.get("name"), queue.get("frames_with_work")
        other = queue_values.get(name, {})
        check(isinstance(with_work, int) and 0 <= with_work <= count and (with_work > 0) == (other.get("work_count", 0) > 0),
              f"{name}: 0 <= frames_with_work {with_work} <= gpu_frame_count {count}, and above 0 when trace_gpu_queues "
              f"counts work ({other.get('work_count')})")
        if isinstance(with_work, int) and with_work > 0:
            # Both tools sum the same intervals over the whole trace, so only rounding differs: each value has 2
            # decimals (off by up to 0.005), and the conversion scales the error of busy_ms.avg by count / with_work.
            converted = queue["busy_ms"]["avg"] * count / with_work
            expected = other.get("avg_busy_ms_per_frame", 0)
            check(abs(converted - expected) <= 0.005 * count / with_work + 0.005 + 0.001,
                  f"{name}: busy_ms.avg x gpu_frame_count / frames_with_work {converted:.3f} within rounding of "
                  f"trace_gpu_queues avg_busy_ms_per_frame {expected}")
            # Work with no frame number is in neither tool, so the busy time of all frames is the queue's busy time.
            total = queue["busy_ms"]["avg"] * count
            expected = other.get("busy_ms", 0)
            check(abs(total - expected) <= 0.005 * count + 0.005 + 0.001,
                  f"{name}: busy_ms.avg x gpu_frame_count {total:.3f} within rounding of trace_gpu_queues busy_ms {expected}")

    section("frame summary windows: a frame counts in the window it starts in, so two halves add up to the whole trace")
    # A budget must be above 0, and p50 is 0.00 when most frames have (almost) no work. The counts add up for any budget.
    budget = max(gpu.get("p50", 1), 0.01)
    # The frame edges have 3 decimals: 1 ms more on each side holds every frame.
    fa, fc = first - 0.001, last + 0.001
    fb = (fa + fc) / 2
    halves = {}
    for key, window in (("ac", (fa, fc)), ("ab", (fa, fb)), ("bc", (fb, fc))):
        _, answer, is_error = frame_summary(p, next(rids), {"start_time": window[0], "end_time": window[1],
                                                            "budget_ms": budget})
        need(not is_error and "gpu_frame_count" in answer,
             f"[{window[0]:.3f}, {window[1]:.3f}) answers ({str(answer)[:100]})")
        halves[key] = answer
    counts = {key: halves[key]["gpu_frame_count"] for key in halves}
    check(counts["ab"] + counts["bc"] == counts["ac"] == count,
          f"gpu_frame_count [a,b) {counts['ab']} + [b,c) {counts['bc']} = [a,c) {counts['ac']} = the whole trace {count}")
    over = {key: halves[key]["over_budget_count"] for key in halves}
    check(over["ab"] + over["bc"] == over["ac"],
          f"over_budget_count [a,b) {over['ab']} + [b,c) {over['bc']} = [a,c) {over['ac']} (budget_ms {budget})")
    for key, (low, high) in (("ab", (fa, fb)), ("bc", (fb, fc))):
        half = halves[key]
        if half["gpu_frame_count"]:
            check(half.get("first_frame_s", -1) >= low - SECONDS and half.get("last_frame_s", high) < high + SECONDS,
                  f"[{low:.3f}, {high:.3f}): its frames start in it ({half.get('first_frame_s')} to "
                  f"{half.get('last_frame_s')})")

    section("frame summary, a window with no frame: no error, gpu_frame_count 0, no distributions, no first or last "
            "frame, no worst frames, queues with frames_with_work 0 only, the no-frame warning")
    empty_windows = [("start_time last_frame_s + 10", {"start_time": last + 10})]
    if first > 0.02:
        empty_windows.insert(0, ("[0, first_frame_s - 0.01)", {"start_time": 0, "end_time": first - 0.01}))
    else:
        info(f"skipped: the window before the first frame, the first frame starts at {first} s")
    for what, arguments in empty_windows:
        _, empty, is_error = frame_summary(p, next(rids), arguments)
        present = [key for key in ("gpu_time_ms", "max_queue_busy_ms", "idle_ms", "first_frame_s", "last_frame_s")
                   if key in empty]
        queues_ok = all(queue == {"name": queue.get("name"), "frames_with_work": 0} for queue in empty.get("queues", []))
        check(not is_error and empty.get("gpu_frame_count") == 0 and not present and empty.get("worst_frames") == []
              and queues_ok and any("No GPU frame" in warning for warning in empty.get("warnings", [])),
              f"{what}: gpu_frame_count {empty.get('gpu_frame_count')}, keys that should be gone: {present}, worst_frames "
              f"{empty.get('worst_frames')}, queues {empty.get('queues')}, warnings {empty.get('warnings')}")

    section("frame summary budget: the frames strictly over budget_ms, for the GPU time and the busiest queue; the "
            "percentages of the frame count")
    # p50 and max are rounded to 2 decimals (off by up to 0.005): 0.006 above p50 is above the median, 0.006 below is
    # below it, and 0.01 above max is above every frame. A budget must be above 0, so p50 - 0.006 needs p50 >= 0.01.
    p50 = gpu.get("p50", 1)
    budgets = [("gpu_time_ms p50 + 0.006", p50 + 0.006)]
    if p50 >= 0.01:
        budgets.append(("gpu_time_ms p50 - 0.006", p50 - 0.006))
    else:
        info(f"skipped: budget_ms below the median, gpu_time_ms p50 is {p50}")
    budgets += [("gpu_time_ms max + 0.01", gpu.get("max", 1) + 0.01), ("0.001", 0.001)]
    for what, budget_ms in budgets:
        _, answer, is_error = frame_summary(p, next(rids), {"budget_ms": budget_ms})
        need(not is_error and "over_budget_count" in answer, f"budget_ms {what} answers ({str(answer)[:100]})")
        over_count, queue_over = answer["over_budget_count"], answer.get("max_queue_over_budget_count", -1)
        check(0 <= queue_over <= count and 0 <= over_count <= count
              and near(answer.get("over_budget_pct"), over_count * 100 / count, 0.006)
              and near(answer.get("max_queue_over_budget_pct"), queue_over * 100 / count, 0.006),
              f"budget_ms {what}: max_queue_over_budget_count {queue_over} and over_budget_count {over_count} <= "
              f"{count}, the percentages of {count} ({answer.get('max_queue_over_budget_pct')}, "
              f"{answer.get('over_budget_pct')})")
        # At most half the frames are strictly above the median, and at least half are at or above it, for any values.
        if what == "gpu_time_ms p50 + 0.006":
            check(over_count <= count / 2,
                  f"budget_ms just above the median: over_budget_count {over_count} <= gpu_frame_count / 2 ({count / 2})")
        elif what == "gpu_time_ms p50 - 0.006":
            check(over_count >= count / 2,
                  f"budget_ms just below the median: over_budget_count {over_count} >= gpu_frame_count / 2 ({count / 2})")
        elif what.startswith("gpu_time_ms max"):
            check(over_count == 0, f"budget_ms above the slowest frame: over_budget_count {over_count} is 0")

    section("frame summary worst frames and top_n: the count, the echo of the capped top_n, the order, and the values "
            "of each frame")
    for top_n, expected in ((None, min(10, count)), (0, 0), (3, min(3, count)), (500, min(100, count))):
        _, answer, is_error = frame_summary(p, next(rids), {} if top_n is None else {"top_n": top_n})
        echoed = 10 if top_n is None else min(top_n, 100)
        worst = answer.get("worst_frames")
        check(not is_error and answer.get("top_n") == echoed and isinstance(worst, list) and len(worst) == expected,
              f"top_n {top_n}: top_n {answer.get('top_n')} (expected {echoed}), "
              f"{len(worst) if isinstance(worst, list) else worst} worst frames (expected {expected})")
    worst = summary.get("worst_frames", [])
    times = [entry.get("gpu_time_ms") for entry in worst]
    check(times == sorted(times, reverse=True) and (not times or times[0] == gpu.get("max")),
          f"worst frames by gpu_time_ms, highest first, the first one = gpu_time_ms max ({times}, {gpu.get('max')})")
    bad = []
    for entry in worst:
        busy = list(entry.get("busy_ms", {}).values())
        if not (busy and entry.get("max_queue_busy_ms") == max(busy)
                and entry.get("gpu_time_ms", 0) <= sum(busy) + ROUNDING * len(busy)
                and first - SECONDS <= entry.get("start_s", -1) <= last + SECONDS):
            bad.append(entry.get("gpu_frame"))
    check(not bad, f"each worst frame: max_queue_busy_ms = its largest busy_ms, gpu_time_ms <= the sum of its busy_ms, "
          f"start_s between the first and last frame (not: {bad})")

    section("frame summary argument errors: -32602; budget_ms a finite JSON number above 0, top_n an integer of 0 or "
            "more, the times as for trace_gpu_queues; start_time -1 is omitted")
    for arguments, what in (({"budget_ms": 0}, "budget_ms 0"), ({"budget_ms": -1}, "budget_ms negative"),
                            ({"budget_ms": "5"}, "budget_ms a numeric string"), ({"budget_ms": True}, "budget_ms a boolean"),
                            ({"budget_ms": None}, "budget_ms null"), ({"top_n": -1}, "top_n negative"),
                            ({"top_n": 1.5}, "top_n not an integer"), ({"top_n": "10"}, "top_n a numeric string"),
                            ({"top_n": True}, "top_n a boolean"), ({"start_time": 5, "end_time": 5}, "start_time = end_time"),
                            ({"start_time": "abc"}, "start_time not a number"),
                            ({"start_time": 1e306}, "start_time out of range"), ({"frames": 1}, "an unknown argument")):
        msg, _, _ = frame_summary(p, next(rids), arguments)
        check(protocol_error_code(msg) == -32602, f"{what} {arguments}: -32602 ({str(msg)[:120]})")
    for arguments_text in ('{"budget_ms": inf}', '{"budget_ms": nan}'):
        msg = gpu_tool_text(p, next(rids), "trace_gpu_frame_summary", arguments_text)
        check(protocol_error_code(msg) == -32602, f"{arguments_text}, not finite: -32602 ({str(msg)[:120]})")
    _, omitted, is_error = frame_summary(p, next(rids), {"start_time": -1})
    check(not is_error and omitted == summary, "start_time -1: the same answer as no argument")

    section("frame summary argument names in any case: BUDGET_MS and Top_N give the answer of budget_ms and top_n")
    _, lower_keys, _ = frame_summary(p, next(rids), {"budget_ms": budget, "top_n": 2})
    _, upper_keys, is_error = frame_summary(p, next(rids), {"BUDGET_MS": budget, "Top_N": 2})
    check(not is_error and upper_keys == lower_keys and upper_keys.get("top_n") == 2,
          f"BUDGET_MS and Top_N: the same answer as budget_ms and top_n (isError {is_error})")

    section("overview, whole trace: the keys, the warnings key only with a warning; GPU data available, a "
            "configuration name, the capabilities; the first and last frame; the distributions")
    _, view, is_error = overview(p, next(rids), {})
    need(not is_error and view.get("gpu_data") == "available",
         f"trace_gpu_overview with no argument answers with GPU data ({str(view)[:120]})")
    _, view_1000, is_error = overview(p, next(rids), {"budget_ms": 1000})
    need(not is_error and view_1000.get("gpu_data") == "available",
         f"trace_gpu_overview budget_ms 1000 answers with GPU data ({str(view_1000)[:120]})")
    for what, answer in (("no argument", view), ("budget_ms 1000", view_1000)):
        expected = set(OVERVIEW_KEYS) | ({"warnings"} if "warnings" in answer else set())
        check(set(answer) == expected and answer.get("warnings", [""]) != [],
              f"{what}: exactly the keys, warnings only when not empty ({list(answer)})")
    check(view.get("configuration") in CONFIGURATIONS, f"configuration is a build configuration name "
          f"({view.get('configuration')})")
    capabilities = view.get("capabilities") or {}
    counts_ok = all(isinstance(capabilities.get(key), int) and not isinstance(capabilities.get(key), bool)
                    and capabilities[key] >= 0 for key in ("rdg_pass_name_scopes", "draw_scopes"))
    check(set(capabilities) == set(CAPABILITIES) and capabilities.get("gpu_work") is True
          and capabilities.get("breadcrumbs") is True and counts_ok,
          f"capabilities: exactly the keys, gpu_work and breadcrumbs true, the scope counts integers of 0 or more "
          f"({capabilities})")
    has_wait = any(queue.get("wait_ms", 0) > 0 for queue in whole["queues"])
    check(capabilities.get("gpu_wait") is has_wait,
          f"capabilities.gpu_wait {capabilities.get('gpu_wait')}: some trace_gpu_queues queue has wait_ms above 0 "
          f"({has_wait})")
    view_first, view_last = view.get("first_frame_s"), view.get("last_frame_s")
    check(isinstance(view_first, (int, float)) and isinstance(view_last, (int, float)) and view_first <= view_last,
          f"first_frame_s {view_first} <= last_frame_s {view_last}")
    for key in ("gpu_time_ms", "max_queue_busy_ms"):
        check(is_distribution(view.get(key), DISTRIBUTION), f"{key}: min, avg, p50, p95, p99, max, sorted ({view.get(key)})")

    section("overview queues: the names, avg_busy_ms_per_frame and busy_pct of trace_gpu_queues with no argument, "
            "exactly; no other key")
    view_queues = view.get("queues", [])
    check([queue.get("name") for queue in view_queues] == names,
          f"the queues of trace_gpu_queues, in the same order ({[queue.get('name') for queue in view_queues]})")
    for queue in view_queues:
        other = queue_values.get(queue.get("name"), {})
        check(set(queue) == {"name", "avg_busy_ms_per_frame", "busy_pct"}
              and queue.get("avg_busy_ms_per_frame") == other.get("avg_busy_ms_per_frame")
              and queue.get("busy_pct") == other.get("busy_pct"),
              f"{queue.get('name')}: {queue}, trace_gpu_queues avg_busy_ms_per_frame {other.get('avg_busy_ms_per_frame')}, "
              f"busy_pct {other.get('busy_pct')}")

    section("overview frame values: the frame count, first and last frame, metric, distributions and budget values of "
            "trace_gpu_frame_summary, exactly, with no budget_ms, 1000 and the median GPU time")
    _, view_median, is_error = overview(p, next(rids), {"budget_ms": budget})
    need(not is_error and view_median.get("gpu_data") == "available",
         f"trace_gpu_overview budget_ms {budget} answers ({str(view_median)[:120]})")
    for what, answer, other in (("no argument", view, summary), ("budget_ms 1000", view_1000, given),
                                (f"budget_ms {budget}", view_median, lower_keys)):
        differ = [key for key in FRAME_KEYS if answer.get(key) != other.get(key)]
        check(not differ, f"{what}: the frame values of trace_gpu_frame_summary (not: "
              f"{[(key, answer.get(key), other.get(key)) for key in differ]})")

    section("overview warnings: the warnings of trace_gpu_frame_summary, then the trace_open warnings; the "
            "default-budget warning first with no budget_ms; the draw-event warning when there are draw events")
    load_warnings = flagged.get("warnings", [])
    for what, answer, other in (("no argument", view, summary), ("budget_ms 1000", view_1000, given)):
        expected = other.get("warnings", []) + load_warnings
        check(answer.get("warnings", []) == expected and ("warnings" in answer) == bool(expected),
              f"{what}: the frame summary warnings, then the trace_open ones ({answer.get('warnings')}, expected "
              f"{expected})")
    warnings = view.get("warnings", [])
    check(warnings and "budget_ms not given" in warnings[0],
          f"no budget_ms: the first warning is the default-budget one ({warnings})")
    has_draws = capabilities.get("draw_scopes", 0) > 0
    check(any("Draw events" in warning for warning in warnings) == has_draws,
          f"draw_scopes {capabilities.get('draw_scopes')}: a draw-event warning exactly when it is above 0 ({warnings})")
    if not has_draws and not load_warnings:
        check("warnings" not in view_1000,
              f"budget_ms 1000, no draw event, no load warning: no warnings key ({view_1000.get('warnings')})")

    section("overview GPU counters: NumDraws then NumPrimitives for each queue, in the order of the queues; "
            "trace_counter_values finds each one by its full name")
    # The work count of the queue of each counter name.
    counter_work = {f"{prefix}_GPU{queue['gpu']}_{queue['type']}_{queue['index']}": queue.get("work_count", 0)
                    for queue in whole["queues"] for prefix in ("NumDraws", "NumPrimitives")}
    counters = view.get("gpu_counters")
    check(counters == list(counter_work), f"gpu_counters {counters} (expected {list(counter_work)})")
    for name in counters if isinstance(counters, list) else []:
        counter = p.tool_result(next(rids), "call_tool", {"toolset_name": "trace-cpu",
                                                          "tool_name": "trace_counter_values",
                                                          "arguments": {"counter_name": name}}, timeout=120)
        counter = counter if isinstance(counter, dict) else {}
        error = str(counter.get("error", ""))
        # The name is a substring to search for: the answer must be the counter of that exact name. A queue with no
        # work has counters with no samples: the answer is then an error that names the counter.
        found = counter.get("name") == name and isinstance(counter.get("total_samples"), int)
        empty = counter_work.get(name) == 0 and f'"{name}"' in error and "no samples" in error
        check(found or empty,
              f"trace_counter_values {name}: that counter, or for a queue with no work its no-samples error "
              f"({counter.get('name')}, {counter.get('total_samples')} samples, work_count {counter_work.get(name)}"
              f"{', ' + error[:100] if error else ''})")

    section("overview argument errors: -32602; budget_ms a finite JSON number above 0; no time range, no top_n; "
            "BUDGET_MS gives the answer of budget_ms")
    for arguments, what in (({"budget_ms": 0}, "budget_ms 0"), ({"budget_ms": -1}, "budget_ms negative"),
                            ({"budget_ms": "5"}, "budget_ms a numeric string"), ({"budget_ms": True}, "budget_ms a boolean"),
                            ({"budget_ms": None}, "budget_ms null"), ({"start_time": 1}, "start_time, not a parameter"),
                            ({"top_n": 5}, "top_n, not a parameter")):
        msg, _, _ = overview(p, next(rids), arguments)
        check(protocol_error_code(msg) == -32602, f"{what} {arguments}: -32602 ({str(msg)[:120]})")
    for arguments_text in ('{"budget_ms": inf}', '{"budget_ms": nan}'):
        msg = gpu_tool_text(p, next(rids), "trace_gpu_overview", arguments_text)
        check(protocol_error_code(msg) == -32602, f"{arguments_text}, not finite: -32602 ({str(msg)[:120]})")
    _, upper_keys, is_error = overview(p, next(rids), {"BUDGET_MS": budget})
    check(not is_error and upper_keys == view_median, f"BUDGET_MS: the same answer as budget_ms (isError {is_error})")
    p.close()

    section("without include_gpu: no GPU keys in the trace_open answer, trace_sessions shows include_gpu false, no GPU "
            "counters, and the trace-gpu tools are an error that asks for include_gpu=true; the arguments are still "
            "checked first")
    state = fresh_state("gpu_tools_opt_in")
    rids = itertools.count(1)
    p = Proxy(env_for(state, "gpu-tools-opt-in"), mode_args=())
    plain = open_trace(p, next(rids), GPU_TRACE, False)
    gpu_keys = [key for key in ("include_gpu", "has_gpu_data", "warnings") if key in plain]
    check(not gpu_keys, f"no include_gpu, has_gpu_data or warnings key (found: {gpu_keys})")
    listed_flag = listed_include_gpu(p, next(rids), plain.get("session_id"))
    check(listed_flag is False, f"trace_sessions: include_gpu false for {plain.get('session_id')} ({listed_flag})")
    _, not_analyzed, is_error = gpu_queues(p, next(rids), {})
    check(is_error and "include_gpu=true" in not_analyzed.get("error", ""),
          f"trace_gpu_queues: an error that asks for include_gpu=true ({str(not_analyzed)[:120]}, isError {is_error})")
    _, not_analyzed, is_error = frame_summary(p, next(rids), {})
    check(is_error and "include_gpu=true" in not_analyzed.get("error", ""),
          f"trace_gpu_frame_summary: an error that asks for include_gpu=true ({str(not_analyzed)[:120]}, "
          f"isError {is_error})")
    # The overview answers for missing GPU data, but not for a trace opened without GPU analysis.
    _, not_analyzed, is_error = overview(p, next(rids), {})
    check(is_error and "include_gpu=true" in not_analyzed.get("error", ""),
          f"trace_gpu_overview: an error that asks for include_gpu=true ({str(not_analyzed)[:120]}, "
          f"isError {is_error})")
    # counter_name is a substring, in any case: a GPU counter would be found by its name start, with its samples or
    # with an error that names it. With no match the answer is "Counter not found"; when no counter of the trace has
    # samples, an error that says the trace has no counter data.
    for prefix in ("NumDraws_", "NumPrimitives_"):
        counter = p.tool_result(next(rids), "call_tool", {"toolset_name": "trace-cpu",
                                                          "tool_name": "trace_counter_values",
                                                          "arguments": {"counter_name": prefix}}, timeout=120)
        counter = counter if isinstance(counter, dict) else {}
        error = str(counter.get("error", ""))
        check("name" not in counter and ("Counter not found" in error or "no counter data" in error),
              f"trace_counter_values {prefix}: no counter ({str(counter)[:120]})")
    msg, _, _ = gpu_queues(p, next(rids), {"start_time": "abc"})
    check(protocol_error_code(msg) == -32602,
          f"start_time not a number: -32602 before the include_gpu check ({str(msg)[:120]})")
    p.close()

if not have_trace(SMALL_TRACE):
    info("skipped: the trace without GPU data; set UIMCP_TEST_TRACE to a trace with no GPU events")
else:
    section("no GPU data: a trace without GPU events, opened with include_gpu, has has_gpu_data false, "
            "trace_gpu_queues is the no-GPU-data error, and the overview is not an error, with only gpu_data none and "
            "that text as its warning; opened without the flag, the include_gpu=true error comes first")
    state = fresh_state("gpu_tools_no_data")
    rids = itertools.count(1)
    p = Proxy(env_for(state, "gpu-tools-no-data"), mode_args=())
    no_gpu = open_trace(p, next(rids), SMALL_TRACE, True)
    if no_gpu.get("has_gpu_data") is True:
        info("skipped: the no-GPU-data checks, UIMCP_TEST_TRACE has GPU events; this section needs a trace without them")
    else:
        check(no_gpu.get("include_gpu") is True and no_gpu.get("has_gpu_data") is False and "warnings" not in no_gpu,
              f"include_gpu true, has_gpu_data false, no warnings key (include_gpu {no_gpu.get('include_gpu')}, "
              f"has_gpu_data {no_gpu.get('has_gpu_data')}, warnings {no_gpu.get('warnings')})")
        _, no_data, is_error = gpu_queues(p, next(rids), {})
        error = no_data.get("error", "")
        # One key phrase of the recapture advice, one of the old-format hint.
        check(is_error and "no GPU data" in error and "old GPU profiler format" in error,
              f"trace_gpu_queues: the no-GPU-data error, with the old-format hint ({str(no_data)[:160]}, "
              f"isError {is_error})")
        _, no_data, is_error = frame_summary(p, next(rids), {})
        check(is_error and "no GPU data" in no_data.get("error", ""),
              f"trace_gpu_frame_summary: the no-GPU-data error ({str(no_data)[:120]}, isError {is_error})")
        _, no_data, is_error = overview(p, next(rids), {})
        warnings = no_data.get("warnings")
        check(not is_error and set(no_data) == {"gpu_data", "warnings"} and no_data.get("gpu_data") == "none"
              and isinstance(warnings, list) and len(warnings) == 1 and "no GPU data" in warnings[0],
              f"trace_gpu_overview: not an error, only gpu_data none and the no-GPU-data warning ({str(no_data)[:160]}, "
              f"isError {is_error})")
        open_trace(p, next(rids), SMALL_TRACE, False)
        _, not_analyzed, is_error = gpu_queues(p, next(rids), {})
        check(is_error and "include_gpu=true" in not_analyzed.get("error", ""),
              f"opened without include_gpu: the include_gpu=true error, not the no-GPU-data one "
              f"({str(not_analyzed)[:120]}, isError {is_error})")
    p.close()

report()
