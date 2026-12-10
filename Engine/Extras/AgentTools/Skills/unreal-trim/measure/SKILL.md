---
name: unreal-trim-measure
description: Measure an Unreal 5.9 build on the yardstick the player downloads and attribute every byte to files, IoStore containers (chunk type, class, folder, package), pak entries, shader code, code by module and plugin (exe or wasm), and what loads before play. Use for the baseline and after every trim step. Triggers on phrases such as "where do the bytes go", "size report", "what is in the download", "measure the build", "baseline size".
---

# Measure

Measure the build the player gets, on the yardstick they pay for, the same way every time. Write every number with what it
was measured on (machine, engine and project commits, configuration, platform, compression settings).

## 1. Pick the yardstick

| Yardstick | What to count | How |
|---|---|---|
| Web, before play | bytes the page fetches before the player can act (the interactive marker), **per renderer tier**: a mobile-tier player never fetches the desktop tier's `*SM5*` shader files, and a desktop-tier player fetches them before play | the stage's `.br` files that the loader fetches before play (`trim_report.py` prints a row per tier), or a cold run's byte log at a throttled network (50 Mbit/s, 40 ms) with the tier asked in the page link (`?tier=mobile`, `?tier=desktop`) |
| Web, session | every byte fetched from page load to the end of a session | the same run's byte log to the end |
| Epic Games Store | the first-install download | emulate BuildPatchServices: files sorted by name (case-insensitive) form one stream cut into 1 MiB chunks across file boundaries (last chunk zero-padded); each chunk zlib level 9, kept compressed only if that saves at least 65,536 bytes and 10 %; 98-byte header per chunk; no deduplication on a first upload. Oodle-compressed containers therefore download as stored, and the exe at its zlib size |
| Steam | the depot download | a 1 MiB-chunk LZMA proxy (estimate; confirm with a real depot upload) |
| Install | bytes on disk of the staged folder | sum of the staged files (no debug files, no manifests) |
| A single archive | the archive | only if the game really ships as one zip or installer |

Do not use `xz` or `zip` of the folder as the download unless the game ships that way: on one project xz read 21.9 MB below
the store's real download, and the ranking of levers changed (the exe downloads at its zlib size: 48.2 MB, not xz's 32.3 MB).

## 2. The baseline build

Build what the player gets: Shipping, debug files outside the staged folder, the distribution compression level, the
project's own cook settings. Stage content with the same configuration as the binary (Shipping pak rules apply only to a
Shipping stage).

```bat
:: desktop (Win64); for the web use -platform=Wasm (the 5.9 web target)
Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<Project>.uproject -target=<GameTarget> -platform=Win64 ^
  -clientconfig=Shipping -build -cook -stage -pak -iostore -compressed -package -archive ^
  -archivedirectory=<OutDir> -nodebuginfo -distribution -unattended -nopause -nosplash
```

- Keep the PDB, the linker map (`.map`) and the wasm symbol map (`.js.symbols`) next to the archive, not inside the uploaded
  folder: you need them for attribution and crash symbols.
- Right after staging, copy the pak response files UAT wrote (`PakList_*.txt` under the AutomationTool `Saved` folder of the
  engine you ran) into `<OutDir>\_paklists`: the next staging overwrites them, and they are the only list of a pak's sources
  when the pak index is encrypted.
- For a web stage, check that every file the page fetches has a `.br` sibling newer than the file (a copied or restaged folder
  without fresh siblings is served raw: 68.9 MB instead of 27.5 MB on one project).
- Check every `.br` sibling's Brotli window, not only its age: `trim_report.py` prints the window it reads from each
  stream header. Anything below a 24-bit window costs bytes (on one empty-project stage the 22-bit siblings were 6.1 MB
  larger than quality 11 / 24-bit; `--rebrotli` measures it). Fix the staging step's setting, then restage.
- Know what the game boots: the project's `GameDefaultMap` (its `Config/DefaultEngine.ini`, else the engine's
  `BaseEngine.ini` default, a template map), and the maps in the packaging settings. A project that sets none ships the
  engine's template map and everything it references.
- When you may not build yet, rank from the stage you have (a Development stage), but say so in every number: the
  Shipping binary and Shipping pak rules change the totals (one empty project: Development wasm 135.5 MB, Shipping 69.5 MB
  raw).
- **Row 0 must run.** Boot the baseline and play it once before measuring anything: a build that does not start is not a
  baseline. A Blueprint-only project that enables a plugin the engine does not enable by default (the stock templates
  enable `GameplayStateTree`) cannot run on the engine's prebuilt `UnrealGame` ("Plugin '...' failed to load because module
  '...' could not be found"): it needs its own game target, which UnrealBuildTool makes as a temporary target named after
  the project. `BuildCookRun -build` builds it; when you build steps yourself, build `<Project>` and `<Project>Editor`, not
  `UnrealGame`/`UnrealEditor`.
- Record row 0 (section 12) before changing anything. Build twice once to learn the noise (a deterministic package differs by
  10-50 kB in compressed size between two builds of one commit).

## 3. By file

List every staged file with its stored bytes and its yardstick bytes (wire `.br`, store emulation, install). Leave out and
list separately: debug files (`.pdb`, `.map`, `.sym`, `.js.symbols`, separate DWARF), stage manifests (`Manifest_*.txt`),
anything under `Saved` (logs and dumps of runs made from the stage).

The usual shape: IoStore containers (`*.ucas`, `*.utoc`, `global.*`) 60-85 %, the binary (exe or wasm) 10-30 %, the pak
(`*.pak`: config, localization, ICU, fonts, Slate images, non-asset files) 2-10 %, DLLs and loose files the rest. On the web,
check the page's cache list (`wasm-cache.json` or the loader's equivalent): files in it are fetched before play.

## 4. Containers (IoStore)

```bat
Engine\Binaries\Win64\UnrealPak.exe IoStore -List=<Stage>\<Project>\Content\Paks\*.utoc -csv=<OutDir>\utoc.csv
Engine\Binaries\Win64\UnrealPak.exe IoStore -Describe=<Stage>\<Project>\Content\Paks\global.utoc -DumpToFile=<OutDir>\describe.txt
```

- `utoc.csv` columns: `OrderInContainer, ChunkId, PackageId, PackageName, Filename, ContainerName, Offset, OffsetOnDisk, Size,
  CompressedSize, Hash, ChunkType, ClassType, PakChunk, Platform, InstallType, DeliveryType, PartitionIndex, OffsetInPartition`.
  Sum `CompressedSize` (stored bytes) by `ChunkType` (export data, bulk data, optional bulk data, memory-mapped bulk data =
  package data; shader code library and shader code; container header; script objects), then package data by class, by mount
  point and folder (`PackageName`), and by package. Container bytes outside every chunk are padding (alignment): report them.
- `ClassType` is filled only when the cook's chunk info is available. Otherwise class each package by its main export (the
  top-level export named like the package, else the first non-CDO export) from the export map in the package's first export
  block, with script class names from `global.utoc`'s script objects. Never class by name prefix: a name heuristic was off by a
  factor of 2-5 on several classes in one project.
- `-Describe` lists each package's imports: the hard dependency graph of the cooked game (who imports `/Script/<Module>`, which
  package keeps which). In 5.9 the staging step can also write `packages.deps.csv` (hard, optional-segment and soft edges per
  package id): pass it through UAT with `-AdditionalPakOptions="-csv=<existing dir> -PackageDepsCsv"` on BuildCookRun;
  `scripts/trim_closure.py --deps <dir>/packages.deps.csv` reads it. A small project's file often holds only hard edges:
  soft and optional-segment edges appear only where packages have them (soft object references kept by the cook, optional
  editor-only segments).
- Optional containers (`*optional*`) hold optional bulk (texture top mips above `OptionalMaxLODSize`): report them apart; the
  player may or may not download them.
- Script: `scripts/trim_report.py stage <Stage> --json <file> --md <file>` does sections 3-6 (add `--rebrotli` to see what
  quality 11 / 24-bit window would give, `--raw-brotli` for containers stored uncompressed, `--epic` for the store). Without
  the script, the two commands above and a 30-line Python sum over `utoc.csv` are enough to start.

## 5. Pak files

`UnrealPak.exe <file.pak> -List` prints the entries of an unencrypted pak. If the index is encrypted, use the copied response
files (section 2). Group by folder: config (`Config/`, binary config files per platform), localization (`*.locres`), ICU data
(`Content/Internationalization`), fonts (`*.ufont`, Slate `*.ttf`), Slate images, non-asset data files, the asset registry,
plugin descriptors (`*.uplugin`) and plugin config. On one project 160 of a 190 MB pak was CJK and emoji font faces, one
locres, three platform binary configs and 928 plugin descriptors.

## 6. Package classes and folders

Report package data (stored) by class: textures, sounds, static meshes, skeletal meshes (with skeletons and physics assets),
animation (with anim blueprints), materials, Niagara, UI (widgets, fonts), blueprints, data assets, levels (worlds, external
actors, map build data), other. Then the top 50 packages and the top folders. Alternative inside the editor:
`ProjectPackagingSettings.WriteBackMetadataToAssetRegistry` at staging, then
`UnrealEditor-Cmd.exe <Project>.uproject -run=AssetSizeQuery -AssetRegistry=<DevelopmentAssetRegistry.bin> -Show=0 -CSV=<out.csv> -CSVType=Assets`.

## 7. Shader code

- Inside one IoStore container the shader groups of all libraries are written after all library headers, so the stage
  alone cannot split shader code by library (`trim_report.py` says so); use the cook's per-library files in
  `Saved/Cooked/<Platform>/<Project>/Content/` or stage once per library.
- Bytes per shader library (one per shader format): the `ShaderCode` chunks in `utoc.csv`, or the loose libraries in a
  non-IoStore stage. Ship one format per platform; a second format in the stage is often the single largest free cut.
- Per material, vertex factory and shader type: the cook's stable keys
  (`Saved/Cooked/<Platform>/<Project>/Metadata/PipelineCaches/ShaderStableInfo-*.shk`) and
  `UnrealEditor-Cmd.exe <Project>.uproject -run=DumpMaterialShaderTypes`. Split global shaders (the engine's renderer) from
  material shaders: on one desktop game 85 % of shader bytes were global, which only project switches and the 5.9 reach
  feature move ([shaders](../shaders/SKILL.md)).
- Text formats (WGSL) compress about 20:1 with Brotli when stored uncompressed in the container
  (`bFilterShaderGroupCompression=True` in the platform's packaging settings); compare raw and wire bytes.

## 8. Code: the exe or the wasm, by module and plugin

**Win64 (exe):** set `bCreateMapFile = true` in the game's Target.cs (Shipping), build, and attribute each section contribution
in `<exe>.map` to the module whose `Intermediate/Build/Win64/.../<Module>/` folder holds the object; libraries to their
ThirdParty folder. Modules map to plugins through the nearest `.uplugin` above the module's `.Build.cs`. Alternative: the PDB
through DIA (section contributions; exact, slower). Report `.text`, `.rdata`, `.data`, `.pdata` per module and plugin.

**wasm:** the link writes `<Target>.js.symbols` (`<function index>:<name>`, imports first) for Test and Shipping. Charge each
function to the first module, in link order, whose objects define it (`llvm-nm --defined-only --demangle` over the link's
inputs from its response file; the linker keeps that copy of a linkonce symbol); take each function's body size from the wasm's
code section (section id 10; data is section 11). Per-module Brotli: compress each module's concatenated bodies and scale to
the whole code section's Brotli (they do not add up otherwise). Also report: function count against the browser's 1,000,000
limit, identical bodies (duplicate-function elimination folds them), generated kinds (UHT registration `Z_Construct_*`, exec
thunks, struct ops, static-destructor stubs `__cxx_global_array_dtor`, delegate instances), and the data section by kind
(vtables, reflection tables, strings, log records).

Traps: UBT shortens some intermediate folder names (map module names from `.Build.cs`); some `.build.cs` files are lowercase;
wasm-opt renames duplicate locals `name_<n>`; symbol maps are demangled; a `-NoLink` build writes no link response file (do not
link a stale one). Script: `scripts/trim_code.py wasm|exe ...` (`trim_code.py relink` re-runs a wasm link from its response file with a linker map when the build wrote none).

## 9. Module and plugin graph

```bat
Engine\Build\BatchFiles\RunUBT.bat <GameTarget> <Platform> Shipping -Project=<Project>.uproject -Mode=JsonExport -OutputFile=<OutDir>\target.json
```

`<GameTarget>` is the project's game target. A Blueprint-only project has no `.Target.cs`: use `UnrealGame` when the project
enables no plugin beyond the engine's defaults, else the temporary target named after the project (section 2), which exists
only once UnrealBuildTool has made it (a `BuildCookRun -build` or a build of `<Project>`); "Couldn't find target rules file
for target" means neither applies yet.

The export lists the binary's modules and each module's public and private dependencies; the build receipt (`<Target>.target`)
lists the plugins UBT enabled and built. Together with each `.uplugin` they give: who links a plugin, who enables it, and what
leaves with it (everything only it reaches). Script: `scripts/trim_plugins.py graph`; for an engine module no plugin owns (once engine plugins are off, most of
the binary), `scripts/trim_plugins.py why --export <json> <Module>` prints the shortest Build.cs chain that keeps it
(one empty web game: `MassEntityTestSuite <- MassEntity <- Engine <- Launch`, `BuildPatchServices <- PreLoadScreen <-
Launch`): those are engine edges, so the cut is an engine change or a module gate, not a plugin switch. Run the export
for every platform you ship, fresh, after every Build.cs, Target.cs or plugin-list change (about a minute).

## 10. What loads, and when (the used set)

1. Compile the asset read logger into a Development or Test build of the game: Target.cs
   `GlobalDefinitions.Add("UE_ENABLE_ASSET_READ_LOGGER=1");` (target-wide: it changes `UPackage`, so the whole game rebuilds;
   batch it with other target-wide changes; never in Shipping).
2. Run with `-LogAssetReads=<run>\asset_reads.csv` (default `Saved/Profiling/AssetReads_<timestamp>.csv`; console
   `AssetReadLogger.SweepAndFlush` writes on demand). Columns: `AssetPath, MountPoint, ContainerType, ChunkID, ContainerName,
   SizeBytes, LoadTimestamp, Thread`. `SizeBytes` leaves out bulk data: size packages from the stage, not from the log.
3. Runs must be **rendered** (a null-RHI run never builds the HUD) and must **exercise every feature**: every map, menu, HUD
   state, input, win and loss screens, every weapon or tool, water, vehicles, whatever the game has. Use several seeds.
4. Merge the runs: per package the number of runs that loaded it and its first-read time; split by phase at the game's
   markers (boot, interactive, later phases). The logger slows the game thread: loads shift later, so add a margin (5 s) when
   you cut "before interactive". Script: `scripts/trim_usedset.py`.
5. A read set inherits its build's gaps: content the build lacked (because a loader or plugin was missing) shows as "never
   read" although the game needs it. Take read sets on a full-content build before cutting a family.

## 11. What the cook takes, and why

```bat
UnrealEditor-Cmd.exe <Project>.uproject -run=cook -targetplatform=<Platform> -CookList -showrejected -cookshowinstigators -unattended -nopause -nosplash
```

The dry run explores the cook's requests without saving and prints `LogCookList: Display: [Rejected: ]<package>, Instigator:
<category>: <referencer>` per package. Join it with the stage's sizes to predict a cook's bytes by class, walk instigator
chains (`why does X cook?`), and diff two lists. Script: `scripts/trim_cooklist.py parse|why|diff` (`parse --packages` predicts bytes from an earlier stage).

## 12. The ledger row

One row per measured build: UTC time, machine, engine and project commits, configuration and platform, the cook and stage
commands, the yardstick totals, totals by file kind, container kind and class, the code section sizes, and a one-line note of
the change. Keep the rows in a file in the project (`Saved/Trim/ledger.jsonl` plus a rendered `ledger.md`). Script:
`scripts/trim_report.py ledger add`. Format: [ledger and write-up](../references/ledger.md).
