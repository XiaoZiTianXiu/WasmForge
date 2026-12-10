// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Set.h"
#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorAIToolTests,
	"AI.Sequencer.LevelSequenceEditorTools.SelectedMethods",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorAIToolTests::RunTest(const FString& Parameters)
{
	const UClass* LibraryClass = ULevelSequenceEditorBlueprintLibrary::StaticClass();
	TestTrue(TEXT("Editor library is a toolset provider"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));

	const TSet<FName> ReadNames = {
		"GetFocusedLevelSequence", "GetSelectedTracks", "GetSelectedSections", "GetSelectedBindings",
		"GetSelectedFolders", "GetDirectlySelectedFolders", "GetTrackFilterNames", "IsTrackFilterActive", "GetTrackFilterText", "GetCurrentLevelSequence",
		"GetSubSequenceHierarchy", "GetPlaybackSpeed", "IsPlaying", "GetSelectedChannels",
		"IsLevelSequenceLocked", "IsCameraCutLockedToViewport", "GetGlobalPosition", "GetLoopMode",
		"GetSelectionRangeStart", "GetSelectionRangeEnd", "HasSelectionRange"
	};
	const TSet<FName> WriteNames = {
		"SelectTracks", "SelectSections", "SelectBindings", "SelectFolders", "EmptySelection", "SetTrackFilterActive", "SetTrackFilterText",
		"CreateLevelSequence", "SetPlaybackSpeed", "SelectChannels", "SetLockLevelSequence",
		"SetLoopMode", "SetSelectionRangeStart", "SetSelectionRangeEnd", "ClearSelectionRange"
	};
	int32 ToolCount = 0;
	for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
	{
		if (!Function->HasMetaData("AICallable"))
		{
			continue;
		}

		++ToolCount;
		const FName Name = Function->GetFName();
		TestTrue(TEXT("Only reviewed editor-state methods are selected"), ReadNames.Contains(Name) || WriteNames.Contains(Name));
		TestTrue(TEXT("Static native dispatch"), Function->HasAnyFunctionFlags(FUNC_Static));
		const bool bPythonOnly = Name == "CreateLevelSequence" || Name == "GetTrackFilterText" || Name == "SetTrackFilterText" || Name == "HasSelectionRange" || Name == "ClearSelectionRange";
		TestEqual(TEXT("Blueprint exposure is unchanged"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable), !bPythonOnly);
		if (bPythonOnly)
		{
			TestTrue(TEXT("New tool remains Python callable"), Function->HasMetaData("PythonCallable"));
		}
		TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"),
			ReadNames.Contains(Name) ? FString(TEXT("Read")) : FString(TEXT("Write")));
	}
	TestEqual(TEXT("Selected editor-state method count"), ToolCount, 36);
	for (const TCHAR* DeprecatedName : { TEXT("IsTrackFilterEnabled"), TEXT("SetTrackFilterEnabled") })
	{
		const UFunction* Deprecated = LibraryClass->FindFunctionByName(DeprecatedName);
		if (TestNotNull(FString::Printf(TEXT("%s exists"), DeprecatedName), Deprecated))
		{
			TestFalse(FString::Printf(TEXT("%s remains unselected"), DeprecatedName), Deprecated->HasMetaData("AICallable"));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorSubsystemAIToolTests,
	"AI.Sequencer.LevelSequenceEditorTools.SubsystemMethods",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorSubsystemAIToolTests::RunTest(const FString& Parameters)
{
	const UClass* SubsystemClass = ULevelSequenceEditorSubsystem::StaticClass();
	TestTrue(TEXT("Editor subsystem is a toolset provider"),
		SubsystemClass->ImplementsInterface(UToolsetProvider::StaticClass()));

	const IToolsetProvider* Provider = Cast<IToolsetProvider>(SubsystemClass->GetDefaultObject());
	if (!TestNotNull(TEXT("Native provider"), Provider))
	{
		return false;
	}
	TestTrue(TEXT("Uses live instance dispatch"), Provider->UsesInstanceDispatch());
	TestEqual(TEXT("Dispatches to the editor-owned subsystem"), Provider->ResolveToolDispatchTarget(),
		static_cast<UObject*>(GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>()));

	const TSet<FName> WriteNames = {
		"WaitForEvaluationAsync", "OpenLevelSequenceAsync", "CloseLevelSequenceAsync", "RefreshCurrentLevelSequenceAsync", "PlayAsync", "PauseAsync", "SetPlayheadFrameAsync", "ForceUpdateAsync", "RestorePreAnimatedStateAsync", "SetLockCameraCutToViewportAsync", "PlayToFrameAsync", "FocusLevelSequenceAsync", "FocusParentSequenceAsync",
		"AddActorsByName", "AddSpawnableFromInstance", "AddSpawnableFromClass", "BakeTransformWithSettings",
		"FixActorReferences", "AddActorsToBinding", "ReplaceBindingWithActors",
		"RemoveActorsFromBinding", "RemoveAllBindings", "RemoveInvalidBindings", "RebindComponent",
		"OpenCurveEditor", "CloseCurveEditor", "SelectCurveEditorKeys", "EmptyCurveEditorSelection", "ShowCurve", "SetPreviewLanguage", "ApplyCurveEditorFilter",
		"AddActors", "CreateCameraBinding", "ConvertToSpawnable", "ConvertToPossessable",
		"ConvertToCustomBinding", "ChangeActorTemplateClass", "SaveDefaultSpawnableState",
		"CopyBindingsToText", "CopyTracksToText", "CopySectionsToText", "CopyFoldersToText",
		"PasteBindingsFromText", "PasteTracksFromText", "PasteSectionsFromText", "PasteFoldersFromText",
		"SetNodesExpandedByPath", "ExpandAllOutlinerNodes", "SetOutlinerSelection", "SetNodeExpanded", "SetNodeMuted", "SetNodeSolo", "SetNodeDeactivated", "SetNodeLocked", "SetNodePinned",
		"SetPlaybackContext", "ResetPlaybackContext",
		"SetCurveEditorViewMode", "FrameAllCurves", "FrameCurveEditorSelection",
		"BufferCurves", "ApplyBufferedCurves", "SwapBufferedCurves",
		"PinCurve", "ExpandAllCurveEditorNodes", "CollapseAllCurveEditorNodes", "SortAllCurveEditorNodes",
		"SetNodeHidden", "SetNodeIsolated", "ShowAllNodes",
		"CreateNodeGroup", "DeleteNodeGroup", "SetNodeGroupName", "AddNodesToNodeGroup", "RemoveNodesFromNodeGroup", "RemoveNodePathsFromNodeGroup", "SetNodeGroupFilterEnabled",
		"SortAllNodes", "SortNodesByStartTime", "ReorderNodes",
		"OpenCinematicViewport", "CloseCinematicViewport", "SetFilmOverlay", "SetFilmOverlayFrameEnabled", "SetFilmOverlayTint", "SetFilmOverlayFrameTint", "SetSafeFrameSize", "SetLetterboxAspectRatio",
		"SetEmulatedNetworkMask", "SetEmulatedNetworkMaskAsync",
		"DiscardPreAnimatedState",
		"SetViewportSelectionLimited",
		"RefreshThumbnails"
	};
	const TSet<FName> ReadNames = {
		"GetBoundObjectsForBinding", "IsCurveEditorOpen", "GetCurveEditorChannelsWithSelectedKeys", "GetCurveEditorSelectedKeys", "IsCurveShown", "GetPreviewLanguage",
		"GetCustomBindingObjects", "GetCustomBindingsOfType", "GetCustomBindingType",
		"GetOutlinerNodes", "GetOutlinerPaths", "IsNodeExpandedByPath", "GetOutlinerTree", "GetOutlinerChildren", "GetSectionsForNodes", "GetOutlinerSelection", "GetNodeLabel", "IsNodeExpanded", "GetMutedNodes", "GetSoloedNodes", "GetDeactivatedNodes", "GetLockedNodes", "GetPinnedNodes",
		"GetPlaybackContextOptions", "GetPlaybackContext",
		"GetCurveEditorViewMode", "IsCurvePinned", "GetCurveEditorPinnedChannels",
		"GetNumBufferedCurves",
		"GetHiddenNodes", "IsNodeHidden", "GetIsolatedNodes", "IsNodeIsolated",
		"GetNodeGroups", "GetNodeGroupName", "GetNodeGroupNodes", "GetNodeGroupPaths", "IsNodeGroupFilterEnabled",
		"IsCinematicViewportOpen", "GetOpenCinematicViewports", "GetActiveCinematicViewport", "GetFilmOverlayNames", "GetFilmOverlay", "GetFilmOverlayFrameNames", "IsFilmOverlayFrameEnabled", "GetEnabledFilmOverlayFrames", "GetFilmOverlayTint", "GetFilmOverlayFrameTint", "GetSafeFrameSize", "GetLetterboxAspectRatio",
		"GetEmulatedNetworkMask",
		"IsViewportSelectionLimited"
	};
	const TSet<FName> OutlinerNames = {
		"GetOutlinerTree", "GetOutlinerChildren", "GetOutlinerNodes", "GetOutlinerPaths",
		"GetOutlinerSelection", "SetOutlinerSelection",
		"GetSectionsForNodes",
		"GetNodeLabel",
		"IsNodeExpanded", "SetNodeExpanded", "IsNodeExpandedByPath", "SetNodesExpandedByPath", "ExpandAllOutlinerNodes",
		"GetLockedNodes", "SetNodeLocked",
		"GetPinnedNodes", "SetNodePinned",
		"GetMutedNodes", "SetNodeMuted",
		"GetSoloedNodes", "SetNodeSolo",
		"GetDeactivatedNodes", "SetNodeDeactivated",
		"GetHiddenNodes", "IsNodeHidden", "SetNodeHidden", "ShowAllNodes",
		"GetIsolatedNodes", "IsNodeIsolated", "SetNodeIsolated",
		"CreateNodeGroup", "DeleteNodeGroup", "GetNodeGroups", "GetNodeGroupNodes", "GetNodeGroupPaths", "AddNodesToNodeGroup", "RemoveNodesFromNodeGroup", "RemoveNodePathsFromNodeGroup",
		"GetNodeGroupName", "SetNodeGroupName",
		"IsNodeGroupFilterEnabled", "SetNodeGroupFilterEnabled",
		"SortAllNodes", "SortNodesByStartTime", "ReorderNodes" };
	const TSet<FName> FilmOverlayNames = {
		"IsCinematicViewportOpen", "OpenCinematicViewport", "CloseCinematicViewport", "GetOpenCinematicViewports", "GetActiveCinematicViewport",
		"GetFilmOverlayNames", "GetFilmOverlayFrameNames",
		"GetFilmOverlay", "SetFilmOverlay",
		"IsFilmOverlayFrameEnabled", "SetFilmOverlayFrameEnabled", "GetEnabledFilmOverlayFrames",
		"GetFilmOverlayTint", "SetFilmOverlayTint",
		"GetFilmOverlayFrameTint", "SetFilmOverlayFrameTint",
		"GetSafeFrameSize", "SetSafeFrameSize",
		"GetLetterboxAspectRatio", "SetLetterboxAspectRatio"
	};
	int32 ToolCount = 0;
	for (TFieldIterator<UFunction> Function(SubsystemClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
	{
		if (!Function->HasMetaData("AICallable"))
		{
			continue;
		}
		++ToolCount;
		const FName Name = Function->GetFName();
		TestTrue(TEXT("Only reviewed live subsystem methods are exposed"),
			ReadNames.Contains(Name) || WriteNames.Contains(Name));
		TestFalse(TEXT("Live subsystem method remains non-static"), Function->HasAnyFunctionFlags(FUNC_Static));
		if (ReadNames.Contains(Name))
		{
			TestEqual(TEXT("Read access mode"), Function->GetMetaData("AIAccessMode"), FString(TEXT("Read")));
		}
		else
		{
			TestEqual(TEXT("Write access mode"), Function->GetMetaData("AIAccessMode"), FString(TEXT("Write")));
		}
		if (OutlinerNames.Contains(Name) || FilmOverlayNames.Contains(Name) || Name == "AddActorsByName" || Name == "GetBoundObjectsForBinding" || Name.ToString().EndsWith(TEXT("Async")) || Name == "OpenCurveEditor" || Name == "CloseCurveEditor" || Name == "IsCurveEditorOpen"
			|| Name == "GetCurveEditorChannelsWithSelectedKeys" || Name == "GetCurveEditorSelectedKeys" || Name == "SelectCurveEditorKeys"
			|| Name == "EmptyCurveEditorSelection" || Name == "ShowCurve" || Name == "IsCurveShown"
			|| Name == "SetPreviewLanguage" || Name == "GetPreviewLanguage"
			|| Name == "ApplyCurveEditorFilter"
			|| Name == "CreateCameraBinding"
			|| Name == "CopyBindingsToText" || Name == "CopyTracksToText"
			|| Name == "CopySectionsToText" || Name == "CopyFoldersToText"
			|| Name == "PasteBindingsFromText" || Name == "PasteTracksFromText"
			|| Name == "PasteSectionsFromText" || Name == "PasteFoldersFromText"
			|| Name == "GetPlaybackContextOptions" || Name == "GetPlaybackContext"
			|| Name == "SetPlaybackContext" || Name == "ResetPlaybackContext"
			|| Name == "SetCurveEditorViewMode" || Name == "GetCurveEditorViewMode" || Name == "FrameAllCurves" || Name == "FrameCurveEditorSelection"
			|| Name == "BufferCurves" || Name == "ApplyBufferedCurves" || Name == "SwapBufferedCurves" || Name == "GetNumBufferedCurves"
			|| Name == "PinCurve" || Name == "IsCurvePinned" || Name == "GetCurveEditorPinnedChannels"
			|| Name == "ExpandAllCurveEditorNodes" || Name == "CollapseAllCurveEditorNodes" || Name == "SortAllCurveEditorNodes"
			|| Name == "SetEmulatedNetworkMask" || Name == "GetEmulatedNetworkMask"
			|| Name == "DiscardPreAnimatedState"
			|| Name == "IsViewportSelectionLimited" || Name == "SetViewportSelectionLimited"
			|| Name == "RefreshThumbnails")
		{
			TestTrue(TEXT("Python-only tool has Python exposure"), Function->HasMetaData("PythonCallable"));
			TestFalse(TEXT("Python-only tool adds no Blueprint surface"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
		else
		{
			TestTrue(TEXT("Existing Blueprint signature remains callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
	}
	TestEqual(TEXT("Reviewed live subsystem method count"), ToolCount, ReadNames.Num() + WriteNames.Num());
	const UFunction* CreateCamera = SubsystemClass->FindFunctionByName("CreateCamera");
	if (TestNotNull(TEXT("CreateCamera exists"), CreateCamera))
	{
		TestFalse(TEXT("Blueprint camera API is not exposed with an output actor input"), CreateCamera->HasMetaData("AICallable"));
		TestTrue(TEXT("Existing Blueprint camera API remains callable"), CreateCamera->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}
	return true;
}

#endif
