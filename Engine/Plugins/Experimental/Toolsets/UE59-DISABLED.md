# Toolsets not in this release (UE 5.9)

This folder holds the UE6 toolsets at one pinned changelist. The toolsets below are not part of UE 5.9, and the 5.9
edition of `AllToolsets/AllToolsets.uplugin` does not list them: each needs an engine or plugin API that 5.9 does not
have yet.

| Toolset | Needs |
|---|---|
| CommonUIToolset | the CommonUIDebugging module of the CommonUI plugin and newer CommonUI changes |
| CaptureManagerToolset | newer CaptureManager modules (CaptureManagerEditorSettings, IngestBlueprint, TakeMetadata) |
| MetaHumanToolsetCore | CaptureUtilsEditor / CaptureManagerCore (`CaptureProgressNotifier.h`) |
| MetaHumanAnimatorToolset | the MetaHuman plugins at the UE6 API (MetaHumanToolsetCore and 14 MetaHuman modules) |
| AllMetaHumanToolsets | the MetaHuman toolsets above |
| MetaHumanGenerator | MetaHumanCharacter / MetaHumanSDK at the UE6 API |
| FabToolset | the Fab plugin's catalog API (`FabCatalogTypes.h`) |
| MassGameplayToolset | `Mass/Debugger.h` and the MassEntityConfigAsset editable-trait API |
| CrashDiagnosticsToolset | the CrashDiagnostics known-issues API (`CrashKnownIssuesProvider.h`, FEditorCrashKnownIssuesColumn) |

MetaHumanGenerator is kept from 5.8 (moved to the UE6 toolset registry) but is not listed in `AllToolsets` until it links
and passes its tests.

Known limitation: AnimationAssistantToolset is included, but its Python test
`animation_toolset.tests.test_native_sequencer_binding_edits` is skipped under `-nullrhi`, because opening a Level
Sequence editor there crashes in FLevelEditorSequencerIntegration::ActivateSequencerEditorMode.

Also listed in `AllToolsets`, beyond the pinned copy: MVVMToolset, LiveCodingToolset, DataflowAgent, PCGToolset (the 5.8
toolset moved to the UE6 registry), WidgetFinder, SlateDebugger (it replaces NavigationLoggerToolSet) and
WidgetStaticAnalysisToolset. NavMeshToolset matches UE6 except for two lines in NavMeshToolsetResolver.cpp that read
FrozenCount and GetLinkData, as 5.9 does not take UE6's newer navigation behaviour.

Not in this release: SemanticSearchToolset and UMGToolSet. UMGToolSet's tools now live in UMGEditor:
`UWidgetBlueprintEditorSubsystem` and `UUMGDebuggerSubsystem` register their own toolsets.
