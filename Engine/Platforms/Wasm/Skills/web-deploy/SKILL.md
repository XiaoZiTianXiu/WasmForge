---
name: web-deploy
description: Ship an Unreal Engine 5.9 project to the web (Wasm: WebAssembly + WebGPU). Use when asked to build, package, run, test, measure or deploy a project for the browser, to make a template project web-ready, to choose the mobile forward or mobile deferred renderer tier, or to plan hosting (headers, Brotli, COOP/COEP, service worker). Covers the editor and the command line, and plans deploys without uploading.
---

# web-deploy: an Unreal project on the web

Read `Engine/Platforms/Wasm/Docs/README.md` once; this skill is its steps. Paths are relative to the engine root (the folder
holding `Engine/`). Every tool here is stdlib Python 3 (the engine's own `Engine/Binaries/ThirdParty/Python3/3.13/Win64/python.exe`
works) except the browser harness, which needs Playwright.

**Preview 1 scope.** This skill is how a project ships on the web in Preview 1: an agent runs it. The web needs an engine
with the web libraries: the installed (Launcher) build from this preview on, or a source build. A content-only
(Blueprint-only) project needs no C++ class: it runs the engine's UnrealGame (step 2 below; step 4 for one that enables a
code plugin the engine does not enable by default). Every project needs emscripten installed, content-only projects
included. The tiers are mobile deferred (`SP_WEBGPU_ES3_1_DEFERRED`) and mobile forward
(`SP_WEBGPU_ES3_1`), and both are cooked by default. The page starts deferred on desktop-class GPUs that pass its GPU
check (the desktop tier instead, only on a stage cooked with it). It starts forward on phones and tablets, on GPUs below
the check's class or without a timing, after a GPU failure in that tab, with `?tier=forward` (or the game menu's
choice), with `<meta name="ue-default-tier" content="forward">`, and on a stage cooked without the deferred tier
(`bTargetMobileDeferredTier=False`); the engine also falls back to forward on device limits or `r.MobileHDR=False`. A
pending page change makes deferred the start on every device that can run it (phones, tablets and untimed GPUs included)
and keeps Firefox on forward until deferred is validated there. The desktop tier (`SP_WEBGPU_SM5`, Lumen) is
experimental and not part of Preview 1: do not turn it on unless the user asks for it by name.

**Rules.** Never upload or publish anything: the tools only plan, and a person publishes with their own credentials after
reading the plan. Never handle credentials. Run editor and commandlet steps headless (`-unattended -nopause -nosplash`, plus
`-nullrhi` where nothing must render). A Development build is not for the public (the release scan blocks it).

## 1. Preflight

1. emscripten 6.0.10 (emsdk). Without AutoSDK, `WASM_EMSDK_ROOT` names an emsdk with 6.0.10 installed and activated. With
   AutoSDK (`UE_SDKS_ROOT` set, `Host<OS>/Wasm/6.0.10` synced under it) there is nothing to set: leave `WASM_EMSDK_ROOT` and
   `EMSDK` unset (either one turns the AutoSDK emsdk off; a stale `EMSDK` from another emsdk is the usual trap,
   `Docs/GettingStarted.md`, Install emscripten). Check: `Engine\Build\BatchFiles\RunUBT.bat -Mode=ValidatePlatforms -Platforms=Wasm`
   prints `##PlatformValidate: Wasm VALID`. Only when neither `WASM_EMSDK_ROOT` nor AutoSDK gives one (`Wasm INVALID`),
   stop and ask the user to install emsdk (`emsdk install 6.0.10`, `emsdk activate 6.0.10`, then set `WASM_EMSDK_ROOT`) or
   sync the AutoSDK folder.
2. The project: an existing `.uproject`, or a new one from a stock template (the New Project dialog's result, made
   headless). A C++ template (TP_ThirdPerson, TP_FirstPerson, TP_TopDown, ...) gives a code project, the route for a web
   game: build its `<Name>Editor Win64 Development` and `<Name> Wasm <Config>` targets (or let `BuildCookRun -build` do it)
   before cooking:

   ```bat
   python Engine\Platforms\Wasm\Skills\web-deploy\scripts\new_template_project.py --template TP_ThirdPerson --out <dir>\<Name> --web-ready
   ```

   The new project cooks both mobile tiers (the default; the page picks one per device, as above); `--forward-only` sets
   `bTargetMobileDeferredTier=False` and cooks the forward tier alone.
   `--desktop-tier` (the experimental desktop tier) only when the user asks for it.
   A content-only (Blueprint-only) project, such as one from a Blueprint template (TP_BlankBP, TP_ThirdPersonBP), packages
   as it is: it runs the engine's UnrealGame, whose `.js` and `.wasm` UAT stages in `<Project>/Binaries/Wasm` (the page's
   `ue-game` meta is `UnrealGame`, and it passes the staged `-project=` to the game); the log says `Wasm: <Name> is a
   content-only project: it runs the engine's UnrealGame`. Only an installed engine without the prebuilt UnrealGame for a configuration asked for (or `-skipbuild` on a source engine that
   has not built it) stops `BuildCookRun -platform=Wasm` at the start (exit code 19, `Wasm: <Name> is a content-only
   project, and <the UnrealGame receipt> is missing ...`). Without emscripten a content-only `BuildCookRun` that builds or
   cooks stops at the start (exit code 10, `Wasm: <Name> is a content-only project. Building and cooking for the web needs
   emscripten (emsdk), content-only projects included ...`).
3. Editor AI plugins, what is tested: the stock Third Person project with `AIAssistant` and `ToolsetRegistry` on cooked for
   Wasm on RC2 (UE-410387 J1), and so did the QFE default with `AllToolsets` on. On Dev-Release-5.9 a Third Person project
   with `AIAssistant` and `ToolsetRegistry` on also cooked for Wasm, and one whose `.uproject` turns `AllToolsets` on stopped
   the cook with "Asset manager settings do not include a rule for assets of type GameFeatureData" (what to do:
   `Docs/GettingStarted.md`, Make a project). Keep `OnlineSubsystemUtils` (enabled by default; its `IpNetDriver` joins a
   server through the WebSocket relay) on for Wasm. It and `OnlineSubsystemNull` no longer miss libOpus (it ships
   prebuilt). `--web-ready` is accepted for compatibility and changes no plugin settings; it adds no Wasm deny
   rules.
4. A Blueprint-only project that enables a plugin the engine does not enable by default (the stock templates do, for example
   `GameplayStateTree`) cannot run on the engine's prebuilt `UnrealGame`: it needs its own game target, which UnrealBuildTool
   makes as a temporary target named after the project. `BuildCookRun -build` (step 3) builds it; if you build steps yourself,
   build `<Name> Wasm <Config> -Project=<P>.uproject` and `<Name>Editor Win64 Development -Project=<P>.uproject`, not
   `UnrealGame`/`UnrealEditor`. A stage built on `UnrealGame` for such a project stops at boot ("Plugin '...' failed to load
   because module '...' could not be found").

## 2. Settings

Project Settings > Platforms > Wasm, or `Config/DefaultEngine.ini`:

```ini
[/Script/WasmTargetPlatform.WasmTargetSettings]
PageTitle=My Game
StartMode=Click            ; the click is the gesture browsers need for sound and pointer lock
; both mobile tiers are cooked by default; bTargetMobileDeferredTier=False cooks forward only
MobileDevices=Warn
```

Every key, with its default: `Engine/Platforms/Wasm/Source/Developer/WasmTargetPlatform/Public/WasmTargetSettings.h`; the
common ones, `StartMode` among them: `Docs/GettingStarted.md` (section 3, Settings first). `StartMode=Click` does not hold
the load: the game downloads, starts and loads its level behind the cover, and the click only lifts it. The page `<meta>`
tags the keys become: `Docs/PageContract.md`. Renderer tiers and how the page picks one: `Docs/Performance.md`.

## 3. Package

```bat
Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<P>.uproject -platform=Wasm -clientconfig=Shipping ^
  -build -cook -stage -pak -iostore -package -archive -archivedirectory=<out> -unattended -utf8output ^
  -AdditionalCookerOptions="-unattended -nopause -nosplash -nullrhi"
python Engine\Platforms\Wasm\Build\Tools\deploy\check_stage.py <out>\Wasm
```

Add `-map=<map>+<map>` to cook only the maps you ship (without it every map in the project is cooked).
Use `-clientconfig=Development` while iterating (it accepts `?args=` from links). `check_stage.py` must pass before anything
else: manifests, sha1s, `.br` siblings, no debug files in the public folder, the release scan.

From the editor instead: the console command `Wasm.LaunchOn [Wasm@LocalBrowser] [-ServeSeconds=N] [-NoBrowser] [-Exit]`
runs the editor's own Launch On (build, cook, stage, serve, open the browser) and logs
`Wasm LAUNCH DONE <ok|failed> code=<n>`; it also logs whether the Platforms menu offers Wasm (`Wasm MENU: shown`). `Wasm.PlatformsMenu [-Out=<file>] [-Exit]` logs every entry of
the Platforms menu as the editor builds it, with whether it can execute and its tooltip.

## 4. Run and measure

```bat
:: one boot in Chrome to READY, then 10 s; result.json with the boot phases
python Engine\Platforms\Wasm\Build\Tools\web\webrun.py run --stage <out>\Wasm --fixture boot --out <dir>
:: frame times, a cold + warm pair at 50 Mbit/s, scripted play from a project fixture file
python Engine\Platforms\Wasm\Build\Tools\web\webrun.py run --stage <out>\Wasm --fixture idle --out <dir>
python Engine\Platforms\Wasm\Build\Tools\web\webrun.py run --stage <out>\Wasm --fixture boot --profile pair --net 50mbit --out <dir>
python Engine\Platforms\Wasm\Build\Tools\web\webrun.py run --stage <out>\Wasm --fixtures <file.json> --fixture <name> --out <dir>
```

Pass when `result.json` says `pass: true` (READY reached) and the console has no `UE_RUN ERROR`. The numbers to report, from
each load's `result.json`: READY = `markers_s.ready` (seconds since navigation start; `ready_s` is the harness's own clock and
includes the browser start), download before READY = `bytes.before_ready` (bytes; a cold load unless `--profile warm`; not
measured with `--url`), errors = `counters.webgpu_errors`. The tier that ran is `result.json` `tier.ran` (`forward`, `deferred` or `desktop`, from
the RHI's `WebGPU tier:` line, which every configuration prints, Shipping and Test included, so `tier.ran` is filled on the
Shipping stage too). `--expect-tier <tier>`
with `--query tier=<tier>` fails a load on which another tier ran, or on which no tier line was printed.
A Shipping or Test page drops UE arguments from the link (console: `PAGE ARGS dropped ...`): `boot` still measures READY and
bytes, but frame numbers (`idle`, `perf`) need a Development stage (or the `QueryArgs=all` setting). A project fixture adds input steps
(`"page": ["--input-anchor", "READY", "--input", "1:click=960,540;2.5:down=KeyW;5:up=KeyW;5.6:key=Space;6:shot=jump"]`).
Ask for a tier with `--query tier=forward` or `tier=deferred` (`mobile` is an alias of `forward`; `tier=deferred` still
runs forward on a stage cooked without the deferred tier or a device that cannot run it). Run both tiers before you
report a project with the deferred tier on. `tier=desktop` is the experimental desktop tier, only for a user who asked
for it. Problems: `Docs/Troubleshooting.md`, then `Docs/Debugging.md`.

## 5. Make it small (when size matters)

Follow the trim skill: `Engine/Extras/AgentTools/Skills/unreal-trim/SKILL.md` (plugins and modules,
cooked content, unread data, container order). Re-run steps 3 and 4 after each cut and compare `load_report.py` numbers.

## 6. Plan the deploy (never upload)

```bat
:: from UAT, after packaging (add to the BuildCookRun line of step 3)
-deploy -WasmHost=static -WasmDeployPrefix=<id> [-WasmDeployPrevious=<live id>]
:: or for any stage
python Engine\Platforms\Wasm\Build\Tools\deploy\deploy.py --stage <out>\Wasm --host static --prefix <id> --previous <live id> --out <plan dir>
```

Hosts: `static` (nginx, Apache, IIS), `pages`, `r2worker`, `s3cf`, `netlify`, `zip`. The plan lists every object with its
type and cache rule, checks the host's limits, gives the switch, rollback and cleanup steps, and copies the host's
configuration snippet. Hand the plan to the user; they publish. What a host must do and why: `Docs/Deploy.md`.

## 7. Verify a live host (read-only)

```bat
python Engine\Platforms\Wasm\Build\Tools\deploy\webdoctor.py https://<host>/<prefix>/
python Engine\Platforms\Wasm\Build\Tools\web\webrun.py run --url https://<host>/<prefix>/index.html --fixture boot --out <dir>
```

## Report

Give the user: the stage folder, `check_stage.py`'s verdict, the boot result (READY = `markers_s.ready` from the stage you built) and the tier
that ran per load (`result.json` `tier.ran`), the download before READY (`bytes.before_ready`), the deploy plan's folder and anything it blocked on, and the next step that needs them.
