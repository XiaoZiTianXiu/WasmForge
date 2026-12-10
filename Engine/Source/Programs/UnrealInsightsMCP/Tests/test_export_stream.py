"""trace_export_stream writes the CLI's output unchanged and about as fast as the CLI: the file holds the bytes the CLI
writes for the same arguments, the result counts its bytes and records, and the pipe the server drains does not
throttle the export child (a sleep after every drain once made an 879 MB export over 10 times as slow as the CLI on
Windows and 4 times on Linux). Needs UIMCP_TEST_TRACE: a trace with CPU scopes (on the Lyra test trace the export of
the timers named *Tick* is 110 MB). It does not overwrite a trace file: the loaded trace, under any spelling of its path,
or another trace, nor a file it cannot read; a file that is no trace it overwrites. Any platform."""
import filecmp
import os
import stat
import subprocess
import time

from common import (EXE, IS_WINDOWS, SMALL_TRACE, Proxy, check, delete_at_exit, env_for, fresh_state, have_trace, info, need,
                    report, require_exe, section, skip)
from trace_writer import UINT32, UINT8_ARRAY, WIDE_STRING, TraceWriter, varint

require_exe()
if not have_trace(SMALL_TRACE):
    skip("set UIMCP_TEST_TRACE to a small trace file")

# The CLI's arguments, and the same export through the tool.
CLI_ARGS = ["-logger=CpuProfiler", "-timers=Tick"]
TOOL_ARGS = {"logger": "CpuProfiler", "timer_filter": "Tick"}

state = fresh_state("export_stream")
os.makedirs(state, 0o700, exist_ok=True)
cli_path = os.path.join(state, "cli.jsonl")
tool_path = os.path.join(state, "tool.jsonl")
delete_at_exit(cli_path)
delete_at_exit(tool_path)

section("the export is the CLI's output, with its byte and record counts")
t0 = time.monotonic()
with open(cli_path, "wb") as out:
    cli = subprocess.run([EXE, SMALL_TRACE, *CLI_ARGS], stdout=out, stderr=subprocess.DEVNULL, timeout=600)
cli_seconds = time.monotonic() - t0
cli_bytes = os.path.getsize(cli_path)
need(cli.returncode == 0 and cli_bytes > 0, f"the CLI export ran (exit {cli.returncode}, {cli_bytes} bytes)")

p = Proxy(env_for(state, "export-stream"), mode_args=())
opened = p.tool_result(1, "trace_open", {"file_path": SMALL_TRACE}, timeout=300)
need(isinstance(opened, dict) and opened.get("status") == "ok", f"the trace opened ({str(opened)[:120]})")
t0 = time.monotonic()
result = p.tool_result(2, "call_tool", {"toolset_name": "trace-export", "tool_name": "trace_export_stream",
                                        "arguments": {**TOOL_ARGS, "output_path": tool_path}}, timeout=900)
tool_seconds = time.monotonic() - t0
need(isinstance(result, dict) and result.get("status") == "ok", f"trace_export_stream succeeded ({str(result)[:160]})")
tool_bytes = os.path.getsize(tool_path) if os.path.exists(tool_path) else -1
with open(tool_path, "rb") as f:
    lines = sum(chunk.count(b"\n") for chunk in iter(lambda: f.read(1 << 24), b""))
check(tool_bytes == cli_bytes and filecmp.cmp(cli_path, tool_path, shallow=False),
      f"the file holds exactly the CLI's output ({tool_bytes} and {cli_bytes} bytes)")
check(result.get("bytes_written") == tool_bytes and result.get("record_count") == lines,
      f"bytes_written and record_count are the file's ({result.get('bytes_written')} bytes, {result.get('record_count')} records; "
      f"the file has {tool_bytes} bytes in {lines} lines)")

section("the export runs about as fast as the CLI")
# The tool's child does the CLI's work and writes into a pipe instead of a file; a throttled drain shows on any export
# large enough to fill the pipe many times over.
if cli_bytes >= 10_000_000:
    check(tool_seconds <= 2 * cli_seconds + 3,
          f"the tool took at most twice the CLI's time, plus 3 s ({tool_seconds:.1f} s; the CLI {cli_seconds:.1f} s, "
          f"{cli_bytes / 1e6:.0f} MB)")
else:
    info(f"skipped: the speed check; the export is only {cli_bytes / 1e6:.1f} MB")

section("trace_export_stream does not overwrite a trace file: the loaded trace, under any spelling of its path, or another")


def write_scope_trace(path):
    """A trace with one CPU scope. These traces, not UIMCP_TEST_TRACE: a build without the check truncates the file."""
    with TraceWriter(path) as trace:
        trace.declare("CpuProfiler", "EventSpec", [("Id", UINT32), ("Name", WIDE_STRING)])
        trace.declare("CpuProfiler", "EventBatchV3", [("Data", UINT8_ARRAY)])
        trace.event("CpuProfiler", "EventSpec", Id=1, Name="SynthTick")
        trace.event("CpuProfiler", "EventBatchV3", Data=varint((trace.cycle(1.0) << 2) | 1) + varint(1 << 1)
                    + varint(trace.cycle(1.5) << 2))


def file_bytes(path):
    with open(path, "rb") as f:
        return f.read()


loaded_trace = os.path.join(state, "loaded.utrace")
other_trace = os.path.join(state, "other.utrace")
write_scope_trace(loaded_trace)
write_scope_trace(other_trace)
os.makedirs(os.path.join(state, "sub"), exist_ok=True)
opened = p.tool_result(3, "trace_open", {"file_path": loaded_trace}, timeout=300)
need(isinstance(opened, dict) and opened.get("status") == "ok", f"a synthetic trace opened ({str(opened)[:120]})")
targets = [(loaded_trace, "the loaded trace"),
           (os.path.join(state, "sub", "..", "loaded.utrace"), "the loaded trace, through sub/.."),
           (other_trace, "another trace, not loaded")]
# Another case of the file name: the loaded trace on a file system that ignores case (Windows, and macOS by default),
# a new file on one that does not.
case_variant = os.path.join(state, "LOADED.utrace")
case_insensitive = os.path.exists(case_variant)
if case_insensitive:
    targets.insert(2, (case_variant, "the loaded trace, in upper case"))
for rid, (target, what) in enumerate(targets, start=4):
    before = file_bytes(target)
    refused = p.tool(rid, "call_tool", {"toolset_name": "trace-export", "tool_name": "trace_export_stream",
                                        "arguments": {"output_path": target}}, timeout=300)
    error = (refused or {}).get("error") or {}
    check(error.get("code") == -32602 and "is a trace file" in str(error.get("message")) and file_bytes(target) == before,
          f"output_path naming {what} is invalid params, and the file is unchanged ({str(refused)[:200]})")
earlier_export = os.path.join(state, "earlier.jsonl")
delete_at_exit(earlier_export)
with open(earlier_export, "wb") as f:
    f.write(b"an earlier export\n" * 4096)  # longer than the export: a file not emptied first would keep its tail
result = p.tool_result(10, "call_tool", {"toolset_name": "trace-export", "tool_name": "trace_export_stream",
                                         "arguments": {"output_path": earlier_export}}, timeout=300)
check(isinstance(result, dict) and result.get("status") == "ok" and b"SynthTick" in file_bytes(earlier_export)
      and b"an earlier export" not in file_bytes(earlier_export)
      and os.path.getsize(earlier_export) == result.get("bytes_written"),
      f"a file that is no trace, an earlier and longer export, is overwritten and holds the export alone "
      f"({os.path.getsize(earlier_export)} bytes; {str(result)[:160]})")

if not case_insensitive:
    before = file_bytes(loaded_trace)
    delete_at_exit(case_variant)
    result = p.tool_result(11, "call_tool", {"toolset_name": "trace-export", "tool_name": "trace_export_stream",
                                             "arguments": {"output_path": case_variant}}, timeout=300)
    check(isinstance(result, dict) and result.get("status") == "ok" and os.path.exists(case_variant)
          and b"SynthTick" in file_bytes(case_variant) and file_bytes(loaded_trace) == before,
          f"on a file system that tells case apart, output_path naming the loaded trace in upper case is a new file, "
          f"written, and the loaded trace is unchanged ({str(result)[:160]})")

# A trace the server cannot read could be overwritten unseen: it is refused too. Windows denies the user reading its data
# (icacls), other systems leave the owner only the write permission; skipped where the user still reads it (root).
unreadable = os.path.join(state, "unreadable.utrace")
write_scope_trace(unreadable)
unreadable_bytes = file_bytes(unreadable)
user = os.environ.get("USERDOMAIN", "") + "\\" + os.environ.get("USERNAME", "")


def set_readable(readable):
    if IS_WINDOWS:
        args = ["/remove:d", user] if readable else ["/deny", user + ":(RD)"]
        subprocess.run(["icacls", unreadable, *args], capture_output=True, check=True)
    else:
        os.chmod(unreadable, stat.S_IRUSR | stat.S_IWUSR if readable else stat.S_IWUSR)


set_readable(False)
try:
    try:
        file_bytes(unreadable)
        made_unreadable = False
    except PermissionError:
        made_unreadable = True
    if made_unreadable:
        refused = p.tool(12, "call_tool", {"toolset_name": "trace-export", "tool_name": "trace_export_stream",
                                           "arguments": {"output_path": unreadable}}, timeout=300)
finally:
    set_readable(True)
if made_unreadable:
    error = (refused or {}).get("error") or {}
    check(error.get("code") == -32602 and file_bytes(unreadable) == unreadable_bytes,
          f"output_path naming a trace the server cannot read is invalid params, and the file is unchanged "
          f"({str(refused)[:200]})")
else:
    info("skipped: the unreadable trace; this user reads a file without the read permission")
p.close()

report()
