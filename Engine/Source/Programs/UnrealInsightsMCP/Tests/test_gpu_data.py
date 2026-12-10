"""GPU data of trace_open with include_gpu: the GPU queues as trace_gpu_queues gives them (work or wait); the GPU
counters in trace_counter_values; the warnings of the trace_open answer (problems in the GPU data found at load);
include_gpu and has_gpu_data true in the trace_open answer. Expected values come from the same run, not from one trace.
Needs UIMCP_TEST_GPU_TRACE, a trace with GPU events (-trace=gpu,frame,cpu) from a real RHI: a -nullrhi run has a GPU
queue but no GPU work, and fails the queues section. Any platform."""
import itertools
import os

from common import (GPU_TRACE, Proxy, check, env_for, fresh_state, have_trace, info, need, report,
                    require_exe, section, skip, tool_json)

require_exe()

if not have_trace(GPU_TRACE):
    skip("needs UIMCP_TEST_GPU_TRACE (a trace with GPU events)")


def gpu_queues(proxy, rid):
    """trace_gpu_queues with no argument, through call_tool: (its JSON result or {"error": ...}, isError)."""
    msg = proxy.tool(rid, "call_tool", {"toolset_name": "trace-gpu", "tool_name": "trace_gpu_queues", "arguments": {}},
                     timeout=120)
    return tool_json(msg), bool(msg and msg.get("result", {}).get("isError"))


def open_trace(proxy, rid, path):
    """trace_open path with GPU analysis: its answer, or {} if it is not a status ok."""
    opened = proxy.tool_result(rid, "trace_open", {"file_path": path, "include_gpu": True}, timeout=300)
    ok = check(isinstance(opened, dict) and opened.get("status") == "ok",
               f"trace_open {os.path.basename(path)} ({str(opened)[:100]})")
    return opened if ok else {}


def draws_counter(queue):
    """The NumDraws counter of a queue: NumDraws_GPU0_Graphics_0 for GPU0-Graphics0. The analyzer writes its
    NumPrimitives counter in the same place, with the same samples."""
    return f"NumDraws_GPU{queue['gpu']}_{queue['type']}_{queue['index']}"


def gpu_counters(proxy, rids, queues):
    """{counter name: its sample count} for the NumDraws counters of queues, through trace_counter_values (in
    trace-cpu); for any other answer (an error, no response, another counter), the reply as a string, which no check
    accepts."""
    counts = {}
    for name in (draws_counter(queue) for queue in queues):
        arguments = {"toolset_name": "trace-cpu", "tool_name": "trace_counter_values", "arguments": {"counter_name": name}}
        result = proxy.tool_result(next(rids), "call_tool", arguments, timeout=120)
        # The name is a substring to search for: only the counter of that exact name counts.
        if isinstance(result, dict) and result.get("name") == name and isinstance(result.get("total_samples"), int):
            counts[name] = result["total_samples"]
        elif isinstance(result, dict) and "error" in result:
            counts[name] = f"error: {result['error']}"
        else:
            counts[name] = f"unexpected reply: {str(result)[:200]}"
    return counts


# The queue names and values are checked in test_gpu_tools.py.
section("queues: trace_gpu_queues lists the queues of the trace, with some work or wait")
state = fresh_state("gpu_data_single")
rids = itertools.count(1)
p = Proxy(env_for(state, "gpu-data-single"), mode_args=())
answer = open_trace(p, next(rids), GPU_TRACE)
gpu_answer, is_error = gpu_queues(p, next(rids))
need(not is_error and gpu_answer.get("queues"),
     f"trace_gpu_queues with no argument lists at least one queue ({str(gpu_answer)[:120]})")
queues = gpu_answer["queues"]
for queue in queues:
    info(str(queue))
# Catches GPU data that loads empty: test_gpu_tools.py passes on all-zero queues. A -nullrhi run has no GPU work
# either: the null RHI declares one graphics queue and sends only frame boundaries.
has_activity = any(queue.get("work_count", 0) > 0 or queue.get("wait_ms", 0) > 0 for queue in queues)
hint = ""
if not has_activity:
    session_info = tool_json(p.tool(next(rids), "call_tool", {"toolset_name": "trace-cpu", "tool_name": "trace_session_info",
                                                              "arguments": {}}, timeout=60))
    # FParse::Param takes a switch with - or /.
    if {"-nullrhi", "/nullrhi"} & set(str(session_info.get("command_line", "")).lower().split()):
        hint = ("; the trace is from a -nullrhi run, which has no GPU work: set UIMCP_TEST_GPU_TRACE to a capture "
                "with a real RHI")
check(has_activity, f"the queues have work or wait (work_count {[q.get('work_count') for q in queues]}, wait_ms "
                    f"{[q.get('wait_ms') for q in queues]}){hint}")

section("counters: the analyzer's per-queue counters reach trace_counter_values")
working = [queue for queue in queues if queue["work_count"] > 0]
counts = gpu_counters(p, rids, working)
if not working:
    info("skipped: the counter checks, no queue has work")
for queue in working:
    # The analyzer writes one sample per frame with GPU events on the queue, at its next frame boundary. No tool
    # gives that frame count yet, so the test checks only that the counter has samples, not how many.
    samples = counts[draws_counter(queue)]
    found = f"{samples} samples" if isinstance(samples, int) else samples
    check(isinstance(samples, int) and samples > 0,
          f"{draws_counter(queue)}: {found}, for a queue with {queue['work_count']} work intervals")

section("warnings: the trace_open answer of a trace with good GPU data has no warnings key")
for warning in answer.get("warnings", []):
    info(warning)
check("warnings" not in answer, f"no warnings key ({len(answer.get('warnings', []))} warnings)")

section("has_gpu_data: include_gpu and has_gpu_data true in the trace_open answer of a trace with GPU events")
check(answer.get("include_gpu") is True, f"include_gpu true ({answer.get('include_gpu')})")
check(answer.get("has_gpu_data") is True, f"has_gpu_data true ({answer.get('has_gpu_data')})")
p.close()

report()
