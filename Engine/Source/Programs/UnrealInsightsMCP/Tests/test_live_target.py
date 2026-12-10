"""The trace-live tools against a real target, launched as an agent would launch one: the command line in
UIMCP_TEST_LIVE_TARGET (an engine process, such as an editor in -game mode with -nullrhi), plus -messaging, a pinned
-InstanceId, -trace=default and a 64 MB tail. trace_targets finds it by instance id and by process id, with its
session details; trace_target_status reports its tail, channels and presets; trace_start traces it to a file, with the
channels it turned on, and refuses a second start; trace_channels, trace_pause, trace_resume and trace_bookmark act on
that trace; trace_stop ends it, turns channels off and loads the file; trace_start to a trace server (a TCP listener of
this script) sends the trace there, and trace_stop ends the connection (with store_port, it asks the store on that port);
trace_stop's auto_open finds a trace sent to the UnrealTraceServer on this computer (the one the target's engine starts
as it starts; skipped when no store answers) in its store and loads it, and the trace is then deleted from the store;
trace_start to the MCP recorder has the target send its trace to the daemon, which writes it to a file, and trace_stop
waits for the file and loads it; a relative path goes under the target's Profiling folder, and stopping a paused trace
warns that its paused channels stay off; the daemon's shutdown stops a recorder trace first, so its file is complete;
once the target is gone, it drops out of the list and the daemon forgets it. Heavy (an editor takes tens of seconds to
start). Any platform with such a target and UDP multicast between the processes."""
import atexit
import os
import shlex
import socket
import subprocess
import threading
import time
import uuid

from common import (INIT, IS_WINDOWS, LIVE_TARGET, Proxy, check, daemon_log, delete_file, env_for, fresh_state,
                    info, need, report, require_exe, section, skip, stop_daemons, tool_json, wait_until)

require_exe()
if not LIVE_TARGET:
    skip("set UIMCP_TEST_LIVE_TARGET to the command line of an engine process to trace, for example an editor with "
         "its project, -game and -nullrhi")

TAIL_BYTES = 64 * 1024 * 1024
# Channels the default preset enables.
DEFAULT_CHANNELS = {"cpu", "frame", "log", "bookmark"}


def live(proxy, rid, name, args, timeout=120):
    """A trace-live tool through call_tool: (its JSON result, whether it is an error)."""
    msg = proxy.tool(rid, "call_tool", {"toolset_name": "trace-live", "tool_name": name, "arguments": args}, timeout=timeout)
    result = tool_json(msg)
    return result, not msg or bool(msg.get("result", {}).get("isError")) or "error" in result


instance_id = str(uuid.uuid4())
command = shlex.split(LIVE_TARGET, posix=not IS_WINDOWS)
command = [part.strip('"') for part in command] if IS_WINDOWS else command
command += ["-messaging", f"-InstanceId={instance_id}", "-trace=default", "-tracetailmb=64", "-unattended", "-nosplash",
            "-nosound"]
target = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
atexit.register(lambda: target.poll() is None and target.kill())
info(f"target: pid {target.pid}, instance {instance_id}: {' '.join(command)[:200]}")

state = fresh_state("live_target")
p = Proxy(env_for(state, "live-target", grace=3))
need(p.rpc(1, "initialize", INIT, timeout=60), "the proxy answers initialize")

section("trace_targets finds a launched client by its pinned instance id, and by its process id")
found = None
started = time.monotonic()
rid = 10
# The target answers once its engine runs, which can take minutes for an editor. A call whose wait ends while the target
# has just started to answer lists it without the fields whose replies are still to come, so it takes the call that has
# them all: the filtered call returns as soon as they are known.
while time.monotonic() - started < 600 and target.poll() is None and found is None:
    listed, failed = live(p, rid, "trace_targets", {"instance_id": instance_id, "wait_s": 10})
    rid += 1
    instances = [] if failed else listed.get("instances") or []
    if instances and all(key in instances[0] for key in ("pid", "tail_size_bytes", "enabled_channel_count")):
        found = instances[0]
need(found, f"the target answered with its session, settings and channels within 10 minutes (exit code {target.poll()}; {time.monotonic() - started:.0f} s)")
info(f"found after {time.monotonic() - started:.0f} s: {found.get('instance_name')}, {found.get('instance_type')}, {found.get('platform')}")
check(found.get("instance_id", "").lower() == instance_id and found.get("pid") == target.pid,
      f"the instance has the pinned id and the launched process's pid ({found.get('instance_id')}, pid {found.get('pid')}, launched {target.pid})")
check(all(found.get(key) for key in ("instance_name", "device", "platform", "instance_type")) and found.get("tail_size_bytes") == TAIL_BYTES,
      f"with its session details and the 64 MB tail it was started with ({found.get('tail_size_bytes')} bytes)")
by_pid, failed = live(p, rid, "trace_targets", {"pid": target.pid, "wait_s": 5})
rid += 1
check(not failed and [i.get("instance_id", "").lower() for i in by_pid.get("instances", [])] == [instance_id],
      f"pid finds the same instance ({[i.get('instance_id') for i in by_pid.get('instances', [])]})")

section("trace_target_status reports the target's settings, channels and presets")
status, failed = live(p, rid, "trace_target_status", {"instance_id": instance_id, "wait_s": 5})
rid += 1
need(not failed, f"trace_target_status answered ({str(status)[:160]})")
channels = status.get("channels") or []
enabled = {c["name"].lower() for c in channels if c.get("enabled")}
check(status.get("settings", {}).get("tail_size_bytes") == TAIL_BYTES and DEFAULT_CHANNELS <= enabled,
      f"a 64 MB tail and the default channels enabled (missing: {sorted(DEFAULT_CHANNELS - enabled) or 'none'}; enabled: {sorted(enabled)})")
check(all({"name", "description", "enabled", "read_only"} <= set(c) for c in channels) and len(channels) > len(enabled),
      f"every channel has a name, description and enabled and read-only flags, and some are off ({len(channels)} channels, {len(enabled)} enabled)")
presets = [preset.get("name", "").lower() for preset in status.get("settings", {}).get("presets", [])]
check("default" in presets, f"the presets include default ({presets})")


def same_path(a, b):
    """Whether two paths name the same existing file (the target may write a short or a slash-separated form)."""
    try:
        return bool(a) and os.path.samefile(a, b)
    except OSError:
        return False


def call(name, args, timeout=120):
    """A trace-live tool on the target: (its JSON result, whether it is an error)."""
    global rid
    rid += 1
    return live(p, rid, name, {"instance_id": instance_id, **args}, timeout=timeout)


section("trace_start traces the target to a file; trace_channels, trace_pause, trace_resume, trace_bookmark and trace_stop act on that trace")
if status.get("is_tracing"):
    # An editor connects to a running Unreal Insights on its own.
    stopped, failed = call("trace_stop", {})
    need(not failed, f"the target's own trace stops first ({str(stopped)[:160]})")
# Names that do not end in s: the runtime drops one trailing s from the name asked for and from the channel's.
settable_off = sorted(c["name"] for c in channels if not c.get("enabled") and not c.get("read_only") and not c["name"].lower().endswith("s"))
read_only = sorted(c["name"] for c in channels if c.get("read_only"))
need(len(settable_off) >= 2, f"the target has two channels that are off and can be turned on ({settable_off})")
extra, second = settable_off[0], settable_off[1]
trace_file = os.path.join(state, "live_target.utrace")
# cpu is on already (-trace=default); extra is not, and goes in upper case with a trailing S, as the runtime matches.
started, failed = call("trace_start", {"destination": "file", "path": trace_file,
                                       "channels": ["cpu", f"{extra.upper()}S", "nosuchchannel"] + read_only[:1]})
need(not failed and started.get("is_tracing"), f"trace_start starts a trace to a file ({str(started)[:200]})")
check(started.get("destination") == "file" and same_path(started.get("endpoint"), trace_file) and started.get("is_paused") is False
      and started.get("newly_enabled_channels") == [extra] and started.get("unknown_channels") == ["nosuchchannel"]
      and started.get("read_only_channels", []) == read_only[:1],
      f"at the path given, reporting the one channel it turned on, the unknown name and the read-only one ({started.get('endpoint')}; "
      f"newly enabled {started.get('newly_enabled_channels')}; unknown {started.get('unknown_channels')}; read-only {started.get('read_only_channels', [])})")
again, failed = call("trace_start", {"destination": "host", "host": "127.0.0.1"})
check(failed and "already tracing" in again.get("error", ""), f"a second trace_start is refused while it traces ({again.get('error', '')[:100]})")

changed, failed = call("trace_channels", {"enable": [second.lower(), "nosuchchannel"] + read_only[:1], "disable": ["log"]})
states = {c["name"].lower(): c["enabled"] for c in changed.get("channels", [])}
check(not failed and states.get(second.lower()) is True and states.get("log") is False
      and changed.get("unknown_channels") == ["nosuchchannel"] and changed.get("read_only_channels", []) == read_only[:1],
      f"trace_channels turns {second} on and log off, names in any case, and reports the unknown name"
      f"{' and the read-only one' if read_only else ' (the target has no read-only channel)'} ({str(changed)[:200]})")

paused, failed_pause = call("trace_pause", {})
paused_again, failed_again = call("trace_pause", {})
resumed, failed_resume = call("trace_resume", {})
after_resume, _ = call("trace_target_status", {})
on_after = {c["name"].lower() for c in after_resume.get("channels", []) if c.get("enabled")}
check(not failed_pause and paused.get("is_paused") is True and paused.get("changed") is True
      and not failed_again and paused_again.get("changed") is False
      and not failed_resume and resumed.get("is_paused") is False and resumed.get("changed") is True
      and {"cpu", "frame", extra.lower(), second.lower()} <= on_after,
      f"trace_pause pauses, a second pause sends nothing, and trace_resume brings the channels back ({paused.get('changed')}, {paused_again.get('changed')}, {resumed.get('changed')}; on {sorted(on_after)[:10]})")

marked, failed = call("trace_bookmark", {"label": f"mcp-test-{instance_id[:8]}"})
check(not failed and marked.get("sent") is True and "warning" not in marked, f"trace_bookmark sends a bookmark, with no warning while its channel is on ({marked})")

time.sleep(1)  # A second of frames in the file.
stopped, failed = call("trace_stop", {"disable_channels": [extra, second], "auto_open": True}, timeout=300)
opened = stopped.get("opened") or {}
after_stop, failed_status = call("trace_target_status", {})
still_on = [c["name"] for c in after_stop.get("channels", []) if c.get("enabled") and c["name"] in (extra, second)]
check(not failed and not failed_status and stopped.get("destination") == "file" and same_path(stopped.get("endpoint"), trace_file)
      and stopped.get("on_this_computer") is True and "was_paused" not in stopped
      and sorted(stopped.get("disabled_channels", [])) == sorted([extra, second]) and "disable_error" not in stopped and not still_on,
      f"trace_stop ends the trace, says where it went and turns {extra} and {second} off "
      f"(still on: {still_on or 'none'}; {str({k: v for k, v in stopped.items() if k != 'opened'})[:200]})")
check(opened.get("session_id") and same_path(opened.get("file"), trace_file) and (opened.get("game_frame_count") or 0) > 0,
      f"and auto_open loads the file ({opened.get('session_id')}, {opened.get('game_frame_count')} game frames; {stopped.get('open_error', '')})")
again, failed = call("trace_stop", {})
check(failed and "not tracing" in again.get("error", ""), f"trace_stop on a target that is not tracing is an error ({again.get('error', '')[:100]})")
idle_pause, failed = call("trace_pause", {})
check(failed and "not tracing" in idle_pause.get("error", ""),
      f"and so is trace_pause, which would mute the channels of its next trace ({idle_pause.get('error', '')[:100]})")

section("trace_start to a trace server sends the trace there, and trace_stop ends that connection")


def listen_as_trace_server():
    """A TCP listener of this script on 127.0.0.1, doing a trace server's first step: it takes the target's connection and
    reads it to its end. Returns the listener and what it received."""
    listener = socket.socket()
    listener.bind(("127.0.0.1", 0))
    listener.listen(1)
    listener.settimeout(60)
    received = {"bytes": 0, "eof": False}

    def drain():
        try:
            connection, _ = listener.accept()
        except OSError:
            return
        with connection:
            while True:
                data = connection.recv(65536)
                if not data:
                    received["eof"] = True
                    return
                received["bytes"] += len(data)

    threading.Thread(target=drain, daemon=True).start()
    return listener, received


listener, received = listen_as_trace_server()
port = listener.getsockname()[1]
started, failed = call("trace_start", {"destination": "host", "host": f"127.0.0.1:{port}", "channels": ["cpu"]})
check(not failed and started.get("destination") == "host" and started.get("endpoint", "").endswith(f":{port}")
      and wait_until(lambda: received["bytes"] > 0, 10),
      f"trace_start sends the trace to host:port ({started.get('endpoint')}, {received['bytes']} bytes received)")
stopped, failed = call("trace_stop", {"auto_open": True})
# The store on this computer answers that it receives no such trace (after looking for up to 2 s, in case the trace has
# just started), or no store answers. Not a timeout, or any other failure to ask.
open_error = stopped.get("open_error", "")
check(not failed and stopped.get("destination") == "host" and ("receives no trace" in open_error or "No trace store answered" in open_error)
      and "store" not in stopped and wait_until(lambda: received["eof"], 15),
      f"trace_stop ends the connection, and says why it cannot open the trace: no trace store has it ({received['bytes']} bytes; {open_error[:120]})")
listener.close()

section("trace_stop's store_port names the port of the trace server's store")
listener, received = listen_as_trace_server()
port = listener.getsockname()[1]
with socket.socket() as unused:
    unused.bind(("127.0.0.1", 0))
    no_store_port = unused.getsockname()[1]  # Free once closed: nothing listens on it.
started, failed = call("trace_start", {"destination": "host", "host": f"127.0.0.1:{port}", "channels": ["cpu"]})
check(not failed and wait_until(lambda: received["bytes"] > 0, 10),
      f"trace_start sends a trace to the script's listener again ({started.get('endpoint')}, {received['bytes']} bytes received)")
stopped, failed = call("trace_stop", {"auto_open": True, "store_port": no_store_port})
open_error = stopped.get("open_error", "")
check(not failed and stopped.get("stopped") and f"No trace store answered at 127.0.0.1:{no_store_port}." in open_error
      and "store" not in stopped and wait_until(lambda: received["eof"], 15),
      f"trace_stop with store_port asks the store on that port, where none answers, and stops the trace ({open_error[:120]})")
listener.close()

section("trace_stop's auto_open finds a trace sent to the UnrealTraceServer on this computer in its store, and loads it once the server has closed its file")


def store_answers():
    try:
        with socket.create_connection(("127.0.0.1", 1989), timeout=1):
            return True
    except OSError:
        return False


# The script starts no trace server: an engine process starts one as it starts (FTraceAuxiliary::Initialize), unless
# told not to (-notraceserver, -buildmachine), and replaces an older one that runs.
if not store_answers():
    info("skipped: no UnrealTraceServer store answers on 127.0.0.1:1989 (the target's engine starts a trace server as it "
         "starts, unless -notraceserver or -buildmachine)")
else:
    section_began = time.time()
    started, failed = call("trace_start", {"destination": "host", "host": "127.0.0.1", "channels": ["cpu"]})
    check(not failed and started.get("destination") == "host" and started.get("endpoint") == "127.0.0.1",
          f"trace_start sends the trace to the trace server ({started.get('endpoint')}; {str(started.get('error', ''))[:120]})")
    time.sleep(1)  # A second of frames in the trace.
    stopped, failed = call("trace_stop", {"auto_open": True}, timeout=300)
    store = stopped.get("store") or {}
    opened = stopped.get("opened") or {}
    store_file = store.get("file") or ""
    check(not failed and stopped.get("destination") == "host" and store.get("address") == "127.0.0.1:1989"
          and store.get("on_this_computer") is True and store.get("receiving") is False and store.get("trace_id")
          and os.path.isfile(store_file),
          f"trace_stop finds the trace in the server's store, and waits for the server to close its file ({store or str(stopped)[:200]})")
    check(opened.get("session_id") and same_path(opened.get("file"), store_file) and (opened.get("game_frame_count") or 0) > 0,
          f"and auto_open loads that file ({opened.get('session_id')}, {opened.get('game_frame_count')} game frames; {stopped.get('open_error', '')})")
    # The trace is this script's: closed, then deleted from the store, which drops the traces whose files go. Only a file
    # written since this section began is deleted, in case the store gave another trace's.
    rid += 1
    p.tool(rid, "call_tool", {"toolset_name": "trace-session", "tool_name": "trace_close", "arguments": {"session_id": opened.get("session_id") or ""}}, timeout=60)
    if store_file and store.get("on_this_computer") and os.path.isfile(store_file):
        is_new = os.path.getmtime(store_file) >= section_began - 2
        check(is_new and wait_until(lambda: delete_file(store_file), 10),
              f"the trace, a file the trace server wrote during this section, is deleted from its store ({store_file})")

section("trace_start to the MCP recorder writes the trace to a file on this computer; trace_stop closes the file and loads it")
recorder_path = os.path.join(state, f"live_target_recorder_{instance_id[:8]}")
recorder_file = recorder_path + ".utrace"
started, failed = call("trace_start", {"destination": "recorder", "path": recorder_path, "channels": ["cpu"]})
recorder = started.get("recorder") or {}
check(not failed and started.get("destination") == "recorder" and started.get("endpoint", "").startswith("127.0.0.1:")
      and recorder.get("listen_address") == "127.0.0.1"
      and os.path.normcase(os.path.abspath(recorder.get("file", ""))) == os.path.normcase(os.path.abspath(recorder_file))
      and recorder.get("state") == "connected",
      f"the target sends its trace to the recorder, which listens on 127.0.0.1 only for a target on this computer and writes the path given with .utrace added ({started.get('endpoint')}; {recorder})")
time.sleep(1)  # A second of frames in the file.
listed_recorder = {}
for attempt in range(5):  # Asked again for a few seconds: with a filter, trace_targets returns once the target answers.
    if attempt:
        time.sleep(1)
    listed, _ = call("trace_targets", {"wait_s": 1})
    listed_recorder = ((listed.get("instances") or [{}])[0]).get("recorder") or {}
    if listed_recorder.get("state") == "connected" and (listed_recorder.get("bytes_received") or 0) > 0:
        break
check(listed_recorder.get("state") == "connected" and (listed_recorder.get("bytes_received") or 0) > 0,
      f"trace_targets shows the recorder receiving ({listed_recorder})")
stopped, failed = call("trace_stop", {"auto_open": True}, timeout=300)
recorder = stopped.get("recorder") or {}
opened = stopped.get("opened") or {}
size = os.path.getsize(recorder_file) if os.path.isfile(recorder_file) else -1
check(not failed and stopped.get("destination") == "recorder" and recorder.get("state") == "complete"
      and recorder.get("ended_by") == "trace_stop" and (recorder.get("bytes_received") or 0) > 0
      and recorder.get("file_size") == recorder.get("bytes_received") == size,
      f"trace_stop waits for the recorder to close its file, which holds every byte received ({size} bytes; {recorder})")
check(opened.get("session_id") and same_path(opened.get("file"), recorder_file) and (opened.get("game_frame_count") or 0) > 0,
      f"and auto_open loads it ({opened.get('session_id')}, {opened.get('game_frame_count')} game frames; {stopped.get('open_error', '')})")
again, failed = call("trace_start", {"destination": "recorder", "path": recorder_path})
after_refusal, _ = call("trace_target_status", {})
refusal = str(again.get("error", ""))
check(failed and "exists" in refusal and after_refusal.get("is_tracing") is False,
      f"a recorder trace to an existing file is refused without truncate, and the target is not told to trace ({refusal[:100]})")
# Closed first, so that no loaded trace holds the file.
rid += 1
p.tool(rid, "call_tool", {"toolset_name": "trace-session", "tool_name": "trace_close", "arguments": {"session_id": opened.get("session_id") or ""}}, timeout=60)
# Made far larger than the next trace, so that bytes left from it would show in the size.
try:
    with open(recorder_file, "ab") as padded:
        padded.write(bytes(16 << 20))
except OSError as e:  # Still open: the stop above failed, and so does the check below.
    print(f"  could not pad {recorder_file}: {e}")
again, failed = call("trace_start", {"destination": "recorder", "path": recorder_path, "truncate": True, "channels": ["cpu"]})
time.sleep(0.5)
stopped, failed_stop = call("trace_stop", {})
recorder = stopped.get("recorder") or {}
size = os.path.getsize(recorder_file) if os.path.isfile(recorder_file) else -1
check(not failed and not failed_stop and recorder.get("state") == "complete" and 0 < size == recorder.get("bytes_received"),
      f"with truncate it overwrites the file, which then holds that trace only ({size} bytes; {recorder or str(again)[:120] + ' / ' + str(stopped)[:120]})")

section("trace_start puts a relative path under the target's Profiling folder, and trace_stop warns when it stops a paused trace")
# A name of this run's own: the start does not overwrite a file that an aborted run left behind.
relative_name = f"live_target_relative_{instance_id[:8]}"
started, failed = call("trace_start", {"destination": "file", "path": f"uimcp_live_target/{relative_name}.v2"})
endpoint = started.get("endpoint", "")
check(not failed and endpoint.replace("\\", "/").lower().endswith(f"/profiling/uimcp_live_target/{relative_name}.utrace"),
      f"the file goes under the Profiling folder, in the folder the path names, its extension made .utrace ({endpoint or str(started)[:160]})")
paused, failed_pause = call("trace_pause", {})
stopped, failed = call("trace_stop", {})
after_stop, _ = call("trace_target_status", {})
check(not failed_pause and paused.get("is_paused") is True and not failed and stopped.get("was_paused") is True
      and "paused" in stopped.get("warning", "") and after_stop.get("is_paused") is False,
      f"stopping the paused trace warns that the paused channels stay off ({stopped.get('warning', str(stopped)[:120])})")
if endpoint and os.path.isfile(endpoint):
    try:
        os.remove(endpoint)
        if not os.listdir(os.path.dirname(endpoint)):
            os.rmdir(os.path.dirname(endpoint))
    except OSError as e:  # Still open: the stop failed.
        print(f"  could not remove {endpoint}: {e}")

section("the daemon's shutdown stops a recorder trace first, so that its file is complete")
# The paused trace stopped above left its channels off: frame is turned on again, so the file has frames to show.
started, failed = call("trace_start", {"destination": "recorder", "channels": ["cpu", "frame"]})
default_file = (started.get("recorder") or {}).get("file", "")
recordings = os.path.join(state, "Recordings")
check(not failed and default_file.endswith(".utrace")
      and os.path.normcase(os.path.dirname(os.path.abspath(default_file))) == os.path.normcase(os.path.abspath(recordings)),
      f"without a path, the recorder writes to the Recordings folder of the state directory ({default_file or str(started)[:160]})")
time.sleep(1)
p.close()  # The daemon's only client: it shuts down after its grace.


def shutdown_logged():
    """The daemon's log line for the recorder trace it stopped at its shutdown."""
    lines = [line for line in daemon_log(state).splitlines() if "recorder trace" in line and os.path.basename(default_file) in line]
    return next((line for line in lines if " complete, " in line or " truncated, " in line), None)


line = wait_until(shutdown_logged, 30) and shutdown_logged()
stop_sent = any("stopping the recorder trace of instance" in log_line and os.path.basename(default_file) in log_line
                for log_line in daemon_log(state).splitlines())
check(line and " complete, " in line and stop_sent,
      f"the daemon sends the target a stop at its shutdown (stop {'sent' if stop_sent else 'not sent'}), and the file is complete ({line})")
p = Proxy(env_for(state, "live-target", grace=3))
need(p.rpc(1, "initialize", INIT, timeout=60), "a new proxy answers initialize (a new daemon)")


def listed_not_tracing():
    """Whether the new daemon lists the target, not tracing. Its first discovery requests can go unanswered."""
    listed, failed_list = call("trace_targets", {"wait_s": 5})
    instances = listed.get("instances") or []
    return not failed_list and bool(instances) and instances[0].get("is_tracing") is False


check(wait_until(listed_not_tracing, 60, 1), "the new daemon finds the target, which is no longer tracing")
reopened = tool_json(p.rpc(2, "tools/call", {"name": "trace_open", "arguments": {"file_path": default_file}}, timeout=300))
check((reopened.get("game_frame_count") or 0) > 0,
      f"and the file opens ({reopened.get('game_frame_count')} game frames; {str(reopened)[:120] if 'error' in reopened else ''})")

section("a client that is gone drops out of trace_targets, and the daemon forgets it")
target.kill()
target.wait(60)
# trace_targets lists the instances that answered within the last 30 s.
gone_rids = iter(range(900, 2000))


def listed_without_target():
    """Whether trace_targets answered, without the target: a failed call does not show it gone."""
    listed, failed = live(p, next(gone_rids), "trace_targets", {"instance_id": instance_id, "wait_s": 1})
    return not failed and isinstance(listed.get("instances"), list) and not listed["instances"]


gone = wait_until(listed_without_target, 60, 2)
check(gone, "within a minute of its exit, trace_targets answers without the target")


def forgotten():
    """Whether the daemon log says the target left. The calls run the daemon's message loop meanwhile."""
    live(p, next(gone_rids), "trace_targets", {"wait_s": 1})
    return f"instance {instance_id} left" in daemon_log(state).lower()


# The controller drops an instance whose endpoint left the bus, and the daemon forgets its status then.
check(wait_until(forgotten, 60, 2), "and the daemon forgets it once the controller has dropped it (its log says it left)")
p.close()
stop_daemons(state)

report()
