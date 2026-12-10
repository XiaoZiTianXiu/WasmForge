# Getting started with the web platform (Wasm)

This guide takes you from a UE 5.9 project to a game running in a browser, then to a web server. Paths are relative to the
engine root (the folder that holds `Engine/`). The other pages in this folder go deeper on each topic.

No project yet? [Make a project](#make-a-project) (section 2) makes one from the C++ Third Person template, in the
editor or from the command line without it. Don't copy a template folder by hand: the copy lacks the template's shared
content, and renaming it breaks its Blueprints (same section).

## 1. What the web platform is

The **Wasm** platform (formerly HTML5) builds your project into a static web site: the game compiled to 64-bit
WebAssembly with threads, rendered with WebGPU, plus a page that checks the browser, downloads and caches the game, and
starts it. No server code runs; any web server that sends the right headers can host it.

**This preview in short.** Two renderer tiers, both on the mobile renderer and each its own shader platform: mobile forward
for phones and low-end GPUs, and mobile deferred for desktop-class GPUs. The desktop tier (the deferred renderer, and so
Lumen on the web) is experimental and not supported in this preview. Shipping on the web in this preview takes an agent (an
LLM coding assistant) doing the work with the shipped skills (`Engine/Platforms/Wasm/Skills/web-deploy`). The web needs
an engine that has the web libraries: the installed (Launcher) build from this preview on (it ships the Wasm prebuilt
libraries and headers), or a source build. A content-only (Blueprint-only) project needs no C++ class: it runs the
engine's UnrealGame for the web, as on other platforms. Every project needs emscripten installed (section 2),
content-only projects included.

### Browsers

| Browser | Status |
|---|---|
| Chrome on Windows | Supported, the reference browser. Both preview tiers (forward and deferred). |
| Edge on Windows | Supported (same engine as Chrome). |
| Chrome on Linux | Works only when Chrome is started with `--enable-features=Vulkan --use-angle=vulkan`. |
| Chrome on macOS | Supported and tested. |
| Firefox on Windows (141 and later) | Runs the forward tier, with a slower first start. The page suggests Chrome. |
| Safari on macOS | Supported and tested, with one open issue for large projects (see Known limitations). |
| Safari on iOS | A phone browser: see Phones and tablets, and Known limitations for open issues. |
| Phones and tablets | The forward tier. The page warns by default (the **Mobile Devices** setting can block or allow them). |

Before downloading anything, the page checks for WebGPU, a cross-origin isolated page, 64-bit WebAssembly memory, the
texture formats the cook needs (`texture-compression-bc` by default) and the project's minimum CPU count and memory. A
browser that fails gets a message instead of a broken page.

### The renderer tiers

This preview has two tiers. Both use the mobile renderer (feature level ES3_1), and each is its own shader platform, so each
has its own shaders, its own pipelines and its own prewarm list.

| Tier | Page id | Shader platform | Renderer | Runs on |
|---|---|---|---|---|
| Mobile forward | `forward` (alias `mobile`) | `SP_WEBGPU_ES3_1` ("WebGPU Mobile Forward") | The mobile renderer, forward shading | Any WebGPU adapter; phones and low-end GPUs. Cooked by default. |
| Mobile deferred | `deferred` | `SP_WEBGPU_ES3_1_DEFERRED` ("WebGPU Mobile Deferred") | The mobile renderer, deferred shading (multi-pass: WebGPU has no framebuffer fetch) | Desktop-class GPUs. Cooked by default. |

Both tiers are cooked by default. A project sets `bTargetMobileDeferredTier=False` to cook the forward tier only (see
section 3). One cook serves both tiers, and a player downloads only the files of the tier they run. A stage cooked
without the deferred tier runs forward everywhere.

**How the page picks a tier**, in order:

1. If the build was not cooked with the deferred tier, it uses forward.
2. It takes `?tier=forward` (or `?tier=mobile`) or `?tier=deferred` from the URL, or else a choice the game saved earlier
   (browser local storage key `ue.<project>.renderer`).
3. If the choice is forward, it uses forward.
4. If the device cannot run the deferred tier, it uses forward, even with `?tier=deferred`.
5. If the choice is deferred, it uses deferred.
6. Otherwise the page's GPU check decides on the first visit: desktop-class GPUs get deferred, phones and low-end GPUs get
   forward. The result is remembered for later visits.

A choice the player makes in a game menu wins over the page's starting quality afterwards.

The engine checks the device again at start-up. If the device cannot run the deferred tier, it logs why and runs the
forward tier (`SP_WEBGPU_ES3_1`).

**To force a tier:** add `?tier=forward` or `?tier=deferred` to the page URL (this works in every build configuration;
`?tier=mobile` is the same as `?tier=forward`). In Development builds you can also pass `-WebGPUMobileDeferred` or
`-WebGPUNoMobileDeferred` in `?args=`.

### The desktop tier (experimental, not part of this preview)

The desktop tier, `SP_WEBGPU_SM5` ("WebGPU SM5 (experimental)", page id `desktop`), is the deferred renderer with GPU
Scene, software Lumen GI and distance fields (no Nanite, no ray tracing, no 64-bit image atomics). It is experimental and
not supported in this preview: Lumen on the web comes with it, so Lumen on the web is not supported either. It
stays in the engine for testing:

- It is cooked only when a project turns on **Target desktop tier** (`bTargetDesktopTier=True`, off by default).
- The page never picks it by itself: it runs only when asked for with `?tier=desktop` (or `-WebGPUSM5` in a Development
  `?args=`) on a stage cooked for it.
- It needs `subgroups`, `clip-distances`, `texture-formats-tier2` and `rg11b10ufloat-renderable`, at least 16 storage
  buffers and 8 storage textures per shader stage. On a device without them the engine logs
  `-WebGPUSM5: the device lacks ...` and runs a preview tier. The page also needs `dual-source-blending` before it starts
  the tier (its blended passes write a second blend source); without it the page starts the next tier. Medium is the only
  quality level tried on it.
- In a Linux browser (Android and ChromeOS are not Linux here) it runs only for a test that passes `-WebGPUSM5` in a
  Development `?args=` (`?tier=desktop&args=-WebGPUSM5`): Chrome on Linux (NVIDIA L4, Vulkan) spent about 1.3 ms of its GPU
  process on each indirect compute dispatch, which halved the tier's frame rate. Otherwise the page picks a preview tier
  there (`?tier=desktop` included), and the engine logs `The desktop tier runs in a Linux browser only with -WebGPUSM5`.
  Where the page still picks a preview tier (a texture set without the desktop tier, a tab after its GPU fallback, a GPU
  short of the tier), its `-WebGPUNoSM5` holds there against the link's `-WebGPUSM5`.

## 2. Prerequisites

- UE 5.9 with the web libraries: the installed (Launcher) build from this preview on, or a source build that includes
  `Engine/Platforms/Wasm`. Windows is the main documented host; Linux and Mac work with the notes below.
- A project ([Make a project](#make-a-project) below), C++ or content-only (Blueprint-only). A content-only project runs
  the engine's UnrealGame for the web: an installed engine needs its prebuilt one (`Engine/Binaries/Wasm/UnrealGame.target`,
  `UnrealGame-Wasm-Shipping.target`), a source engine builds it once. A content-only project that enables a code plugin
  the engine does not enable by default, or disables one it enables, gets a temporary game target that UnrealBuildTool
  builds for it, as on other platforms; it needs no C++ class.
- An agent (an LLM coding assistant) to do the work with the `web-deploy` skill
  (`Engine/Platforms/Wasm/Skills/web-deploy/SKILL.md`). The web path in this preview is written for an agent, with a person
  reviewing what it does.
- **emscripten 6.0.10**, exactly, for every project, content-only projects included.
  `Engine/Platforms/Wasm/Config/Wasm_SDK.json` sets the minimum, the main version and the maximum all to `6.0.10`, so no
  other version is accepted.
- Python 3 for the tools in `Engine/Platforms/Wasm/Build/Tools`. The engine's own
  `Engine/Binaries/ThirdParty/Python3/3.13/Win64/python.exe` works, and the commands in this guide use it, so no Python on
  `PATH` is needed. On Mac and Linux, use `Engine/Binaries/ThirdParty/Python3/3.13/Mac/bin/python3` or
  `Engine/Binaries/ThirdParty/Python3/3.13/Linux/bin/python3` in place of that path. The browser harness (`webrun.py`, `run_page.py`) also needs
  Playwright (`Build/Tools/web/requirements.txt`), with which it runs your installed Chrome. Install it once into a virtual
  environment of your own, so the engine's Python stays as installed:
  `Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe -m venv %USERPROFILE%\ue-web-venv`, then
  `%USERPROFILE%\ue-web-venv\Scripts\python.exe -m pip install -r Engine\Platforms\Wasm\Build\Tools\web\requirements.txt`.
  Run the harness with that environment's `python.exe`.
- Chrome or Edge with WebGPU.

### Install emscripten

**Without AutoSDK.** Install emsdk by hand:

1. Clone emsdk (`https://github.com/emscripten-core/emsdk`) to a folder of your choice.
2. In that folder, run:

   ```bat
   emsdk install 6.0.10
   ```

   On Mac and Linux: `./emsdk install 6.0.10` (and `./emsdk activate 6.0.10` below).

3. Make it the emsdk the engine finds, in one of two ways:
   - Run `emsdk activate 6.0.10 --permanent`. It writes `EMSDK` (and emsdk's other variables) to your user environment.
     This is the simplest way if it is your only emsdk. A plain `emsdk activate 6.0.10` sets them only in that command
     prompt, so an editor started from anywhere else does not see them. `--permanent` works on Windows only.
   - Or run `emsdk activate 6.0.10` (`./emsdk activate 6.0.10` on Mac and Linux) and set `WASM_EMSDK_ROOT` to that
     folder, if `EMSDK` already points at another
     emscripten version that other projects use. `WASM_EMSDK_ROOT` takes precedence, so the engine uses 6.0.10 and the
     other projects keep theirs.
4. **Restart the editor**, and the launcher or command prompt you start it from. The editor reads environment variables only
   at start-up.
   - On Mac, an editor started from the Epic Games Launcher, the Dock or Finder does not see shell variables: run
     `source ./emsdk_env.sh` (or export `WASM_EMSDK_ROOT`) in a terminal and start the editor from that terminal.
   - On Linux, an editor started from the desktop does not see a terminal's variables either. Start it from that terminal, or
     set `WASM_EMSDK_ROOT` for your login in one of two ways: add `export WASM_EMSDK_ROOT=<absolute emsdk path>` to
     `~/.profile`, or put the line `WASM_EMSDK_ROOT=<absolute emsdk path>` in a file under `~/.config/environment.d/`
     whose name ends in `.conf` (`KEY=VALUE` lines without `export`; `${HOME}` is expanded there, `~` is not). Editors
     started from the desktop see it after the next login. `environment.d` works on GNOME and KDE Plasma; on other desktops
     use `~/.profile`, then log out and back in.

**If you use AutoSDK** (`UE_SDKS_ROOT` is set):

1. Sync `Host<OS>/Wasm/6.0.10` under `UE_SDKS_ROOT` (`HostWin64`, `HostMac` or `HostLinux`). The emsdk is in its
   `Emscripten` subfolder, next to the setup script (`setup.bat`, or `setup.sh` on Mac and Linux).
2. Leave `WASM_EMSDK_ROOT` and `EMSDK` unset. If either is set, the setup script never runs.
3. **Restart the editor**. The editor reads environment variables only at start-up.

On the next build, UnrealBuildTool runs the setup script, which builds emscripten's system libraries (the sysroot) and
tells UnrealBuildTool where the emsdk is. Later builds reuse the result.

### How the engine finds emscripten

UnrealBuildTool and the editor check these in order. **The first one that is set wins**, even if it points at the wrong
folder.

1. `WASM_EMSDK_ROOT`: the emsdk folder. Use it for an emsdk you installed by hand.
2. `EMSDK`: the variable emsdk's own scripts set (`emsdk activate --permanent` writes it to your user environment).
3. AutoSDK: `%UE_SDKS_ROOT%\HostWin64\Wasm\6.0.10` (`$UE_SDKS_ROOT/HostMac/Wasm/6.0.10` or
   `$UE_SDKS_ROOT/HostLinux/Wasm/6.0.10` on those hosts). The emsdk is this folder
   or its `Emscripten` subfolder, whichever contains a `.emscripten` file.

Setting `WASM_EMSDK_ROOT` or `EMSDK` also turns off the AutoSDK setup script, so the sysroot is not built for you.

The SDK counts as valid only if `<emsdk>\upstream\emscripten\emscripten-version.txt` reads `6.0.10` and the `em++`
launcher is in `<emsdk>\upstream\emscripten` (`<emsdk>/upstream/emscripten/...` on Mac and Linux).

Without a valid SDK nothing builds or cooks for the web, content-only projects included: UnrealBuildTool stops a Wasm
build with `Platform Wasm is not a valid platform to build. SDK validation failed`, and UAT stops a content-only
`BuildCookRun` that builds or cooks at the start (exit code 10): `Wasm: <Name> is a content-only project. Building and
cooking for the web needs emscripten (emsdk), content-only projects included, and it is not installed` (for a project that
UnrealBuildTool builds as a temporary target, its reason replaces the first sentence).

### Verify

```bat
Engine\Build\BatchFiles\RunUAT.bat Turnkey -command=VerifySdk -platform=Wasm
```

On Mac and Linux:

```sh
Engine/Build/BatchFiles/RunUAT.sh Turnkey -command=VerifySdk -platform=Wasm
```

You can also open **Platforms > Wasm** in the editor, which shows the SDK status. If the SDK is missing, a build fails
SDK validation. The detail, `Wasm needs emscripten 6.0.10 (emsdk). ... Looked at: <folder>`, is logged only at Debug
level: run UnrealBuildTool with `-Verbose` to see it. That folder tells you which variable was used.

### Pitfall: a stale `EMSDK`

Activating another emsdk (for another project, or an older version) leaves `EMSDK` pointing at it. If `WASM_EMSDK_ROOT` is
not set, the engine uses that stale folder. It also stops looking there and skips the AutoSDK setup script, so your
AutoSDK copy is never reached, and the version check fails. The editor's Platforms menu checks only that the folder
exists, so it can look fine while the build fails.

**Fix:** with an emsdk installed by hand, set `WASM_EMSDK_ROOT` to the 6.0.10 emsdk, which takes precedence over `EMSDK`,
or run `emsdk activate 6.0.10 --permanent` in it (on Windows; on Mac and Linux, start the editor from a terminal that ran `source ./emsdk_env.sh` (or exported `WASM_EMSDK_ROOT`)). If you use AutoSDK, clear `EMSDK` and
`WASM_EMSDK_ROOT`. Then restart the editor and any open command prompts.

### Make a project

A C++ or a Blueprint template works (section 2). Make a project from the Third Person template in either of these ways.
For the C++ template both name the module, the targets and the template's C++ classes after your project, and write the
redirects the template's Blueprints need.

- **In the editor:** start `UnrealEditor` without a project (or use **File > New Project**), pick **Games > Third
  Person**, choose **C++**, and set the folder and the name. On a fresh source sync, build the editor and
  ShaderCompileWorker first: `Engine\Build\BatchFiles\Build.bat UnrealEditor Win64 Development`, then the same with
  `ShaderCompileWorker` in place of `UnrealEditor`.
- **From the command line, without the editor:** the `web-deploy` skill's script copies the template the way the New
  Project dialog does:

  ```bat
  Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe -I Engine\Platforms\Wasm\Skills\web-deploy\scripts\new_template_project.py --template TP_ThirdPerson --out <Folder>\<Name>
  ```

  The last folder of `--out` is the project name: a letter, then letters, digits or `_`, 20 characters at most, and not a
  name the engine already uses (the script says which). `--template` is a folder under `Templates/`: `TP_ThirdPerson` is
  the C++ Third Person template; `TP_ThirdPersonBP`, the Blueprint one, makes a content-only project, which packages for
  the web as it is. The result is `<Folder>\<Name>\<Name>.uproject`, with the targets
  `<Name>Editor` and `<Name>` for a C++ template.

  | Option | Meaning |
  |---|---|
  | `--forward-only` | Cook only the forward tier (writes `bTargetMobileDeferredTier=False`). Without it both mobile tiers are cooked. |
  | `--desktop-tier` | Also cook the experimental desktop tier (writes `bTargetDesktopTier=True`). |
  | `--variant <Name>` | Blueprint templates only, such as `TP_ThirdPersonBP` (the C++ template already holds every variant): add a variant's content, as the dialog's **Variants** list does. `--template <Template> --list-variants` prints them. |
  | `--detail High\|Standard` | The detail level of the template's shared content (default: the template's own). |
  | `--web-setting <Key>=<Value>` | Write one more key into the web settings section (section 3). Repeat it for more keys. |
  | `--web-ready` | Accepted for compatibility; it changes no plugin settings. `OnlineSubsystemUtils`, whose `IpNetDriver` joins a server through the relay (section 7), and `OnlineSubsystemNull` stay enabled. |
  | `--force` | Replace an existing `--out` folder. |
  | `--engine-root <folder>` | The folder that holds `Engine/` and `Templates/` (default: the engine the script is in). |

A fresh Third Person project cooks for the web as made, so the editor AI plugin entries below are optional. They only take
`AIAssistant` (on by default) out of the build, if you don't want it, and keep `AllToolsets` off. They go in the `Plugins`
list of `<Name>.uproject`:

```json
{ "Name": "AIAssistant", "Enabled": false },
{ "Name": "AllToolsets", "Enabled": false }
```

Leave `AllToolsets` off (it is off by default). The toolset plugins it turns on are game feature plugins, and the Wasm cook
then fails with "Asset manager settings do not include a rule for assets of type GameFeatureData": the template has no
`GameFeatureData` entry in the asset manager's `PrimaryAssetTypesToScan`. In **Edit > Plugins**, untick `AIAssistant` if
you don't want it, then restart the editor. Leave `ToolsetRegistry` ticked: `ModelContextProtocol`, `PCG` and
`SlateDebugger`, which are on by default, need it, and unticking it offers to turn those off too. A `.uproject` entry that
turns it off changes nothing, since they keep it in the build.

**Don't copy a template by hand.** A copy of `Templates/TP_ThirdPerson` lacks the template's shared content
(`LevelPrototyping`, `Characters` and `Input`, the `SharedContentPacks` in its `Config/TemplateDefs.ini`), which the dialog
and the script copy in, so make new projects with one of them. A template project whose module and classes were renamed
by hand also has Blueprints that still name the old C++ classes: the cook still ends with BUILD SUCCESSFUL (with
warnings), but the character, game mode and controller Blueprints have lost their C++ parent classes. Such a project needs
the lines that the editor and the script write to `Config/DefaultEngine.ini` (here for a project named `MyGame`):

```ini
[/Script/Engine.Engine]
+ActiveGameNameRedirects=(OldGameName="/Script/TP_ThirdPerson",NewGameName="/Script/MyGame")
+ActiveGameNameRedirects=(OldGameName="TP_ThirdPerson",NewGameName="/Script/MyGame")
+ActiveClassRedirects=(OldClassName="TP_ThirdPersonCharacter",NewClassName="MyGameCharacter")
+ActiveClassRedirects=(OldClassName="TP_ThirdPersonGameMode",NewClassName="MyGameGameMode")
+ActiveClassRedirects=(OldClassName="TP_ThirdPersonPlayerController",NewClassName="MyGamePlayerController")
```

The first two move the template module's classes into yours (the variant classes, such as `CombatCharacter`, keep their
names). The other three rename the classes whose names start with the template's.

## 3. Build, cook and package

### Settings first

Every web option is under **Project Settings > Platforms > Wasm**. The page shows the Wasm platform's settings (the
engine's `BaseWasmEngine.ini`, then the project's `Config/DefaultEngine.ini` and `Platforms/Wasm/Config/WasmEngine.ini`, as
the build reads them) and saves them in the project's `Platforms/Wasm/Config/WasmEngine.ini`, in the section
`[/Script/WasmTargetPlatform.WasmTargetSettings]`; keys already in that section of `Config/DefaultEngine.ini` still count
where the Wasm file does not set them. They include the page
title, start mode, branding, compatibility rules, the renderer tiers, Brotli quality and container compression. Each key,
with its default and what it does, is in `Engine/Platforms/Wasm/Source/Developer/WasmTargetPlatform/Public/WasmTargetSettings.h`.
Without the editor, write the keys into that section yourself. The ones a project sets most often:

| Key | Default | What it does |
|---|---|---|
| `PageTitle` | empty: the project name | The page title and the loading cover's heading. |
| `StartMode` | `Auto` | `Auto` lifts the loading cover as soon as the game is ready; `Click` waits for a click, which also starts sound. |
| `PageArgs` | `-TaskGraphUseDynamicThreadCreation=1 -oversubscriptionratio=1.25 -NoLogThread` | Engine arguments every load gets. Keep the default ones (section 9). |
| `QueryArgs` | `Default` | What a link's `?args=` may pass: `Default` (everything in Debug and Development, an allow-list in Test and Shipping), `All`, `Safe` (the allow-list) or `Off`. |
| `MobileDevices` | `Warn` | Phones and tablets: `Warn`, `Block` (a message instead of the game) or `Allow`. |
| `RequiredTextureFeatures` | `texture-compression-bc` | WebGPU features the cooked textures need; a GPU without them gets a message. |
| `MinLogicalCpus`, `MinDeviceMemoryGB` | `4`, `8` | Below these the player gets a warning. |
| `bTargetMobileDeferredTier` | `True` | Cook the mobile deferred tier beside the forward tier (below). |
| `bTargetDesktopTier` | `False` | Cook the experimental desktop tier. |
| `bInjectIsolationHeaders` | `False` | The service worker adds the isolation headers, for hosts that cannot send them (section 6). |
| `BrotliQualityRelease`, `BrotliQualityDevelopment` | `11`, `5` | Brotli quality of the staged `.br` files: Test and Shipping, then Development and Debug. |
| `bCompressContainers` | `True` | Compress the containers (Oodle); `False` stages them uncompressed. |

Both mobile tiers are cooked by default; to cook the forward tier only:

```ini
[/Script/WasmTargetPlatform.WasmTargetSettings]
bTargetMobileDeferredTier=False
```

After changing this setting, cook again. The forward tier is always cooked. `bTargetDesktopTier=True` cooks the
experimental desktop tier (not part of this preview, section 1).

A project can have `bTargetMobileDeferredTier=False` written in its `Config/DefaultEngine.ini`: `new_template_project.py`
writes it with `--forward-only` and for a template with mobile HDR off (TP_VirtualRealityBP), and saving the Wasm
settings from Project Settings wrote it while the
default was off. Delete that line, or set it to `True`, to cook both tiers. The deferred tier needs mobile HDR and has no
MSAA: a project that sets `r.MobileHDR=False` runs the forward tier (the engine refuses the deferred tier at start), and
one that relies on mobile MSAA gets it on the forward tier only, so such projects set `bTargetMobileDeferredTier=False`.

### From the editor

- **Package:** **Platforms > Wasm > Package Project**, then pick an output folder.
- **Build and run in one step:** under **Platforms > Wasm** (or **Quick Launch**), pick **Local Browser** (your default
  browser), or **Chrome**, **Edge** or **Firefox** where installed. The editor builds, cooks, stages, starts a local web
  server on `http://127.0.0.1:8900` and opens the page. A named browser runs with its own profile under
  `<Project>/Saved/Wasm/BrowserProfile/<name>`, so test data stays out of your everyday profile. The run ends about 10
  seconds after you close the game's tab.
- **Project Launcher:** a profile for the Wasm platform with the **Local Browser** device does the same as Launch On.
- **From the editor console (scripted):** `Wasm.LaunchOn [Wasm@<device>] [-ServeSeconds=N] [-NoBrowser] [-Exit]` runs
  Launch On and logs `Wasm LAUNCH DONE <ok|failed|canceled> code=<n>`. With `-Exit`, the editor quits with that code.

### From the command line

```bat
Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<Path>\<Project>.uproject -platform=Wasm ^
  -clientconfig=Development -build -cook -stage -pak -iostore -package ^
  -archive -archivedirectory=<OutputFolder> -unattended -utf8output
```

- On a fresh source sync, the first BuildCookRun also builds the editor (`<Project>Editor Win64 Development`, which the
  cook runs in), ShaderCompileWorker and UnrealPak: several thousand compile actions, 15 minutes or more. So the host's
  C++ toolchain must be installed (Visual Studio on Windows). Later runs only check them. To build them ahead of time
  (for example while you set up the project), run what BuildCookRun would build:

  ```bat
  Engine\Build\BatchFiles\Build.bat <Project>Editor Win64 Development -Project=<Path>\<Project>.uproject
  Engine\Build\BatchFiles\Build.bat ShaderCompileWorker Win64 Development -Project=<Path>\<Project>.uproject
  Engine\Build\BatchFiles\Build.bat UnrealPak Win64 Development -Project=<Path>\<Project>.uproject
  ```

  Once they are built, `-nocompileeditor` (the same as `-skipbuildeditor`) leaves the editor and ShaderCompileWorker out
  of BuildCookRun's build; UnrealPak is still checked. Use it only while your C++ is unchanged since the editor was built:
  the cook runs your game module in the editor. The cook always needs a built editor, so don't pass it before the editor
  exists. An installed (Launcher) engine ships ShaderCompileWorker and UnrealPak, so there the first build
  compiles only your project's own modules.
- Use `-clientconfig=Shipping` for anything public. Development builds are blocked by the deploy tools on purpose,
  because they contain source paths.
- A C++ project builds `<Project> Wasm <Config>` with UnrealBuildTool first (expect a link to take a few minutes and a lot
  of memory). A content-only (Blueprint-only) project runs the engine's UnrealGame: UAT stages its `.js` and `.wasm` as
  `<Project>/Binaries/Wasm/UnrealGame[-Wasm-<Config>].js` and `.wasm`. With an installed engine it builds nothing (UAT
  stops at the start, exit code 19, naming the receipt, if the engine has no prebuilt UnrealGame for a configuration
  asked for); with a source engine `-build` builds UnrealGame. A content-only project that enables a code plugin the engine
  does not enable by default builds its temporary target.
- Add `-run` to serve the result and open it in a browser. Related switches: `-WasmPort=<n>` (default 8900),
  `-WasmBrowser=Chrome|Edge|Firefox|LocalBrowser`, `-WasmNoBrowser`, `-WasmServeSeconds=<n>`, `-WasmKeepServing` and
  `-WasmNet=none|300mbit|50mbit|10mbit` (network shaping).

### What you get

The staged folder is `<OutputFolder>\Wasm` (or `<Project>\Saved\StagedBuilds\Wasm` without `-archive`). It is the whole
web site:

- `index.html`, the page scripts (`wasm-*.js`), `sw.js` (the service worker that caches downloads) and `_headers`.
- `<Project>/Binaries/Wasm/<Game>.js` and `<Game>.wasm`.
- The containers in `<Project>/Content/Paks` (Oodle Kraken compressed by default; set `bCompressContainers=False` to
  stage them uncompressed).
- `.br` Brotli copies of large files: quality 11 for Test and Shipping, 5 for Development (settings
  `BrotliQualityRelease`, `BrotliQualityDevelopment`).
- `wasm-manifest.json`, `wasm-cache.json`, `UECommandLine.txt`, and `wasm-tiers.json` (which lists the tiers beyond
  forward that were cooked).

Files that must never go public (the symbol map, UAT's manifests) are moved to a sibling folder, `Wasm-Debug`. Keep it with
the build: you need it to read crash call stacks. Only Shipping writes the symbol map. For named call stacks in a
Development build, build it with `-WasmKeepNames` (BuildCookRun: `-ubtargs=-WasmKeepNames`), which keeps the function
names in the wasm.

With `-archive`, the output folder also gets `serve.py`, `Play_<Project>.bat` and `play-<project>.sh` next to the `Wasm`
folder (section 4).

`Wasm.lock`, an empty file next to the staged `Wasm` folder (and next to the `-archive` copy), is the folder's lock: UAT's
steps and the web tools that change a stage lock it while they work, so only one works on the folder at a time. It stays
after the command on purpose (removing a lock file that another process may be waiting on would let two of them hold
it). It is not part of the site: do not upload it. You can delete it when no command or tool is running.

To change any page file, put a file with the same name in `<Project>/Build/Wasm/Template/`. It replaces the engine's
copy at staging.

## 4. Running it locally

### Why you need a web server

Opening `index.html` from disk (`file://`) never works. The game runs on WebAssembly threads, which need
`SharedArrayBuffer`. Browsers allow that only on a **cross-origin isolated** page: one served with
`Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp` from a secure context
(`https://` or `http://localhost` / `127.0.0.1`). The engine's server sends those headers. It also answers byte-range
requests and serves the `.br` files.

### The packaged launcher

In an archived package, double-click `Play_<Project>.bat` (on Mac or Linux, run `sh play-<project>.sh`). It needs Python
3.8 or newer: py, python or python3 on PATH, else the Python of an Unreal Engine registered on the computer it runs on (a
source build or a launcher install); packaging again into the same folder replaces the launchers and serve.py. It serves
the `Wasm` folder and opens the page in your default browser. It stops about 10 seconds after you close the tab.

The launcher always uses the same local port for a given game. The port is picked from the game's name, in the range
8910-8989, and the launcher tries the next 9 ports if that one is busy. The browser keeps cached files per address,
including the port, so a fixed port means later launches don't download the game again.

### serve.py

To serve any staged folder:

```bat
Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe Engine\Platforms\Wasm\Build\Tools\web\serve.py --root <OutputFolder>\Wasm --port 8900
```

Then open `http://127.0.0.1:8900/index.html`.

| Option | Meaning |
|---|---|
| `--root <folder>` | The staged `Wasm` folder (required). |
| `--port <n>` | Port (default **8800**; `0` picks a free one). Launch On and UAT's `-run` serve on 8900 (`-WasmPort=`), and the examples here pass `--port 8900` to match. |
| `--bind <address>` | Address to listen on (default `127.0.0.1`). |
| `--open <page>` | Open this page in the default browser once listening. |
| `--net none\|300mbit\|50mbit\|10mbit\|<Mbit>/<ms>` | Shape bandwidth and round-trip time to test slow connections. |
| `--tls-cert <pem> --tls-key <pem>` | Serve HTTPS with your certificate, needed when a phone or another PC opens the page. Plain `http://<LAN address>` is not a secure context. The device must trust the certificate: with a self-signed one the page loads after the warning, but the service worker does not register and the game cannot be installed ([PageContract.md](PageContract.md#installing-the-game-progressive-web-app)). |
| `--immutable` | Send long-lived cache headers (not recommended, see section 5). |
| `--log-json <file>` | One JSON line per response, for download reports. |

### Page URL parameters

| Parameter | Effect |
|---|---|
| `?args=<UE command line>` | Engine arguments, URL-encoded (`%20` for spaces). A first token without `-` is a map to open. Development and Debug pages accept everything. Test and Shipping accept only a `/Game/...` map, `-culture=`, `-WebQualityPreset=` and `-WebScreenPercentage=`; other arguments are dropped with a `PAGE ARGS` console line. Shipping then ignores the map, as it ignores any map on the command line (unless the target defines `UE_ALLOW_MAP_OVERRIDE_IN_SHIPPING=1`): it opens the Game Default Map. The **Query Args** setting changes this. |
| `?tier=forward` / `?tier=deferred` | Force a renderer tier (section 1). `?tier=mobile` is the same as `forward`; `?tier=desktop` asks for the experimental desktop tier. |
| `?sw=0` | No service worker: nothing is cached, and an already-registered worker is removed. |
| `?debug=1` | Overlay with frame rate, load steps, memory, the last engine lines and cache state. Ctrl+Alt+D toggles it. |
| `?compat=1` | Show a compatibility report instead of starting the game. |
| `?gpucheck=1` | Run the GPU check and let it pick a starting resolution. |
| `?sp=NN` | Force the starting screen percentage (50-200). |
| `?tab=browser` | Leave the Tab key to the browser (focus moves as usual). |

Example: `http://127.0.0.1:8900/index.html?tier=forward&args=-WebGPUStats=60`

### Opening the console

Press **F12** (or Ctrl+Shift+J in Chrome) and open the **Console** tab. In Development, the engine log appears there.
Every configuration prints the start-up markers `UE_RUN BOOT <phase> <ms>`, then `UE_RUN READY` when the game is ready,
and `UE_RUN ERROR <json>` if the page fails. `chrome://gpu` shows whether WebGPU is on and which adapter it uses.

## 5. Fast iteration

### Code-only changes

The fastest loop: build the game for the web, then put only the new module into the stage you already have.

```bat
Engine\Build\BatchFiles\Build.bat <Game> Wasm Development -Project=<Path>\<Project>.uproject
Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe -I Engine\Platforms\Wasm\Build\Tools\web\update_stage_binaries.py --project <Path>\<Project>.uproject --stage <StageFolder>\Wasm
```

`update_stage_binaries.py` copies the `.wasm` and `.js` files that changed into the stage, removes their stale `.br`
copies, and rewrites their size and sha1 in `wasm-cache.json`, so the page's cache fetches the new build. It also reads
the new game module's memory and rewrites the staged `index.html`'s `ue-memory64` tag as packaging writes it (a build
whose Memory64 was lowered at link has it, one with real Memory64 has none; `index.html.br` goes when it does), so
switching `-WasmLowerMemory64` / `-NoWasmLowerMemory64` needs no restage either. Reload the page; nothing else is
restaged. It refuses (and changes nothing) when the build has a file the stage doesn't list, so
stage once first. The stage it leaves has no compressed copy of the new module; that is fine for a local `serve.py`,
but do a full restage before you publish a build.

To restage instead (it also rewrites the `.br` copies), rebuild and restage without cooking again:

```bat
Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<Path>\<Project>.uproject -platform=Wasm ^
  -clientconfig=Development -build -skipcook -stage -pak -iostore -package ^
  -archive -archivedirectory=<OutputFolder> -unattended -utf8output
```

`-package` matters: it rewrites `wasm-manifest.json`, `wasm-cache.json` and the `.br` copies so the page sees the new
binaries. Development stages use Brotli quality 5 to keep this step fast.

### Config (.ini) changes

Config files are packed into the containers, so a config change needs a restage but no rebuild or recook. Use the
command above without `-build`. Changes to the Wasm project settings (the page's `<meta>` settings) are applied to
`index.html` at the same time. Changing `bTargetMobileDeferredTier` (or `bTargetDesktopTier`) is the exception: it needs
a recook (section 3); an incremental cook notices the change and cooks everything again. After a recook, restage into a
clean stage folder, without `-NoCleanStage` or `-skipstage` (which implies it): a kept stage folder keeps an earlier
stage's containers and loose per-tier shader files, so the stage mixes two cooks, and the deferred or desktop tier then
fails to start.

### Changes without restaging

- **Engine arguments:** use `?args=` in a Development page, or edit `UECommandLine.txt` in the stage root. The page
  re-reads it on every load.
- **Page files** at the stage root (`index.html`, scripts): edit them in place and reload. They are always revalidated.

### The browser's download cache

The service worker (`sw.js`) keeps every game file in the browser's Cache Storage, keyed by the file's SHA-1 in
`wasm-cache.json`. After a restage, the next load downloads only the files whose SHA-1 changed. You normally don't need to
do anything. To bypass or reset it:

- Load with `?sw=0`. Nothing is cached, and the worker is removed.
- In DevTools, go to **Application > Storage > Clear site data**. This also forgets the saved tier and GPU-check result.
- For a named browser started by Launch On, delete `<Project>/Saved/Wasm/BrowserProfile/<name>`.
- Keep the same port between runs if you **want** the cache: the cache belongs to the address, port included.

Don't serve with `--immutable` while iterating. It tells the browser never to recheck files, so you can get stale
pages.

## 6. Hosting on a web server

The staged `Wasm` folder is the site. Upload it as-is (never the `Wasm-Debug` folder). The host must:

| Requirement | Why |
|---|---|
| **HTTPS** | WebGPU, service workers and `SharedArrayBuffer` need a secure context. |
| `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp` on `index.html` and `sw.js` | Cross-origin isolation, for threads. Check that `crossOriginIsolated` is `true` in the console. |
| `Cross-Origin-Resource-Policy: cross-origin` on every file (the templates send it); files on another origin than the page (a CDN) also need `Access-Control-Allow-Origin: *`, and the containers `Access-Control-Expose-Headers: Content-Range` | `cross-origin` lets an isolated page on another origin embed the game in an iframe. Files on the page's own origin need nothing more under COEP; the page fetches the game's files with CORS, so a file on another origin needs `Access-Control-Allow-Origin`, which CORP does not replace. |
| Correct MIME types: `application/wasm` (`.wasm`), `text/javascript` (`.js`), `application/json` (`.json`), `application/octet-stream` (`.ucas`, `.utoc`, `.pak`) | Streaming WebAssembly compilation needs `application/wasm`, and scripts with a wrong type are refused. |
| **Range requests** answered `206` with the raw bytes and no `Content-Encoding` | The engine reads containers in byte ranges. A compressed range corrupts them. |
| **No on-the-fly compression** of the wasm, scripts or containers | See the range rule above. |
| Optional: serve `<file>.br` with `Content-Encoding: br` and `Vary: Accept-Encoding` for whole-file GETs (no `Range` header) from browsers that accept `br` | Cuts the download roughly threefold. |
| `Cache-Control: no-cache` on every URL | The service worker versions files by SHA-1, so URLs must revalidate. `immutable` would pin old files. |
| Files as large as your largest staged file (often 100-300 MB) | Some hosts cap file size. |

Ready-made configurations are in `Engine/Platforms/Wasm/Build/Tools/deploy/templates/`: `nginx.conf`, `.htaccess`
(Apache), `web.config` (IIS), `netlify.toml` and `_headers` (Cloudflare Pages-style hosts; also staged at the stage root).
For Cloudflare R2, `Build/Tools/deploy/worker.js` sends `.br` for whole-file requests and raw bytes for ranges.

**A host that can't set headers** (for example GitHub Pages): turn on **Inject isolation headers**
(`bInjectIsolationHeaders=True`). The service worker then adds COOP, COEP and CORP itself, and the page reloads once on
the first visit. MIME types and range requests must still be right.

**Check a stage and a host:**

```bat
:: before upload: manifests, SHA-1s, .br files, no debug files, release scan
Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe Engine\Platforms\Wasm\Build\Tools\deploy\check_stage.py <OutputFolder>\Wasm
:: after upload: headers, types, ranges, .br, isolation (read-only)
Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe Engine\Platforms\Wasm\Build\Tools\deploy\webdoctor.py https://game.example.com/<folder>/
```

**Updates:** upload each build to a new folder and switch the site to it in one step (symlink, CDN origin path). Keep the
previous build online for a while, because open tabs still read its files. To turn off every visitor's cache, serve
`wasm-cache.json` as `{"sw": "off"}`. `BuildCookRun ... -deploy -WasmHost=static -WasmDeployPrefix=<id>` writes a full
deploy plan for you but never uploads anything. See [Deploy.md](Deploy.md).

**Embedding in another site:** the embedding page must also be cross-origin isolated, the iframe needs
`allow="cross-origin-isolated"`, and the game's host must send `Cross-Origin-Resource-Policy: cross-origin` (the templates do). On a portal that shows the game in its own iframe (itch.io), turn on the portal's option
(itch.io: Edit game > Embed options > SharedArrayBuffer support): see
[Cross-origin isolation by host](Deploy.md#cross-origin-isolation-by-host).

## 7. Multiplayer

Browsers can't send UDP or open listening sockets. The web build's socket layer sends each UDP datagram as a WebSocket
message to a small relay, `ws_relay.py`. The relay forwards it as real UDP to the server and sends the replies back. The
engine's UDP net driver, sessions and travel work unchanged. The server is an ordinary Windows listen or dedicated
server, which sees each browser as a normal UDP client.

**Browsers can't host.** Binding a fixed port is refused (except the LAN beacon port), and listening is not supported,
so hosting checks return false. TCP stream sockets are not supported either.

### Join a LAN server

1. Start the server (a Windows build of the same game) as usual, for example on `192.168.1.20:7777`.
2. On the machine with the browser, start the relay:

   ```bat
   Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe -I Engine\Platforms\Wasm\Build\Tools\web\ws_relay.py
   ```

   By default it listens on `127.0.0.1:8889` and relays only to loopback and private addresses (`127.0.0.0/8`,
   `10.0.0.0/8`, `172.16.0.0/12`, `192.168.0.0/16`, `100.64.0.0/10`).
3. Serve and open the game from the same machine (for example with `serve.py` on `127.0.0.1`). By default the game looks
   for the relay at the page's host on port 8889 (`ws://`, or `wss://` on an `https` page).
4. Join through your game's UI, or with the `open 192.168.1.20:7777` console command. In Development you can also use
   `?args=192.168.1.20:7777`.

**LAN discovery** works too. The game's LAN beacon queries (UDP port 14001 by default, `[LANSession] LanAnnouncePort`) go
through the relay's `/beacon` channel and are broadcast on the relay's network. Use `--beacon-port <n>` if your game uses
another port.

### Join a remote server

- Let the relay reach the server's address with `--allow <network>`, for example `--allow 203.0.113.0/24`. Setting
  `--allow` replaces the default list, so add the private ranges again if you still need them.
- If the relay is not on the page's host or port 8889, tell the game where it is with `-WebRelay=<host>:<port>`. Shipping
  pages drop this from `?args=`, so put it in the **Page Args** setting (`PageArgs`) instead. Keep the default
  `-TaskGraphUseDynamicThreadCreation=1 -oversubscriptionratio=1.25` in that setting too.
- An `https` page can only reach `wss://`. Start the relay with `--tls-cert <pem> --tls-key <pem>`.
- The relay accepts pages served from its own IP address, loopback or machine name. Any other site must be listed with
  `--origin https://games.example.com`. This stops other web pages from using your relay to reach your network.
- To share one relay with other machines, use `--bind 0.0.0.0`. Note that this lets them send UDP into your network
  (within `--allow`).

HTTP requests from the engine are off on the web (`bUseNullHttp=true`): engine HTTP calls fail at once. A game that needs a
web backend calls JavaScript from the page (see [PageContract.md](PageContract.md)).

## 8. Shaders and pipelines on the web

- **WGSL text only.** WebGPU accepts shaders only as WGSL source text, never as precompiled GPU binaries. The cook
  translates every shader to WGSL, and the browser compiles it for the player's GPU on their machine.
- **First-use cost.** The browser compiles a render pipeline the first time something draws with it. The web renderer
  does this in the background and skips that draw until it's ready. New things (a menu, a HUD element, an effect) can
  therefore be missing or flicker for a few frames the first time they appear in a session. Firefox compiles one
  pipeline at a time, so its first start is much slower.
- **Prewarm lists fix this.** Record the pipelines your game uses, and the game compiles them at start-up, during the map
  load, before they are drawn:
  1. Run a Development build with `?args=-WebGPUPipelineRecord` and play through the menus and maps. Each new pipeline is
     logged as `UE_PIPELINE <shader format> <json>`.
  2. Save the console log. The harness writes `console.log` for you, for example:

     ```bat
     %USERPROFILE%\ue-web-venv\Scripts\python.exe Engine\Platforms\Wasm\Build\Tools\web\webrun.py run --stage <OutputFolder>\Wasm --fixture boot --args=-WebGPUPipelineRecord --out <dir>
     ```

     Write `--args=` with the `=`: a value that starts with `-` is otherwise read as an option.
  3. Merge the logs into the project's lists:

     ```bat
     Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe -I Engine\Platforms\Wasm\Build\Tools\web\pipeline_list.py --out <Project>\Build\Wasm\PipelinePrewarm <console.log> [<more logs>]
     ```

     This writes one `PipelinePrewarm-<shader format>.jsonl` per tier. Several runs add up. `--replace` starts fresh.
  4. Package again. UAT stages each tier's list, and a player downloads only their tier's list.

  `Wasm.PipelinePrewarm` (default `1`) turns prewarming on or off. `Wasm.PipelineReportSeconds` (default 5) sets how often
  the log reports draws skipped while waiting for a pipeline. Use those reports to find gaps in your list.
- The engine's usual shader pipeline cache is off on the web (`r.ShaderPipelineCache.Enabled=0`). Prewarm lists replace
  it.
- If the cook can't translate a shader, it ships an empty stub and the game logs `Using a stub ... shader`.
  `-WebGPUPipelineLog` and `-WebGPUPipelineTimes` log pipeline creation.

## 9. Known limitations

- This preview needs an agent doing the work, and emscripten installed for every project, content-only projects included. A
  content-only project runs the engine's UnrealGame; one that enables a code plugin the engine does not enable by default
  gets a temporary game target, and an installed engine compiles it against its precompiled web modules.
- Firefox runs the forward tier. Chrome on Linux needs the Vulkan switches. Most phones lack the BC textures a default
  cook needs.
- Memory is 64-bit WebAssembly with a 512 MB initial (the link's default) and a 4 GB maximum heap.
- Game JavaScript linked into the glue (EM_JS, EM_ASM, a --js-library, --pre-js or --post-js): on wasm64 emscripten turns a
  64-bit value into a Number only for a pointer (`p`) parameter of a JS library function with a `__sig`, a 64-bit (`j`)
  parameter of one that also sets `__i53abi`, an EM_ASM pointer argument, a pointer read with `getValue(Ptr, '*')`, and the
  pointer an export returns when the export is in emscripten's own signature list or in `-sSIGNATURE_CONVERSIONS`. Every
  other 64-bit value arrives as a BigInt: EM_JS pointer and 64-bit parameters, an EM_ASM `long`, `size_t` or `int64`
  argument, a `j` parameter without `__i53abi`, a pointer or 64-bit parameter of a function without a `__sig`, the pointer
  your own exports return, and `HEAP64` or `getValue(Ptr, 'i64')` reads. Take addresses as double, or convert them with
  `Number()`, before indexing a heap view or passing them to a runtime helper (`UTF8ToString`, `getValue`, ...), and index a
  view by dividing by its element size (`HEAP32[Ptr / 4]`, `Atomics.add(HEAP32, Ptr / 4, 1)`), which is right at any address.
  Never shift an address with `>>`: it is negative above 2 GB, and emscripten rewrites only the outermost shift of a heap
  index (`(Ptr >> 2) + i` stays wrong) and never an Atomics index; `>>>` is right only below 4 GB, so not on a Memory64 build
  (`-NoWasmLowerMemory64`) whose heap passes 4 GB. With 2 GB heap addressing (on by default) a BigInt heap index throws a
  TypeError, and emscripten treats any variable named `heap` or `HEAP` as a heap view (`heap[Key]` becomes
  `heap[Key >>> 0]`), so give other objects other names.
- Chrome stops creating Web Workers at about 76. The page's default arguments make the task graph create threads on
  demand and keep its standby workers few (`-TaskGraphUseDynamicThreadCreation=1 -oversubscriptionratio=1.25`). Keep
  them if you change **Page Args**; a ratio of 1 leaves no standby worker, and a worker task that waits on another task
  can then deadlock.
- The deferred tier is multi-pass (WebGPU has no framebuffer fetch). On a desktop-class GPU it still costs less GPU time
  than forward, which draws a depth prepass and a separate shadow pass; on phones it is still being measured. The GPU
  check's thresholds are placeholders until more hardware is measured.
- The mobile forward tier, now the fallback, renders reflections wrong: metal lit by a Reflection Capture draws black,
  and some scenes get an orange cast. The mobile deferred tier and native mobile forward are not affected. A fix is in
  progress.
- Desktop tier (experimental, not part of this preview; with it, Lumen on the web): no Nanite, no ray tracing, no 64-bit
  image atomics. Lumen reflections are off (`r.Lumen.Reflections.Allow=0`). It uses TAA rather than TSR by default
  (`r.AntiAliasingMethod=2` in `[WebGPU.SM5]`). Medium is the only quality level tried.
- Missing fog or shadows, or geometry hidden by fog, can happen where a pass reads a depth texture that may also be
  written. A renderer fix is in progress. `ShowFlag.Fog 0` hides the fog symptom.
- Engine HTTP is off. There are no raw sockets: UDP works only through the relay, there is no TCP, and the browser can't
  host. Online subsystems that need native sockets don't run.
- `-messaging` (the message bus Session Frontend uses) is off: a page can't bind fixed ports, join multicast or accept
  connections, so no messaging transport starts, and Session Frontend can't see a web session. A build started with
  `-messaging` logs a warning saying so; a launch through UAT drops the argument. Use Unreal Insights through
  `ws_relay.py` instead ([Debugging.md](Debugging.md#unreal-insights)).
- Audio is decoded from RAD Audio (the default web format), Bink Audio, Opus, ADPCM or PCM; there is no Vorbis
  decoder. Sound starts only after the player clicks or presses a key (browser rule). The **Start Mode** `Click`
  setting makes that click part of the start.
- Copy, cut and paste in text fields and the console use the browser's clipboard with Slate's shortcuts (Ctrl+C, Ctrl+X,
  Ctrl+V, Ctrl+Insert, Shift+Delete, Shift+Insert), with no permission prompt (the page's copy and paste events:
  [PageContract.md](PageContract.md#the-clipboard)). On a Mac use Ctrl, not Command: Command+C and Command+V don't reach Slate
  on the web yet. A Slate menu's Paste pastes the game's own last copy.
- Keep `AllToolsets` and the toolset plugins off in projects you package for the web: they are game feature plugins, and
  the Wasm cook then fails with "Asset manager settings do not include a rule for assets of type GameFeatureData" (earlier
  builds crashed the cook in a toolset). [Make a project](#make-a-project) has the `.uproject` entries and the
  **Edit > Plugins** steps.
- No virtual shadow maps on either web tier: they need Nanite, which the web platform does not support, so shadows render
  with cascaded shadow maps even in a project that sets `r.Shadow.Virtual.Enable=1` (the Third Person and First Person
  templates do).
- iOS: use a Shipping build for gameplay. The installed (Launcher) engine builds games in DebugGame, Development and
  Shipping only; a source build can also build Test. With a Development build, compiling the game's code alone holds
  about 913 MiB and Safari closes the tab about 12 s in; a Shipping build's takes about 540 MiB (Lyra). A Test build runs
  a large map but peaks at about 1.8 GiB; it is for your own devices only, never for players ([Shipping.md](Shipping.md)). Moving from Test to Shipping loses the map on the command line (Shipping ignores it, so set the **Game Default Map** in
  **Project Settings > Maps & Modes**) and the console (unless the target sets `bUseConsoleInShipping`). Logging is off in
  both Test and Shipping unless the target sets `bUseLoggingInShipping`; the `WebGPU tier:` line prints in every
  configuration.
- iOS, reloading: reloading a large game's page in Safari on an iPhone can close the tab. The reload keeps the same page
  process, and the memory the old page held is not yet returned when the new page starts, so the process passes the
  phone's limit (about 2 GB; Lyra holds about 1.6 GB once loaded). Close the tab and open the game again instead of
  reloading. Locking the phone and switching apps don't close it (when iOS has reclaimed a page in the background, it
  reloads it in a fresh process, which starts normally).
- Safari, under investigation: Safari 26.6 on macOS does not load a large project's Test build (Lyra), because the
  JavaScript engine's memory grows past about 5 GB within 30 s and the tab is closed. On iPhone, Safari draws the 3D
  scene black with no WebGPU errors, while the same build draws it in Chrome on macOS.
- Projects that use the GeoReferencing plugin need emscripten's exception-enabled libc++
  (`Build/BuildThirdParty.py libcxx-eh`) until the shared SDK caches include it.
- Web (Wasm): in a World Partition level, a RecastNavMesh without Fixed Tile Pool Size uses the tile pool saved with the
  RecastNavMesh actor, sized from the bounds the editor registered when the level was last saved (the editor clips them to
  the loaded regions); a large level can save hundreds of thousands of tiles (50 MiB of heap at 303,960 tiles). With
  Runtime Generation set to Dynamic, a pool smaller than the bounds registered at load is recreated bigger before any
  navigation data streams in (LogNavigation warning 'Recreating dtNavMesh instance ... the registered bounds need N
  tiles'); when bounds that stream in later need more tiles than the pool holds, it is rebuilt bigger, which drops the
  navigation data streamed in so far (at Log verbosity, 'Navigation bounds changed, rebuilding navmesh'). For web
  projects, on the RecastNavMesh enable Fixed Tile Pool Size, set Tile Pool Size to what the level needs (for example
  4096), then rebuild paths and save; the fixed pool applies from the next load ([Troubleshooting.md](Troubleshooting.md)).

## 10. Troubleshooting

| Problem | Fix |
|---|---|
| Build fails SDK validation for Wasm | Install emsdk 6.0.10, then run `emsdk activate 6.0.10 --permanent` (on Windows; on Mac and Linux, start the editor from a terminal that ran `source ./emsdk_env.sh` (or exported `WASM_EMSDK_ROOT`)), or set `WASM_EMSDK_ROOT` to that emsdk if `EMSDK` names another version. If you use AutoSDK, sync `Host<OS>/Wasm/6.0.10` and leave `WASM_EMSDK_ROOT` and `EMSDK` unset. Check the `Looked at:` folder (UnrealBuildTool `-Verbose`) for a stale `EMSDK` (section 2). Restart the editor. |
| Blank page or `SharedArrayBuffer is not defined` | You opened the file from disk, or the server lacks COOP/COEP. Use `serve.py`, the `Play_` launcher, or Launch On. |
| `crossOriginIsolated` is `false` on your host | Add the headers from section 6, or turn on `bInjectIsolationHeaders`. |
| "This browser has no WebGPU" on Linux Chrome | Start Chrome with `--enable-features=Vulkan --use-angle=vulkan`. |
| The page says the browser can't run the game | A check failed (WebGPU, cross-origin isolation, texture formats, memory). Open `?compat=1` for the reason, and use a current Chrome, Edge or Safari. |
| A message about texture formats | The GPU lacks `texture-compression-bc` (Apple GPUs, phones). **Required Texture Features** must match what the cook produces. |
| IoStore read errors, "bad header", corrupt data | The host compressed a range response, or answered a range with `200`. Turn off on-the-fly compression, serve `.br` only for whole files, and check with `webdoctor.py`. |
| The wasm compiles slowly (not streaming) | The host sends `.wasm` with a MIME type other than `application/wasm`. |
| Stuck at a loader error after uploading a new build | The host cached an old `index.html` or page script. Send `Cache-Control: no-cache` on every URL. |
| Pauses or a hang early in start-up | Chrome's Worker limit. Keep `-TaskGraphUseDynamicThreadCreation=1 -oversubscriptionratio=1.25` in **Page Args**. |
| Never gets the deferred tier | Check that the project does not set `bTargetMobileDeferredTier=False` (`wasm-tiers.json` must list the deferred tier), and that the device is desktop-class. Try `?tier=deferred` and look for the engine's tier lines in the console. |
| Never gets the desktop tier | Expected: it is experimental and runs only with `?tier=desktop` on a stage cooked with `bTargetDesktopTier=True` (`wasm-tiers.json` lists `SM5`) and a GPU with the features in section 1; in a Linux browser only with `-WebGPUSM5` in a Development `?args=`. Look for the `-WebGPUSM5:` lines in the console. |
| An old build keeps loading after a restage | Load with `?sw=0` or clear site data (section 5). Make sure the stage was packaged (`-package`). |
| `SW CACHE_PUT_FAILED` / `SW STORE_BROKEN` in the console | The browser's storage quota for the site is full. The game still loads from the network. Free space or allow persistent storage. |
| Elements missing or flickering the first time they appear | Pipelines compiling on first use. Add a prewarm list (section 8). |
| Call stacks show `wasm-function[123]` | Development: rebuild with `-WasmKeepNames` (section 3). Shipping: symbolize with the map from `Wasm-Debug`: `Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe Engine\Platforms\Wasm\Build\Tools\deploy\symbolize.py --symbols <OutputFolder>\Wasm-Debug\<Project>\Binaries\Wasm\<Game>.js.symbols stack.txt` |
| Multiplayer: `WEB SOCKETS relay error` / `relay closed` | Make sure the relay is running and reachable at the page's host on port 8889, or set `-WebRelay=`. If the relay logs `refused`, the server address is outside `--allow`. If it logs `refused_origin`, add the page's site with `--origin`. An `https` page needs a `wss` relay (`--tls-cert`/`--tls-key`). |
| Link fails on undefined `opus_*` | Voice links the libOpus the platform ships (`Engine/Platforms/Wasm/Build/ThirdParty/libOpus`). If your engine lacks it, build it with `Engine/Platforms/Wasm/Build/BuildThirdParty.py libOpus`; the script finds emscripten through `--emsdk`, `WASM_EMSDK_ROOT` or `EMSDK` (section 2). Do not deny `OnlineSubsystemUtils` on Wasm instead: that removes `IpNetDriver`, and the game can no longer join a server (section 7). |
| The cook fails with "Asset manager settings do not include a rule for assets of type GameFeatureData", or (in earlier builds) crashes in a toolset (`ToolsetRegistry`, `FObjectFunctionToolCall`) | `AllToolsets` or toolset plugins are on. Turn them off in the project (section 9). |
| The link runs out of memory | Link one target at a time, and cut unused plugins and modules. |
| The deploy plan is blocked by the release scan | Package with `-clientconfig=Shipping`, and keep debug files in `Wasm-Debug`. |

More detail: [Troubleshooting.md](Troubleshooting.md), [Debugging.md](Debugging.md), [Deploy.md](Deploy.md),
[PageContract.md](PageContract.md).
