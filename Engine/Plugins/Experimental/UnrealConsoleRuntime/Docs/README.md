# Unreal Console in UE 5.9

Unreal Console is a headless Unreal Editor host for agents, tools and CI: asset inspection and modification, editor
Python, commandlets, a line daemon and an MCP server, with no window or FEngineLoop, and no GPU until a session asks to
render. It is ported from UE6 Main.

## Hosts

- **Editor host**: `UnrealEditor-Cmd.exe <P.uproject> -unrealconsole -nullrhi <mode>`. No extra build; the project must
  enable the `UnrealConsoleRuntime` plugin (`EnabledByDefault` is false, so a stock editor never loads it).
- **Standalone**: `UnrealConsole.exe`, a monolithic program target (`Engine/Source/Programs/UnrealConsole`).
  - Engine-only: `Engine\Build\BatchFiles\RunUBT.bat UnrealConsole Win64 Development` writes
    `Engine/Binaries/Win64/UnrealConsole.exe`.
  - Against a project: add `-project=<P.uproject>`; the exe goes to `<Project>/Binaries/Win64/`.
  - The target builds every editor module again in its own environment (`BuildEnvironment = Unique`): plan for a full
    build, and use UBA.
- **Export package**: `Engine\Build\BatchFiles\ExportUnrealConsole.bat <outdir> [-build] [-project=<P.uproject>]` copies
  the exe, its runtime DLLs, Python and a config pak into a folder that runs from anywhere
  (`<outdir>\Engine\Binaries\Win64\UnrealConsole.exe -projectdir=<dir> ...`).

## A project tunes the standalone build

`[UnrealConsole.Build]` in the project's `Config/DefaultEngine.ini` (read by `UnrealConsole.Target.cs` when built with
`-project=`):

```ini
[UnrealConsole.Build]
bEnableGameFeaturePlugins=true                    ; compile in <Project>/Plugins/GameFeatures/*
+EnablePlugins=<Plugin>
+DisablePlugins=<Plugin>                          ; plugins that do not build headless
+DisablePluginModules=<Plugin>:<Module>           ; leave one module of a needed plugin out
+IgnorePluginDependency=<Plugin>:<Referenced>     ; a plugin reference not to follow
```

Check a change with `RunUBT.bat UnrealConsole Win64 Development -project=<P.uproject> -Mode=JsonExport -OutputFile=<json>`
(seconds): the module list shows what the section added or removed.

## Modes, readiness, clients

`UnrealConsole -help` lists the modes (`-run=`, `-daemon`, `-mcp`, `-interactive`). Agents start and drive it with
`Engine/Extras/AgentTools/uc_client.py` (stdlib Python): it waits for the daemon marker or an MCP `initialize`, adds the
daemon's session token, and never retries a write. The skills beside this plugin explain the rest:

- `Skills/unreal-console`: hosts, modes, readiness, the daemon protocol, failure modes.
- `Skills/asset-inspect`: list, dump, dependencies, thumbnails.
- `Skills/asset-modify`: duplicate, set, save, delete, and reading each change back.

## Differences from UE6 in 5.9

- Delayed compiled-in type registration (`bSupportDelayedCompiledInTypes`, UE6's monolithic boot speed-up) is on
  in the standalone exe: a module's types register when it, or a module linking against it, loads. 5.9's UBT generates
  the module link table only for a target with its own build environment (UnrealConsole's). It needs
  `UnrealConsole.uclasses` beside the exe; without it (an export package doesn't copy it) every linked module's types
  register at start-up, as 5.8 does. Turn it off with `-NoDelayedTypes`, `bSupportDelayedCompiledInTypes = false` in the
  target, or `UE_WITH_DELAY_REGISTERED_MODULES=0`.
- The standalone target builds without debug information unless UBT is asked for it (`-DebugInfo=Engine` gives UE6's
  default).
- The daemon binds 127.0.0.1 only and needs the per-session token from its owner-only marker file in every request;
  output files of the daemon and the asset tools must stay under the project's `Saved` folder.
- Rendering on demand has an entry point: the `UnrealConsole.Rendering.Enable` console command (daemon `cmd`, Python
  `execute_console_command`, MCP `ExecConsoleCommand`) or the host toolset's `EnableRendering` tool. It creates the RHI,
  compiles the global shaders and gives worlds a renderer scene, so scene captures render the way a game view would. UE6
  brings rendering up the same way but nothing there asks for it. It needs a GPU and RenderCore's late shader
  registration, and a long-lived session (`-daemon`, `-mcp`), whose idle loop compiles shaders, streams textures and
  renders queued captures between requests; `-run=` and `-interactive` don't tick it. The `unreal-console` skill has the
  recipe.

## Tests

`Engine/Source/Programs/UnrealConsole/Tests/run_startup_regression.py` (UE6's startup regression harness) boots a host in
each mode and runs 35 checks; `--exe` picks the host.
