# The Wasm page contract

How the page (`Engine/Platforms/Wasm/Build/Template`) and the engine talk to each other, for projects, harnesses and agents.
Everything here also works in Shipping: nothing depends on the engine log.

## Syntax floor

Every script of the page template (`sw.js`, the `wasm-*.js` files) and every inline script of `index.html` parses as
ES2020 (`?.` and `??` are in; `??=`, `||=`, numeric separators, class fields and the regular-expression
`d` and `v` flags are not) and has no regular-expression lookbehind (`(?<=`, `(?<!`; Safari before 16.4 cannot parse it).
A browser below the floor runs none of the script that holds the newer syntax, so the page never shows its card and stays on
"Starting..." (`PAGE SCRIPTS_NOT_RUN` in the console). `Build/TemplateTests/syntax_floor.mjs`, a step of `page_smoke.mjs`,
checks this with acorn pinned to ES2020: the emsdk's (`upstream/emscripten/node_modules/acorn`), found through `UE_ACORN`
(its `acorn.mjs`), `WASM_EMSDK_ROOT`, `EMSDK` or the emsdk of the Node that runs the test. It checks syntax only, not built-ins
(methods and globals) newer than ES2020. A project's own page scripts follow the same floor.

## Page settings (`<meta>` in `index.html`)

UAT stages the template and fills `%UE_PROJECT%` (the folder of the game's `.js` and `.wasm`) and `%UE_TITLE%`. A project can
change the other settings in its own copy of the template.
The template's head holds one `<!--UE_HEAD_INJECT-->` marker, on its own line inside `<head>`: the tags the packager adds after staging (`-WasmAddTextureSet`'s
`ue-texture-sets`) go on the line after it. A project's own template (`Build/Wasm/Template/index.html`) should add the marker
inside its `<head>`: without one the tag goes before its first `</head>` and the package warns to add it; more than one marker
(or no marker and no `</head>`) stops the package with an error naming the page. `-WasmAddTextureSet` in
`-AdditionalPackageOptions` is split like a command line: a path with spaces needs double quotes.
`ue-texture-sets` lists a stage's texture sets in order of preference: the page plays the first set whose WebGPU features the adapter has, except on a phone or tablet (an Android or iOS browser, an iPad in desktop mode included), which plays the first set with `texture-compression-astc` that the adapter fully supports ahead of a BC set listed before it, since ASTC's color textures take less GPU memory; `?textures=<name>` plays the named set on any device.

| Meta | Default | Meaning |
|---|---|---|
| `ue-project` | `%UE_PROJECT%` | the project name; a page without one shows an error card |
| `ue-args` | `-TaskGraphUseDynamicThreadCreation=1 -oversubscriptionratio=1.25 -NoLogThread` | UE switches every load gets (Chrome stops at about 76 Workers; 1.25 keeps a standby worker per task queue inside the pthread pool) |
| `ue-max-dpr` | `1` | device pixels per CSS pixel for the render target |
| `ue-touch-dpr` | `2` | a touch screen's (touch points and a coarse pointer) render target: at least this many device pixels per CSS pixel, at most the device's, the density a native phone build gives the game; the 3D scene keeps the `ue-max-dpr` resolution (`Module.sceneScale`). `1` gives a touch screen the `ue-max-dpr` render target, as before |
| `ue-start` | `auto` | `auto`: the cover lifts when the game is ready; `click`: it waits for a click (the gesture for sound and pointer lock) |
| `ue-start-gate` | `auto` | when the page may start loading ([The start gate](#the-start-gate-ios-link-previews)): `auto` (the gate on iPhone and iPad only), `tap` (on iPhone and iPad, always wait for one touch or key), `focus` (the gate on every device), `off`; `?startgate=` overrides it |
| `ue-hint` | empty | key hint shown while playing, `Esc=Menu;Tab=Controls`; none by default |
| `ue-gpucheck` | `0` | `1`: the first-visit GPU check picks a starting resolution (`-WebScreenPercentage=`) |
| `ue-native-build` | absent | an absolute `http` or `https` URL (a native build, a store page; anything else is ignored): every card that says the game can't run in this browser, on this GPU or on this device offers it as a link ("Get the downloadable version", a new tab, `rel=noopener noreferrer`), and the Linux text that names the Chrome flags names it too. Empty: the cards are as without it |
| `ue-min-cpus`, `ue-min-memory-gb` | `4`, `8` | below these the player gets a warning (the game still starts) |
| `ue-texture-formats` | `texture-compression-bc` | WebGPU features the cooked textures need; a GPU without them stops with a message |
| `ue-mobile` | `warn` | phones and tablets: `warn`, `block` (stop before the download) or `allow` |
| `ue-browser-advice` | empty | the line non-Chrome browsers read; empty: the built-in one; `none`: no line |
| `ue-args-<browser>` | empty | arguments for one browser only (`firefox`, `chrome`, `safari`, `edge`) |
| `ue-query-args` | `safe` (UAT: `all` in Debug/Development, `safe` in Test/Shipping) | what a link's `?args=` may pass (setting `QueryArgs`): `all`; `safe` (a `/Game/` map, `-culture=`, `-WebQualityPreset=`, `-WebScreenPercentage=`; the rest dropped with a `PAGE ARGS` line); `off` |
| `ue-persist` | `load` | when to ask for persistent storage: `load`, `ready` (after `ue-ready`) or `never` |
| `ue-threads-ios`, `-android`, `-desktop` | `single`, `threaded`, `threaded` | the engine's threading on that class of device (settings `IOSThreadingMode`, `AndroidThreadingMode`, `DesktopThreadingMode`): `single` passes `-nothreading`; the class is the device profile's (`wasm-profile.js`: iOS includes iPadOS's desktop-class Safari; `?profile=` forces one) |
| `ue-sound-ios`, `-android`, `-desktop` | `1`, `1`, `1` | sound on that class (`bIOSEnableSound`, ...): `0` passes `-nosound`. Single-threaded, the mixer runs on its own audio thread where the page runs it (`ue-audio-thread`; on WebKit 26 or earlier only with `ue-audio-thread-ios26` `1`), else on the game thread, where it can stutter on shader compiles and long frames |
| `ue-audio-thread` | unset; UAT writes `1` | single-threaded iOS with sound (`bSingleThreadedAudioThread`, on by default): `1` runs the mixer on one pthread of its own (`-WebAudioThread`, so sound plays on through long frames; the iOS pthread pool grows by one), except where `ue-audio-thread-ios26` keeps it off; `0` keeps it on the game thread everywhere (`-NoWebAudioThread`). With no tag the device profile's `audio=thread` asks for it (the same WebKit 26 rule applies). `?audiothread=1\|0` overrides both tags. UAT writes both tags on every stage, so the settings are the way to choose: UAT replaces a `1` or `0` written as `<meta name="..." content="...">` in a project's own copy of the template (one written into a page after staging lasts). `WEB_THREADS` names what decided in `why.audioThread`, present on the iOS class when it runs single-threaded: `query` (the link), `meta` (this tag's `0`, or its `1` on a forced `?profile=ios`), `ios27` (this tag's `1` on WebKit 27 or later), `ios26` (kept off by the WebKit 26 rule), `ios26-setting` (on WebKit 26 because `ue-audio-thread-ios26` is `1`), `profile` (the device profile's `audio=thread`), `none` (nothing asked for it), `?sound=0` or `sound` (asked for, but there is no sound: the link or the sound setting) |
| `ue-audio-thread-ios26` | unset; UAT writes `0` | `bUseAudioThreadOnIOS26AndBelow`: on an iPhone or iPad whose WebKit is 26 or earlier the audio thread stays off unless this is `1`, because there that Worker's own instance of the module took a template-size Development build's tab past the browser's memory cap during engine start (WebKit 27 does not pay for it). WebKit 26 or earlier: no `WebAssembly.Suspending` (WebKit 27 has it), or a test that fails, on the device's own iOS check (an iPhone or iPad user agent, or a Mac one with touch: iPadOS's desktop-class Safari); a forced `?profile=ios` on a desktop, Safari 26 on a Mac included, always takes the WebKit 27 path. Every build configuration follows it: Test and Shipping start without the thread on iOS 26 too (memory headroom), and `1` for them is `1` for Development as well (there `?audiothread=0` keeps it off). A page staged before this tag existed has none, so the rule applies to it as soon as its scripts are this version; a project's own older `wasm-profile.js` ignores the tag and keeps the audio thread wherever `ue-audio-thread` says `1` |
| `ue-pool-ios`, `-android`, `-desktop` | `0` | the pthread pool size on that class (`IOSPthreadPoolSize`, ...); `0`: automatic (the build's `PthreadPoolSize` expression: iOS 1, or 3 with `?threads=1`; Android 24; desktop W+27; the page passes 1 on an iOS that refused `?threads=1` and 1 on a class set single-threaded off iOS, each plus 1 for the audio thread and plus 1 where Saved is on OPFS (the OPFS proxy thread; the engine's rule: OPFS off iOS unless `?saved=memory`, and on iOS with `?saved=opfs`, where the page also sizes the single-threaded pool), and 3 on an iOS set threaded, and on a desktop start with the mobile tiers' worker cap (`-WebWorkerThreads=2`) 29, W+27 for its 2 workers: `PAGE THREADS pool 29 ...`); a device profile's `pool=N` wins over it. The page hands it to the expression as `window.ueProfile.poolSize` and logs its choice as `WEB_THREADS {json}` |
| `ue-pool-first`, `ue-pool-batch` | `16`, `8` | the thread pool's start-up load: the game starts once the first `ue-pool-first` pool Workers have the module; the rest load `ue-pool-batch` at a time after them (`0`: all before the start, Emscripten's own behaviour) |

**The data cache (sw.js)** keeps one cache per page scope (`ue-data-v2:<path>`), skips storing a file that would not fit the
origin's quota (the page then shows a one-line notice and the file comes from the network), and reports its state at
`<scope>/__sw`. **Kill switch:** serve `wasm-cache.json` as `{"sw": "off"}` and the page unregisters the workers, then deletes
its own folder's cache (`PAGE SW_OFF`; a worker that sees the navigation may delete it first), and the load runs uncached:
without the listing the page finds the game script by name (a HEAD for `<Game>.js`, then
`<Game>-Wasm-Shipping.js`, `-Test.js`, `-DebugGame.js`; `PAGE SCRIPT unlisted: <url>`), so a Shipping stage starts too (UE-412638).
The page does this as soon as it reads the switch: with the isolation fallback (below) in the fallback's step, before the
compat check (without the worker that page is not isolated, so the check stops every such visit), otherwise right after it
reads `wasm-cache.json`, before the texture-set check. The GPU probe starts earlier, so the stop message of a GPU card can
reach the worker before the page knows the switch. A visit that stops before that read for a reason the switch does
not cause (an unsupported browser on a host that sends the isolation headers, a missing project or `wasm-manifest.json`)
deletes nothing; none of those checks reads the cache, and the next visit that gets past them deletes it. Before it
unregisters, the page posts `{type: 'off'}` to the workers of its folder (and the one that controls it); from the switch on
(its own read of `{"sw": "off"}` or that message) a worker of this version fails every open of its cache, so a job it queued
earlier (a store, the prune, the HTTP cache copy check 5 s after a visit's ready) cannot make the cache again after the delete
(UE-412033: it did, about 5 s after the previous visit's ready). A worker of an older version ignores the message and can make
the cache again while its tabs stay open; the next visit deletes it. The page waits for the unregisters at most 1 s before it
deletes, and a controlled page waits for the whole turn-off at most 2 s before its one reload. Apart from `off`, a page that
turned the data cache off posts nothing more to a worker (an older worker's message handler opens the cache). The page
unregisters every worker on the origin, as `?sw=0` does, but deletes only its own folder's cache: another folder's game keeps
its cache and registers its worker again on its next visit (unless its own switch is off).

**Isolation fallback**: a host that cannot send COOP/COEP (a plain static host) sets `<meta name="ue-sw-isolation"
content="1">` (setting `bInjectIsolationHeaders`). A non-isolated load then registers `sw.js?isolate=1`, which adds COOP and COEP
to the game page's navigation (its folder or that folder's `index.html`) and its Worker scripts, and COEP and CORP to the
files it serves, and reloads once (remembered for the tab in `sessionStorage`); a load that is still
not isolated shows the compatibility message. `webdoctor.py` says whether a host needs it.

**Error reports** (off by default; [CrashReporting.md](CrashReporting.md)): `ue-crash-url` (setting `CrashReportUrl`, https
only; http on `localhost` or `127.0.0.1` for a local receiver) receives one crash report per page load when the game stops, in
every build configuration; empty (the template's value, and what a project without the setting stages), the page sends
nothing anywhere, never shows "Send a report", and a pthread's stop (`UE_CRASH_STACK`, Emscripten's "sent an error!") or
an unhandled wasm rejection does not stop the page. `ue-crash-format` (setting `CrashReportFormat`): `json` (default) or `crc`;
`crc` is CrashReportClient's Data Router upload, a zlib-compressed CR1 container of `CrashContext.runtime-xml` (the engine's crash
context: written by the engine before it aborts, or completed by the page from the JavaScript stack for a wasm trap or an
Emscripten abort) and `WasmCrashInfo.json`, posted as `application/octet-stream` with the query
`AppID=CrashReporter&AppVersion=<engine version>&AppEnvironment=<Dev|Release>&UploadType=crashreports&UserID=||`; `json` is
one JSON POST of `WasmCrashInfo.json`'s fields and `context`. `credentials: 'omit'` and no Referer either way.
`ue-crash-detail` (setting `CrashReportDetail`) says what a report holds, with CrashReportClient's meaning: `minimal` (the
setting's and the template's default, and a page without the meta) is the allowlisted report below; `standard` is what
CrashReportClient sends from a desktop game: the engine's whole context, with its IDs (`LoginId`, `MachineId`, `EpicAccountId`)
only when the player ticked "Allow us to contact you" in the send dialog, so never under consent `always` or for an ensure,
the user name only for an internal build (else empty), the command line as the page's own options (as a minimal report; `CommandLineRemoved` when there are none outside an internal build), the game's log of this page
load as `<Project>.log` (`crc`) or `log_text` (`json`), masked by the page's line mask, as the project's `[CrashReportClient]`
`bSendLogFile` says (UAT writes it as `ue-crash-send-log`, default `1`), and `UserID=<LoginId>|<EpicAccountId>|` (`||` without the tick)
([CrashReporting.md](CrashReporting.md#what-leaves-standard)). Under either, `UserDescription` and `bAllowToBeContacted` are
the send dialog's, once each. What leaves under `minimal` is
a list of fields ([CrashReporting.md](CrashReporting.md#what-leaves)): the context is rebuilt from the report's IDs and
type, the build, the memory figures, `RHI.RHIName` and `RHI.FeatureLevel`, the browser's name, major version and OS, the
`<ErrorMessage>` reduced to the engine's `[File:] [Line:]` line (or a wasm trap's kind in words; any other message is sent
empty), the `<CallStack>`'s frames with each URL as its file name, plus `<PCallStack>`, and a `<CommandLine>` of only the
switches the page chose for the device, each with the value shape the page writes (threading, sound, canvas size, tier,
quality, frame rate, workers, language: [CrashReporting.md](CrashReporting.md#command-line), `reportSwitches`); `WasmCrashInfo.json` (version 3)
holds the kind, the context's type, GUID, error message and call stack, the project's name and the staged binaries' file
names and sha1s. No LoginId, MachineId, EpicAccountId, user name, any other argument, folders, activity hint, session, engine or
game data, GPU name, log, engine line, page address or `mismatches` list leaves. Wasm traps, Emscripten aborts and script
errors are reported (kind `abort` or `page`) as well as the classified kinds. The report is built when the game stops, under
both consents. `ue-crash-consent` `ask` (default, `bCrashReportAsksFirst`): the error card offers "Send a report" and nothing
leaves before the click, which uploads the report built at the stop, with one muted line under the buttons (`#report-note`)
naming what the report holds (standard: "the game's error report (where the error happened and its call stack, the game's
name and version, its settings and memory figures, the ID the game keeps for this browser, and your account ID if you signed
in and allow us to contact you), your browser's name and version, the game files' checksums[ and the game's log]"; minimal: "where the error happened and its call stack, the game's name and version, your browser's name
and version, the web graphics tier, memory figures, the game files' checksums and random IDs for this report"; translated
through the page strings, the button's `aria-describedby`) and the endpoint's host; a report that will not be sent
(`-nocrashreports`, an out-of-memory context without `ue-crash-oom` `1`) withdraws the button and the line. `always`: sent
at once, no line. Each upload logs `PAGE CRASH_REPORT sent <format> <kind> <bytes> bytes, status <n>, CrashGUID <guid>,
endpoint <origin and path>, request id <id or none>`, a failure `PAGE CRASH_REPORT failed, CrashGUID <guid or none>: ...`.
`ue-crash-ensures` `1` (setting `bCrashReportEnsures`, with `always` only): the engine's first four distinct ensures are
non-fatal reports too (event `ue-ensure`). A minimal report
never sends a log, game data or engine line (an older page's `ue-crash-log` meta is not read; its setting,
`bCrashReportIncludeLog`, is gone, and an ini that still names it loads without it); a standard one sends the log as `ue-crash-send-log` says. `ue-crash-oom` `1` (setting `bCrashReportOutOfMemory`; default `0`): an out-of-memory stop (the page's
`out-of-memory` card, or an engine context of type `OutOfMemory`) is reported too; with `0` it is never uploaded. A lost GPU
device the page completes the context for is `CrashType` `GPUCrash`. `-nocrashreports` on the command line: no report. Symbolizing: `Build/Tools/deploy/symbolize.py` with the
`.js.symbols` in `Wasm-Debug` (every configuration) reads the upload body, its `CrashContext.runtime-xml` or the JSON.

**Log masking:** one line mask (`redactLine`) covers every line the page writes out of what the engine or the page printed:
the error card's fatal line, the debug panel's engine lines, the report's reduced `ErrorMessage` (and, in a standard report,
every context field not in its minimal-report form), and every part of the error
card's "Download the log" file (its first line, the card's message and the game's log line by line, the page's log entry by
entry; the page address without its query). The download holds only this page load's game log: the file the engine named in
this load (`globalThis.ueLogFile`, which the engine sets when it picks its log at start-up), read from OPFS only when this
load keeps Saved on OPFS. OPFS is shared by every page of the site, so a stop before the engine named its log (a module that
does not compile, a memory the browser refuses) would otherwise take an earlier session's `<Project>.log`, or the live log of
another tab playing the game, and Saved in memory (`?saved=memory`, iOS, or OPFS refused) an earlier session's file or another
tab's. With Saved on OPFS the engine holds the file it named with OPFS's one sync access handle per file (another tab's engine
takes `<Project>_2.log`), so no other page writes it while the game runs. The engine's exit closes the file and a stop ends
the engine's Workers, which lets go of it, so a file last written after the earlier of the two (or with no modification time)
is another tab's and is left out. The
download says why it has no game log (UE-415553). It is also without the engine's
`MachineId=` start-up line or any line naming a login or Epic account ID. The game's log file in OPFS keeps the unmasked lines. A line with the command
line (`LogInit: Command Line`, the CSV profiler's `commandline=`, `UE_RUN CONFIG`) is replaced by `[command line removed]`;
URL queries and `key=value` secrets (`auth*`, `token`, `*_token`, `password`, `secret`, `key`, `*_key`, `code`, `ticket`,
`sig`, `signature`, `session*`, `epicapp*`, `exchangecode`; the key bare or quoted as in JSON, the value bare or in
double or single quotes) are masked; a run of 32 or more of `A-Za-z0-9+/_-` is replaced by
`[token removed]` unless it is a path: the engine's `[File:<path>]` field when the whole field is a source path (it starts
with `./`, `../`, `.\`, a drive, `/Engine/`, `/Project/` or `/emsdk/`, or one of the Engine/Source folders `Runtime`,
`Developer`, `Editor` or `ThirdParty` followed by `/` or `\`, holds only letters, digits and `_ . + - / \`, and ends in an
extension a C or C++ compile reads in the engine's source tree: `.c`, `.cc`, `.cpp`, `.cxx`, `.h`, `.hh`, `.hpp`, `.hpp11`,
`.hxx`, `.inl`, `.inc`, `.ipp`, `.def`, `.isph`, `.ih`, `.out` or `.prebuilt`), kept whole, and so is an absolute source path
(`/`, an extension of that list) under a module's `/Source/` folder whose every name is shorter than 32 characters, as the
report has always carried it; or any other run with a `/` that
starts where a path starts (`/Game/`, `/Engine/`, `/Script/`, `/Memory/`, `/Temp/`, `/Config/`, `/Project/`, `/emsdk/`,
`/<Project>/`, a plugin's mount point the engine logged with `Mount point added: ... mounted to '/<Root>/'` in this page's
life or in the log being written; after `./` or `../`; `Engine/`, `Runtime/`, `Developer/`, `Editor/`, `ThirdParty/`,
`Plugins/`, `Platforms/`, `<Project>/`; next to a `\`) and whose every name is shorter than 32 characters, has no `+` or `=`
and reads as a name (words split by `_` or `-`); a token used as a folder or file name masks the whole run. A CrashGUID is
kept. Known limits: a token that forms part of a kept relative, drive or mapped `[File:]` path is kept; a path under a root the
page does not know (a plugin mounted at startup, whose mount the engine logs only at `Verbose`), a
path with a name of 32 or more characters, or a name that does not read as words, is masked like a token; a short standard
base64 token with `/` right after a path's start reads as names about 1 to 5 times in 100,000. Kept paths count toward the
300-character line cap and the 400-character card cap. The browser console has the whole line.

**Error cards:** `device-lost` and `out-of-memory` have their own text; the page picks them from the engine's `ue-error`
`{kind}` event, from the engine's lines (`WEBGPU ERROR device lost`, `Ran out of memory`) or from Emscripten's abort text.
A printed line counts only in the shape the engine prints it (anchored: at the start of the printed line, after `Fatal error: ` or
`HARNESS ABORT `, after a fatal line's `[File:...] [Line: n]`, after the log category's prefix, or in `Aborted(...)`), and the
card's `Fatal error:` lead is taken the same way; a line that only quotes the text (a browser's error message) stops nothing.
A stop without a cause of its own (an abort, or the game module's start failing) is `out-of-memory` when its message names
running out of memory (`Out of memory`, `Ran out of memory`, `Cannot enlarge memory` or the word `OOM`, in that case), or is,
as its whole message (alone, or after `The game could not start: ` or `Uncaught `), an engine's refusal of the game's memory: WebKit's
`RangeError: Out of memory`, V8's `RangeError: WebAssembly.Memory(): could not allocate memory` or SpiderMonkey's thrown
string `out of memory`. A stop the
page names itself (this browser, GPU, device or site, such as a refused WebGPU adapter) keeps its own card whatever its
message says.
`network` (UE-411928): a page failure whose message is a browser's fetch error (`TypeError: Failed to fetch`, Firefox's
`NetworkError when attempting to fetch resource`, Safari's `Load failed`, a body's `network error`), such as the game's module
whose download the host or the connection cut off, gets the headline "The connection was lost." and "The connection to the
game server was lost while the game was downloading. Reload to continue the download.", with the browser's message under it
and a `UE_RUN ERROR {"kind":"network",...}` line. Engine lines are not matched. Both texts are `wasm-strings.js` keys.

## Query parameters

`?args=<UE command line>` (first token may be a map; flags here win over the staged `UECommandLine.txt` and the defaults;
filtered by `ue-query-args`; split as a shell splits: double quotes group words and are removed, so `"-ExecCmds=a b"` and
`-ExecCmds="a b"` are the same argument, which the engine's main quotes again for UE's parser; the same for `ue-args` and
`UECommandLine.txt`),
`?harness=1` (no cover, no hint; not held by the start gate unless the link also names `?startgate=`), `?startgate=auto|tap|focus|off` (overrides `ue-start-gate`), `?sw=0` (no service worker; removes a registered one), `?swranges=wait|net` (how the
worker answers range reads before a file is in), `?blob=0` (load the game script by URL), `?poolfirst=N` (overrides `ue-pool-first`; `0` turns the staged pool load off), `?threads=1|0` (threaded or single-threaded over `ue-threads-*`; `?threads=1` on a single-threaded class turns sound on too unless `?sound=0`; on iOS set single it is refused, UE-411514: a `PAGE THREADS` line and a notice say so and the engine runs single-threaded, since the threaded engine's ~22 Workers each hold a module instance and Safari kills the tab; `?threads=force` starts it threaded anyway, for tests), `?threads=all` (the engine's own task-graph worker count instead of the mobile tiers' 2), `?sound=1|0` (over `ue-sound-*`), `?gpucheck=1`, `?compat=1` (a
compatibility report instead of the game), `?tier=forward|deferred` (`mobile` is an alias of `forward`; `desktop` asks for the experimental desktop tier, not part
of this preview), `?sp=NN`, `?tab=browser` (Tab moves the focus as usual),
`?bench=<kind>` (loads a project-staged `wasm-bench.js`), `?prewarm=0` (the page makes no GPU device of its own: see
the `ue-webgpu-device` event), `?prewarm=device` (the device without the prewarm pack), `?prewarm_return=full|urgent|none` (how much of the pack a return visit
replays; default all of it, with the in-flight cap kept after the engine takes the device), `?prewarm=capture` (records the
engine's GPU creation calls for `Build/Tools/web/prewarm_pack.py`; `?prewarm_capture_s=` seconds after ready, default 8), `?debug=1` (an overlay with frame rate and worst frame,
cover state, load marks, wasm memory, the last engine lines and the service worker's `/__sw` state; Ctrl+Alt+D toggles it).
Crash stacks: `Build/Tools/deploy/symbolize.py --symbols <archive>/Wasm-Debug/.../<Game>.js.symbols [--wasm <Game>.wasm] <report>`
(a crash report's upload body, its `CrashContext.runtime-xml`, the JSON report or any text; [CrashReporting.md](CrashReporting.md)).

## Engine to page: events (`window`)

Sent by the WasmPage module (`FWasmPageBridge`, `Source/Runtime/WasmPage`).

| Event | When | Detail | Old names (one release) |
|---|---|---|---|
| `ue-progress` | while packages stream in | `{fraction}` 0..1 | - |
| `ue-first-frame` | the first frame presented after the startup level loaded | - | `ue-engine-ready` |
| `ue-ready` | the game is ready (the cover lifts) | - | `ue-site-ready`, `ue-interactive` |
| `ue-warmup` | a game or the prewarm reports pending work | `{pso, textures}` | - |
| `ue-webgpu-device` | the WebGPU RHI initialises and the page left a device in `Module.preinitializedWebGPUDevice` (`wasm-prewarm.js` makes it during the download) | `{page, why}`: `page` true when the RHI took it (it has every feature and limit the RHI asks for); otherwise why not, and the page releases it | - |
| `ue-webgpu-tier` | the WebGPU RHI has decided its tier, after its fallbacks | `{tier}`: `forward`, `deferred` or `desktop`; the loader re-posts `prefetch-tier` when it differs from the page's pick | - |
| `ue-error` | the page failed (sent by the page itself) | `{kind, message}` | - |
| `ue-open-url` | `FPlatformProcess::LaunchURL` and the browser blocked the new tab | `{url, blocked}`: the page shows the http(s) link for a click | - |
| `ue-clipboard-key` | a clipboard key's keydown (Slate's paste, copy and cut shortcuts), inside that event; not with the in-process clipboard | `{seq, kind}`: the key's number and `paste` or `copy` ([The clipboard](#the-clipboard)) | - |
| `ue-clipboard-copy` | after Slate handled a copy key, or a copy outside one (`FPlatformApplicationMisc::ClipboardCopy`); not with the in-process clipboard | `{seq, text}`: the copy key's number (0 outside one) and the text, `null` when the key copied nothing ([The clipboard](#the-clipboard)) | - |
| `ue-ensure` | an ensure failed (the engine's first four distinct ones; the game goes on) | `{context}`: its crash context XML (type `Ensure`), which the page reports with `ue-crash-ensures` 1 | - |
| `ue-exit` | the engine is exiting (WasmPage at engine pre-exit; also Emscripten's exit) | `{code, done, message, question}` (0 normal, 3 critical error; `done`: the engine already printed `UE_RUN DONE`; `message`: why, when the engine exited on a message box the browser cannot show, e.g. a map that is not packaged, also printed as `UE_RUN EXIT_MESSAGE {code, question, message}`; `question`: that box asked something and got the default answer) | - |

**The cover's states**, forward only on every load path: `loading` > `engine` > `level` > `ready` > (`click` with
`ue-start=click`) > `lifted`, or `failed` / `ended` from any state; each is a `PAGE COVER <state> <ms>` line and
`body[data-cover]`. **The end card** shows on `ue-exit` code 0 with "Play again" and an optional `https` link
(`<meta name="ue-end-link">`, `ue-end-link-text`); a non-zero code shows the error card. With a `message` the card reads
"The game stopped." and the engine's text instead of "The game has ended." (a `PAGE END_MESSAGE {message, question}` line);
the browser shows no message box, so `FPlatformMisc::MessageBoxExt` gives the generic default answer (OkCancel: Cancel).

**The ready rule** (`web.ReadyRule 1`, the default): `web.ReadyFrames` (5) frames presented after the startup level loaded,
with no package loading asynchronously and no hold. A game with more to do holds it:

```cpp
#include "WasmPageBridge.h"
FWasmPageBridge::HoldReady(TEXT("Intro"));     // ... later:
FWasmPageBridge::ReleaseReady(TEXT("Intro"));
```

or sets `web.ReadyRule 0` and calls `FWasmPageBridge::MarkReady()` itself.

**The pipeline hold** (`web.ReadyHoldPipelines`, on by default; 0 turns it off): the web RHI skips a draw while its pipeline compiles, so the
first frames after ready can miss whole passes (the startup sky light recapture and Lumen card capture compile ~30-50
pipelines on the experimental desktop tier). With the ready signal the engine prints `UE_RUN HOLD <ms>` and sends `ue-hold` {capMs}; the
page keeps its cover up ("Ready: preparing shaders...") until `UE_RUN SETTLED <ms> settled|cap` / `ue-settled`
{heldMs, reason}: `web.ReadyFrames` frames in a row with no skipped draw, no draw waiting for a pipeline, and the sky light
recapture done (`Wasm.SkyRecaptureAfterLoad`), or `web.ReadyHoldMaxSeconds` (default: 5 s on the experimental desktop tier, 2.5 s on the forward and deferred tiers).
The page waits at most that cap plus 1 s, and only when the engine announced a hold and the start-up download is in: every
start-up byte has arrived by ready (`window.ueBootDownload`, the loader's own counts) or the rest would arrive within 0.5 s at
the rate measured so far; otherwise it lifts at ready (`PAGE HOLD skipped:`). A load without the service worker has no counts
and follows the engine. `<meta name="ue-pipeline-hold" content="off">` or `?hold=off` lifts the cover at ready; `always`
follows the engine whatever the download. `UE_RUN READY` stays where it was, so time to ready is unchanged;
`UE_RUN BOOT settled <ms>` marks the lift. Measured on Lyra (L4 host, the real cover, the forward and desktop tiers): on links where the start-up download is in by ready (unshaped,
300 and 200 Mbit/s) it shows START 0.9-1.4 s earlier; at 100, 50 and 25 Mbit/s the page skips it and START is unchanged.
Holding whatever the download (`always`) made START 1.4-4.3 s later at 50-100 Mbit/s. While the cover is up the canvas under it is hidden (index.html), which brought ready
0.3-0.85 s earlier with or without the hold.

## The start gate (iOS link previews)

A long press on a link in iOS opens a link preview, which runs the page in a live web view that takes no touch. Without a
gate the page would start everything there (the service worker, the GPU device, the manifest, the whole download, the
prewarm pack and the engine; UE-411970). `wasm-gate.js` (loaded after `wasm-harness.js`, before `wasm-compat.js`) holds
`window.ueStartGate`, a promise the loader, the prewarm, the harness compat report and the `ue-persist` request wait for. On
an iPhone or iPad (iPadOS asks for desktop pages as a Mac with touch) it resolves on the first of:

- a touch or key (`pointerdown`, `touchstart`, `touchend`, `keydown`, `click`);
- an earlier user activation (`navigator.userActivation.hasBeenActive`);
- an installed home-screen app (`display-mode: standalone`, `navigator.standalone`);
- the page visible and focused (`document.hasFocus()`) for 200 ms without a break.

A preview is visible but never focused, so it stays on the cover, which shows "Tap to start" and "Seeing this in a link
preview? Open the page in Safari to play." (translatable through `wasm-strings.js`) once the page has not started 600 ms
after it opened. A normal Safari visit starts about 200 ms after the page opens, without that text. `ue-start-gate`: `auto`
(the default), `tap` (on iOS wait for one touch or key even in a home-screen app or after an activation), `focus` (the
same gate on every device: a background tab waits until it is shown and focused) and `off`. A harness run (`?harness=1`) is
not gated unless its link names `?startgate=`. Other devices are not gated by default. A project whose own `index.html`
does not load `wasm-gate.js` is not gated (everything treats a missing `window.ueStartGate` as open).

## Console lines

| Line | Who | When |
|---|---|---|
| `UE_RUN BOOT <phase> <ms>` | page: `page`, `wasm_compiled`, `runtime_ready`; engine: `engine_preinit`, `engine_init`, `map_loaded`, `first_frame`, `ready`, `settled` | ms since navigation start (the engine uses `-UERunTimeOrigin=`, which the page passes; `-WebTimeOrigin=` is read as an old name) |
| `UE_RUN READY` | engine | with `ue-ready`; a page whose build prints lifts the cover on this line, not on the event |
| `UE_RUN HOLD <ms>`, `UE_RUN SETTLED <ms> settled\|cap` | engine | the pipeline hold: just before `UE_RUN READY`, and when it ends (`BOOT settled`) |
| `UE_RUN DONE 0` | engine | with `-UERunExitAfterReady=<s>`: that many seconds after ready, then the engine exits |
| `UE_RUN ERROR <json>` | page | with `ue-error`; `{"kind":"mismatch",...}` when a game code file differs from `wasm-cache.json` |
| `PAGE VISIT gate\|wait\|start <ms> mode=.. ios=.. ...` | page | the start gate: what the page saw at open (`gate`, with `open=0\|off\|not-ios\|harness`), when the cover asks for a tap (`wait`), and when loading starts (`start`, with `reason=tap\|key\|activation\|standalone\|focus` and `after=<ms>`); each with `visibility`, `focus`, `activation`, `standalone`, `size` (the viewport) and `screen` |
| `UE_CRASH_CONTEXT ready` | engine (stderr) | its fatal path wrote the crash context into `Module.ueCrash`'s block, just before the abort |
| `UE_CRASH_STACK <json>` | a pthread Worker (stderr, `Build/Link/wasm_crash.js`) | an exception ended that pthread: `{message, stack}`; the page stops on it |
| `PAGE CRASH_CONTEXT <json>`, `PAGE CRASH_REPORT sent <format> <kind> <bytes> bytes, status <n>` | page | the report's context (`source` engine, session or page; type, GUID, portable frames) and its upload |
| `LOADTIME <name> <ms>`, `LOADSTEP <step> <state> <ms>`, `WORKER <n> <ms>`, `SW ...`, `PAGE ...` | page | diagnostics |

Old name read by the page for one release: `LOADING_READY`.

## Accessibility and language

- The progress line is a polite live region (`role=status`), the bar a `progressbar` with its value, the error card an
  `alert`; the cover is a labelled dialog, `aria-busy` until ready. With `ue-start=click` the cover takes the keyboard focus
  and Enter or Space starts the game. `prefers-reduced-motion: reduce` turns off the spinner, pulses and fades; buttons,
  cover and canvas show a focus ring.
- Language: the page passes `-WebBrowserLang=<navigator.language>` unless the link, the stage's `UECommandLine.txt` or
  `ue-args` name a `-culture=` (the engine cannot read `navigator.language` from its pthreads). A Wasm target built without
  ICU (the default; with an engine built from source a target opts in with `WasmPlatform.bICU` or `-WasmICU`) has only the invariant culture, so neither the browser language
  nor `-culture=` changes the engine's text, number or date formatting, and no translation applies (WasmPage logs
  `UE_RUN CONFIG {"web_default_culture":"<tag>","applied":false}`). A target built with ICU applies it when no culture is
  saved or configured (GameUserSettings, Game, Engine `[Internationalization]`), so a player's own choice survives. The
  page's own strings follow `navigator.language` either way (below).
- Page strings: `wasm-strings.js` holds `window.ueStrings[<language>] = { '<English text>': '<translation>' }`; the page
  tries the full tag (`fr-ca`) then its first part (`fr`), and English otherwise. A project ships its own copy through
  `Build/Wasm/Template`. Not yet: the engine's non-Latin fallback fonts as a late chunk (needs a measured template).

## Start settings from the page

The page's GPU check (only with `ue-gpucheck` 1, or the tier pick of a stage with more than one tier on a device that is no
phone or tablet) passes `-WebScreenPercentage=NN` and
`-WebQualityPreset=Low|Medium|High|Epic|Cinematic`. WasmPage applies them at engine init as game settings
(`r.ScreenPercentage`, the `sg.*` groups) at each start until the player has chosen scalability settings. Saved
settings alone are no such choice, since the engine saves GameUserSettings `[ScalabilityGroups]` at every orderly exit.
The choice is recorded when it is made: from the end of the first frame after the startup level has loaded, any change of
a scalability group (a settings screen, `Scalability::SetQualityLevels`, an `sg.*` console variable set directly) adds
the levels it leaves to GameUserSettings `[WebStart] PlayerLevels` (the last 8 level sets chosen, newest first). A change
through `Scalability::SetQualityLevels` is recorded inside that call, once all its groups are set, so a settings screen's
save writes the chosen levels in the record too; an `sg.*` variable set directly is recorded at the end of its frame (a
save in that same frame stores those levels without the record, and the next save carries it). Levels equal to the
start's are not added, except on a start that kept the player's levels (its loaded levels stay in the record, which
follows the levels from engine init on). A start keeps the levels it loads when they are any of the recorded ones, so the
choice stands once the game has saved its settings with the record (a visit that saves no settings keeps neither); a
save of the file that does not write the levels leaves the earlier recorded levels in place, and a start without a choice
starts an empty record. A reload of the file reaches the record at the next 60-frame check. Game code that sets the levels after that first
frame counts as the player's choice (an automatic benchmark, a resolution quality that follows the window size with
`bUseDesiredScreenHeight`); on a start that did not keep the player's levels, code that sets them before does not, and on a
start that kept them the record follows every change from engine init on. Levels saved by a build that kept no record
are no choice. Known limits, each of which makes the page's pick apply once over the player's levels (the player can
choose again): an `sg.*` variable set directly and saved in the same frame (a Blueprint console command followed by Save
Settings) with no later save; a forced reload of the settings file (`UGameUserSettings::LoadSettings(true)`) followed by a
save before the next 60-frame check; an `sg.*` value outside its levels, which the next start reads back clamped; more
than 8 changes and then a save of the file that does not write the levels; a choice of exactly the start's levels (it
cannot be told from a cancelled preview, which restores them, so it is not recorded). A start whose page passes neither switch keeps
the levels it loads, whatever saved them, an earlier start's pick included, and prints nothing. A start that passes either prints
`UE_RUN CONFIG {"web_screen_percentage":..,"web_quality_preset":..,"applied":..,"reason":..}`; the reason is
`no player choice`, `unknown preset` or `the player chose scalability settings`.

**Frame rate:** the page measures the display's refresh rate with `requestAnimationFrame` before the engine starts and leaves it
in `window.ueDisplayHz` (rounded to a common rate; `PAGE DISPLAY_HZ` line). The engine reads it whenever the game's settings
apply (`FWasmPlatformMisc::GetDefaultFrameRateLimit`), as the frame rate limit for a game whose `UGameUserSettings`
FrameRateLimit is 0 (no limit set). A project's `DefaultGameUserSettings.ini`, a player's saved limit, device profiles,
`-ExecCmds` and the console set it as on any platform; the default is never saved. A run whose command line sets `t.MaxFPS=N`
(`-dpcvars=t.MaxFPS=0` for an uncapped measurement, an `-ini:` override) gets N as the default instead, in every configuration. A device profile's `fps=N`
(`wasm-profile.js`) is still passed as `-WebFrameRateLimit=N`, a ceiling the page bridge keeps.

The GPU check (wasm-compat.js `gpuBench`) times a warm-up round and 5 timed rounds of 6 full-screen draws at 1920x1080 and
reads the **fastest** of the 5 per-draw samples (`benchMs`): other work on the GPU only adds time to a timed pass, so the
fastest sample is the GPU's own speed, and a slow GPU reads slow in every sample. `WEB_GPU_CHECK` logs `bench.ms` (the
fastest), `bench.median_ms` and the sorted `bench.samples`. The tier and resolution picks, the stored reading
(`localStorage ue.<project>.gpucheck`) and the recheck of a stored reading that keeps the GPU below the deferred class
(`WEB_TIER` `recheck`; the faster of the two is kept and stored) all use that reading. Until UE-411930 the reading was the
median, which a busy GPU pushed over the 0.42 ms step (an RTX 3080: samples from 0.359 ms, medians 0.466-0.634, forward).

## Renderer tiers

`wasm-tiers.json` at the stage root (UAT WriteTiers): `{"version": 1, "sm5": bool, "deferred": bool, "shaderPlatforms": [...]}`
with `ES3_1` (mobile forward, always), `ES3_1_DEFERRED` (mobile deferred, `bTargetMobileDeferredTier`) and `SM5` (desktop,
the `bTargetDesktopTier` opt-in). `"requirements"` names, per listed tier above forward, what the RHI checks on the device before it runs that tier:
`{"ES3_1_DEFERRED": {"limits": {"maxColorAttachments": 4, "maxColorAttachmentBytesPerSample": 32}}}` (5 and 40 with
`r.Mobile.ExtendedGBuffer`), and for `SM5` its limits and features. The page (wasm-compat.js) picks forward on phones and tablets
and on GPUs below the GPU check's class, deferred on desktop-class GPUs, and desktop only where the stage lists SM5; a tier whose
requirements the adapter falls short of is not picked (the RHI would run forward). It passes:

| Tier | Switches |
| --- | --- |
| forward | `-WebGPUNoMobileDeferred -WebGPUNoSM5 -WebWorkerThreads=2` |
| deferred | `-WebGPUMobileDeferred -WebGPUNoSM5 -WebWorkerThreads=2` |
| desktop | `-WebGPUSM5` (plus `-WebGPUNoMobileDeferred` on a stage with the deferred tier) |

(`-WebWorkerThreads=2`, the task-graph worker count, is left out with `?threads=all` or when the page's own arguments or a
staged bench name a count: Performance.md, Threads.)

The desktop tier's shader libraries and global shader map are staged loose, outside the containers; in a chunked build each
mobile tier's are in a container of their own below `Content/TierPaks/<tier>/Paks`, which the engine mounts for the shader
platform it runs, whichever RHI (without chunks the deferred tier's are loose too, and the forward tier's stay in the first
container). Every tier's pipeline list is loose. After the pick the page asks the data cache for that tier's start-up files
(`prefetch-tier`: `mobile` for forward, `deferred` or `desktop`): its container and its loose start files, so a player downloads
no other tier's shader code. `ueOnWebGPUPipelineFailed(kind, entry, message, fallback, limit, tier)`: `fallback` is
true on the deferred and desktop renderers, where a compute or frame-critical failure reloads the page once on forward. `limit`
is true when the pipeline was not created because it exceeds a device limit (its workgroup size); `tier` is the renderer the
RHI runs (`forward`, `deferred` or `desktop`). On deferred, which runs the mobile renderer's kernels, forward has the same limit,
so such a compute failure is only logged unless the kernel is frame-critical; from desktop it still reloads.
`ueOnWebGPUOutOfMemory(device)`: the RHI calls it just before it stops on a graphics out-of-memory error (`device` is `page` or
`engine`); after a deferred or desktop start the page records this tab's forward fallback, as for a lost device, so the
player's reload starts forward and says why (`PAGE GPU_FALLBACK gpu-oom-forward`; a harness run records only with `?gpufallback=1`).
The RHI calls it on the browser main thread (a Worker has no page hooks) and before the stop's line is printed (after that line
nothing is recorded); the page records only for an explicit upper-tier start argument (`-WebGPUSM5`, or `-WebGPUMobileDeferred`
without `-WebGPUNoMobileDeferred`), so a start without tier arguments records nothing.
The page reads the tier switches in one place (wasm-compat.js `tierSwitches`), as the engine reads them (`FParse::Param`: any
case, with `-` or `/`): the tier it records a fallback from (`runningTier`) and whether the start asked for an upper tier, for a
lost device, an out-of-memory stop and a failed pipeline the RHI names no tier for. The record does not wait for the RHI's
`ue-webgpu-tier` event: that comes once the RHI has decided its tier, and a device can be lost before it.
After this tab's forward fallback (any of the three), the page passes only its pick's forward switches: a tier switch from
outside the pick (a link's ?args= on a stage whose ue-query-args is all, the staged command line, the page's ue-args settings,
window.ueExtraArgs or a staged wasm-bench.js) is dropped with a `PAGE ARGS dropped ... after its GPU fallback` line, so an
outside `-WebGPUSM5` no longer makes the RHI run the desktop renderer again, and the toast that the game now runs on the
forward renderer is true. Without a fallback such switches stand as before (a test run's `?args=-WebGPUSM5` in Development).

## Page hooks a game may use

- `Module.ueWebPage = { lock(), wanted }`: the page calls `lock()` on clicks in the canvas; `wanted = false` says the game's
  menu is open (the hint switches its first key to "Back to the game"). The page installs a default with pointer lock.
- `Module.ueAudioContext`: the page resumes it on the first gesture. While the tab is hidden (`visibilitychange`, `pagehide`)
  the page suspends it if it is running (or `interrupted`), sets `navigator.mediaSession.playbackState` to `paused`, and
  resumes it on the way back only if the page suspended it; a context the game suspended or closed is left as it is, and no
  gesture resumes it while hidden. While the tab is hidden (from the start too, for a page opened in a background tab) the page
  looks once a second for a running context, such as one the game made or played again while hidden, and suspends it the same way.
  When the game stops on the error card the page closes it.
- `window.ueWorkers` (`made`, `alive`): the Workers made through `window.Worker` since `wasm-play.js` loaded (the engine's pthreads
  and I/O worker, which the browser main thread makes). When the page shows the error card (after the error report has its lines)
  it terminates them all, and any made later, and prints `PAGE STOP workers=<n> audio=<state>`: nothing of a stopped game keeps
  running behind the card. The log download and the error report read OPFS and the page's own data, so both work after the stop.
- `Module.canvasScale`: the device pixels per CSS pixel the page sized the canvas with (`wasm-loader.js`: at most `ue-max-dpr`, or
  `ue-touch-dpr` on a touch screen),
  set before the engine starts. The engine sizes the canvas and maps pointer and touch coordinates with it for the page's life,
  so a phone turned while the game loads keeps it. A custom page that sizes the canvas itself sets it too; without it the engine
  falls back to the canvas's width over its CSS width when it starts, which is wrong if the page turned before then.
- `Module.sceneScale`: set only when the canvas is denser than `ue-max-dpr` (a touch screen): the 3D scene's share of the canvas's
  resolution. The engine renders the scene at it (`r.SecondaryScreenPercentage.GameViewport`, unless the project, the command line
  or a device profile set that), so the scene costs what it did at `ue-max-dpr` while the UI and touch controls get the full canvas.
- `window.ueExtraArgs`: arguments a page script adds before the game starts (an intro shell).
- `window.ueStopsAnchored`: `true` when the page's stop detection is anchored (Error cards above): `wasm-play.js` sets it beside
  `classifyLine` and `rememberLine`, so a project's own `wasm-play.js` leaves it unset unless it anchors its stops the same way.
  It is set on the page's main thread (`window`), so a worker does not see it; the WebGPU bindings print on the main runtime
  thread, which does. The engine may print a browser's error text as given only when it is `true`; otherwise it prints that
  text in a form that cannot match a stop.
- **The intro-shell slot**: `<meta name="ue-shell" content="shell/intro.js">` (setting `IntroShellScript`) loads a
  project-staged script after the page scripts. It calls `ue.shell.register({ show(container), handoff(), hideLoader })`:
  `show` gets the cover's `#shell` element (the default background and title hide; the bar and notices stay unless
  `hideLoader`), and at ready the page awaits `handoff()` (at most 3 s) before lifting the cover. The loader waits for the
  shell's script (at most 3 s) before it builds the command line, so `window.ueExtraArgs` set there always counts. One shell per page; `PAGE SHELL` lines log it.
- **Project template override**: files in `<Project>/Build/Wasm/Template/` replace the engine's template files of
  the same name and may add new ones (the shell's script, images).
- `window.uePage.gesture()`: what a player's click does, for scripted checks.

### The clipboard

The engine keeps its own clipboard text (`FWasmPlatformApplicationMisc::ClipboardCopy`), and `wasm-play.js` moves text to and
from the browser's clipboard in the page's copy, cut and paste events, with no permission prompt. A page that sets
`window.uePage.clipboard` (1) before the engine starts answers paste keys; without it the engine names no key to the page and
a paste reads the engine's own text.

- **Clipboard keys** are Slate's shortcuts: paste Ctrl+V and Shift+Insert; copy and cut Ctrl+C, Ctrl+X, Ctrl+Insert and
  Shift+Delete (Ctrl+C/V/X without Shift or Alt; Meta does not count, Slate does not see Command on the web). The engine numbers
  them, repeats too, from 1, and names each one to the page inside its keydown: `ue-clipboard-key` {seq, kind}.
- **Paste**: the page answers each paste key once with `Module.ueClipboardAnswer(seq, text)`: the text/plain of the paste event
  that follows the key in the same task, or `null` when none came (Ctrl+V in Safari on a Mac). The page cancels that paste event
  unless its target is a field of the page's own; a paste event for no named key (the browser's menu) is left alone. The engine
  holds the key and every input event after it, in order, until its own answer is in, then Slate's paste on that key reads that
  answer's text. An empty or `null` answer, no answer within `Wasm.ClipboardPasteWaitMs` (500), and a key whose answer is
  overtaken by a later key's paste nothing; an answer for a number already resolved is dropped.
- **Copy, cut**: after Slate handled a copy key the engine sends `ue-clipboard-copy` {seq, text} once, with the last text
  Slate copied for it, or `null`; a copy outside a key goes with seq 0. The page raises a copy event
  (`document.execCommand('copy')`) and writes the text with `clipboardData.setData`; where that is refused, with
  `navigator.clipboard.writeText`. WebKit (Safari, every iOS browser) lets a page write only inside the key's own event, so
  there a copy key starts `navigator.clipboard.write` with a `ClipboardItem` whose text is a promise that key's own
  `ue-clipboard-copy` resolves (or refuses, for `null`: the clipboard is left alone). The key's own copy event, which comes
  before the engine has the text, is left to the browser.
- **In-process clipboard** (`Platform.UseInProcessClipboard` 1, or `-UseInProcessClipboard`): the page is out. No key is named
  to it, no copy is sent, and every paste, a paste key's too, reads the engine's own text.
- Lines: `PAGE CLIPBOARD paste <length> seq=<n>`, `PAGE CLIPBOARD paste none seq=<n>`, `PAGE CLIPBOARD copy event|writeText|ClipboardItem seq=<n>`,
  `PAGE CLIPBOARD copy refused: <why>`; the engine logs `Wasm clipboard: paste key <n> goes with <answer>, <length> characters,
  after <ms> ms`. The clipboard's text is never logged.
- Not yet: Command+C/X/V on Apple devices (Slate does not see Command on the web; mapping it to Ctrl needs the key-up handling
  macOS browsers skip while Command is held), a Slate menu's Paste reading the browser's clipboard (it reads the engine's text:
  the browser gives a page the clipboard only in a paste event), and paste formats other than plain text.

### The on-screen keyboard

On a phone or a tablet (touch points and a coarse primary pointer) a Slate text box asks for the browser's on-screen keyboard
(`FWasmPlatformTextField`). A browser opens it only for a focused text field of the page, so the engine adds three hidden fields
to `document.body` the first time a text box asks: `input#ue-text-field` (one line), `input#ue-text-password` (a password
box) and `textarea#ue-text-area` (several lines).

- **Hidden**: a field no text box is using is not rendered (`display:none`) and holds no text: it cannot take the focus or
  a touch, assistive technology does not list it, and the text box's text, a password too, is not left in the page. The
  field of a text box whose keyboard is not up (a hardware keyboard, a keyboard the player closed) is 1 CSS pixel,
  transparent, fixed at the page's top left corner, and takes no pointer events.
  The fields say their text can be selected (`user-select: text`), whatever the page says for the rest: Safari opens no
  keyboard for a field that inherits `user-select: none`.
- **Password boxes** have a password input of their own, so the browser masks the characters, gives its password keyboard
  (no suggestions) and may offer its password manager. A browser remembers that a field has held a password (Safari keeps
  its Passwords bar on it), which is why the one-line field is never used for one. On a phone in landscape in Safari the keyboard,
  Safari's form bar and its Passwords bar together cover the page, the text bar included; a page can neither see nor
  remove those bars.
- **The bar**: while the keyboard is up (the visual viewport is more than 80 CSS pixels shorter than the page) the focused
  field is a white bar with black 16px text across the bottom of the visual viewport, just above the keyboard, inside the
  left and right safe-area insets and above everything else on the page. The keyboard can cover the game's own text box
  (in landscape it covers most of the screen), so the player sees and edits the text in the bar, as with the native Android
  keyboard's input field. The field is hidden again when the keyboard closes. The bar waits 150 ms after the keyboard is
  first seen up and then fades in over 100 ms: Chrome on Android reports the smaller visual viewport when the keyboard
  starts to slide up, and a bar shown at once hung over the game until the keyboard reached it. A browser does not say
  when the keyboard has arrived, so both numbers are project settings, `KeyboardTextBarRevealDelayMs` and
  `KeyboardTextBarFadeInMs` in `[/Script/WasmTargetPlatform.WasmTargetSettings]` (Project Settings, the web platform's
  page, Input); 0 turns the wait or the fade off. A keyboard the browser does
  not report (a floating one, a hardware one) gets no bar; the text box shows the text as it is typed.

- **Show**: the engine sets the field's text to the text box's, picks its `inputmode` from the box's keyboard type (`text`,
  `decimal`, `url`, `email`) and focuses it. A browser opens the keyboard only inside a user activation, so the engine also
  focuses the field in the tap's own `touchend` (a capture listener on `window`).
- **Typing**: each `input` event's whole text becomes the text box's text. While a field has the keyboard, the keys typed
  into it edit that field only: of its key events Slate gets Escape, Tab, the modifiers and, for a one-line box, Enter, so
  Enter commits and Escape cancels as with a hardware keyboard. Every other key (letters from a hardware keyboard,
  Backspace, Delete, the arrows, the clipboard shortcuts) is the field's, and the text box follows the field's text. Slate
  editing with those keys as well left the text box with its own edit, made at its own caret.
- **Hide**: when the text box loses Slate's focus the engine blurs the field and empties it, and the keyboard closes.
- **Canvas size**: while a text box has the keyboard the engine sets the canvas's inline `height` to its current CSS height
  in pixels (the keyboard changes the page's bottom safe-area inset and with it the canvas's box, and a canvas given a new
  size is cleared, which flashed the game). It puts the page's own value back at the first window `resize` after the
  keyboard is no longer wanted and after a second without one. At a `resize` that changes the window's width (a rotation)
  it sets the height again, to the canvas's CSS height in the new orientation.
- A page of its own must leave the fields focusable and must not cancel their `keydown` or `beforeinput` events.
  `Module.ueTextField` is the engine's state for them, not a hook.
- Not yet: the game's text box shows its caret at the end of the text, not where the bar's caret is; the bar has the
  page's look, not the game's.

## Installing the game (progressive web app)

Opt-in: set `bInstallable=True` in the project's `[/Script/WasmTargetPlatform.WasmTargetSettings]` (Project Settings >
Platforms > Wasm > Install > Installable) and package as usual; nothing else about the build changes. Then Safari on iPhone and
iPad offers **Add to Home Screen** (Share menu) and Chrome and Edge offer **Install** (address bar, or the menu on Android). The
installed game opens from its own icon without the browser's bars, which on iPhone is the only way to play without Safari's
toolbars (iPhone has no element fullscreen). UAT then stages from the template, and links from the page:

| File or tag | What | Setting |
|---|---|---|
| `manifest.webmanifest`, linked by `<link rel="manifest">` (UAT adds it) | name, `short_name`, `display`, `orientation`, `theme_color`, `background_color`, `icons`; `id`, `start_url` and `scope` are `./`, so a stage works under any path | `AppShortName`, `AppDisplayMode` (`Fullscreen` default, `Standalone`, `MinimalUi`), `AppOrientation` (`Any` default, `Landscape`, `Portrait`), `ThemeColor`, `CoverBackgroundColor` (the colour Android's splash screen shows before the cover) |
| `app-icon-192.png`, `app-icon-512.png` | the manifest's icons (the Unreal Engine logo) | `AppIcon`: one square png, 512x512 or larger, staged as `app-icon.png` in their place and listed at its own size (browsers scale it) |
| `<link rel="apple-touch-icon">` (UAT adds it), `apple-touch-icon.png` (180x180) | the home-screen icon iOS takes from the page, not the manifest | `AppIcon` points it at `app-icon.png` |
| `<meta name="apple-mobile-web-app-title">` (in the template, installable or not) | the name under the home-screen icon on iOS (`%UE_TITLE%` by default) | `AppShortName` |
| `apple-mobile-web-app-capable`, `mobile-web-app-capable`, `apple-mobile-web-app-status-bar-style` (`black-translucent`) | open standalone, the game under the status bar (in the template, installable or not) | none |

`AppMaskableIcon` adds Android's adaptive icon (`purpose: maskable`, staged as `app-icon-maskable.png`: the art inside the middle
80%, which the launcher cuts to its shape). Without `bInstallable` (the default) UAT stages neither the manifest nor the icons,
and removes the two links from a project page that has its own. UAT adds the links after the `apple-mobile-web-app-title` meta,
or at the end of the head when a project page has none; a project's own `manifest.webmanifest` in
`Build/Wasm/Template/` replaces the template's, and UAT still fills `%UE_TITLE%` and writes each set setting over its field
(the file must be JSON). An installed game shows the steps and the key hint inside the display's safe area
(`display-mode: standalone` or `fullscreen`). `check_stage.py` checks that the manifest parses and that every icon it names is
staged. Hosts must serve `.webmanifest` (`application/manifest+json`: serve.py, deploy.py, worker.js and the nginx and IIS
templates do; IIS answers 404 for an extension it has no type for).

Notes:
- Installing needs a certificate the device trusts. A self-signed one, accepted at the browser's warning, still loads the page,
  but Chrome reports `not-from-secure-origin` (no Install, only a plain home-screen shortcut on Android), the service worker
  does not register, and an iOS home-screen app does not carry Safari's exception. For phone tests on a LAN, sign the
  certificate with a CA of your own that the phones trust (iOS: install the profile, then turn on full trust in Settings >
  General > About > Certificate Trust Settings; Android: Settings > Encryption & credentials > Install a certificate > CA
  certificate), or on Android forward the port over USB (`adb reverse tcp:<port> tcp:<port>`) and open
  `http://localhost:<port>`, which browsers trust. `http://127.0.0.1` on the host itself is trusted too.
- The page itself (index.html and its scripts) still comes from the network on every start: the service worker keeps the
  game's data, not the page, so an installed game does not start offline.
- iOS keeps a home-screen app's storage apart from Safari's: its first start downloads the data again, and from then on it
  has a data cache of its own.
- Installing is one of the signals on which Chrome grants persistent storage (`ue-persist`).
- `orientation` is held on Android; Safari on iPhone and iPad ignores it. iOS opens `fullscreen` as `standalone`.
- iOS keeps a home-screen app's name and icon until it is added again; Chrome updates an installed app's from the manifest on
  its own schedule.

## Setting up the SDK

Wasm builds use emscripten 6.0.10 (emsdk). The editor (Platforms menu, Launch On) and UBT look for it in the same order:
`WASM_EMSDK_ROOT`, then `EMSDK`, then `$(UE_SDKS_ROOT)/HostWin64/Wasm/6.0.10` (an AutoSDK folder; the emsdk is that folder or
its `Emscripten` subfolder, whichever holds `.emscripten`).
To install one: clone emsdk and run `emsdk install 6.0.10`, then either `emsdk activate 6.0.10 --permanent` (on Windows: writes
`EMSDK` to your user environment) or `emsdk activate 6.0.10` with `WASM_EMSDK_ROOT` set to that folder (if `EMSDK` names another
emscripten version for other projects). If you use AutoSDK: sync `Host<OS>/Wasm/6.0.10` and leave `WASM_EMSDK_ROOT` and
`EMSDK` unset, since either one turns off the AutoSDK setup script. Restart the editor so it sees the change; on Mac and Linux, start the editor from a terminal that ran `source ./emsdk_env.sh` (or exported `WASM_EMSDK_ROOT`)
([GettingStarted.md](GettingStarted.md#install-emscripten), section 2).

## Launch on Web

The Wasm platform has one target device, **Local Browser**. Launch On and the Project Launcher run UAT's
`BuildCookRun -run`, which serves the stage with the engine's web server (`Build/Tools/web/serve.py`, 127.0.0.1) and opens
the page in this computer's default browser. Switches: `-WasmPort=<n>` (default 8900), `-WasmNoBrowser` (serve only),
`-WasmServeSeconds=<n>` (stop after n seconds, for scripted checks). The page posts its console lines to the server
(`__ue/log`), which prints them as the run's client output, so `-unattended` finds its test-exit line there, and the run
ends when the game ends, with its exit code (or 10 s after the tab is closed). Game arguments reach the page
as `?args=`. Scripted from the editor: `Wasm.LaunchOn [Wasm@<device>] [-ServeSeconds=N] [-NoBrowser] [-Exit]` runs the same
Launch On (the last two switches reach UAT as `UE59_WASM_SERVE_SECONDS` / `UE59_WASM_NO_BROWSER`) and logs
`Wasm LAUNCH DONE <ok|failed|canceled> code=<n>`. `BuildCookRun ... -deploy` plans a deploy ([Deploy.md](Deploy.md)).

## The data cache (sw.js)

**Reserved entry keys.** UAT writes `"tier"`, `"late"` and `"cold"` on `wasm-manifest.json` and `wasm-cache.json` entries, and the
page decides what to load from them; a project must not set them itself (name its own keys differently). `"tier"` is one of `forward`, `deferred` or `desktop`: a file of one renderer tier (a
mobile tier's shader container below `Content/TierPaks/<tier>/Paks`, which the WebGPU RHI mounts only on that tier, or a tier's
loose files); the page prefetches the picked tier's and never another tier's. `"late"`: loaded after the game is ready (later
and optional chunks' containers, a ShaderColdContainers chunk among them, the late text pak, and a tier's cold shader container's
code). `"cold"`: a file of a tier's cold shader container (`Content/TierPaks/<tier>/Cold/Paks`, BaseWasmPakFileRules.ini
`[WasmForwardTierCold]`, `[WasmDeferredTierCold]`): mounted by the RHI with its tier, its code fetched after ready by that tier only. `check_stage.py` fails a stage
whose tags break these rules (a `"tier"` outside the three values among them).

The page posts the `wasm-cache.json` it read to the worker (`{type: 'bind', files}`) before the prefetch. The worker answers
that page, and its Workers (matched to the newest live page when they first ask), from that list, keeps the bindings in its
cache across restarts, and prunes only files that neither the current list nor a live page's list names: a tab keeps its
build across a deploy. A file is stored as complete only when its bytes hash to the list's sha1. **A file that differs from
the list** (size or sha1, over the decoded body: a host's `Content-Encoding: br` is no mismatch) is never stored, and:
- the game's code (`<Project>/Binaries/Wasm/*.js` and `*.wasm`) is hashed as it arrives and fetched once more with
  `cache: 'reload'` (`SW MISMATCH`); a second fetch that matches is used (`SW REFETCHED`; stored on a later visit). One that
  still differs is not run: the module's read errors at its end (`SW MODULE_REFUSED`, no `WebAssembly.Module` from it), every
  read of the file is refused (HTTP 502 with `X-UE-Mismatch: <json>`, `SW MISMATCH_CODE`), and each page is told
  (`{type: 'mismatch', kind: 'code', url, size, sha1, got: {size, sha1}}`); the page stops with the error card naming the file
  and both sizes and sha1s, and `UE_RUN ERROR {"kind":"mismatch","message":...}`. The page also checks the game script it
  read itself (WebCrypto; the same refetch, then the same stop; a refetch that fails stops too), so `?sw=0` runs no
  differing script; the module is checked only by the worker. Under `?sw=0` the page's check covers the script it runs
  only where it runs the bytes it read: not with `?blob=0`, nor for a script linked without `mainScriptUrlOrBlob` (loaded
  by URL again);
- a data file is read from the network as before (`SW CACHE_PUT_FAILED` / `SW ERROR`) and each page is told once
  (`kind: 'data'`): one notice under the bar and one toast for the first such file, one `PAGE MISMATCH data <file> is <n>
  bytes, sha1 <x>; wasm-cache.json lists <n> bytes, sha1 <y>` line per file, and the files in the error report's
  `mismatches`; the game loads on. A data file whose store fails (quota, a broken store) is not hashed, so such a
  mismatch is not reported. A code file whose download breaks (a network error) has no verdict: its read errors and the
  page's next load of it is read from the network unchecked, as before;
- the worker serves every page of its scope, so each page counts a `mismatch` message only for a file its own list names
  with the same sha1 and size (another tab may run another build), and asks for the mismatches found before its listener
  was up (`{type: 'mismatches'}`).

Not a security boundary (whoever controls the host controls the list, and `?sw=0` turns the worker off): it keeps a stale,
half-uploaded or mixed deploy from running silently. Files over 1 GiB are not hashed. `<scope>/__sw` lists the mismatches. A list that cannot be
fetched falls back to the last good one (one retry per 10 s). A file over 1 GiB, and every file not yet cached after a store failed for lack of room, is read from the network as ranges and never stored (`SW UNCACHED`, `SW STORE_BROKEN`, logged once). A read whose Blob cannot be read goes to the network (`SW READ_FAILED`). Every network read of a listed file, whole or a range, asks for its versioned URL (`<url>?v=<sha1>`, the URL its whole-file load asks for), never the bare one. A file whose whole-file load failed is read from the network for the rest of the worker's life, except a load the network broke (no response, or a body that stopped with a read error): the next page load (its navigation, or its `bind` after a hard reload) loads it again once (`SW RETRY`), and every read of that page joins the one load (UE-411927: a reload in the same session downloaded the module twice). A load an earlier visit cut off resumes after its stored 8 MiB pieces with a Range request (`SW RESUME`), which hosts answer without `Content-Encoding`: it resumes only when the identity bytes left are fewer than the file's whole Brotli (`br` in `wasm-cache.json`), else the `.br` loads again from byte 0 over the kept pieces (`SW RESUME_SKIPPED`). Pieces a worker stores count for its own later loads too. `SW ERROR` counts decoded bytes (`after <n> of <size> decoded bytes`) and names the response's wire size apart (`on the wire: br, the whole .br, <br> bytes` or `identity, <n> identity bytes`). `{"sw": "off"}` in `wasm-cache.json` turns the worker off
(and the isolation fallback with it). A file split into `parts` needs the worker: without it the page stops with a message. A `"late"` file must not be split (`check_stage.py` refuses it): before the release the worker reads a late file as ranges of its own URL, which a host of its parts does not serve, until the list records where each part starts.
**The game's module in the HTTP cache.** The worker's whole-file load of the game's module (`<Project>/Binaries/Wasm/*.wasm`, not
split into `parts` or staged pieces) asks for its versioned URL with `cache: 'force-cache'`, so the one download of a first visit
also leaves the browser's HTTP cache a copy, which return visits compile: the browser keeps the compiled code beside that entry,
and a response the worker builds from Cache Storage gets none. Other files load with `no-store`. 5 s after the first
visit's ready the worker checks the copy with `only-if-cached` and records the answer in its cache (`__ue/http-copy`); the page
asks the HTTP cache for the module only when that record holds it. A module the browser did not keep (Chrome drops an entry
over its per-entry limit, a fraction of its cache size, without an error) is recorded as refused (`SW HTTP_COPY <name>: not kept
by the HTTP cache`) and not asked about again. A module the data cache holds without a copy (an earlier worker stored it), or
one the browser has since evicted, is copied once, by one more download 5 s after a return visit's ready (`SW HTTP_COPY
<name>`); a copy the browser did not keep sets a size from which no module is copied again (`SW HTTP_COPY <name> skipped`).
The URL carries the module's sha1, so `force-cache` never serves another build's module.
A range read of a file whose whole-file load is in flight (`?swranges=net`, the default) is answered from the arriving bytes
when they are in, or soon: it waits when the file is 4 MiB or less and loaded as one stream (no staged head, body or tail:
the fetch backend's first read of a file is its first 2 MiB, so a network range would fetch most of such a file again, raw),
or when the load, at its rate so far, has the range's last byte in under 0.5 s. Otherwise (a larger file, read ahead of its
load) the range goes to the network at once and the load goes on behind it (`SW RANGE_NET`). A waiting read whose load
has brought no byte for 1 s (since its last byte or its start: a stalled connection) ends that load (`SW RANGE_STALL`),
which then fails as a load that broke off: the read (a range stored before first, `SW RANGE_CACHED`) and every later read of the file go to the network. One whose load breaks off (a cut-off connection) reads the file from the
network at once. `?swranges=wait` waits for every range, with no stall limit.
With `ue-sw-isolation` 1 the worker adds COOP/COEP only to the game page's own navigation and same-origin Worker scripts.
A page that stops on a card meaning the game cannot run here (the browser, GPU, device or site stops: `UE_RUN ERROR` with
`"stop"`) stops its own loads (`PAGE LOADS_STOPPED <why>`): it aborts its early module request and its fallback, posts no
prefetch, tier or late release and starts no module compile from then on, and posts `{type: 'stop', why}` to the worker. A
whole-file load the worker already runs for the page goes on. The page shows a GPU stop as soon as the adapter check fails,
and when that is before the worker is ready it posts no bind or prefetch and starts no module load at all.
