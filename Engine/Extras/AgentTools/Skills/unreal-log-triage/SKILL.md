---
name: unreal-log-triage
description: Find the real cause in an Unreal Engine 5.9 log, crash or failed run without reading 100,000 lines. Use when a build, cook, editor, commandlet or game run failed, crashed, hung or "worked but did nothing", when asked what went wrong in a log, or when comparing a bad run with a good one.
---

# Triage an Unreal log

## 1. Start with the exit code and the digest, not the log

The process's own exit code is the first fact: 0 ok, anything else failed, whatever a log or result file says afterwards
(a commandlet that returns -1 exits with -1 or 255). Then:

```
python <Engine>/Engine/Extras/AgentTools/ue_log_digest.py <log> [--baseline <log of a good run>] [--json]
```

It reads text logs, JSON-lines stdout (agent mode), the C# tools' JSON events, and the compiler, header tool (UHT) and linker
lines UnrealBuildTool writes (`<file>(<line>): error ...`, `<file>:<line>:<col>: error: ...`, `<file>(<line>): Error: ...`,
`lld-link: error: ...`, `clang++: error: ...`, `undefined reference to ...`; `--self-test` checks these shapes). It prints
the distinct errors and warnings with counts and first line numbers (numbers, paths and ids folded; source file and line
when known), a Python traceback as one error (its exception line and the last frame in your code), the categories that flood
the log, the `UE_RUN` markers and the exit lines (`Engine exit requested (reason: ...)`, a commandlet's result, UBT's and
UAT's result). `--baseline` drops problems the good run had too: what remains is what changed. Exit 1 means errors were
found. If the digest finds nothing but the process failed, grep the log for `error`, `Error:` and `fatal` before
concluding anything, and say so.

## 2. Where the logs are

| Run | Log |
|---|---|
| editor, `-game`, commandlet | `<Project>/Saved/Logs/<Project>.log` (older runs: `<Project>-backup-<time>.log`); `-abslog=<file>` puts it elsewhere |
| packaged game | `<Archive>/Windows/<Project>/Saved/Logs/` |
| UnrealBuildTool | `<Engine>/Engine/Programs/UnrealBuildTool/Log.txt` (the newest run; older ones are `Log-backup-<time>.txt`, plus `Log_JsonExport.txt`, ...) |
| AutomationTool (BuildCookRun) | `<Engine>/Engine/Programs/AutomationTool/Saved/Logs/` (the cook's own log is in `Cook-*.txt` there) |
| crash | `<Project>/Saved/Crashes/<id>/` (`CrashContext.runtime-xml`, the log copy, the minidump) ; `python <Engine>/Engine/Extras/AgentTools/ue_crash_triage.py <project folder>` groups every crash and ensure by signature |
| JSON records (`-JsonLog=<file>`) | where you asked; one JSON object per line, every verbosity |
| run result | `<Project>/Saved/Logs/<exe>-<pid>.result.json`, written when the run had `-AgentMode` (or `UE_AGENT_MODE=1`), `-UERunHarness` or `-ResultFile=<path>`; not written otherwise |

## 3. Read in this order

1. The process exit code (above), then the result file's `reason`, `exit_request` and `fatal_message`, or the last
   `Fatal error`, `Assertion failed` or `Unhandled Exception` block in the log: the stack under it names the failing
   function. When the result file and the exit code disagree, believe the exit code: the result file is written at engine
   exit, so a crash during teardown after it is not in it.
2. The **first** error, not the last: later errors are usually consequences (a missing module makes every asset that uses it
   fail to load). Exception: in a Python traceback the real error is the **last** line, and the line to fix is the last frame
   in your own script (the digest shows both).
3. The flood report: one category with tens of thousands of lines can hide the real error; silence it for the next run with
   `-LogCmds="LogFoo off"` or `-ini:Engine:[Core.Log]:LogFoo=Error`.
4. Warnings that name your change (a class, asset or plugin you touched) even when nothing errored.

## 4. Common shapes

- **Exit 0, nothing happened:** the command never reached the engine (a shell rewrote an argument, a `.bat` ran through
  `cmd //c`), or the map or commandlet name was wrong. Check the logged command line (`LogInit: Command Line:`).
- **A script or commandlet "worked" but its output is missing or broken:** read the exit code (a Python script that raises
  makes `-run=pythonscript` return -1: `LogPythonScriptCommandlet: Error: Python script executed with errors`), then the
  traceback, then the output file itself: a file opened for writing before the failure is left empty or cut short.
- **124/125/126:** the run watchdog fired; the game thread's stack (all threads for 126) is in the log on the lines that start
  the game-thread watchdog's name.
- **"Failed to load"/"Missing import"** after a cook: content references something that was not cooked or a plugin that is not
  enabled in the packaged build.
- **Shader compile errors:** search `LogShaderCompilers: Error`; the job name and the shader file and line follow.
- **UHT errors** (`<header>(<line>): Error: ...`, for example "can not be used as a value in a TMap": reflected containers
  cannot nest): the header tool stops the build before anything compiles, so every compile and link error behind it is still
  unseen. Expect a second round of errors after the fix.
- **Compiler and linker errors:** the first compiler error per file; `'X.h' file not found` means the module that owns
  `X.h` is missing from the `.Build.cs` dependencies; `LNK2019`/`undefined symbol` means a missing module dependency or a
  missing `<MODULE>_API` export (a missing export breaks only modular builds such as Editor targets; a monolithic game
  target still links).
- **"Hung shadermap"**: a shader job stopped; the line names the material.
