// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"
#include "Tests/ControlRigEditorSequencerTestPermissionProvider.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Set.h"
#include "Misc/AutomationTest.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Class.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::ControlRigEditor::Tests
{
	// Functions exposed to MCP as read-only tools.
	static const TSet<FName>& GetSequencerEditorLibraryReadTools()
	{
		static const TSet<FName> ReadNames = {
			"GetVisibleControlRigs", "GetControlRigs", "GetLinkedAnimTrack", "GetConstraintKeys", "GetConstraintsForHandle",
			"GetActorWorldTransform", "GetActorWorldTransforms", "GetSkeletalMeshComponentWorldTransform", "GetSkeletalMeshComponentWorldTransforms",
			"GetControlValues", "BatchGetControlTransforms", "GetControlRigWorldTransform", "GetControlRigWorldTransforms",
			"GetLocalControlRigFloat", "GetLocalControlRigFloats", "GetLocalControlRigBool", "GetLocalControlRigBools",
			"GetLocalControlRigInt", "GetLocalControlRigInts", "GetLocalControlRigVector2D", "GetLocalControlRigVector2Ds",
			"GetLocalControlRigPosition", "GetLocalControlRigPositions", "GetLocalControlRigRotator", "GetLocalControlRigRotators",
			"GetLocalControlRigScale", "GetLocalControlRigScales", "GetLocalControlRigEulerTransform", "GetLocalControlRigEulerTransforms",
			"GetLocalControlRigTransformNoScale", "GetLocalControlRigTransformNoScales", "GetLocalControlRigTransform", "GetLocalControlRigTransforms",
			"GetDefaultParentKey", "GetWorldSpaceReferenceKey", "GetControlsMask", "GetControlRigPriorityOrder",
			"IsFKControlRig", "IsLayeredControlRig", "GetFKControlRigApplyMode", "GetAnimLayerIndex",
			"MakeControlRigReference", "FindControlRigTracks", "GetControlRigControls", "GetSelectedControlRigControls",
			"GetActorWorldTransformsAsync", "GetSkeletalMeshComponentWorldTransformsAsync", "GetControlRigWorldTransformsAsync",
			"GetControlValuesAsync", "BatchGetControlTransformsAsync", "GetAnimationModeSettings", "GetControlRigSectionTransformMask",
			"GetConstraintsForObject", "GetAnimLayerProperties", "GetControlRigSpaceKeys", "GetControlRigAvailableSpaces", "GetControlRigRotationOrder", "GetSelectionSetInfos", "ExportSelectionSetsToJson", "GetSelectionSetActors",
			"HasControlRigPoseInClipboard", "GetControlRigPoseAssetControls", "GetControlRigControlsVisible", "IsAnimationModeToolOpen", "GetControlRigOverrides", "GetFKControlRigActiveControls",
			"GetLinkedAnimSequences", "GetConstraintEvaluationOrder", "HasControlRigWorldPoseInClipboard"
		};
		return ReadNames;
	}

	// Python-only functions exposed to MCP; they add no Blueprint surface.
	static const TSet<FName>& GetSequencerEditorLibraryPythonOnlyTools()
	{
		static const TSet<FName> Names = {
			"SmartReduceSection", "BakeConstraintsWithSettings", "MakeControlRigReference", "FindControlRigTracks", "GetControlRigControls", "GetSelectedControlRigControls", "SelectControlRigControls",
			"RebakeLinkedAnimSequencesAsync", "SetActorWorldTransformsAsync", "TransformControlsAboutPivotAsync",
			"BakeToControlRigFromReferenceAsync", "LoadAnimSequenceIntoControlRigSectionWithRangeAsync", "BakeControlRigSpaceAsync", "BakeConstraintsWithSettingsAsync",
			"CollapseControlRigAnimLayersWithSettingsAsync", "MergeAnimLayersWithSettingsAsync", "SnapControlRigAsync", "ExportAnimSequenceFromSequencerAsync",
			"ImportFBXToControlRigTrackAsync", "ExportFBXFromControlRigSectionAsync", "GetActorWorldTransformsAsync", "GetSkeletalMeshComponentWorldTransformsAsync",
			"GetControlRigWorldTransformsAsync", "GetControlValuesAsync", "BatchGetControlTransformsAsync", "GetAnimationModeSettings", "SetAnimationModeSettings", "TransformControlsAboutPivot",
			"GetControlRigSectionTransformMask", "SetControlRigSectionTransformMask", "KeyControlRigSectionZeroValue", "KeyControlRigSectionWeight",
			"SetAnimLayerKey", "SetAnimLayerPassthroughKey", "AdjustmentBlendAnimLayer", "AddConstraintBetween", "GetConstraintsForObject",
			"GetAnimLayerProperties", "SetAnimLayerProperties", "AddSelectedToAnimLayer", "RemoveSelectedFromAnimLayer", "SelectAnimLayerObjects", "SelectAnimLayerWeightChannel",
			"RemoveConstraint", "GetControlRigSpaceKeys", "GetControlRigAvailableSpaces", "AddControlRigAvailableSpace", "RemoveControlRigAvailableSpace",
			"SetControlRigAvailableSpacesOrder", "GetControlRigRotationOrder", "SetControlRigRotationOrderOverride", "ClearControlRigRotationOrderOverride",
			"SpaceCompensateAll", "GetSelectionSetInfos", "CreateSelectionSetFromSelection", "CreateMirroredSelectionSet", "AddSelectionToSelectionSet",
			"RemoveSelectionFromSelectionSet", "SetSelectionSetProperties", "DeleteSelectionSet", "DeleteAllSelectionSets", "SelectSelectionSet", "SetSelectionSetVisibility",
			"KeySelectionSet", "ExportSelectionSetsToJson", "ImportSelectionSetsFromJson", "GetSelectionSetActors", "SetSelectionSetActorActive",
			"SetSelectionSetsUseViewportSelection", "ShowAllSelectionSetActorControls", "SaveControlRigPoseToClipboard", "HasControlRigPoseInClipboard",
			"PasteControlRigPoseFromClipboard", "SelectControlRigPoseClipboardControls", "SelectAllControlRigControls", "CreateControlRigPoseAsset", "CreateLinkedAnimSequence",
			"UpdateControlRigPoseAsset", "PasteControlRigPoseAsset", "BlendControlRigPoseAsset", "SelectControlRigPoseAssetControls", "GetControlRigPoseAssetControls",
			"RenameControlRigPoseAssetControl", "GetControlRigControlsVisible", "SetControlRigControlsVisible", "SetAnimationModeToolOpen", "IsAnimationModeToolOpen",
			"SetActorWorldTransform", "SetActorWorldTransforms", "GetControlRigOverrides", "SetControlRigOverride", "RemoveControlRigOverride",
			"DeleteControlRigControlKeys", "ResetControlRigControlsToDefault", "GetFKControlRigActiveControls", "SetFKControlRigControlsActive",
			"GetLinkedAnimSequences", "SetLinkedAnimSequenceSettings", "UnlinkAnimSequence", "RebakeLinkedAnimSequences", "ReplaceControlRigFromReference",
			"GetConstraintEvaluationOrder", "MoveConstraintToIndex", "BakeInvertedPose", "BakeInvertedPoseAsync", "BakePoseAsset",
			"HasControlRigWorldPoseInClipboard", "PasteControlRigWorldPoseFromClipboard"
		};
		return Names;
	}

	// Script functions intentionally not exposed to MCP: deprecated, interactive state, or output-only reference parameters.
	static const TSet<FName>& GetSequencerEditorLibraryUnexposedFunctions()
	{
		static const TSet<FName> Names = {
			"FindOrCreateControlRigTrack", "LoadAnimSequenceIntoControlRigSection", "BakeToControlRig", "MergeAnimLayers",
			"SetInteraction", "SmartReduce", "BakeConstraints"
		};
		return Names;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAIToolsSurfaceTest,
	"AI.ControlRigEditorSequencer.AITools.Surface",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAIToolsSurfaceTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	const UClass* LibraryClass = UControlRigSequencerEditorLibrary::StaticClass();
	TestTrue(TEXT("Library is a toolset provider"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));

	const TSet<FName>& ReadNames = GetSequencerEditorLibraryReadTools();
	const TSet<FName>& UnexposedNames = GetSequencerEditorLibraryUnexposedFunctions();

	int32 ToolCount = 0;
	int32 ReadCount = 0;
	for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
	{
		const FName Name = Function->GetFName();
		const bool bScriptExposed = Function->HasAnyFunctionFlags(FUNC_BlueprintCallable) || Function->HasMetaData(TEXT("PythonCallable"));
		if (!bScriptExposed)
		{
			continue;
		}

		const bool bAICallable = Function->HasMetaData(TEXT("AICallable"));
		if (UnexposedNames.Contains(Name))
		{
			TestFalse(FString::Printf(TEXT("%s is not an AI tool"), *Name.ToString()), bAICallable);
			continue;
		}

		if (!TestTrue(FString::Printf(TEXT("%s is an AI tool"), *Name.ToString()), bAICallable))
		{
			continue;
		}

		++ToolCount;
		TestTrue(FString::Printf(TEXT("%s uses static dispatch"), *Name.ToString()), Function->HasAnyFunctionFlags(FUNC_Static));
		if (GetSequencerEditorLibraryPythonOnlyTools().Contains(Name))
		{
			TestTrue(FString::Printf(TEXT("%s is Python callable"), *Name.ToString()), Function->HasMetaData(TEXT("PythonCallable")));
			TestFalse(FString::Printf(TEXT("%s adds no Blueprint surface"), *Name.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
		else
		{
			TestTrue(FString::Printf(TEXT("%s keeps its Blueprint signature"), *Name.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}

		const bool bRead = ReadNames.Contains(Name);
		ReadCount += bRead ? 1 : 0;
		TestEqual(FString::Printf(TEXT("%s access mode"), *Name.ToString()), Function->GetMetaData(TEXT("AIAccessMode")),
			bRead ? FString(TEXT("Read")) : FString(TEXT("Write")));
	}

	TestEqual(TEXT("Every read tool exists"), ReadCount, ReadNames.Num());
	TestEqual(TEXT("AI tool count"), ToolCount, 238);

	for (const FName& Name : UnexposedNames)
	{
		TestNotNull(FString::Printf(TEXT("%s exists"), *Name.ToString()), LibraryClass->FindFunctionByName(Name));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAIToolsToHideTest,
	"AI.ControlRigEditorSequencer.AITools.ToolsToHide",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAIToolsToHideTest::RunTest(const FString& Parameters)
{
	UControlRigSequencerEditorLibrary* Library = GetMutableDefault<UControlRigSequencerEditorLibrary>();

	TStrongObjectPtr<UControlRigEditorSequencerTestPermissionProvider> Provider(NewObject<UControlRigEditorSequencerTestPermissionProvider>());
	const TScriptInterface<IToolsetPermissionProvider> ProviderInterface(Provider.Get());
	TestTrue(TEXT("An unrestricted host sees every tool"), IToolsetProvider::Execute_GetToolsToHide(Library, ProviderInterface).IsEmpty());

	Provider->bRestricted = true;
	const TArray<FName> Hidden = IToolsetProvider::Execute_GetToolsToHide(Library, ProviderInterface);
	TestEqual(TEXT("A restricted host hides the FBX export tools"), Hidden.Num(), 2);
	for (const FName Name : { FName(TEXT("ExportFBXFromControlRigSection")), FName(TEXT("ExportFBXFromControlRigSectionAsync")) })
	{
		TestTrue(FString::Printf(TEXT("A restricted host hides %s"), *Name.ToString()), Hidden.Contains(Name));
		TestNotNull(FString::Printf(TEXT("%s names a library function"), *Name.ToString()), Library->FindFunction(Name));
	}
	for (const FName Name : { FName(TEXT("ImportFBXToControlRigTrack")), FName(TEXT("ImportFBXToControlRigTrackAsync")) })
	{
		TestFalse(FString::Printf(TEXT("A restricted host keeps %s"), *Name.ToString()), Hidden.Contains(Name));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
