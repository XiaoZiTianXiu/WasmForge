// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Channels/MovieSceneFloatChannel.h"
#include "Components/SkeletalMeshComponent.h"
#include "ConstraintsScripting.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditMode/ControlShapeActorHelper.h"
#include "Editor.h"
#include "ISequencer.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "Rigs/FKControlRig.h"
#include "Rigs/RigHierarchy.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"
#include "Tools/ControlRigPose.h"
#include "Transform/TransformConstraint.h"

#include <limits>

namespace UE::ControlRigEditor::Tests::AnimationMode
{
	bool IsNearlyEqual(const FTransform& InA, const FTransform& InB)
	{
		return InA.GetLocation().Equals(InB.GetLocation(), 0.1) && InA.GetRotation().Equals(InB.GetRotation(), 1.e-3) && InA.GetScale3D().Equals(InB.GetScale3D(), 1.e-3);
	}

	/** The active Animation Mode with the fixture's rig in it, activating the mode when needed. */
	FControlRigEditMode* EnsureAnimationMode(const FControlRigSequenceFixture& InFixture)
	{
		if (!GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName))
		{
			GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
		}
		FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		if (EditMode)
		{
			EditMode->AddControlRigObject(InFixture.ControlRig, ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer());
		}
		return EditMode;
	}

	void MovePlayhead(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		if (const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
		{
			const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
			Sequencer->SetGlobalTime(FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()));
		}
	}

	/** True when the control's first value channel has a key at a display-rate frame. */
	bool HasKeyAt(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InDisplayFrame)
	{
		const FChannelMapInfo* ChannelInfo = InFixture.Section->ControlChannelMap.Find(InControl);
		TArrayView<FMovieSceneFloatChannel*> Channels = InFixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		const FFrameNumber Tick = FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		return ChannelInfo && Channels.IsValidIndex(ChannelInfo->ChannelIndex) && Channels[ChannelInfo->ChannelIndex]->GetData().FindKey(Tick) != INDEX_NONE;
	}

	/** Sets a control's value on the rig without keying, and evaluates the rig. */
	void SetRigValue(UControlRig* InControlRig, FName InControl, const FTransform& InLocal)
	{
		FRigControlModifiedContext Context;
		Context.SetKey = EControlRigSetKey::Never;
		InControlRig->SetControlLocalTransform(InControl, InLocal, true, Context, false, true);
		InControlRig->Evaluate_AnyThread();
	}

	const FControlRigSelectionSetInfo* FindSet(const TArray<FControlRigSelectionSetInfo>& InSets, const FGuid& InId)
	{
		return InSets.FindByPredicate([&InId](const FControlRigSelectionSetInfo& Info) { return Info.Id == InId; });
	}

	/** Loads the Mannequin fixture; warns and returns false when the pair or the named controls are missing. */
	bool HasMannequinControls(FAutomationTestBase& InTest, const FControlRigSequenceFixture& InFixture, std::initializer_list<const TCHAR*> InControls)
	{
		for (const TCHAR* Control : InControls)
		{
			if (!InFixture.ControlRig->FindControl(Control))
			{
				InTest.AddWarning(FString::Printf(TEXT("The Mannequin rig has no %s; skipping"), Control));
				return false;
			}
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSelectionSetValuesTest,
	"AI.ControlRigEditorSequencer.SelectionSetValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSelectionSetValuesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimationMode;
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadMannequinMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("No Mannequin mesh and Control Rig pair loads; skipping"));
		return true;
	}
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Fixture is open with the Mannequin Control Rig track"), Fixture.IsValid())
		|| !HasMannequinControls(*this, Fixture, { TEXT("hand_l_fk_ctrl"), TEXT("lowerarm_l_fk_ctrl"), TEXT("hand_r_fk_ctrl"), TEXT("lowerarm_r_fk_ctrl"), TEXT("head_ctrl") }))
	{
		return Fixture.IsValid();
	}
	if (!TestNotNull(TEXT("Animation Mode is active"), EnsureAnimationMode(Fixture)))
	{
		return false;
	}
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName HandL(TEXT("hand_l_fk_ctrl")), LowerarmL(TEXT("lowerarm_l_fk_ctrl")), HandR(TEXT("hand_r_fk_ctrl")), LowerarmR(TEXT("lowerarm_r_fk_ctrl")), Head(TEXT("head_ctrl"));
	ON_SCOPE_EXIT
	{
		ControlRigEditMode::Shapes::ClearOutHidden(Fixture.ControlRig);
		GEditor->SelectNone(false, true);
	};

	// Before any set exists, set calls raise.
	if (!UControlRigSequencerEditorLibrary::GetSelectionSets(false))
	{
		const TArray<FString> NoSetsErrors = CaptureScriptErrors([]() { UControlRigSequencerEditorLibrary::DeleteSelectionSet(FGuid::NewGuid()); });
		TestTrue(TEXT("A set call with no selection sets raises"), IsSingleError(NoSetsErrors, TEXT("DeleteSelectionSet: The level sequence has no selection sets")));
	}
	else
	{
		AddInfo(TEXT("The level sequence already has selection sets; the no selection sets raise is not covered"));
	}

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, ControlRig, HandL, LowerarmL, HandR, LowerarmR, Head]()
	{
		UControlRigSequencerEditorLibrary::DeleteAllSelectionSets();

		// Create from the selection, then name, color and row.
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL, LowerarmL });
		const FGuid Arm = UControlRigSequencerEditorLibrary::CreateSelectionSetFromSelection();
		TArray<FControlRigSelectionSetInfo> Sets = UControlRigSequencerEditorLibrary::GetSelectionSetInfos();
		const FControlRigSelectionSetInfo* ArmInfo = FindSet(Sets, Arm);

		// The actor with a set is listed, and marked active.
		UControlRigSequencerEditorLibrary::SetSelectionSetsUseViewportSelection(false);
		UControlRigSequencerEditorLibrary::SetSelectionSetActorActive(Fixture.Actor.Get(), true);
		const FControlRigSelectionSetActors Actors = UControlRigSequencerEditorLibrary::GetSelectionSetActors();
		TestFalse(TEXT("Sets act on the actors marked active"), Actors.bUseViewportSelection);
		TestTrue(TEXT("The bound actor is listed"), Actors.AllActors.Contains(Fixture.Actor.Get()));
		TestTrue(TEXT("The bound actor is active"), Actors.ActiveActors.Contains(Fixture.Actor.Get()));
		if (!Actors.AllActors.Contains(Fixture.Actor.Get()))
		{
			AddInfo(FString::Printf(TEXT("Listed actors: %s"), *FString::JoinBy(Actors.AllActors, TEXT(", "), [](const TObjectPtr<AActor>& InActor) { return GetNameSafe(InActor); })));
		}
		TestTrue(TEXT("The new set holds the selected controls"), ArmInfo && ArmInfo->Members.Num() == 2 && ArmInfo->Members.Contains(HandL.ToString()) && ArmInfo->Members.Contains(LowerarmL.ToString()));
		FControlRigSelectionSetProperties Properties;
		Properties.Name = TEXT("Left Arm");
		Properties.Color = FLinearColor(0.2f, 0.6f, 1.0f);
		Properties.Row = 0;
		UControlRigSequencerEditorLibrary::SetSelectionSetProperties(Arm, Properties);
		Sets = UControlRigSequencerEditorLibrary::GetSelectionSetInfos();
		ArmInfo = FindSet(Sets, Arm);
		TestTrue(TEXT("The name reads back with spaces as underscores"), ArmInfo && ArmInfo->Properties.Name == TEXT("Left_Arm"));
		TestTrue(TEXT("The color reads back"), ArmInfo && ArmInfo->Properties.Color.Equals(Properties.Color));

		// Mirror makes the right side set.
		const FGuid MirrorArm = UControlRigSequencerEditorLibrary::CreateMirroredSelectionSet(Arm);
		Sets = UControlRigSequencerEditorLibrary::GetSelectionSetInfos();
		const FControlRigSelectionSetInfo* MirrorInfo = FindSet(Sets, MirrorArm);
		TestTrue(TEXT("The mirrored set holds the right side controls"), MirrorInfo && MirrorInfo->Members.Contains(HandR.ToString()) && MirrorInfo->Members.Contains(LowerarmR.ToString()));

		// Selecting a set selects its controls; mirror, add and toggle.
		UControlRigSequencerEditorLibrary::ClearSelection();
		TestTrue(TEXT("Selecting the set matches the active actor"), UControlRigSequencerEditorLibrary::SelectSelectionSet(Arm));
		TestTrue(TEXT("Selecting the set selects its controls"), ControlRig->IsControlSelected(HandL) && ControlRig->IsControlSelected(LowerarmL) && !ControlRig->IsControlSelected(HandR));
		UControlRigSequencerEditorLibrary::SelectSelectionSet(Arm, true);
		TestTrue(TEXT("Selecting the set's mirror replaces the selection with the right side"), ControlRig->IsControlSelected(HandR) && ControlRig->IsControlSelected(LowerarmR) && !ControlRig->IsControlSelected(HandL));
		UControlRigSequencerEditorLibrary::SelectSelectionSet(Arm, false, true);
		TestTrue(TEXT("Adding the set keeps the right side selected"), ControlRig->IsControlSelected(HandR) && ControlRig->IsControlSelected(HandL));
		UControlRigSequencerEditorLibrary::SelectSelectionSet(Arm, false, false, true);
		TestTrue(TEXT("Toggling the set deselects its controls"), !ControlRig->IsControlSelected(HandL) && !ControlRig->IsControlSelected(LowerarmL) && ControlRig->IsControlSelected(HandR));
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL, LowerarmL, Head });
		TestTrue(TEXT("Deselecting the set matches the active actor"), UControlRigSequencerEditorLibrary::SelectSelectionSet(Arm, false, false, false, false));
		TestTrue(TEXT("Deselecting the set deselects its controls"), !ControlRig->IsControlSelected(HandL) && !ControlRig->IsControlSelected(LowerarmL));

		// Add and remove selected controls.
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { Head });
		UControlRigSequencerEditorLibrary::AddSelectionToSelectionSet(Arm);
		TestTrue(TEXT("Adding the selection adds the head"), FindSet(UControlRigSequencerEditorLibrary::GetSelectionSetInfos(), Arm)->Members.Contains(Head.ToString()));
		UControlRigSequencerEditorLibrary::RemoveSelectionFromSelectionSet(Arm);
		TestFalse(TEXT("Removing the selection removes the head"), FindSet(UControlRigSequencerEditorLibrary::GetSelectionSetInfos(), Arm)->Members.Contains(Head.ToString()));

		// Moving the mirrored set to row 0 shifts the arm set down.
		Properties = FindSet(UControlRigSequencerEditorLibrary::GetSelectionSetInfos(), MirrorArm)->Properties;
		Properties.Row = 0;
		UControlRigSequencerEditorLibrary::SetSelectionSetProperties(MirrorArm, Properties);
		Sets = UControlRigSequencerEditorLibrary::GetSelectionSetInfos();
		TestTrue(TEXT("The sets are listed by row with the mirrored set first"), Sets.Num() == 2 && Sets[0].Id == MirrorArm && Sets[1].Id == Arm && Sets[1].Properties.Row == 1);

		// Keying keys the set's controls at the current time.
		MovePlayhead(Fixture, 5);
		TestTrue(TEXT("Keying the set keys something"), UControlRigSequencerEditorLibrary::KeySelectionSet(Arm));
		TestTrue(TEXT("Keying the set keys its controls at frame 5"), HasKeyAt(Fixture, HandL, 5) && HasKeyAt(Fixture, LowerarmL, 5));
		TestFalse(TEXT("Keying the set leaves the other controls"), HasKeyAt(Fixture, HandR, 5));

		// An inactive actor is skipped.
		TestTrue(TEXT("Deactivating the actor succeeds"), UControlRigSequencerEditorLibrary::SetSelectionSetActorActive(Fixture.Actor.Get(), false));
		TestFalse(TEXT("The deactivated actor is not active"), UControlRigSequencerEditorLibrary::GetSelectionSetActors().ActiveActors.Contains(Fixture.Actor.Get()));
		TestFalse(TEXT("Selecting the set matches no inactive actor"), UControlRigSequencerEditorLibrary::SelectSelectionSet(Arm));
		UControlRigSequencerEditorLibrary::SetSelectionSetActorActive(Fixture.Actor.Get(), true);

		// Visibility acts on the actors selected in the viewport.
		GEditor->SelectNone(false, true);
		GEditor->SelectActor(Fixture.Actor.Get(), true, true);

		// With viewport selection on, the actor selected in the viewport is active.
		UControlRigSequencerEditorLibrary::SetSelectionSetsUseViewportSelection(true);
		const FControlRigSelectionSetActors ViewportActors = UControlRigSequencerEditorLibrary::GetSelectionSetActors();
		TestTrue(TEXT("Sets act on the actors selected in the viewport"), ViewportActors.bUseViewportSelection);
		TestTrue(TEXT("The actor selected in the viewport is active"), ViewportActors.ActiveActors.Contains(Fixture.Actor.Get()));
		UControlRigSequencerEditorLibrary::SetSelectionSetsUseViewportSelection(false);
		UControlRigSequencerEditorLibrary::SetSelectionSetVisibility(Arm, EControlRigSelectionSetVisibility::Hide);
		const TSet<FString>* Hidden = ControlRigEditMode::Shapes::GetHiddenControlNames(ControlRig);
		TestTrue(TEXT("Hiding the set hides its controls"), Hidden && Hidden->Contains(HandL.ToString()) && Hidden->Contains(LowerarmL.ToString()) && !Hidden->Contains(Head.ToString()));
		UControlRigSequencerEditorLibrary::SetSelectionSetVisibility(Arm, EControlRigSelectionSetVisibility::Show);
		Hidden = ControlRigEditMode::Shapes::GetHiddenControlNames(ControlRig);
		TestTrue(TEXT("Showing the set shows its controls"), !Hidden || (!Hidden->Contains(HandL.ToString()) && !Hidden->Contains(LowerarmL.ToString())));
		UControlRigSequencerEditorLibrary::SetSelectionSetVisibility(Arm, EControlRigSelectionSetVisibility::Isolate);
		Hidden = ControlRigEditMode::Shapes::GetHiddenControlNames(ControlRig);
		TestTrue(TEXT("Isolating the set hides the other controls only"), Hidden && Hidden->Contains(Head.ToString()) && !Hidden->Contains(HandL.ToString()));
		UControlRigSequencerEditorLibrary::SetSelectionSetVisibility(Arm, EControlRigSelectionSetVisibility::ShowAll);
		Hidden = ControlRigEditMode::Shapes::GetHiddenControlNames(ControlRig);
		TestTrue(TEXT("Show All shows every control"), !Hidden || Hidden->IsEmpty());
		UControlRigSequencerEditorLibrary::SetSelectionSetVisibility(Arm, EControlRigSelectionSetVisibility::Hide);
		UControlRigSequencerEditorLibrary::ShowAllSelectionSetActorControls(Fixture.Actor.Get());
		Hidden = ControlRigEditMode::Shapes::GetHiddenControlNames(ControlRig);
		TestTrue(TEXT("The actor's Show All shows every control"), !Hidden || Hidden->IsEmpty());

		// Mirrored hide and show act on the mirrored controls.
		UControlRigSequencerEditorLibrary::SetSelectionSetVisibility(Arm, EControlRigSelectionSetVisibility::Hide, true);
		Hidden = ControlRigEditMode::Shapes::GetHiddenControlNames(ControlRig);
		TestTrue(TEXT("Hiding the set mirrored hides the right side controls"), Hidden && Hidden->Contains(HandR.ToString()) && Hidden->Contains(LowerarmR.ToString()));
		TestTrue(TEXT("Hiding the set mirrored leaves the set's own controls"), Hidden && !Hidden->Contains(HandL.ToString()) && !Hidden->Contains(LowerarmL.ToString()));
		UControlRigSequencerEditorLibrary::SetSelectionSetVisibility(Arm, EControlRigSelectionSetVisibility::Show, true);
		Hidden = ControlRigEditMode::Shapes::GetHiddenControlNames(ControlRig);
		TestTrue(TEXT("Showing the set mirrored shows the right side controls"), !Hidden || (!Hidden->Contains(HandR.ToString()) && !Hidden->Contains(LowerarmR.ToString())));

		// Export and import round trip the sets.
		const FString Json = UControlRigSequencerEditorLibrary::ExportSelectionSetsToJson();
		TestTrue(TEXT("Deleting every set succeeds"), UControlRigSequencerEditorLibrary::DeleteAllSelectionSets());
		TestEqual(TEXT("No sets are left"), UControlRigSequencerEditorLibrary::GetSelectionSetInfos().Num(), 0);
		const TArray<FGuid> Imported = UControlRigSequencerEditorLibrary::ImportSelectionSetsFromJson(Json);
		Sets = UControlRigSequencerEditorLibrary::GetSelectionSetInfos();
		TestEqual(TEXT("Importing adds both sets"), Imported.Num(), 2);
		const FControlRigSelectionSetInfo* ImportedArm = Sets.FindByPredicate([](const FControlRigSelectionSetInfo& Info) { return Info.Properties.Name == TEXT("Left_Arm"); });
		TestTrue(TEXT("The imported arm set keeps its members and color"), ImportedArm && ImportedArm->Members.Num() == 2 && ImportedArm->Properties.Color.Equals(FLinearColor(0.2f, 0.6f, 1.0f)));
		TestTrue(TEXT("Deleting a set succeeds"), ImportedArm && UControlRigSequencerEditorLibrary::DeleteSelectionSet(ImportedArm->Id));
		TestEqual(TEXT("One set is left"), UControlRigSequencerEditorLibrary::GetSelectionSetInfos().Num(), 1);
	});
	if (!TestEqual(TEXT("Selection set operations raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	const FGuid UnknownId = FGuid::NewGuid();
	Errors = CaptureScriptErrors([&UnknownId]() { UControlRigSequencerEditorLibrary::SelectSelectionSet(UnknownId); });
	TestTrue(TEXT("Selecting an unknown set raises"), IsSingleError(Errors, *FString::Printf(TEXT("No selection set has the id %s"), *UnknownId.ToString())));
	Errors = CaptureScriptErrors([&UnknownId]() { UControlRigSequencerEditorLibrary::SetSelectionSetProperties(UnknownId, FControlRigSelectionSetProperties()); });
	TestTrue(TEXT("Setting the properties of an unknown set raises"), IsSingleError(Errors, *FString::Printf(TEXT("Selection set '%s' does not exist"), *UnknownId.ToString())));
	const TArray<FControlRigSelectionSetInfo> Remaining = UControlRigSequencerEditorLibrary::GetSelectionSetInfos();
	if (Remaining.Num() == 1)
	{
		FControlRigSelectionSetProperties Invalid = Remaining[0].Properties;
		Invalid.Name = TEXT(" ");
		Invalid.Color = FLinearColor::Red;
		Errors = CaptureScriptErrors([&Remaining, &Invalid]() { UControlRigSequencerEditorLibrary::SetSelectionSetProperties(Remaining[0].Id, Invalid); });
		TestTrue(TEXT("An empty name raises"), IsSingleError(Errors, TEXT("The selection set name cannot be empty")));
		TestTrue(TEXT("A rejected change leaves the color"), UControlRigSequencerEditorLibrary::GetSelectionSetInfos()[0].Properties.Color.Equals(Remaining[0].Properties.Color));
		FControlRigSelectionSetProperties NegativeRow = Remaining[0].Properties;
		NegativeRow.Row = -1;
		Errors = CaptureScriptErrors([&Remaining, &NegativeRow]() { UControlRigSequencerEditorLibrary::SetSelectionSetProperties(Remaining[0].Id, NegativeRow); });
		TestTrue(TEXT("A negative row raises"), IsSingleError(Errors, TEXT("The row cannot be negative")));
	}
	const int32 NumSetsBefore = UControlRigSequencerEditorLibrary::GetSelectionSetInfos().Num();
	Errors = CaptureScriptErrors([]() { UControlRigSequencerEditorLibrary::ImportSelectionSetsFromJson(TEXT("not json")); });
	TestTrue(TEXT("Importing malformed JSON raises"), IsSingleError(Errors, TEXT("The string is not valid selection sets JSON")));
	TestEqual(TEXT("A failed import adds no sets"), UControlRigSequencerEditorLibrary::GetSelectionSetInfos().Num(), NumSetsBefore);

	Errors = CaptureScriptErrors([]() { UControlRigSequencerEditorLibrary::ShowAllSelectionSetActorControls(nullptr); });
	TestTrue(TEXT("Show All on a null actor raises"), IsSingleError(Errors, TEXT("The actor is null")));
	AActor* Unbound = Fixture.World->SpawnActor<ASkeletalMeshActor>();
	ON_SCOPE_EXIT
	{
		if (Unbound)
		{
			Fixture.World->DestroyActor(Unbound);
		}
	};
	Errors = CaptureScriptErrors([Unbound]() { UControlRigSequencerEditorLibrary::ShowAllSelectionSetActorControls(Unbound); });
	TestTrue(TEXT("Show All on an actor that is not bound raises"), IsSingleError(Errors, TEXT("is not bound in the focused level sequence")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerPosesTest,
	"AI.ControlRigEditorSequencer.Poses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerPosesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimationMode;
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadMannequinMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("No Mannequin mesh and Control Rig pair loads; skipping"));
		return true;
	}
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Fixture is open with the Mannequin Control Rig track"), Fixture.IsValid())
		|| !HasMannequinControls(*this, Fixture, { TEXT("hand_l_fk_ctrl"), TEXT("hand_r_fk_ctrl") }))
	{
		return Fixture.IsValid();
	}
	if (!TestNotNull(TEXT("Animation Mode is active"), EnsureAnimationMode(Fixture)))
	{
		return false;
	}
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName HandL(TEXT("hand_l_fk_ctrl")), HandR(TEXT("hand_r_fk_ctrl"));
	const FTransform PoseA(FRotator(10.0, 20.0, 30.0), FVector(3.0, -2.0, 1.0));
	const FTransform PoseC(FRotator(10.0, 20.0, 30.0), FVector(9.0, 4.0, -5.0));
	const FTransform PoseB(FRotator(-15.0, 5.0, 0.0), FVector(-1.0, 1.0, 2.0));
	const FString PosePath = FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString());

	// An empty clipboard raises on paste and select.
	if (!UControlRigSequencerEditorLibrary::HasControlRigPoseInClipboard())
	{
		const TArray<FString> EmptyClipboardErrors = CaptureScriptErrors([]()
		{
			UControlRigSequencerEditorLibrary::PasteControlRigPoseFromClipboard();
			UControlRigSequencerEditorLibrary::SelectControlRigPoseClipboardControls();
		});
		TestTrue(TEXT("Pasting and selecting an empty clipboard raise"), EmptyClipboardErrors.Num() == 2
			&& HasError(EmptyClipboardErrors, TEXT("PasteControlRigPoseFromClipboard: The pose clipboard is empty; save a pose first"))
			&& HasError(EmptyClipboardErrors, TEXT("SelectControlRigPoseClipboardControls: The pose clipboard is empty; save a pose first")));
	}
	else
	{
		AddInfo(TEXT("The pose clipboard already holds a pose; the empty clipboard raises are not covered"));
	}

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, ControlRig, HandL, HandR, &PoseA, &PoseB, &PoseC, &PosePath]()
	{
		// Clipboard: save the selected control, change it, paste it back.
		SetRigValue(ControlRig, HandL, PoseA);
		SetRigValue(ControlRig, HandR, PoseB);
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL });
		UControlRigSequencerEditorLibrary::SaveControlRigPoseToClipboard();
		TestTrue(TEXT("The clipboard holds a pose"), UControlRigSequencerEditorLibrary::HasControlRigPoseInClipboard());
		SetRigValue(ControlRig, HandL, PoseC);
		UControlRigSequencerEditorLibrary::PasteControlRigPoseFromClipboard();
		TestTrue(TEXT("Pasting the clipboard restores the saved value"), IsNearlyEqual(ControlRig->GetControlLocalTransform(HandL), PoseA));

		// Clipboard selection, plain and mirrored.
		UControlRigSequencerEditorLibrary::ClearSelection();
		UControlRigSequencerEditorLibrary::SelectControlRigPoseClipboardControls();
		TestTrue(TEXT("Selecting the clipboard pose selects its control"), ControlRig->IsControlSelected(HandL) && !ControlRig->IsControlSelected(HandR));
		UControlRigSequencerEditorLibrary::SelectControlRigPoseClipboardControls(true);
		TestTrue(TEXT("Selecting the mirrored clipboard pose selects the mirrored control"), ControlRig->IsControlSelected(HandR));

		// Mirrored paste from the clipboard and from a pose asset give the same value.
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandR });
		UControlRigSequencerEditorLibrary::PasteControlRigPoseFromClipboard(true);
		const FTransform ClipboardMirror = ControlRig->GetControlLocalTransform(HandR);
		TestFalse(TEXT("A mirrored paste changes the mirrored control"), IsNearlyEqual(ClipboardMirror, PoseB));

		// Mirroring the mirrored value back gives the original.
		UControlRigSequencerEditorLibrary::SaveControlRigPoseToClipboard();
		SetRigValue(ControlRig, HandL, PoseC);
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL });
		UControlRigSequencerEditorLibrary::PasteControlRigPoseFromClipboard(true);
		if (!TestTrue(TEXT("Mirroring the mirrored value back restores the original"), IsNearlyEqual(ControlRig->GetControlLocalTransform(HandL), PoseA)))
		{
			AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *PoseA.ToString(), *ControlRig->GetControlLocalTransform(HandL).ToString()));
		}
		SetRigValue(ControlRig, HandL, PoseA);

		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL });
		UControlRigPoseAsset* PoseAsset = UControlRigSequencerEditorLibrary::CreateControlRigPoseAsset(ControlRig, PosePath, TEXT("HandPose"));
		if (!TestNotNull(TEXT("Creating the pose asset succeeds"), PoseAsset))
		{
			return;
		}
		ON_SCOPE_EXIT
		{
			PoseAsset->ClearFlags(RF_Public | RF_Standalone);
			PoseAsset->GetPackage()->SetDirtyFlag(false);
		};
		TestTrue(TEXT("The pose asset holds the selected control"), UControlRigSequencerEditorLibrary::GetControlRigPoseAssetControls(PoseAsset) == TArray<FName>{ HandL });

		// Selecting the pose asset's controls, mirrored, and added to the selection.
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandR });
		UControlRigSequencerEditorLibrary::SelectControlRigPoseAssetControls(PoseAsset, ControlRig);
		TestTrue(TEXT("Selecting the pose asset's controls replaces the selection"), ControlRig->IsControlSelected(HandL) && !ControlRig->IsControlSelected(HandR));
		UControlRigSequencerEditorLibrary::SelectControlRigPoseAssetControls(PoseAsset, ControlRig, true);
		TestTrue(TEXT("Selecting the pose asset's mirrored controls selects the mirrored control"), ControlRig->IsControlSelected(HandR) && !ControlRig->IsControlSelected(HandL));
		UControlRigSequencerEditorLibrary::SelectControlRigPoseAssetControls(PoseAsset, ControlRig, false, false);
		TestTrue(TEXT("Selecting without clearing keeps the selection"), ControlRig->IsControlSelected(HandL) && ControlRig->IsControlSelected(HandR));
		SetRigValue(ControlRig, HandR, PoseB);
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandR });
		UControlRigSequencerEditorLibrary::PasteControlRigPoseAsset(PoseAsset, ControlRig, false, true);
		if (!TestTrue(TEXT("The pose asset's mirrored paste matches the clipboard's"), IsNearlyEqual(ControlRig->GetControlLocalTransform(HandR), ClipboardMirror)))
		{
			AddInfo(FString::Printf(TEXT("Clipboard %s, pose asset %s"), *ClipboardMirror.ToString(), *ControlRig->GetControlLocalTransform(HandR).ToString()));
		}

		// Pose asset paste, blend and update.
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL });
		SetRigValue(ControlRig, HandL, PoseC);
		UControlRigSequencerEditorLibrary::PasteControlRigPoseAsset(PoseAsset, ControlRig);
		TestTrue(TEXT("Pasting the pose asset restores its value"), IsNearlyEqual(ControlRig->GetControlLocalTransform(HandL), PoseA));
		SetRigValue(ControlRig, HandL, PoseC);
		UControlRigSequencerEditorLibrary::BlendControlRigPoseAsset(PoseAsset, ControlRig, 0.5f);
		const FVector Halfway = (PoseA.GetLocation() + PoseC.GetLocation()) * 0.5;
		if (!TestTrue(TEXT("Blending halfway toward the pose moves the location halfway"), ControlRig->GetControlLocalTransform(HandL).GetLocation().Equals(Halfway, 0.1)))
		{
			AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *Halfway.ToString(), *ControlRig->GetControlLocalTransform(HandL).GetLocation().ToString()));
		}

		// Additive paste and blend add the pose's value onto the current one.
		SetRigValue(ControlRig, HandL, PoseC);
		UControlRigSequencerEditorLibrary::PasteControlRigPoseAsset(PoseAsset, ControlRig, false, false, true);
		const FVector Added = PoseC.GetLocation() + PoseA.GetLocation();
		if (!TestTrue(TEXT("An additive paste adds the pose's location"), ControlRig->GetControlLocalTransform(HandL).GetLocation().Equals(Added, 0.1)))
		{
			AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *Added.ToString(), *ControlRig->GetControlLocalTransform(HandL).GetLocation().ToString()));
		}
		SetRigValue(ControlRig, HandL, PoseC);
		UControlRigSequencerEditorLibrary::BlendControlRigPoseAsset(PoseAsset, ControlRig, 0.5f, false, false, true);
		const FVector HalfAdded = PoseC.GetLocation() + PoseA.GetLocation() * 0.5;
		if (!TestTrue(TEXT("An additive half blend adds half the pose's location"), ControlRig->GetControlLocalTransform(HandL).GetLocation().Equals(HalfAdded, 0.1)))
		{
			AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *HalfAdded.ToString(), *ControlRig->GetControlLocalTransform(HandL).GetLocation().ToString()));
		}

		// A full mirrored blend matches the mirrored paste.
		SetRigValue(ControlRig, HandR, PoseB);
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandR });
		UControlRigSequencerEditorLibrary::BlendControlRigPoseAsset(PoseAsset, ControlRig, 1.0f, false, true);
		if (!TestTrue(TEXT("A full mirrored blend matches the mirrored paste"), IsNearlyEqual(ControlRig->GetControlLocalTransform(HandR), ClipboardMirror)))
		{
			AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *ClipboardMirror.ToString(), *ControlRig->GetControlLocalTransform(HandR).ToString()));
		}

		// Keyed paste and blend key the control at the current time.
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL });
		MovePlayhead(Fixture, 7);
		const bool bKeyedAt7 = HasKeyAt(Fixture, HandL, 7);
		SetRigValue(ControlRig, HandL, PoseC);
		UControlRigSequencerEditorLibrary::PasteControlRigPoseAsset(PoseAsset, ControlRig, true);
		TestTrue(TEXT("A keyed paste keys the control at the current time"), !bKeyedAt7 && HasKeyAt(Fixture, HandL, 7));
		MovePlayhead(Fixture, 9);
		const bool bKeyedAt9 = HasKeyAt(Fixture, HandL, 9);
		SetRigValue(ControlRig, HandL, PoseC);
		UControlRigSequencerEditorLibrary::BlendControlRigPoseAsset(PoseAsset, ControlRig, 0.5f, true);
		TestTrue(TEXT("A keyed blend keys the control at the current time"), !bKeyedAt9 && HasKeyAt(Fixture, HandL, 9));

		SetRigValue(ControlRig, HandL, PoseB);
		UControlRigSequencerEditorLibrary::UpdateControlRigPoseAsset(PoseAsset, ControlRig);
		SetRigValue(ControlRig, HandL, PoseC);
		UControlRigSequencerEditorLibrary::PasteControlRigPoseAsset(PoseAsset, ControlRig);
		TestTrue(TEXT("Pasting the updated pose asset gives the updated value"), IsNearlyEqual(ControlRig->GetControlLocalTransform(HandL), PoseB));

		// Renaming a control in the pose.
		UControlRigSequencerEditorLibrary::RenameControlRigPoseAssetControl(PoseAsset, HandL, TEXT("renamed_ctrl"));
		TestTrue(TEXT("Renaming the pose's control reads back"), UControlRigSequencerEditorLibrary::GetControlRigPoseAssetControls(PoseAsset) == TArray<FName>{ FName(TEXT("renamed_ctrl")) });

		// The whole pose saves every control of the selected control's rig.
		SetRigValue(ControlRig, HandL, PoseA);
		SetRigValue(ControlRig, HandR, PoseB);
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL });
		UControlRigSequencerEditorLibrary::SaveControlRigPoseToClipboard(true);
		SetRigValue(ControlRig, HandL, PoseC);
		SetRigValue(ControlRig, HandR, PoseC);
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL, HandR });
		UControlRigSequencerEditorLibrary::PasteControlRigPoseFromClipboard();
		TestTrue(TEXT("Pasting the whole pose restores the control that was not selected when saved"),
			IsNearlyEqual(ControlRig->GetControlLocalTransform(HandL), PoseA) && IsNearlyEqual(ControlRig->GetControlLocalTransform(HandR), PoseB));

		// Select All selects every control.
		UControlRigSequencerEditorLibrary::SelectAllControlRigControls();
		TestTrue(TEXT("Select All selects the controls"), ControlRig->IsControlSelected(HandL) && ControlRig->IsControlSelected(HandR));
	});
	if (!TestEqual(TEXT("Pose operations raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	Errors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::ClearSelection();
		UControlRigSequencerEditorLibrary::SelectAllControlRigControls(true /*bAlreadySelected*/);
	});
	TestTrue(TEXT("Select All on already selected rigs with no control selected raises"), IsSingleError(Errors, TEXT("No Control Rig in Animation Mode has a selected control")));
	Errors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::ClearSelection();
		UControlRigSequencerEditorLibrary::SelectAllControlRigControls();
	});
	TestEqual(TEXT("Select All with no control selected raises nothing"), Errors.Num(), 0);
	TestTrue(TEXT("Select All with no control selected selects the controls"), ControlRig->IsControlSelected(HandL) && ControlRig->IsControlSelected(HandR));

	Errors = CaptureScriptErrors([ControlRig]() { UControlRigSequencerEditorLibrary::CreateControlRigPoseAsset(ControlRig, TEXT("not a path"), TEXT("Pose"), true); });
	TestTrue(TEXT("An invalid pose asset path raises"), IsSingleError(Errors, TEXT("is not a valid asset path")));
	Errors = CaptureScriptErrors([ControlRig]() { UControlRigSequencerEditorLibrary::PasteControlRigPoseAsset(nullptr, ControlRig); });
	TestTrue(TEXT("Pasting a null pose asset raises"), IsSingleError(Errors, TEXT("The pose asset is null")));

	// Pose asset calls that would change nothing, or corrupt the pose, raise.
	UControlRigPoseAsset* TwoHandPose = nullptr;
	Errors = CaptureScriptErrors([ControlRig, HandL, HandR, &PosePath, &TwoHandPose]()
	{
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL, HandR });
		TwoHandPose = UControlRigSequencerEditorLibrary::CreateControlRigPoseAsset(ControlRig, PosePath, TEXT("TwoHandPose"));
	});
	if (!TestTrue(TEXT("Creating a two-control pose asset succeeds"), Errors.IsEmpty() && TwoHandPose))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		TwoHandPose->ClearFlags(RF_Public | RF_Standalone);
		TwoHandPose->GetPackage()->SetDirtyFlag(false);
	};
	Errors = CaptureScriptErrors([TwoHandPose]() { UControlRigSequencerEditorLibrary::RenameControlRigPoseAssetControl(TwoHandPose, TEXT("NoSuchControl"), TEXT("renamed_ctrl")); });
	TestTrue(TEXT("Renaming a control not in the pose raises"), IsSingleError(Errors, TEXT("is not in the pose")));
	Errors = CaptureScriptErrors([TwoHandPose, HandL, HandR]() { UControlRigSequencerEditorLibrary::RenameControlRigPoseAssetControl(TwoHandPose, HandL, HandR); });
	TestTrue(TEXT("Renaming onto a control already in the pose raises"), IsSingleError(Errors, TEXT("is empty or already in the pose")));
	TestEqual(TEXT("The failed renames leave both controls"), UControlRigSequencerEditorLibrary::GetControlRigPoseAssetControls(TwoHandPose).Num(), 2);
	Errors = CaptureScriptErrors([TwoHandPose]() { UControlRigSequencerEditorLibrary::UpdateControlRigPoseAsset(TwoHandPose, nullptr); });
	TestTrue(TEXT("Updating from a null Control Rig raises"), IsSingleError(Errors, TEXT("The Control Rig is null")));
	Errors = CaptureScriptErrors([TwoHandPose, ControlRig]()
	{
		UControlRigSequencerEditorLibrary::ClearSelection();
		UControlRigSequencerEditorLibrary::UpdateControlRigPoseAsset(TwoHandPose, ControlRig);
		UControlRigSequencerEditorLibrary::PasteControlRigPoseAsset(TwoHandPose, ControlRig);
	});
	TestTrue(TEXT("Updating and pasting with no control selected raise"), Errors.Num() == 2 && HasError(Errors, TEXT("UpdateControlRigPoseAsset: No control is selected"))
		&& HasError(Errors, TEXT("PasteControlRigPoseAsset: No control is selected")));
	TestEqual(TEXT("The failed update keeps the pose's controls"), UControlRigSequencerEditorLibrary::GetControlRigPoseAssetControls(TwoHandPose).Num(), 2);

	// Saving and creating with no control selected raise.
	Errors = CaptureScriptErrors([ControlRig, &PosePath]()
	{
		UControlRigSequencerEditorLibrary::ClearSelection();
		UControlRigSequencerEditorLibrary::SaveControlRigPoseToClipboard();
		UControlRigSequencerEditorLibrary::CreateControlRigPoseAsset(ControlRig, PosePath, TEXT("EmptyPose"));
	});
	TestTrue(TEXT("Saving and creating with no control selected raise"), Errors.Num() == 2 && HasError(Errors, TEXT("SaveControlRigPoseToClipboard: No control is selected"))
		&& HasError(Errors, TEXT("CreateControlRigPoseAsset: No control is selected on Control Rig")));

	// All controls are saved without a selection.
	UControlRigPoseAsset* AllControlsPose = nullptr;
	Errors = CaptureScriptErrors([ControlRig, TwoHandPose, &PosePath, &AllControlsPose]()
	{
		UControlRigSequencerEditorLibrary::ClearSelection();
		AllControlsPose = UControlRigSequencerEditorLibrary::CreateControlRigPoseAsset(ControlRig, PosePath, TEXT("AllControlsPose"), true);
		UControlRigSequencerEditorLibrary::UpdateControlRigPoseAsset(TwoHandPose, ControlRig, true);
	});
	if (!TestTrue(TEXT("Creating and updating with all controls raise nothing"), Errors.IsEmpty() && AllControlsPose))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	ON_SCOPE_EXIT
	{
		AllControlsPose->ClearFlags(RF_Public | RF_Standalone);
		AllControlsPose->GetPackage()->SetDirtyFlag(false);
	};
	const TArray<FName> AllControls = UControlRigSequencerEditorLibrary::GetControlRigPoseAssetControls(AllControlsPose);
	TestTrue(TEXT("The all controls pose holds more than the hands"), AllControls.Num() > 2 && AllControls.Contains(HandL) && AllControls.Contains(HandR));
	TestEqual(TEXT("Updating with all controls saves every control"), UControlRigSequencerEditorLibrary::GetControlRigPoseAssetControls(TwoHandPose).Num(), AllControls.Num());

	// Selecting a pose whose controls are not on the rig raises.
	UControlRigPoseAsset* MissingControlPose = nullptr;
	Errors = CaptureScriptErrors([ControlRig, HandL, &PosePath, &MissingControlPose]()
	{
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL });
		MissingControlPose = UControlRigSequencerEditorLibrary::CreateControlRigPoseAsset(ControlRig, PosePath, TEXT("MissingControlPose"));
		if (MissingControlPose)
		{
			UControlRigSequencerEditorLibrary::RenameControlRigPoseAssetControl(MissingControlPose, HandL, TEXT("no_such_ctrl"));
		}
	});
	if (!TestTrue(TEXT("Creating and renaming a one-control pose raise nothing"), Errors.IsEmpty() && MissingControlPose))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	ON_SCOPE_EXIT
	{
		MissingControlPose->ClearFlags(RF_Public | RF_Standalone);
		MissingControlPose->GetPackage()->SetDirtyFlag(false);
	};
	Errors = CaptureScriptErrors([MissingControlPose, ControlRig]() { UControlRigSequencerEditorLibrary::SelectControlRigPoseAssetControls(MissingControlPose, ControlRig); });
	TestTrue(TEXT("Selecting a pose whose controls are not on the rig raises"), IsSingleError(Errors, TEXT("None of the pose's controls exist on Control Rig")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerWorldPosesTest,
	"AI.ControlRigEditorSequencer.WorldPoses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerWorldPosesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimationMode;
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadMannequinMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("No Mannequin mesh and Control Rig pair loads; skipping"));
		return true;
	}
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Fixture is open with the Mannequin Control Rig track"), Fixture.IsValid())
		|| !HasMannequinControls(*this, Fixture, { TEXT("hand_l_fk_ctrl"), TEXT("lowerarm_l_fk_ctrl") }))
	{
		return Fixture.IsValid();
	}
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName HandL(TEXT("hand_l_fk_ctrl")), LowerarmL(TEXT("lowerarm_l_fk_ctrl"));

	// A world pose only saves the controls shown in the viewport, so it skips FK controls while the arm is in IK.
	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	for (const FName& Control : { HandL, LowerarmL })
	{
		const FRigControlElement* ControlElement = ControlRig->FindControl(Control);
		if (!ControlElement || !Hierarchy->GetControlSettingsShapeData(ControlElement).IsVisible(Hierarchy->GetControlSettingsTopology(ControlElement)))
		{
			AddWarning(FString::Printf(TEXT("%s is hidden in the viewport, so a world pose leaves it out; skipping"), *Control.ToString()));
			return true;
		}
	}
	if (!TestNotNull(TEXT("Animation Mode is active"), EnsureAnimationMode(Fixture)))
	{
		return false;
	}
	USkeletalMeshComponent* Component = Fixture.Actor->GetSkeletalMeshComponent();
	TestNotNull(TEXT("The fixture actor has a skeletal mesh component"), Component);
	if (Component == nullptr)
	{
		return false;
	}
	Component->SetMobility(EComponentMobility::Movable);
	auto GetControlWorld = [ControlRig, Component](FName InControl)
	{
		return ControlRig->GetControlGlobalTransform(InControl) * Component->GetComponentTransform();
	};
	ON_SCOPE_EXIT
	{
		GEditor->SelectNone(false, true);
	};

	if (!UControlRigSequencerEditorLibrary::HasControlRigWorldPoseInClipboard())
	{
		const TArray<FString> EmptyClipboardErrors = CaptureScriptErrors([]() { UControlRigSequencerEditorLibrary::PasteControlRigWorldPoseFromClipboard(); });
		TestTrue(TEXT("Pasting an empty world pose clipboard raises"),
			IsSingleError(EmptyClipboardErrors, TEXT("PasteControlRigWorldPoseFromClipboard: The world pose clipboard is empty; save a pose first")));
	}
	else
	{
		AddInfo(TEXT("The world pose clipboard already holds a pose; the empty clipboard raise is not covered"));
	}

	const FTransform HandPose(FRotator(10.0, 20.0, 30.0), FVector(3.0, -2.0, 1.0));
	const FTransform OtherHandPose(FRotator(-15.0, 5.0, 0.0), FVector(-1.0, 1.0, 2.0));
	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, ControlRig, HandL, LowerarmL, &HandPose, &OtherHandPose, &GetControlWorld]()
	{
		SetRigValue(ControlRig, HandL, HandPose);
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL });
		UControlRigSequencerEditorLibrary::SaveControlRigPoseToClipboard();
		TestTrue(TEXT("Saving a pose fills the world pose clipboard"), UControlRigSequencerEditorLibrary::HasControlRigWorldPoseInClipboard());
		const FTransform SavedHandWorld = GetControlWorld(HandL);
		const FTransform SavedLowerarmWorld = GetControlWorld(LowerarmL);

		// Absolute: the selected control goes back to its saved world transform after the actor moved.
		Fixture.Actor->SetActorLocation(Fixture.Actor->GetActorLocation() + FVector(100.0, 50.0, 0.0));
		SetRigValue(ControlRig, HandL, OtherHandPose);
		UControlRigSequencerEditorLibrary::PasteControlRigWorldPoseFromClipboard();
		if (!TestTrue(TEXT("A world paste restores the saved world transform after the actor moved"), IsNearlyEqual(GetControlWorld(HandL), SavedHandWorld)))
		{
			AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *SavedHandWorld.ToString(), *GetControlWorld(HandL).ToString()));
		}
		TestFalse(TEXT("The world paste sets a new local value to make up for the actor's move"), IsNearlyEqual(ControlRig->GetControlLocalTransform(HandL), HandPose));

		// Relative: the hand keeps its saved offset from the anchor, the last selected control, which is not pasted.
		const FTransform MovedLowerarm = FTransform(FRotator(0.0, 25.0, -10.0)) * ControlRig->GetControlLocalTransform(LowerarmL);
		SetRigValue(ControlRig, LowerarmL, MovedLowerarm);
		SetRigValue(ControlRig, HandL, OtherHandPose);
		UControlRigSequencerEditorLibrary::SelectControlRigControls(ControlRig, { HandL, LowerarmL });
		const FTransform AnchorWorld = GetControlWorld(LowerarmL);
		const FTransform ExpectedHandWorld = SavedHandWorld.GetRelativeTransform(SavedLowerarmWorld) * AnchorWorld;
		UControlRigSequencerEditorLibrary::PasteControlRigWorldPoseFromClipboard(true);
		if (!TestTrue(TEXT("A relative paste keeps the saved offset from the anchor"), IsNearlyEqual(GetControlWorld(HandL), ExpectedHandWorld)))
		{
			AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *ExpectedHandWorld.ToString(), *GetControlWorld(HandL).ToString()));
		}
		TestTrue(TEXT("A relative paste leaves the anchor where it is"), IsNearlyEqual(ControlRig->GetControlLocalTransform(LowerarmL), MovedLowerarm));
	});
	if (!TestEqual(TEXT("World pose operations raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	Errors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::ClearSelection();
		UControlRigSequencerEditorLibrary::PasteControlRigWorldPoseFromClipboard();
		UControlRigSequencerEditorLibrary::PasteControlRigWorldPoseFromClipboard(true);
	});
	TestTrue(TEXT("Pasting with nothing selected raises, plain and relative"), Errors.Num() == 2
		&& HasError(Errors, TEXT("PasteControlRigWorldPoseFromClipboard: No control or Control Rig actor is selected"))
		&& HasError(Errors, TEXT("PasteControlRigWorldPoseFromClipboard: No control is selected to paste relative to")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerFKActiveControlsNotFKTest,
	"AI.ControlRigEditorSequencer.FKActiveControlsNotFK",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerFKActiveControlsNotFKTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadMannequinMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("No Mannequin mesh and Control Rig pair loads; skipping"));
		return true;
	}
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Fixture is open with the Mannequin Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	if (Cast<UFKControlRig>(Fixture.ControlRig))
	{
		AddWarning(TEXT("The Mannequin rig is an FK Control Rig; skipping"));
		return true;
	}
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Control = Fixture.ControlName;
	TArray<FString> Errors = CaptureScriptErrors([&Fixture, ControlRig, Control]() { UControlRigSequencerEditorLibrary::SetFKControlRigControlsActive(Fixture.Sequence.Get(), ControlRig, { Control }, false); });
	TestTrue(TEXT("Setting active controls on a rig that is not FK raises"), IsSingleError(Errors, TEXT("SetFKControlRigControlsActive: Control Rig")) && HasError(Errors, TEXT("is not an FK Control Rig")));
	TestTrue(TEXT("The failed call leaves the control unmasked"), Fixture.Section->GetControlNameMask(Control));
	Errors = CaptureScriptErrors([ControlRig]() { UControlRigSequencerEditorLibrary::GetFKControlRigActiveControls(ControlRig); });
	TestTrue(TEXT("Reading active controls on a rig that is not FK raises"), IsSingleError(Errors, TEXT("GetFKControlRigActiveControls: Control Rig")) && HasError(Errors, TEXT("is not an FK Control Rig")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerControlsVisibilityAndToolsTest,
	"AI.ControlRigEditorSequencer.ControlsVisibilityAndTools",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerControlsVisibilityAndToolsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimationMode;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()) || !TestNotNull(TEXT("Animation Mode is active"), EnsureAnimationMode(Fixture)))
	{
		return false;
	}
	UControlRig* ControlRig = Fixture.ControlRig;

	// Animation Mode has no toolkit in the Linux editor run with -renderoffscreen; its tool calls then raise.
	const TArray<FString> ToolkitErrors = CaptureScriptErrors([]()
	{
		UControlRigSequencerEditorLibrary::IsAnimationModeToolOpen(EControlRigAnimationModeTool::Details);
	});
	const bool bHasToolkit = ToolkitErrors.IsEmpty();
	if (!bHasToolkit)
	{
		TestTrue(TEXT("Without a toolkit, a tool call raises that Animation Mode has no toolkit"), IsSingleError(ToolkitErrors, TEXT("Animation Mode has no toolkit")));
#if PLATFORM_LINUX
		AddInfo(TEXT("Animation Mode has no toolkit in this editor; the tool open and close checks are skipped"));
#else
		AddError(TEXT("Animation Mode has no toolkit"));
#endif
	}

	TArray<FString> Errors = CaptureScriptErrors([this, ControlRig, bHasToolkit]()
	{
		// Per-rig control visibility.
		UControlRigSequencerEditorLibrary::SetControlRigControlsVisible(ControlRig, false);
		TestFalse(TEXT("Hiding the rig's controls reads back"), UControlRigSequencerEditorLibrary::GetControlRigControlsVisible(ControlRig));
		UControlRigSequencerEditorLibrary::SetControlRigControlsVisible(ControlRig, true);
		TestTrue(TEXT("Showing the rig's controls reads back"), UControlRigSequencerEditorLibrary::GetControlRigControlsVisible(ControlRig));

		// Opening and closing each tool, restoring how it was.
		if (bHasToolkit)
		{
			const UEnum* ToolEnum = StaticEnum<EControlRigAnimationModeTool>();
			for (int32 Index = 0; Index < ToolEnum->NumEnums() - 1; ++Index)
			{
				const EControlRigAnimationModeTool Tool = static_cast<EControlRigAnimationModeTool>(ToolEnum->GetValueByIndex(Index));
				const FString Name = ToolEnum->GetNameStringByIndex(Index);
				const bool bWasOpen = UControlRigSequencerEditorLibrary::IsAnimationModeToolOpen(Tool);
				UControlRigSequencerEditorLibrary::SetAnimationModeToolOpen(Tool, true);
				TestTrue(FString::Printf(TEXT("Opening %s opens it"), *Name), UControlRigSequencerEditorLibrary::IsAnimationModeToolOpen(Tool));
				UControlRigSequencerEditorLibrary::SetAnimationModeToolOpen(Tool, false);
				TestFalse(FString::Printf(TEXT("Closing %s closes it"), *Name), UControlRigSequencerEditorLibrary::IsAnimationModeToolOpen(Tool));
				UControlRigSequencerEditorLibrary::SetAnimationModeToolOpen(Tool, bWasOpen);
			}
		}
	});
	if (!TestEqual(TEXT("Visibility and tool operations raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	Errors = CaptureScriptErrors([ControlRig]() { UControlRigSequencerEditorLibrary::SetControlRigControlsVisible(ControlRig, false, TEXT("NoSuchModule")); });
	TestTrue(TEXT("A module on a rig that is not modular raises"), IsSingleError(Errors, TEXT("is not a modular rig")));
	Errors = CaptureScriptErrors([]() { UControlRigSequencerEditorLibrary::GetControlRigControlsVisible(nullptr); });
	TestTrue(TEXT("A null Control Rig raises"), IsSingleError(Errors, TEXT("The Control Rig is null")));

	// Settings round trip, including constraint visualization and mirroring.
	const FControlRigAnimationModeSettings Original = UControlRigSequencerEditorLibrary::GetAnimationModeSettings();
	ON_SCOPE_EXIT
	{
		UControlRigSequencerEditorLibrary::SetAnimationModeSettings(Original);
	};
	FControlRigAnimationModeSettings Changed = Original;
	Changed.bDisplaySockets = !Original.bDisplaySockets;
	Changed.bShowAllProxyControls = !Original.bShowAllProxyControls;
	Changed.bShowControlsAsOverlay = !Original.bShowControlsAsOverlay;
	Changed.bDisplayAxesOnSelection = !Original.bDisplayAxesOnSelection;
	Changed.AxisScale = Original.AxisScale + 5.0f;
	Changed.AxisThickness = Original.AxisThickness + 1.0f;
	Changed.bCoordSystemPerWidgetMode = !Original.bCoordSystemPerWidgetMode;
	Changed.bMirrorControlsOnKeys = !Original.bMirrorControlsOnKeys;
	Changed.bMirrorControlsAtCurrentTime = !Original.bMirrorControlsAtCurrentTime;
	Changed.bMirrorControlsCopyTangents = !Original.bMirrorControlsCopyTangents;
	Changed.bMirrorControlsFlipTangents = !Original.bMirrorControlsFlipTangents;
	Changed.bShowConstraints = !Original.bShowConstraints;
	Changed.bShowInactiveConstraints = !Original.bShowInactiveConstraints;
	Changed.bAutoKeyOnRelease = !Original.bAutoKeyOnRelease;
	Changed.TweenNoiseAmplitude = Original.TweenNoiseAmplitude + 1.0;
	Changed.TweenNoiseFrequency = Original.TweenNoiseFrequency + 0.5;
	Changed.TweenWaveAmplitude = Original.TweenWaveAmplitude + 2.0;
	Changed.TweenWavePeriodSeconds = Original.TweenWavePeriodSeconds + 0.5;
	Changed.TweenWavePhaseOffset = Original.TweenWavePhaseOffset + 0.25;
	Errors = CaptureScriptErrors([&Changed]() { UControlRigSequencerEditorLibrary::SetAnimationModeSettings(Changed); });
	TestEqual(TEXT("Setting the settings raises nothing"), Errors.Num(), 0);
	const FControlRigAnimationModeSettings ReadBack = UControlRigSequencerEditorLibrary::GetAnimationModeSettings();
	TestEqual(TEXT("Display sockets reads back"), ReadBack.bDisplaySockets, Changed.bDisplaySockets);
	TestEqual(TEXT("Show all proxy controls reads back"), ReadBack.bShowAllProxyControls, Changed.bShowAllProxyControls);
	TestEqual(TEXT("Controls as overlay reads back"), ReadBack.bShowControlsAsOverlay, Changed.bShowControlsAsOverlay);
	TestEqual(TEXT("Axes on selection reads back"), ReadBack.bDisplayAxesOnSelection, Changed.bDisplayAxesOnSelection);
	TestEqual(TEXT("Axis scale reads back"), ReadBack.AxisScale, Changed.AxisScale, 1.e-4f);
	TestEqual(TEXT("Axis thickness reads back"), ReadBack.AxisThickness, Changed.AxisThickness, 1.e-4f);
	TestEqual(TEXT("Coordinate system per widget mode reads back"), ReadBack.bCoordSystemPerWidgetMode, Changed.bCoordSystemPerWidgetMode);
	TestEqual(TEXT("Mirror on keys reads back"), ReadBack.bMirrorControlsOnKeys, Changed.bMirrorControlsOnKeys);
	TestEqual(TEXT("Mirror at current time reads back"), ReadBack.bMirrorControlsAtCurrentTime, Changed.bMirrorControlsAtCurrentTime);
	TestEqual(TEXT("Mirror copy tangents reads back"), ReadBack.bMirrorControlsCopyTangents, Changed.bMirrorControlsCopyTangents);
	TestEqual(TEXT("Mirror flip tangents reads back"), ReadBack.bMirrorControlsFlipTangents, Changed.bMirrorControlsFlipTangents);
	TestEqual(TEXT("Show constraints reads back"), ReadBack.bShowConstraints, Changed.bShowConstraints);
	TestEqual(TEXT("Show inactive constraints reads back"), ReadBack.bShowInactiveConstraints, Changed.bShowInactiveConstraints);
	TestEqual(TEXT("Auto key on release reads back"), ReadBack.bAutoKeyOnRelease, Changed.bAutoKeyOnRelease);
	TestEqual(TEXT("Tween noise amplitude reads back"), ReadBack.TweenNoiseAmplitude, Changed.TweenNoiseAmplitude, 1.e-6);
	TestEqual(TEXT("Tween noise frequency reads back"), ReadBack.TweenNoiseFrequency, Changed.TweenNoiseFrequency, 1.e-6);
	TestEqual(TEXT("Tween wave amplitude reads back"), ReadBack.TweenWaveAmplitude, Changed.TweenWaveAmplitude, 1.e-6);
	TestEqual(TEXT("Tween wave period reads back"), ReadBack.TweenWavePeriodSeconds, Changed.TweenWavePeriodSeconds, 1.e-6);
	TestEqual(TEXT("Tween wave phase offset reads back"), ReadBack.TweenWavePhaseOffset, Changed.TweenWavePhaseOffset, 1.e-6);
	FControlRigAnimationModeSettings Invalid = Original;
	Invalid.AxisScale = -1.0f;
	Errors = CaptureScriptErrors([&Invalid]() { UControlRigSequencerEditorLibrary::SetAnimationModeSettings(Invalid); });
	TestTrue(TEXT("A negative axis scale raises"), IsSingleError(Errors, TEXT("must be 0 or more")));
	FControlRigAnimationModeSettings InvalidTween = Changed;
	InvalidTween.TweenNoiseAmplitude = std::numeric_limits<double>::quiet_NaN();
	InvalidTween.bAutoKeyOnRelease = !Changed.bAutoKeyOnRelease;
	Errors = CaptureScriptErrors([&InvalidTween]() { UControlRigSequencerEditorLibrary::SetAnimationModeSettings(InvalidTween); });
	TestTrue(TEXT("A non-finite tween setting raises and names it"), IsSingleError(Errors, TEXT("TweenNoiseAmplitude")));
	TestEqual(TEXT("A rejected setting changes nothing"), UControlRigSequencerEditorLibrary::GetAnimationModeSettings().bAutoKeyOnRelease, Changed.bAutoKeyOnRelease);
	FControlRigAnimationModeSettings ZeroWavePeriod = Changed;
	ZeroWavePeriod.TweenWavePeriodSeconds = 0.0;
	Errors = CaptureScriptErrors([&ZeroWavePeriod]() { UControlRigSequencerEditorLibrary::SetAnimationModeSettings(ZeroWavePeriod); });
	TestEqual(TEXT("A zero tween wave period is accepted"), Errors.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerActorWorldTransformsTest,
	"AI.ControlRigEditorSequencer.ActorWorldTransforms",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerActorWorldTransformsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimationMode;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	FBoundSkeletalCube Child(Fixture, FTransform(FVector(20.0, 0.0, 0.0)));
	FBoundSkeletalCube Parent(Fixture, FTransform(FRotator(0.0, 30.0, 0.0), FVector(100.0, 50.0, 25.0)));
	UMovieScene3DTransformSection* ParentSection = Parent.IsValid() ? AddTransformSection(Fixture, Parent.Binding.BindingID) : nullptr;
	if (!TestTrue(TEXT("The actors are bound"), Child.IsValid() && ParentSection != nullptr))
	{
		return false;
	}
	for (int32 Index = 0; Index < 3; ++Index)
	{
		KeyTransform(Fixture, ParentSection, Index * 10, FTransform(FRotator(0.0, 30.0 + 20.0 * Index, 5.0 * Index), FVector(100.0 + 10.0 * Index, 50.0, 25.0 + 5.0 * Index)));
	}
	const TArray<FFrameNumber> Frames = { FFrameNumber(0), FFrameNumber(10) };
	const TArray<FTransform> Targets = {
		FTransform(FRotator(10.0, 45.0, -20.0), FVector(30.0, -10.0, 15.0), FVector(1.5, 1.5, 1.5)),
		FTransform(FRotator(-30.0, 170.0, 5.0), FVector(-40.0, 25.0, 60.0), FVector(0.5, 2.0, 1.0)) };
	UTickableConstraint* Constraint = nullptr;
	ON_SCOPE_EXIT
	{
		if (Constraint)
		{
			UConstraintsScriptingLibrary::RemoveThisConstraint(Fixture.World, Constraint);
		}
	};

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, Sequence, &Child, &Parent, &Frames, &Targets, &Constraint]()
	{
		// Location, rotation and scale reach the world transforms.
		UControlRigSequencerEditorLibrary::SetActorWorldTransforms(Sequence, Child.Actor.Get(), Frames, Targets);
		TArray<FTransform> World = UControlRigSequencerEditorLibrary::GetActorWorldTransforms(Sequence, Child.Actor.Get(), Frames);
		for (int32 Index = 0; Index < Frames.Num() && World.IsValidIndex(Index); ++Index)
		{
			if (!TestTrue(FString::Printf(TEXT("The actor reaches its world transform at frame %d"), Frames[Index].Value), IsNearlyEqual(World[Index], Targets[Index])))
			{
				AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *Targets[Index].ToString(), *World[Index].ToString()));
			}
		}

		// Under a parent constraint the key goes in the constraint's space.
		MovePlayhead(Fixture, 0);
		Constraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, Child.Actor.Get(), NAME_None, Parent.Actor.Get(), NAME_None, true);
		if (!TestNotNull(TEXT("The parent constraint is added"), Constraint))
		{
			return;
		}
		const FTransform Constrained(FRotator(0.0, -60.0, 15.0), FVector(70.0, 80.0, 40.0));
		UControlRigSequencerEditorLibrary::SetActorWorldTransform(Sequence, Child.Actor.Get(), FFrameNumber(10), Constrained);
		const FTransform Read = UControlRigSequencerEditorLibrary::GetActorWorldTransform(Sequence, Child.Actor.Get(), FFrameNumber(10));
		if (!TestTrue(TEXT("The constrained actor reaches its world transform"), IsNearlyEqual(Read, Constrained)))
		{
			AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *Constrained.ToString(), *Read.ToString()));
		}
	});
	if (!TestEqual(TEXT("Actor world sets raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	Errors = CaptureScriptErrors([Sequence, &Child]() { UControlRigSequencerEditorLibrary::SetActorWorldTransforms(Sequence, Child.Actor.Get(), { FFrameNumber(0) }, {}); });
	TestTrue(TEXT("Mismatched counts raise"), IsSingleError(Errors, TEXT("the counts must match")));
	AActor* Unbound = Fixture.World->SpawnActor<ASkeletalMeshActor>();
	ON_SCOPE_EXIT
	{
		if (Unbound)
		{
			Fixture.World->DestroyActor(Unbound);
		}
	};
	Errors = CaptureScriptErrors([Sequence, Unbound]() { UControlRigSequencerEditorLibrary::SetActorWorldTransform(Sequence, Unbound, FFrameNumber(0), FTransform::Identity); });
	TestTrue(TEXT("An actor that is not bound raises"), IsSingleError(Errors, TEXT("is not bound in level sequence")));
	Errors = CaptureScriptErrors([Sequence]() { UControlRigSequencerEditorLibrary::SetActorWorldTransforms(Sequence, nullptr, { FFrameNumber(0) }, { FTransform::Identity }); });
	TestTrue(TEXT("A null actor raises"), IsSingleError(Errors, TEXT("The actor is null")));

	// A Transform track with only an additive section raises.
	FBoundSkeletalCube AdditiveOnly(Fixture, FTransform::Identity);
	UMovieScene3DTransformSection* AdditiveSection = AdditiveOnly.IsValid() ? AddTransformSection(Fixture, AdditiveOnly.Binding.BindingID) : nullptr;
	if (TestNotNull(TEXT("The additive-only actor is bound"), AdditiveSection))
	{
		AdditiveSection->SetBlendType(EMovieSceneBlendType::Additive);
		Errors = CaptureScriptErrors([Sequence, &AdditiveOnly]()
		{
			UControlRigSequencerEditorLibrary::SetActorWorldTransforms(Sequence, AdditiveOnly.Actor.Get(), { FFrameNumber(0) }, { FTransform(FVector(10.0, 0.0, 0.0)) });
		});
		TestTrue(TEXT("A Transform track with only an additive section raises"), IsSingleError(Errors, TEXT("has no Absolute section to key world transforms into")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerControlKeysAndDefaultsTest,
	"AI.ControlRigEditorSequencer.ControlKeysAndDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerControlKeysAndDefaultsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimationMode;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Control = Fixture.ControlName;

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, Sequence, ControlRig, Control]()
	{
		// Removing every key on a control.
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(0), FEulerTransform(FVector(10.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(10), FEulerTransform(FVector(30.0, 5.0, 0.0), FRotator(0.0, 20.0, 0.0), FVector::OneVector));
		TestTrue(TEXT("The control is keyed"), HasKeyAt(Fixture, Control, 0) && HasKeyAt(Fixture, Control, 10));
		TestTrue(TEXT("Removing the control's keys removes some"), UControlRigSequencerEditorLibrary::DeleteControlRigControlKeys(Sequence, ControlRig, { Control }) > 0);
		TestTrue(TEXT("The control has no keys left"), !HasKeyAt(Fixture, Control, 0) && !HasKeyAt(Fixture, Control, 10));
		TestTrue(TEXT("The control keeps its first key's value"),
			IsNearlyEqual(UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(10)).ToFTransform(), FTransform(FVector(10.0, 0.0, 0.0))));
		TestEqual(TEXT("Removing again removes nothing"), UControlRigSequencerEditorLibrary::DeleteControlRigControlKeys(Sequence, ControlRig, { Control }), 0);

		// Resetting to the initial value keys it at the current time.
		const URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		FRigControlElement* ControlElement = ControlRig->FindControl(Control);
		const FControlSettingsTopology& Settings = Hierarchy->GetControlSettingsTopology(ControlElement);
		const FTransform Initial = ControlRig->GetHierarchy()->GetControlValue(ControlElement, ERigControlValueType::Initial).GetAsTransform(Settings.ControlType, Settings.PrimaryAxis);
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(5), FEulerTransform(FVector(-20.0, 15.0, 5.0), FRotator(10.0, -30.0, 0.0), FVector::OneVector));
		MovePlayhead(Fixture, 5);
		UControlRigSequencerEditorLibrary::ResetControlRigControlsToDefault(Sequence, ControlRig, { Control });
		const FTransform Reset = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(5)).ToFTransform();
		if (!TestTrue(TEXT("Resetting keys the initial value at the current time"), IsNearlyEqual(Reset, Initial)))
		{
			AddInfo(FString::Printf(TEXT("Initial %s, after reset %s"), *Initial.ToString(), *Reset.ToString()));
		}

		// Resetting without a key sets the initial value, keyed only with auto-key on.
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(15), FEulerTransform(FVector(-20.0, 15.0, 5.0), FRotator(10.0, -30.0, 0.0), FVector::OneVector));
		MovePlayhead(Fixture, 20);
		UControlRigSequencerEditorLibrary::ResetControlRigControlsToDefault(Sequence, ControlRig, { Control }, false);
		if (!TestTrue(TEXT("Resetting without a key sets the initial value on the rig"), IsNearlyEqual(ControlRig->GetControlLocalTransform(Control), Initial)))
		{
			AddInfo(FString::Printf(TEXT("Initial %s, after reset %s"), *Initial.ToString(), *ControlRig->GetControlLocalTransform(Control).ToString()));
		}
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		if (Sequencer && Sequencer->GetAutoChangeMode() == EAutoChangeMode::None)
		{
			TestFalse(TEXT("Resetting without a key adds no key while auto-key is off"), HasKeyAt(Fixture, Control, 20));
		}
	});
	if (!TestEqual(TEXT("Key removal and reset raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	Errors = CaptureScriptErrors([Sequence, ControlRig]() { UControlRigSequencerEditorLibrary::DeleteControlRigControlKeys(Sequence, ControlRig, { TEXT("NoSuchControl") }); });
	TestTrue(TEXT("Removing keys of an unknown control raises"), IsSingleError(Errors, TEXT("Control 'NoSuchControl' does not exist")));
	Errors = CaptureScriptErrors([Sequence, ControlRig]() { UControlRigSequencerEditorLibrary::ResetControlRigControlsToDefault(Sequence, ControlRig, { TEXT("NoSuchControl") }); });
	TestTrue(TEXT("Resetting an unknown control raises"), IsSingleError(Errors, TEXT("Control 'NoSuchControl' does not exist")));

	// A track with no section raises.
	Fixture.Track->RemoveSection(*Fixture.Section);
	Errors = CaptureScriptErrors([Sequence, ControlRig, Control]() { UControlRigSequencerEditorLibrary::DeleteControlRigControlKeys(Sequence, ControlRig, { Control }); });
	Fixture.Track->AddSection(*Fixture.Section);
	Fixture.Track->SetSectionToKey(Fixture.Section);
	TestTrue(TEXT("Removing keys on a track with no section raises"), IsSingleError(Errors, TEXT("has no track in the level sequence")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerFKActiveControlsTest,
	"AI.ControlRigEditorSequencer.FKActiveControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerFKActiveControlsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimationMode;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Control = Fixture.ControlName;

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, Sequence, ControlRig, Control]()
	{
		TestTrue(TEXT("The control starts active"), UControlRigSequencerEditorLibrary::GetFKControlRigActiveControls(ControlRig).Contains(Control));
		UControlRigSequencerEditorLibrary::SetFKControlRigControlsActive(Sequence, ControlRig, { Control }, false);
		TestFalse(TEXT("Deactivating the control reads back"), UControlRigSequencerEditorLibrary::GetFKControlRigActiveControls(ControlRig).Contains(Control));
		TestFalse(TEXT("Deactivating the control masks it out of the section"), Fixture.Section->GetControlNameMask(Control));
		const UFKControlRig* FKControlRig = Cast<UFKControlRig>(ControlRig);
		const int32 HierarchyIndex = ControlRig->GetHierarchy()->GetIndex(FRigElementKey(Control, ERigElementType::Control));
		TestTrue(TEXT("Deactivating the control clears the flag the rig reads at its hierarchy index"), FKControlRig && !FKControlRig->GetControlActive(HierarchyIndex));
		UControlRigSequencerEditorLibrary::SetFKControlRigControlsActive(Sequence, ControlRig, { Control }, true);
		TestTrue(TEXT("Activating the control reads back"), UControlRigSequencerEditorLibrary::GetFKControlRigActiveControls(ControlRig).Contains(Control));
		TestTrue(TEXT("Activating the control unmasks it"), Fixture.Section->GetControlNameMask(Control));
	});
	if (!TestEqual(TEXT("FK active control changes raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	Errors = CaptureScriptErrors([Sequence, ControlRig]() { UControlRigSequencerEditorLibrary::SetFKControlRigControlsActive(Sequence, ControlRig, { TEXT("NoSuchControl") }, false); });
	TestTrue(TEXT("An unknown control raises"), IsSingleError(Errors, TEXT("Control 'NoSuchControl' does not exist")));
	Errors = CaptureScriptErrors([]() { UControlRigSequencerEditorLibrary::GetFKControlRigActiveControls(nullptr); });
	TestTrue(TEXT("A null Control Rig raises"), IsSingleError(Errors, TEXT("The Control Rig is null")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerConstraintCreationTimeTest,
	"AI.ControlRigEditorSequencer.ConstraintCreationTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerConstraintCreationTimeTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::AnimationMode;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	FBoundSkeletalCube Parent(Fixture, FTransform(FVector(100.0, 50.0, 25.0)));
	if (!TestTrue(TEXT("The parent actor is bound"), Parent.IsValid()))
	{
		return false;
	}
	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &Parent]()
	{
		MovePlayhead(Fixture, 10);
		const FFrameNumber StartFrame = FFrameRate::TransformTime(FFrameTime(Fixture.Sequence->GetMovieScene()->GetPlaybackRange().GetLowerBoundValue()),
			Fixture.Sequence->GetMovieScene()->GetTickResolution(), Fixture.Sequence->GetMovieScene()->GetDisplayRate()).RoundToFrame();
		for (const EControlRigConstraintCreationTime CreationTime : { EControlRigConstraintCreationTime::CurrentFrame, EControlRigConstraintCreationTime::FromStart, EControlRigConstraintCreationTime::Infinite })
		{
			const FString Name = StaticEnum<EControlRigConstraintCreationTime>()->GetNameStringByValue(static_cast<int64>(CreationTime));
			UTickableConstraint* Constraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, Fixture.ControlRig, Fixture.ControlName,
				Parent.Actor.Get(), NAME_None, true, CreationTime);
			if (!TestNotNull(FString::Printf(TEXT("%s: the constraint is added"), *Name), Constraint))
			{
				continue;
			}
			TArray<bool> Actives;
			TArray<FFrameNumber> Frames;
			UControlRigSequencerEditorLibrary::GetConstraintKeys(Constraint, nullptr, Actives, Frames);
			switch (CreationTime)
			{
			case EControlRigConstraintCreationTime::CurrentFrame:
				TestTrue(FString::Printf(TEXT("%s: keyed active at the current frame"), *Name), Frames.Contains(FFrameNumber(10)) && Actives[Frames.IndexOfByKey(FFrameNumber(10))]);
				break;
			case EControlRigConstraintCreationTime::FromStart:
				TestTrue(FString::Printf(TEXT("%s: keyed active at the start of the sequence"), *Name), Frames.Num() > 0 && Frames[0] == StartFrame && Actives[0]);
				break;
			case EControlRigConstraintCreationTime::Infinite:
				TestEqual(FString::Printf(TEXT("%s: not keyed"), *Name), Frames.Num(), 0);
				break;
			}
			UControlRigSequencerEditorLibrary::RemoveConstraint(Fixture.World, Constraint, false);
		}
	});
	if (!TestEqual(TEXT("Constraint creation raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
