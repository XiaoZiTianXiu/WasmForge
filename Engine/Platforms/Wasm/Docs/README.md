# Wasm (WebAssembly + WebGPU) in UE 5.9

The Wasm platform builds a project into a web page: a `.wasm` game (emscripten, wasm64 with threads), a WebGPU renderer with
two tiers, and a page that loads, caches and starts it. This folder is the user guide; the pages below go deeper.

**What this preview supports.**

- **Two renderer tiers, both on the mobile renderer, each its own shader platform:** mobile forward (`SP_WEBGPU_ES3_1`,
  for phones and low-end GPUs) and mobile deferred (`SP_WEBGPU_ES3_1_DEFERRED`, for desktop-class GPUs). Both are cooked
  by default; the page picks deferred on desktop-class GPUs and forward elsewhere (phones). A project sets
  `bTargetMobileDeferredTier=False` to cook the forward tier only.
- **The desktop tier is experimental and not part of this preview:** `SP_WEBGPU_SM5` (the deferred renderer, and with it
  Lumen on the web) stays in the engine behind `bTargetDesktopTier`, off by default.
- **An engine with the web libraries, and an agent:** shipping a game on the web in this preview takes an
  agent (an LLM coding assistant) doing the work with the skills this platform ships (`Skills/web-deploy`, the trim
  skill). The web needs an engine that has the web libraries: the installed (Launcher) build from this preview on (it
  ships the Wasm prebuilt libraries and headers), or a source build. A content-only (Blueprint-only) project needs no
  C++ class: it runs the engine's UnrealGame for the web. Every project needs emscripten installed, content-only
  projects included.

| Page | What it covers |
|---|---|
| [GettingStarted.md](GettingStarted.md) | start here: the tiers, setup, building, running locally, fast iteration, hosting, multiplayer and troubleshooting, step by step |
| [README.md](README.md) | install, build, cook, package, run, deploy, debug: the whole path in one page |
| [Shipping.md](Shipping.md) | Development vs Shipping, what gets staged, the debug folder, download size |
| [Deploy.md](Deploy.md) | putting a stage on a static host: headers, Brotli, COOP/COEP, the service worker, `-deploy` |
| [Debugging.md](Debugging.md) | logs, markers, symbols, WebGPU traces, the harness |
| [CrashReporting.md](CrashReporting.md) | crash reports: setting an endpoint, the upload format, consent and what a report carries, symbolizing, testing |
| [Performance.md](Performance.md) | frame pacing, threads, the two renderer tiers, start-up time |
| [SupportMatrix.md](SupportMatrix.md) | browsers, GPUs, operating systems, phones |
| [Networking.md](Networking.md) | HTTP, sockets, multiplayer, cross-origin rules |
| [Troubleshooting.md](Troubleshooting.md) | known traps of the web platform, by symptom |
| [PageContract.md](PageContract.md) | the page's settings, query parameters, events, console lines and hooks |
| [THIRD-PARTY.md](THIRD-PARTY.md) | third-party code in the web kit and its licences |

Agents: the `web-deploy` skill (`Engine/Platforms/Wasm/Skills/web-deploy/SKILL.md`) is this guide as steps, with scripts.
Download size has its own skill: `Engine/Extras/AgentTools/Skills/unreal-trim/SKILL.md`.

## 1. Install

- **Engine:** UE 5.9 with the web libraries (Windows host): the installed (Launcher) build from this preview on, or a
  source build with `Engine/Platforms/Wasm`.
- **An agent:** an LLM coding assistant that reads this guide and follows the `web-deploy` skill. This preview's web path
  is written for an agent doing the work, with a person reviewing.
- **emscripten 6.0.10** for every project, content-only projects included (`Config/Wasm_SDK.json`; no other version is
  accepted). Clone emsdk and run `emsdk install 6.0.10`,
  then either `emsdk activate 6.0.10 --permanent` (on Windows: writes `EMSDK` to your user environment; simplest if it is your only
  emsdk) or `emsdk activate 6.0.10` with `WASM_EMSDK_ROOT` set to that folder (if `EMSDK` names another emscripten version
  for other projects). If you use AutoSDK: sync `$(UE_SDKS_ROOT)/Host<OS>/Wasm/6.0.10` and leave `WASM_EMSDK_ROOT` and
  `EMSDK` unset. Restart the editor and what you start it from (it reads the variables at start); on Mac and Linux, start the editor from a terminal that ran `source ./emsdk_env.sh` (or exported `WASM_EMSDK_ROOT`).
  UBT and the editor look in
  this order: `WASM_EMSDK_ROOT`, `EMSDK`, then AutoSDK; the first one set wins
  ([GettingStarted.md](GettingStarted.md#install-emscripten), section 2).
- **A browser with WebGPU:** desktop Chrome or Edge (see [SupportMatrix.md](SupportMatrix.md)).
- **Python 3** for the tools under `Build/Tools` (the engine's own `Engine/Binaries/ThirdParty/Python3/3.13/Win64/python.exe` works;
  the harness also needs Playwright, `Build/Tools/web/requirements.txt`).

## 2. Make a project that runs on the web

Any project can target Wasm, from the installed build or a source build. A content-only (Blueprint-only) project runs the
engine's UnrealGame (UAT stages its `.js` and `.wasm` in `<Project>/Binaries/Wasm`; an installed engine needs it prebuilt
in `Engine/Binaries/Wasm`), or a temporary target UnrealBuildTool builds for it when it enables a code plugin the engine
does not enable by default. In the editor: **Project Settings >
Platforms > Wasm** holds every web option (section `/Script/WasmTargetPlatform.WasmTargetSettings`, saved in
`Platforms/Wasm/Config/WasmEngine.ini`; `Config/DefaultEngine.ini` is read under it): page title, start mode, key hint, branding, compatibility rules, the renderer tiers, Brotli
quality, container compression. UAT writes them into the staged page.

Headless (scripts, agents), a new project from a stock template, made the way the New Project dialog does it (template
files, its shared content packs, the new-project settings: Substrate and Lumen on). A C++ template (TP_ThirdPerson,
TP_FirstPerson, TP_TopDown, ...) gives a code project, the route for a web game: build its `<Name>Editor Win64 Development`
and `<Name>` game targets (or let `BuildCookRun -build` do it) before cooking. A Blueprint template (TP_BlankBP,
TP_ThirdPersonBP) gives a content-only project, which packages as it is:

```bat
python Engine\Platforms\Wasm\Skills\web-deploy\scripts\new_template_project.py --template TP_ThirdPerson --out D:\Work\MyWebGame --web-ready
```

The project it makes cooks both mobile tiers (the script's default, as the engine's); `--forward-only` sets
`bTargetMobileDeferredTier=False` to cook the forward tier alone,
and `--desktop-tier` adds the experimental desktop tier. `--web-ready` is accepted for compatibility and changes no
plugin settings, so the project keeps `OnlineSubsystemUtils`, whose `IpNetDriver` joins native servers through the
WebSocket relay ([Networking.md](Networking.md)). libOpus
ships prebuilt, and the Opus audio decoder is on.

**Renderer tiers.** Every Wasm build cooks two tiers by default: forward (`SP_WEBGPU_ES3_1`, "WebGPU Mobile Forward":
the mobile renderer, forward shading, works on every WebGPU GPU; phones and low-end GPUs run it) and deferred
(`SP_WEBGPU_ES3_1_DEFERRED`, "WebGPU Mobile Deferred": the same mobile renderer with deferred shading, multi-pass
because WebGPU has no framebuffer fetch) for desktop-class GPUs. A project sets `bTargetMobileDeferredTier=False` to
cook the forward tier only. One cook serves both, and a player downloads only the tier they run. The page picks per
device (desktop-class GPUs get deferred, phones and low-end GPUs get forward); `?tier=forward` (or `?tier=mobile`) and
`?tier=deferred` override it ([Performance.md](Performance.md)), and `?tier=deferred` still gets forward on a stage
cooked without the deferred tier or on a device that cannot run it.

The desktop tier (`SP_WEBGPU_SM5`, "WebGPU SM5 (experimental)": the deferred renderer with GPU Scene, software Lumen,
distance fields and TAA; no Nanite, no ray tracing, no 64-bit image atomics) is **experimental and not part of this preview**.
It is cooked only with **Target desktop tier** (`bTargetDesktopTier=True`, off by default) and runs only when asked for
(`?tier=desktop`), and in a Linux browser only for a test that passes `-WebGPUSM5` in a Development `?args=` (Chrome on
Linux spent about 1.3 ms of its GPU process on each indirect compute dispatch there, which halved the tier's frame rate).

**Target defaults (no Target.cs edits needed).** The platform turns off, for every Wasm target, what a browser tab cannot use:
CEF, ISPC, Live Coding, AutoRTFM, perf counters, the rewind debugger, trace's secure connection, the Chaos
Visual Debugger, Asio SSL and IoStore on demand, and it builds Wasm targets without ICU unless they ask for it (below). The
ones after Live Coding are defaults: a game's
Target.cs can turn one back on inside `if (Platform.ToString() == "Wasm")`. Server code (`bWithServerCode`) stays on, as on
other platforms: `WITH_SERVER_CODE` also gates standalone authority code (game mode rules, damage, bots, session hosting); a
game that runs none of it can set `bWithServerCode = false` for Wasm to save code size. These stay the game's choice: navmesh
(`bCompileRecast`; Top Down uses it), the gameplay debugger, `bUseLoggingInShipping` (the web harness reads the log of a
Shipping run only with it) and `UE_ALLOW_MAP_OVERRIDE_IN_SHIPPING=1` (lets the page's `?args=` pick the map in Shipping).
A cook keeps the stationary lights' shadow maps on every tier, and mesh distance fields for a desktop-tier project only.
Without ICU a web build has only the invariant culture: `-culture=`, the browser language and the staged .locres do not
change its text, numbers or dates, and no translation applies ([PageContract.md](PageContract.md), Accessibility and
language). Nothing reads the ICU data either, so a stage leaves `Engine/Content/Internationalization` out (about 8 MB of
Brotli download with the `All` preset). ICU is off by default; with an engine built from source a game, client or server
target opts in with `WasmPlatform.bICU = true` inside its Wasm check or `-WasmICU` on the UBT command line (wasm64 only;
programs never get it). That adds about 0.8 MB of wasm (Brotli), and the stage then carries the ICU data in its first pak
(Lyra with the `All` preset: 10.7 MB more) and every culture's .locres. UBT compares the choice with the precompiled Core a
build links, whatever `bOverrideBuildEnvironment` says: it refuses ICU with `-UsePrecompiled` in a source tree and with an
installed engine whose Core was compiled without ICU (every installed build so far). With an installed engine built with
`-WasmICU`, pass `-WasmICU` on every build (a Target.cs `bICU` there also needs `bOverrideBuildEnvironment`).

**Installed (Launcher) engine.** It compiles the engine's modules once, for its own UnrealGame target with the defaults
above, and links them into every game, so a Target.cs setting that changes how engine code compiles needs a source build of
the engine. With the installed engine UBT stops with its shared build environment error ("modifies the values of
properties") when a game turns a default above back on, changes `bWithServerCode` or one of the game's choices above, or
changes one of the `WasmPlatform` compile settings `bSimd128`, `bSseEmulation`, `Malloc`, `ExtraCompileArgs`,
`bHonorSizeOptimization`, `LTO` or `bICU` from its default (`bICU` is the exception below). Set those inside the Wasm check above: UBT compares them for every target in
a shared build environment (every target with the installed engine, and editor targets with any engine). Do not get around the
error with `bOverrideBuildEnvironment`: the setting then reaches only the project's code (with `bSimd128` or `bSseEmulation`,
the engine headers the project compiles then fail to build). The UBT options `-WasmSizeOpt`, `-WASMLTO=` and `-LTCG` (or
`bAllowLTCG` in BuildConfiguration.xml) reach only the project's own modules there, and `-WasmMalloc=mimalloc` links an
allocator the engine's Core was not compiled for; UBT warns about each. That Core calls emmalloc's memory statistics, which
`dlmalloc` lacks and `none` does not link (with `none` the game also has to provide `malloc` and `free`), so UBT refuses
`-WasmMalloc=dlmalloc` and `none` there before anything compiles (a Target.cs value gets the shared build environment error
first); with `bOverrideBuildEnvironment`, for an engine whose Core was compiled for another allocator, it warns instead. A
source engine built with `-UsePrecompiled` in a shared build environment (`-SharedBuildEnvironment`) links its UnrealGame
target's precompiled modules and gets the same warnings and refusal. A target in a unique build environment, and a program,
link the engine modules of their own `-precompile` run instead; UBT does not check those, so build them with the settings that
run used. Link settings (memory, stack, pthread pool, `-WasmKeepNames`) and every Project Settings > Platforms > Wasm option
work with both engines.

**Crash reports are off by default; crash symbols are written on build machines** ([CrashReporting.md](CrashReporting.md)).
Without project settings the page sends nothing anywhere and its error cards are as without crash reports. Reports go once
`CrashReportUrl` names an endpoint, in `[/Script/WasmTargetPlatform.WasmTargetSettings]` (the project's
`Platforms/Wasm/Config/WasmEngine.ini`). The function-only `<Game>.wasm.psym` (a build product beside the `.js`; Lyra
Development: 7 to 14 s after the link) is written by default only where `IsBuildMachine=1` (Horde); `-WasmPsym` / `-NoWasmPsym`
on the UBT command line or `bWritePsym=True` / `False` in the ini's `[WasmCrashSymbols]` section override it. Line records (`-WasmPsymLines`, or
`bPsymLines=True` in `[WasmCrashSymbols]`; Development, DebugGame and Debug) are off everywhere by default: they make Lyra
Development's link 29 s to 199 s. A content-only project runs the installed engine's `UnrealGame`, whose `.psym` is the engine
build's.

**Emscripten link settings from modules.** A module passes em++ settings and ports as `PublicSystemLibraries` entries that
start with `-s` or `--` (`-sUSE_ZLIB=1`, `--use-port=<file>.py`). Each entry is one em++ argument, never shell-quoted: UBT
quotes it for em++'s response file, so an engine path with a space, an apostrophe or a backslash reaches em++ as written, and
quote characters inside an entry are part of the argument (`-sEXPORTED_FUNCTIONS=['_main','_foo']` works as written). A
`--use-port` file under a folder whose name has a ':' (Linux, Mac) is passed relative to the link's working directory
(`Engine/Source`). Shell text with its own quoting goes in the target's `WasmPlatform.ExtraLinkArgs`. A `--use-port` file
and the files under its folder are link inputs, so keep a port in its own package folder: editing or deleting one of them
relinks, and UnrealBuildTool's makefile watches the folder, so adding, removing or renaming a file in it makes the makefile
again and relinks once. A folder of more than 500 files, or one that cannot be listed, is not watched: only the port file
is an input then, with a warning when the makefile is made.

## 3. Build, cook, package

From the editor: **Platforms > Wasm > Package Project**. From a shell:

```bat
Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<P>.uproject -platform=Wasm -clientconfig=Development ^
  -build -cook -stage -pak -iostore -package -archive -archivedirectory=<out> -unattended -utf8output
```

The staged folder (`<out>\Wasm`, or `<Project>\Saved\StagedBuilds\Wasm`) is the whole site: `index.html`, the page scripts,
`sw.js`, `<Project>/Binaries/Wasm/<Game>.{js,wasm}`, the containers in `<Project>/Content/Paks`, `.br` siblings,
`wasm-manifest.json` and `wasm-cache.json`. Files that must never go public (symbol map, UAT manifests) are moved to
`<out>\Wasm-Debug` ([Shipping.md](Shipping.md)). A code project builds `<Project> Wasm <Config>` with UBT first; a link
takes a few minutes and a large amount of memory. The two lists are written by the package step (`-package`, which
`-run` and `-stage -deploy` also run): a stage command without it leaves the folder without them until it is packaged,
and the page (it stops with "The game files are missing"), `-archive`, `-deploy` and the web tools need them. A kept
stage that an earlier engine build restaged keeps its old lists until its next package: package it once after updating.
One UAT command or web tool works on a stage at a time: the stage, package, `-archive` and `-deploy` steps, the run step
while it packages the stage it serves, `prewarm_pack.py install` (and `make`, for its whole run) and
`update_stage_binaries.py` hold `<stage>.lock` beside the folder (a command with `-archive` also the lock of the folder it
copies the stage into, from its first step), and a second one waits a few seconds for it, then is refused. A tool lets the lock go when it ends; UAT keeps
its locks until its process ends (the run step lets them go before it serves), so an interactive Turnkey menu that built
the stage keeps them until it is closed. A UAT command meets a held lock at the first of its steps that works on that
folder, after its build and cook. An `-archive` folder that is the stage itself, inside it or around it, counting the
`-Debug` folders beside them, is refused: the stage is the site.

## 4. Run locally

- **Editor:** under **Platforms > Wasm** (or **Quick Launch**), pick **Local Browser** (or Chrome, Edge, Firefox when
  installed). The editor builds,
  cooks, stages, starts the engine's web server (`Build/Tools/web/serve.py`: cross-origin isolation, byte ranges, `.br`) on
  `http://127.0.0.1:8900` and opens the page. A named browser runs with its own profile under `<Project>/Saved/Wasm/BrowserProfile`.
- **Scripted, from the editor:** the console command `Wasm.LaunchOn [Wasm@<device>] [-ServeSeconds=N] [-NoBrowser] [-Exit]`
  runs the same Launch On and logs `Wasm LAUNCH DONE <ok|failed> code=<n>`; with `-Exit` the editor quits with that code.
- **UAT:** add `-run` to BuildCookRun (switches `-WasmPort=`, `-WasmBrowser=`, `-WasmNoBrowser`, `-WasmServeSeconds=`,
  `-WasmNet=300mbit|50mbit|10mbit|<mbit>:<ms>` to shape the network).
- **Any packaged folder:** `python Engine\Platforms\Wasm\Build\Tools\web\serve.py --root <stage>\Wasm --port 8900`, then open
  `http://127.0.0.1:8900/index.html`. Game arguments go in `?args=` (Development pages accept all; Shipping only a safe list).

`file://` never works: the game needs a cross-origin isolated page (COOP + COEP headers) for its threads.

## 5. Deploy

`BuildCookRun ... -stage -deploy -WasmHost=static -WasmDeployPrefix=<id>` writes a deploy plan (it never uploads): the
release scan of the stage, every object with its content type and cache rule, the host's limits, the switch and rollback
steps and the host's configuration snippet. Hosts: `static` (nginx, Apache, IIS), `pages` (Cloudflare Pages), `r2worker`,
`s3cf` (S3 + CloudFront), `netlify`, `zip`. Full plan for a plain static host: [Deploy.md](Deploy.md).

## 6. Debug and measure

The page and the engine print `UE_RUN BOOT <phase> <ms>`, `UE_RUN READY` and `UE_RUN DONE <code>` in the browser console
([PageContract.md](PageContract.md)). `Build/Tools/web/webrun.py run --stage <stage>\Wasm --fixture boot --out <dir>` loads a
packaged stage in Chrome and writes `result.json`. Symbols, WebGPU traces and the other switches: [Debugging.md](Debugging.md).

## 7. Make the download small

Containers are staged Oodle Kraken compressed by default (the web decodes Oodle; `bCompressContainers=False` stages them raw,
with Brotli on the wire);
the page caches every file in the service worker. To cut what a project downloads, follow the trim skill
(`Engine/Extras/AgentTools/Skills/unreal-trim/SKILL.md`).
