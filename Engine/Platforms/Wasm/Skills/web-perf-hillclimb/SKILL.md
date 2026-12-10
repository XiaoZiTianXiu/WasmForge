---
name: web-perf-hillclimb
description: Make an Unreal Engine 5.9 game run faster in the browser (Wasm + WebGPU) by hill climbing - measure a baseline per renderer tier at the preset players get, find what bounds the frame, try one change at a time as an arm measured against the current best in the same session, keep only what is measurably faster with no visual regression. Use when asked to raise web frame rate, fix stutter or frame pacing on the web, find why a web build is slow, compare web performance settings, or prove a web performance change. Triggers on "make it faster on the web", "web FPS is low", "why is the browser build slow", "hill-climb performance", "A/B this cvar on the web", "is this change faster".
---

# web-perf-hillclimb: a faster web build, one measured step at a time

Paths are relative to the engine root. Read `Engine/Platforms/Wasm/Docs/Performance.md` and `Debugging.md` once; this skill
is the method around them. Tools: `webrun.py` (one browser load, `result.json` v1; `Build/Tools/web/README.md`),
`scripts/hillclimb.py` in this folder (interleaved arms and paired verdicts, stdlib only), the look core
`Engine/Extras/AgentTools/look/compare.py` (numpy and Pillow). Start-up time and download size are other skills
(`web-deploy`, `unreal-trim`); here READY and memory are only guards.

**Rules.** One change per arm. Every comparison is arms measured in one session, interleaved, on the same machines: browsers,
GPU clocks and hosts drift by 20-40 % across hours, so numbers from different sessions are context, never a verdict. A feature
turned off (shadows, GI, occlusion, a pass) is information and a decision for the game's owner, not a win: measure it, report
it as a trade-off, and do not ship it as an optimisation. A web-tier scalability default that is faster with no visible change
is a legitimate result.

## 1. Set up what you measure

1. **A Development stage** of the game (`web-deploy` skill, step 3, `-clientconfig=Development`). Test and Shipping pages drop
   UE arguments from the link (`PAGE ARGS dropped`, `Docs/PageContract.md`), so arms that pass cvars or switches need
   Development (or `QueryArgs=all`). Cook the desktop tier too (`bTargetDesktopTier=True`) if players will get it.
2. **One tier per job.** Mobile forward: page query `tier=forward` (alias `mobile`); mobile deferred: `tier=deferred`;
   desktop: `tier=desktop`. The query is a request: confirm on every load from `result.json` `tier.ran` (`forward`,
   `deferred` or `desktop`, read from the RHI's `WebGPU tier:` line; not from a shader platform name, as
   `SP_WEBGPU_ES3_1` is a prefix of `SP_WEBGPU_ES3_1_DEFERRED`), or run hillclimb.py with
   `--webrun-args="--expect-tier <tier>"` (one tier per job) so a load that ran another tier fails.
3. **The preset players get.** The page picks a quality preset from its GPU check, but harness runs skip that check, so the
   engine runs at its default (Epic) unless you pass one. Pass `-WebQualityPreset=<Low|Medium|High|Epic>` in every arm (the
   desktop tier's validated level is Medium; fast GPUs get High on the mobile tier) and confirm `UE_RUN CONFIG ...
   "web_quality_preset":"<preset>","applied":true`. Keep Epic as a reference column only.
4. **A fixed view, not free play.** Frame time depends on what is on screen. Make a project fixture (`webrun.py run --fixtures
   <Project>/Build/Wasm/fixtures.json --fixture <name>`; same shape as the engine's `Engine/Extras/AgentTools/run/fixtures.json`)
   whose input steps, anchored on READY, freeze and place the camera, then wait out the settling (streaming, shader compiles,
   respawns) before the window you measure, and shoot the view after it:
   ```json
   {"fixtures": {"perf_view": {
     "about": "fixed view for frame-rate arms",
     "args": "-log {harness} {time_origin} {frame_log} {marker_log}",
     "stop_after_ready": 115, "timeout": 420, "expect": {"ready": true}, "frames": true,
     "page": ["--input-anchor", "READY", "--input",
       "3:exec=playersonly;3.2:exec=disableallscreenmessages;3.5:exec=BugItGo 4300 -250 -150 0 180 0;15:exec=BugItGo 4300 -250 -150 0 180 0;45:exec=BugItGo 4300 -250 -150 0 180 0;52:exec=BugItGo 4300 -250 -150 0 180 0;104:exec=pause;105:shot=view_a;107:shot=view_b"]}}}
   ```
   - The fixture's `args` carry **no `-dpcvars`**: a command line honours only its first `-dpcvars=`, and every arm passes its
     own (the engine's `idle` and `perf` fixtures already pass one, so do not use them for arms with cvars).
   - Use `exec=` steps (they go through the page's `window.ueExec`); typed console keys can be eaten by a loading screen.
   - Move the camera again after every event that can move it: a match start or respawn can come tens of seconds after
     READY (a large sample shooter respawned at READY+37..39 s). Check that every load's shots show the same view before you
     read any number (look at a few shots per arm); a load that measured another place is void.
   - `playersonly` freezes the world but not every animation; `pause` before the shots stills the rest, so the look check
     compares the view, not a pose.
   Measure the window after the last move (READY+58..102 s here: `hillclimb.py summarize --window 58,102`).
5. **Headed Chrome on a real GPU.** Headless pages run requestAnimationFrame at about 15 Hz, and a software adapter is not a
   number (`result.json` `browser` names the adapter). Linux GPU hosts need the Vulkan switches in `Build/Tools/web/README.md`.
6. **Uncapped frames:** add `t.MaxFPS=0` (or a fixed cap you keep in every arm) and `r.VSync=0` in the arm's `-dpcvars=`
   (Development pages add their own `-ini:` frame cap, which `-dpcvars` overrides and another `-ini:` does not).

## 2. Baseline, noise and the decision metric

1. Run the current build as two identical arms, `B0` and `B0a` (the A/A pair), at least 4 reps each:
   ```bat
   python Engine\Platforms\Wasm\Skills\web-perf-hillclimb\scripts\hillclimb.py run --out <job> --reps 4 --fixture perf_view --fixtures <fixtures.json> ^
     --arm "B0=<stage>\Wasm::-WebQualityPreset=Medium -dpcvars=t.MaxFPS=0,r.VSync=0::tier=desktop" ^
     --arm "B0a=<stage>\Wasm::-WebQualityPreset=Medium -dpcvars=t.MaxFPS=0,r.VSync=0::tier=desktop"
   python Engine\Platforms\Wasm\Skills\web-perf-hillclimb\scripts\hillclimb.py summarize <job> --ref B0 --aa B0a --window 58,102 --md <job>\hillclimb.md
   ```
   `run` interleaves the arms (rep k starts at arm k, so position effects spread over arms). On cloud hosts, run every arm on
   every host (several reps per host); `summarize` reads a fan-out's `<job>/run-<host>/runs/<arm>/<load>/` folders too and
   pairs per host.
2. **Metric: new-frame FPS** (`nf_fps` = min(engine FPS, presented FPS) from the RHI's `end drawing viewport: frame N
   submitted, M presented` lines). Engine FPS alone overstates when frames are rendered but not shown; presented alone
   overstates when the same frame is shown twice. Report p95 frame interval too if you have a trace (`webrun.py --trace`;
   traces slow the run, so take them in separate arms).
3. **The A/A spread decides your counts.** If `B0a` moves more than 3 % against `B0` (`summarize` marks the job `noisy`),
   add reps or hosts. A noisy job accepts nothing; it may still reject a candidate whose whole interval lies below the
   minimum effect (`summarize` says so). Typical on cloud GPU hosts: 10-25 % between hosts, a few % load to load on one host; pairing per host
   removes the host level. 10 % effects show with 4 hosts x 2 reps; 3-5 % effects need 8 hosts.
4. **Write the baseline down** (a `BEST.md` you keep): stage, exact arm args, metric median and range, READY, memory peaks.
   Every later job's reference arm is this row.

## 3. Find what bounds the frame

Add a profile arm (same args plus `-WebGPUStats=30 -WebGPUTimestamps=30`; keep them out of timing arms: they can cost
several ms a frame when the RHI executor is the bound) and read its console (`Docs/Debugging.md`). The RHI's
`end drawing viewport` lines (every 120 frames, in every arm) carry the waits: `executor busy`, `yield wait`,
`inflight_gpu` and `inflight_present` (the render thread held by the pacing bound), and `present to work-done` (how long the
browser takes from a present until the GPU has finished that frame):

| You see | The bound | Levers that count |
|---|---|---|
| GPU ms (`WEBGPU_GPU gpu_ms`) close to the frame time | the GPU | resolution and scalability (`r.ScreenPercentage`, shadow and GI quality), heavy passes by name in the timestamp list |
| GPU ms far below the frame time, RHI executor busy most of the frame | the command stream (the usual web case) | fewer passes, draws, dispatches, bind-group and pipeline sets, submits: counts from `WEBGPU_FRAME` |
| executor idle, `yield wait` or in-flight waits large, `present to work-done` short | presentation or pacing | `-WebGPUGpuPacingSlack=<n>`, the frame gate, the present path |
| GPU ms small, in-flight waits large AND `present to work-done` long (hundreds of ms, several frames), and a pacing-slack arm changes nothing | the browser's GPU process: it validates and encodes every command (a Chrome trace, `webrun.py --trace`, shows its main thread ~100 % busy) | cut the number of commands; indirect dispatches and per-slice passes into 3D targets are expensive per command |

Diagnostic arms that turn a feature off (for example `r.Lumen.DiffuseIndirect.Allow=0`, `r.AllowOcclusionQueries=0`) tell
you how much a feature costs; they are a ceiling, not a change.

## 4. Climb

For each candidate, cheapest first:

1. **Runtime arm** (no rebuild): a cvar or RHI switch on the arm's command line. All of an arm's cvars go in ONE
   `-dpcvars=a=1,b=2` (a second `-dpcvars=` on the line is ignored) or as `-ini:Engine:[ConsoleVariables]:<cvar>=<value>`.
   Confirm on the first load that it took effect: RHI switches log their setting (`WebGPU frame pacing: ...`), but the web
   console prints no line per cvar, so check a counter or wait it must move (the profile arm's `WEBGPU_FRAME` counts, a
   wait in the `end drawing viewport` lines, memory) or a visible change in the shots. An arm whose cvar provably did
   nothing is void, not "same".
2. **Config default** once a runtime arm wins: the game's web config (`<Project>/Platforms/Wasm/Config/` or
   `Engine/Platforms/Wasm/Config/BaseWasmEngine.ini`; desktop-tier-only values in its `[WebGPU.SM5]` section), then one
   confirmation job on a stage built with the edit.
3. **Code change:** rebuild the game module and put it in a copy of the reference stage
   (`python -I Engine\Platforms\Wasm\Build\Tools\web\update_stage_binaries.py --project <P>.uproject --stage <copy>\Wasm`); the
   reference arm runs the same route's unchanged build, so the A/B isolates the change, not the build. Build the module at the
   same engine version the stage was cooked with (a newer module on an older cook can fail with shader or bind-group errors).
   Content, shader or config changes need a full restage of both arms.

Measure each candidate as an arm next to `B0` and `B0a` in one job (keep a job at 4-6 arms), then decide:

- **Accept** when the paired change of `nf_fps` is at least +5 % with its 90 % interval above 0 (`summarize` says `better`),
  the job is not noisy, READY and memory peaks did not grow by more than 5 %, and the look check (section 5) passes. Effects
  of 3-5 %: rerun the two arms alone with more hosts before claiming them.
- A change that can touch both tiers (any RHI, renderer or shared config change) is measured on both, each in its own job;
  neither may regress beyond its A/A spread.
- An accepted change becomes the new `B0` for every later job (re-baseline; winners do not simply add up). Log rejected
  candidates with their numbers too, so nobody re-measures them.

## 5. The look check (no visual regression)

Shots at the fixed view after the window (the fixture's `shot=` steps) from at least 4 reference loads give the A/A floors;
each candidate load is compared with the reference load from the same host:

```bat
python Engine\Extras\AgentTools\look\compare.py floors --runs <B0 load> <B0a load> <B0 load> <B0a load> --out <job>\floors.json
python Engine\Extras\AgentTools\look\compare.py --ref <B0 load> --test <candidate load> --floors <job>\floors.json --out <job>\look-<arm> --sheet
```

Pass = the core's verdict in at least 2 of 3 pairs AND you looked at the sheets: no missing object, shadow, light or colour
change. A change that lowers a quality on purpose (view distance, AA method) can fail the floors while looking fine: report it
with its sheets as a visual change for the owner to decide. For changes that act at a distance or on lighting, add a second
view to the fixture.

## 6. Traps that cost runs

- Harness runs default to Epic (no GPU check): always pass `-WebQualityPreset`.
- One `-dpcvars=` per command line; the profile switches change timings; traces slow everything.
- Frame and look numbers need headed Chrome; a `tier=desktop` link on a GPU without `subgroups`, `clip-distances` and
  `texture-formats-tier2` still runs the mobile tier.
- On a host where several GPU slots share one card, FPS follows the GPU clock: pair per host, and if a verdict disagrees
  with the clocks (`nvidia-smi` samples), rerun rather than accept.
- Later loads on a host run faster (warm clocks and caches): rotate arm order (`hillclimb.py run` does) and discard a
  warm-up load per host.
- The engine's frame lines come every 120 frames: at a few FPS a 60 s window holds only a few lines; widen the window or
  run longer (`summarize` marks loads with fewer than 2 lines as failed).
- A Development load with an assertion still runs; read why a load "failed" before dropping it, and count trapped or
  crashed loads per arm separately (a change that traps more often is not faster).

## What moved a large sample game (Lyra, L_Expanse, Lumen on, NVIDIA L4, Chrome on Linux)

Desktop tier at Medium 3.6 to 12.7 new-frame FPS, mobile tier at High 19.7 to 27.5, from command-stream levers found this way:
presenting each frame once (a frame-gate fix), the canvas in the browser's preferred format, enough buffered occlusion
frames for query results to arrive in time (a project setting of 2 made every query stale), translucency lighting volume
slices drawn into one atlas pass instead of one pass per slice, and Lumen's indirect compute dispatches issued as direct
dispatches on the web (since removed: the per-dispatch cost was Linux's alone, about 9 us on Windows Chrome, and the
desktop tier no longer runs in a Linux browser). Measured and rejected there: GPU pacing slack 1-3, fewer queue submits, deduplicated pass state,
compute-pass merging, view distance, foliage, screen percentage and mobile shadow settings (all within noise).

## Report

Per tier: the preset, the stage and builds of each arm, the job's arms with median and range of `nf_fps` (and p95 interval
if traced), the paired change and verdict against the reference, the A/A spread, READY and memory guards, the look verdict
with sheet paths, and the updated best-and-rejected list. Say which changes are trade-offs for the owner to decide.
