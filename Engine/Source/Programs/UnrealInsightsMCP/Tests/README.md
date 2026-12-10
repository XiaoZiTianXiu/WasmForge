# UnrealInsightsMCP tests

Scripts that test the UnrealInsightsMCP executable from the outside, the way MCP clients and the CLI use it: the
single-process stdio server, the stdio proxy and per-user daemon (`-mcp-proxy`), and the command line. Any developer
or AI agent should be able to run all of them, or a subset, from this file.

Keep this folder up to date: when a change to UnrealInsightsMCP adds or changes behaviour, add or update the test
that covers it, register it in `run_tests.py`, and update the tables below in the same change.

## Quick start

```
cd Engine/Restricted/NotForLicensees/Source/Programs/UnrealInsightsMCP/Private/Tests
python run_tests.py                      # tier "quick": no trace files needed, about 2 minutes
python run_tests.py --tier standard      # quick + standard: needs UIMCP_TEST_TRACE; UIMCP_TEST_GPU_TRACE is optional
python run_tests.py --tier full          # everything: also needs UIMCP_TEST_MEMORY_TRACE
python run_tests.py test_auth.py         # one script of this folder (or several); ./x.py or a path: as given
python run_tests.py --list               # the tests, their tier and what they need; pass a test with arguments
                                         # in quotes, as listed: python run_tests.py "test_cancel.py --single-process"
python run_tests.py --timeout 300        # stop and fail a script that runs longer (default 1800 s)
```

A script can also run on its own: `python -B test_auth.py` (`-B` keeps `__pycache__` out of the source tree;
`run_tests.py` does that itself). It prints `PASS` / `FAIL` lines per check and ends with `ALL PASSED` or `FAILURES:`.

## Requirements

- **The executable**, built from the same source:
  - Windows: `Engine\Build\BatchFiles\Build.bat UnrealInsightsMCP Win64 Development`
  - Linux (cross-compiled from Windows, or natively): `... Build.bat UnrealInsightsMCP Linux Development`
  - The tests use `Engine/Restricted/NotForLicensees/Binaries/<Win64|Linux|Mac>/UnrealInsightsMCP[.exe]`, found from
    this folder. `UIMCP_TEST_EXE` overrides it.
- **Python 3.9 or later**, standard library only. On Windows the scripts also call `tasklist` and `powershell`.
- **Trace files** (optional; the tests or sections that need them are skipped without them):
  - `UIMCP_TEST_TRACE`: a small trace (tens of MB) with CPU and region events, for example a Lyra automation trace. Loaded, it must add at least 200 MB to the server's resident memory, which the memory-cap section of `test_session_registry.py` checks (a 65 MB file adds about 1 GB). It must have no GPU events for the no-GPU-data section, so it must be captured without the gpu channel: a `-nullrhi` run with `-trace=default`, as automation runs often are, still has a GPU queue, the null RHI's.
  - `UIMCP_TEST_MEMORY_TRACE`: a large trace (about 1 GB) with memory events (`-trace=memory,...`), so that memory
    queries and `trace_open` run for seconds and can be cancelled or interrupted.
  - `UIMCP_TEST_GPU_TRACE`: a trace with GPU events (`-trace=gpu,frame,cpu`), tens of MB, for example a few seconds
    of a client capture, from a real RHI: a `-nullrhi` run has a GPU queue but no GPU work, and `test_gpu_data.py`
    fails on it. Optional in the standard tier: without it, gpu analysis tests are skipped.
  - `UIMCP_TEST_LOADTIME_TRACE`: a trace captured with the loadtime channel (asset-loading requests), for
    `test_asset_load_requests.py`; ideally one in which some requests never finished (a tail capture, or a trace that
    ended while loading), since the check of their order is skipped without them.
  - `UIMCP_TEST_ASSET_MEMORY_TRACE`: a trace with memory events and Asset metadata
    (`-trace=default,memory,assetmetadata,metadata`), for `test_memory_by_package.py`.
  - `UIMCP_TEST_LIVE_TARGET`: not a trace but the command line of an engine process to trace live, for
    `test_live_target.py`, for example `"<root>\Samples\Games\Lyra\Binaries\Win64\LyraEditor.exe" "<root>\Samples\Games\Lyra\Lyra.uproject" -game -nullrhi`.
    The script adds `-messaging`, a new `-InstanceId`, `-trace=default` and `-tracetailmb=64`, and kills the process at the end.
- **Memory:** `test_unread_cap.py` makes the daemon hold about 1.2 GB.

| Variable | Default | Purpose |
|---|---|---|
| `UIMCP_TEST_EXE` | the build output (above) | The executable under test |
| `UIMCP_TEST_TRACE` | none | Small trace with CPU and region events, adding at least 200 MB to the server when loaded, (with no GPU events for the no-GPU-data tests, skipped otherwise: captured without the gpu channel, since a `-nullrhi` run has the null RHI's GPU queue) |
| `UIMCP_TEST_MEMORY_TRACE` | none | About 1 GB trace with memory events |
| `UIMCP_TEST_GPU_TRACE` | none | Trace with GPU events from a real RHI (not `-nullrhi`, which sends no GPU work) |
| `UIMCP_TEST_LOADTIME_TRACE` | none | Trace with asset-loading requests (the loadtime channel), ideally some that never finished |
| `UIMCP_TEST_ASSET_MEMORY_TRACE` | none | Trace with memory events and Asset metadata (the assetmetadata and metadata channels) |
| `UIMCP_TEST_LIVE_TARGET` | none | Command line of an engine process (an editor in `-game` mode, or a game) that the live-target script launches and traces |
| `UIMCP_TEST_STATE_ROOT` | `<temp>/uimcp_tests` on Windows, `<temp>/uimcp_tests-<uid>` on Linux and Mac | Root of the tests' state directories, and of the logs of `run_tests.py`. On Linux and Mac it must belong to the user, and the tests make it private (0700) |

A relative path in these variables is taken from the directory that `run_tests.py`, or a script run on its own, is
started in.

## Isolation

The tests never touch the server of a real MCP client:

- Each test points `UNREAL_INSIGHTS_MCP_STATE_DIR` at a state directory of its own under `UIMCP_TEST_STATE_ROOT`,
  with a short idle grace (usually 3 s), so it starts its own daemons, which exit soon after the test.
- The server processes get no inherited `UNREAL_INSIGHTS_MCP_*`, `CLAUDE_CODE_SESSION_ID` or `CLAUDE_PROJECT_DIR`.
  Shells started from Claude Code inherit `CLAUDE_CODE_SESSION_ID`; a server started with it would share the calling
  conversation's trace session. `run_tests.py` removes both, and every script sets the conversation key itself.
- The tests only stop processes they started. `run_tests.py` runs each script on Windows in a job object of its
  own, and elsewhere in a session of its own, and cleanup identifies a server by its pid and its start time. A script
  that cannot be put in a job object runs without one, and a note under its result says so: the processes it starts
  are then not stopped with it.

On Windows the build cannot replace an executable that a running MCP client uses (link error 9001). Rename the
running executable aside (`UnrealInsightsMCP.exe` to `UnrealInsightsMCP.exe.old`), build, and delete the old file
once the clients reconnect with `/mcp`.

## Tiers

| Tier | Needs | Time (Windows) | Scripts |
|---|---|---|---|
| quick | the executable | about 2 min | `test_cli_usage`, `test_auth`, `test_connection_limits`, `test_daemon_handover`, `test_stalled_client`, `test_log_rotation`, `test_performance`, `test_orphan` (Windows), `test_state_dir_privacy`, `test_state_dir_existing` and `test_posix_signals` (Linux, Mac) |
| standard | `UIMCP_TEST_TRACE` (`UIMCP_TEST_MEMORY_TRACE` for one section, `UIMCP_TEST_LOADTIME_TRACE` for one script, `UIMCP_TEST_GPU_TRACE` for the GPU sections; `UIMCP_TEST_TRACE` with no GPU events for the no-GPU-data section) | about 3.5 min more | `test_requests`, `test_proxy_daemon`, `test_session_tools`, `test_session_registry`, `test_tool_fixes`, `test_asset_load_requests`, `test_export_stream`, `test_live_tools`, `test_gpu_data`, `test_gpu_tools` |
| full | `UIMCP_TEST_MEMORY_TRACE` (`UIMCP_TEST_ASSET_MEMORY_TRACE` and `UIMCP_TEST_LIVE_TARGET` for one script each), about 1.5 GB of free memory | about 6 min more, 2.5 min for `test_memory_by_package`, and the target's start-up for `test_live_target` | `test_unread_cap`, `test_cancel`, `test_cancel --single-process`, `test_memory_by_package`, `test_live_target` |

Run at least the quick tier before shelving a change to UnrealInsightsMCP, and the full tier before submitting a
change to the server, the proxy, the daemon or the protocol code.

## The tests

| Script | Platforms | What it checks |
|---|---|---|
| `test_cli_usage.py` | all | Mode selection by the first argument; `-help` and the usage of every mode; exit codes of wrong mode arguments and of `-help` or `-version` with other arguments (1), and of the CLI (2 for a missing trace); `-abslog=<file>`: the single-process server writes the engine log to the file, and `-abslog` before `-mcp-daemon` is removed before the mode is chosen, and the daemon writes and closes the file too |
| `test_proxy_daemon.py` | all (section H as a launcher per platform) | Proxy and daemon end to end: piped batch order and exit code, `initialize` answered by the proxy (also with no daemon reachable), conversation and workspace keys; daemon lifecycle, its grace bounded on both sides, the 10 s startup grace of a daemon no proxy connects to; cold and warm start, one daemon for several proxies, memory; per-conversation trace sessions, two clients of one conversation at once, reconnect within the grace, expiry after it; eager and tool-search proxies on one daemon, and what each may call; hello rejections; a daemon killed during `trace_open`; an orphaned proxy with stdin still open, and why it exits; the single-process server; grace 0, oversized hello, a stale state file whose port the proxy never tries, one whose pid lives and whose port never answers (one hello timeout, then the new daemon), a daemon that cannot write its state file (exit 1); the CLI next to the server modes |
| `test_session_tools.py` | all | The trace-session toolset (`trace_close`, `server_info`): the tool inventory in both tool modes (the eager list is `trace_open` and the tools of every toolset, not a fixed count); every `server_info` field, against `initialize`, the executable and the daemon's state file; `-version` prints the same, and is an error with other arguments; `trace_close` with and without a trace, in the single-process server and in the daemon, where it closes only the caller's trace; the memory of a closed trace, or of a conversation's trace freed after its grace, goes back to the OS |
| `test_session_registry.py` | all | The session registry: `trace_open` returns a `session_id` and leaves the earlier traces loaded; `trace_sessions` lists them, with the current one; a `session_id` names the trace a tool works on, also for a tool with a closed parameter set, and an unknown one is an error; `trace_close` frees one trace by id; `trace_compare_frames` compares two traces by timer name; two conversations of one workspace share the loaded traces, each with its own current trace, and another workspace sees them only with `all_workspaces`; the only loaded trace serves a conversation without a current one and becomes its current trace once a tool has worked on it (not after `server_info`, the meta tools or a call rejected as invalid params), and several make it an error that names them; the session caps, by count and by resident memory (absolute, or a percentage of the physical memory), free the least recently used trace that no connected conversation has as its current one, before a trace loads and again once its memory counts, and never for a file that does not exist, is not a trace, or ends inside or with its trace header (an error too); a trace with a header and no complete event (cut inside its first packet's header or inside its first event) is an error that leaves no session, as is one with an unknown transport version, which names the analysis engine's error; a trace with an event of an unknown uid between two scopes loads the first, with the engine's warning, at which it stops, and one with bytes after its events loads them, with the engine's warning that data was left; and the first 4 MB of `UIMCP_TEST_TRACE` load; a trace nobody holds goes after the grace, unless calls keep naming it, with `session_id` or as the trace range B of a compare comes from |
| `test_gpu_data.py` | all | The GPU data of `trace_open` with `include_gpu`: `trace_gpu_queues` lists the queues, with some work or wait; the analyzer's per-queue `NumDraws` counters reach `trace_counter_values`, with samples for each queue with work; no `warnings` key in the `trace_open` answer for good GPU data; `include_gpu` and `has_gpu_data` true in the `trace_open` answer. Values are compared within one run, not with fixed counts. Skipped without `UIMCP_TEST_GPU_TRACE`; fails on a `-nullrhi` trace, which has no GPU work, and says so |
| `test_gpu_tools.py` | all | The trace-gpu toolset (`trace_gpu_queues`, `trace_gpu_frame_summary`, `trace_gpu_overview`): the registry, the toolset text and the parameters; the answer keys and distributions; the per-queue values of the tools against each other; adjacent windows add up, and windows outside the GPU data are clamped to it; the budget counts and the worst frames; the overview's keys and capabilities, its queues and frame values equal to the other two tools, its warnings, and its GPU counter names, which `trace_counter_values` finds; -32602 for bad or unknown arguments, and argument names in any case; the errors with no trace, without `include_gpu` and with no GPU data, where the overview answers `gpu_data` `"none"` instead. Values are compared within one run, not with fixed counts. Without `UIMCP_TEST_GPU_TRACE`, only the registry, no-trace and no-GPU-data (`UIMCP_TEST_TRACE`) sections run |
| `test_tool_fixes.py` | all | Fixes to the existing tools found by the full-tool sweep: a malformed argument is a protocol error with no trace loaded; `trace_open` counts frames per type; `trace_frame_details` and `trace_compare_frames` reject negative, inverted and out-of-range frames instead of clamping them, take integers only, and echo the frames they used; `frame_type` must be `game` or `render` in the four frame tools; `trace_regions` caps and sorts its list (`top_n`, `sort_by`) and summarizes per name (`group_by_name`), and checks its arguments by type, whatever the case of their names, with finite window times only; `hitch_threshold_ms` must be a finite number above 0; `avg_fps` has two decimals, like `trace_overview`; the log tools take `veryverbose`, reject an unknown verbosity, label a message without a category alike, filter by a category label and report the microsecond times of the CLI's log records; the six net tools give one no-net-data message |
| `test_asset_load_requests.py` | all | `trace_asset_load_requests` on a trace with the loadtime channel: strict JSON, a request that never finished has `duration_ms` -1 and `unterminated` true and sorts last by duration (a trace without such requests skips that check), a finished request ends within the trace, the window selects the requests in flight within it, `packages[]` only with `max_packages_per_request` |
| `test_export_stream.py` | all | `trace_export_stream` writes the CLI's output unchanged: the same bytes as the CLI for the same arguments (the CPU scopes of the timers named *Tick*), with the file's byte and record counts, in at most twice the CLI's time plus 3 s, so a drain of the child's pipe that throttles the export fails; it does not overwrite a trace file: an `output_path` naming the loaded trace (by its path, through `sub/..`, or in upper case where the file system ignores case), another trace, or a trace the server cannot read is invalid params and leaves the file unchanged; a file that is no trace is overwritten, and where the file system tells case apart the loaded trace's name in upper case is a new file |
| `test_cancel.py` | all | `notifications/cancelled` for running and queued requests, string ids (case and type), the `trace_export_stream` child and its partial file, a hello welcomed while a long request runs, cancels of another client that never reach this one's requests, idle CPU, exit at EOF, and a server that works through the uncancelled memory queries (CPU time at least 0.8 of their run time) instead of waiting between their results. Run once through the proxy and once with `--single-process`, which checks how a cancel arrives there and leaves the growth, export and other-client cancels to the proxy run (once a cancel has arrived, the server code is the same); skipped if the trace's queries end too soon to cancel |
| `test_memory_by_package.py` | all | `trace_memory_by_package` on a trace with Asset metadata: at one time every package, with its bytes and allocation count, is the CLI's (`-logger=MemoryPackages -rule=aAf`), less its N/A group of allocations without Asset metadata; `top_n` keeps the largest packages, in order; `package_filter` is a case-sensitive substring; the lifetime and sampled range passes give the same series and peaks, each sample is the single-time result at its time, and `group_by` `mount` adds up each mount's packages |
| `test_live_tools.py` | all | The `trace-live` toolset without a target: the daemon hosts MessageBus (messaging starts on the first live call and logs to the daemon log) and leaves on its grace afterwards; `describe_toolset` lists the nine live tools; they wait as long as asked (`trace_stop` with `auto_open` and a `store_port` too); their arguments are checked by JSON type in both server modes (`inf` and `nan` too; `trace_start` needs a `destination` (`file`, `host` or `recorder`) and takes only that destination's arguments, a relative recorder path cannot lead out of the `Recordings` folder, a path cannot hold a NUL or a DEL, and on Windows a recorder path cannot be drive-relative; a control tool's `wait_s` must be above 0; `open_options` must name `trace_open`'s options, with their types; `store_port` must be a port number, and goes with `auto_open`, which its errors say); `trace_start` to the recorder for an instance that does not answer creates no file; the single-process server and a daemon with `UNREAL_INSIGHTS_MCP_ENABLE_MESSAGING=0` refuse them; the daemon log says recording a target on another computer is off, and on with `UNREAL_INSIGHTS_MCP_ALLOW_REMOTE_RECORDING=1`; the idle daemon holds under 150 MB |
| `test_live_target.py` | all | The `trace-live` tools against the process `UIMCP_TEST_LIVE_TARGET` starts, launched as an agent would launch it (`-messaging`, a pinned `-InstanceId`, `-trace=default`, a 64 MB tail): `trace_targets` finds it by instance id and by process id, with its session details; `trace_target_status` reports its tail, channels and presets; `trace_start` traces it to a file, with the channels it turned on, and refuses a second start; `trace_channels`, `trace_pause` (a second pause sends nothing, and without a trace it is refused), `trace_resume` and `trace_bookmark` act on that trace; `trace_stop` ends it, turns channels off and loads the file (`auto_open`); `trace_start` to a trace server (a TCP listener of the script) sends the trace there, and `trace_stop` ends the connection, its `auto_open` saying that no trace store has the trace, and with `store_port` that no store answers on that port; `trace_stop`'s `auto_open` finds a trace sent to the UnrealTraceServer on this computer (the one the target's engine starts as it starts; skipped when no store answers on 127.0.0.1:1989) in its store, waits for the server to close the file and loads it, and the script then deletes that trace from the store; `trace_start` to the MCP recorder has the target send its trace to the daemon, which listens on 127.0.0.1 only for a target on this computer and writes the trace to the path given, `trace_targets` shows the recorder receiving, `trace_stop` waits for the recorder to close the file (complete: every byte received in it) and loads it, a start to an existing file without `truncate` is refused before the target is told anything, and with `truncate` the file, first made far larger, is overwritten and holds that trace only; a relative path goes under the target's Profiling folder, and stopping a paused trace warns that its paused channels stay off; without a path, the recorder writes to the `Recordings` folder of the state directory, and the daemon's shutdown sends the target a stop first, so the recorder's file is complete and opens; once it is gone it drops out of the list, and the daemon forgets it once the controller drops it. Needs UDP multicast between the processes |
| `test_requests.py` | all | A response to a closed stdout is reported (single process); conversation keys match exactly, case included; a request id that is neither a string nor a number gets one response, the daemon's |
| `test_auth.py` | all | Exact token match; the welcome carries the daemon token, matched exactly, and the proxy rejects a listener without it; hellos over 64 KB; a hello that never ends is closed after the daemon's 10 s limit; a welcome that never ends, fast (64 KB limit) or slowly (the proxy's 10 s limit) |
| `test_connection_limits.py` | all | Connections without a valid hello (made during the grace) don't keep the daemon alive; at most 16 wait for their hello (the oldest is closed), and a proxy still gets in; a client's requests queued behind a long one (`trace_targets` for 5 s) are bounded: past 256, or past 16 MB of lines counted in UTF-8 bytes, a request gets a -32000 error at once and a line that is not JSON the parse error, and requests are queued again once the queue drains; a request line over 4 MB ends that client's connection, with the proxy's error for its request, and the daemon still answers another proxy; the single-process server queues all 300 pings sent behind `trace_open` (with `UIMCP_TEST_TRACE`) |
| `test_daemon_handover.py` | all (matters on Windows) | A new daemon waits for the lock of a daemon that is shutting down; the state file is replaced while a proxy holds the old one open |
| `test_stalled_client.py` | all | A client that stops reading, with its socket full, doesn't delay the other clients of the same daemon |
| `test_unread_cap.py` | all | A client that never reads is dropped once its unread responses pass 1 GB (the daemon holds 900 to 1600 MB, where measurable), the daemon survives that, and still exits on its grace |
| `test_log_rotation.py` | all | A daemon that lost the start race leaves the log alone; a daemon of another build that rotates it keeps the running daemon writing to `daemon.log` |
| `test_performance.py` | all (CPU times on Windows, Linux) | Round trips through the proxy (median under 5 ms) and idle CPU of the proxy and the daemon (under 0.2 s in 10 s) |
| `test_orphan.py` | Windows | A proxy whose parent exited before it started exits |
| `test_state_dir_privacy.py` | Linux, Mac | A state directory that another user owns is refused, by the proxy and by the daemon (skipped as root); a state file others could write is ignored |
| `test_state_dir_existing.py` | Linux, Mac | A missing state directory is created private (0700); an existing one that others can open is refused, by the proxy and by the daemon, and keeps its mode; a new one that the umask leaves without the user's own access is refused too |
| `test_posix_signals.py` | Linux, Mac | State file 0600 and state directory 0700; SIGTERM stops the daemon while a client that never reads is connected, and the daemon removes its state file |

Many checks reproduce a bug that was fixed, and fail on a build without the fix; the script docstrings and section
titles name the behaviour.

## Results

- Exit code of each script: 0 passed, 1 failed (also when there is no executable), 77 skipped (wrong platform, or a
  trace file not configured). Without the executable, `run_tests.py` exits with 1 before it runs any script.
- `run_tests.py` prints one line per script, the failed checks of failed scripts (or how the script ended, if it
  failed before any check), the sections a script skipped (for want of a trace file, say), and a summary. A script
  that runs longer than `--timeout` is stopped with the processes it started, and fails; the last lines of its log
  show where it was. Ctrl+C (and on Linux and Mac also SIGTERM and SIGHUP) stops the running script the same way, and
  ends the run with exit code 130; a signal that `run_tests.py` inherited as ignored stays ignored, so a run started
  with `nohup` outlives its terminal. After every script, also one that crashed or was
  stopped, `run_tests.py` kills what the script registered with `kill_at_exit`, stops the daemons of its `fresh_state`
  directories, and deletes what it registered with `delete_at_exit`. A script whose `run_tests.py` is gone (killed
  outright) cleans up and exits by itself; on Windows its job object ends it with what it started, and the next run of
  that script deletes the files it registered. Run one `run_tests.py` at a time for an executable and a state root:
  two runs clear each other's state directories and logs, and stop each other's daemons. The
  default timeout, 1800 s, is a backstop for a script that hangs: the longest script normally
  takes about 3 minutes, and a script that is slow rather than hung (a slow machine, a larger trace) needs a larger
  `--timeout`. The full output of each script is in `<UIMCP_TEST_STATE_ROOT>/logs/<script>.log` (`<script>_2.log` for
  the second run of a script with the same name). Daemon logs are in each test's state directory
  (`<UIMCP_TEST_STATE_ROOT>/<test>/daemon.log`).
- An unexpected error in a script still ends with a FAIL line and the summary, and the script's proxies are closed.
- Timing checks have margins for slow machines, and measure relative to a cold start where it varies (under WSL a
  daemon's cold start from `/mnt/d` takes about 3 s, against 0.35 s on Windows).

## Linux under WSL

The Linux build can be tested on Windows with WSL (for example the `Ubuntu` distribution), from this same folder:

```
wsl.exe -d Ubuntu -- bash -c 'cd /mnt/<drive>/<workspace>/Engine/Restricted/NotForLicensees/Source/Programs/UnrealInsightsMCP/Private/Tests && UIMCP_TEST_TRACE=/mnt/c/path/small.utrace UIMCP_TEST_MEMORY_TRACE=/mnt/e/path/memory.utrace python3 run_tests.py --tier full'
```

- WSL may clear `/tmp` between `wsl.exe` calls; set `UIMCP_TEST_STATE_ROOT=$HOME/uimcp_tests` to keep the logs.
- `wsl.exe -- cmd` runs `cmd` through the login shell, which expands `$?` and other variables before the inner
  `bash -c` sees them. Check exit codes from Python or inside a script, not with `echo $?` in the command line.
- From Git Bash, prefix the command with `MSYS_NO_PATHCONV=1` so the `/mnt/...` paths are passed unchanged.

## Checks outside this folder

- **Builds:** Win64 and Linux Development, also with `-DisableAdaptiveUnity` once, which compiles the module as one
  unity file and catches name collisions between anonymous namespaces of different files.
- **ue-utrace-tools plugin tests** (a separate repository, pytest): `test_mcp_integration.py`,
  `test_registration_modes.py` and `test_tracequery_integration.py` start the executable with no arguments and check
  the tool inventory and the CLI. From the plugin folder:

  ```
  UNREAL_INSIGHTS_MCP_EXE=<executable> UNREAL_INSIGHTS_MCP_STATE_DIR=<scratch dir> UNREAL_INSIGHTS_MCP_IDLE_SHUTDOWN_S=5 pytest tests/integration -q
  ```

  Unset `CLAUDE_CODE_SESSION_ID` and `CLAUDE_PROJECT_DIR` first when running from Claude Code. Most tests skip
  because the plugin does not ship its fixture traces.
- **Live under Claude Code** (manual), with `"args": ["-mcp-proxy"]` in the plugin's server configuration:
  1. Open a trace with the MCP tools; run `/mcp` reconnect; `trace_session_info` still shows the trace, and
     `daemon.log` in the per-user state directory (`%LOCALAPPDATA%\UnrealInsightsMCP`, `~/.config/Epic/UnrealInsightsMCP`)
     shows the new proxy connecting to the same daemon.
  2. Two Claude Code sessions share one daemon; each keeps its own trace.
  3. After `/exit` in every session, the daemon exits when its grace (30 s by default) expires.

## Adding or changing a test

- Use `common.py`: `fresh_state(name)` for a state directory of the test's own (a unique name), `env_for(...)` for a
  server's environment, `Proxy` for an MCP client, `check`, `section` and `report` for the output, `skip` and
  `require_platform` / `require_exe` / `have_trace` for what the test needs.
- When later checks depend on something (a daemon started, a ping answered, a state file), get it with `need(...)`,
  `need_daemon_state(state)` or `fatal(...)`: they fail the test with a reason instead of letting it crash or pass
  without testing anything. Give every wait a timeout (`run_exe`, `Proxy.rpc`, `wait_until`, `readline`), and parse a
  server's stdout with `json_lines`, which keeps the lines that are not JSON for a check.
- Leave nothing running: close proxies (also done at exit), stop the daemons a test started with `stop_daemons` (only
  on the test's own state directories; those of `fresh_state` directories are also stopped at exit, and by
  `run_tests.py` after a script that did not get there), register a process that nothing else would end (a suspended
  daemon) with `kill_at_exit`, and a file the test leaves outside its state directory with `delete_at_exit`. Kill a
  server that did not exit with `kill_server(pid, started)`, where `started` is its `process_start_time(pid)` from when
  the test knew it, and send a server a signal (Linux, Mac) with `signal_server(pid, started, sig)`, not `os.kill`.
  Both act only on the UnrealInsightsMCP process that started then, so neither a planted state file nor a pid that
  went to another process (also a server of a real MCP client) makes them hit anything else. For
  a dead pid in a planted state file, use `exited_pid()`, not a fixed number. Find a server's child processes with
  `processes_with(argument, parent)`: a real MCP client's server runs the same command lines.
- Check what a test relies on before the checks that need it: that a daemon answered (a proxy without one answers
  with an error of its own), that a client that never reads has responses waiting (`has_unread`), that a fake
  listener got the proxy's hello. A section that cannot run on this setup prints a line that starts with
  `skipped:` (`info("skipped: ...")`), which `run_tests.py` shows; a script none of whose main checks could run calls
  `skip`. Where a measurement (memory, threads, CPU times) is read only on some platforms, a missing value fails on
  those and prints a `skipped:` line on the others.
- Measure durations and deadlines with `time.monotonic()`: the wall clock can be stepped (WSL resyncs it after the
  host sleeps).
- A test of a fix should fail on a build without the fix. Say in its docstring or section title what it checks. Check
  the result itself, with bounds on both sides where it matters: "an answer arrived" does not test that it was fast.
- Register the script in `TESTS` in `run_tests.py` with its tier, and add it to the tables above.
- Measure times relative to something measured in the same run where they depend on the machine.
