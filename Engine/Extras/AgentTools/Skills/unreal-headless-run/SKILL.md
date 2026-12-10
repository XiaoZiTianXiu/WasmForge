---
name: unreal-headless-run
description: Run the Unreal Engine 5.9 editor, a commandlet, a Python script, the game (-game) or a packaged build unattended and read the outcome reliably. Use when asked to run, boot, smoke-test or automate Unreal without a person watching, when a run hangs, shows a dialog or exits 0 without doing anything, or when you need its exit code, result file or markers.
---

# Run Unreal headless

## 1. Pick the process

| Goal | Command (Windows; `<E>` = engine root, `<P>` = full path of the `.uproject`) |
|---|---|
| editor Python script | `<E>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe <P> -AgentMode -run=pythonscript -script=<file.py>` (the commandlet turns the Python plugin on by itself; the project needs no plugin entry) |
| commandlet | `UnrealEditor-Cmd.exe <P> -AgentMode -run=<Name> <args>` (`<Name>` is the class name without `Commandlet`; find them with a search for `*Commandlet.cpp`) |
| game from the editor binaries | `UnrealEditor.exe <P> <Map> -game -AgentMode -ResX=1280 -ResY=720` |
| packaged game | `<Archive>\Windows\<Project>.exe -AgentMode` (Development or Test; Shipping ignores most switches) |
| automation tests | `UnrealEditor-Cmd.exe <P> -AgentMode -ExecCmds="Automation RunTests <Filter>; Quit" -TestExit="Automation Test Queue Empty"` |

`-AgentMode` (or `UE_AGENT_MODE=1`; processes it starts inherit only the no-dialog part) implies `-unattended -nosplash -nopause`, `-RenderOffScreen` unless
`-nullrhi`, JSON on stdout for commandlets, and answers every message box with its default instead of showing it. Add `-nullrhi` when nothing
must be drawn (fastest; no shaders). A `-game` run writes nothing to stdout unless you add `-stdout`; read its log or
`-JsonLog=<file>` instead.

To end a game run on purpose after a while, use `-Seconds=<N>` (the engine exits cleanly with 0 after N seconds of play; not in Shipping builds) or
`-ExecCmds="<commands>; Quit"`; `-ExitTimeout` is a failure limit, not a way to stop.

## 2. Always bound it

- `-ExitTimeout=<s>`: hard limit, exit 124.
- `-NoProgressTimeout=<s>`: no log line for that long, exit 125.
- `-HangTimeout=<s>`: once the engine loop has run a frame (editor, `-game`), a game thread without a heartbeat for that long
  exits 126 with every thread's stack in the log. Agent mode defaults to 300 s (900 s in the editor); `-HangTimeout=0` turns it off. Commandlets
  without an engine loop are not checked: bound them with `-NoProgressTimeout`.
- Your own wrapper still needs an outer timeout: kill the process tree at limit + 60 s.
- To see the watchdogs work: `-game -ExecCmds="debug softlock" -HangTimeout=30` exits 126; a script that sleeps silently under
  `-NoProgressTimeout=60` exits 125.

## 3. Read the outcome

1. The process exit code is the authority: 0 ok, 1 error, 3 fatal or crash, 124 timeout, 125 no progress, 126 hang, 130 killed
   (a commandlet that returns -1 exits with -1 or 255; a Windows crash shows as 3221225477 = 0xC0000005).
2. The result file `<Project>/Saved/Logs/<exe>-<pid>.result.json` (or `-ResultFile=<path>`): `exit_code` and `reason` (`ok`,
   `exit_request`, `fatal`, `fatal_or_crash`, `timeout`, `no_progress`, `hang`), `exit_request` (the requested code and the
   call site that asked to exit), error and warning counts per category and the first distinct errors (`log`), `markers`,
   `suppressed_dialogs` (each one is a question nobody answered), `fatal_message`. It is written at engine exit: a crash
   during teardown after that point is not in it, so compare it with the exit code.
3. Markers in the log: `UE_RUN DONE <code>`, `UE_RUN ERROR <json>`, `UE_RUN CONFIG <json>` on every run; `UE_RUN READY` comes
   from web pages (and programs that print it themselves), not from native editor or `-game` runs: there, "the map is up" is
   the `LogLoad: Took ... to LoadMap(...)` line. `-UERunMarkerLog=<path>` copies the markers to a small file you can poll.
4. The log: `python <E>/Engine/Extras/AgentTools/ue_log_digest.py <Project>/Saved/Logs/<Project>.log` (see the
   `unreal-log-triage` skill).

A pass is process exit 0 AND `reason: ok` AND no errors you did not expect. A stock project's `-game` run can log engine
errors that are not yours: record one clean run of the unchanged project and judge later runs with
`ue_log_digest.py --baseline <that log>`. Anything else is read before it is retried. For a script, also check its own
output (the file it was meant to write), not only the process.

## 4. Traps

- Git Bash: `/Game/...` arguments become `C:/Program Files/Git/Game/...` (set `MSYS_NO_PATHCONV=1`); unquoted `E:\Work` becomes
  `E:Work`; `cmd //c "x.bat"` may run nothing and exit 0. Agent mode refuses such arguments with exit 1
  (`kind: mangled_argument`), but quote paths anyway.
- Never start the run with `Start-Process -Wait` or `&`/`start`: the wait can hang on a helper child (zenserver, ShaderCompileWorker)
  that outlives the editor. Wait on the process itself.
- Two processes on one project share `Saved/` and its Zen data directory: give each concurrent run its own `-ZenDataPath=` and
  `-abslog=<file>` or they corrupt each other's state.
- The first run of a project compiles shaders and fills the DDC: allow minutes, not seconds, or pass `-nullrhi`.
- A dialog in the result means the run took a default answer (for example "No" to "rebuild modules?"); fix the cause instead
  of relying on the default.
