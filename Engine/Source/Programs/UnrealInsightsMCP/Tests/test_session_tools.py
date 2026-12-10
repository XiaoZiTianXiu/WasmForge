"""The trace-session toolset: server_info reports the version, build and process, -version prints
the same on the console, and trace_close frees the loaded trace and gives its memory back to the OS; trace_open and
trace_close log the process's memory. The sections with a loaded trace need UIMCP_TEST_TRACE. Any platform."""
import calendar
import json
import os
import re
import time

from common import (EXE, IS_WINDOWS, SMALL_TRACE, Proxy, check, current_build_id, daemon_log, daemon_state, env_for,
                    fresh_state, have_trace, info, need, report, require_exe, run_exe, section, session_info, stop_daemons,
                    tool_json, wait_until)

require_exe()

SESSION_TOOLS = {"trace_close", "server_info", "trace_sessions"}
CONFIGURATIONS = {"Debug", "DebugGame", "Development", "Shipping", "Test"}


def session_tool(proxy, rid, name):
    """A trace-session tool through call_tool (the tool-search default): (JSON result, isError). No response, an error
    response or a result that is not JSON gives ({"error": ...}, True)."""
    msg = proxy.tool(rid, "call_tool", {"toolset_name": "trace-session", "tool_name": name, "arguments": {}}, timeout=120)
    result = tool_json(msg)
    return result, "error" in result or not msg or bool(msg.get("result", {}).get("isError"))


def tool_names(listed):
    """The tool names of a tools/list response; fatal without one, since the checks below need the list."""
    tools = need(listed and listed.get("result", {}).get("tools"), f"a tools/list result ({str(listed)[:100]})")
    return {t.get("name") for t in tools}


def same_path(a, b):
    # Links resolved: the server reports the path of the executable it runs, which on Linux is the link's target.
    a, b = os.path.realpath(a), os.path.realpath(b)
    return a.lower() == b.lower() if IS_WINDOWS else a == b


section("inventory: the eager list is trace_open and the tools of every toolset; toolset trace-session")
state = fresh_state("session_tools_inventory")
search = Proxy(env_for(state, "session-tools-search"), mode_args=())
names = tool_names(search.rpc(1, "tools/list"))
check(names == {"trace_open", "list_toolsets", "describe_toolset", "call_tool"}, f"tool-search tools/list is unchanged ({sorted(names)})")
listed_toolsets = search.tool(2, "list_toolsets", {}) or {}
catalog = (listed_toolsets.get("result", {}).get("content") or [{}])[0].get("text", "")
check("- trace-session:" in catalog, "list_toolsets lists trace-session with a description")
# One "- name: description" line per toolset. Compared with the eager list below, not with a fixed count, so a new tool
# needs no change here.
toolsets = [line[2:].split(":", 1)[0].strip() for line in catalog.splitlines() if line.startswith("- ")]
in_toolsets = {}
for rid, toolset in enumerate(toolsets, 3):
    described = search.tool_result(rid, "describe_toolset", {"toolset_name": toolset})
    in_toolsets[toolset] = set(described) if isinstance(described, dict) and "error" not in described else None
check(in_toolsets and None not in in_toolsets.values(),
      f"describe_toolset describes every toolset of list_toolsets ({len(in_toolsets)} toolsets; not described: "
      f"{sorted(t for t, tools in in_toolsets.items() if tools is None)})")
check(in_toolsets.get("trace-session") == SESSION_TOOLS, "describe_toolset trace-session: trace_close, server_info and trace_sessions")
search.close()

eager = Proxy(env_for(state, "session-tools-eager", UNREAL_INSIGHTS_MCP_EAGER_TOOLS="1"), mode_args=())
listed = eager.rpc(1, "tools/list")
names = tool_names(listed)
from_toolsets = set().union(*(tools for tools in in_toolsets.values() if tools))
check(names == {"trace_open"} | from_toolsets,
      f"eager tools/list ({len(names)} tools) is trace_open and the {len(from_toolsets)} tools of the {len(in_toolsets)} toolsets "
      f"(only eager: {sorted(names - from_toolsets - {'trace_open'})}; missing: {sorted(from_toolsets - names)})")
check(SESSION_TOOLS <= names, "eager tools/list has trace_close, server_info and trace_sessions")
trace_open = next((t for t in listed["result"]["tools"] if t.get("name") == "trace_open"), {})
check("trace_close" in trace_open.get("description", ""), "trace_open's description names trace_close")
eager.close()

section("server_info in the single-process server, with no trace loaded")
state = fresh_state("session_tools_single")
p = Proxy(env_for(state, "session-tools-single"), mode_args=())
init = p.rpc(1, "initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "t", "version": "0"}})
init_result = need(init and init.get("result"), f"initialize answered with a result ({str(init)[:100]})")
server, is_error = session_tool(p, 2, "server_info")
check(not is_error and isinstance(server, dict), f"server_info succeeds ({str(server)[:100]})")
server = server if isinstance(server, dict) and not is_error else {}
check(server.get("name") == "UnrealInsightsMCP", "name")
check(server.get("version") == init_result.get("serverInfo", {}).get("version"), f"version {server.get('version')} is initialize's serverInfo.version")
check(server.get("protocol_version") == init_result.get("protocolVersion"), "protocol_version is initialize's protocolVersion")
check(isinstance(server.get("changelist"), int), f"changelist is a number ({server.get('changelist')})")
check(isinstance(server.get("branch"), str), f"branch ({server.get('branch')})")
check(server.get("configuration") in CONFIGURATIONS, f"configuration ({server.get('configuration')})")
check(same_path(server.get("executable", ""), EXE), "executable is the server's executable")
exe_time = server.get("executable_time")
try:
    exe_seconds = calendar.timegm(time.strptime(exe_time[:19], "%Y-%m-%dT%H:%M:%S"))
except (TypeError, ValueError):
    exe_seconds = None
check(exe_seconds is not None and abs(exe_seconds - os.path.getmtime(EXE)) < 2, f"executable_time ({exe_time}) is the executable's modification time, in UTC")
check(server.get("mode") == "single-process", "mode single-process")
check(server.get("process_id") == p.proc.pid, "process_id is the server's")
check(server.get("memory_used_bytes", 0) > 0 and server.get("memory_peak_bytes", 0) >= server.get("memory_used_bytes", 0),
      "memory_used_bytes > 0, memory_peak_bytes >= memory_used_bytes")
check(server.get("loaded_traces") == 0 and "trace_file" in server and server["trace_file"] is None and server.get("session_id") is None,
      "no trace: loaded_traces 0, trace_file and session_id null")

section("trace_close with no trace loaded succeeds and says so")
closed, is_error = session_tool(p, 3, "trace_close")
check(not is_error and isinstance(closed, dict) and closed.get("status") == "not_loaded", f"status not_loaded ({closed})")

section("-version prints what server_info reports, on stdout")
version = run_exe([EXE, "-version"])
out = version.stdout.decode(errors="replace")
info(out.strip().replace("\n", " | "))
check(version.returncode == 0, f"exit code 0 (got {version.returncode})")
check(out.startswith(f"UnrealInsightsMCP {server.get('version')} (MCP protocol {server.get('protocol_version')})"), "first line: name, version, protocol version")
check(f"changelist {server.get('changelist')}, {server.get('branch')}, {server.get('configuration')}" in out, "changelist, branch and configuration")
check(str(server.get("executable")) in out and str(server.get("executable_time")) in out and str(server.get("build_id")) in out,
      "executable, its time and the build id")
for argument in ("--version", "-VERSION"):
    again = run_exe([EXE, argument])
    check(again.returncode == 0 and again.stdout == version.stdout, f"{argument}: the same output")
extra = run_exe([EXE, "-version", "extra"])
check(extra.returncode == 1 and b"UnrealInsightsMCP " not in extra.stdout and b"expected -version alone" in extra.stderr,
      f"-version with another argument: exit 1 and the error, not the version (exit {extra.returncode})")
usage = run_exe([EXE, "-help"])
check(b"-version" in usage.stderr, "-help lists -version")

if not have_trace(SMALL_TRACE):
    info("skipped: the sections with a loaded trace; set UIMCP_TEST_TRACE to a small trace file")
    p.close()
else:
    section("single process: trace_close frees the trace and its memory")
    idle = server.get("memory_used_bytes", 0)
    opened = p.tool_result(4, "trace_open", {"file_path": SMALL_TRACE}, timeout=300)
    check(isinstance(opened, dict) and "error" not in opened, "trace_open")
    check(isinstance(opened, dict) and "trace_close" in opened.get("close_with", ""), "trace_open's result names trace_close")
    loaded, _ = session_tool(p, 5, "server_info")
    check(isinstance(loaded, dict) and loaded.get("loaded_traces") == 1 and same_path(loaded.get("trace_file") or "", SMALL_TRACE),
          "server_info: loaded_traces 1, trace_file is the trace")
    t0 = time.monotonic()
    closed, is_error = session_tool(p, 6, "trace_close")
    info(f"trace_close took {time.monotonic() - t0:.2f} s: {closed}")
    closed = closed if isinstance(closed, dict) else {}
    check(not is_error and closed.get("status") == "closed" and same_path(closed.get("file") or "", SMALL_TRACE), "status closed, file is the trace")
    before, after = closed.get("memory_before_bytes", 0), closed.get("memory_after_bytes", 0)
    check(closed.get("released_bytes") == max(0, before - after), "released_bytes = memory_before_bytes - memory_after_bytes")
    # The allocator keeps freed pages unless it is trimmed; without the trim nothing went back to the OS.
    check(before > idle and before - after >= 0.5 * (before - idle),
          f"at least half of what the trace added went back to the OS (idle {idle >> 20} MB, {before >> 20} MB before, {after >> 20} MB after)")
    check("No trace loaded" in json.dumps(session_info(p, 7)), "the trace tools then report that no trace is loaded")
    after_close, _ = session_tool(p, 8, "server_info")
    check(isinstance(after_close, dict) and after_close.get("loaded_traces") == 0 and after_close.get("trace_file") is None,
          "server_info: loaded_traces 0, trace_file null")
    again, _ = session_tool(p, 9, "trace_close")
    check(isinstance(again, dict) and again.get("status") == "not_loaded", "a second trace_close: not_loaded")
    p.close()

    section("daemon: trace_close frees only the calling conversation's trace")
    state = fresh_state("session_tools_daemon")
    # C keeps the daemon running after A and B leave.
    c = Proxy(env_for(state, "session-tools-c"))
    first, is_error = session_tool(c, 1, "server_info")
    need(not is_error and first.get("memory_used_bytes"), f"server_info through the daemon ({str(first)[:100]})")
    a = Proxy(env_for(state, "session-tools-a"))
    b = Proxy(env_for(state, "session-tools-b"))
    # The daemon's memory after each trace_open: B's trace is the memory it added, and A's trace, which stays partly
    # in the allocator after A closes it, does not count against B below.
    memory = []
    for rid, proxy in ((2, a), (3, b)):
        opened = proxy.tool_result(1, "trace_open", {"file_path": SMALL_TRACE}, timeout=300)
        check(isinstance(opened, dict) and "error" not in opened, "trace_open")
        measured, is_error = session_tool(c, rid, "server_info")
        memory.append(0 if is_error else measured.get("memory_used_bytes", 0))
    with_a, with_a_and_b = memory
    server, _ = session_tool(a, 2, "server_info")
    server = server if isinstance(server, dict) else {}
    st = daemon_state(state) or {}
    check(server.get("mode") == "daemon", "mode daemon")
    check(server.get("process_id") == st.get("pid") and server.get("process_id") != a.proc.pid, "process_id is the daemon's, not the proxy's")
    check(server.get("build_id") == st.get("build") == current_build_id(), "build_id is the daemon's build id")
    check(server.get("loaded_traces") == 2, f"two conversations: loaded_traces 2 ({server.get('loaded_traces')})")
    closed, _ = session_tool(a, 3, "trace_close")
    check(isinstance(closed, dict) and closed.get("status") == "closed", "conversation A closed its trace")
    # Both log the process's memory before and after, so that a memory regression shows in the daemon log.
    log = daemon_log(state)
    name = re.escape(os.path.basename(SMALL_TRACE))
    memory_line = r"memory resident \d+ -> \d+ MB \(peak \d+ MB\), virtual \d+ -> \d+ MB \(peak \d+ MB\)"
    check(re.search(rf"trace_open s1: .*{name} loaded in [\d.]+ s; {memory_line}", log)
          and re.search(rf"trace_close s1: .*{name} freed; {memory_line}", log),
          "the daemon log has trace_open's and trace_close's lines with the memory before and after")
    check("No trace loaded" in json.dumps(session_info(a, 4)), "A has no trace")
    info_b = session_info(b, 2)
    # Its session info, not an error (no trace, or no response).
    check(isinstance(info_b, dict) and "error" not in info_b, f"B still has its trace ({str(info_b)[:100]})")
    server, _ = session_tool(b, 3, "server_info")
    check(isinstance(server, dict) and server.get("loaded_traces") == 1 and server.get("trace_file") is not None,
          "server_info from B: loaded_traces 1, B's trace_file")
    with_b = server.get("memory_used_bytes", 0) if isinstance(server, dict) else 0
    a.close()
    b.close()

    section("daemon: a conversation's trace freed after its grace goes back to the OS too")
    # B's trace is s2: A opened first. Nobody holds it once B's conversation expires, and no call names it.
    freed = wait_until(lambda: "Freed trace session s2 (" in daemon_log(state), timeout=30)
    check(freed, "the daemon freed B's trace after the grace (3 s)")
    server, _ = session_tool(c, 4, "server_info")
    server = server if isinstance(server, dict) else {}
    after = server.get("memory_used_bytes", 0)
    check(server.get("loaded_traces") == 0, "server_info from C: loaded_traces 0")
    added_by_b = with_a_and_b - with_a
    check(added_by_b > 0 and with_b - after >= 0.5 * added_by_b,
          f"at least half of what B's trace added went back to the OS ({added_by_b >> 20} MB added by B's trace_open; "
          f"{with_b >> 20} MB with B's trace once A closed its own, {after >> 20} MB after)")
    c.close()
    stop_daemons(state)

report()
