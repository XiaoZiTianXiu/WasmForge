// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BakingAnimationKeySettings.h"
#include "Filters/CurveEditorSmartReduceFilter.h"
#include "Misc/AutomationTest.h"
#include "Sequencer/AnimLayers/AnimLayers.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"
#include "Transform/TransformConstraint.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerNoSequencerTest,
	"AI.ControlRigEditorSequencer.Errors.NoSequencer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerNoSequencerTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	const UE::ControlRigEditor::Tests::FRestoreOpenSequence RestoreOpenSequence;
	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
	if (GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName))
	{
		GLevelEditorModeTools().DeactivateMode(FControlRigEditMode::ModeName);
	}
	if (!TestFalse(TEXT("No Sequencer is open"), ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer().IsValid()))
	{
		return false;
	}

	const TCHAR* NoSequencer = TEXT("No level sequence is open in Sequencer");
	auto ExpectNoSequencer = [this, NoSequencer](const TCHAR* Name, TFunctionRef<void()> Call)
	{
		TestTrue(FString::Printf(TEXT("%s raises without a Sequencer"), Name), HasError(CaptureScriptErrors(Call), NoSequencer));
	};
	ExpectNoSequencer(TEXT("BakeKeys"), []() { UControlRigSequencerEditorLibrary::BakeKeys(FFrameNumber(1), nullptr); });
	ExpectNoSequencer(TEXT("SmartReduceSection"), []() { UControlRigSequencerEditorLibrary::SmartReduceSection(nullptr, FSmartReduceParams()); });
	ExpectNoSequencer(TEXT("DeleteLinkedAnimTrack"), []() { UControlRigSequencerEditorLibrary::DeleteLinkedAnimTrack(FMovieSceneBindingProxy()); });
	ExpectNoSequencer(TEXT("GetLinkedAnimTrack"), []() { UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(FMovieSceneBindingProxy()); });
	ExpectNoSequencer(TEXT("AddAutoBake"), []() { UControlRigSequencerEditorLibrary::AddAutoBake({}); });
	ExpectNoSequencer(TEXT("IsolateLinkedAnimTracksForAllBindings"), []() { UControlRigSequencerEditorLibrary::IsolateLinkedAnimTracksForAllBindings(true); });
	ExpectNoSequencer(TEXT("DeleteAnimLayer"), []() { UControlRigSequencerEditorLibrary::DeleteAnimLayer(1); });
	ExpectNoSequencer(TEXT("DuplicateAnimLayer"), []() { UControlRigSequencerEditorLibrary::DuplicateAnimLayer(1); });
	ExpectNoSequencer(TEXT("AddAnimLayerFromSelection"), []() { UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection(); });
	ExpectNoSequencer(TEXT("CreateAnimLayersFromSelectedTracks"), []() { UControlRigSequencerEditorLibrary::CreateAnimLayersFromSelectedTracks(false); });
	ExpectNoSequencer(TEXT("ReorderAnimLayers"), []() { UControlRigSequencerEditorLibrary::ReorderAnimLayers(1, 2); });
	ExpectNoSequencer(TEXT("MergeAnimLayersWithSettings"), []() { UControlRigSequencerEditorLibrary::MergeAnimLayersWithSettings({ 1, 2 }, FMergeAnimLayerSettings()); });
	ExpectNoSequencer(TEXT("GetAnimLayers"), []() { UControlRigSequencerEditorLibrary::GetAnimLayers(false); });
	ExpectNoSequencer(TEXT("GetSelectionSets"), []() { UControlRigSequencerEditorLibrary::GetSelectionSets(false); });
	ExpectNoSequencer(TEXT("BakeConstraintsWithSettings"), []()
	{
		UControlRigSequencerEditorLibrary::BakeConstraintsWithSettings(GEditor->GetEditorWorldContext().World(), {}, FBakingAnimationKeySettings());
	});
	ExpectNoSequencer(TEXT("AddAutoBakeWithAnimSequences"), []() { UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences({}, {}); });
	ExpectNoSequencer(TEXT("SetAnimLayerKey"), []() { UControlRigSequencerEditorLibrary::SetAnimLayerKey(0); });
	ExpectNoSequencer(TEXT("SetAnimLayerPassthroughKey"), []() { UControlRigSequencerEditorLibrary::SetAnimLayerPassthroughKey(0); });
	ExpectNoSequencer(TEXT("AdjustmentBlendAnimLayer"), []() { UControlRigSequencerEditorLibrary::AdjustmentBlendAnimLayer(0); });
	ExpectNoSequencer(TEXT("GetAnimLayerProperties"), []() { UControlRigSequencerEditorLibrary::GetAnimLayerProperties(0); });
	ExpectNoSequencer(TEXT("SetAnimLayerProperties"), []() { UControlRigSequencerEditorLibrary::SetAnimLayerProperties(0, FControlRigAnimLayerProperties()); });
	ExpectNoSequencer(TEXT("AddSelectedToAnimLayer"), []() { UControlRigSequencerEditorLibrary::AddSelectedToAnimLayer(0); });
	ExpectNoSequencer(TEXT("RemoveSelectedFromAnimLayer"), []() { UControlRigSequencerEditorLibrary::RemoveSelectedFromAnimLayer(0); });
	ExpectNoSequencer(TEXT("SelectAnimLayerObjects"), []() { UControlRigSequencerEditorLibrary::SelectAnimLayerObjects(0); });
	ExpectNoSequencer(TEXT("SelectAnimLayerWeightChannel"), []() { UControlRigSequencerEditorLibrary::SelectAnimLayerWeightChannel(0); });
	ExpectNoSequencer(TEXT("GetSelectionSetInfos"), []() { UControlRigSequencerEditorLibrary::GetSelectionSetInfos(); });
	ExpectNoSequencer(TEXT("CreateSelectionSetFromSelection"), []() { UControlRigSequencerEditorLibrary::CreateSelectionSetFromSelection(); });
	ExpectNoSequencer(TEXT("CreateMirroredSelectionSet"), []() { UControlRigSequencerEditorLibrary::CreateMirroredSelectionSet(FGuid()); });
	ExpectNoSequencer(TEXT("AddSelectionToSelectionSet"), []() { UControlRigSequencerEditorLibrary::AddSelectionToSelectionSet(FGuid()); });
	ExpectNoSequencer(TEXT("RemoveSelectionFromSelectionSet"), []() { UControlRigSequencerEditorLibrary::RemoveSelectionFromSelectionSet(FGuid()); });
	ExpectNoSequencer(TEXT("SetSelectionSetProperties"), []() { UControlRigSequencerEditorLibrary::SetSelectionSetProperties(FGuid(), FControlRigSelectionSetProperties()); });
	ExpectNoSequencer(TEXT("DeleteSelectionSet"), []() { UControlRigSequencerEditorLibrary::DeleteSelectionSet(FGuid()); });
	ExpectNoSequencer(TEXT("DeleteAllSelectionSets"), []() { UControlRigSequencerEditorLibrary::DeleteAllSelectionSets(); });
	ExpectNoSequencer(TEXT("SelectSelectionSet"), []() { UControlRigSequencerEditorLibrary::SelectSelectionSet(FGuid()); });
	ExpectNoSequencer(TEXT("SetSelectionSetVisibility"), []()
	{
		UControlRigSequencerEditorLibrary::SetSelectionSetVisibility(FGuid(), EControlRigSelectionSetVisibility::Show);
	});
	ExpectNoSequencer(TEXT("KeySelectionSet"), []() { UControlRigSequencerEditorLibrary::KeySelectionSet(FGuid()); });
	ExpectNoSequencer(TEXT("ExportSelectionSetsToJson"), []() { UControlRigSequencerEditorLibrary::ExportSelectionSetsToJson(); });
	ExpectNoSequencer(TEXT("ImportSelectionSetsFromJson"), []() { UControlRigSequencerEditorLibrary::ImportSelectionSetsFromJson(TEXT("{}")); });
	ExpectNoSequencer(TEXT("GetSelectionSetActors"), []() { UControlRigSequencerEditorLibrary::GetSelectionSetActors(); });
	ExpectNoSequencer(TEXT("SetSelectionSetActorActive"), []() { UControlRigSequencerEditorLibrary::SetSelectionSetActorActive(nullptr, true); });
	ExpectNoSequencer(TEXT("SetSelectionSetsUseViewportSelection"), []() { UControlRigSequencerEditorLibrary::SetSelectionSetsUseViewportSelection(true); });
	ExpectNoSequencer(TEXT("ShowAllSelectionSetActorControls"), []() { UControlRigSequencerEditorLibrary::ShowAllSelectionSetActorControls(nullptr); });

	const TCHAR* NoAnimationMode = TEXT("Animation Mode is not active");
	auto ExpectNoAnimationMode = [this, NoAnimationMode](const TCHAR* Name, TFunctionRef<void()> Call)
	{
		TestTrue(FString::Printf(TEXT("%s raises outside Animation Mode"), Name), IsSingleError(CaptureScriptErrors(Call), NoAnimationMode));
	};
	ExpectNoAnimationMode(TEXT("GetVisibleControlRigs"), []() { UControlRigSequencerEditorLibrary::GetVisibleControlRigs(); });
	ExpectNoAnimationMode(TEXT("ClearSelection"), []() { UControlRigSequencerEditorLibrary::ClearSelection(); });
	ExpectNoAnimationMode(TEXT("FrameSelection"), []() { UControlRigSequencerEditorLibrary::FrameSelection(); });
	ExpectNoAnimationMode(TEXT("SelectMirroredControls"), []() { UControlRigSequencerEditorLibrary::SelectMirroredControls(); });
	ExpectNoAnimationMode(TEXT("AddMirroredControlsToSelection"), []() { UControlRigSequencerEditorLibrary::AddMirroredControlsToSelection(); });
	ExpectNoAnimationMode(TEXT("MirrorSelectedControls"), []() { UControlRigSequencerEditorLibrary::MirrorSelectedControls(); });
	ExpectNoAnimationMode(TEXT("MirrorUnselectedControls"), []() { UControlRigSequencerEditorLibrary::MirrorUnselectedControls(); });
	ExpectNoAnimationMode(TEXT("ZeroTransforms"), []() { UControlRigSequencerEditorLibrary::ZeroTransforms(true, false); });
	ExpectNoAnimationMode(TEXT("InvertInputPose"), []() { UControlRigSequencerEditorLibrary::InvertInputPose(true, false); });
	ExpectNoAnimationMode(TEXT("OpenPoseLibraryTab"), []() { UControlRigSequencerEditorLibrary::OpenPoseLibraryTab(); });
	ExpectNoAnimationMode(TEXT("ClosePoseLibraryTab"), []() { UControlRigSequencerEditorLibrary::ClosePoseLibraryTab(); });
	ExpectNoAnimationMode(TEXT("SaveControlRigPoseToClipboard"), []() { UControlRigSequencerEditorLibrary::SaveControlRigPoseToClipboard(false); });
	ExpectNoAnimationMode(TEXT("HasControlRigPoseInClipboard"), []() { UControlRigSequencerEditorLibrary::HasControlRigPoseInClipboard(); });
	ExpectNoAnimationMode(TEXT("PasteControlRigPoseFromClipboard"), []() { UControlRigSequencerEditorLibrary::PasteControlRigPoseFromClipboard(false); });
	ExpectNoAnimationMode(TEXT("SelectControlRigPoseClipboardControls"), []() { UControlRigSequencerEditorLibrary::SelectControlRigPoseClipboardControls(false); });
	ExpectNoAnimationMode(TEXT("HasControlRigWorldPoseInClipboard"), []() { UControlRigSequencerEditorLibrary::HasControlRigWorldPoseInClipboard(); });
	ExpectNoAnimationMode(TEXT("PasteControlRigWorldPoseFromClipboard"), []() { UControlRigSequencerEditorLibrary::PasteControlRigWorldPoseFromClipboard(false); });
	ExpectNoAnimationMode(TEXT("SelectAllControlRigControls"), []() { UControlRigSequencerEditorLibrary::SelectAllControlRigControls(); });
	ExpectNoAnimationMode(TEXT("SetAnimationModeToolOpen"), []()
	{
		UControlRigSequencerEditorLibrary::SetAnimationModeToolOpen(EControlRigAnimationModeTool::PoseLibrary, true);
	});
	ExpectNoAnimationMode(TEXT("IsAnimationModeToolOpen"), []()
	{
		UControlRigSequencerEditorLibrary::IsAnimationModeToolOpen(EControlRigAnimationModeTool::PoseLibrary);
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerArgumentsTest,
	"AI.ControlRigEditorSequencer.Errors.Arguments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerArgumentsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	const FRestoreOpenSequence RestoreOpenSequence;
	auto Expect = [this](const TCHAR* Name, const TCHAR* Text, TFunctionRef<void()> Call)
	{
		const TArray<FString> Errors = CaptureScriptErrors(Call);
		TestTrue(FString::Printf(TEXT("%s raises '%s'"), Name, Text), IsSingleError(Errors, Text));
	};

	Expect(TEXT("GetControlRigs"), TEXT("GetControlRigs: The level sequence is null"),
		[]() { UControlRigSequencerEditorLibrary::GetControlRigs(nullptr); });
	Expect(TEXT("FindOrCreateControlRigTrackFromReference"), TEXT("FindOrCreateControlRigTrackFromReference: The Control Rig reference is not a valid"),
		[]() { UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrackFromReference(nullptr, nullptr, FControlRigAssetStrongReference(), FMovieSceneBindingProxy()); });
	Expect(TEXT("SetControlRigPriorityOrder"), TEXT("SetControlRigPriorityOrder: The track is null"),
		[]() { UControlRigSequencerEditorLibrary::SetControlRigPriorityOrder(nullptr, 1); });
	Expect(TEXT("GetControlRigPriorityOrder"), TEXT("GetControlRigPriorityOrder: The track is null"),
		[]() { UControlRigSequencerEditorLibrary::GetControlRigPriorityOrder(nullptr); });
	Expect(TEXT("GetControlsMask"), TEXT("GetControlsMask: The section is null"),
		[]() { UControlRigSequencerEditorLibrary::GetControlsMask(nullptr, NAME_None); });
	Expect(TEXT("SetControlsMask"), TEXT("SetControlsMask: The section is null"),
		[]() { UControlRigSequencerEditorLibrary::SetControlsMask(nullptr, {}, true); });
	Expect(TEXT("ShowAllControls"), TEXT("ShowAllControls: The section is not a Control Rig section"),
		[]() { UControlRigSequencerEditorLibrary::ShowAllControls(nullptr); });
	Expect(TEXT("IsFKControlRig"), TEXT("IsFKControlRig: The Control Rig is null"),
		[]() { UControlRigSequencerEditorLibrary::IsFKControlRig(nullptr); });
	Expect(TEXT("IsLayeredControlRig"), TEXT("IsLayeredControlRig: The Control Rig is null"),
		[]() { UControlRigSequencerEditorLibrary::IsLayeredControlRig(nullptr); });
	Expect(TEXT("GetFKControlRigApplyMode"), TEXT("GetFKControlRigApplyMode: The Control Rig is null"),
		[]() { UControlRigSequencerEditorLibrary::GetFKControlRigApplyMode(nullptr); });
	Expect(TEXT("SetControlRigLayeredMode"), TEXT("SetControlRigLayeredMode: The track is null"),
		[]() { UControlRigSequencerEditorLibrary::SetControlRigLayeredMode(nullptr, true); });
	Expect(TEXT("RecreateControlRigWithNewSettings"), TEXT("RecreateControlRigWithNewSettings: The track is null"),
		[]() { UControlRigSequencerEditorLibrary::RecreateControlRigWithNewSettings(nullptr, {}); });
	Expect(TEXT("ReplaceControlRig"), TEXT("ReplaceControlRig: The Control Rig and the track must not be null"),
		[]() { UControlRigSequencerEditorLibrary::ReplaceControlRig(nullptr, nullptr); });
	Expect(TEXT("ReplaceControlRigFromReference"), TEXT("ReplaceControlRigFromReference: The track is null"),
		[]() { UControlRigSequencerEditorLibrary::ReplaceControlRigFromReference(nullptr, FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass()))); });
	Expect(TEXT("DeleteTimeWarp"), TEXT("DeleteTimeWarp: The section is null"),
		[]() { UControlRigSequencerEditorLibrary::DeleteTimeWarp(nullptr); });
	Expect(TEXT("GetConstraintsForHandle"), TEXT("GetConstraintsForHandle: The world is null"),
		[]() { UControlRigSequencerEditorLibrary::GetConstraintsForHandle(nullptr, nullptr); });
	Expect(TEXT("AddConstraint"), TEXT("AddConstraint: The world is null"),
		[]() { UControlRigSequencerEditorLibrary::AddConstraint(nullptr, ETransformConstraintType::Parent, nullptr, nullptr, false); });
	Expect(TEXT("AddConstraintBetween"), TEXT("AddConstraintBetween: The world is null"),
		[]() { UControlRigSequencerEditorLibrary::AddConstraintBetween(nullptr, ETransformConstraintType::Parent, nullptr, NAME_None, nullptr, NAME_None, true); });
	Expect(TEXT("AddConstraintBetween"), TEXT("AddConstraintBetween: The child object is null"), []()
	{
		UControlRigSequencerEditorLibrary::AddConstraintBetween(GEditor->GetEditorWorldContext().World(), ETransformConstraintType::Parent, nullptr, NAME_None, nullptr, NAME_None, true);
	});
	Expect(TEXT("GetConstraintsForObject"), TEXT("GetConstraintsForObject: The world is null"),
		[]() { UControlRigSequencerEditorLibrary::GetConstraintsForObject(nullptr, nullptr, NAME_None); });
	Expect(TEXT("Compensate"), TEXT("Compensate: No level sequence is open in Sequencer"),
		[]() { ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence(); UControlRigSequencerEditorLibrary::Compensate(nullptr, FFrameNumber(0)); });
	Expect(TEXT("ImportFBXToControlRigTrack"), TEXT("ImportFBXToControlRigTrack: The level sequence is null"),
		[]() { UControlRigSequencerEditorLibrary::ImportFBXToControlRigTrack(nullptr, nullptr, nullptr, nullptr, {}, nullptr, FString()); });
	Expect(TEXT("ExportFBXFromControlRigSection"), TEXT("ExportFBXFromControlRigSection: The level sequence is null"),
		[]() { UControlRigSequencerEditorLibrary::ExportFBXFromControlRigSection(nullptr, nullptr, nullptr); });
	Expect(TEXT("GetSpaceChannel"), TEXT("GetSpaceChannel: The level sequence is null"),
		[]() { UControlRigSequencerEditorLibrary::GetSpaceChannel(nullptr, nullptr, NAME_None, false); });
	Expect(TEXT("RenameControlRigControlChannels"), TEXT("RenameControlRigControlChannels: The level sequence and Control Rig must not be null"),
		[]() { UControlRigSequencerEditorLibrary::RenameControlRigControlChannels(nullptr, nullptr, {}, {}); });
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
