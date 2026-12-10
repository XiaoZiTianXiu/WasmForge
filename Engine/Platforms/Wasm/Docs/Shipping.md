# Shipping an Wasm build

## Configurations

| Configuration | Use | Page `?args=` from links | Release scan |
|---|---|---|---|
| Development | daily work, profiling, the harness | all (`QueryArgs` default) | blocked: source paths and asserts with file names are in the wasm |
| Test | measuring a near-final build in-house, from a source build (the installed engine builds DebugGame, Development and Shipping only). **Not for players** | safe list only | as Shipping |
| Shipping | anything public; phones with the installed engine | safe list only (a `/Game/` map, `-culture=`, `-WebQualityPreset=`, `-WebScreenPercentage=`; the engine ignores the map) | must pass |

Package a public build with `-clientconfig=Shipping`, and release only Shipping builds. Development stages are blocked by
`deploy.py` on purpose.

**A Test build is not secure for players.** It keeps developer access that Shipping compiles out: the engine's console and
debug commands, checks and their messages, and switches such as tracing. `window.ueExec`, which runs any console command for
any script on the page (an extension, a third-party script, a compromised host), is in Development and Debug builds only; a
Test target that needs it (the web harness's `exec=` steps) opts in with `GlobalDefinitions.Add("UE_WASMPAGE_EXEC_IN_TEST=1")`.
A link's diagnostic switches (`?harness=1`, `?saved=`, `?swranges=`) count only on a page whose `ue-query-args` is `all`
(Development) or on the harness's own runs. It is for measuring a near-final build
on your own machines and devices, not for a public site.

With the installed engine, test on phones with Shipping. Moving from Test to Shipping loses the map on the command line (Shipping ignores it, so set the **Game Default Map** in
**Project Settings > Maps & Modes**) and the console (unless the target sets `bUseConsoleInShipping`). Logging is off in
both Test and Shipping unless the target sets `bUseLoggingInShipping`; the `WebGPU tier:` line prints in every
configuration.

## What UAT stages

`BuildCookRun -platform=Wasm ... -stage -package` (or Package Project) writes:

- `index.html` and the page scripts (`wasm-loader.js`, `wasm-play.js`, `wasm-compat.js`, `wasm-strings.js`,
  `wasm-debug.js`, `wasm-harness.js`), `sw.js`, `_headers`, `favicon.png`, the web app manifest `manifest.webmanifest` and
  its icons (`app-icon-192.png`, `app-icon-512.png`, `apple-touch-icon.png`; only with `bInstallable`, opt-in); the project's own
  `<Project>/Build/Wasm/Template/` overrides any of them file by file;
- `<Project>/Binaries/Wasm/<Game>.js` and `.wasm`;
- the containers (`.utoc`/`.ucas`, `.pak`) under `<Project>/Content/Paks`, Oodle Kraken by default (the web decodes Oodle;
  the default); `bCompressContainers=False` stages them raw, with Brotli carrying them on the wire;
- `<file>.br` Brotli siblings of the big files (quality from `BrotliQualityRelease` / `BrotliQualityDevelopment`);
- `wasm-manifest.json` (every file with size and sha1) and `wasm-cache.json` (what the service worker caches);
- `UECommandLine.txt`, `wasm-tiers.json` when a tier beyond forward (the deferred tier, or the experimental desktop
  tier) is cooked.

Files that never go public move to `<stage>-Debug` beside the stage (same relative paths): the symbol map, UAT's file
manifests, and loose third-party software records (`.tps`) that a folder staged as NonUFS carries. Keep that folder with
the build: it symbolizes crash stacks (`Build/Tools/deploy/symbolize.py`) and keeps the records.

`<stage>.lock` beside the stage folder, and beside the folder `-archive` copies it into, is the lock that one UAT command
or web tool at a time holds while it works on that folder. It holds no lock once they end and is no part of the site: do
not upload it.

Loose folders the web never loads (the debug font, the GPU dump viewer, the project's splash images) are removed before the
lists are written. `check_stage.py <stage>\Wasm` checks the result.

## Page settings

Project Settings > Platforms > Wasm (section `/Script/WasmTargetPlatform.WasmTargetSettings`): title, start mode
(`auto` or `click`, the gesture browsers need for sound and pointer lock), key hint, end link, branding (theme and cover
colours, splash image, favicon), installing the game (`bInstallable`, short name, icon, display mode, orientation:
[PageContract.md](PageContract.md#installing-the-game-progressive-web-app)), compatibility rules (minimum CPUs and memory, texture formats, phones: warn, block or allow,
the native-build link), persistent storage, the renderer tiers, Brotli quality, container compression. Each set key becomes a
`<meta>` in the staged `index.html`; [PageContract.md](PageContract.md) lists them all.

## Size

The first visit downloads everything the boot reads; later visits read from the service worker's cache. To cut it, follow the
trim skill (`Engine/Extras/AgentTools/Skills/unreal-trim/SKILL.md`): cut plugins and modules the game
does not use, cook only the maps it ships, drop unread content, order containers so what boot needs comes first
(`-WasmRelayoutDir=` takes the skill's relaid containers at staging).
