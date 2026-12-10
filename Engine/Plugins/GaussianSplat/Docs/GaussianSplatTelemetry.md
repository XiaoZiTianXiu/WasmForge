# Gaussian Splat editor telemetry

Target delivery: `//Fortnite/Release-44.00`.
Implementation workspace: `//Fortnite/Main`.

## Implementation plan

1. Centralize event names, option snapshots, outcome encoding, and provider access in
   `GaussianSplatAnalytics`. Use `FEngineAnalytics` so the existing editor analytics
   availability/consent policy applies.
2. Own one scoped result at the existing binary import and reimport entry points. Retain
   inherited file loading for initial imports and share binary processing through a private
   helper so reimport does not also emit an Import event.
3. Track a boolean success result and encode it as `Outcome`. Record resulting asset
   statistics only on success. Preserve existing parser errors and import options.
4. Override `PostPlaceAsset` and record once per committed placement callback, reading the
   source asset from `InPlacementInfo.AssetToPlace`. Exclude previews; the placement subsystem
   only invokes this callback when placement returns elements.
   Do not count ordinary actor loading or spawning.
5. Test payloads through an in-memory sink, compile the editor modules, and run the Gaussian
   automation suite. Automated test events are suppressed from the live provider.
6. Integrate the source change into Release 44.00 and repeat build and UEFN acceptance checks.

## Event schema

`Editor.Usage.GaussianSplat.Import` and `Editor.Usage.GaussianSplat.Reimport` share this schema:

| Attribute | Meaning | Presence |
| --- | --- | --- |
| `Outcome` | `Success` or `Failed` | Always |
| `Format` | `PLY`, `SPZ`, or `Unknown` for an unsupported/unavailable extension | Always |
| `ImportDurationMs` | Binary-processing elapsed wall time in milliseconds | Always |
| `CoordinateSpace` | Selected option: `Automatic`, `None`, `RH_RUB`, or `RH_RDF`; `Unknown` for an invalid enum | Always |
| `ImportScale` | Numeric scale used by the importer | Always |
| `SHDegreeLimit` | `Unlimited` or the configured integer limit (normally `0`–`3`) | Always |
| `NumSplats` | Imported source splat count, before runtime LOD expansion | Success only |
| `SHDegree` | Asset SH degree after applying the limit | Success only |

`Automatic` remains an option value; it is not replaced by the resolved file coordinate
space. This allows analysis of how frequently creators override the default. Options are
captured even when decoding fails. Reimport records the options it actually uses; telemetry
does not add persistence of import options to assets.

Timing starts in the shared binary-processing helper and ends when it returns. It includes
asset creation/source metadata updates, decoding, applying options, bounds, validation,
Morton sorting, and assigning data. It excludes the options dialog, the initial source-file
load, the caller's subsequent post-edit processing, and saving packages. It is zero if a
reimport cannot load its source and binary processing never starts. Source metadata updates can themselves
perform file I/O, so this is not a CPU-only timing measurement.

Failures report `Outcome = Failed` without a detailed reason attribute or analytics-specific
failure enum. Diagnostic messages remain in the existing importer error-reporting paths.

`Editor.Usage.GaussianSplat.PlaceActor` contains exactly `NumSplats` and `SHDegree`, taken
from `InPlacementInfo.AssetToPlace`. One event is emitted per committed placement callback,
even if it returns multiple actors. Placement events count callbacks, not unique assets,
projects, or actors remaining in a saved island. Undo does not retract an
event, and duplication/paste or custom spawning that bypasses this factory is not covered.

## Boundaries and privacy

- No `Automated` attribute.
- No source filenames, paths, asset/package names, project names, or island names are added
  by these events. The standard provider still supplies its normal session context.
- Canceled options dialogs never enter the factory's processing boundary and produce no event.
- Initial imports that fail before `FactoryCreateBinary` (including missing/unreadable files)
  do not emit a Gaussian event. File loading remains in the inherited factory; shared
  AssetTools telemetry applies when the call goes through that path. Reimport reports
  `Failed` for missing/unreadable sources. Invalid objects rejected by `CanReimport` are not attempts.
- No launch/publish snapshots, per-frame telemetry, or additional runtime tracking.
- Outside automation tests, events are sent only when `FEngineAnalytics::IsAvailable()`.
  Engine analytics initialization already checks `GEngine->AreEditorAnalyticsEnabled()`.
- During automation tests, a test-only delegate can capture payloads; they are never sent to
  the live provider, even when that delegate is unbound.

## Verification

Telemetry regression tests live in the editor module's `Private/Tests` directory so they
can exercise the factory without exposing a new public import/analytics API. Existing
import and size-validation tests remain in `GaussianSplatTests`.

Deferred follow-up: only after telemetry CL 60511940 is complete, move tests into one
opt-in editor test module with grouped files and a minimal capture interface. This
isolation work is excluded from the current CL and is not scheduled to run automatically.

Build from the workspace root with the installed UnrealBuildTool:

```powershell
& Engine/Binaries/ThirdParty/DotNet/10.0/win-x64/dotnet.exe `
  Engine/Binaries/DotNET/UnrealBuildTool/UnrealBuildTool.dll `
  UnrealEditor Win64 Development -Project=D:\Workspaces\Fortnite_Main\EngineTest\EngineTest.uproject `
  -Module=GaussianSplatEditor -Module=GaussianSplatTests -NoHotReloadFromIDE `
  -NoUBTMakefiles -NoUBA -NoUBALocal -NoXGE -NoVFS
```

Run the suite:

```powershell
& Engine/Binaries/Win64/UnrealEditor-Cmd.exe D:\Workspaces\Fortnite_Main\EngineTest\EngineTest.uproject `
  -unattended -nop4 -nosplash -nosound -nullrhi `
  -ExecCmds="Automation RunTests GaussianSplat" -TestExit="Automation Test Queue Empty" `
  -ReportExportPath=D:\Workspaces\Fortnite_Main\EngineTest\Saved\Automation\GaussianSplatTelemetry `
  -abslog=D:\Workspaces\Fortnite_Main\EngineTest\Saved\Logs\GaussianSplatTelemetry.log
```

The direct build invocation avoids a pre-existing build-wrapper dependency-check failure.
The local view-extension DLL also needed rebuilding because it referred to removed furnace
capture shaders; no view-extension source changes are part of telemetry.

Verified on 2026-11-11 in the Main workspace after simplifying import outcomes:

- UnrealEditor Win64 Development build succeeded for GaussianSplatEditor and GaussianSplatTests.
- The full GaussianSplat automation selection completed: 23 successes, 2 successes with
  warnings, 0 failures, and 0 tests left unrun. All six new analytics tests passed without warnings.
- The two warnings are missing screenshot baselines in the existing functional rendering
  tests. This NullRHI run does not establish rendering correctness.
- The analytics tests cover selected/default import options, PLY and SPZ imports, failure
  outcomes, payload fields, reimport event uniqueness/source metadata, and preview
  placement suppression and one event for a callback containing multiple actors. The
  file-load boundary test verifies that an inherited initial file-load failure emits no
  Gaussian event. No test payloads are sent to the live analytics provider.
- Local report: `EngineTest/Saved/Automation/GaussianSplatTelemetry/index.json`.
- Local log: `EngineTest/Saved/Logs/GaussianSplatTelemetry.log`.

The Release-branch UEFN build, interactive cancellation/placement flow, analytics-disabled
launch, and backend ingestion checks below remain release acceptance work.

## Release 44 acceptance

The submitted Gaussian editor source trees in Main and Release 44.00 matched when checked
on 2026-11-11. The existing PLY test fixtures are also present in Release 44.00. This is
integration evidence, not a Release-branch build or deployed-backend verification.

After integration, build the UEFN target and verify with a development analytics capture:

1. Import PLY and SPZ with defaults and changed options; confirm one event and the expected values.
2. Reimport successfully and with missing/corrupt source files; confirm only Reimport events.
3. Cancel an options dialog; confirm no event.
4. Drag an asset through the preview and place it; confirm one event per committed placement callback.
5. Launch with editor analytics disabled; confirm no Gaussian events are sent.
6. Confirm event ingestion and querying in the UEFN analytics environment using the existing
   provider session context to filter UEFN. These engine-plugin events also apply to UE editor usage.
