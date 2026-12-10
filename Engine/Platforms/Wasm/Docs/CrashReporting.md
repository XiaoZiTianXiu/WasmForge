# Crash reports

A web game that crashes produces a real UE crash report: the engine's `CrashContext.runtime-xml` with its portable call stack,
uploaded by the page after the module has stopped, in the format CrashReportClient sends, so the engine's crash pipeline takes
it. `CrashReportDetail` says what it holds, with CrashReportClient's meaning: `Minimal` (the default) reduces the context to a
list of fields ([What leaves: Minimal](#what-leaves): no ID of the player or the browser, no log or free text; of the command line only the options the page chose for the device);
`Standard` is what CrashReportClient sends from a desktop game, the context with its IDs (the account ID only when the player
allows contact) and the game's log ([What leaves: Standard](#what-leaves-standard)). Under either, the player's comment and
"Allow us to contact you" come from the [send dialog](#the-send-dialog). Off by default: nothing is uploaded, in any build configuration, until the project names an endpoint.
Breakpad symbols, with line records in the configurations that can have them, are written by build machines only, unless a
build asks otherwise.

What turns it on:

| Setting | Where | Default | What it costs |
|---|---|---|---|
| `CrashReportUrl=<https endpoint>` | `[/Script/WasmTargetPlatform.WasmTargetSettings]`, the project's `Platforms/Wasm/Config/WasmEngine.ini` | empty: the page sends nothing, shows no "Send a report" button, and a stopped pthread or an unhandled wasm rejection does not stop the page (as without crash reports) | nothing until a crash |
| `bWritePsym=True` / `False` in a `[WasmCrashSymbols]` section of the same ini (its own section, read by UnrealBuildTool: `WasmTargetRules.bWritePsym`; not in the settings' section, which saving Project Settings rewrites), `-WasmPsym` / `-NoWasmPsym` on the UBT command line (`-ubtargs=-WasmPsym` for BuildCookRun), or `WasmPlatform.bWritePsym` in the Target.cs | | on build machines (`IsBuildMachine=1`, which Horde sets), off elsewhere | the function-only `<Game>.wasm.psym` ([below](#breakpad-symbols-for-the-crash-backend-psym)): a post-build step of 7 to 14 s for Lyra Development (a 69 MB file); the link is unchanged |
| `bPsymLines=True` / `False` in `[WasmCrashSymbols]`, `-WasmPsymLines` / `-NoWasmPsymLines` on the UBT command line, or `WasmPlatform.bPsymLines` in the Target.cs | | on build machines (`IsBuildMachine=1`), off elsewhere; an explicit setting wins either way | line records in the `.psym` (Development, DebugGame, Debug; it writes the `.psym` too): Lyra Development's link 29 s to 199 s and 3.3 to 27.7 GB, a 274 MB `.psym` and a 719 MB debug `.wasm`, and about 130 s for the post-build step |

A Horde job that builds a game or the installed engine gets the `.psym` with file and line records by default (Development,
DebugGame and Debug; Shipping and Test name functions only). A job that wants function records only adds `-NoWasmPsymLines`
to its UBT arguments (BuildCookRun: `-ubtargs=-NoWasmPsymLines`; BuildGraph's Compile task: `Arguments="-NoWasmPsymLines"`);
one that wants none adds `-NoWasmPsym -NoWasmPsymLines`. A local build asks for lines with `-WasmPsymLines`.

## Setting an endpoint

Project Settings > Platforms > Wasm > Error reports (`[/Script/WasmTargetPlatform.WasmTargetSettings]` in the project's
`Platforms/Wasm/Config/WasmEngine.ini`); UAT writes them into the staged `index.html` ([PageContract.md](PageContract.md)):

| Setting | Page `<meta>` | What |
|---|---|---|
| `CrashReportUrl` | `ue-crash-url` | the endpoint, https (http only on `localhost` or `127.0.0.1`, for a local receiver). Empty (the default): no report, ever. Applies to every configuration, Shipping included |
| `bCrashReportAsksFirst` | `ue-crash-consent` | True (default, `ask`): the error card offers "Send a report", which opens the [send dialog](#the-send-dialog), and nothing leaves before its Send; a line under the buttons says what the report holds and names the endpoint's host (the report is built when the game stops, so Send uploads what the line and the dialog's details describe, and a report that will not be sent withdraws the button, the line and the dialog). False (`always`): the report goes at once, without the dialog (no comment, `bAllowToBeContacted` false, and no account ID) |
| `CrashReportDetail` | `ue-crash-detail` | `Minimal` (default, `minimal`): the allowlisted fields only ([What leaves](#what-leaves)); a page without the meta (a project's own template from before the setting) sends `minimal` too. `Standard` (`standard`): CrashReportClient's report ([below](#what-leaves-standard)), its log per `[CrashReportClient]` `bSendLogFile`. Under either, the player's comment and the contact opt-in come only from the [send dialog](#the-send-dialog) |
| `CrashReportFormat` | `ue-crash-format` | `Json` (default, `json`): one JSON POST, for an endpoint of your own (the format the page sent before). `CrashReportClient` (`crc`): CrashReportClient's Data Router upload, for the engine's crash pipeline |
| `bCrashReportEnsures` | `ue-crash-ensures` | also report the engine's first four distinct ensures, as non-fatal reports (only with `bCrashReportAsksFirst` False: the game goes on, so nobody is asked). Default False |
| (none: the page's own) | `ue-crash-contact` | `0` leaves "Allow us to contact you" out of the send dialog (CrashReportClient's `bHideAllowToBeContactedOption`); a project sets it in its own `Build/Wasm/Template/index.html`. Default `1`: the option is there, unticked |
| `bCrashReportOutOfMemory` | `ue-crash-oom` | also report a stop that ran out of memory: the page's out-of-memory card, or an engine context of type `OutOfMemory`. Default False: on phones and tablets most of them are the browser's memory limit for the tab, not a bug, so they are not uploaded (the console says `PAGE CRASH_REPORT not sent: out of memory (ue-crash-oom 0)`) |

```ini
[/Script/WasmTargetPlatform.WasmTargetSettings]
CrashReportUrl=https://crashes.example.com/api/crashreports
bCrashReportAsksFirst=True
CrashReportFormat=CrashReportClient
CrashReportDetail=Standard
```

A standard report follows one of the project's CrashReportClient settings, in the `[CrashReportClient]` section of its Engine
config (the section the engine hands CrashReportClient with a desktop crash, `FGenericCrashContext::ConfigSectionName`; read as
`FCrashReportCoreConfig` reads it). UAT writes it when it is set; unset, the template's value is CrashReportClient's own
default (`Engine/Programs/CrashReportClient/Config/DefaultEngine.ini`). The comment and "Allow us to contact you" are the
send dialog's, as on the web the player answers them there (`bAllowToBeContacted` and `UserCommentSizeLimit` are not read):

| `[CrashReportClient]` key | Page `<meta>` | Default | What |
|---|---|---|---|
| `bSendLogFile` | `ue-crash-send-log` | True (`1`) | False: no log (`FCrashUploadToDataRouter` skips the `.log`) |

The page posts cross-origin with `mode: 'cors'` and `credentials: 'omit'`, so the endpoint must answer the CORS preflight
(`Access-Control-Allow-Origin` for the game's origin, `Access-Control-Allow-Methods: POST`, `Access-Control-Allow-Headers:
Content-Type`). A report under 60 KB goes with `keepalive`, so it survives the player reloading at once. One crash report per
page load. `-nocrashreports` on the command line turns reports off for that run.

## What is uploaded

`crc` (CrashReportClient's `FCrashUploadToDataRouter`, `Engine/Source/Runtime/CrashReportCore/Private/CrashUpload.cpp`):

```
POST <CrashReportUrl>?AppID=CrashReporter&AppVersion=<EngineVersion>&AppEnvironment=<Dev|Release>&UploadType=crashreports&UserID=||
Content-Type: application/octet-stream
body: zlib( 'CR1', <folder> and <folder>.uecrash as 260-character ANSI arrays (int32 length, then the characters, zero-padded),
            int32 uncompressed size, int32 file count,
            per file: int32 index, the name as a 260-character array, int32 length + the bytes )   (little-endian)
```

`<folder>` is the context's `CrashGUID` (`UECC-Wasm-<GUID>_<index>`); `AppEnvironment` is `Dev` for an internal build;
`UserID` keeps CrashReportClient's `LoginId|EpicAccountId|OperatingSystemId` shape with each part empty. The files:
`CrashContext.runtime-xml` and `WasmCrashInfo.json`. An ensure's report is the same. The browser's
`CompressionStream('deflate')` is zlib; without it the page writes stored deflate blocks, which are zlib too.

`json`: one POST of `application/json`: `WasmCrashInfo.json`'s fields and `context` (the context as it leaves).

`WasmCrashInfo.json` (version 3): `version`, `project` (the `ue-project` name), `kind` (the page's: `abort`, `out-of-memory`,
`device-lost`, `network`, `mismatch`, `page`, `ensure`), the context's `crash_type`, `crash_guid`, `error_message` and `callstack`,
`context_source`, `files` (the staged binaries' file names and sha1s, the build's public file hashes) and `symbols` (the
symbol map's name).

### What leaves: Standard

What CrashReportClient uploads from a desktop game (`FPrimaryCrashProperties::UpdateIDs`, `FGenericErrorReport::SetUserComment`,
`FCrashUploadToDataRouter`), from the engine's context (`standardContext` in `Build/Template/wasm-play.js`):

- `CrashContext.runtime-xml`: every section and field the engine wrote (`RuntimeProperties` with `LoginId`, `MachineId`,
  `EpicAccountId`, `UserActivityHint`, `GameSessionID`, `Misc.*`; `PlatformProperties` with the page's `Wasm.*` fields;
  `EngineData`, with the GPU's name; `GameData`), with CrashReportClient's own changes: `UserName` empty and `CommandLine`
  the page's own options, as a minimal report has them ([Command line](#command-line); `CommandLineRemoved` when there are none, unless `IsInternalBuild` is true); `EpicAccountId`, `MachineId` and `LoginId` empty unless the player ticked "Allow us to contact
  you" in the [send dialog](#the-send-dialog) (so never under consent `always` or for an ensure, which have no dialog). The
  browser ID is the same for every game of the site and every page load, so on the web it goes only with the player's opt-in,
  as the account ID does (CrashReportClient sends it always).
  `UserDescription` and `bAllowToBeContacted` are the dialog's, once each, as in a minimal report. `ErrorMessage` (free text the page itself fills for a trap or a script error) has the JavaScript stack
  frames the engine appends to a fatal message (lines in a frame's own form) written as `CallStack`'s are, and any other URL
  of the page's own origin (or a `blob:` URL, parentheses in its path included) reduced to its file name, then passes the
  page's line mask ([PageContract.md](PageContract.md), Log masking) line by line; `CallStack` keeps its frames, each URL as its
  file name, as in a minimal report (the page's address is in every frame). Every other field (`UserActivityHint`,
  `GameSessionID`, a `BuildURL`, a game's `GameData`: a game can write anything there) passes the same reduction and line
  mask, unless its value has the form the [minimal report](#what-leaves) lists the field with (a GUID, a
  version label, a number) or it is one of the IDs above, sent as they are. The engine's `GPUBreadcrumbs` block (a nested
  block in `RuntimeProperties`) is left out. A section that holds anything else but plain elements is sent empty, as in a
  minimal report.
- `<Project>.log` (`crc`; `json`: `log_text`), with `bSendLogFile`: the game's log of this page load from the site's storage
  (OPFS `logs/`, the file the engine names), as "Download the log" takes it: without the engine's `MachineId` line and any line
  naming the login or account ID (the context carries the IDs), each line through the page's line mask (no command line, URL
  query value, key=value secret or token-like run), at most its last 4 MiB of UTF-8 bytes from a whole line (only that
  tail is read; a first line says how many bytes were left out). A file last written in the stop's own millisecond or later
  is not sent (it may be another tab's). A game whose `Saved` is in memory (iOS,
  `?saved=memory`, a browser that refuses OPFS) has none: `WasmCrashInfo.json`'s `log_missing` says why.
- the query's `UserID` is `<LoginId>|<EpicAccountId>|` (the web has no operating system ID), so `||` unless the player
  allowed contact.
- under consent `ask` the line under the buttons says the browser ID and the account ID are sent only if the player allows contact,
  and names the log while one may be sent (once the report is assembled, only when there is one).
- `WasmCrashInfo.json` adds `detail` (`standard`) and `log` (the log's file name, or empty).

An ensure's standard report is the same (its log as the browser lets the page read it while the game writes it). Each
standard stop logs `PAGE CRASH_REPORT detail standard: log <file> <n> characters` or `log none (<why>)`.

### What leaves

`Minimal` (and a page without `ue-crash-detail`). The page builds a new `FGenericCrashContext` from a list of the engine's fields (`reportFields` in `Build/Template/wasm-play.js`);
a field that is not listed, or whose value does not have the listed form (a number, a flag, a short build word, a build label without spaces or quotes), is left out:

| Section | Fields |
|---|---|
| `RuntimeProperties` | `CrashVersion`, `ExecutionGuid` (a random ID per run of the game, which ties a run's ensures to its crash), `CrashGUID`, `IsEnsure`, `IsStall`, `IsAssert`, `CrashType`, `ErrorMessage` (reduced, below), `CrashReporterMessage` (only `Attended` or `Unattended`), `SecondsSinceStart`, `IsInternalBuild`, `IsPerforceBuild`, `IsWithDebugInfo`, `IsSourceDistribution`, `IsUERelease`, `IsRequestingExit`, `GameName`, `ExecutableName`, `BuildConfiguration`, `PlatformName`, `PlatformFullName`, `PlatformNameIni`, `EngineMode`, `EngineModeEx`, `EngineVersion`, `EngineCompatibleVersion`, `BuildVersion`, `Symbols`, `CommandLine` ([below](#command-line)), `CrashDumpMode`, `NumMinidumpFramesToIgnore`, every `MemoryStats.*` number, `CallStack` (reduced, below), `PCallStack` (its frame lines), `PCallStackHash` |
| `PlatformProperties` | `Wasm.Module`, `Wasm.Symbols`, `Wasm.ContextSource`, `Wasm.PageKind`, `Wasm.JsThread`, `Wasm.Browser` (the browser's name, major version and OS, as the upload's own User-Agent header has them), `Wasm.Pointer64`, `Wasm.IsGameThread`, `Wasm.IsOutOfMemory`, `Wasm.HeapBytes`, `Wasm.HeapMaxBytes` |
| `EngineData` | `RHI.RHIName`, `RHI.FeatureLevel` (the web graphics tier) |
| added by the page | `bAllowToBeContacted` (RuntimeProperties, false unless the player opted in), and from the [send dialog](#the-send-dialog) only: `UserDescription` (the player's masked comment, RuntimeProperties), `Wasm.UserContact` (the address the player typed after opting in, PlatformProperties) |

Left out, among others: `LoginId` and `MachineId` (the random ID the engine keeps for the browser), `EpicAccountId`,
`UserName`, `BaseDir` and `RootDir`, `UserActivityHint`, the engine's own `UserDescription` (the page writes its own only from the send dialog's comment), `GameSessionID`, `DeploymentName`,
the CPU and OS fields (`Misc.*`), the GPU's name and device ID (`RHI.AdapterName`, `RHI.DeviceId`, `RHI.GPUVendor`), every
other engine data value, the game data (`FGenericCrashContext::SetGameData`), the locale, and `Wasm.JsStack`.

- `ErrorMessage` is reduced to where the error happened: the engine's `Fatal error: [File:<file>] [Line: <n>]`,
  `Assertion failed: [File:<file>] [Line: <n>]` or `Ensure condition failed: [File:<file>] [Line: <n>]` (without the checked
  expression, which the file and line name in the build's source, and without the message a fatal log or a `checkf` formats,
  which can hold anything the game printed), or a WebAssembly trap's kind, one of the browser engines' own trap texts
  (`trapKinds`: `RuntimeError: memory access out of bounds`). Any other message (an abort's or a script's text, a script's
  own `RuntimeError`, the browser's other text) is sent empty. `[File:]` keeps a path the build mapped (`/Engine/...`,
  `/Project/...`, relative with `./` or `../`, or from `Engine/Source`'s `Runtime/`, `Developer/`, `Editor/` or `ThirdParty/`) when it is
  one run of letters, digits and `_ . + / -`; any other path (an
  absolute one from `-WasmKeepSourcePaths` or `-WasmSeparateDwarf`, or one with a space, `,`, `@` or a letter outside ASCII)
  is reduced to its file name (`<file>` when that is not a source file name), so the message still says where. The reduced
  line then passes the page's line mask ([PageContract.md](PageContract.md), Log masking): a token-like run is masked.
- `CallStack` keeps only its frames: `at <function> (<file>:<line>:<column>)`, `at <file>:wasm-function[<n>]:0x<offset>` (V8)
  or `<function>@<file>:<location>` (SpiderMonkey, JavaScriptCore), each URL of the page's own origin reduced to its file name
  (no host, folders or query; the game's files load from the page's folder; a file name that does not read as a name, a token
  used as one, reads `<page>`); a frame of another host's script (a portal's ad or
  analytics tag that wraps a callback) reads `<other>`, and one of a browser extension's script (`chrome-extension:`,
  `moz-extension:`, `safari-web-extension:`, Safari's `webkit-masked-url:`, any scheme but http and https) `<extension>`, so a
  report names no other site's file and no installed extension (UE-415553). A URL is read against the page's address, so a
  protocol-relative `//host/file.js` is another host's. Such a frame keeps no function name either (`at <function> (<other>:…)`,
  `@<extension>:…`), since a script's names can identify it; on the page's own frames a function name that is not an
  identifier path reads `<function>`. An exception's message lines are left out.
  `PCallStack` is what the crash pipeline symbolicates.

### Command line

`CommandLine` holds only the switches the page itself decides for the device, each with the value the page writes for it
(`reportSwitches` in `wasm-play.js`), taken from the arguments the engine started with (`Module.arguments`):

| Switches | Value |
|---|---|
| `-nothreading`, `-nosound`, `-WebAudioThread`, `-NoWebAudioThread` (threading and sound) | none |
| `-WebGPUSM5`, `-WebGPUNoSM5`, `-WebGPUMobileDeferred`, `-WebGPUNoMobileDeferred`, `-WebGPUASTC` (the tier and its textures) | none |
| `-windowed`, `-ForceRes` | none |
| `-resx=`, `-resy=` (the canvas size) | up to 5 digits |
| `-WebFrameRateLimit=`, `-WebWorkerThreads=` | up to 3 digits |
| `-WebScreenPercentage=` | 2 or 3 digits |
| `-WebQualityPreset=` | `Low`, `Medium`, `High`, `Epic` or `Cinematic` |
| `-WebBrowserLang=`, `-culture=` | a language with an optional script and region (`en`, `pt-BR`, `zh-Hant-TW`) |

Keys match in any case, whatever the source (the page, the staged `UECommandLine.txt`, a link's `?args=`, a page script). Every
other argument, and a listed switch with any other value, is left out: the map, a project's own switches, `-ini:` overrides,
`-ExecCmds=`, and any credential or token, also one a later change adds to the command line, since an argument is reported only
once its switch is on this list. The engine's own `CommandLine` (`[command line removed]`, `WasmPlatformCrashContext.cpp`) is
not read. With none of the switches, or arguments the page cannot read, the context has no `CommandLine`; a context the page
builds itself (a crash before the engine ran) has none either. The error card's consent line says the report holds "the
settings the page chose for this device".

Nothing else leaves: no cookies (`credentials: 'omit'`), no Referer, no storage contents, no log, no engine lines, no page
address, title or query string, and no list of the files that differed from `wasm-cache.json`.

The browser itself sends, with every upload as with any request: the `Origin` header (the hosting site's scheme, host and
port), the player's IP address and the browser's full `User-Agent` string. The page cannot leave these out. The `User-Agent`
says more than the report's `Wasm.Browser` field (the full browser and OS versions). An endpoint that stores requests keeps
them; Data Router stores the IP address and `User-Agent`, as it does for every platform's crash reports.

Each field's value must have the form of what the engine writes (its own words by name, names and build labels as one run
of letters, digits and `_ . + -`, build labels also `* @`; no space, `:`, `/` or quote), so a field cannot carry free text (the send dialog's comment and address, which the player types and sees in the details, are the only exceptions).
A section of the context that holds anything but plain `<Name>value</Name>` elements (a game key with `<` or `>`, which the
engine writes unescaped, could write an element of its own) is sent empty.

The report is built when the game stops, under both consents, so an error after the stop (a render-fence timeout after a
stopped main thread, say) does not become its context; under consent `ask` the click uploads it (a retry after a failed
upload sends the same bytes). Each upload logs `PAGE CRASH_REPORT sent <format> <kind> <bytes> bytes, status <n>, CrashGUID
<guid>, endpoint <origin and path>, request id <X-Epic-Correlation-ID or X-Request-ID when the response exposes it, or none>`;
a failure logs `PAGE CRASH_REPORT failed, CrashGUID <guid or none>: ...` (an ensure's, `PAGE CRASH_REPORT ensure failed,
CrashGUID <guid>: ...`). The endpoint's query is never logged. The error card's log download keeps a CrashGUID readable.

## The send dialog

Under consent `ask`, "Send a report" opens CrashReportClient's dialog inside the error card (UE-415554; `reportDialog` in
`Build/Template/wasm-play.js`, built by the page so a project's own template gets it too):

- **Show details** / **Hide details**: the report exactly as Send would upload it now: `POST <the upload's whole URL>` (the
  `crc` format's query included, its `UserID` too), then
  the `json` body, or the `crc` container's `CrashContext.runtime-xml` and `WasmCrashInfo.json` (and a standard report's log). It follows the comment and the
  contact as they are typed.
- **Comment** (optional, at most 4000 characters, CrashReportClient's `UserCommentSizeLimit` default): sent as the context's
  `UserDescription` (RuntimeProperties) and `user_comment` in `WasmCrashInfo.json`. It is normalized (NFC, and the
  full-width forms of ASCII as ASCII, so a full-width equals sign, U+FF1D, is `=`; no other compatibility mapping, which could
  split a value with a space), loses Unicode's format characters (bidirectional controls and marks, zero-width characters,
  the soft hyphen; a line or paragraph separator is a line break), then passes the page's line mask (a query or fragment with
  a value, a URL's credentials, a JWT, a cookie, a `key=value` secret or a token-like run is masked; a line that names the
  command line is dropped) and two masks of its own: a value after a key whose letters mix Latin with Cyrillic or Greek
  (`password=` written with a Cyrillic U+0430 for its `a`), and a run of 20 or more letters and digits with both in it (a
  pasted code; not a path's name, next to a `/` or `\`). The details show it masked. The box says not to include passwords
  or other personal information.
- **Allow us to contact you about this report**: **off by default**, and the dialog says so ("Off by default. Unless you tick
  this, the report has no way to contact you."). Ticked, it asks for an email address; Send refuses to go without a usable
  one (ASCII only: a local part of RFC 5322's atext and dots, a domain of letters, digits and hyphens, so no bidirectional
  control, zero-width character or look-alike letter gets in). The report then says `bAllowToBeContacted` true (RuntimeProperties, CrashReportClient's field) and carries the address
  as `Wasm.UserContact` (PlatformProperties) and `contact` in `WasmCrashInfo.json`; under `Standard` it also sends the
  context's `EpicAccountId`, which is what CrashReportClient's opt-in adds, and the ID the game keeps for this browser
  (`MachineId`, `LoginId`, and the `UserID` query), which the page sends only with the opt-in (a minimal report has neither). Unticked (or unticked again, which clears the address), the report says
  `bAllowToBeContacted` false and holds no address. `ue-crash-contact` `0` leaves the option out.
- **Send** uploads; a failed upload says so in the dialog, and Send tries again with the same bytes. **Don't send** closes the
  dialog and sends nothing; the card's button opens it again with what was typed.

Every report (consent `always` and ensures too) carries `bAllowToBeContacted`, false unless the player ticked the box in the
dialog. `WasmCrashInfo.json` has `allow_contact` (always), and `user_comment` and `contact` only when there are any. The
console says `PAGE CRASH_REPORT dialog opened, contact off` (or `, no contact option`) and `PAGE CRASH_REPORT dialog closed
without sending`; it never logs the comment or the address. The dialog's texts go through the page strings
(`wasm-strings.js`): 'Send an error report', 'Show details', 'Hide details', 'What were you doing when the game stopped?
(optional)', 'Your comment is sent with the report. Do not include passwords or other personal information.', 'Allow us to
contact you about this report', 'Off by default. Unless you tick this, the report has no way to contact you.', 'Your email
address', 'Enter your email address, or untick "Allow us to contact you about this report".', 'Send', "Don't send",
'Sending...', 'Report sent', 'The report could not be sent. Try again.'

## Where the context comes from

| Crash | Context | Call stack |
|---|---|---|
| `check()`, `verify()`, a fatal log, `LowLevelFatalError` (any thread) | the engine's (`CrashType` `Assert`; `GPUCrash` after a GPU crash) | `emscripten_get_callstack` on the crashing thread |
| out of memory (the allocator's `OnOutOfMemory`; only with `bCrashReportOutOfMemory`) | the engine's (`OutOfMemory`): the generic handler frees the 2 MiB backup pool first, so the context can still be serialized | the same |
| a lost GPU device the page does not recover from | the engine's (`GPUCrash`: the RHI sets `GIsGPUCrashed` before its fatal error), or, when the loss ends the module from JavaScript, the session template completed by the page with `CrashType` `GPUCrash` | the crashing thread's, or the exception's |
| a wasm trap (`unreachable`, a memory access out of bounds, a null function pointer), an Emscripten abort (`abort()`, a JavaScript-side abort) | the engine's session template, completed by the page (`Crash`; `<Wasm.ContextSource>session</Wasm.ContextSource>`) | the JavaScript exception's stack |
| a crash before the engine's pre-init, a page script error | a minimal context the page builds (`<Wasm.ContextSource>page</Wasm.ContextSource>`) | the exception's stack, if any |
| an ensure (`bCrashReportEnsures`) | the engine's (`Ensure`), non-fatal; the game goes on | `emscripten_get_callstack` |

What is not reported: a compatibility refusal, the page's card that says the game can't run in this browser, on this GPU, on
this device or on this site (`wasm-play.js` `unsupportedTitles`: an old browser or one without WebGPU, a GPU without the
texture features or limits the game needs, or one that cannot build a shader the frame needs, a phone or tablet under
`MobileDevices=Block`, a page that is not cross-origin isolated), and a page opened from disk. Nothing of the game failed
there: the page builds no report, sends none under either consent, and the card shows no "Send a report" button
(`PAGE CRASH_REPORT not sent: compatibility stop (<stop>)` in the console; the page's `UE_RUN ERROR` line and its `ue-error`
event are unchanged). Such a card offers the project's `NativeBuildUrl` instead ([PageContract.md](PageContract.md)).

There is no signal handler and no crash reporter process: a fatal error writes its context (UTF-8 XML) into a static block of
the module's memory before it aborts (`WasmPlatformCrashContext.cpp`), and the page reads that block after the module has
stopped (the shared memory outlives the module; `Module.ueCrash`). A trap unwinds out of the module and no C++ runs, so the
engine writes, at start-up and again when the engine has started, a session template: the same XML with placeholders for the
message and the call stack, which the page fills from the exception (the template leaves out the properties of the moment of
a crash, such as the crashing thread and the heap; the page adds `<Wasm.JsThread>` `pthread` or `main`, where the stack came
from). A trap on a pthread reaches the page through
`Build/Link/wasm_crash.js` (`UE_CRASH_STACK <json>`), which forwards the exception's stack from the Worker; Emscripten's own
message carries no stack outside ASSERTIONS builds. Each wasm frame in the context's `<PCallStack>` is the module's file name,
base 0 and the frame's byte offset in the module (Chrome and Firefox give it; Safari gives function indices only, which
`<CallStack>` keeps). `<PCallStackHash>` is the SHA-1 of those offsets (each a little-endian uint64, as
`FGenericCrashContext::AddPortableCallStackHash` hashes them) in the engine's context and in the page's alike; a report with
no portable frames has an empty hash. V8 keeps 10 frames of a JavaScript stack by default; `wasm_crash.js` raises `Error.stackTraceLimit` to 64
in every thread (and the engine again before its capture), so a check() report carries the 18 frames above the crash path's.
In Shipping, `check()` is compiled out (`DO_CHECK` 0); `verify()`, fatal logs, out-of-memory, traps and aborts still report.

## Symbolizing

Every configuration links a symbol map, `<Game>.js.symbols` (function index to name), which UAT stages in `<stage>-Debug`
(never in the download set). Keep it, and the `.wasm`, with the build that was deployed. The report names them
(`<Wasm.Module>`, `<Wasm.Symbols>`; `WasmCrashInfo.json` lists the binaries' sha1s, so a report maps to its build).

```bat
:: the upload body as received, its CrashContext.runtime-xml (or the folder holding it), a JSON report, or any text
python Engine\Platforms\Wasm\Build\Tools\deploy\symbolize.py --symbols <stage>-Debug\<Project>\Binaries\Wasm\<Game>.js.symbols --wasm <stage>\<Project>\Binaries\Wasm\<Game>.wasm <report>
```

`--symbols` names each `wasm-function[N]` in the call stack; `--wasm` also names the `<PCallStack>` frames (their code offsets)
through the module's code section.

## Breakpad symbols for the crash backend (.psym)

The crash backend symbolizes a report with a Breakpad text symbol file per build. With `bWritePsym` (by default on build
machines only) the build
writes it after the link, `<Game>.wasm.psym` beside the game's `.js` (`Binaries/Wasm/`), from the linked `.wasm` and its symbol
map (`Build/Tools/deploy/wasm_psym.py`, a UnrealBuildTool post-build step). It and `<Game>.js.symbols` are the target's
build products (symbol files), so an installed engine's `UnrealGame` carries its own `.psym` beside `UnrealGame.js`, and a
symbol upload step finds it there; a content-only project's stage uses that `UnrealGame.wasm` and `.psym` as they are.
Staging copies the `.wasm` byte for byte under its own name, so the `.psym` written at build time is the staged one's: UAT
stages it into the debug folder, `<stage>-Debug/<Project>/Binaries/Wasm/` (archived with `-archive` as `<archive>-Debug`),
never into the stage folder that is deployed, and removes it with a warning if its MODULE line does not name the staged
`.wasm` (its file name and SHA-256). Upload it to

```
crash-reporter-client-artifacts-prod/<Symbols>/<Game>.wasm.psym
```

where `<Symbols>` is the `<Symbols>` value of the build's crash contexts (for example
`**UE5*Dev-Release-5.9-CL-60448700-Wasm-Development`), and keep it with the `.wasm` that was deployed.

| Record | What |
|---|---|
| `MODULE Wasm <arch> <id> <Game>.wasm` | `<arch>` `wasm32` for a 32-bit memory (a lowered Memory64 build, the default) else `wasm64`. `<id>`: the first 16 bytes of the SHA-256 of the staged (shipped) `.wasm` in upper-case hex, then age `0` (33 characters). The id names exactly one `.wasm`; `wasm_psym.py --module-id <Game>.wasm` prints it for a deployed file |
| `FILE <n> <path>` | the DWARF line tables' files; the build maps the engine, project and emsdk folders to `/Engine`, `/Project` and `/emsdk` |
| `FUNC <addr> <size> 0 <name>` | every function of the shipped `.wasm`'s Code section: `<addr>` the file offset of its body (after the body's size), `<size>` to the next function's body (the next entry's size, which holds no code, included, so there is no gap between FUNCs; the last function: to its end). `<name>`: the name the link gave it (demangled C++ with parameters, as in `<Game>.js.symbols`) |
| `<addr> <size> <line> <file>` | the DWARF line table, under its FUNC. Code inlined into a function stays in the outer function's FUNC, with the inlined source's own file and line (no `INLINE` records). A function without line records (every function, by default) has one record of line 0 over its body, in a `FILE` named after the module: Breakpad reads line 0 as no line, and the engine's `BreakpadSymbolEncoder`, which builds its lookup from line records only, finds the function |

Addresses are byte offsets from the start of the shipped `.wasm` file, as the `<PCallStack>` frames are (and the `0x...` of a
Chrome or Firefox wasm frame): a frame resolves to the FUNC whose `[addr, addr + size)` holds it, and to the line record that
holds it. Wasm DWARF counts from the start of the Code section's contents (the function count after the section's id and
size), so the tool adds the shipped `.wasm`'s Code-section contents offset to every DWARF address (Lyra: `0x15bcb7`; a frame
at `0x3d6ec0` is DWARF address `0x27b209`). `wasm_psym.py --lookup <psym> <report>` resolves a report's frames the same way.

With `bWritePsym` alone the `.psym` names functions only (FUNC records, as `symbolize.py` names them, each with its line-0
record), in every configuration: the link is as without crash symbols, and the post-build step writes the `.psym` from the
`.wasm` and the symbol map in seconds. The crash backend then gives a function name for each frame but no file and line.
Line records (`FILE` records, and under each FUNC its `<addr> <size> <line> <file>` records) are on by default on build
machines (`IsBuildMachine=1`) for the builds that link without Binaryen's optimizer (Development, DebugGame and Debug), and
an opt-in elsewhere: `-WasmPsymLines` / `-NoWasmPsymLines` on the UBT command line (`-ubtargs=-WasmPsymLines` for
BuildCookRun), `bPsymLines=True` / `False` in the ini's `[WasmCrashSymbols]` section, or `WasmPlatform.bPsymLines` in the
Target.cs, each over the default; it writes the `.psym` whatever `bWritePsym` says. The compiles then add `-gline-tables-only -fdebug-default-version=4
-gno-column-info` (no code change), and the link (em++ `-gseparate-dwarf`) writes the DWARF into `<Game>.wasm.debug.wasm`,
which the post-build step reads. With DWARF in the module Binaryen keeps each function's local declarations in their
original order (other code bytes than a link without DWARF), so the link then rewrites the shipped `.wasm` the way a link
without DWARF writes it (`Build/Link/dwarf_post_link.py`): the shipped `.wasm`'s code is the same as without the setting,
and `wasm_psym.py` matches the debug `.wasm`'s functions to the shipped ones instruction by instruction (a debug `.wasm` from
another link is refused). Shipping and Test link at `-O3`, where Binaryen's optimizer would run only the passes that keep
DWARF valid, so they ignore the setting and name functions only. A build that cannot write the `.psym` (no Python, a
missing file, a symbol map or a debug `.wasm` from another link) fails with the tool's error.

What the line records cost, with `-WasmPsymLines` (Lyra Development, 192-core Linux host): the link 29 s and 3.3 GB without
it, 199 s and 27.7 GB with it (Binaryen keeps the DWARF through its passes); `<Game>.wasm.debug.wasm` 719 MB and the `.psym` 274 MB (368,792 functions,
11.8 million line records), both in the debug folder only; the package step's `wasm_psym.py` about 130 s and 9.4 GB. Binaryen
rewrites the DWARF it keeps loosely: its `.debug_info` is not readable past its first units, `DW_AT_stmt_list` keeps the old
offsets, and the line rows of an inline function's copies that the link dropped land on the copy it kept. The tool reads only
the line tables (keeping, per function, the one sequence that spans its body), takes the functions from the Code section and
the names from the debug `.wasm`'s name section; llvm-symbolizer finds no lines in such a file.

To write it again (the staged `.wasm`, not a later build's; `--debug-wasm` only for a build with `-WasmPsymLines`):

```bat
python Engine\Platforms\Wasm\Build\Tools\deploy\wasm_psym.py --wasm <stage>\<Project>\Binaries\Wasm\<Game>.wasm --debug-wasm <stage>-Debug\<Project>\Binaries\Wasm\<Game>.wasm.debug.wasm --symbols <stage>-Debug\<Project>\Binaries\Wasm\<Game>.js.symbols -o <stage>-Debug\<Project>\Binaries\Wasm\<Game>.wasm.psym
:: resolve a report's <PCallStack> frames (the upload body, its CrashContext.runtime-xml, or hex offsets)
python Engine\Platforms\Wasm\Build\Tools\deploy\wasm_psym.py --lookup <Game>.wasm.psym <report>
```

## Known limits

Paths are under `Engine/Platforms/Wasm/`; line numbers as of this writing.

- `Source/Runtime/Core/Private/WasmPlatformCrashContext.cpp:384`, `:357`, `:178`: the fatal context, the session template and an ensure report serialize the engine's and game's crash data (`FGenericCrashContext::SetEngineData`/`SetGameData`) without a lock against another thread's writes, as the other platforms' crash handlers do; a write at that moment can corrupt the context or crash the crash path.
- `Source/Runtime/Core/Private/WasmPlatformCrashContext.cpp:384` (called from `WasmPlatformOutputDevices.cpp:49`): the whole context is serialized before the 256 KiB limit applies; very large crash data after an out-of-memory can exhaust the reserve the handler freed, and the page then completes the session template instead.
- `Source/Runtime/Core/Private/WasmPlatformCrashContext.cpp:182`: an ensure report keeps its serialized context for the session (at most four, the ensures reported).
- `Source/Runtime/Core/Private/WasmPlatformCrashContext.cpp:386`: characters XML 1.0 forbids in the engine's own fields reach the context as the engine wrote them (the page drops them only from the fields it rewrites).
- `Source/Runtime/Core/Private/WasmPlatformMisc.cpp:136`: the session template is first written at `PlatformInit`; a trap before it gets the page's minimal context (no engine version or build configuration).
- `Source/Runtime/Core/Private/WasmPlatformCrashContext.cpp:257`, `Build/Template/wasm-play.js:377`: the portable call stack takes every wasm frame; frames of another wasm module a page script runs are not told apart from the game's.
- `Build/Template/wasm-loader.js:824`: with an endpoint, any unhandled `WebAssembly.RuntimeError` rejection stops the game and is reported, a page script's own wasm module's too; an Emscripten abort with no wasm frames carries no wasm stack. A rejection is taken for a trap only when its stack has `wasm-function[N]` frames or an `Aborted(` message; a browser that names frames `$funcN` (a module with a name section) is not stopped on.
- `Build/Template/wasm-play.js:365`: the game's module is the first `.wasm` in the stage's file list (a Wasm stage has one).
- `Build/Template/wasm-play.js` (`crashBuild`): under `Minimal` the `crc` format's `UserID` is `||` (each part empty); CrashReportClient always fills `LoginId`, so a receiver that requires it would refuse a minimal report.
- `Build/Template/wasm-play.js` (`standardContext`, `crashLogFile`): a standard report sends every context field the engine wrote; a field that is not in its minimal-report form passes the page's line mask, as `ErrorMessage` and the log do, and `CallStack` is reduced to its frames. The line mask masks values it recognizes (a query, a key's value, a token-like run); free text without one is sent as written. The log is the last 4 MiB of this page load's log; a log kept in memory is not sent.
- `Build/Template/wasm-play.js` (`reportStack`): a frame is told by its shape; a line of an exception's message that has a frame's exact shape (`at Name (file.js:1:2)`) is kept as a frame, its URL reduced to the file name.
- `Build/Template/wasm-play.js:393`: a frame's URL query is removed up to its `:line:column`; a query value that itself ends in `:digits` on a frame without a location keeps those digits.
- `Build/Template/wasm-play.js:348`: a report waits up to 2 s for the engine's context (a reload in that time loses it); an earlier recorded stop can shorten the wait.
- `Source/Runtime/WebGPURHI/Private/WebGPUDevice.cpp:1566`: `GIsGPUCrashed` is a plain bool written from the device-lost callback, as other RHIs write it; a concurrent read (hang detection) is a data race.
- `Build/Tools/deploy/wasm_psym.py:978`: the last 4 bytes of the last function carry the module's FILE and line 0 (the record the engine's BreakpadSymbolEncoder needs to size that function).
- `Build/Tools/deploy/wasm_psym.py:911`: a DWARF row of line 0 is a line-0 record; the engine's BreakpadSymbolEncoder reads line 0 as the previous record's line.
- `Build/Tools/deploy/wasm_psym.py` (CodeMap, symbol map check): a debug `.wasm` or symbol map of another link with the same code and function count is not told apart; the build deletes and writes both with each link, so only a hand-made input can mix them.
- `Build/Tools/deploy/wasm_psym.py:603`: DWARF 5 string offsets assume `DW_AT_str_offsets_base` comes first; the build emits DWARF 4.
- `Source/Programs/UnrealBuildTool/WasmTargetRules.cs:112`: `bPsymLines` changes the compile, so a target that sets it other than its default needs its own build environment (not an installed engine's), in every configuration; `-WasmPsymLines` gives lines only to the code compiled in that build. On a build machine every web compile adds `-gline-tables-only` by default, and Development, DebugGame and Debug links take the DWARF path (Lyra Development: 29 s to 199 s).
- `Source/Programs/UnrealBuildTool/WasmToolChain.cs:106`: line records need the `-O1` link that `LinkOptimization` picks; a level given through `ExtraLinkArgs` is not seen.
- `Source/Programs/UnrealBuildTool/WasmToolChain.cs:803`: with the `.psym` on, the symbol map is a link output; a link whose extra arguments keep em++ from writing it links again each build (and names functions by index). With it off, a map deleted by hand comes back only with the next link.
- `Source/Programs/UnrealBuildTool/WasmToolChain.cs:927`: the DWARF post-link step keeps the name section for `-WasmKeepNames` and for `ExtraLinkArgs`, not for other link arguments that ask for it.
- `Build/Link/dwarf_post_link.py:102`: a link interrupted while em++ runs can leave partial outputs; UBT deletes them before the next link.
- `Source/Programs/AutomationTool/WasmPlatform.Automation.cs:1035`: with `-separatedebuginfo`, the debug files (the symbol map, the `.psym`) are in the separate debug stage, which `-archive` does not copy.
- `Build/Tools/deploy/symbolize.py:250`, `:133`: a damaged compressed upload is read as text; a `$funcN` frame whose module URL comes after it is named from the game's map.

## Testing

Non-Shipping builds have `wasm.CrashTest <kind> [game|worker|main]` (a target can define `WASM_CRASH_TEST=1` to keep it in
Shipping): `check`, `fatal`, `ensure`, `trap` (`unreachable`), `nullcall` (a null function pointer), `oob` (a write past the
end of memory), `nullwrite` (address 0 is ordinary linear memory in WebAssembly: it does not trap), `abort` (Emscripten's
abort, no engine context), `jsabort` (an abort from JavaScript), `oom`. From the page: `?args=-ExecCmds="wasm.CrashTest check"`,
or the harness's `--input "20:exec=wasm.CrashTest trap worker"`; `-WasmCrashTest=<kind>[,<thread>][,<seconds>]` on the command
line does the same that many seconds (default 5) after the engine started (a build with no console, such as Shipping with
`WASM_CRASH_TEST=1`). `debug threadcheck` may run its task on the game thread (the waiting thread can run it); `wasm.CrashTest
<kind> worker` always runs on a task-graph worker. A local receiver that takes the upload and writes out every file: any HTTP
server that answers the CORS preflight and decompresses the body as above; `symbolize.py` reads the body as is.

The planted-secrets regression test (`Build/TemplateTests/crash_secrets.mjs`, run by `page_smoke.mjs`): the InfoSec review's
samples plant a unique value (`QZ<nn>...`) wherever a secret can be: every context field a report leaves out, free text in the
fields it sends, a forged key, the game's sections, the session template, a JavaScript stack (queries, credentials, hosts, path
tokens, a script's error text), the abort text, the page's address (`?args=`, its query and fragment), the game's log, the user
agent and the page's storage. Each sample is reported through every path (the engine's context, the session template, the page's
own context, a trap alone, an out-of-memory stop, an ensure; `json` and `crc`; consent `always` and `ask` with the click), and the
test fails when any planted value is in anything that leaves (the POST's address, headers and bytes, each file of the `crc`
container), or in the page's `PAGE CRASH_` lines and the line under the button, or when an upload goes with a referrer or
credentials. A change that makes a report carry more (a Standard report's log or IDs) adds its own samples and keeps this test
passing; a new field that may carry a planted value is the change to review, not the test to relax.
