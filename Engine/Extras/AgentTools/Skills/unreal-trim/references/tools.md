# Tools and commands

## 1. In the stock 5.9 engine (works on any project)

| Need | Command or setting | Output |
|---|---|---|
| Module graph of a target | `RunUBT.bat <Target> <Platform> <Config> -Project=<p>.uproject -Mode=JsonExport -OutputFile=<json>` | binaries, modules, public/private dependencies |
| Plugins the build enabled | the receipt `Binaries/<Platform>/<Target>.target` (`Plugins`, `BuildPlugins`) | |
| Container listing | `UnrealPak.exe IoStore -List=<Paks>\*.utoc -csv=<csv>` | one row per chunk: package, chunk type, size, compressed size, class (when known) |
| Container imports | `UnrealPak.exe IoStore -Describe=<Paks>\global.utoc -DumpToFile=<txt> [-PackageFilter=<wildcard>]` | packages, exports, imports |
| Container diff | `UnrealPak.exe IoStore -Diff -Source=<old.utoc> -Target=<new.utoc> -DumpToFile=<txt>` | |
| Pak listing | `UnrealPak.exe <file.pak> -List` (unencrypted) or the staging response files `PakList_*.txt` | |
| Asset sizes from the registry | `WriteBackMetadataToAssetRegistry` in packaging settings, then `-run=AssetSizeQuery -AssetRegistry=<file> -Show=0 -CSV=<csv> -CSVType=Assets` | class and asset sizes |
| Asset registry tools | `-run=DumpAssetRegistry`, `-run=DiffAssetRegistries`, `-run=DiffCook` | |
| Shader types and keys | `-run=DumpMaterialShaderTypes`; stable keys `Saved/Cooked/<Platform>/<Project>/Metadata/PipelineCaches/ShaderStableInfo-*.shk`; `-run=ShaderCodeLibraryTools` | |
| Cook dry run | `-run=cook -targetplatform=<P> -CookList -showrejected -cookshowinstigators` | `LogCookList` lines: package, rejected or not, instigator chain |
| Cook scope switches | `-map=`, `-PACKAGE=<a>+<b>`, `-COOKDIR=`, `-NEVERCOOKDIR=`, `-COOKCULTURES=`, `-SkipSoftReferences`, `-SkipHardReferences`, `-NoGameAlwaysCook`, `-NoDefaultMaps` | |
| What loads at run time | `UE_ENABLE_ASSET_READ_LOGGER=1` (target define), run with `-LogAssetReads[=<csv>]`, console `AssetReadLogger.SweepAndFlush` | CSV per unique package |
| Linker map (Windows) | `bCreateMapFile = true` in Target.cs | `<exe>.map` |
| wasm symbol map | the web platform's Test and Shipping links | `<Target>.js.symbols` (`index:name`) |
| Texture streaming state | console `ListStreamingTextures`, `ListTextures` | wanted vs resident sizes |
| Unity file sizes (compile time only, not binary size: do not confuse) | UBT `-Mode=ProfileUnitySizes` | |

## 2. Shipped with the 5.9 trim skill (`scripts/`)

Each script prints `--help`; Python 3 standard library only (`brotli` is used when it imports, else the stage's `.br`
siblings are read). If a script is missing in your engine, the measure sub-skill describes the file formats so you can do
the same with a short script.

| Script | Does |
|---|---|
| `trim_report.py stage <stage> [--compare <report or stage>] [--epic]` | size of a stage on every yardstick (wire `.br`, web before play and late, install, Epic store emulation); containers by chunk type, class (export maps), folder and package; shader libraries; pak entries by group (pak index, or `--paklists`); JSON + Markdown + per-package table |
| `trim_report.py ledger add <report.json> --ledger <file> --step <n> --note <lever>` / `ledger render` | the ledger row and table |
| `trim_code.py relink --rsp <link.rsp> --out <dir>` | re-run a wasm link from UBT's response file with a linker map and symbol map (Development links write neither) |
| `trim_code.py wasm <wasm> --map <map> [--symbols ...] [--brotli]` / `exe <map>` / `compare` | code and data by module and owner (plugin, engine folder, third party, toolchain); per-module Brotli; function count against the browser limit; generated-code kinds (UHT thunks and registration, static init/destructor stubs, delegates, containers) |
| `trim_plugins.py check` / `graph` / `why <Module>` / `diff` | denied but linked, enabled but unbuilt; per plugin its modules, bytes, who links it (the edges to cut) and what leaves with it |
| `trim_usedset.py merge` / `phases` / `neverread` | the used set from read logs; boot and late sets at the interactive time + margin; cooked but never read, minus keep rules |
| `trim_closure.py closure --roots <maps> --ini <Config dirs>` / `why` | hard-reference closure of a root set from the stage's container headers (plus the package-deps export when present); the root maps' World Partition cells and external actors and the packages config files name count as needed; who keeps a package |
| `trim_cooklist.py parse` / `why` / `diff` | the cook dry run: instigator kinds, top referencers, predicted bytes, chains, list diffs |
| `validate/trim_logscan.py <log> --baseline <log>` | the log scan of the validate sub-skill (new failure lines, changed identity lines) |
| `trim_skillcheck.py` | static check of this skill tree (frontmatter, links, named scripts) |

Planned, not shipped yet (do the step by hand with the formats in the measure sub-skill): text and data-segment census of a
wasm, cooked-import queries by module, the reflection-strip list generators, the content class tools for textures,
audio, meshes, redirects and pak variants, the container relayout, the look, listening and performance
gate scripts.

## 3. 5.9 engine features the skill uses when present

| Feature | How to tell it is there |
|---|---|
| IoStore `-PackageDepsCsv` (with `-csv=`; columns PackageId, DepPackageId, DepType) | `packages.deps.csv` next to the IoStore CSV; "Wrote package dependency export" in the log |
| Cooker `-PackageListFile=<file>` (roots, as `-PACKAGE=`), `-NeverCookListFile=<file>` (folders, as `-NEVERCOOKDIR=`) | "PackageListFile: N entries from ..." in the cook log |
| Asset Manager `PackageChunkListFiles` (`ChunkId`, `File` per entry) | `AssetManagerSettings` in Project Settings; "PackageChunkListFiles: N packages to chunk C" in the cook log |
| "Disabled plugins win": `bDisabledPluginsOverrideDependencies` (UBT `-DisabledPluginsOverrideDependencies`); UBT's warning "Module 'X' of plugin 'Y' is built, but the target ignores that plugin as a dependency" | `TargetRules` property |
| Trim profiles: `ApplyTrimProfile("WebMinimal" \| "DesktopMinimal")` | `Engine/Config/TrimProfiles/*.json` |
| Size-report outputs: `bWriteSizeReport` (UBT `-WriteSizeReport`): Windows linker map; Wasm `<Target>.wasm-ld.map` and `.js.symbols` | `TargetRules` property |
| Wasm size options: `-Oz`/`-Os` for `OptimizeForSizeModules` with `.bHonorSizeOptimization` (`-WasmSizeOpt`), `WasmPlatform.LinkOptimization` (`-WasmLinkOpt=`), `.LTO` (`-WASMLTO=`), `.bDuplicateFunctionElimination` (`-WASMDFE`); an installed engine refuses `.bHonorSizeOptimization` and `.LTO` in a Target.cs: use their UBT options there, which reach only the project's own modules (snippets.md, section 1) | `WasmTargetRules` fields |
| UHT class deny and thunk strip lists | `TargetRules` properties for the list files |
| Global shader request record and reach mask | `-RecordGlobalShaderRequests`, `r.Shaders.ProjectReachableGlobalPermutations` |
| Engine feature switches (`UE_TRIM_*`) | the switch table in the code sub-skill's section 7 |
| Lossless packaging switches (shader group cache and format, packed DF mips, Nanite fallback zeros, compressed global container) | the switches named in the delivery and shaders sub-skills |
| `-TrimSummary` end-of-run line | `LogTrim` in the run log |
| AI-callable `size.*` functions | `ListSkills`/the toolset list |
