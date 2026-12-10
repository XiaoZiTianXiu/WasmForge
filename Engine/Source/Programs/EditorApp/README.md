# EditorApp

The code of standalone editor apps: the stock editor engine with the app's own window instead of the
level editor. It knows no app. Each app is a folder beside this one with:

- `Source/<App>.Target.cs`: an Editor target with `LaunchModuleName = "<App>"`, its plugin list, and an
  `OutputFile` of `Binaries/<Platform>/<App>`. Without it a shared Editor target links as
  `UnrealEditor.exe` and replaces the editor. `UnrealCanvasApp.Target.cs` shows it, with the copy of
  the receipt into the app's `Binaries` folder that a build without `-Project=` needs.
- `Source/<App>/<App>.Build.cs`: the app's launch module, whose rules derive from `EditorApp`'s and
  add nothing else. `EditorApp`'s rules compile this folder's code into it, so the code stays in one
  place. A target that names `EditorApp` as its launch module fails to build.
- `Source/<App>/Private/Resources/Windows/<App>.rc` and the `.ico` it names: the executable's
  resources, so the splash, the windows, the taskbar and Explorer show the app's icon and name from
  the start. `UnrealCanvasApp.rc` is the template: the engine's dialogs, `Default.rc2` for the version
  info with the app's name, and the icon. They have to be in the app's own module: `EditorApp` is
  built once for every app, and a target's `WindowsPlatform.ApplicationIcon` also lands in the
  resource every engine module of a shared build links, so each switch between building the app
  and an editor would relink all of them.
- `<App>.uproject`: the app's own small project.
- `Config/DefaultEditor.ini`, section `[EditorApp]`, read from this file even when another project
  is open:
  - `Title`: window title, and the app's name on the Windows taskbar. Defaults to the executable's
    name.
  - `LayoutName`: the app's layout. Layouts are saved per user under their name for every editor,
    so each app needs its own. Defaults to `<App>_Layout_v1.0`.
  - `+RequiredTabs`: tab IDs the app cannot work without. Reopened if a saved layout closed them;
    the app exits if one has no spawner. The first one becomes the window's main tab, which cannot
    be closed or dragged out.
  - `MaxFPS`: frame rate cap. Defaults to 60; 0 leaves the engine's setting alone.
  - `MainMenu`: name of the tool menu shown as a menu bar above the window's tabs. The app owns its
    content: one of its plugins registers the menu. It gets a row of its own because a title bar
    only shows a menu while its window holds a major tab (the level editor, an asset editor), and
    an app's tabs are nomad tabs. Without this key the window has no menu bar.
- `Config/DefaultEditorLayout.ini` (optional): the default layout under `[EditorLayouts]`, in the
  format the editor saves layouts in. Without it the launcher puts the required tabs in one stack.

On Windows each app gets a taskbar app ID of its own, one per executable path, so the taskbar shows
the app's `Title` and pins the app, rather than a shortcut to the executable lending its own name and
icon.

`UnrealCanvasApp` is an example. Apps run on Windows, Mac and Linux; each platform's entry point is under
`Private/<Platform>`.

## How the launcher finds the app

The executable is named after its target (`UnrealCanvasApp.exe`). Without a project on the command line,
the launcher opens `<App>/<App>.uproject` from the engine's `Source/Programs` folder or a restricted
one.

A project passed on the command line is opened instead, as in the stock editor, with two limits:

- It has to be content-only. A code project's own editor receipt replaces the app's plugin list.
- The engine has to have the editor executable handoff gate (`UE_ALLOW_EDITOR_EXECUTABLE_HANDOFF`).
  Without it, PreInit hands the project to `UnrealEditor.exe` and the app exits. This engine
  version does not have it, so here an app opens only its own project.

## Where the target lives

Keep the app's `Target.cs` in a `Source` folder beside `<App>.uproject`. UBT then builds the target
against that project and writes its receipt to the project's `Binaries` folder, where startup looks
for it.

## Command line

- `-MountContent=<Root>=<ContentDir>;...` registers content roots from other projects without loading
  their modules. Content dirs must be absolute. Assets of engine classes load; assets of
  game-specific classes do not. A root that already has a removable mount keeps only the new
  one. The project's own `/Game/` is fixed, so a `/Game/` remount sits on top of it: its
  package names, and so new imports, resolve to the mounted tree, files left in the app's own
  `Content` still map to `/Game/`, and the mounted tree is not watched for outside changes. A
  plugin that keeps content beside a mounted root reacts to `FPackageName::OnContentPathMounted`.
- `-OpenAsset=<path>` opens one asset after boot: a `.uasset` path, a package name or an object path.
  A relative file path is taken from the directory the app was launched from.
