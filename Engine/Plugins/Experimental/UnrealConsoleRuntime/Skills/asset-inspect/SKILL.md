---
name: asset-inspect
description: Read Unreal assets without opening the editor - list assets by path or class, dump one as JSON, walk dependencies and referencers, extract the stored thumbnail - through Unreal Console's daemon or MCP. Use for "what is in /Game/X", "what references this material", "show me this asset's properties".
---

# Inspect assets with Unreal Console

Start a host first (skill `unreal-console`): `python Engine/Extras/AgentTools/uc_client.py start --project <P.uproject>
--mode both --mcp-port <N>`. Every read below is safe to repeat. Asset paths are long package names (`/Game/Foo/Bar`)
or object paths (`/Game/Foo/Bar.Bar`); call from PowerShell or with `MSYS_NO_PATHCONV=1` so a shell does not rewrite them.

## List assets

MCP, the asset toolset's `GetAssets` (read the toolset's exact name from `list_toolsets`):

```
uc_client.py call --port <N> <AssetToolset> GetAssets '{"Filter": {"PackagePaths": ["/Engine/BasicShapes"], "ClassPaths": ["/Script/Engine.StaticMesh"]}, "MaxResults": 50}'
```

An empty `ClassPaths` matches every class; `bIncludeTags: true` adds the Asset Registry tags (slower). Content added on
disk after the host started is found after `ScanPaths` (`{"Paths": ["/Game/New"], "bForceRescan": true}`).

## One asset

- Registry data (no load): `GetAssetByObjectPath` `{"ObjectPath": "/Game/Foo/Bar.Bar", "bIncludeTags": true}`. An empty
  result means not found.
- Every property (loads the asset): the `DumpAsset` commandlet, as a daemon request or a one-shot run:

  ```
  uc_client.py daemon --marker <file> DumpAsset -AssetPath=/Engine/BasicShapes/Cube -Out=cube.json
  UnrealConsole.exe -run=DumpAsset -AssetPath=/Engine/BasicShapes/Cube -Out=cube.json
  ```

  `-Out` is relative to the project's `Saved` folder.

## Dependencies and referencers

`GetDependencies` / `GetReferencers` with `{"PackageName": "/Game/Foo/Bar", "Options": {"bIncludeHardPackageReferences":
true, "bIncludeSoftPackageReferences": true}}`. They return package names; walk further one call per package.

## Thumbnail

`dump-thumbnail -AssetPath=/Game/Foo/Bar -Out=bar.png` (daemon) or `DumpThumbnail` (MCP) writes the thumbnail stored in
the package: no render, no load. An asset saved without a thumbnail has none; that is not an error of the host.

## Python for anything else

`RunPython` with a script path, or `-run=pythonscript -script=<file.py>`. `unreal.EditorAssetLibrary`,
`unreal.AssetRegistryHelpers` and `unreal.SystemLibrary` work as in the editor; print JSON and parse it.

## Plugin content

`/PluginName/...` paths of a plugin whose content is not mounted yet: send `mount-plugin <PluginName>` (daemon) or
`MountPlugin` (MCP) once, then read again.
