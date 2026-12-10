# Wasm performance

## The two renderer tiers

Preview 1 has two tiers, both on the mobile renderer, each its own shader platform:

| Tier | Page id | Shader platform | Renderer | Picked for |
|---|---|---|---|---|
| Mobile forward | `forward` (alias `mobile`) | `SP_WEBGPU_ES3_1` | the mobile renderer, forward shading | phones and low-end GPUs; Firefox; any stage cooked without the deferred tier. Cooked by default. |
| Mobile deferred | `deferred` | `SP_WEBGPU_ES3_1_DEFERRED` | the mobile renderer, deferred shading (multi-pass: WebGPU has no framebuffer fetch) | desktop-class GPUs that pass the page's GPU check. Cooked by default (`bTargetMobileDeferredTier=False` cooks forward only) |

One cook serves both, and `wasm-tiers.json` tells the page which tiers were cooked. The pick: `?tier=forward|deferred`
in the link (`mobile` is an alias of `forward`), then a game's own saved choice (`localStorage ue.<project>.renderer`),
then the GPU check. Neither forces the deferred tier: the page keeps forward on a stage cooked without the deferred tier
or a device that cannot run it, and the engine falls back to forward at start-up if the device falls short. Deferred
costs more GPU time per frame than forward on the same GPU (it is multi-pass), so phones stay on forward. A game menu's
choice stands afterwards.

**The desktop tier** (`SP_WEBGPU_SM5`: the deferred renderer with GPU Scene, software Lumen, distance fields, TAA) is
experimental and not supported in this preview. It is cooked only with **Target desktop tier**
(`bTargetDesktopTier=True`, off by default), the page never picks it by itself, and it runs only with `?tier=desktop` on
a GPU with `subgroups`, `clip-distances`, `texture-formats-tier2` and `dual-source-blending`. The measurements on this page that name the desktop
tier were made on it before Preview 1's scope was set.

## Frame pacing

The RHI keeps the CPU at most a few frames ahead of the GPU (`-WebGPUGpuPacingSlack=<n>`, default 4). On cloud NVIDIA L4 hosts pacing
roughly doubled frame rate on the forward and desktop tiers against no slack (measured 2026-11-01). Measure with `t.MaxFPS=0` and `r.VSync=0`
(`-dpcvars=`), and only compare runs made in one session on one machine: browsers and hosts drift.

## Threads

The game runs on a pthread (`PROXY_TO_PTHREAD`), with a pool of Web Workers made at start
(`max(2, min(cores-4, 12))+27`; 24 on Android, 1 on iOS; a device profile's `pool=N` comes first: `PthreadPoolSize` in
WasmTargetRules.cs). Chrome stops at about 76 Workers, so the task graph creates threads on demand and oversubscribes by a
quarter (`-TaskGraphUseDynamicThreadCreation=1 -oversubscriptionratio=1.25` in the page's default `ue-args`): every queue
gets at least one standby worker for tasks that wait, at most 4 threads more, inside the pool. Threads need a cross-origin
isolated page ([Deploy.md](Deploy.md)).

When the page picks a mobile tier (forward or deferred) it starts the engine with 2 task-graph workers
(`-WebWorkerThreads=2`, wasm-compat.js), on every device; without it the engine runs `clamp(cores-4, 2, 12)`, 12 on a large
desktop. Each worker thread keeps its own task-graph and allocator state in the wasm heap: in Lyra at 64 CPUs the deferred
tier's heap top was 28-38 MB and its heap in use 32-38 MB smaller with 2 workers than with 12, at the same frame rate and
READY. (The desktop pthread pool is still sized from the core count, so its Workers stay.) Harness runs get the same cap (a
run without `?tier=` too, where the tier the RHI runs on that adapter is a mobile one: the stage has no desktop tier, or the
adapter falls short of its requirements in `wasm-tiers.json`). The desktop pick keeps the engine's count (also where the RHI
then runs a mobile tier), as does `?threads=all`; the cap follows the page's choice of tier, not tier switches named elsewhere
on the command line. A game that needs more workers names
its own `-WebWorkerThreads=` in Page Args (`ue-args`, every device class), or for desktops only in a
`<meta name="ue-args-desktop">` in the project's own copy of index.html (no project setting writes it); the page then passes
none.

## Memory

wasm64 (Memory64) with a 512 MB initial (the link's default) and a 4 GB maximum heap (`WasmTargetRules`), the `emmalloc`
allocator by default (smaller peaks than mimalloc in long runs). The page reports memory with the harness's `--mem-every`.
Memory64-lowered web builds (the default) can use a heap above 2 GB.

A navmesh's tile pool is allocated whole when the level loads: 168 bytes per tile plus a lookup table, about 0.7 MiB for
4096 tiles. Without **Fixed Tile Pool Size** the pool is the one saved with the RecastNavMesh actor, sized from the bounds
the editor registered when the level was last saved (the editor clips them to the loaded regions), and a large World
Partition level can save hundreds of thousands of tiles (303,960 tiles: 50 MiB of heap before any tile is loaded). For web
projects, turn on **Fixed Tile Pool Size** on the RecastNavMesh and set **Tile Pool Size** to what the level needs (for
example 4096), then rebuild paths and save; the fixed pool applies from the next load.

## Start-up

The boot phases are in the markers (`UE_RUN BOOT ...`). What moves them: the bytes before READY (trim, relayout, Brotli on
the wire), the wasm compile (streaming, so `application/wasm` matters), shader pipelines on first use (prewarm lists), and
the service worker's cache on the second visit. `webrun.py run --profile pair --net 50mbit` measures a cold and a warm load
on one origin.

## Shader and pipeline compiles

Browsers take WGSL source only: there is no precompiled shader or pipeline format to ship, so every player's browser
compiles at run time. The cook emits WGSL for each tier. In the browser, each shader module is parsed and validated when
it is created, and each pipeline is translated for the GPU's API (HLSL and DXIL on Windows, MSL on macOS, SPIR-V on Linux
and Android) and compiled by the GPU driver.

- **Where it costs.** The RHI creates a shader module at its first use. Chrome parses each module on its GPU process's main
  thread, which also presents the page, so a burst of new modules holds the page's frames while it lasts. Pipelines then
  compile on the browser's worker threads. Render pipelines are created asynchronously and their draws are skipped while
  they compile (`r.WebGPU.AsyncPipelines`, default 1). A compute pipeline that no prewarm made is created synchronously at
  its first dispatch. Measured on Lyra's L_Expanse, desktop tier, first visit (NVIDIA L4, Chrome on Linux): 394 modules
  (6.4 MB of WGSL) parsed in 4 s with frames held up to 3.6 s, then 351 pipelines compiled in 5.2 s.
- **Prewarm lists.** Keep a list per tier and keep the prewarm on (`Wasm.PipelinePrewarm`, default 1): the game compiles
  the running tier's list at the end of engine init, during the map load. Without its lists, the same Lyra start reached
  READY 1.6 s sooner but skipped 4,462 draws after READY and stalled for up to 3.6 s on synchronous compute pipelines;
  with them, 451 draws were skipped. To make the lists:
  1. Run each tier with `-WebGPUPipelineRecord` through the front end and the maps a player starts in. A recording run
     skips the replay, so it logs every pipeline it creates.
  2. Merge the runs' console logs:
     `python -I Engine/Platforms/Wasm/Build/Tools/web/pipeline_list.py --out <Project>/Build/Wasm/PipelinePrewarm <console.log>... [--replace]`.
     It writes `PipelinePrewarm-<shader format>.jsonl` per tier, first used first. Pipelines a run first made after READY
     go after an `{"after":"ready"}` line, and the game compiles them from its ready signal (`Wasm.PipelinePrewarmSplit`).
     A pipeline stays before that line when a use of it that could not wait (a dispatch, or a draw that writes depth or
     stencil or that a capture needs) came soon after READY: such a pipeline missing at that use is made synchronously and
     holds the page's frames. The window is 10 s on the desktop tier and off on the mobile tiers unless `--soon-window`
     sets it; the recording marks those uses and logs its ready signal for the tool.
  3. Stage as usual: UAT copies the lists loose into the project's `Content` folder, and each tier's list is fetched only
     by players on that tier (the forward and deferred tiers have separate shader formats, so separate lists).
  Re-record after changes that alter shaders: the replay counts and skips lines whose shaders are not in the build.
- **What the browser keeps.** Chrome caches compiled results per site, but the cache is small (6 MiB for all sites in a
  profile, 2 MiB on Android) and starts empty after each Chrome update, so a large game compiles on most visits. The GPU
  driver's own shader cache usually makes repeat visits faster. Firefox keeps no WebGPU cache and compiles one pipeline at a
  time. Safari relies on the system's Metal shader cache.
- **Help the caches.** Serve the game from one stable site (each site has its own cache), never from an opaque-origin or
  sandboxed frame (those get no cache), and keep each player on one tier.
