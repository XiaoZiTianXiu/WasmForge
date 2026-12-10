# The web test harness (UE 5.9, `Engine/Platforms/Wasm/Build/Tools/web`)

One command measures any staged Wasm build in Chrome and writes `result.json` v1: the same tool on a desk, on a build
machine and on cloud GPU hosts. A UAT `WebTest` command runs it, and the agent tools wrap it. Team scripts import these
files; they do not fork them.

| File | What |
|---|---|
| `webrun.py` | one measurement: serve the stage, drive Chrome, read OPFS back, write `result.json` v1 (`run`, `stage-program`, `stamp`, `verify`, `upgrade`, `fixtures`) |
| `fault_createbuffer.js` | test only, never staged: an init script (`webrun.py run --init-script fault_createbuffer.js`) that makes the page's `GPUDevice.createBuffer` throw for one buffer, picked by the page's query `failCreateBuffer=size:<bytes>,usage:<bits>,nth:<k>` (any of them), plus `mapped:0|1` (default 1), `oddsize:0|1` (the size one byte smaller before the throw, a caller's bug) and `kind:range|type|operation|invalidstate|invalidstatewords|string|object` (default range: a RangeError; then a TypeError, an OperationError or InvalidStateError DOMException, the plain string "out of memory", an object that is not an Error; most texts name memory); any other key refuses to arm; prints `FAULT createBuffer injected ...` (WebGPUHello's `-FailCreateBufferTest=<case> -FailCreateBufferVia=page`) |
| `fault_mapasync.js` | test only, never staged: an init script that makes one answer of the page's WebGPU device unexpected: `failMapAsync=nth:<k>,count:<n>,name:<Name>,value:<error|string>,text:<memory|plain>` (the k-th `GPUBuffer.mapAsync` and the n-1 after it reject with that DOMException, or with a plain string) and `failPopScope=nth:<k>,text:<memory|plain>` (the k-th `popErrorScope` resolves with an error of an unknown class); `text:memory` (the default) injects a text in the page's out-of-memory words, `text:plain` one without them, for a path where the engine prints the browser's text; prints `FAULT <call> injected ...` |
| `fault_stuckbegin.js` | test only, never staged: an init script (`run_page.py --init-script fault_stuckbegin.js`) that makes every beginning-of-pass timestamp the page reads back read the first one read back (the Intel Arc A770's begin timestamp that does not advance, UE-411822 / UE-413256; the RHI's `-WebGPUTestStuckBeginTimestamp`), following `timestampWrites.beginningOfPassWriteIndex` through `resolveQuerySet` and `copyBufferToBuffer` to the mapped buffer; end timestamps are left alone. The page's query: `stuckBegin=0` off, `stuckBegin=zero` every begin reads 0, `wallExtraMs=<ms>` makes `onSubmittedWorkDone` resolve that much later (the A770's wall-time overhead); prints `FAULT stuckbegin armed ...`. Shows the GPU check's `WEB_GPU_CHECK` timer `timestamp (end to end)` |
| `fault_gpucall.js` | test only, never staged: an init script (`webrun.py run --init-script fault_gpucall.js`) that makes one call of the page's WebGPU objects throw on the browser main thread, picked by the page's query `failGpuCall=call:<Interface>.<method>,nth:<k>,after:<ms>,kind:<kind>` (`kind`: range (default), type, operation, invalidstate, string, object; `short`: a `GPUBuffer.getMappedRange` that returns 4 bytes less than asked; `atcreation:1` counts only buffers created mapped at creation); prints `FAULT gpucall injected ...`. The web RHI must stop on such an exception (UE-414229: `Fatal error: WebGPU: a JavaScript exception escaped a WebGPU call on the browser main thread: <exception>`, then the page's error card) |
| `fault_shortmap.js` | test only, never staged: an init script (`run_page.py --init-script fault_shortmap.js`) that gives one buffer created mapped at creation a mapping shorter than the buffer, as WebKit can under GPU-process memory pressure (UE-416157), picked by the page's query `failMappedRange=nth:<k>,after:<ms>,usage:<bits>,minsize:<bytes>,kind:short|empty` (the k-th such create at or after <ms>, of exactly that usage, at least that size; `short`: the mapping holds the buffer's bytes less the last 4, `empty`: none); any other key refuses to arm; prints `FAULT shortmap injected ...` and `FAULT shortmap short ...`. The web RHI must end such a write at the platform's out-of-memory stop (`WebGPU: the browser mapped <n> of <m> bytes ...`, then `Ran out of memory allocating <m> bytes`), not on an escaped RangeError (usage 4 = COPY_SRC, the RHI's staging upload) |
| `gpucall_throw_test.py` | the UE-414229 regression test: a staged WebGPUHello (`stage-program`) run once per exception kind with `fault_gpucall.js`; passes when each run ends on the RHI's stop line naming the exception (not on a timeout, a pass, or run_page.py's own trap stop); exit 1 on a failure |
| `fault_gpuoom.js` | test only, never staged: an init script that makes a WebGPU device report out of memory as a browser does for an allocation it cannot make: `failGpuOom=call:<texture|buffer>,nth:<k>,burst:<n>` sends, in a later task, `burst` uncapturederror events with a GPUOutOfMemoryError to the device that made the k-th createTexture (or createBuffer not mapped at creation), the page's or the engine's own (-WebGPUNoPageDevice); prints `FAULT gpuoom injected ...` |
| `run_page.py` | drives one page with Playwright: markers, input steps, screenshots, memory samples, traces, OPFS reads, a hard watchdog; `--disable-cache` turns the browser's cache off through CDP (as HAR recordings do); a renderer crash ends the run as an abort (exit code 3) |
| `run_page.py` | drives one page with Playwright: markers, input steps, screenshots, memory samples, traces, OPFS reads, a hard watchdog; `--disable-cache` turns the browser's cache off through CDP (as HAR recordings do); a renderer crash ends the run as an abort (exit code 3); the run's earliest end (a DONE or an abort at the page's time of the line, a crash, a stop instant, a `stop=1` step's due time) decides it: it timed out (124) only when the deadline came before that end, and no input step starts after it; a watchdog (timeout + 60 s) that finds the run ended before its deadline reads it as a hang (126, `stalled: the harness hung after the run ended (...)`); one writer (the run, the watchdog or Ctrl+C) writes `console.log` and `result.json`; Ctrl+C ends the run's Chrome and exits 130 (124 when the run had already timed out) |
| `serve.py` | the stage server: COOP/COEP/CORP, single byte ranges, `.br` with Content-Encoding, `--net` shaping, a byte log, the responses in flight (`/__ue/inflight`); HTTPS with a certificate you supply (`--tls-cert <pem> --tls-key <pem>`, for LAN and phone tests: a page opened from another device needs a secure context) |
| `load_report.py` | bytes sent before READY and in total, per file, from the server's byte log |
| `prewarm_pack.py` | the page's WebGPU prewarm pack (`WebGPUPrewarm-<shader format>.json`) from captures of a staged build (`?prewarm=capture`, `webrun.py run --pull logs/webgpu-capture.json <dest>`): the shader modules, layouts and pipelines the engine made before ready, those the RHI cannot wait for first; copy it to `<Project>/Build/Wasm/PipelinePrewarm/` and UAT stages it (`pack`, `stamp`, `selftest`) |
| `stage_lock.py` | the stage's lock, `<stage>.lock` beside the folder: UAT's stage, package, `-archive` and `-deploy` steps (a command with `-archive` also for the folder it copies the stage into) (and the run step while it packages the stage it serves), `prewarm_pack.py install` (and `make`, for its whole run) and `update_stage_binaries.py` hold it while they work on a stage, so one works on it at a time; a second waits a few seconds for it, then is refused (the tools exit 3), and a lock goes with its process |
| `host_calib.py` | a 15 s host speed probe for cloud web jobs (speed tiers the container cannot see) |
| `regress_gate.py` | the look and performance regression gate: a reference and a candidate build measured interleaved (loadpair and the `look` fixture), judged against a project's stored floors (boot and frame medians, bytes before READY, health counters, look inside the A/A spread); `evaluate`, `floors`, `local` (this machine's Chrome), `selftest`; for automation sets (EngineTest) `tests-floors` and `tests-evaluate` gate per test and tier (a floor-passing test that stops passing, or fewer tests run than the floor's A/A spread allows, fails; A/A-flaky tests are listed, not gated); exit 1 on a regression |
| `selftest/` | a fake stage and `selftest.py`: the whole chain in headless Chrome with `--disable-gpu`, no engine; `tls_selftest.py`: serve.py over HTTPS with a throwaway certificate from the local `openssl` (argument checks only without it); `mime_selftest.py`: serve.py's Content-Type for SVG, icon, GIF, WebP and font files, no browser; `encoding_selftest.py`: serve.py's Brotli negotiation (Accept-Encoding tokens, q-values, a refusal before `*`, ranges and stale `.br` files), no browser, also run by `selftest.py`; `serve_access_selftest.py`: what serve.py serves and refuses in a stage, with the kill switch (`{"sw": "off"}`) on and off, no browser; `ws_relay_selftest.py`: the relay's UDP and TCP legs and its refusals, no browser; `run_end_selftest.py`: how `run_page.py` ends a run (timeouts against the run's earliest end, no step after it, a hang after it, one writer of the last files, Ctrl+C) on a fake page (`run_end/`) whose main thread it makes busy or hang, Chrome without the engine; `inflight_selftest.py`: the bounded requests of the settle wait and of serve.py's probes (cut short, slow, redirected, not the counts), the page's ignored -ini: in Shipping, and `stage-program`, no browser |
| `requirements.txt` | Python 3.10+, Playwright 1.64.1 (Chrome itself is the installed Google Chrome) |

The platform-neutral core is `Engine/Extras/AgentTools/run/` (native runs use it too): `markers.py` (the marker contract),
`result_v1.py` (result.json v1), `fixtures.py` + `fixtures.json` (the run fixtures), `native_run.py`, `scoreboard.py`. The web
scripts find it there, or in `../run` inside a job bundle, or through `UE_RUN_CORE`.

## Commands

```bat
:: one boot of a staged build (headed Chrome, off-screen), 300 Mbit/s 20 ms (the default profile)
python Engine\Platforms\Wasm\Build\Tools\web\webrun.py run --stage <stage>\Wasm --fixture boot --out <dir>
:: cold then warm on one origin (the service worker's cache), at 50 Mbit/s
python ...\webrun.py run --stage <stage>\Wasm --fixture boot --profile pair --net 50mbit --out <dir>
:: frames after READY; a project's own fixtures
python ...\webrun.py run --stage <stage>\Wasm --fixture idle --out <dir>
python ...\webrun.py run --stage <stage>\Wasm --fixtures <Project>\Build\Wasm\fixtures.json --fixture <name> --out <dir>
:: the web platform's own fixtures (web_fixtures.json): "rotate", a phone turned to landscape during start-up; exit 3 when
:: the canvas's drawing buffer does not follow its CSS size
python ...\webrun.py run --stage <stage>\Wasm --fixtures Engine\Platforms\Wasm\Build\Tools\web\web_fixtures.json --fixture rotate --out <dir>
:: the Wasm test programs (WasmSmoke, WasmRuntimeTest, WebGPUHello): build one; UAT stages only projects
Engine\Build\BatchFiles\Build.bat WasmSmoke Wasm Development
:: WasmSmoke and WasmRuntimeTest (bNodeSmoke links) also run in Node: one line per check, then WEBSMOKE / RUNTIMETEST PASS,
:: or FAIL <check> (UE_NODE names node.exe, e.g. the emsdk's; Node skips the fetch-backed file check)
python Engine\Extras\AgentTools\run\native_run.py run --exe Engine\Platforms\Wasm\Binaries\Wasm\WasmSmoke.js --fixture smoke --out <dir>
:: WasmSmokeHighHeap (Node only): the same checks with every address above 2 GB (a lowered Memory64 link), plus its own
:: high-heap checks and a scan of its own glue (the emscripten and engine JavaScript this Core-only program links, not a
:: game's); build and run it after an emsdk update
Engine\Build\BatchFiles\Build.bat WasmSmokeHighHeap Wasm Development
python Engine\Extras\AgentTools\run\native_run.py run --exe Engine\Platforms\Wasm\Binaries\Wasm\WasmSmokeHighHeap.js --fixture smoke --out <dir>
:: in Chrome: copy the program next to a page that starts it (and the fetch-backed test file), then run it; the same
:: verdict lines, WEBGPUHELLO too (--config Test or Shipping stages UBT's <Program>-Wasm-<Config> build)
python ...\webrun.py stage-program --program WasmSmoke --out <program stage>
python ...\webrun.py run --stage <program stage> --fixture smoke --out <dir>
:: the stage's identity (uploads are checked against it)
python ...\webrun.py stamp --stage <stage>\Wasm --tree <tree> --config Development
python ...\webrun.py verify --stage <copy of the stage>
:: the self-test (no engine, no GPU)
python ...\selftest\selftest.py
```

Exit code: 0 when every measured load passed, else the failing load's `exit_code`; 2 for a setup error of the tool, or
when `run_page.py` refused the load (its exit 2, e.g. an argument it does not take): that load has no `result.json`, and
`webrun.json` carries `run_page.py`'s message (`setup_error`, `run_page_stderr`). A load whose result cannot be built
fails with `run_page.py`'s exit code (else 1) and the error as a reason (`result_error`), not a traceback.

## Fixtures

`fixtures.json` (run core) holds the engine's generic fixtures: `boot` (to READY, then 10 s), `idle` (60 s after READY),
`perf` (10 s warm-up, 30 s measured), `soak` (30 minutes, memory every 10 s), `page` (no engine markers; ended by
`--stop-on <regex>`), `smoke` (the Wasm test programs). A project file of the same shape adds fixtures or overrides keys
(map, args, expect, timeout, opfs, page arguments). Placeholders in `args` expand from the `switches` block:

| Placeholder | Switch (UE ignores a switch it does not read) |
|---|---|
| `{harness}` | `-UERunHarness`: print markers to stdout too natively (Wasm always prints the UE_RUN lines) |
| `{time_origin}` | `-UERunTimeOrigin=<epoch ms>`: the run's origin for the markers' `<ms>` fields; native_run.py passes the launch time, on the web the page passes its navigation start (the web harness drops it) |
| `{frame_log}` | `-UERunFrameLog=<path>` (a native-runner output; Wasm ignores it): the frame log (`/<Project>/Saved/Web/framelog.csv` on the web, OPFS) |
| `{marker_log}` | `-UERunMarkerLog=<path>` (native output): every marker appended to a file (for runs whose console is lost) |
| `{exit_after_ready:<s>}` | `-UERunExitAfterReady=<s>`: `UE_RUN DONE 0` and exit s seconds after READY (the WasmPage bridge honours it) |
| `{result_file}` | `-ResultFile=<path>`: the engine's in-process result file, merged into `process_result` |

Until the engine reads those switches the run ends by the harness's own rules: `stop_after_ready` (seconds after the first
READY marker: the run ends as "stopped", which is not a failure), `stop_after` (seconds after the page load) or the timeout.

## Markers

Console lines, anywhere in a line: `UE_RUN BOOT <phase> <ms>` (page, wasm_compiled, runtime_ready, engine_preinit,
engine_init, map_loaded, first_frame, ready), `UE_RUN READY [<ms>]`, `UE_RUN DONE <code>`, `UE_RUN CONFIG <json>`,
`UE_RUN ERROR <json|text>`, and `UE_RUN <WORD> ...` for a project's own events. Any marker may end with ` t=<ms>` (the
process's clock since the run's origin: navigation start on the web, process start natively). For one release the harness
also reads older spellings (`UE_BOOT`, `HARNESS EXIT`, `HARNESS READY`, `LOADING_READY`, `LOADTIME <name> <ms>`) and says so in `warnings`. Page lines: `HARNESS ABORT`,
`HARNESS SHOT <name>`, `WEBGPU ERROR`, `WEBSMOKE PASS|FAIL`, `WEBGPUHELLO PASS|FAIL`.

Exit codes: 0 ok, 1 error, 3 fatal or crash, 124 timeout, 125 no progress, 126 hang, 130 killed.

## result.json v1

Read `pass`, `reasons`, `exit_code` and `config` before any number. Sections: `machine`, `browser` (Chrome's full version
and the WebGPU adapter: a number counts only on a hardware adapter), `display_hz`, `build` (stage, wasm sha1, the stamp),
`run` (fixture, profile, net, cpus, headed, UE args, url), `config` (`UE_RUN CONFIG`), `tier` (the renderer tier from the
web RHI's `WebGPU tier:` line: `asked`, `ran`, `shader_platform`, `reason`; null without the line), `world`, `markers_s` (boot phases,
`ready`, `done`, the page's LOADTIME marks, first time of each event; seconds since the origin), `ue_markers` (every marker),
`frames_v1` (from the frame log: p50/p95/p99/max, share over 2x the median, per-thread p50s), `counters` (WebGPU errors,
device lost, aborts, UE_RUN ERROR, page_switches_ignored, ensures, missing content, stub hits, smoke verdicts), `render_waits` (the WebGPU RHI's
end-drawing lines), `crash`, `memory`, `bytes` (before READY and in total, from the server's byte log), `process_result`.

`pass` is false, with `reasons`, on: a timeout; a non-zero `UE_RUN DONE`; no `UE_RUN DONE` unless the harness stopped the run
on time; an abort or wasm trap; `UE_RUN ERROR` (except an ignored `-ini:` when the only `-ini:` on the build's own command
line is the frame cap that older pages passed, `-ini:Engine:[ConsoleVariables]:t.MaxFPS=<display rate>`: Shipping builds
of non-Server targets report it (builds without the UE-411285 fix did in every Test and Shipping build), and it is counted in `page_switches_ignored` with a warning; current pages leave the display rate to the engine); WebGPU errors; device lost; stub hits; a smoke FAIL; and what the fixture
expects (`ready`, `boot`, `smoke`, `map`, `markers`, `max_missing`); with `--expect-tier forward|mobile|deferred|desktop`
(off by default), also when another tier ran or no tier line was printed.

## Measurement rules

- Frame and pacing numbers need headed Chrome: a headless page runs requestAnimationFrame at about 15 Hz. Headed runs open
  off-screen (`--window-position=-32000,-32000`); `--on-screen` shows the window.
- Shape the network at the server (`--net`), not with DevTools: DevTools throttling misses the service worker's fetches.
- Warm means the same origin after the cold load settled (`--profile pair` keeps one port, and the cold load waits until
  serve.py has no response in flight (`/__ue/inflight`) and neither its byte log nor the service worker's lines have
  changed for 5 s).
- Compare arms only within one job and one host class; cloud hosts drift about 40 % across hours.
- Mouse look (pointer lock): `--input` steps `click=<x>,<y>` (a CDP click: it can take the lock), `mouse=<dx>,<dy>[,<n>]`
  (n mousemove events with exact movementX/Y: under Xvfb, Chrome computes a locked CDP move's movement against its own cursor
  warps) and `unlock=1` (the page ends the lock, as the browser does on Escape, which a CDP key press does not); read the view
  between them with `exec=` steps. Run such pages headed with `--on-screen` (under Xvfb nothing shows): with the default
  off-screen window the page stopped answering once it took the lock (Linux, Xvfb; likely Chrome warping the cursor to the
  window's centre, off the screen) (UE-415874).
- Headless WebGPU on Linux GPU hosts needs `--enable-features=Vulkan --use-angle=vulkan --use-vulkan=native
  --disable-vulkan-surface` (set them through `PROBE_CHROME_FEATURES` and `PROBE_CHROME_ARGS`).
