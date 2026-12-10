# Debugging an Wasm build

## Where the log goes

- **The browser console** (F12): the engine's log in Development, the page's lines, and the run markers
  `UE_RUN BOOT <phase> <ms>` (`page`, `wasm_compiled`, `runtime_ready`, `engine_preinit`, `engine_init`, `map_loaded`,
  `first_frame`, `ready`), `UE_RUN READY`, `UE_RUN DONE <code>`, `UE_RUN ERROR <json>`. They are printed in Shipping too.
- **Page events** on `window`: `ue-progress`, `ue-first-frame`, `ue-ready`, `ue-error`, `ue-exit`
  ([PageContract.md](PageContract.md)).
- **The harness** loads a stage in Chrome, keeps the console, the markers, the frame log and screenshots, and writes
  `result.json`:

```bat
python Engine\Platforms\Wasm\Build\Tools\web\webrun.py run --stage <stage>\Wasm --fixture boot --out <dir>
python Engine\Platforms\Wasm\Build\Tools\web\webrun.py run --stage <stage>\Wasm --fixture idle --out <dir>   :: frame times
```

Fixtures: `boot`, `idle`, `perf`, `soak`, `page`, `reload`, `smoke` (`Engine/Extras/AgentTools/run/fixtures.json`; a project
adds its own with `--fixtures <file>`, including scripted input steps: keys, mouse, screenshots).

## Game arguments

Development pages take UE switches from the link: `index.html?args=-WebGPUStats=60%20-dpcvars=t.MaxFPS=0`. The page puts
them after the project's own (`ue-args`); a first token naming a map loads that map. Frames are limited to the display's rate
when the game's settings set no limit; `-dpcvars=t.MaxFPS=0` runs uncapped (PageContract.md, Frame rate).

## Crash stacks and symbols

Development links keep no wasm name section, so a stack shows function indexes. Either link with names (the UBT switch for
profiling functions in the game's target) or symbolize afterwards with the symbol map from `<stage>-Debug` (every configuration
links one). Crash reports (the page's uploads, their `CrashContext.runtime-xml`) work the same way: [CrashReporting.md](CrashReporting.md).

```bat
python Engine\Platforms\Wasm\Build\Tools\deploy\symbolize.py --symbols <stage>-Debug\<Project>\Binaries\Wasm\<Game>.js.symbols stack.txt
```

## WebGPU

| Switch | What |
|---|---|
| `-WebGPUStats=<frames>` | draw, pipeline and bind-group counts and executor time every N frames |
| `-WebGPUTraceFrame=<frame>` / `-WebGPUTraceDump=` | one frame's command trace |
| `-WebGPUPipelineLog`, `-WebGPUPipelineTimes`, `-WebGPUSyncPipelines` | pipeline creation (first-use hitches) |
| `-WebGPUGPUTime`, `-WebGPUTimestamps=<frames>` | GPU timings (timestamp queries where the browser allows). The GPU frame time itself (stat unit's GPU Time, the GPU profiler's frame time, dynamic resolution's input) is measured on every tier where the adapter has `timestamp-query` while `r.WebGPU.GPUFrameTime` is 1 (the default outside Shipping; Shipping defaults to 0, and 0 turns it off unless `-WebGPUGPUTime` or dynamic resolution asks for it); it does not depend on the engine's `RQT_AbsoluteTime` queries, which stay CPU time on the mobile tiers so the SM5-only GPU benchmark does not draw there. Every N frames a `WEBGPU_GPU` line gives `gpu_ms`, the GPU's busy time per frame (the time covered by the frame's usable passes: a begin other than 0 and an end after it), and the 16 passes with the longest begin-to-end times. The `WEBGPU_SPANS` line after it gives, for the same frames, `span_ms` (the sum of the passes' begin-to-end times, the value published before the union; a pass whose begin was not written counts its end there) and `overlap_ms` (the part of `gpu_ms` that lies before the latest pass end kept for the last closed frame that had a usable pass; a frame keeps at most 8,192 usable passes, and one with more is untimed: it is left out of `gpu_ms`, `span_ms` and `overlap_ms`). `gpu_ms` and `span_ms` agree where passes run one after another and every begin was written; `span_ms` is above `gpu_ms` where spans overlap or a begin was not written. A pass that begins no later than the first pass of the frame before (a begin timestamp that does not advance: an Intel Arc A770 in Chrome and Edge, UE-413256) leaves its frame untimed; after 3 such frames in a row the RHI logs `the begin-of-pass timestamp does not advance` once and from then on times each pass from the end timestamp before it in its submission (an empty anchor pass opens each timed submission), for `gpu_ms` and the published GPU frame time. `-WebGPUTestStuckBeginTimestamp` (not Shipping) makes every begin read the first begin read back, to test that |
| `-WebGPUMobileDeferred` / `-WebGPUNoMobileDeferred` | ask for the deferred tier (`SP_WEBGPU_ES3_1_DEFERRED`) or force the forward tier (`SP_WEBGPU_ES3_1`); the page's `?tier=deferred|forward` (or `mobile`) does the same before load. The deferred tier is not forced: the page keeps forward on a stage cooked without the deferred tier, and the RHI logs why and runs forward if the device falls short |
| `-WebGPUSM5` / `-WebGPUNoSM5` | ask for or refuse the experimental desktop tier (`SP_WEBGPU_SM5`, not part of this preview; the page's `?tier=desktop`). It runs only on a stage cooked with `bTargetDesktopTier=True` and a GPU with `subgroups`, `clip-distances` and `texture-formats-tier2`; otherwise the RHI logs `-WebGPUSM5: the device lacks ...` and runs a preview tier. In a Linux browser the desktop tier runs only with `-WebGPUSM5` itself (the link's `?args=` on a Development stage: `?tier=desktop&args=-WebGPUSM5`), not with `?tier=desktop` or the project setting alone, and `-WebGPUNoSM5` wins over it there (the page's mobile pick holds) |
| `-WebGPUNoGpuPacing`, `-WebGPUGpuPacingSlack=<n>` | frame pacing (default slack 4) |
| `-WebGPUDumpTexture=`, `-WebGPUDumpBuffer=` | read a resource back |

`chrome://gpu` shows whether WebGPU is on and which adapter it uses. Shader errors print the WGSL and Tint's message.

## Unreal Insights

Development and Debug builds stream Unreal Trace to a trace server, as desktop builds do. A page cannot open TCP, so the trace
goes over a WebSocket to the relay, which connects to the trace server's recorder port (1981):

```bat
Engine\Binaries\Win64\UnrealTraceServer.exe fork
python -I Engine\Platforms\Wasm\Build\Tools\web\ws_relay.py --tcp-port 1981
```

Then add `-tracehost=127.0.0.1 -trace=cpu,gpu,frame,log,bookmark` to the game's arguments (`?args=`). The address is the
trace server's as the relay sees it (an IPv4 address); the relay is `-WebRelay=host:port`, by default the page's host on port
8889, the same one the datagram sockets use. The session shows up in Unreal Insights' session browser. `-tracefile=<path>`
writes the trace to the browser's file system instead. The GPU track has frames but no per-pass scopes yet; per-pass GPU
times are in `-WebGPUTimestamps=` (above). Shipping builds have no trace. The harness does all of this with
`webrun.py run --insights` (the stream lands in the load's `session.utrace.gz`).

## Native first

Most engine problems reproduce in a Win64 build of the same project; a crash in game code is faster to find there. Web-only
problems (threads, memory, loading, WebGPU) are what the switches above are for.
