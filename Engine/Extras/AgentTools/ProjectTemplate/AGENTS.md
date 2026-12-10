# Notes for coding agents (Unreal Engine 5.9 project)

Short on purpose: every agent session reads this file. The engine's own `AGENTS.md` (engine root) has the full rules; its
skills are under `Engine/Extras/AgentTools/Skills/` and beside plugins in `<Plugin>/Skills/<name>/SKILL.md`.

## Where things are

- `<Project>.uproject`: the project file (plugins enabled here).
- `Config/Default*.ini`: project settings. Change behaviour for one run with `-ini:Engine:[Section]:Key=Value` instead of
  editing these files.
- `Content/`: assets (`.uasset`, `.umap`). Binary: never edit them as text, change them through the editor (Python, MCP or the
  UI).
- `Source/` (C++ projects only): game modules and the `*.Target.cs` files.
- `Saved/Logs/`: the log of every run (`<Project>.log`) and, in agent mode, its `*.result.json`.
- `Intermediate/`, `Saved/`, `Binaries/`, `DerivedDataCache/`: generated; never commit them.

## Build (C++ projects)

Climb only as far as the change needs (`<Engine>` is the engine root, `<Proj>` the full path of the `.uproject`):

| Change | First check |
|---|---|
| `.Build.cs`, `.Target.cs`, `.uproject` plugins | `<Engine>\Engine\Build\BatchFiles\RunUBT.bat <Project>Editor Win64 Development -Project=<Proj> -Mode=JsonExport -OutputFile=<json>` |
| one `.cpp` | the same with `-SingleFile=<path to .cpp>` (after one full build) |
| a module | the same with `-Module=<Module> -NoLink` |
| everything | `RunUBT.bat <Project>Editor Win64 Development -Project=<Proj>` |

Close the editor (or use Live Coding) before a build that relinks the editor module. One UnrealBuildTool per engine tree at a time.

## Run headless

Always pass `-AgentMode`: no dialogs, crashes become exit codes, JSON logs, a result file.

```bat
:: a Python script in the editor, no window
<Engine>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe <Proj> -AgentMode -run=pythonscript -script=<file.py>
:: the game, off-screen, ending after 120 s at most
<Engine>\Engine\Binaries\Win64\UnrealEditor.exe <Proj> -game -AgentMode -ExitTimeout=120 -NoProgressTimeout=60
:: a commandlet
<Engine>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe <Proj> -AgentMode -run=<Commandlet> <args>
```

- Add `-ExitTimeout=<s>` (exit 124) and `-NoProgressTimeout=<s>` (exit 125) to every unattended run.
- Exit codes: 0 ok, 1 error, 3 fatal or crash, 124 timeout, 125 no progress, 126 hang, 130 killed. A zero exit is not
  success: read `reason` and the error counts in `Saved/Logs/<exe>-<pid>.result.json`.
- Triage a log with `python <Engine>/Engine/Extras/AgentTools/ue_log_digest.py Saved/Logs/<Project>.log`.

## Drive a running editor

- Python: with the Python Editor Script Plugin enabled, `-ExecutePythonScript=<file.py>` runs a script in an editor that stays
  up; `-run=pythonscript` is the one-shot commandlet form.
- MCP: with the Model Context Protocol plugin enabled the editor serves its tools over MCP; pass `-ModelContextProtocolPort=<port>`
  so concurrent editors do not collide. Unreal Console, where installed, has its own skill.

## Shells and paths (Windows)

- Prefer PowerShell or `cmd.exe`. In Git Bash quote every Windows path or use forward slashes, set `MSYS_NO_PATHCONV=1` before
  arguments that start with `/` (`/Game/Maps/Main`), and never run a `.bat` through `cmd //c`.
- Asset paths are package names (`/Game/Maps/Main`), not file paths.

## Packaging

`<Engine>\Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<Proj> -platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive -archivedirectory=<absolute dir> -unattended`.
On a machine shared with other projects give this project its own Zen data directory outside the engine tree
(`-ZenDataPath=<dir>`, or `UE-LocalDataCachePath`). Shipping builds drop `-ini:`, `-ExecCmds` and the log: debug in Development.
