---
name: unreal-console
description: Run Unreal Engine 5.9 headless for asset and editor-scripting work with Unreal Console - pick the host and mode, start it, know when it is ready, drive it over its daemon or MCP, and avoid its known failure modes. Use before starting a full editor just to inspect, change or script assets.
---

# Unreal Console (UE 5.9)

Unreal Console (UC) is a headless editor: no window, no FEngineLoop, and no GPU until you ask it to render. It boots in
seconds instead of a minute,
starts the modules an asset needs when it loads (on demand), and serves commandlets, Python, a line daemon and MCP.
Use it for asset inspection and modification, editor Python, and commandlets, and to render a level to an image on a
machine with a GPU. Use the full editor for anything that needs viewports, PIE or editor UI.

## Pick a host

| Host | Command | Needs |
|---|---|---|
| standalone | `Engine/Binaries/Win64/UnrealConsole.exe [-projectdir=<dir>] <mode>` (or `<Project>/Binaries/Win64/UnrealConsole.exe` when built with `-project=`) | `UnrealConsole Win64 Development` built (monolithic, about 1,100 modules) |
| editor | `UnrealEditor-Cmd.exe <P.uproject> -unrealconsole -nullrhi <mode>` | an editor build of a project that enables the `UnrealConsoleRuntime` plugin (it is off by default) |

Both run the same code. The standalone exe compiles every module in, so it never meets a missing DLL; the editor host loads
DLLs and needs no extra build. A relocatable copy of the standalone exe comes from
`Engine/Build/BatchFiles/ExportUnrealConsole.bat <outdir> [-build] [-project=<P.uproject>]`.

## Pick a mode

- `-run=<Commandlet> [args]`: one command, then exit; the exit code is the commandlet's.
  `-run=DumpAsset -AssetPath=/Engine/BasicShapes/Cube -Out=cube.json` prints an asset as JSON.
- `-daemon [-port=N] [-marker=<file>]`: a long-lived process; one request per TCP connection on 127.0.0.1.
- `-mcp [-mcp-port=N]`: the MCP server at `http://127.0.0.1:N/mcp` (default port 8000; always pass your own).
  `-daemon -mcp` serves both. Add `-p4` for Perforce-aware write tools.
- `-interactive`: a REPL on stdin for people; agents use the daemon or MCP instead.

Always add `-unattended -nopause -nosplash` (or `-AgentMode`), and a port of your own for MCP so you never meet another
process's server.

## Start it and know it is ready

Use the client, which waits for real readiness and never sleeps a fixed time:

```
python Engine/Extras/AgentTools/uc_client.py start --project <P.uproject> --mode both --mcp-port <N>
```

It prints the marker path and the time to ready. Readiness signals, if you start the process yourself:

- daemon: the marker file (`-marker=`, default `<Project>/Saved/UnrealConsole/daemon-<pid>.json`) exists and parses; it
  holds `port`, `pid`, `mcp_url` and the session `token`. The log line is `UNREALCONSOLE_DAEMON_READY port=<p> pid=<pid>`.
- MCP: an `initialize` request answers. The log line is `UNREALCONSOLE_MCP_READY port=<p> url=... pid=<pid>`.
  `UNREALCONSOLE_MCP_FAILED` means the port was taken: pick another, do not retry the same one.

## Drive the daemon

Requests are one line, `<token> <command>`, and the answer is one JSON object (`ok`, then fields per command). The
client adds the token from the marker:

```
python Engine/Extras/AgentTools/uc_client.py daemon --marker <file> ping
python Engine/Extras/AgentTools/uc_client.py daemon --marker <file> listcommandlets
python Engine/Extras/AgentTools/uc_client.py daemon --marker <file> DumpAsset -AssetPath=/Game/Foo -Out=foo.json
python Engine/Extras/AgentTools/uc_client.py daemon --marker <file> cmd stat memory
python Engine/Extras/AgentTools/uc_client.py daemon --marker <file> quit
```

Built-ins: `help`, `ping`, `quit`, `gc`, `listcommandlets`, `cmd <console command>`, `mount-plugin <Name>`,
`dump-thumbnail -AssetPath=<p> -Out=<file>`; anything else runs as a commandlet. Output files go under the project's
`Saved` folder (a path that leaves it is refused). A request without the token is refused, and the whole line must
arrive within 5 s.

## Drive MCP

The same meta-tools as the editor (`list_toolsets`, `describe_toolsets`, `describe_tools`, `call_tool`); see the `unreal-mcp` skill.
UC adds two toolsets: the host toolset (`RunCommandlet`, `RunPython`, `ExecConsoleCommand`, `ListCommandlets`,
`GetProcessInfo`, `CollectGarbage`, `MountPlugin`, `Shutdown`) and the asset toolset (`GetAssets`, `GetAssetByObjectPath`,
`GetDependencies`, `GetReferencers`, `ScanPaths`, `DumpThumbnail`, `DuplicateAsset`, `SetProperty`, `SaveAsset`,
`DeleteAsset`). Read the exact toolset names from `list_toolsets` first:

```
python Engine/Extras/AgentTools/uc_client.py tools --port <N>
python Engine/Extras/AgentTools/uc_client.py call --port <N> <Toolset> GetProcessInfo
```

The asset skills, `asset-inspect` and `asset-modify` beside this one, give the recipes.

## Python

`RunPython` (MCP) or `-run=pythonscript -script=<file.py>` runs editor Python. `unreal.<Name>` resolves types from
modules that are not started yet (UC starts the owning module on first use), so do not import or load modules by hand
before you use a class.

## Render a level to an image

Rendering is off until a session asks for it, and only a long-lived session (`-daemon` or `-mcp`) renders: its idle loop
compiles shaders, streams textures and renders queued captures between requests.

1. Turn it on once: `cmd UnrealConsole.Rendering.Enable` on the daemon, or the host toolset's `EnableRendering` over MCP.
   The answer names the RHI (`Rendering is up (D3D12, PCD3D_SM6).`). It takes about 10 s with warm shader caches, minutes
   without; later calls return at once.
2. Load the level from Python: `unreal.EditorLoadingAndSavingUtils.load_map("/Game/Maps/MyLevel")`. It gets a renderer
   scene as it loads.
3. Let the session idle until the log goes quiet. The level's materials compile their shaders in the background; a
   capture taken first shows them with the default grid material.
4. Capture from Python: spawn a `unreal.SceneCapture2D`, give its `capture_component2d` a render target
   (`unreal.RenderingLibrary.create_render_target2d`), `capture_source` `SCS_FINAL_COLOR_LDR` and
   `always_persist_rendering_state` True, call `capture_scene()` a few dozen times so auto exposure settles, then
   `unreal.RenderingLibrary.export_render_target` into the project's `Saved` folder.

## Failure modes

- **Path mangling.** Git Bash rewrites arguments that start with `/` (`/Engine/BasicShapes/Cube` arrives prefixed with
  Git's install folder and the commandlet reports "Could not resolve asset path" with that folder). Set
  `MSYS_NO_PATHCONV=1` or call from PowerShell.
- **Blocked port.** `UNREALCONSOLE_MCP_FAILED` or a daemon that never writes its marker: another process holds the port.
- **Plugin content not mounted.** A `/PluginName/...` path that is not found: `mount-plugin <PluginName>` once, then retry
  the read (reads are safe to repeat; writes are not).
- **Lost answer to a write.** Do not resend a `DuplicateAsset`, `SetProperty`, `SaveAsset` or `DeleteAsset` blindly:
  read the asset first to see whether the write happened.
- **A crash** is exit code 3 with a stack on stderr; read the log (`<Project>/Saved/Logs`) with
  `Engine/Extras/AgentTools/ue_log_digest.py`.
- **Rendering.** Off until `UnrealConsole.Rendering.Enable`. On a machine without a GPU it fails and stays off for the
  process; thumbnails then come from the stored thumbnail (`dump-thumbnail`). A dark image means too few captures for
  auto exposure; a grid-textured one, shaders still compiling. `-run=` and `-interactive` don't render: use `-daemon` or
  `-mcp`.
