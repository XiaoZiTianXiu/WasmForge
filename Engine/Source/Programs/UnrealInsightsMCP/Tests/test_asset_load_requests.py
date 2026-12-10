"""trace_asset_load_requests on a trace with asset-loading events: the result is strict JSON; a request that never
finished has duration_ms -1 and unterminated true, never inf, and comes last under the duration sort; a finished request
ends within the trace; the window selects the requests in flight within it; packages[] is present only with
max_packages_per_request. Needs UIMCP_TEST_LOADTIME_TRACE: a trace captured with the loadtime channel, ideally one in
which some requests never finished (a tail capture, or a trace that ended while loading); on a trace without them, the
check of their order is reported as skipped. Any platform."""
import json
import math

from common import LOADTIME_TRACE, Proxy, check, env_for, fresh_state, have_trace, info, need, report, require_exe, section, skip

require_exe()
if not have_trace(LOADTIME_TRACE):
    skip("set UIMCP_TEST_LOADTIME_TRACE to a trace captured with the loadtime channel")


def call(proxy, rid, args, timeout=120):
    """trace_asset_load_requests through call_tool: its JSON result, or {"error": ...}."""
    return proxy.tool_result(rid, "call_tool", {"toolset_name": "trace-assets", "tool_name": "trace_asset_load_requests", "arguments": args}, timeout=timeout)


def raw_text(proxy, rid, args):
    """The result text as the server sent it, before any JSON parsing."""
    msg = proxy.tool(rid, "call_tool", {"toolset_name": "trace-assets", "tool_name": "trace_asset_load_requests", "arguments": args}, timeout=120)
    content = (msg or {}).get("result", {}).get("content") or [{}]
    return content[0].get("text", "")


def reject(constant):
    raise ValueError(constant)


def finite_float(token):
    """A number token as a float; ValueError for one that overflows to inf (1e9999), which is no more JSON than inf."""
    value = float(token)
    if not math.isfinite(value):
        raise ValueError(token)
    return value


def finite_duration(request):
    """duration_ms is a finite number of 0 or more: not -1, not null (the server's stand-in for inf or NaN)."""
    duration = request.get("duration_ms")
    return isinstance(duration, (int, float)) and not isinstance(duration, bool) and math.isfinite(duration) and duration >= 0


section("trace_asset_load_requests: strict JSON, unterminated requests marked and sorted last, packages only when asked")
state = fresh_state("asset_load_requests")
p = Proxy(env_for(state, "asset-load"), mode_args=())
# A trace with the loadtime channel is often a big one: its load may take minutes.
opened = p.tool_result(1, "trace_open", {"file_path": LOADTIME_TRACE, "include_asset_loading": True}, timeout=1800)
need(isinstance(opened, dict) and opened.get("status") == "ok", f"the trace opened with asset-loading analysis ({str(opened)[:120]})")
need(opened.get("has_asset_loading_data"), "the trace carries asset-loading data")
text = raw_text(p, 2, {"sort_by": "duration", "top_n": 0})
try:
    parsed = json.loads(text, parse_constant=reject, parse_float=finite_float)
except ValueError:
    parsed = None
check(isinstance(parsed, dict) and "requests" in parsed, f"the result is strict JSON, without inf or NaN ({text[:80]})")
requests = parsed.get("requests", []) if isinstance(parsed, dict) else []
need(bool(requests), f"the trace has asset-load requests ({len(requests)})")
check(all("packages" not in r for r in requests), f"packages is absent when max_packages_per_request is 0 ({len(requests)} requests)")
check(all((r.get("unterminated") is True and r.get("duration_ms") == -1) or (r.get("unterminated") is False and finite_duration(r)) for r in requests),
      "every request has a finite duration_ms and unterminated false, or duration_ms -1 and unterminated true")
finished = [r for r in requests if not r.get("unterminated") and finite_duration(r)]
# The analyzer marks a request that never finished with an end time of infinity, or of the largest double once another
# request began in its group; the second would pass as a finished request with a duration far past the trace's end.
# duration_seconds is never less than the analysis duration that the server tests a request's end against, but it is
# rounded to 0.01 s, and start_time to 1 ms: the 0.01 s slack covers both.
trace_end = opened.get("duration_seconds") or 0.0
late = [r for r in finished if r["start_time"] + r["duration_ms"] / 1000.0 > trace_end + 0.01]
check(not late, f"every finished request ends within the trace ({trace_end} s; {len(late)} past the end)")
flags = [bool(r.get("unterminated")) for r in requests]
if any(flags):
    check(flags == sorted(flags), f"under the duration sort the unterminated requests come last ({sum(flags)} of {len(flags)})")
else:
    info(f"skipped: the order of the requests that never finished; all {len(flags)} finished, so set UIMCP_TEST_LOADTIME_TRACE "
         "to a trace that ended while loading")
check([r["duration_ms"] for r in finished] == sorted((r["duration_ms"] for r in finished), reverse=True), "and the finished ones are in descending order of duration")
# start_time is rounded to 1 ms, so the midpoint lies inside the request only if it lasts over 1 ms.
if finished and finished[0]["duration_ms"] > 2:
    longest = finished[0]
    midpoint = longest["start_time"] + longest["duration_ms"] / 2000.0
    in_flight = call(p, 3, {"start_time": midpoint, "end_time": midpoint, "top_n": 0})
    check(any(r.get("id") == longest["id"] for r in in_flight.get("requests", [])),
          f"a window inside the longest request ({longest['duration_ms']} ms at {longest['start_time']} s) selects it: requests in flight within the window are returned")
else:
    info("skipped: a window inside the longest finished request; none lasts over 2 ms, the margin for the rounded start times")
with_packages = call(p, 4, {"max_packages_per_request": 2, "top_n": 5}).get("requests") or []
check(bool(with_packages) and all("packages" in r and len(r["packages"]) <= 2 for r in with_packages), "with max_packages_per_request 2, each request lists up to 2 packages")
p.close()

report()
