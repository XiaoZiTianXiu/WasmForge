# AnimGenOffline regression tests

These tests use UE Editor Automation and compile into the AnimGenOffline editor module with `WITH_DEV_AUTOMATION_TESTS`.
Their deterministic character inputs come from AnimGenOffline content. The hidden deterministic generator and
fake Python worker belong to this plugin and do not depend on any downstream generator plugin.

Automation test paths use `Animation.AnimGenOffline.Core` for this plugin and `Animation.AnimGenOffline.<Plugin>`
for each generator plugin. Existing categories remain below each plugin branch. Use `^Animation.AnimGenOffline.` to
select the whole family.

## Memory cleanup and tracking

After each AnimGenOffline or registered generator-plugin case, the test hook performs full garbage
collection and trims allocator caches. Test editors launched with `-unattended` also reset undo history.
Interactive editor undo history and loaded assets remain intact, including while its tests run. Cleanup defers while a transaction, garbage collection, or background
generation is active.

Runs launched with `-unattended` release unreferenced standalone assets before the first eligible test and when the plugin
namespace changes. A deferred asset purge is retried only at another test-start boundary. Individual cases retain
shared assets for reuse, and ordinary cleanup calls inside a test never consume pending asset purges.
Generator editors are owned by their generators, so the registry cannot retain closed sequences.
Cached inference workers remain alive for model-reuse coverage and stop when the test editor exits.

Each case logs its path, process memory, UObject slot counts, and cleanup duration. On Windows,
`PrivateGrowthMiB` measures private commit and physical memory records the working set. These are boundary
measurements, not within-test peaks, and exclude separate worker processes. UObject slot counts are
estimates from the global object array, not a reachable-object census.

The runner saves `memory.csv`, `memory.json`, and separate `asset-purges.json` beside `index.json`.
Test-start baselines are taken after asset purging. Compare whole-process elapsed time because ordinary
post-test cleanup is outside Unreal's per-case duration. Optional `-AnimGenOfflineTestMemoryDetails` logs
object-class changes. Adding `-AnimGenOfflineTestMemoryReferences` reports surviving menu names and traces one new menu and
surviving temporary sequences. Reference tracing is excluded from performance runs.

`Animation.AnimGenOffline.Core.Tests.Memory.ClosedSequence` checks that live generators retain and reuse their editor,
duplicated generators start without one, and closed generators, editors, and transactional sequences are
collected while their registry remains alive. It separately checks that ordinary cleanup preserves
standalone objects, an explicit asset purge releases unreferenced ones, and strong references survive.
AddCharacter verifies sequence and actor destruction between its 11 pairwise character/option setups.

The runner starts `/Engine/Maps/Entry` to avoid loading the project's default map. Use `--map=<AssetPath>`
for map-specific tests, or `--map ""` to use the project default. Rendering tests require `--rhi` and a native
window. Cold-loading tests should run in a fresh editor process with an explicit filter.

## Transaction listener shutdown

`Animation.AnimGenOffline.Core.Module.TransactionListenerPreExit` registers an isolated module listener on the editor undo buffer,
checks that engine pre-exit removes it, and verifies repeated cleanup and cleanup without pre-exit.
Run this case with `Automation SoftQuit` so the editor completes UObject teardown and module shutdown:

```powershell
$WorkspaceRoot = 'D:/Path/To/Workspace'
$Editor = "$WorkspaceRoot/Engine/Binaries/Win64/UnrealEditor.exe"
$Project = "$WorkspaceRoot/Sandbox/Anim/AnimSandbox/AnimSandbox.uproject"
& $Editor $Project /Engine/Maps/Entry -EnablePlugins=AnimGenOffline -unattended -nullrhi -nosound -nosplash `
    '-ExecCmds=Automation RunTests ^Animation.AnimGenOffline.Core.Module.TransactionListenerPreExit$; SoftQuit'
```

Verify the test result, process exit code 0, and the final `Object subsystem successfully closed` and `Log file closed`
messages. The ordinary runner uses forced `Automation Quit`, which does not exercise module shutdown.
This is a local focused check with no PR-gating or scheduled CI job configured. The two-case run with
`Animation.AnimGenOffline.Core.Sequencer.AddCharacterUndo` took 94 seconds including startup and shutdown. The new listener
case took 0.073 seconds and AddCharacterUndo took 4.047 seconds. Both passed with process exit code 0.

## Build and run

Build the host editor with `-EnablePlugins=AnimGenOffline`. For AnimSandbox, build `AnimSandboxEditor Win64 Development`.
Close editor and debugger sessions holding plugin DLLs before linking. Enabling plugins at launch does not build their modules.
Run from the host project directory:

```powershell
$WorkspaceRoot = 'D:/Path/To/Workspace'
$PluginRoot = "$WorkspaceRoot/Engine/Plugins/Experimental/Animation"
$Runner = "$PluginRoot/AnimGenOffline/Scripts/RunAutomationTests.bat"
Set-Location "$WorkspaceRoot/Sandbox/Anim/AnimSandbox"
& $Runner --editor-arg=-EnablePlugins=AnimGenOffline
& $Runner '^Animation.AnimGenOffline.Core.Sequencer.AddCharacter$' --editor-arg=-EnablePlugins=AnimGenOffline
& $Runner '^Animation.AnimGenOffline.Core.Data' --editor-arg=-EnablePlugins=AnimGenOffline
& $Runner '^Animation.AnimGenOffline.Core.Generation' --editor-arg=-EnablePlugins=AnimGenOffline
& $Runner '^Animation.AnimGenOffline.Core.Worker.Protocol' --editor-arg=-EnablePlugins=AnimGenOffline
```

Adjust `$WorkspaceRoot` and the host project directory for your checkout. `--project` can name a different `.uproject`.
Without `--project`, the current directory must contain exactly one `.uproject`. Examples below reuse `$Runner`.

The default filter is `^Animation.AnimGenOffline.Core.`. Filters use substring matching, `^` to anchor the start, `$` to anchor the end,
and `+` to combine alternatives. Quote filters containing these characters. Repeat `--editor-arg=<argument>` for extra
editor options. Runs use `-nullrhi` by default. Pass `--rhi` for a real rendering backend and `--timeout <seconds>` to
override the default 3600-second timeout. Run `& $Runner --help` for all options.

The fake worker uses the existing project Python environment with NumPy and LearningCore shared memory support. It never
loads model weights, uses a GPU, or downloads dependencies. Missing worker dependencies fail rather than skip.

The runner prints case results and writes the full log and JSON report into a unique timestamped directory
under the host project's `Saved/Automation/AnimGenOfflineTests`. It preserves earlier reports.
Use the full log for individual assertion details. This runner does not collect line coverage.

The runner allocates each report directory as `<YYYYMMDD-HHMMSS>-<unique suffix>` so same-second runs do not collide.
Exit code 0 means all matched tests passed and the editor exited successfully. Exit code 1 indicates failed or incomplete
tests, no matching tests, or a nonzero editor exit despite passing results. Exit code 2 indicates startup failure,
a timeout, or no readable report. A timeout remains a failure even if a passing report was written.

For the Python runner and fake-worker tests, see [Scripts/Tests/HOW_TO_RUN_TESTS.md](../../../../Scripts/Tests/HOW_TO_RUN_TESTS.md).
They exercise report allocation and parsing, subprocess failure handling, and worker cancellation and shutdown without launching Unreal Editor.
Generator integration coverage belongs in the owning plugin.


## Profiling work after Add Character

Start an Unreal Insights capture **before opening Add Character** so queued work and cancellation can be correlated.
In the editor console, run the following with a fresh output filename for each reproduction:

```text
Trace.File D:/Path/To/Workspace/Sandbox/Anim/AnimSandbox/Saved/Profiling/AddCharacter-Kellan.utrace cpu,frame,bookmark,loadtime,contextswitch
```

Add Kellan, leave the editor running through the lag, then run `Trace.Stop`. Repeat with a separate filename for Manny.
If a trace is already recording, finish that capture before starting this one. Open each `.utrace` in Unreal Insights.
The context-switch channel requires Windows tracing privileges. CPU scopes remain available without it, but report elapsed
thread-scope time, including preemption and waits, rather than measured scheduled CPU time. No GPU or inference-worker CPU
usage is attributed by these plugin scopes.

In Timing Insights, show Bookmarks and search for `AnimGenOffline AddCharacter clicked`. Select the time after that marker
and filter timing events by `AnimGenOffline_`. Relevant events include:

| Event | Meaning |
| --- | --- |
| `AddCharacter clicked`, `accepted`, `rejected` | Button submission and the creation handler's result, correlated by `Dialog` |
| `Dialog cancellation requested`, `cleanup deferred`, `cleanup finished` | Cancellation and dialog-owned cleanup, correlated by `Dialog` |
| `Validation queued`, `started`, `cancel requested`, `returned` | Worker lifecycle, correlated by `Task` and `Name` |
| `Thumbnail queued`, `started`, `cancel requested`, `returned` | Thumbnail disk/decode worker lifecycle, correlated by `Request` |
| `AnimGenOffline_RigHierarchyWorker`, `AnimGenOffline_RetargetCompatibilityWorker` | Validation worker function scopes |
| `AnimGenOffline_FavoriteThumbnailWorker` | Thumbnail worker function scope |
| `AnimGenOffline_CharacterInitializationTick`, `AnimGenOffline_CharacterValidationTick` | Dialog game-thread work |
| `DeferredCharacterCreation queued`, `released` | Deferred creation lifetime, including waits between ticks |
| `DeferredRigSetup queued`, `released` | Deferred Control Rig setup lifetime, including waits between ticks |
| `AnimGenOffline_DeferredCharacterCreationTick`, `AnimGenOffline_DeferredRigSetupTick` | Work done by each deferred job on the game thread |
| `AnimGenOffline_CreateCharacter`, `AnimGenOffline_PrepareCharacterSource` | Character spawning and source preparation |
| `AnimGenOffline_ResolveCharacterRig`, `AnimGenOffline_SetupCharacterControlRig` | Automatic rig selection and synchronous final rig setup |
| `AnimGenOffline_BuildCharacterRetargeters` | Automatic retargeter construction |

For each worker, measure `queued` to `started` as queue latency and `cancel requested` to `returned` as cancellation drain
latency. The `returned` marker is emitted after the work callback returns, before the future is published and its captures
are destroyed. The CPU scope covers the worker function, not thread-pool scheduling or subsequent capture destruction.
A completed worker receives no new cancellation marker when its owner is later destroyed. IDs are process-local addresses
and can be reused after release; match events within each queued lifetime.

A cancellation marker may precede `started` when the worker was still queued. A `returned Canceled=1` marker means the flag
was set when the callback returned, not proof that the callback observed it. The existing cancellation tests verify flag
observation separately. `cleanup finished` means the dialog released its work, not that every worker has returned.

Use CPU context-switch tracks, when captured, to distinguish scheduled execution from waiting within worker scopes.
Deferred rig discovery and final setup intentionally continue after Add; their separate scopes keep that cost distinct
from canceled dialog work. Capture both characters in the same editor session when investigating lag persisting from Kellan
into Manny. Timing events are emitted only while their trace channels are enabled.

Add Character retains the current rig resolver and its prepared character when accepting a matching selection. Its pending
loads and validation continue in deferred rig setup. Work for obsolete selections is canceled. Validation after Add may
therefore belong to completing the selected rig, rather than abandoned dialog work. Character creation skips Sequencer's
automatic default Control Rig track, and the selected rig is installed separately while a pending notification is visible.

Focused loading regressions:

- `Animation.AnimGenOffline.Core.Performance.CharacterCreationSkipsDefaultRig` enables Sequencer's automatic rig setting and verifies that
  neither disabling Control Rig nor choosing FK loads or installs the mesh's default rig during character creation.
- `Animation.AnimGenOffline.Core.CharacterFavorites.RigHandoff` checks current and stale resolver handoff, rejected requests, and retention
  of the resolved asset across garbage collection after closing the dialog.
- `Animation.AnimGenOffline.Core.Sequencer.DeferredCharacterRig` advances transferred explicit rig preparation through track installation
  and verifies cancellation preserves the character without installing its rig.

These use the existing Editor Automation framework and run locally, with no PR-gating or nightly job configured. No native
UI E2E framework is configured for this path, and it has no network/HTTP surface to load-test.

## Coverage

- `Animation.AnimGenOffline.Core.Sequencer.AddCharacter` is one reported test that covers all four meshes in 11 pairwise feature configurations. Each combination uses a fresh sequence, requires no pose generator, and checks source favorite selection. Failures carry the combination name.
- Character favorite assets, partial loading, dialog state, source selection, and thumbnail undo/redo.
- Variation packing, truncated buffers, failed output and index boundaries.
- Exact and fractional frame grids, negative starts, one-frame sections, and clipped easing.
- Bone-major transport layout, forward/inverse kinematics, root trajectory and serialization roundtrips.
- Sparse foot contacts and frame-indexed world positions.
- Manny to UEFN, UE4 and Quinn retarget pairs, transformed world-space poses and reverse retargeting.
- Retarget chain patch options in `AnimGenOfflineRetargetPoseTest.cpp`: single bone chain alignment, chains and the pelvis that keep their reference pose with the bones below aligned again, elevation only alignment, one to one bone pairing with its bone count rules, and the chain end pin with its place in the op stack and its effect on a bent upper spine. Run them with the filter `^Animation.AnimGenOffline.Core.Retarget.SingleBonePose+^Animation.AnimGenOffline.Core.Retarget.ReferencePoseChain$+^Animation.AnimGenOffline.Core.Retarget.ChainPatchOptions$`.
- `Animation.AnimGenOffline.Core.Character.Assembled.SplineRemovalKeepsPlacement` moves and turns a character's spline, deletes the spline binding through the plugin or the way Sequencer's own delete removes it, and verifies the character keeps its world location and facing with and without a Transform track and with generated transform tracks, also after respawning.
- Cancellation after worker success, clearing, cancel-all, stale edits, supersession and queue coalescing.
- Batch replacement, duplicate entries and repeated cancellation accounting.
- Successful baking, failed baking, variations, undo/rebake, export and resampling.
- Persistent authored Control Rig channels, manual rig discovery and association, generated pose capture, and view/edit restoration.
- Shared-memory errors, malformed metadata, stale counts, crash/relaunch, cooperative cancellation and reuse.

## Optional workload suite

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Worker.Workload' --editor-arg=-EnablePlugins=AnimGenOffline --editor-arg=-AnimGenOfflineWorkloadTests
```

The PerfFilter cases exercise the maximum supported combined frame/variation output budget and 32 consecutive
requests through the same warm worker. They assert exact current-request buffer sizes and a 60-second drain
limit and report measured elapsed time. They do not substitute for a model GPU memory benchmark.

No repository CI job currently schedules these plugin tests. Run the deterministic suite during development.
Keep optional workload and downstream model smoke tests in an explicitly requested or scheduled run. Editor
startup can exceed one minute even when individual tests are short. No network service load harness is required
for the local worker protocol.

## Generator warnings

`Animation.AnimGenOffline.Core.Generation.Warnings.Cache` verifies advisory and blocking warnings, refreshed diagnostics on
repeated dirty edits, cheap cached UI queries, clearing warnings, and generator removal.
`Animation.AnimGenOffline.Core.Generation.Warnings.Queue` covers blocked requests, direct calls, and input changes after a
single request or batch has already been queued. No blocked case may start the worker or finalize output.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Generation.Warnings' --editor-arg=-EnablePlugins=AnimGenOffline
```

These four Editor Automation cases use the existing deterministic fixtures, not external model weights.
Generator plugins own their model frame count validation. The shared outliner checks use deterministic generator fixtures.
No network/HTTP surface exists for a service load test.

## Sequence reopening and split section snapshots

- `Animation.AnimGenOffline.Core.Sequencer.OpenDoesNotRegenerate` reopens a current sequence, ticks the generator edit mode, and
  broadcasts an empty channel change without marking the section outdated.
- `Animation.AnimGenOffline.Core.Data.SplitChannelCapture` checks all three base slices, unsorted and duplicate ticks, exact split
  boundaries, cache reuse, invalidation by a slice other than the first, forced refresh, and empty capture cleanup.
- `Animation.AnimGenOffline.Core.Sequencer.SplitChannelStamps` manually splits a base section, captures distinct defaults
  per slice, changes the live defaults, then verifies that hold keys in every slice preserve the captured values.
- `Animation.AnimGenOffline.Core.Performance.SplitChannelCapture` bounds 1000 cached captures across three slices and 300 ticks to
  five seconds and checks that the snapshot value storage is retained. It uses PerfFilter and no model inference.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Data.SplitChannelCapture$+^Animation.AnimGenOffline.Core.Sequencer.SplitChannelStamps$+^Animation.AnimGenOffline.Core.Sequencer.OpenDoesNotRegenerate$+^Animation.AnimGenOffline.Core.Performance.SplitChannelCapture$' --editor-arg=-EnablePlugins=AnimGenOffline
```

These are local developer tests, not PR gating or nightly jobs. Integration requires shipped character assets and
editor startup can exceed one minute. No network/HTTP surface exists for a load test. A native UI E2E test was wanted,
but no native UI E2E framework is configured for these plugin workflows. The tests drive Sequencer through its APIs.

## Cancellation, trajectory undo, and blocked batches

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Generation.Lifecycle+^Animation.AnimGenOffline.Core.Generation.TrajectoryUndoRestoresActorMotion$+^Animation.AnimGenOffline.Core.Generation.BlockedBatchShowsNotification$+^Animation.AnimGenOffline.Core.Worker.Protocol+^Animation.AnimGenOffline.Core.Data.ClippedEasing$' --editor-arg=-EnablePlugins=AnimGenOffline
```

- `Animation.AnimGenOffline.Core.Generation.Lifecycle.CancelAfterWorkerError` verifies cancellation diagnostics after a worker error without committing canceled output.
- `Animation.AnimGenOffline.Core.Generation.TrajectoryUndoRestoresActorMotion` verifies that generated trajectory actor changes participate in undo.
- `Animation.AnimGenOffline.Core.Generation.BlockedBatchShowsNotification` checks the actual Slate notification for a batch containing a current section and an outdated blocked section, and verifies that no worker starts.

For a single case, use its full name with `^` and `$`. These regressions use deterministic fixtures and no inference models.
For a manual notification check, generate all animations with one current section and one outdated blocked section.
The notification must direct the user to the blocking warnings rather than claim that every animation is up to date.

## Character favorites

The favorite tests cover asset data, environment validation, partial loading, last-used settings, dialog state, card
layering, non-modal window behavior, source favorite selection, thumbnail refresh, and thumbnail undo/redo.
The core tests use shipped mannequin assets and temporary registered generator and favorite fixtures. Enable AnimGenOffline at launch:

```powershell
& $Runner '^Animation.AnimGenOffline.Core.CharacterFavorites+^Animation.AnimGenOffline.Core.Sequencer.AddCharacter$' '--editor-arg=-EnablePlugins=AnimGenOffline'
& $Runner '^Animation.AnimGenOffline.Core.CharacterFavorites.Assets.PartialLoad$+^Animation.AnimGenOffline.Core.CharacterFavorites.Assets.RegistryPartialLoad$' --editor-arg=-EnablePlugins=AnimGenOffline
& $Runner '^Animation.AnimGenOffline.Core.CharacterFavorites.Assets.ThumbnailUndo$' --editor-arg=-EnablePlugins=AnimGenOffline
```


### Asset storage and validation

Project favorites are individual `UAnimGenOfflineCharacterFavoriteAsset` files under `/Game/AnimGenOffline/CharacterFavorites`.
Captured images are embedded custom asset thumbnails, not separate JSON, PNG, or texture assets. Saving an existing
favorite checks out its package. Saving a new favorite marks it for add. The editor never submits automatically.

Owning modules register plugin defaults. Optional default thumbnail paths must be outside `/Game`, keeping plugin
imagery immutable. A missing thumbnail falls back to the favorite skeletal mesh thumbnail. Changing a plugin default's
settings creates or updates a project override while preserving its identity and thumbnail protection.

Favorites with unavailable generators, meshes, retargeters, or named Control Rigs remain visible by default with an INCOMPLETE badge.
The Filter menu's Show Incompatible Favorites toggle changes only the grid and never deletes assets. Selecting an invalid favorite restores
all saved fields, and a partial repair preserves unresolved soft object paths. Add Character requires a valid skeletal
mesh but no generator. Importers retain their existing default-generator behavior.

- `Animation.AnimGenOffline.Core.CharacterFavorites.Assets.Data`, `.PluginDefaultThumbnail`, and `.ValidationReasons` cover asset serialization, default thumbnail restrictions, and validation diagnostics.
- `Animation.AnimGenOffline.Core.CharacterFavorites.Assets.PartialLoad` checks unloadable entries before, between, and after nine valid favorites, invalid fields, duplicate IDs, default merging, and recovery after all project entries fail.
- `Animation.AnimGenOffline.Core.CharacterFavorites.Assets.RegistryPartialLoad` registers ten temporary in-memory assets and verifies that recursive Asset Registry discovery retains nine valid entries, reports the invalid entry, and leaves the store editable.
- `Animation.AnimGenOffline.Core.CharacterFavorites.Assets.DeferredLegacyLoad` checks that a legacy favorite still loading is left out silently, while favorites readable from registry metadata are listed at once.

The partial-load tests neither save asset files nor change source control.

### Dialog, selection, and thumbnails

- `Animation.AnimGenOffline.Core.CharacterFavorites.LastUsedConfigRoundTrip` checks persistence of last-used settings, all three sort modes, and both compatibility-filter states in editor config.
- `Animation.AnimGenOffline.Core.CharacterFavorites.UsageJsonPersistence` checks UTC timestamps, JSON reload, deduplication, Add Character window placement, missing and malformed files, unsupported versions, cleared history, and write failures using isolated temporary files.
- `Animation.AnimGenOffline.Core.CharacterFavorites.SortingAndCompatibility` exercises the sort menu actions, alphabetical tie breaking, recent-use order, missing generators and assets, search and selection preservation, and restored user preferences.
- `Animation.AnimGenOffline.Core.CharacterFavorites.DialogState` covers search, invalid filtering, favorite actions, settings changes without a generator, Add Character eligibility, and a transparent outline layer that cannot intercept clicks.
- `Animation.AnimGenOffline.Core.CharacterFavorites.OutlineLayers` paints the actual card through Slate and checks that the selected outline is above the label backgrounds, text, thumbnail, and default badge.
- `Animation.AnimGenOffline.Core.CharacterFavorites.NonModalDialog` checks non-modal opening, window reuse, callback options, creation reentry, failed-creation recovery, cancellation, favorite double-click selection and confirmation, preserved pending edits, invalid-mesh rejection, and recording recency only after successful creation.
- `Animation.AnimGenOffline.Core.CharacterFavorites.ThumbnailRefresh` checks custom-thumbnail display, context-menu eligibility, and preservation of search, pending settings, and the selected favorite ID. Plugin defaults do not expose Capture Thumbnail.
- `Animation.AnimGenOffline.Core.CharacterFavorites.InitialSelection` checks matching source IDs, filter reveal, scrolling to generated rows, retained pending edits, and missing source IDs. The Add Character integration case also checks source-ID resolution for all 20 mesh/feature combinations.
- `Animation.AnimGenOffline.Core.CharacterFavorites.Assets.ThumbnailUndo` uses real editor undo/redo to verify two captures, removal of the first custom thumbnail, card refresh, preserved pending settings, dirty state, and the plugin-default guard without saving test assets to disk.
- `Animation.AnimGenOffline.Core.CharacterFavorites.ThumbnailWorker` checks the external thumbnail cache file worker, cancellation, and the session thumbnail cache: hits for unchanged sources, misses after a file time stamp changes, remembered sources without a thumbnail, and canceled requests that are never cached. Its fixture file lives under `Saved/Automation/Transient`.
- `Animation.AnimGenOffline.Core.CharacterFavorites.ThumbnailLatency` uses eight in-memory favorites with cached thumbnails. It fails if a consumer tick starts fewer workers than the loader allows, if a finished thumbnail needs more than one tick to show, if the cards take more ticks than the worker limit requires, if a cold load takes over half a second, or if a reopened window does not show every cached image synchronously within 20 ms. It also checks that a recaptured thumbnail misses the cache while the other cards still hit.
- `Animation.AnimGenOffline.Core.CharacterFavorites.ProvisionalSelectionRestore` checks the selection after the favorites are rebuilt: an unchanged card keeps the queued character, a project override with other settings is prepared again, and a dropped favorite clears the selection and its provenance.

Add Character loads favorite thumbnails off the game thread and keeps the decoded textures in a session cache, so reopening
the window shows them while it builds the cards. A cached image is used only when every source up to the one that supplied it
is unchanged. Each source fingerprint hashes the in-memory thumbnail bytes the decoder would read together with the size and
time stamp of the package and external thumbnail cache files. Test memory cleanup between tests clears the cache, and the thumbnail tests also clear it when they finish.
A favorite saved before registry metadata existed must be loaded to be read, which can also load the character it names. The
window lists the other favorites and their thumbnails meanwhile and adds the legacy favorite when its load finishes. Resaving
such a favorite writes current metadata, after which it no longer needs that load.

Opening Add Character focuses the existing non-modal window without discarding pending settings. Creation uses the
active sequence and rechecks its availability and read-only state when clicked. Failed creation leaves the window open.
Double clicking a favorite selects it and invokes the same Add Character action. Double clicking the selected favorite preserves pending edits.
Cancel and window closure do not create a character. Source favorite selection uses selected actors first, then the existing
sequence-wide fallback if no selected actor supplies an ID. Conflicting IDs do not choose an arbitrary favorite.

Capture Thumbnail writes a clean, cropped level-viewport image directly to a custom project favorite without opening a
favorite picker. Each successful capture has its own undo transaction. Undo restores the previous thumbnail, including
no custom thumbnail before the first capture. Redo restores the captured image. Both refresh the open card, preserve
pending settings, and mark the restored thumbnail dirty for normal asset saving. Capture/save errors are reported and
leave the window open. Undo and redo keyboard commands also work while Add Character has focus.

### Favorite sorting and filtering

Open the Filter icon beside the favorite search box. Its Sort By submenu offers Name, Pose Generator, and Most Recently
Used. Names and generator labels sort alphabetically without case sensitivity. Generator ties and unused favorites sort
by name, with favorite IDs breaking duplicate-name ties. Recent use is recorded only after successful character creation,
not selection, failed creation, or cancellation. Renaming a favorite preserves its history because history uses favorite IDs.
Sort order and Show Incompatible Favorites persist in per-user editor config. Recent history and Add Character window
placement are local workspace cache data in `Saved/AnimGenOffline/AnimGenOfflineEditorState.json`, never in
editor settings or shared favorite assets. The JSON contains a `Version`, a newest-first `CharacterFavorites.RecentlyUsed`
array, and optional `AddCharacterWindow` placement. Each favorite entry has `FavoriteId` and an ISO 8601 `LastUsedUtc`.
Usage order remains authoritative if two timestamps match or the system clock changes. Writes replace the file through a
temporary sibling. Failed writes are logged without failing character creation. Invalid history is preserved and ignored.
When no Saved state exists, the previous Intermediate state is loaded. The next write stores it under Saved.

Run the focused checks with:

```powershell
& $Runner '^Animation.AnimGenOffline.Core.CharacterFavorites.UsageJsonPersistence$+^Animation.AnimGenOffline.Core.CharacterFavorites.SortingAndCompatibility$+^Animation.AnimGenOffline.Core.CharacterFavorites.LastUsedConfigRoundTrip$+^Animation.AnimGenOffline.Core.CharacterFavorites.NonModalDialog$' --editor-arg=-EnablePlugins=AnimGenOffline
```

### Manual UI verification

Use an interactive editor with rendering enabled, the desired generator plugins loaded, a writable test sequence,
and disposable project favorites. These checks can save assets and open them in source control.

1. Open Add Character, then orbit and pan the viewport. Open Add Character again and verify that it focuses the same window without resetting pending settings.
2. Select a registered default favorite and verify its settings and thumbnail. Verify that plugin defaults cannot be deleted or receive captured project thumbnails.
3. Save a custom favorite and verify that one asset under `/Game/AnimGenOffline/CharacterFavorites` is marked for add. Update, rename, and duplicate it, checking that only the relevant favorite assets are saved or opened in source control.
4. Open Filter and exercise each Sort By option, then toggle Show Incompatible Favorites. Add two different favorites successfully and verify newest-first order after reopening the editor. Check search, tooltips, selection outlines, and last-used settings independently of asset persistence. Repair an invalid favorite, preserving any still-unavailable paths. Filtering out a selected invalid card must clear selection without resetting pending values.
5. Clear the generator and choose a valid mesh. Verify that Add Character remains available, while an empty or missing mesh disables it.
6. Select a custom favorite, change a setting without saving it, and enter a matching search. Frame the viewport, right-click the card, and choose Capture Thumbnail. No favorite picker should open, and the refreshed card must preserve search, selection, and pending settings.
7. Verify that the thumbnail excludes selection outlines, gizmos, AnimGenOffline debug rendering, and screen messages, and that viewport rendering state is restored after capture.
8. Undo and redo the capture while the dialog has focus, including the first capture on a favorite with no custom thumbnail. Save the asset and reopen Add Character to verify persistence. The Sequencer dropdown must contain no thumbnail command.
9. Add a character from a favorite, leave its actor selected, and reopen Add Character. Its source favorite must be selected and scrolled into view, including when a filter previously hid it.
10. Double click a different favorite and verify that one character is added with its settings and the window closes. Double click an already selected favorite after editing its options and verify that those edits are used. With no mesh selected, double clicking must leave the window open without creating a character.
11. Close or lock the active sequence while Add Character is open. Creation must report the problem and leave the window open. Cancel must not create a character.

The automated tests exercise editor APIs and Slate draw layers, not rendered viewport pixels or a source-control
thumbnail save on user assets. No dedicated native UI E2E harness is configured for this workflow. These remain local
developer tests with no plugin PR-gating or nightly CI job or source coverage collector configured. Editor startup
and the Add Character integration case can make the full run exceed one minute.

## Simple view generation progress

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Progress' --editor-arg=-EnablePlugins=AnimGenOffline
```

`Animation.AnimGenOffline.Core.Progress.Smoothing` covers interpolation, the one-step prediction limit, late reports, job identity,
phase resets, idle resets, and progress bounds. `Animation.AnimGenOffline.Core.Progress.SequencerScope` uses transient sequences and
real Sequencer instances with synthetic manager state. It checks owner isolation, queued work, focused subsequences,
cancellation, completion, missing references, and overlay registration, input transparency, clipping, and layout.
Neither test starts an inference worker or needs a model download.

For visual verification, restart the editor after building so Simple view constructs the registered overlay:

1. Start generating an animation and toggle Ctrl+Backspace between Full and Simple views.
2. In Simple view, verify a blue 3-pixel bottom bar and a translucent gradient across the timeline's full width.
   The fill represents the active job's progress, not the section's time range. Full view keeps its section indicators.
3. Scrub, select keys, pan, zoom, and use keyboard shortcuts through the overlay. Resize the tab and check DPI scaling.
4. Queue several animations. The bar must reset per active job, with no fill for jobs that have only been queued.
5. Cancel, restart, and exercise a generation failure. No stale bar should remain after the job is inactive.
6. Change focused subsequences and inspect another Sequencer window. Only the requesting window and focused sequence
   should display that job. Close and reopen the window during generation and verify safe teardown.
7. Leave Simple view open without mouse movement during generation. Smoothing should repaint until the job finishes,
   then stop requesting animation frames. Repeat with other Simple view overlay tools enabled.

## Failed bake regressions

`Animation.AnimGenOffline.Core.Generation.Lifecycle.FailedBake` rejects an invalid retargeter without committing animation data.
`FailedBakePreservesPrevious` verifies that an interactive preparation failure keeps previously generated motion.
`Animation.AnimGenOffline.Core.Retarget.FailedBakePreparation` checks invalid inputs and cleared task outputs.
`Animation.AnimGenOffline.Core.Performance.FailedBakePreparation` bounds 10000 invalid preparations to five seconds without a task context.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Generation.Lifecycle.FailedBake+^Animation.AnimGenOffline.Core.Retarget.FailedBakePreparation$+^Animation.AnimGenOffline.Core.Performance.FailedBakePreparation$' --editor-arg=-EnablePlugins=AnimGenOffline
```

These are local developer automation tests, not PR-gating or scheduled CI. No native UI E2E or service load harness is
configured for these regressions.

## Background retarget foot contacts

`Animation.AnimGenOffline.Core.Retarget.BackgroundTask` checks both feet against the incoming bake trajectory
before the section publishes its new frame data. It covers an empty section and a previous generation
with a different world position, plus changing trajectory rotation and translation on each frame.
The test uses the shipped Manny and UEFN meshes and the real background retarget processor.

Run only this test from the host project directory:

```powershell
& "$WorkspaceRoot/Engine/Plugins/Experimental/Animation/AnimGenOffline/Scripts/RunAutomationTests.bat" '^Animation.AnimGenOffline.Core.Retarget.BackgroundTask$' '--editor-arg=-EnablePlugins=AnimGenOffline'
```

This is a local developer integration test, not a configured PR or nightly job. Its assertions reject
using the section's previous trajectory or leaving generation skeleton foot positions on a first bake.


## Fresh generated animation publication

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Retarget.FreshSequenceCommit$+^Animation.AnimGenOffline.Core.Performance.FreshSequenceCommit$+^Animation.AnimGenOffline.Core.Retarget.BackgroundTask$+^Animation.AnimGenOffline.Core.Generation.Lifecycle.AsyncRetarget$+^Animation.AnimGenOffline.Core.Generation.Lifecycle.VariationsAndUndo$+^Animation.AnimGenOffline.Core.Generation.Lifecycle.FailedBakePreservesPrevious$' --editor-arg=-EnablePlugins=AnimGenOffline
```

FreshSequenceCommit validates direct target-skeleton population, immediate compressed sampling,
truncated-track rejection, and collection of retired animation caches even with undo history.
BackgroundTask also checks publication identity, evaluation invalidation, old-sequence sampling,
duration, foot contacts, and preservation of the current animation on failure.
The lifecycle case evaluates Sequencer after a repeated generation and verifies the previous animation can be collected.
The performance case builds five 150-frame results with a combined 1.25-second build budget.
Enable `AnimGenOffline.ProfileGeneration 1` to log individual completion stages.

These are local developer tests, not PR-gating or scheduled jobs. Editor startup can exceed one minute.
No network/HTTP surface exists for a service load test. A native UI E2E test was wanted,
but no native UI E2E framework is configured for scrubbing and animation publication.


### Full purge and undo/redo verification

The fresh sequence tests track every retired sequence and all objects nested beneath it.
They use `CollectGarbage(RF_NoFlags, true)` and `GetEvenIfUnreachable()` to verify full destruction,
then require exactly one animation sequence to remain under the section. The report includes the
retired object counts and their approximate compressed payload size, not process resident memory.

`Animation.AnimGenOffline.Core.Generation.Lifecycle.VariationsAndUndo` destroys the original animation before undo,
then drives the normal cache-maintenance tick to restore compressed animation automatically on undo and redo.
`GenerationUndoRedo` verifies that undo of first generation clears the cache and redo rebuilds it without inference.
Neither operation may consume the redo transaction or rewrite restored actor trajectory keys.

## Automatic cache restoration and idle GC

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Cache+^Animation.AnimGenOffline.Core.Performance.GCPolicy$+^Animation.AnimGenOffline.Core.Generation.Lifecycle.VariationsAndUndo$+^Animation.AnimGenOffline.Core.Generation.Lifecycle.GenerationUndoRedo$+^Animation.AnimGenOffline.Core.Generation.TrajectoryUndoRestoresActorMotion$' --editor-arg=-EnablePlugins=AnimGenOffline
```

The module ticker restores one affected animation cache per tick after undo or redo, without inference,
new transactions, or trajectory-track authoring. Closed sequences retain weak pending requests until reopened.
Retired animation objects are tracked weakly, never kept alive by the cleanup policy.

Idle GC defaults to 8 retired animations, an estimated 64 MiB of raw and compressed animation data,
or an oldest retirement age of 30 seconds. Any threshold requests collection, subject to 2 seconds
without input or another retirement and at least 30 seconds between attempts. The byte estimate excludes
some data-model overhead and is not a hard process-memory cap. Generation, playback, scrubbing,
transactions, PIE, modal dialogs, loading, and saving defer collection.

Console variables share the `AnimGenOffline.RetiredAnimationGC.` prefix:
`Enabled`, `MaxCount`, `MaxMiB`, `MaxAgeSeconds`, `IdleSeconds`, and `MinIntervalSeconds`.
Zero disables a count, size, or age threshold. GC affects the entire editor and may still pause it at idle.
No production code forces GC immediately after a generation.

The GC policy unit and performance tests cover all threshold and safety gates. AutomaticRetiredGC
exercises actual collection, retained external owners, and transaction deferral without directly calling GC.
These are local developer tests, not PR gating or scheduled jobs. No network/HTTP surface exists for load testing.
A native UI E2E test was wanted, but no native UI E2E framework is configured for this workflow.

## Persistent Control Rig authoring

`Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring` covers view/edit switching without channel mutations,
undo/redo, generated-frame pose capture and subsequent editing, source sampling restoration, explicit
versus background completion, stale mode changes, and read-only guards.
`CompletionPreservesUnmanagedRig` verifies that completion retains additive rig channel defaults,
keys, tangents, times, and handles when the rig is outside managed authoring.
`Animation.AnimGenOffline.Core.Generation.Lifecycle.PersistentControlRig` uses the deterministic worker and verifies
that successful generation preserves authored defaults, key values, tangents, times, and handles. `QueuedModeChange` covers toggles made after enqueueing. Cancellation, stale input, and failed-bake
cases also exercise a persistent rig and verify that its authoring state survives.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring' --editor-arg=-EnablePlugins=AnimGenOffline
& $Runner '^Animation.AnimGenOffline.Core.Generation.Lifecycle.PersistentControlRig$+^Animation.AnimGenOffline.Core.Generation.Lifecycle.QueuedModeChange$+^Animation.AnimGenOffline.Core.Generation.Lifecycle.CancelAfterDone$+^Animation.AnimGenOffline.Core.Generation.Lifecycle.StaleInput$+^Animation.AnimGenOffline.Core.Generation.Lifecycle.FailedBake$' --editor-arg=-EnablePlugins=AnimGenOffline
```

For detailed diagnostics inspect the full `AutomationTests.log` under the report directory printed by
this runner. The new cases use Editor Automation and shipped assets, not model inference or a GPU.

Manual UI verification: add a character with Control Rig enabled, generate motion, scrub to a frame,
and use the character row's key button or the section menu's **Add CR key from generated pose** action.
The character should not jump when editing begins. Adjust a control, generate again, and toggle the
view/edit button to compare the generated result with the unchanged authored keys. Saving and reopening must
preserve both the track association and its evaluation state. No native UI E2E harness is configured.

| Authoring test file | Cases | Framework |
| --- | ---: | --- |
| `AnimGenOfflineControlRigAuthoringTest.cpp` | 40, plus up to 4 saved-sequence cases | UE Editor Automation |

The generated-pose cases also check full rig authority over cached animation, native rotation encoding,
mesh post processing and atomic capture undo/redo. `DuplicateSequence` verifies that
serialized rig associations point into the duplicated sequence rather than retaining the source rig.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.GeneratedPoseUndo$' --editor-arg=-EnablePlugins=AnimGenOffline
& $Runner '^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring' '--editor-arg=-LogCmds=LogAnimGenOffline VeryVerbose' --editor-arg=-EnablePlugins=AnimGenOffline
```

These cases are maintained with the authoring implementation. Native line coverage is not collected
by the local runner. Generated artifacts stay in the project's existing Saved automation directories.
### Manny generated pose import

`Animation.AnimGenOffline.Core.ControlRig.MannequinPoseImportModes` checks that Manny imports use the backward-solved FK limb
controls and that an unrelated rig with the same control names is unchanged. No inference or Sequencer is needed.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.ControlRig.MannequinPoseImportModes$'
```
### Isolated Control Rig interpolation

`EditInterpolationIsolated` verifies that Edit Poses disables generated animation evaluation while keeping the
cached animation intact. It compares scrubbing between two rig keys against isolated Control Rig sampling with a
partial rig weight, replaces the generated animation, and verifies that the interpolated poses do not change.
The case also covers View Generated, undo and redo, explicit generated sampling, and reapplying the current mode.
Thirty scrub evaluations must complete within five seconds. This runs in the local developer suite, not CI.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.EditInterpolationIsolated$' --editor-arg=-EnablePlugins=AnimGenOffline
```
### Finite pose import

`Animation.AnimGenOffline.Core.ControlRig.PoseImportPrecision` imports a finite pose with a large root offset whose control
values lose more than 0.001 cm of precision. It checks successful import, a repeated import, preservation
of the selected control through reconstruction, and rejection of mismatched bone counts and rigs without backward
solve. Normal pose differences are not a keying failure.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.ControlRig.PoseImportPrecision$' --editor-arg=-EnablePlugins=AnimGenOffline
```

These are local developer unit, integration, and performance checks, not PR-gating or scheduled CI jobs.
Set `AnimGenOffline.ProfileGeneration 1` to log capture, rig setup, backward solve, pose matching, and keying costs.
Native UI E2E and load testing were wanted but no corresponding harness is available in these plugins.


### Independent authoring and generated actor transforms

`TrajectorySources`, `TrajectoryAuthored`, and `TrajectoryImport` verify independent standard Transform tracks,
unchanged CR and authoring transform curves, translated and rotated regenerated motion, subframe scrubbing,
world-space generated pose import, nested input sampling, range exit, duplication, clearing, generation undo/redo,
mode undo/redo, and overlapping-section precedence preserved across disjoint publications.
`PoseImportReferenceSpace` is a unit test for component-space conversion with rotation, translation, and scale.
The integration cases bound 30 scrub evaluations to five seconds using the existing performance assertions.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.Trajectory+^Animation.AnimGenOffline.Core.ControlRig.PoseImportReferenceSpace$' --editor-arg=-EnablePlugins=AnimGenOffline
```

These are local developer tests, not PR-gating or scheduled CI. No native UI E2E framework is configured for the
Add Character and gizmo interaction journey. No network/HTTP surface exists for this actor-transform change.

The first free-roaming generation with a persistent rig preserves the current Transform track as its authoring
reference and creates a separate Generated Trajectory track. An absent or empty authoring track gets constant
placement defaults. Existing CR keys are never rebased during generation. Older sequences whose reference was
already overwritten retain their current reference, rather than attempting an ambiguous historical repair.


### Visual target transform placement

`Animation.AnimGenOffline.Core.TargetTransforms.VisualPlacement` verifies visible hips XY, root height, and facing independent of
the skeleton's reference bone axes. Target transform capture uses the current evaluation sources, not the actor's
authoring reference. Previously captured targets remain fixed and are not repositioned automatically.

Run the unit test with the existing runner and filter `^Animation.AnimGenOffline.Core.TargetTransforms.VisualPlacement$`.
Generator plugins own their Tab menu integration and model character performance checks.

### Direct adjustment in View Generated

In View Generated, the persistent Control Rig follows the generated frame without adding keys. The first
nonzero gizmo movement captures a full body CR key and target pose, then applies the movement to that pose.
Mouse release keeps the adjusted frame visible. Scrubbing or playing restores generated evaluation while
preserving the key. Edit Poses continues to interpolate only authored CR keys with generated animation disabled.
The rig must support backward solve, as required by the generated-pose key button.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.DirectGenerated+^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.EditInterpolationIsolated$+^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.GeneratedPose+^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.ModesPreserveChannels$+^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.Completion$+^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.SamplingRestoresState$' --editor-arg=-EnablePlugins=AnimGenOffline
```

The direct adjustment cases exercise the Control Rig edit mode interaction delegates. They check preview without
keys, selection without movement, a held mouse-down transaction, first-delta capture, full body keying with deferred auto-key, world-space
trajectory preservation and creation, playback resumption, undo/redo, mode switching, read-only sequences,
removal of the generated section, and recovery when the mesh binding and viewport mode are lost at the same frame.
DirectGeneratedDrag also drives StartTracking, two InputDelta operations, and EndTracking on the fixture's root control.
It verifies visible movement before release and retains the existing key and scrubbing checks.
DirectGeneratedPreviewAvailability verifies control-shape identity over three scrub and playback frames and
hidden-preview inactivity, including showing controls again without changing time.
These deterministic integration tests use shipped assets and no model inference. Native OS mouse input is not automated.

Manual verification: generate animation, stay in View Generated, and drag a visible control on a paused frame.
Confirm that the character does not jump, the movement is preserved after release, and a full body CR key appears.
Scrub or play to see generated motion again, then switch to Edit Poses and confirm interpolation between CR keys.
Repeat with actor trajectory motion, and undo/redo the adjustment as one operation.


### Generated preview reuse and playback performance

`Animation.AnimGenOffline.Core.ControlRig.PoseImportReuse` compares cached imports against fully initialized imports for all
mapped bones and controls. It checks selection retention and invalidation after construction requests, hierarchy
changes, rebinding, and failed imports. This uses the shipped Manny fixture without Sequencer or inference.

## Automation test diagnostics

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Retarget.BackgroundTask$+^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.DuplicateSequence$+^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.TrajectoryAuthored$+^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.TrajectoryImport$+^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.TrajectorySources$' --editor-arg=-EnablePlugins=AnimGenOffline
```

The background retarget fixture publishes an animation without a bound actor, so it disables actor-track publication.
The duplication cases expect the engine's `AssetImportData` post-load warning once per animation duplicate. Other warnings
and errors remain visible. EntityEditor's missing `Verse.EnforceAccessSpecifierVisibility` warning is outside this plugin.
These tests run locally through Editor Automation, with no PR or nightly CI job configured. No native UI E2E harness or
network load surface is configured.

## Explicit generation initialization notification

`Animation.AnimGenOffline.Core.Generation.ExplicitGenerationInitialization` compares toolbar generation with the section helper
for outdated and current sections. It checks the actual Slate notification, initializing text, hidden progress bars,
and a 0.5-second enqueue budget using the deterministic worker without model inference.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Generation.ExplicitGenerationInitialization+^Animation.AnimGenOffline.Core.Generation.BatchAccounting$+^Animation.AnimGenOffline.Core.Worker.Protocol.success$' --editor-arg=-EnablePlugins=AnimGenOffline
```

These are local Editor Automation checks with no PR or scheduled CI job. Native menu clicks are not automated
because no native UI E2E framework is configured. There is no network/HTTP surface for load testing.

## Add Character window placement

`Animation.AnimGenOffline.Core.CharacterFavorites.WindowPlacementReopen` closes and recreates a native window three times,
reloads its JSON state with a new store on each open, and checks stable screen position, client size, and pane proportions.
It drags the splitter and checks that releasing the divider saves the layout before closing. It also checks normalized
slot weights without serialization precision loss, maximized state, and normal bounds with a deterministic native-window substitute.
`Animation.AnimGenOffline.Core.CharacterFavorites.UsageJsonPersistence` covers state serialization, invalid splitter fractions, and
older state without maximized or splitter fields.
State is stored in `Saved/AnimGenOffline/AnimGenOfflineEditorState.json`, with a fallback to the previous Intermediate file.

Run only these cases:

```powershell
& $Runner '^Animation.AnimGenOffline.Core.CharacterFavorites.WindowPlacementReopen$+^Animation.AnimGenOffline.Core.CharacterFavorites.UsageJsonPersistence$' --rhi --editor-arg=-EnablePlugins=AnimGenOffline
```

These are local Editor Automation checks with no PR-gating or scheduled CI job configured.
No native UI E2E framework is configured for this window and it has no network/HTTP surface to load-test.
There is no timing/resource dimension or benchmark baseline for window placement.
The focused Windows RHI run passed both cases. UsageJsonPersistence took 0.16 seconds and WindowPlacementReopen
took 0.87 seconds. Total run time was 77 seconds including editor startup.

## Manual character controls

`Animation.AnimGenOffline.Core.Sequencer.ManualCharacter.Controls` checks button construction, read-only actions, and removing a rig.
`Animation.AnimGenOffline.Core.Sequencer.ManualCharacter.Authoring` places a skeletal mesh actor directly in the editor world,
adds generator and rig tracks in either order, and exercises the view/edit and generated-pose keyframe buttons.
Cases include component bindings and the mannequin rig, preserved keys and defaults, and association undo/redo.
`Animation.AnimGenOffline.Core.Sequencer.ManualCharacter.LookupPerformance` repeats read-only rig discovery without persisting state.
Run these local Editor Automation checks with the existing runner:

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Sequencer.ManualCharacter' --editor-arg=-EnablePlugins=AnimGenOffline
```

No PR-gating or scheduled CI job is configured for these tests. The native UI E2E framework is missing,
and this control path has no network/HTTP surface to load-test.

The focused seven-case run passed in 77 seconds including editor startup. Individual authoring cases took
1.03 to 3.37 seconds, and 4096 rig discovery queries took 1.72 milliseconds.

The DirectGeneratedTransaction case invalidates the preview cache during the mouse transaction and verifies
that the first movement still starts generated pose editing. Visible controls remain editable after time notifications.

## View mode posing cost and section status

`Animation.AnimGenOffline.Core.Progress.SequencerScope` checks that generation status follows movement mode for both movement sources,
and that another section's generation or completion removes the status suffix.
`ViewModePosingDisabledStartup` and `ViewModePosingDisabledLive` count Control Rig execution and construction events
across three scrub and playback samples while Allow Posing in View Mode is disabled.
The checks report preview tick time and verify that reenabling posing resumes rig execution.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Progress.SequencerScope$+^Animation.AnimGenOffline.Core.MovementSource.PropertyAndUndo$+^Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.ViewModePosingDisabled' --rhi --editor-arg=-EnablePlugins=AnimGenOffline
```

These are local Editor Automation integration and performance checks with no plugin CI job configured.
No native UI E2E framework is configured for this journey and it has no network/HTTP surface to load-test.

## Main Mesh recommendation and selected actor adoption

`Animation.AnimGenOffline.Core.Character.Assembled.MeshRecommendation` verifies generator bone overlap, Body naming,
follower exclusion and tied candidates. `MissingPresetTarget` verifies sole component selection and repair; `AnimationTargetSelection` preserves manual choices.
Candidates rank by matching generator bones, Body/MainBody or Mesh/MainMesh names, matching skinned bones,
then actor root role. A tied result requires a manual Main Mesh choice. Unsupported pose drivers cannot win.

`SelectedActorTickAdoption` verifies that Add Character preserves the existing assembled actor,
its placement and selected Main Mesh when preview and live tick settings differ.

Run the focused C++ cases with Gauntlet from the host project directory:

```powershell
$AutomationTool = "$WorkspaceRoot/Engine/Build/BatchFiles/RunUAT.bat"
& $AutomationTool RunUnreal '-test=UE.EditorAutomation' '-RunTest=Animation.AnimGenOffline.Core.Character.Assembled.SelectedActorTickAdoption' "-project=$WorkspaceRoot/Sandbox/Anim/AnimSandbox/AnimSandbox.uproject" '-Build=editor' -NullRHI -unattended -NoP4 -NoCompile '-EditorArgs=-DisablePython'
& $AutomationTool RunUnreal '-test=UE.EditorAutomation' '-RunTest=Animation.AnimGenOffline.Core.Character.Assembled.MeshRecommendation+Animation.AnimGenOffline.Core.Character.Assembled.MissingPresetTarget' "-project=$WorkspaceRoot/Sandbox/Anim/AnimSandbox/AnimSandbox.uproject" '-Build=editor' -NullRHI -unattended -NoP4 -NoCompile '-EditorArgs=-DisablePython'
```

These are local developer Editor Automation tests, with no plugin PR gating or scheduled job configured.
Native UI E2E coverage was wanted, but no native UI E2E framework is configured for this dialog.
This path has no network/HTTP surface and no timing/resource dimension and no benchmark baseline to protect.

## Automatic character rig selection and generated pose anchors

`Animation.AnimGenOffline.Core.Character.AutomaticRigSelection` checks the visible FK fallback, one exact mesh rig,
multiple exact matches, explicit choices and generator native mesh selection. Generator rigs require
an exact generation mesh or shared skeleton match before hierarchy and Backwards Solve validation.
The dialog shows its resolved rig and requires a choice when more than one equally relevant rig matches.

`Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.GeneratedPoseTrajectory` publishes generated translation
and rotation, scrubs to a moved frame and calls Add generated pose as key. The target must retain its
world bone positions, rotations and generated movement anchor after switching to authored edit mode
and reconciling again. Explicit Main Mesh transforms must sample the same generated source as the bones.
`GeneratedPoseUndo` covers transactional rig and target keys. Existing exported sampling signatures remain
available for dependent plugin binaries.

Run these local Editor Automation checks with the existing Gauntlet runner:

```powershell
& $AutomationTool RunUnreal '-test=UE.EditorAutomation' '-RunTest=Animation.AnimGenOffline.Core.Character.AutomaticRigSelection+Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.GeneratedPoseTrajectory+Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.GeneratedPoseUndo' "-project=$WorkspaceRoot/Sandbox/Anim/AnimSandbox/AnimSandbox.uproject" '-Build=editor' -NullRHI -unattended -NoP4 -NoCompile '-EditorArgs=-DisablePython'
```

These are local developer tests, with no plugin PR gating or scheduled job configured.
Native UI E2E coverage was wanted, but no native UI E2E framework is configured for this journey.
This path has no network/HTTP surface and no timing/resource dimension and no benchmark baseline to protect.
## Add Character source selection

`Animation.AnimGenOffline.Core.Character.Source.CandidateDependencies` checks saved mesh references, Blueprint inheritance,
cycles, native Character ancestry, and exclusion of unrelated dependency chains without loading Blueprint assets.
`Animation.AnimGenOffline.Core.Character.Source.UiModes` checks remembered modes, neutral empty selections, placement defaults,
favorite provenance, and single versus multiple Animation Targets.

Run these cases with the existing assembled character coverage:

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Character.Source+^Animation.AnimGenOffline.Core.Character.Assembled.SourceIntent$+^Animation.AnimGenOffline.Core.Character.Assembled.MissingPresetTarget$+^Animation.AnimGenOffline.Core.CharacterFavorites.Assets.BlueprintDefaults$' --editor-arg=-EnablePlugins=AnimGenOffline
```

These are focused local Editor Automation checks. No new CI job or coverage collection is configured.


## Add Character latency

`CandidateDependencies` walks saved mesh referencers and reachable Blueprint inheritance chains without loading
assets. `CandidatePerformance` verifies that 50000 unrelated Blueprints require no dependency queries.
`UiModes` covers source controls, the shared candidate cache, source changes, and optional rig behavior.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Character.Source.CandidateDependencies$+^Animation.AnimGenOffline.Core.Character.Source.CandidatePerformance$+^Animation.AnimGenOffline.Core.Character.Source.UiModes$' --editor-arg=-EnablePlugins=AnimGenOffline
```

`DialogPerformance` measures first and repeated real dialog construction and transient Blueprint selection
through the normal core ticker. The compiled Blueprint and skeletal fixtures are created before timing starts.
The first and remembered shells have a 500 ms opening budget. Selection callbacks must return within 200 ms,
and initialization must finish within five seconds. Optional Control Rig setup is disabled to isolate source
preparation. These measurements cover scheduling and construction of a loaded transient Blueprint fixture.

An RHI run observes shell and inline progress renders, core ticks, and engine frame gaps. A phase exceeding
five seconds remains a failure while diagnostics continue for at most 60 seconds. Cache construction and
reuse must load zero assets, with a 20 ms cached-call budget. The fixture restores user settings, removes
its usage file, and cancels staged actors. No project character assets or downstream generator plugins are needed.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Character.Source.DialogPerformance$' --rhi --editor-arg=-EnablePlugins=AnimGenOffline
```

## Animation Target selection feedback

`AnimationTargetSelection` exercises the real target dropdown with two equally ranked independent mesh
components. It checks distinct identities, supported target readiness, unselected target diagnostics,
Leader Pose follower rejection, unchanged pose relationships, and optional Control Rig feedback.
`MissingPresetTarget` covers automatic single-target selection and repair. `AnimationTargetSelection` preserves explicit mesh choices through refresh.
Both use transient fixtures owned by this plugin.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Character.Assembled.AnimationTargetSelection$+^Animation.AnimGenOffline.Core.Character.Assembled.MissingPresetTarget$' --editor-arg=-EnablePlugins=AnimGenOffline
```

## Asynchronous Add Character initialization

The production dialog constructs its window before preparing character assets. Initialization uses the core
ticker and owned streamable handles. Slate, UObject, and Asset Registry work stays on the game thread.
An animated inline status appears after two seconds. Source, generator, rig, retargeter, and favorite navigation
remain available while readiness is being validated. Closing cancels owned requests and staged preparation.

Run the cold mesh case in a fresh editor process. It uses the shipped UE4 mannequin mesh and
checks zero shell asset loads, saved settings before bootstrap, asynchronous loading, readiness, cancellation,
and stale ticks.
The Blueprint case creates a transient compiled plugin fixture and checks preparation, automatic target
selection, and actor cleanup through the normal core ticker.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Character.Source.AsyncDialogInitialization$' --editor-arg=-EnablePlugins=AnimGenOffline
& $Runner '^Animation.AnimGenOffline.Core.Character.Source.AsyncBlueprintDialogInitialization$' --editor-arg=-EnablePlugins=AnimGenOffline
```

`LoadingProgress` observes the spinner's actual Slate paint across multiple rendered frames during a stalled
owned request. `RefreshIsolation` checks enabled source and favorite controls, unchanged favorite cards and
scrolling, latest-source cancellation, configured favorite identity after filtering, and Blueprint default inspection.
`AsyncSelection` covers favorite switching and refocusing the existing dialog while initialization is advancing.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Character.Source.LoadingProgress$+^Animation.AnimGenOffline.Core.Character.Source.RefreshIsolation$+^Animation.AnimGenOffline.Core.CharacterFavorites.AsyncSelection$' --rhi --editor-arg=-EnablePlugins=AnimGenOffline
```

Control Rig metadata validation is bounded per tick and does not create rig instances or missing default objects.
The focused cases cover bone and ancestor compatibility, mutation before publishing, metadata availability,
candidate priority, ambiguity, and cancellation using transient fixtures.

```powershell
& $Runner '^Animation.AnimGenOffline.Core.Character.ControlRigPreload$+^Animation.AnimGenOffline.Core.Character.ControlRigPartialPreload$+^Animation.AnimGenOffline.Core.Character.IncrementalControlRigResolver$+^Animation.AnimGenOffline.Core.Character.IncrementalRigCompatibility' --editor-arg=-EnablePlugins=AnimGenOffline
```

These are local Editor Automation checks. No new CI job or coverage collection is configured.
Individual engine package finalization and actor construction can still occupy the game thread.

## Adding characters during Control Rig validation

Run the focused regressions with the existing runner:

```powershell
& $Runner '^Animation.AnimGenOffline.Core.CharacterFavorites.ImmediateRequest$+^Animation.AnimGenOffline.Core.Sequencer.DeferredCharacterSource$+^Animation.AnimGenOffline.Core.CharacterFavorites.NonModalDialog$+^Animation.AnimGenOffline.Core.Character.ValidationTask.OwnerCancellation$+^Animation.AnimGenOffline.Core.Performance.ValidationTaskCancellation$+^Animation.AnimGenOffline.Core.Sequencer.DeferredCharacterRig$+^Animation.AnimGenOffline.Core.Character.AsyncRigCompatibility$' --editor-arg=-EnablePlugins=AnimGenOffline
```

The favorite cases accept selected sources while rig initialization and asset loading are pending.
ImmediateRequest checks Add and double click for an unloaded Blueprint, with zero synchronous asset loads and a 100 ms request budget.
DeferredCharacterSource constructs an unprepared Blueprint, reuses a selected rig despite failed advisory validation, and checks task cleanup.
OwnerCancellation verifies that destroying a validation owner signals its worker and releases captured resources.
The performance case cancels 64 workers within 100 ms and requires all workers to finish within two seconds.
DeferredCharacterRig creates a character before rig setup, waits for its requested rig, and verifies repeated shutdown cancellation.
Add accepts the request before source preparation and closes the dialog. Loading completes asynchronously before actor construction on the game thread.

These are local Editor Automation tests, with no PR or nightly job configured. Integration uses mannequin assets shipped by AnimGenOffline.
A native UI E2E test was wanted, but no native UI E2E framework was found for this dialog. This path has no network/HTTP surface.
