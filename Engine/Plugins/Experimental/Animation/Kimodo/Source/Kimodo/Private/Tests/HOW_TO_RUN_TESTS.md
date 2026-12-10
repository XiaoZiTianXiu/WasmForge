# Kimodo regression tests

The C++ tests use Unreal Editor Automation and compile into the Kimodo editor module with `WITH_DEV_AUTOMATION_TESTS`.
The default suite uses shipped Kimodo and AnimGenOffline assets without model inference. No test generator classes
are registered. Real-model cases are opt-in and are not discovered without their command-line flags.

## Build and run

Build the host editor target with `-EnablePlugins=AnimGenOffline,Kimodo`. For AnimSandbox, build
`AnimSandboxEditor Win64 Development`. Close editor and debugger sessions holding plugin DLLs before linking.
Enabling plugins at launch does not build their modules.

Run from the host project directory, adjusting the workspace path for your checkout:

```powershell
$WorkspaceRoot = 'D:/Path/To/Workspace'
$PluginRoot = "$WorkspaceRoot/Engine/Plugins/Experimental/Animation"
$Runner = "$PluginRoot/Kimodo/Scripts/RunAutomationTests.bat"
Set-Location "$WorkspaceRoot/Sandbox/Anim/AnimSandbox"
& $Runner '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo'
& $Runner '^Animation.AnimGenOffline.Kimodo.Numerical' '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo'
& $Runner '^Animation.AnimGenOffline.Kimodo.Integration.TrimmedPromptBoundaries$' '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo'
```

The Kimodo launcher delegates to the neighboring AnimGenOffline Python runner and defaults to `^Animation.AnimGenOffline.Kimodo.`.
Use `'^Animation.AnimGenOffline.Core.+^Animation.AnimGenOffline.Kimodo.'` to run both plugins. Filters use substring matching, `^` and `$` to anchor either
end, and `+` to combine alternatives. Quote filters containing these characters. Examples below reuse `$Runner`.

Without `--project`, the current directory must contain exactly one `.uproject`. Pass `--project <path>` to select
another host. Repeat `--editor-arg=<argument>` for additional editor flags. The runner uses `-nullrhi` unless `--rhi`
is supplied. `--timeout <seconds>` overrides the default 3600-second timeout. Run `& $Runner --help` for all options.

The runner prints case outcomes and writes `AutomationTests.log` and `index.json` under the host project's
`Saved/Automation/AnimGenOfflineTests/<YYYYMMDD-HHMMSS>-<unique suffix>`. Earlier reports are preserved.
Use the log for verbose assertion details and the JSON report for per-case timings. Source coverage is not collected.

| Exit code | Meaning |
| --- | --- |
| 0 | All matched tests passed and the editor exited successfully |
| 1 | Failed or incomplete tests, no matching tests, or a nonzero editor exit despite passing results |
| 2 | Startup failure, timeout, or no readable report |

A timeout is a run failure even if the editor already wrote a passing report. Unreported cases after a crash or
timeout are inconclusive and must be rerun. These are local developer suites, not plugin PR-gating or nightly CI
jobs. Editor startup can exceed one minute. No dedicated native UI E2E or service load harness is configured here.

## Coverage

| Source file | Scope |
| --- | --- |
| `KimodoMotionCorrectionTest.cpp` | Weighted numerical solution, short correction inputs, coordinate conversion, and forward kinematics |
| `KimodoCorrectionProtocolTest.cpp` | Native correction exchange, rejected manifests, and missing blobs |
| `KimodoGenerationTest.cpp` | Trimmed prompts, section-relative mapping, full-body and effector constraints, four SOMA retarget pairs, warning validation, generation guards, generation origin, and Main Mesh inputs |
| `KimodoTargetPoseKeyingTest.cpp` | Keying, moving, overwriting, undo, captured pose values, overlapping-section stamping, cleared anchors, and fixture lifetime/failure handling |
| `KimodoRetargetPoseTest.cpp` | SOMA retargets onto the UEFN, Manny, and UE4 mannequins: shoulder slope under shoulder motion, the torso and shoulder joints staying at the character reference pose when SOMA stands in its reference pose, the neck and the spine bones following SOMA's lower back and rib cage when the two lean opposite ways, and the hands, the neck and the head returning to their place when a character pose goes to SOMA and back |
| `KimodoAddCharacterTest.cpp` | SOMA character creation, layered rig setup, generator channels and pose target metadata |
| `KimodoScriptingSubsystemTest.cpp` | Thirteen tests under `Animation.AnimGenOffline.Kimodo.Scripting`: prompts and prompt keys, warning codes, settings shape, token redaction and refusal, a settings change against a temporary config file, model state and last request decode, model status and unload, text encoder cache clear in a temporary directory, cancel of queued generations, the generation stage table, the 20 key limit of target channels, the variation count and seed properties in the generic tools, a model load without a generation, the idle unload settings sent to a worker, and the generation facts of the generation report. They stop no real worker and touch no real cache |
| `KimodoGenerationTest.cpp` opt-in cases | Real generation smoke, the 1, 2, 3, and 30 frame probe, and translated-origin walk comparison |

The CPU Python tests are documented in [Scripts/Tests/HOW_TO_RUN_TESTS.md](../../../../Scripts/Tests/HOW_TO_RUN_TESTS.md).
Shared worker, generation lifecycle, character favorite, and Sequencer coverage is documented in the
[AnimGenOffline editor guide](../../../../../AnimGenOffline/Source/AnimGenOffline/Private/Tests/HOW_TO_RUN_TESTS.md).

## Generation warning validation

Kimodo blocks sections requesting fewer than two model frames at 30 fps. A prompt segment longer than 300 model
frames splits into equal parts, so it does not warn. Warning analysis and input gathering share prompt segmentation,
including trimmed ranges, empty keys, repeated descriptions, keys snapping to the same model frame, and description
overrides. An override hides the keys, and its text splits into parts of at most 300 model frames.

```powershell
& $Runner '^Animation.AnimGenOffline.Kimodo.Validation+^Animation.AnimGenOffline.Kimodo.Integration.WarningGenerationGuards$' '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo'
```

- `Animation.AnimGenOffline.Kimodo.Validation.Warnings` covers 13 boundary and segmentation cases, including one/two frames and exactly/over ten seconds.
- `Animation.AnimGenOffline.Kimodo.Validation.ZeroFrameSegmentsClearPreviousResults` rejects inclusive singleton ranges with zero model frames, both with and without a description override.
- `Animation.AnimGenOffline.Kimodo.Integration.WarningGenerationGuards` covers section generation, Generate All, undo, and advisory-only queueing.

Sections cache localized diagnostics with stable codes and an optional generation-blocking flag. They refresh when
inputs change, on load/edit/undo, and when generators change. The Generated Animation outliner exposes a warning icon
and tooltip. These deterministic tests do not need model weights.

Manual UI check: resize a Kimodo section to one model frame, hover the warning icon, and verify that Generate is
disabled in section and actor menus. Extend it to two frames or undo and verify that the warning clears. In a
20-second section, two distinct ten-second descriptions, identical descriptions, or an override should not warn,
since every prompt segment stays within ten seconds.

## Target pose keying and fixture safety

```powershell
& $Runner '^Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying+^Animation.AnimGenOffline.Kimodo.Sequencer.SettingsLifetimeRestoresEditorSettings$' '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo'
```

`Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying.StampingAcrossOverlappingSections` uses two overlapping sections with different
neighboring target poses. Editing a control must stamp all four neighbor frames, preserve channel values, and author
a target pose in each section. Assertions run before later reconciliation can add pins.

`ControlEditDefaultsToTargetPose`, `ControlEditKeysSelectedEffector`,
`ControlEditKeysMultipleEffectors`, and `ControlEditKeysPoseAndEffectors` cover the control edit path. The Control Rig track always keys.
Target Pose stays the default, selected effector channels key their target tracks, and selecting both keys all.

`Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying.ClearedAnchorMoveMaintainsAnchors` verifies that reused generated-motion anchors hold
after clearing animation in both full and pose-only passes, including moved keys.

`SplineEditModeAddKeyPreservesCapturedPoses`, its `RetargetedManny` variant, `SplineViewModeAddKeyPreservesCapturedPoses`, and
`SplineEditModeControlEditPreservesCapturedPoses` use a character that follows a spline through Sequencer. Keying the generated
frame with the keyframe button or editing a rig control at frame 60 must leave the poses captured at frames 30 and 90 in
place, and all three poses must sit apart along the spline. A spline rail only moves the character when it ticks, so these
cases catch pose anchors and live captures read from a stale rail position.

`Animation.AnimGenOffline.Kimodo.Sequencer.SettingsLifetimeRestoresEditorSettings` checks that unused fixtures preserve editor settings, discarded
latent commands restore Live Updates and Target Pose Stamping, and normal completion does not restore twice.

Use a full case name with `^` and `$` for one regression. These editor integration cases use shipped character and
rig assets, not model weights.

## Generation origin

Changing a character's world translation must not change Kimodo's model-space position constraints. Generated roots,
actor trajectories, and foot contacts must restore the captured section origin exactly once. Fast coverage includes
X = 400 cm, negative and vertical offsets, unchanged rotated facing, dense trajectories, full-body poses, effectors,
sparse transform targets, cached inputs, and repeated finalization.

```powershell
& $Runner '^Animation.AnimGenOffline.Kimodo.Numerical.GenerationOriginFinalize$+^Animation.AnimGenOffline.Kimodo.Integration.GenerationOriginInputs' '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo'
```

These are five fast cases: one numerical case and four input integration cases (`FreeX`, `FreeYZRotated`, `Trajectory`,
and `AuthoredTargets`). For one input case, use `^Animation.AnimGenOffline.Kimodo.Integration.GenerationOriginInputs.FreeX$`. No inference is performed.

The real-model translation comparison is documented below and requires its own opt-in flag.

## Opt-in real-model tests

Use a dedicated editor process with accepted model terms, the chosen model weights and text encoder already cached,
and the normal Kimodo runtime dependencies installed. Missing prerequisites fail rather than count as passing coverage.
These tests can exceed one minute and belong in explicitly requested local or scheduled runs, not the default suite.
No repository CI configuration currently schedules them.

Use a dedicated PowerShell session so these offline settings do not affect later interactive work:

```powershell
$env:HF_HUB_OFFLINE = '1'
$env:TRANSFORMERS_OFFLINE = '1'
```

Both variables must equal `1` for all three opt-in suites. Initialize `$Runner` as shown in Build and run above.
A filter alone does not enable a gated suite. Include the corresponding `--editor-arg` in each launch.

### Generation smoke

```powershell
& $Runner '^Animation.AnimGenOffline.Kimodo.Slow.GenerationSmoke.CachedModel$' '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo' --editor-arg=-KimodoGenerationSmoke
```

The smoke asserts 30 generated frames, finite normalized bone transforms, seed, real target-pose input dimensions,
and successful generation, native correction, baking, and reimport. It does not establish artistic output quality
or numerical equality across GPU architectures.

### Short section minimum frame probe

```powershell
& $Runner '^Animation.AnimGenOffline.Kimodo.Slow.ShortSections' '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo' --editor-arg=-KimodoShortSections
& $Runner '^Animation.AnimGenOffline.Kimodo.Slow.ShortSections.Frames01$' '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo' --editor-arg=-KimodoShortSections
```

`Animation.AnimGenOffline.Kimodo.Slow.ShortSections` reports four independent cases: `Frames01`, `Frames02`, `Frames03`, and `Frames30`.
They cover the rejected minimum, accepted minimum, odd length, and one-second endpoint at 30 fps. Each uses a fresh SOMA character, integer-tick section, one prompt, seed 12345,
one variation, 20 diffusion steps, and native post-processing.

`Frames01` must pass by verifying a blocking warning and rejection before input gathering and inference. It does
not generate a one-frame animation. `Frames02`, `Frames03`, and `Frames30` use the real worker with the exact requested
length, not a mock or padded request. They validate request/output counts, bone counts, frame rate, finite normalized
transforms, successful baking, and animation duration. Two model frames are approximately 0.0667 seconds at 30 fps.

The runner reports each length separately. Recoverable worker errors do not prevent later cases from running.
Check every retained length rather than assuming monotonic success. `Frames30` is the one-second control. If it fails because
of missing weights, permissions, or worker setup, do not infer a model frame limit. This fixed prompt/seed/settings
probe does not establish limits for multiple prompts, explicit pose constraints, other seeds, or other models.

### Translated-origin walk

```powershell
& $Runner '^Animation.AnimGenOffline.Kimodo.Slow.GenerationOrigin.TranslatedWalk$' '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo' --editor-arg=-KimodoGenerationOrigin
```

This test creates SOMA through Add Character without a spline, transform track, or Control Rig. It generates the
same three-second, 90-frame walk in two fresh sequences at the origin and at X = 400 cm, using seed 12345 and native
motion correction. Every local bone transform must match within the test tolerance. World trajectories must differ
only by the placement offset with unchanged heading, and the baked actor must start at the translated trajectory.

## Generated pose authoring

`Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying.ArticulatedGeneratedPoseAuthoring` publishes deterministic SOMA motion,
captures a generated frame into the normal Control Rig, checks displayed and stored pose agreement,
and edits the captured pose while retaining its keys. The articulated fixture rotates the forearm, shin, foot, and head. No model worker or downloaded weights are used.

```powershell
& $Runner '^Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying.ArticulatedGeneratedPoseAuthoring$' --editor-arg=-EnablePlugins=Kimodo
```

The existing keying scenarios now create normal persistent rigs. Viewport-edit driver operations
explicitly enter Edit Poses. Control Rig setup still defaults to View Generated.
`RetargetedMannyGeneratedPoseAuthoring` runs the articulated SOMA fixture through the automatic retargeter and
Manny's Control Rig. It checks the key action, edit mode, displayed and captured rig-driven bones, and later edits.
Only auxiliary IK markers without authored controls are excluded. Captured rotations use the same 0.001 component
tolerance as the displayed pose. A repeated import must finish within five seconds and replace the same key.

```powershell
& $Runner '^Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying.RetargetedMannyGeneratedPoseAuthoring$' '--editor-arg=-EnablePlugins=AnimGenOffline,Kimodo'
```

This is a local developer integration and performance regression, not a PR or nightly job. It does not run the
model worker. Editor startup can exceed one minute. Native UI E2E and service load harnesses are not configured.
Retargeted pose import must not load the generator's native SOMA rig merely to test rig identity. The retained direct-generated authoring tests verify viewport dragging and preview continuity.
SOMA import still uses its rig-specific pose matching when that rig is actually bound to the character.

### Visual target transform placement

The `VisibleTargetTransform`, `OutlinerGeneratedVisibleTargetTransform`, `RetargetedMannyOutlinerVisibleTargetTransform`, and
`RetargetedMannyGeneratedVisibleTargetTransform` cases exercise the Tab menu's real key insertion path. They check
visible hips placement rather than actor placement, unchanged CR curves and source mute states, stable existing
targets, and off-playhead batch capture with playhead restoration. Capture plus 30 cached reconciles must stay
under five seconds. The edit cases translate and rotate the global Control Rig control before creating the key.

```powershell
& $Runner '^Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying.VisibleTargetTransform$+^Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying.OutlinerGeneratedVisibleTargetTransform$+^Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying.RetargetedMannyOutlinerVisibleTargetTransform$+^Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying.RetargetedMannyGeneratedVisibleTargetTransform$' --editor-arg=-EnablePlugins=AnimGenOffline,Kimodo
```

These are local developer integration and performance tests, not PR-gating or scheduled CI. No network/HTTP
surface exists for load testing. Native UI E2E coverage was wanted, but no native UI E2E framework is configured.
## SOMA character integration

`KimodoSomaCharacterIntegrationTest.cpp` owns the SOMA runtime rig preflight and Add Character integration cases.
The shared framework tests use mannequin assets supplied by their own plugin.

```powershell
& $Runner '^Animation.AnimGenOffline.Kimodo.ControlRig.HierarchyCompatibility.SomaRuntimeRig$+^Animation.AnimGenOffline.Kimodo.ControlRig.HierarchyCompatibility.SomaAddCharacter$'
```

Worker startup phase ordering is tested by `Scripts/Tests/test_worker_startup_phases.py` in this plugin.
Run it directly with the engine bundled Python executable.

The keying suite registers 53 scenarios. Disabled-channel coverage uses 16 channel/state combinations in each
of View and Edit, retaining both insertion routes for every channel and representatives of every disabled cause.
