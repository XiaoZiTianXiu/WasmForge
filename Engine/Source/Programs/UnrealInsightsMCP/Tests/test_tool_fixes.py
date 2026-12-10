"""Fixes to the existing tools found by the full-tool sweep: trace_open counts frames per type, as
the frame tools do; trace_frame_details and trace_compare_frames reject negative, inverted and out-of-range frames
instead of clamping them, take integers only, and echo the frames they used; frame_type must be game or render in the
four frame tools; trace_regions caps and sorts its list and
summarizes per name, and takes finite window times only;
hitch_threshold_ms must be a finite number above 0; avg_fps has two decimals, like trace_overview; the log tools take veryverbose,
label a message without a category alike and report microsecond times; the six net tools give one no-net-data message;
the new argument checks run before the session guard, so a malformed call is a -32602 error with no trace loaded
(trace_asset_load_requests has its own script, test_asset_load_requests.py). Needs UIMCP_TEST_TRACE: a trace with CPU,
region and log events and no net data. Any platform."""
import bisect
import json

from common import (EXE, SMALL_TRACE, Proxy, check, env_for, fresh_state, have_trace, info, json_lines, need, report,
                    require_exe, run_exe, section, skip)

require_exe()
if not have_trace(SMALL_TRACE):
    skip("set UIMCP_TEST_TRACE to a small trace file")


def call(proxy, rid, toolset, name, args, timeout=120):
    """A toolset tool through call_tool (the tool-search default): its JSON result, {"error": ...} for a tool error, or
    the raw response for a protocol error."""
    return proxy.tool_result(rid, "call_tool", {"toolset_name": toolset, "tool_name": name, "arguments": args}, timeout=timeout)


def call_text(proxy, rid, toolset, name, args_text, timeout=120):
    """call, with the arguments given as JSON text, for the tokens json.dumps does not write (inf, nan, 1e9999): the raw
    response."""
    text = json.dumps({"jsonrpc": "2.0", "id": rid, "method": "tools/call",
                       "params": {"name": "call_tool", "arguments": {"toolset_name": toolset, "tool_name": name, "arguments": "ARGS"}}})
    proxy.proc.stdin.write((text.replace('"ARGS"', args_text) + "\n").encode())
    proxy.proc.stdin.flush()
    response = proxy.wait_for(rid, timeout)
    return response[1] if response else None


def error_of(result):
    """The error text of a result: a tool error's text, a protocol error's message, "" if there is no error."""
    err = result.get("error", "") if isinstance(result, dict) else str(result)
    return err.get("message", json.dumps(err)) if isinstance(err, dict) else str(err)


def protocol_error(result):
    """The code of a protocol error response (-32602 for invalid params), or None."""
    err = result.get("error") if isinstance(result, dict) else None
    return err.get("code") if isinstance(err, dict) else None


section("malformed arguments are -32602 errors before any trace is loaded; a well-formed call then reports no trace")
state = fresh_state("tool_fixes")
p = Proxy(env_for(state, "tool-fixes"), mode_args=())
no_trace_codes = [protocol_error(r) for r in (
    call(p, 100, "trace-cpu", "trace_compare_frames", {"range_a_start": 4, "range_a_end": 0, "range_b_start": 0, "range_b_end": 4}),
    call(p, 101, "trace-cpu", "trace_compare_frames", {"range_a_start": 0, "range_a_end": 4}),
    call(p, 102, "trace-cpu", "trace_frame_details", {"frame_index": -1}),
    call(p, 103, "trace-cpu", "trace_regions", {"top_n": "ten"}),
    call(p, 104, "trace-cpu", "trace_hitch_analysis", {"hitch_threshold_ms": 0}),
    call(p, 105, "trace-logs", "trace_log_messages", {"min_verbosity": "loud"}),
    call(p, 107, "trace-cpu", "trace_frame_summary", {"frame_type": "foo"}))]
check(no_trace_codes == [-32602] * 7,
      f"an inverted or missing range, a negative frame, a top_n that is not a number, a hitch threshold of 0, an unknown verbosity and an unknown frame_type are -32602 errors with no trace loaded ({no_trace_codes})")
check("No trace loaded" in json.dumps(call(p, 108, "trace-cpu", "trace_compare_frames", {"range_a_start": 0, "range_a_end": 4, "range_b_start": 0, "range_b_end": 4})),
      "a well-formed trace_compare_frames then reports that no trace is loaded")

section("trace_open counts frames per type, as the frame tools do")
opened = p.tool_result(1, "trace_open", {"file_path": SMALL_TRACE, "include_net": True}, timeout=300)
need(isinstance(opened, dict) and opened.get("status") == "ok", f"the trace opened, with net analysis ({str(opened)[:120]})")
overview = call(p, 2, "trace-cpu", "trace_overview", {})
summary = call(p, 3, "trace-cpu", "trace_frame_summary", {})
render_summary = call(p, 4, "trace-cpu", "trace_frame_summary", {"frame_type": "render"})
frames = summary.get("frame_count")
check("frame_count" not in opened and opened.get("game_frame_count") == frames and opened.get("render_frame_count") == render_summary.get("frame_count"),
      f"trace_open reports game_frame_count and render_frame_count, equal to trace_frame_summary's counts per type, not one sum of frame starts "
      f"({opened.get('game_frame_count')}, {opened.get('render_frame_count')}; {frames} game and {render_summary.get('frame_count')} render frames)")
check(overview.get("frame_count") == frames, f"trace_overview counts the same game frames ({overview.get('frame_count')})")
need(isinstance(frames, int) and frames > 10, "the trace has more than 10 game frames")
last = frames - 1

section("frame indices are validated, never clamped, and the response echoes the frames it used")
details = call(p, 10, "trace-cpu", "trace_frame_details", {"frame_index": last})
check(details.get("start_frame") == last and details.get("end_frame") == last, f"the last frame, {last}, is accepted and echoed")
past = error_of(call(p, 11, "trace-cpu", "trace_frame_details", {"frame_index": frames}))
check(f"Frame {frames} is out of range" in past and f"{frames} game frames, 0 to {last}" in past, f"frame {frames} is an error that names the valid range ({past[:120]})")
check(protocol_error(call(p, 12, "trace-cpu", "trace_frame_details", {"frame_index": -1})) == -32602, "a negative frame_index is a -32602 error")
check(protocol_error(call(p, 13, "trace-cpu", "trace_frame_details", {"start_frame": 5, "end_frame": 2})) == -32602, "an inverted range is a -32602 error")
# The engine's accessors would round -0.4 to 0, read "7" as 7 and treat 1e10 or null as not given: all are -32602 errors.
codes = [protocol_error(call(p, 130 + i, "trace-cpu", "trace_frame_details", {"frame_index": value})) for i, value in enumerate([-0.4, 2.5, "7", 1e10, None])]
check(codes == [-32602] * 5, f"a frame_index that is a fraction, a string, past int32 or null is a -32602 error ({codes})")
one = call(p, 14, "trace-cpu", "trace_frame_details", {"start_frame": 3})
check(one.get("start_frame") == 3 and one.get("end_frame") == 3, "start_frame alone selects that one frame")
rng = call(p, 15, "trace-cpu", "trace_frame_details", {"start_frame": 2, "end_frame": 4})
check(rng.get("start_frame") == 2 and rng.get("end_frame") == 4 and rng.get("window_duration_ms", 0) > 0, "a range is echoed as given")
check("out of range" in error_of(call(p, 16, "trace-cpu", "trace_frame_details", {"start_frame": 2, "end_frame": frames + 5})), "a range past the last frame is an error")
compared = call(p, 20, "trace-cpu", "trace_compare_frames", {"range_a_start": 0, "range_a_end": 4, "range_b_start": last - 4, "range_b_end": last})
check(compared.get("range_b", {}).get("end") == last and compared.get("range_b", {}).get("frame_count") == 5,
      "trace_compare_frames accepts a range that ends at the last frame and counts its 5 frames")
past_b = error_of(call(p, 21, "trace-cpu", "trace_compare_frames", {"range_a_start": 0, "range_a_end": 4, "range_b_start": 0, "range_b_end": frames}))
check(past_b.startswith("Range B: Frame") and "out of range" in past_b, f"range B past the last frame is an error that names it ({past_b[:100]})")
check(protocol_error(call(p, 22, "trace-cpu", "trace_compare_frames", {"range_a_start": 4, "range_a_end": 0, "range_b_start": 0, "range_b_end": 4})) == -32602,
      "an inverted range A is a -32602 error")
check(protocol_error(call(p, 23, "trace-cpu", "trace_compare_frames", {"range_a_start": 0, "range_a_end": 4, "range_b_start": -1, "range_b_end": 4})) == -32602,
      "a negative range B start is a -32602 error")
check(protocol_error(call(p, 24, "trace-cpu", "trace_compare_frames", {"range_a_start": "0", "range_a_end": 4, "range_b_start": 0, "range_b_end": 4})) == -32602,
      "a range bound that is a string is a -32602 error, not read as a number")

# frame_type selects the frames; before, any other value silently meant game while the result and the range message echoed it.
render_frames = render_summary.get("frame_count")
if isinstance(render_frames, int) and render_frames > 0:
    past_render = error_of(call(p, 25, "trace-cpu", "trace_frame_details", {"frame_index": render_frames, "frame_type": "render"}))
    check(f"this trace has {render_frames} render frames" in past_render, f"with frame_type render the out-of-range message counts the render frames ({past_render[:100]})")
else:
    info("skipped: the render frames in the out-of-range message; the trace has none")
foo_codes = [protocol_error(call(p, 26, "trace-cpu", "trace_frame_details", {"frame_index": 0, "frame_type": "foo"})),
             protocol_error(call(p, 27, "trace-cpu", "trace_frame_summary", {"frame_type": "foo"})),
             protocol_error(call(p, 28, "trace-cpu", "trace_hitch_analysis", {"frame_type": "foo"})),
             protocol_error(call(p, 29, "trace-cpu", "trace_compare_frames", {"range_a_start": 0, "range_a_end": 4, "range_b_start": 0, "range_b_end": 4, "frame_type": "foo"}))]
check(foo_codes == [-32602] * 4, f"frame_type foo is a -32602 error in the four frame tools, not silently game ({foo_codes})")
upper = call(p, 140, "trace-cpu", "trace_frame_summary", {"frame_type": "Render"})
check(upper.get("frame_type") == "render" and upper.get("frame_count") == render_frames,
      f"frame_type Render selects the render frames and is echoed as render ({upper.get('frame_type')}, {upper.get('frame_count')} frames)")

section("hitch_threshold_ms must be a finite number above 0; avg_fps has two decimals, like trace_overview")
# The engine's reader makes infinity of inf and of 1e9999, past the double range; no frame would then be a hitch.
for rid, tool in enumerate(["trace_overview", "trace_frame_summary", "trace_hitch_analysis"], 40):
    codes = [protocol_error(call_text(p, rid * 10 + i, "trace-cpu", tool, f'{{"hitch_threshold_ms": {token}}}'))
             for i, token in enumerate(["0", "-5", '"fast"', "inf", "1e9999"])]
    check(codes == [-32602] * 5, f"{tool}: hitch_threshold_ms 0, -5, a string, inf and 1e9999 (infinity to the engine's reader) are -32602 errors ({codes})")
hitches = call(p, 50, "trace-cpu", "trace_hitch_analysis", {"hitch_threshold_ms": 1000000})
check(hitches.get("hitch_count") == 0 and hitches.get("hitch_threshold_ms") == 1000000, "a huge threshold is accepted and finds no hitch")
fps = summary.get("avg_fps")
check(fps == overview.get("fps", {}).get("avg") and fps == round(fps, 2), f"avg_fps equals trace_overview's fps.avg, with two decimals ({fps})")

section("the log tools take veryverbose, label a message without a category alike, and report microsecond times")
log_summary = call(p, 60, "trace-logs", "trace_log_summary", {"min_verbosity": "veryverbose"})
check(log_summary.get("min_verbosity") == "VeryVerbose" and log_summary.get("filtered_count") == log_summary.get("total_messages"),
      f"trace_log_summary accepts veryverbose and then counts every message ({log_summary.get('filtered_count')} of {log_summary.get('total_messages')})")
messages = call(p, 61, "trace-logs", "trace_log_messages", {"min_verbosity": "veryverbose", "max_messages": 1000})
listed = messages.get("messages", [])
check(messages.get("min_verbosity") == "VeryVerbose" and messages.get("total_matched") == log_summary.get("total_messages") and listed,
      f"trace_log_messages accepts veryverbose and matches the same {messages.get('total_matched')} messages")
check(all(m.get("category") for m in listed), "no listed message has an empty category: one without a category is labeled <uncategorized>")
# The CLI's log records carry each message's time in microseconds. The listed times must be the same, which holds on any
# trace, also one whose messages fall on whole milliseconds. The CLI leaves out the messages without text.
cli = run_exe([EXE, SMALL_TRACE, "-logger=Log"], timeout=300)
cli_times = sorted(r["time_s"] for r in json_lines(cli.stdout)[0] if r.get("type") == "log_msg" and isinstance(r.get("time_s"), (int, float)))


def in_cli(time_s):
    """Whether a CLI log record has this time, to the microsecond (either side may round a half microsecond the other way)."""
    i = bisect.bisect_left(cli_times, time_s)
    return any(abs(cli_times[j] - time_s) <= 1.5e-6 for j in (i - 1, i) if 0 <= j < len(cli_times))


with_text = [m for m in listed if m.get("message")]
same_times = sum(in_cli(m["time"]) for m in with_text)
check(cli.returncode == 0 and bool(with_text) and same_times == len(with_text),
      f"message times are the microsecond times of the CLI's log records, not rounded to milliseconds ({same_times} of the "
      f"{len(with_text)} listed messages with text match; CLI exit {cli.returncode})")
top = (log_summary.get("top_categories") or [{}])[0]
label = top.get("category", "")
filtered = call(p, 62, "trace-logs", "trace_log_messages", {"min_verbosity": "veryverbose", "category": label, "max_messages": log_summary.get("total_messages", 0)})
in_label = filtered.get("messages", [])
# The filter is a substring match that ignores case: it selects the label's messages and those of any category whose name
# contains it, and no other.
check(top.get("count", 0) > 0 and filtered.get("total_matched") == len(in_label)
      and all(label.lower() in m.get("category", "").lower() for m in in_label)
      and sum(m.get("category", "").lower() == label.lower() for m in in_label) == top["count"],
      f"the summary's top category label, '{label}', filters trace_log_messages: its {top.get('count')} messages, and only those of categories that contain it ({len(in_label)} listed)")
check(protocol_error(call(p, 63, "trace-logs", "trace_log_messages", {"min_verbosity": "loud"})) == -32602, "an unknown min_verbosity is a -32602 error, not Log")
check(protocol_error(call(p, 64, "trace-logs", "trace_log_summary", {"min_verbosity": "loud"})) == -32602, "also for trace_log_summary")
codes = [protocol_error(call(p, 65 + i, "trace-logs", tool, {"min_verbosity": value})) for i, (tool, value) in enumerate([("trace_log_messages", None), ("trace_log_summary", ["warning"])])]
check(codes == [-32602] * 2, f"a min_verbosity that is null or an array is a -32602 error too, not the default ({codes})")

section("the six net tools give one no-net-data message")
need(not opened.get("has_net_data"), "the trace carries no net data, as this section needs")
net_tools = ["trace_net_stats", "trace_net_hitches", "trace_net_object_costs", "trace_net_huge_objects", "trace_net_huge_object_breakdown", "trace_net_event_timeline"]
errors = {tool: error_of(call(p, 70 + i, "trace-net", tool, {})) for i, tool in enumerate(net_tools)}
distinct = set(errors.values())
check(len(distinct) == 1 and "contains no net data" in next(iter(distinct)) and "-NetTrace=<level>" in next(iter(distinct)),
      f"all six answer with the same message, which names -NetTrace ({len(distinct)} distinct: {[e[:60] for e in distinct]})")
section("trace_regions caps and sorts its list, and summarizes per name")
everything = call(p, 30, "trace-cpu", "trace_regions", {"top_n": 0})
total = everything.get("matched")
need(isinstance(total, int) and total > 0 and everything.get("returned") == total, f"top_n 0 lists every region ({total} matched)")
capped = call(p, 31, "trace-cpu", "trace_regions", {})
check(capped.get("returned") == min(total, 100) and capped.get("matched") == total and capped.get("sort_by") == "begin_time",
      f"by default at most 100 of the {total} regions are listed, by begin time ({capped.get('returned')} returned)")
begins = [r["begin_s"] for r in capped.get("regions", [])]
check(begins == sorted(begins), "the default order is by begin time")
by_duration = call(p, 32, "trace-cpu", "trace_regions", {"sort_by": "duration", "top_n": 5})
durations = [r["duration_s"] for r in by_duration.get("regions", [])]
# The closed regions longest first, then the unterminated ones (duration -1), should fewer than 5 regions be closed.
longest = sorted((r["duration_s"] for r in everything["regions"] if r["duration_s"] >= 0), reverse=True)[:5]
check(len(durations) == min(5, total) and durations[:len(longest)] == longest and all(d == -1.0 for d in durations[len(longest):]),
      f"sort_by duration lists the longest regions first ({[round(d, 3) for d in durations]})")
check(bool(durations) and durations[0] == max(r["duration_s"] for r in everything["regions"]), "and the first is the longest region of the trace")
grouped = call(p, 33, "trace-cpu", "trace_regions", {"group_by_name": True, "top_n": 0})
groups = grouped.get("groups", [])
names = {r["name"] for r in everything["regions"]}
check(grouped.get("returned") == len(groups) == len(names) and sum(g["count"] for g in groups) == total,
      f"group_by_name gives one row per name ({len(groups)} names) whose counts add up to the {total} regions")
# Any name tied for the largest total may come first.
largest_total = max((g["total_s"] for g in groups), default=None)
longest_names = {g["name"] for g in groups if g["total_s"] == largest_total}
top_group = call(p, 34, "trace-cpu", "trace_regions", {"group_by_name": True, "sort_by": "duration", "top_n": 1}).get("groups") or [{}]
check(top_group[0].get("name") in longest_names and {"count", "unterminated", "total_s", "max_s", "first_begin_s"} <= set(top_group[0]),
      f"sorted by duration, the first group is a name with the largest total ({sorted(longest_names)}), with count, unterminated, total_s, max_s and first_begin_s")
check(protocol_error(call(p, 35, "trace-cpu", "trace_regions", {"sort_by": "name"})) == -32602, "an unknown sort_by is a -32602 error")
check(protocol_error(call(p, 36, "trace-cpu", "trace_regions", {"top_n": "ten"})) == -32602, "a top_n that is not a number is a -32602 error")
check(protocol_error(call(p, 37, "trace-cpu", "trace_regions", {"limit": 5})) == -32602, "an unknown argument is still a -32602 error")
codes = [protocol_error(call_text(p, 390 + i, "trace-cpu", "trace_regions", args))
         for i, args in enumerate(['{"start_time": inf}', '{"start_time": 1e9999}', '{"start_time": nan}', '{"end_time": inf}', '{"end_time": nan}'])]
check(codes == [-32602] * 5, f"a window time of inf, 1e9999 or nan is a -32602 error, not a window that selects nothing or does not apply ({codes})")
upper_key = call(p, 38, "trace-cpu", "trace_regions", {"TOP_N": 2, "Sort_By": "duration"})
check(upper_key.get("returned") == min(2, total) and upper_key.get("sort_by") == "duration",
      f"argument names are matched in any case: TOP_N 2 and Sort_By duration are read ({upper_key.get('returned')} returned, sort_by {upper_key.get('sort_by')})")
p.close()

report()
