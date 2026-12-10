---
name: asset-modify
description: Change Unreal assets headlessly with Unreal Console - duplicate, set a property, save, delete - through its MCP asset tools (Perforce-aware) or editor Python, and confirm each change by reading it back. Use for scripted asset edits that do not need the editor UI.
---

# Modify assets with Unreal Console

Start a host first (skill `unreal-console`). A write is sent once: if its answer is lost, read the asset (skill
`asset-inspect`) to learn whether it happened before you try again.

## Two routes

1. **MCP asset tools** (`DuplicateAsset`, `SetProperty`, `SaveAsset`, `DeleteAsset` in the asset toolset). They check
   files out and mark new ones for add, so the host must run with `-p4` and a working Perforce connection; without it
   every mutation answers `Mutation tools require UnrealConsole to be launched with -p4 ...`.
2. **Editor Python** (`RunPython`, or `-run=pythonscript -script=<file.py>`): no source control needed; use it for
   projects that are not in Perforce (a template copy, a scratch project).

## Recipes (MCP, with -p4)

```
uc_client.py call --port <N> <AssetToolset> DuplicateAsset '{"SourceAssetPath": "/Engine/BasicShapes/Cube", "DestPackagePath": "/Game/Test/Cube"}'
uc_client.py call --port <N> <AssetToolset> SetProperty '{"AssetPath": "/Game/Test/Cube", "PropertyName": "LightMapResolution", "ValueJson": "128"}'
uc_client.py call --port <N> <AssetToolset> DeleteAsset '{"AssetPath": "/Game/Test/Cube"}'
```

`ValueJson` is a JSON literal: `"BLEND_Translucent"` for an enum, `1.5` for a float, `"/Game/Foo.Foo"` for an object
reference. `SetProperty` saves; `SaveAsset` saves an asset changed some other way. `DeleteAsset` removes the asset from
memory and the registry; a file already in the depot still needs `p4 delete`.

## Recipes (Python, no Perforce)

```python
import json, unreal
lib = unreal.EditorAssetLibrary
lib.duplicate_asset("/Engine/BasicShapes/Cube", "/Game/Test/Cube")
mesh = lib.load_asset("/Game/Test/Cube")
mesh.set_editor_property("light_map_resolution", 128)
lib.save_loaded_asset(mesh)
print(json.dumps({"lightmap": mesh.get_editor_property("light_map_resolution")}))
lib.delete_asset("/Game/Test/Cube")
```

## Confirm every change

Read the asset back (`GetAssetByObjectPath`, `DumpAsset`, or Python `get_editor_property`) and compare with what you
set. A write that answered ok but reads back unchanged usually means the asset was saved to a different path or the
property name is the C++ name in the wrong case (Python uses snake_case, `SetProperty` the C++ name).
