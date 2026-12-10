# UnrealCanvasApp

Unreal Canvas without a full project: the editor engine with UnrealCanvasBridge's panel as the whole window, on
the shared `EditorApp` code (see `../EditorApp/README.md`). There is no app code here: the target, the
project, its config, and a launch module (`Source/UnrealCanvasApp`) that only builds EditorApp's code with the
app's icon and name in the executable.

## Build and run

Windows:

```
Engine\Build\BatchFiles\RunUBT.bat UnrealCanvasApp Win64 Development
Engine\Binaries\Win64\UnrealCanvasApp.exe
```

Mac and Linux, from the branch root:

```
Engine/Build/BatchFiles/Mac/Build.sh UnrealCanvasApp Mac Development
open Engine/Binaries/Mac/UnrealCanvasApp.app

Engine/Build/BatchFiles/Linux/Build.sh UnrealCanvasApp Linux Development
Engine/Binaries/Linux/UnrealCanvasApp
```

## What works and what does not

The panel's native viewers (meshes, splats, video) render in their own preview scenes, so they need
no level. Imported meshes and splats go through UnrealCanvasBridge's conversion cache under the Unreal Canvas
storage root, which the full editor shares.

Anything that needs a level does not work here: Unreal Render and Sequence Render, the viewport
stream, cutouts and placing assets in a level.

There is no path into another editor yet. Send to Unreal imports into this app's own `/Game`, which
is `Content` in this folder. `.p4ignore.txt` keeps those assets, the receipt copy and the DDC out of
the depot, but they still live in the engine tree, shared by every user of the workspace.

The app uses the same Unreal Canvas storage and session as the full editor. Running both at once starts two
servers on the same canvases.

## Plugins

Listed in `Source/UnrealCanvasApp.Target.cs`. Engine plugins that are on by default are off here, so the
list names ImgMedia (TMV playback), WmfMedia, WebMMedia and GaussianSplat explicitly.
