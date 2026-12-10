"""The trace-live toolset without a target: the daemon hosts MessageBus (GEngineLoop.PreInit, messaging started on the
first live call, its log lines in the daemon log) and leaves on its grace afterwards; describe_toolset lists the nine
live tools; they wait as long as they are asked; their arguments, the control tools' too (trace_start's destination and
its arguments, the recorder's included), are checked by JSON type in both server modes; the single-process server and a daemon with
UNREAL_INSIGHTS_MCP_ENABLE_MESSAGING=0 refuse the live tools; recording a target on another computer is off unless
UNREAL_INSIGHTS_MCP_ALLOW_REMOTE_RECORDING allows it; the idle daemon stays small (the task graph's workers are
capped). test_live_target.py runs them against a real target. Any platform."""
import json
import os
import time
import uuid

from common import (INIT, Proxy, check, daemon_log, daemon_state, env_for, fresh_state, need, pid_alive, report,
                    require_exe, section, stop_daemons, tool_json, wait_until)

require_exe()

# A random instance id: no process has it.
UNKNOWN_INSTANCE = str(uuid.uuid4())
# Parses as a GUID but is not a valid one: as a trace_targets filter it would list every instance.
ZERO_INSTANCE = str(uuid.UUID(int=0))
# The daemon's log line when messaging starts tells whether the recorder takes a target on another computer.
REMOTE_OFF = "recording a target on another computer is off (UNREAL_INSIGHTS_MCP_ALLOW_REMOTE_RECORDING)"
REMOTE_ON = "recording a target on another computer is on (UNREAL_INSIGHTS_MCP_ALLOW_REMOTE_RECORDING)"
LIVE_TOOLS = ["trace_targets", "trace_target_status", "trace_start", "trace_stop", "trace_channels", "trace_pause",
              "trace_resume", "trace_bookmark", "trace_screenshot"]


def live(proxy, rid, name, args, timeout=60):
    """A trace-live tool through call_tool (the tool-search default): (the raw response, seconds)."""
    t0 = time.monotonic()
    msg = proxy.tool(rid, "call_tool", {"toolset_name": "trace-live", "tool_name": name, "arguments": args}, timeout=timeout)
    return msg, time.monotonic() - t0


def live_text(proxy, rid, name, args_text, timeout=60):
    """live, with the arguments given as JSON text, for the tokens json.dumps does not write (inf, nan)."""
    text = json.dumps({"jsonrpc": "2.0", "id": rid, "method": "tools/call",
                       "params": {"name": "call_tool", "arguments": {"toolset_name": "trace-live", "tool_name": name, "arguments": "ARGS"}}})
    proxy.proc.stdin.write((text.replace('"ARGS"', args_text) + "\n").encode())
    proxy.proc.stdin.flush()
    response = proxy.wait_for(rid, timeout)
    return response[1] if response else None


def protocol_error(msg):
    """The code of a protocol error response (-32602 for invalid params), or None."""
    err = msg.get("error") if isinstance(msg, dict) else None
    return err.get("code") if isinstance(err, dict) else None


def tool_error(msg):
    """The error text of a tool result marked isError; "" otherwise."""
    if not msg or "result" not in msg or not msg["result"].get("isError"):
        return ""
    return str(tool_json(msg).get("error", ""))


# Malformed calls: -32602 in either server mode. The last two are raw JSON text (infinity and NaN to the engine's reader).
MALFORMED = [
    ("trace_targets", {"wait_s": 31}),
    ("trace_targets", {"wait_s": -1}),
    ("trace_targets", {"wait_s": "2"}),
    ("trace_targets", {"instance_id": "not-a-guid"}),
    ("trace_targets", {"instance_id": 5}),
    ("trace_targets", {"instance_id": ZERO_INSTANCE}),
    ("trace_targets", {"pid": 0}),
    ("trace_targets", {"pid": 1.5}),
    ("trace_targets", {"pid": "7"}),
    ("trace_targets", {"session_id": "s1"}),
    ("trace_targets", {"limit": 5}),
    ("trace_target_status", {}),
    ("trace_target_status", {"instance_id": ZERO_INSTANCE}),
    ("trace_target_status", {"instance_id": UNKNOWN_INSTANCE, "wait_s": 99}),
    # The control tools: a destination named, with the arguments of that destination only; channel names in arrays.
    ("trace_start", {"destination": "file", "path": "a.utrace"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "nowhere"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "host": "127.0.0.1"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "path": "Profiling/"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "truncate": "yes"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "path": "../outside"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "path": "a/../../outside.utrace"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "path": "~/../../outside"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "path": "a\\..\\..\\outside"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "path": "name\u0000.utrace"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": "name\u0000.utrace"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "path": "name\x7f.utrace"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "host"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": "a", "host": "127.0.0.1"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "host", "host": "127.0.0.1", "path": "a"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "host", "host": "127.0.0.1", "truncate": True}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": ""}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": "Profiling/"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": ".."}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": ".utrace"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": "sub/.mytrace"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": "a", "channels": "cpu"}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": "a", "channels": ["cpu,frame"]}),
    ("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": "a", "include_history": 1}),
    ("trace_stop", {}),
    ("trace_stop", {"instance_id": UNKNOWN_INSTANCE, "auto_open": "yes"}),
    ("trace_stop", {"instance_id": UNKNOWN_INSTANCE, "open_options": {"include_memory": True}}),
    ("trace_stop", {"instance_id": UNKNOWN_INSTANCE, "auto_open": True, "open_options": {"file_path": "x.utrace"}}),
    ("trace_stop", {"instance_id": UNKNOWN_INSTANCE, "disable_channels": "cpu"}),
    ("trace_channels", {"instance_id": UNKNOWN_INSTANCE}),
    ("trace_channels", {"instance_id": UNKNOWN_INSTANCE, "enable": ["cpu"], "disable": ["CPU"]}),
    ("trace_channels", {"instance_id": UNKNOWN_INSTANCE, "enable": [5]}),
    ("trace_pause", {"instance_id": UNKNOWN_INSTANCE, "label": "x"}),
    ("trace_resume", {}),
    ("trace_bookmark", {"instance_id": UNKNOWN_INSTANCE}),
    ("trace_bookmark", {"instance_id": UNKNOWN_INSTANCE, "label": 5}),
    ("trace_screenshot", {"instance_id": UNKNOWN_INSTANCE, "name": "s", "show_ui": "yes"}),
    ("trace_screenshot", {"instance_id": UNKNOWN_INSTANCE, "name": "s", "wait_s": 31}),
    ("trace_stop", {"instance_id": UNKNOWN_INSTANCE, "wait_s": 0}),
    ("trace_pause", {"instance_id": UNKNOWN_INSTANCE, "wait_s": 0}),
    ("trace_stop", {"instance_id": UNKNOWN_INSTANCE, "auto_open": True, "open_options": {"include_memroy": True}}),
    ("trace_stop", {"instance_id": UNKNOWN_INSTANCE, "auto_open": True, "open_options": {"include_memory": "yes"}}),
    ("trace_channels", {"instance_id": UNKNOWN_INSTANCE, "enable": ["Cpu"], "disable": ["Cpus"]}),
]
if os.name == "nt":
    # A drive-relative path names a file in the drive's current folder: neither under Recordings nor a full path.
    MALFORMED.append(("trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "path": "C:..\\outside"}))
MALFORMED_TEXT = [("trace_targets", '{"wait_s": inf}'), ("trace_targets", '{"wait_s": nan}')]
# trace_stop's store_port refused, each with what its message says: -32602 alone would also pass for a server that does
# not know store_port, which refuses it as an unknown argument.
PORT_MESSAGE = "store_port must be a port number, from 1 to 65535"
MALFORMED_STORE_PORT = [
    ({"instance_id": UNKNOWN_INSTANCE, "auto_open": True, "store_port": 0}, PORT_MESSAGE),
    ({"instance_id": UNKNOWN_INSTANCE, "auto_open": True, "store_port": 65536}, PORT_MESSAGE),
    ({"instance_id": UNKNOWN_INSTANCE, "auto_open": True, "store_port": "1990"}, PORT_MESSAGE),
    ({"instance_id": UNKNOWN_INSTANCE, "store_port": 1990}, "store_port goes with auto_open"),
]


def malformed_codes(proxy, first_rid):
    codes = [protocol_error(live(proxy, first_rid + i, name, args)[0]) for i, (name, args) in enumerate(MALFORMED)]
    codes += [protocol_error(live_text(proxy, first_rid + len(MALFORMED) + i, name, text)) for i, (name, text) in enumerate(MALFORMED_TEXT)]
    return codes


def wrong_store_port_refusals(proxy, first_rid):
    """The calls of MALFORMED_STORE_PORT not answered with a -32602 error carrying their message: [(store_port, code,
    message)]."""
    wrong = []
    for i, (args, expected) in enumerate(MALFORMED_STORE_PORT):
        msg = live(proxy, first_rid + i, "trace_stop", args)[0]
        error = msg.get("error") if isinstance(msg, dict) else None
        error = error if isinstance(error, dict) else {}
        message = str(error.get("message", ""))
        if error.get("code") != -32602 or expected not in message:
            wrong.append((args.get("store_port"), error.get("code"), message[:80]))
    return wrong


section("the daemon lists the trace-live toolset, whose tools take no session_id")
state = fresh_state("live_tools")
p = Proxy(env_for(state, "live-tools", grace=3))
need(p.rpc(1, "initialize", INIT, timeout=60), "the proxy answers initialize")
toolsets = p.rpc(2, "tools/call", {"name": "list_toolsets", "arguments": {}}, timeout=60)
check("trace-live" in json.dumps(toolsets), "list_toolsets lists trace-live")
described = p.rpc(3, "tools/call", {"name": "describe_toolset", "arguments": {"toolset_name": "trace-live"}}, timeout=60)
described_tools = tool_json(described)
missing = [name for name in LIVE_TOOLS if name not in described_tools]
with_session_id = [name for name, tool in described_tools.items()
                   if isinstance(tool, dict) and "session_id" in tool.get("inputSchema", {}).get("properties", {})]
check(not missing and not with_session_id,
      f"describe_toolset lists the {len(LIVE_TOOLS)} live tools, none with a session_id argument (missing: {missing or 'none'}; with session_id: {with_session_id or 'none'})")

section("the live tools wait as long as they are asked")
targets, seconds = live(p, 10, "trace_targets", {"wait_s": 1})
listed = tool_json(targets)
check(not tool_error(targets) and isinstance(listed.get("instances"), list) and 0.9 <= seconds < 10,
      f"trace_targets with wait_s 1 asks for about a second and lists the instances that answered ({seconds:.2f} s, {len(listed.get('instances') or [])} instances)")
_, seconds = live(p, 11, "trace_targets", {"wait_s": 0})
check(seconds < 1, f"with wait_s 0 it lists the known instances at once ({seconds:.2f} s)")
status, seconds = live(p, 12, "trace_target_status", {"instance_id": UNKNOWN_INSTANCE, "wait_s": 1})
check(UNKNOWN_INSTANCE.upper() in tool_error(status).upper() and "did not answer" in tool_error(status) and 0.9 <= seconds < 10,
      f"trace_target_status for an instance nobody has is an error after its wait ({seconds:.2f} s: {tool_error(status)[:80]})")
stopped, seconds = live(p, 13, "trace_stop", {"instance_id": UNKNOWN_INSTANCE, "wait_s": 1})
check("did not answer" in tool_error(stopped) and 0.9 <= seconds < 10,
      f"and so is a control tool, trace_stop, before it sends anything ({seconds:.2f} s: {tool_error(stopped)[:80]})")
stopped, seconds = live(p, 15, "trace_stop", {"instance_id": UNKNOWN_INSTANCE, "auto_open": True, "store_port": 1990, "wait_s": 1})
check("did not answer" in tool_error(stopped) and 0.9 <= seconds < 10,
      f"trace_stop takes auto_open with a store_port, and waits for the instance the same way ({seconds:.2f} s: {tool_error(stopped)[:80]})")
recorded, seconds = live(p, 14, "trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "recorder", "wait_s": 1})
recordings = os.path.join(state, "Recordings")
check("did not answer" in tool_error(recorded) and 0.9 <= seconds < 10 and not (os.path.isdir(recordings) and os.listdir(recordings)),
      f"and trace_start to the recorder, which creates no file for an instance that does not answer ({seconds:.2f} s: {tool_error(recorded)[:80]})")
log = daemon_log(state)
check("Live trace control: messaging started" in log and "LogUdpMessaging" in log,
      "the daemon log reports that messaging started, and carries the engine's log lines")
check(REMOTE_OFF in log, f"recording a target on another computer is off by default, as the log says ('{REMOTE_OFF}')")

section("the arguments are checked by JSON type, in the daemon")
codes = malformed_codes(p, 100)
check(codes == [-32602] * len(codes),
      f"a wait_s out of 0..30, a string, inf or nan; an instance_id that is no GUID or the zero GUID; a pid that is no positive integer; "
      f"session_id or another unknown argument; no instance_id; trace_start without a destination or with another destination's "
      f"arguments; a path that names a folder or only an extension; a relative recorder path that leads out of the Recordings folder; a path with a NUL or a DEL; channels that are no array of names; a control tool's wait_s of 0; open_options without auto_open, with an "
      f"option trace_open does not have, or of the wrong type; "
      f"enable and disable naming one channel (as the controller matches): "
      f"all -32602 ({len(codes)} calls: {sorted(set(codes), key=str)})")
wrong = wrong_store_port_refusals(p, 300)
check(not wrong, f"a store_port out of 1..65535, not an integer, or without auto_open is a -32602 error that says so, not an "
                 f"unknown argument ({len(MALFORMED_STORE_PORT)} calls; wrong: {wrong or 'none'})")

section("the idle daemon stays small")
info = tool_json(p.rpc(20, "tools/call", {"name": "call_tool", "arguments": {"toolset_name": "trace-session", "tool_name": "server_info", "arguments": {}}}, timeout=60))
used = info.get("memory_used_bytes") or 0
# The task graph allocated its work queues for a worker per core: the daemon idled at 207 MB on a 64-core workstation.
check(0 < used < 150_000_000, f"the daemon, messaging started and no trace loaded, holds under 150 MB ({used / 1e6:.0f} MB)")

section("the daemon leaves on its grace once its last client is gone, messaging included")
pid = (daemon_state(state) or {}).get("pid")
need(pid, "the daemon's state file names its pid")
p.close()
gone = wait_until(lambda: not pid_alive(pid), 20)
log = daemon_log(state)
check(gone and "Daemon stopped" in log and "Assertion failed" not in log and "Fatal error" not in log,
      f"the daemon stopped on its grace, with no failed check ({'gone' if gone else 'still running'})")
stop_daemons(state)

section("the single-process server refuses the live tools, and checks their arguments the same way")
single = Proxy(env_for(fresh_state("live_tools_single"), "live-tools-single"), mode_args=())
need(single.rpc(1, "initialize", INIT, timeout=60), "the single-process server answers initialize")
refused, _ = live(single, 10, "trace_targets", {"wait_s": 1})
started, _ = live(single, 11, "trace_start", {"instance_id": UNKNOWN_INSTANCE, "destination": "file", "path": "a.utrace", "wait_s": 1})
check("-mcp-proxy" in tool_error(refused) and "-mcp-proxy" in tool_error(started),
      f"a valid trace_targets or trace_start is a tool error that says to use -mcp-proxy ({tool_error(refused)[:80]})")
codes = malformed_codes(single, 100)
check(codes == [-32602] * len(codes), f"and the malformed calls are -32602 errors there too ({len(codes)} calls: {sorted(set(codes), key=str)})")
wrong = wrong_store_port_refusals(single, 300)
check(not wrong, f"and so are the malformed store_port calls, with the same messages (wrong: {wrong or 'none'})")
single.close()

section("UNREAL_INSIGHTS_MCP_ENABLE_MESSAGING=0 switches the live tools off")
off_state = fresh_state("live_tools_off")
off = Proxy(env_for(off_state, "live-tools-off", grace=3, UNREAL_INSIGHTS_MCP_ENABLE_MESSAGING="0"))
need(off.rpc(1, "initialize", INIT, timeout=60), "the proxy answers initialize")
refused, _ = live(off, 10, "trace_targets", {"wait_s": 1})
check("switched off" in tool_error(refused) and "Live trace control is off" in daemon_log(off_state),
      f"trace_targets is a tool error, and the daemon log says the live tools are off ({tool_error(refused)[:80]})")
off.close()
stop_daemons(off_state)

section("UNREAL_INSIGHTS_MCP_ALLOW_REMOTE_RECORDING=1 lets the recorder take a target on another computer")
remote_state = fresh_state("live_tools_remote")
remote = Proxy(env_for(remote_state, "live-tools-remote", grace=3, UNREAL_INSIGHTS_MCP_ALLOW_REMOTE_RECORDING="1"))
need(remote.rpc(1, "initialize", INIT, timeout=60), "the proxy answers initialize")
listed, _ = live(remote, 10, "trace_targets", {"wait_s": 0})
log = daemon_log(remote_state)
check(isinstance(tool_json(listed).get("instances"), list) and REMOTE_ON in log and REMOTE_OFF not in log,
      f"the daemon log says it is on ('{REMOTE_ON}')")
remote.close()
stop_daemons(remote_state)

report()
