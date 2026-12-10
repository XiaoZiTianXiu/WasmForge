# The run core (UE 5.9, `Engine/Extras/AgentTools/run`)

Platform-neutral pieces every UE run harness shares: one marker contract, one `result.json` v1, one
fixture table, a native runner and a scoreboard. The web harness (`Engine/Platforms/Wasm/Build/Tools/web`) imports these;
native runs use them directly. Python 3.10+, standard library only (`psutil` optional for memory samples).

| File | What |
|---|---|
| `markers.py` | the marker contract (`UE_RUN BOOT/READY/DONE/CONFIG/ERROR/<WORD>`, the legacy aliases, the exit-code taxonomy); `python markers.py` is its self-test |
| `result_v1.py` | builds `result.json` v1 from a run folder (console.log, frame log, marker file, mem.jsonl, load.json, the engine's result file); `--write` upgrades a folder |
| `fixtures.py`, `fixtures.json` | the engine's generic fixtures (boot, idle, perf, soak, page, smoke) and the switch placeholders; a project file overrides by key |
| `native_run.py` | one native run (game, client, program) to `result.json` v1: hidden window, crash dialogs off, stdout stamped, stall/fatal/timeout stops, memory samples, minidump pickup; `selftest` runs `fake_game.py` through every path |
| `fake_game.py` | a stand-in executable that prints the markers (the self-test) |
| `scoreboard.py` | an append-only ledger of passing results and the Markdown page generated from it |

```bat
python Engine\Extras\AgentTools\run\markers.py
python Engine\Extras\AgentTools\run\native_run.py selftest
python Engine\Extras\AgentTools\run\native_run.py run --exe <Project>\Binaries\Win64\<Target>.exe --fixture boot --out <dir> [--rhi null]
python Engine\Extras\AgentTools\run\scoreboard.py --dir <folder> add <run dir>
```

GPU RHIs (`--rhi d3d12|d3d11|es31|vulkan|webgpu`) render off-screen unless `--windowed`. On a shared machine they go through
that machine's GPU gate, if it has one.
